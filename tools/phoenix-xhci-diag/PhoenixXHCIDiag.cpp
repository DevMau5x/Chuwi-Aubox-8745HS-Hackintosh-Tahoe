#include <IOKit/IOService.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <kern/clock.h>

class PhoenixXHCIDiag final : public IOService {
    OSDeclareDefaultStructors(PhoenixXHCIDiag)

    struct Ring {
        uint64_t previousDequeue;
        uint64_t busySince;
        uint64_t longestBusyNs;
        uint32_t dequeueChanges;
        uint32_t pendingSamples;
        uint32_t enabledSamples;
        uint32_t configuredSamples;
        bool haveDequeue;
    };

    static constexpr uint32_t ringCount = 3;
    static constexpr uint32_t samplePeriodUs = 5000;
    static constexpr uint64_t sampleDurationNs = 300ULL * 1000000000;
    static constexpr uint32_t poweredOn = 3;

    IOService *controller = nullptr;
    IOWorkLoop *workLoop = nullptr;
    IOMemoryMap *bar = nullptr;
    IOTimerEventSource *timer = nullptr;
    Ring rings[ringCount] {};
    uint64_t startNs = 0;
    uint64_t lastPublishNs = 0;
    uint64_t lastSampleNs = 0;
    uint64_t maxSampleGapNs = 0;
    uint32_t validSamples = 0;
    uint32_t skippedSamples = 0;

    static uint64_t nowNs();
    static void timerFired(OSObject *, IOTimerEventSource *);
    uint32_t read32(uint32_t offset) const;
    void sample(uint64_t now);
    void sampleRing(Ring &, uint32_t offset, uint64_t now);
    void publish(uint64_t elapsed, bool complete);

public:
    bool start(IOService *) override;
    void stop(IOService *) override;
};

OSDefineMetaClassAndStructors(PhoenixXHCIDiag, IOService)

uint64_t PhoenixXHCIDiag::nowNs()
{
    uint64_t ticks, ns;
    clock_get_uptime(&ticks);
    absolutetime_to_nanoseconds(ticks, &ns);
    return ns;
}

bool PhoenixXHCIDiag::start(IOService *provider)
{
    const auto *name = OSDynamicCast(OSString, getProperty("ControllerName"));
    if (!name || !name->isEqualTo(provider->getName()))
        return false;

    auto *pci = OSDynamicCast(IOPCIDevice, provider->getProvider());
    if (!pci) {
        IOLog("PhoenixXHCIDiag: %s has no PCI provider\n", provider->getName());
        return false;
    }

    auto pciProperty = [pci](const char *key) -> uint32_t {
        const auto *data = OSDynamicCast(OSData, pci->getProperty(key));
        uint32_t value = 0;
        if (data && data->getLength() == sizeof(value))
            memcpy(&value, data->getBytesNoCopy(), sizeof(value));
        return value;
    };
    const uint32_t vendor = pciProperty("vendor-id");
    const uint32_t device = pciProperty("device-id");
    if (vendor != 0x1022 || (device != 0x15b9 && device != 0x15c0)) {
        IOLog("PhoenixXHCIDiag: unsupported PCI ID %04x:%04x\n", vendor, device);
        return false;
    }
    if (!IOService::start(provider))
        return false;

    controller = provider;
    workLoop = provider->getWorkLoop();
    if (!workLoop) {
        IOLog("PhoenixXHCIDiag: %s work loop unavailable\n", provider->getName());
        return false;
    }
    bar = pci->mapDeviceMemoryWithRegister(kIOPCIConfigBaseAddress0);
    if (!bar) {
        IOLog("PhoenixXHCIDiag: %s BAR0 mapping unavailable\n", provider->getName());
        return false;
    }

    timer = IOTimerEventSource::timerEventSource(this, timerFired);
    if (!timer || workLoop->addEventSource(timer) != kIOReturnSuccess) {
        IOLog("PhoenixXHCIDiag: %s could not add sampling timer\n", provider->getName());
        OSSafeReleaseNULL(timer);
        OSSafeReleaseNULL(bar);
        return false;
    }

    startNs = lastPublishNs = nowNs();
    publish(0, false);
    if (timer->setTimeoutUS(samplePeriodUs) != kIOReturnSuccess) {
        IOLog("PhoenixXHCIDiag: %s could not arm sampling timer\n", provider->getName());
        workLoop->removeEventSource(timer);
        OSSafeReleaseNULL(timer);
        OSSafeReleaseNULL(bar);
        return false;
    }

    registerService();
    IOLog("PhoenixXHCIDiag: sampling %s\n", provider->getName());
    return true;
}

void PhoenixXHCIDiag::stop(IOService *provider)
{
    workLoop->removeEventSource(timer);
    timer->cancelTimeout();
    OSSafeReleaseNULL(timer);
    OSSafeReleaseNULL(bar);
    IOService::stop(provider);
}

uint32_t PhoenixXHCIDiag::read32(uint32_t offset) const
{
    const auto *base = reinterpret_cast<volatile const uint32_t *>(bar->getVirtualAddress());
    return base[offset / sizeof(uint32_t)];
}

void PhoenixXHCIDiag::timerFired(OSObject *owner, IOTimerEventSource *source)
{
    auto *diag = static_cast<PhoenixXHCIDiag *>(owner);
    const uint64_t now = nowNs();
    const uint64_t elapsed = now - diag->startNs;
    diag->sample(now);

    const bool complete = elapsed >= sampleDurationNs;
    if (complete || now - diag->lastPublishNs >= 1000000000) {
        diag->publish(elapsed, complete);
        diag->lastPublishNs = now;
    }
    if (!complete)
        source->setTimeoutUS(samplePeriodUs);
}

void PhoenixXHCIDiag::sample(uint64_t now)
{
    if (lastSampleNs && now - lastSampleNs > maxSampleGapNs)
        maxSampleGapNs = now - lastSampleNs;
    lastSampleNs = now;

    // Use Apple's work loop and skip any controller that is asleep or changing power state.
    if (!controller->isInactive() && controller->getPowerState() == poweredOn &&
        controller->getDesiredPowerState() == poweredOn && bar->getLength() >= 0x20) {
        const uint32_t maxInterrupters = (read32(0x04) >> 8) & 0x7ff;
        const uint32_t runtime = read32(0x18) & ~0x1fU;
        constexpr uint32_t required = 0x20 + ringCount * 0x20;
        if (runtime >= 0x20 && maxInterrupters >= ringCount &&
            bar->getLength() >= required && runtime <= bar->getLength() - required) {
            for (uint32_t i = 0; i < ringCount; ++i)
                sampleRing(rings[i], runtime + 0x20 + i * 0x20, now);
            ++validSamples;
            return;
        }
    }

    for (auto &ring : rings) {
        ring.haveDequeue = false;
        ring.busySince = 0;
    }
    ++skippedSamples;
}

void PhoenixXHCIDiag::sampleRing(Ring &ring, uint32_t offset, uint64_t now)
{
    const uint32_t iman = read32(offset);
    const uint32_t tableSize = read32(offset + 0x08) & 0xffff;
    const uint32_t high = read32(offset + 0x1c);
    const uint32_t low = read32(offset + 0x18);
    // Drop a sample if we straddled a change of ERDP's upper word.
    if (iman == UINT32_MAX || !tableSize || high != read32(offset + 0x1c)) {
        ring.haveDequeue = false;
        ring.busySince = 0;
        return;
    }

    ++ring.configuredSamples;
    if (iman & 1)
        ++ring.pendingSamples;
    if (iman & 2)
        ++ring.enabledSamples;

    const uint64_t dequeue = (static_cast<uint64_t>(high) << 32) | (low & ~0xfU);
    if (ring.haveDequeue && dequeue != ring.previousDequeue)
        ++ring.dequeueChanges;
    ring.previousDequeue = dequeue;
    ring.haveDequeue = true;

    const bool busy = (low & 8) != 0;
    if (busy && !ring.busySince)
        ring.busySince = now;
    if (busy && now - ring.busySince > ring.longestBusyNs)
        ring.longestBusyNs = now - ring.busySince;
    if (!busy)
        ring.busySince = 0;
}

void PhoenixXHCIDiag::publish(uint64_t elapsed, bool complete)
{
    auto addNumber = [](OSDictionary *dict, const char *key, uint64_t value) {
        auto *number = OSNumber::withNumber(value, 64);
        if (number) {
            dict->setObject(key, number);
            number->release();
        }
    };

    auto *summary = OSDictionary::withCapacity(8);
    if (!summary)
        return;
    summary->setObject("Complete", complete ? kOSBooleanTrue : kOSBooleanFalse);
    addNumber(summary, "ElapsedMs", elapsed / 1000000);
    addNumber(summary, "Samples", validSamples);
    addNumber(summary, "SkippedSamples", skippedSamples);
    addNumber(summary, "LongestSampleGapUs", maxSampleGapNs / 1000);

    const char *names[] = {"Ring0", "Ring1", "Ring2"};
    for (uint32_t i = 0; i < ringCount; ++i) {
        const auto &ring = rings[i];
        auto *result = OSDictionary::withCapacity(5);
        if (!result)
            continue;
        addNumber(result, "ConfiguredSamples", ring.configuredSamples);
        addNumber(result, "InterruptEnabledSamples", ring.enabledSamples);
        addNumber(result, "InterruptPendingSamples", ring.pendingSamples);
        addNumber(result, "DequeueChanges", ring.dequeueChanges);
        addNumber(result, "LongestObservedBusyUs", ring.longestBusyNs / 1000);
        summary->setObject(names[i], result);
        result->release();
    }

    setProperty("PhoenixXHCIDiagnostic", summary);
    summary->release();
}
