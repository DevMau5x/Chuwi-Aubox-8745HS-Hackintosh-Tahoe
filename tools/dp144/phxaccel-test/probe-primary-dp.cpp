#include "src/amd/phx_dmub_inbox.h"
#include "src/amd/phx_dp144_desktop.h"
#include "src/amd/phx_primary_link_trial.h"
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/IOMessage.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <unistd.h>

namespace {

constexpr uint32_t kPhxClient = 0x4e34384e;
constexpr uint32_t kHello = 0;
constexpr uint32_t kReadRegs = 2;
constexpr uint32_t kReadVram = 102;
constexpr uint32_t kWriteReg = 108;
constexpr uint32_t kWriteVram = 109;
constexpr uint64_t kFbMcBase = 0x8000000000;
constexpr uint64_t kInboxOffset = 0x02810000;
constexpr uint32_t kInboxSize = 0x2000;
constexpr uint32_t kDigBeControl = 0x5671;
constexpr uint32_t kDigBeEnable = 0x5672;
constexpr const char *kLock = "/private/var/run/aubox-usbc-menu.lock";
namespace primary = phxdp::primary;
namespace dmub = phxdmubinbox;
namespace dsc = phxdp::pattern144;
namespace desktop = phxdp::desktop144;
enum class Test { Stream, Hbr2, Hbr3 };

struct Hardware {
    io_connect_t connect = IO_OBJECT_NULL;
    kern_return_t error = KERN_SUCCESS;
    uint32_t auxReadback = 0;
    bool hasAuxReadback = false;
    bool allowTrial = false;
    bool allowPattern = false;
    bool allowDesktop = false;
    uint32_t digBeControl = 0;
};

bool recordStatus(Hardware &device, kern_return_t status) {
    if (status != KERN_SUCCESS && device.error == KERN_SUCCESS) device.error = status;
    return status == KERN_SUCCESS;
}

bool isTrialRegister(uint32_t reg) {
    switch (reg) {
    case primary::kStream: case primary::kLink: case primary::kInternal:
    case primary::kFraming: case primary::kPhy: case primary::kPattern:
    case primary::kPrbs: case primary::kScrambler: case kDigBeControl:
    case primary::kSteerFifo: case primary::kDigFifo:
    case primary::kMnControl: case primary::kN: case primary::kM:
    case dmub::kInbox1Wptr.addr:
        return true;
    default:
        return false;
    }
}

uint32_t readReg(void *context, uint32_t reg) {
    auto &device = *static_cast<Hardware *>(context);
    if (reg == phxdp::aux1::kData && device.hasAuxReadback) {
        device.hasAuxReadback = false;
        return device.auxReadback;
    }
    const uint64_t in[] = {reg, 1, 0xffffffff};
    uint32_t value = 0;
    size_t size = sizeof(value);
    const auto status = IOConnectCallMethod(device.connect, kReadRegs, in, 3, nullptr, 0, nullptr, nullptr, &value, &size);
    recordStatus(device, status);
    return value;
}

void writeReg(void *context, uint32_t reg, uint32_t value) {
    auto &device = *static_cast<Hardware *>(context);
    using namespace phxdp::aux1;
    if (reg != kSwControl && reg != kArb && reg != kInterrupt && reg != kData &&
        !(device.allowTrial && isTrialRegister(reg)) &&
        !(device.allowPattern && dsc::writableRegister(reg)) &&
        !(device.allowDesktop && desktop::writableRegister(reg))) {
        device.error = kIOReturnNotPermitted;
        return;
    }
    const uint64_t in[] = {reg, value};
    uint64_t result = 0;
    uint32_t count = 1;
    const auto status = IOConnectCallScalarMethod(device.connect, kWriteReg, in, 2, &result, &count);
    recordStatus(device, status);
    if (reg == kData && (value & 1) && status == KERN_SUCCESS) {
        // PhxBringup reads after writing. Reuse that indexed read to avoid a second FIFO access.
        device.auxReadback = static_cast<uint32_t>(result);
        device.hasAuxReadback = true;
    }
}

void delay(void *, unsigned microseconds) { usleep(microseconds); }

bool checkInboxOffset(Hardware &device, uint64_t offset) {
    if (device.allowTrial && offset >= kInboxOffset && offset < kInboxOffset + kInboxSize &&
        !(offset & 3)) return true;
    return recordStatus(device, kIOReturnNotPermitted);
}

uint32_t readVram(void *context, uint64_t offset) {
    auto &device = *static_cast<Hardware *>(context);
    if (!checkInboxOffset(device, offset)) return 0;
    const uint64_t in[] = {offset, 1};
    uint32_t value = 0;
    size_t size = sizeof(value);
    recordStatus(device, IOConnectCallMethod(device.connect, kReadVram, in, 2, nullptr, 0,
                                             nullptr, nullptr, &value, &size));
    return value;
}

void writeVram(void *context, uint64_t offset, uint32_t value) {
    auto &device = *static_cast<Hardware *>(context);
    if (!checkInboxOffset(device, offset)) return;
    const uint64_t in[] = {offset, value};
    recordStatus(device, IOConnectCallScalarMethod(device.connect, kWriteVram, in, 2, nullptr, nullptr));
}

void inboxDelay(void *, unsigned) { usleep(500); }

bool sendCommand(Hardware &device, const uint8_t (&command)[dmub::kCmdBytes], bool query = false) {
    const dmub::Io io{readReg, writeReg, readVram, writeVram, inboxDelay, &device};
    dmub::Inbox inbox;
    if (!dmub::ready(io) || dmub::locate(io, kFbMcBase, kInboxOffset + kInboxSize, &inbox) != dmub::Status::Ok ||
        inbox.vramOff != kInboxOffset || inbox.capacity != kInboxSize ||
        inbox.wrpt != inbox.rptr || inbox.wrpt >= inbox.capacity || inbox.wrpt % dmub::kCmdBytes ||
        device.error != KERN_SUCCESS) {
        std::fputs("DMCUB inbox is not ready and idle at the expected location.\n", stderr);
        return false;
    }
    const uint64_t reply = inbox.vramOff + inbox.wrpt;
    const auto status = dmub::send(io, inbox, command, 1000);
    if (status != dmub::Status::Ok || device.error != KERN_SUCCESS) {
        std::fprintf(stderr, "DMCUB: %s, IOKit 0x%x\n", dmub::name(status), device.error);
        return false;
    }
    if (!query) return true;
    const uint32_t header = readVram(&device, reply);
    std::printf("DMCUB query reply header: 0x%08x\n", header);
    return header == 0x0e000006 && device.error == KERN_SUCCESS;
}

bool phyCommand(void *context, primary::PhyAction action, uint8_t rate, uint8_t drive) {
    auto &device = *static_cast<Hardware *>(context);
    const bool enable = action == primary::PhyAction::On;
    const bool adjust = action == primary::PhyAction::LaneDrive;
    const uint32_t clock = action == primary::PhyAction::Off ? 0u : rate * 2700u;
    // Full-size DP is UNIPHY B, HPD2 and connector object 0x13 in this AuBox VBIOS.
    uint8_t command[dmub::kCmdBytes] = {0x80, 1, 0, 60, 1, static_cast<uint8_t>(action)};
    command[6] = drive;
    command[7] = enable || adjust ? 4 : 0;
    for (unsigned byte = 0; byte < 4; ++byte) command[8 + byte] = (clock >> (byte * 8)) & 0xff;
    command[12] = 2;
    command[13] = enable ? (device.digBeControl >> 8) & 0x7f : 0;
    command[14] = enable ? 0 : 0x13;
    command[15] = adjust ? 0xf6 : 0xf4;
    std::printf("PHY action %u, rate 0x%02x, drive 0x%02x, DIGFE 0x%02x\n",
                static_cast<unsigned>(action), rate, drive, command[13]);
    if (!sendCommand(device, command)) return false;
    if (!enable) return true;
    if (readReg(&device, kDigBeControl) != device.digBeControl)
        writeReg(&device, kDigBeControl, device.digBeControl);
    return (readReg(&device, kDigBeEnable) & 0x101) == 0x101 && device.error == KERN_SUCCESS;
}

void report(const char *message, uint32_t value) {
    std::fprintf(stderr, "%s (0x%x)\n", message, value);
}

bool capture(const phxdp::ScanoutIo &io);

bool verifyRate(primary::Trial &trial, uint8_t rate) {
    auto &device = *static_cast<Hardware *>(trial.registers.context);
    const uint32_t first = primary::read(trial, primary::kFrameCount);
    const auto sampleStart = std::chrono::steady_clock::now();
    bool locked = true;
    for (unsigned sample = 0; sample < 8; ++sample) {
        primary::delay(trial, 250000);
        locked = primary::validateLink(trial, rate) &&
                 (primary::read(trial, primary::kStream) & primary::kStreamActive) &&
                 primary::read(trial, 0x4fea) == 3999 && primary::read(trial, 0x4fef) == 2221 && locked;
    }
    const uint32_t frames = (primary::read(trial, primary::kFrameCount) - first) & 0xffffff;
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - sampleStart).count();
    const double hz = frames / seconds;
    const uint32_t m = primary::read(trial, primary::kM);
    const uint32_t expectedM = primary::mForRate(trial.m, rate);
    const uint32_t n = primary::read(trial, primary::kN);
    std::printf("Rate 0x%02x: link and stream %s, %u frames in %.2f s (%.1f Hz), M/N 0x%x/0x%x (expected M ~0x%x)\n",
                rate, locked ? "active" : "lost", frames, seconds, hz, m, n, expectedM);
    return locked && hz >= 57 && hz <= 63 && m + 128 >= expectedM &&
           m <= expectedM + 128 && n == trial.n && device.error == KERN_SUCCESS;
}

void logStream(const primary::Trial &trial, const char *phase) {
    std::printf("%s: stream 0x%x, link 0x%x, FE 0x%x, DIG FIFO 0x%x, steer FIFO 0x%x\n",
                phase, primary::read(trial, primary::kStream), primary::read(trial, primary::kLink),
                primary::read(trial, primary::kDigFeControl), primary::read(trial, primary::kDigFifo),
                primary::read(trial, primary::kSteerFifo));
}

bool prepare(Hardware &device, primary::Trial &trial) {
    if (!capture(trial.registers) || !primary::snapshot(trial) || device.error != KERN_SUCCESS) {
        std::fputs("The 4K60 baseline did not pass. No link change attempted.\n", stderr);
        return false;
    }
    device.digBeControl = readReg(&device, kDigBeControl);
    const uint32_t route = (device.digBeControl >> 8) & 0x7f;
    if (!route || (route & (route - 1)) || !(readReg(&device, 0x53dc) & 2) ||
        (readReg(&device, 0x53ec) & 2) || !(readReg(&device, primary::kLink) & primary::kTrained)) {
        report("Unexpected primary DP route", device.digBeControl);
        return false;
    }
    return verifyRate(trial, 0x14);
}

void protectRestoration() {
    std::signal(SIGINT, SIG_IGN);
    std::signal(SIGTERM, SIG_IGN);
    std::signal(SIGHUP, SIG_IGN);
}

bool runTrial(Hardware &device, Test test) {
    primary::Trial trial{{&device, readReg, writeReg, delay}, phyCommand, report};
    if (!prepare(device, trial)) return false;
    const uint8_t query[dmub::kCmdBytes] = {6, 0, 1, 14};
    if (test != Test::Stream && !sendCommand(device, query)) return false;

    protectRestoration();
    logStream(trial, "Before stream-only test");
    const bool blanked = primary::blankStream(trial);
    logStream(trial, "After blanking");
    const bool enabled = primary::enableStream(trial, 0x14);
    logStream(trial, "After resynchronizing FIFOs");
    if (!blanked || !enabled || !verifyRate(trial, 0x14)) {
        if (!primary::streamIs(trial, true)) primary::restoreStream(trial);
        std::fputs("The stream-only HBR2 check failed. The transmitter was left alone.\n", stderr);
        return false;
    }
    std::puts("PASS: HBR2 4K60 stream reactivated without transmitter commands.");
    if (test == Test::Stream) return true;

    std::puts("Retraining the existing four-lane HBR2 link.");
    const bool trained = primary::switchRate(trial, 0x14);
    logStream(trial, "After retraining HBR2");
    const bool sameRate = trained && verifyRate(trial, 0x14);
    if (sameRate && test == Test::Hbr2) return true;
    bool passed = false;
    if (sameRate) {
        std::puts("Trying four HBR3 lanes at the existing 4K60 timing.");
        passed = primary::switchRate(trial, 0x1e) && verifyRate(trial, 0x1e);
    }
    std::puts("Restoring four HBR2 lanes.");
    if (device.error != KERN_SUCCESS) report("Transport error before recovery", device.error);
    device.error = KERN_SUCCESS;
    if (!primary::switchRate(trial, 0x14) || !verifyRate(trial, 0x14)) {
        primary::restoreStream(trial);
        std::fputs("HBR2 restoration could not be verified.\n", stderr);
        return false;
    }
    std::puts("RESTORED: four HBR2 lanes at the original 4K60 timing.");
    if (passed) std::puts("PASS: verified the four-lane HBR3 link with the 4K60 image timing.");
    return passed;
}

bool verify144(primary::Trial &trial, bool desktopMode) {
    const auto &io = trial.registers;
    const uint32_t first = primary::read(trial, primary::kFrameCount);
    const auto sampleStart = std::chrono::steady_clock::now();
    for (unsigned sample = 0; sample < 4; ++sample) {
        primary::delay(trial, 500000);
        uint8_t sinkDsc = 0;
        if (!primary::validateLink(trial, dsc::kHbr3) || !dsc::fecActive(trial) ||
            !primary::receiverRead(&trial, 0x160, &sinkDsc, 1) || !(sinkDsc & 1) ||
            !(primary::read(trial, primary::kStream) & primary::kStreamActive) ||
            primary::read(trial, 0x4fea) != 4159 || primary::read(trial, 0x4fef) != 2221 ||
            (primary::read(trial, 0x5712) & 1) != 1 ||
            (primary::read(trial, 0x5721) & 0x10) != 0x10 ||
            (primary::read(trial, 0x4f24) & primary::read(trial, 0x4f27) & 0x1000) != 0x1000 ||
            (phxdp::scanout::read(io, phxdp::scanout::kOdmSources) & 0xffff0303) !=
                phxdp::auBox4k144Odm().dataSources) {
            std::puts("The live HBR3/FEC/DSC or timing checks failed.");
            return false;
        }
    }
    const uint32_t frames = (primary::read(trial, primary::kFrameCount) - first) & 0xffffff;
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - sampleStart).count();
    const double hz = frames / seconds;
    std::printf("4K144 %s: %u frames in %.2f s (%.1f Hz), HBR3 locked, FEC active, DSC enabled, M/N 0x%x/0x%x.\n",
                desktopMode ? "desktop" : "pattern", frames, seconds, hz, primary::read(trial, primary::kM),
                primary::read(trial, primary::kN));
    return hz >= 140 && hz <= 148;
}

void logDesktopPipes(const primary::Trial &trial, const char *phase) {
    std::printf("%s\n", phase);
    const uint32_t registers[] = {
        0x3ab3, 0x3ab4, 0x3abb, 0x3abc, 0x3adb, 0x3ae1, 0x3ae2, 0x3ae5, 0x3ae6,
        0x3d47, 0x3d48, 0x3d4f, 0x3d50, 0x3d6f, 0x3d75, 0x3d76, 0x3d79, 0x3d7a,
        0x9000, 0x9001, 0x9002, 0x9003, 0x900d, 0x9580,
        0x9060, 0x9061, 0x9062, 0x9063, 0x906d, 0x958c, 0x4d4c, 0x4e5a,
        0x4d14, 0x4e22, 0x4185, 0x45c6,
    };
    for (auto reg : registers) std::printf("  0x%04x = 0x%08x\n", reg, primary::read(trial, reg));
}

bool verifyDesktop(primary::Trial &trial, const desktop::State &saved) {
    for (unsigned attempt = 0; attempt < 5; ++attempt) {
        if (desktop::healthy(trial.registers, saved)) return true;
        primary::delay(trial, 1000);
    }
    std::printf("Split desktop check failed. HUBP0 0x%08x, HUBP3 0x%08x, DPG0 0x%08x, DPG3 0x%08x.\n",
                primary::read(trial, desktop::kHubpControl),
                primary::read(trial, desktop::kHubpControl + phxdp::scanout::kPipe3),
                primary::read(trial, desktop::kDpg0), primary::read(trial, desktop::kDpg3));
    return false;
}

constexpr const char *kPublishedMode = "debug.phxfb_primary_dp_mode";
constexpr const char *kDoubleBuffer = "debug.phxfb_dbuf";

bool getInt(const char *name, int &value) {
    size_t size = sizeof(value);
    return sysctlbyname(name, &value, &size, nullptr, 0) == 0 && size == sizeof(value);
}

bool setInt(const char *name, int value) {
    if (sysctlbyname(name, nullptr, nullptr, &value, sizeof(value)) == 0) return true;
    std::perror(name);
    return false;
}

uint64_t getFlips() {
    uint64_t value = 0;
    size_t size = sizeof(value);
    if (sysctlbyname("debug.phxfb_dbuf_flips", &value, &size, nullptr, 0) || size != sizeof(value)) return 0;
    return value;
}

volatile std::sig_atomic_t stopRequested = 0;

void requestStop(int) { stopRequested = 1; }

class ModePowerWatch {
public:
    bool start() {
        display = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("IODisplayWrangler"));
        if (!display || !displayAwake()) return false;
        root = IORegisterForSystemPower(this, &port, notification, &notifier);
        if (!root || !port) return false;
        source = IONotificationPortGetRunLoopSource(port);
        if (!source) return false;
        CFRunLoopAddSource(CFRunLoopGetCurrent(), source, kCFRunLoopDefaultMode);
        std::signal(SIGINT, requestStop);
        std::signal(SIGTERM, requestStop);
        std::signal(SIGHUP, requestStop);
        return true;
    }

    ~ModePowerWatch() {
        if (root && sleepPending) IOAllowPowerChange(root, sleepToken);
        if (source) CFRunLoopRemoveSource(CFRunLoopGetCurrent(), source, kCFRunLoopDefaultMode);
        if (notifier) IODeregisterForSystemPower(&notifier);
        if (root) IOServiceClose(root);
        if (port) IONotificationPortDestroy(port);
        if (display) IOObjectRelease(display);
    }

    static bool isDisplayAwake() {
        ModePowerWatch check;
        check.display = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("IODisplayWrangler"));
        return check.display && check.displayAwake();
    }

    bool active() {
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.25, false);
        if (sleepPending) std::puts("System sleep requested. Restoring 4K60 before acknowledging sleep.");
        const char *stopFile = std::getenv("PHX_DP144_STOP_FILE");
        if (sleepPending || stopRequested || (stopFile && access(stopFile, F_OK) == 0)) return false;
        if (displayAwake()) return true;
        std::puts("Display power changed. Restoring 4K60.");
        return false;
    }

private:
    static void notification(void *context, io_service_t, natural_t type, void *argument) {
        auto &watch = *static_cast<ModePowerWatch *>(context);
        const auto token = reinterpret_cast<intptr_t>(argument);
        if (type == kIOMessageCanSystemSleep) IOAllowPowerChange(watch.root, token);
        if (type == kIOMessageSystemWillSleep) {
            watch.sleepToken = token;
            watch.sleepPending = true;
        }
    }

    bool displayAwake() const {
        CFTypeRef property = IORegistryEntryCreateCFProperty(display, CFSTR("IOPowerManagement"),
                                                             kCFAllocatorDefault, 0);
        if (!property) return false;
        int state = 0;
        int maximum = 0;
        if (CFGetTypeID(property) == CFDictionaryGetTypeID()) {
            auto values = static_cast<CFDictionaryRef>(property);
            auto current = static_cast<CFNumberRef>(CFDictionaryGetValue(values, CFSTR("CurrentPowerState")));
            auto max = static_cast<CFNumberRef>(CFDictionaryGetValue(values, CFSTR("MaxPowerState")));
            if (current && CFGetTypeID(current) == CFNumberGetTypeID())
                CFNumberGetValue(current, kCFNumberIntType, &state);
            if (max && CFGetTypeID(max) == CFNumberGetTypeID())
                CFNumberGetValue(max, kCFNumberIntType, &maximum);
        }
        CFRelease(property);
        return maximum > 0 && state == maximum;
    }

    io_service_t display = IO_OBJECT_NULL;
    io_connect_t root = IO_OBJECT_NULL;
    io_object_t notifier = IO_OBJECT_NULL;
    IONotificationPortRef port = nullptr;
    CFRunLoopSourceRef source = nullptr;
    intptr_t sleepToken = 0;
    bool sleepPending = false;
};

bool run144(Hardware &device, bool checkOnly, bool desktopMode, bool publish, bool serve) {
    primary::Trial trial{{&device, readReg, writeReg, delay}, phyCommand, report};
    dsc::State saved;
    desktop::State planes;
    int reportedRefresh = 0;
    if (publish && (!getInt(kPublishedMode, reportedRefresh) || reportedRefresh != 60)) {
        std::puts("The PhxAccel candidate with 4K144 mode publication must be loaded at the 60 Hz baseline.");
        return false;
    }
    if (!prepare(device, trial)) return false;
    std::printf("Preflight: DISPCLK %.1f MHz, VTG 0x%08x, DSCCLK DTO 0x%08x, power 0x%08x/0x%08x\n",
                primary::read(trial, dsc::kDispClockCounter) / 10.0, primary::read(trial, dsc::kVtgControl),
                primary::read(trial, dsc::kDscClockDto), primary::read(trial, dsc::kDscDomain0Status),
                primary::read(trial, dsc::kDscDomain3Status));
    if (!dsc::snapshot(trial, saved) || device.error != KERN_SUCCESS) {
        std::puts("The known 4K60 baseline or unused DSC resources could not be verified.");
        return false;
    }
    if (desktopMode) {
        int dbuf = 1;
        if (!getInt(kDoubleBuffer, dbuf) || dbuf) {
            std::puts("Return PhxAccel to its firmware surface by setting debug.phxfb_dbuf=0 before the desktop trial.");
            return false;
        }
        if (!desktop::snapshot(trial.registers, planes) || device.error != KERN_SUCCESS) {
            std::printf("Linear desktop preflight failed. Address 0x%llx, pitch register %u, "
                        "HUBP0 0x%08x, HUBP3 0x%08x, DET0 0x%08x, DET3 0x%08x, compbuf 0x%08x, MPC3 0x%08x.\n",
                        static_cast<unsigned long long>(planes.desktop), planes.pitch,
                        primary::read(trial, desktop::kHubpControl),
                        primary::read(trial, desktop::kHubpControl + phxdp::scanout::kPipe3),
                        primary::read(trial, desktop::kDet0), primary::read(trial, desktop::kDet3),
                        primary::read(trial, desktop::kCompBuffer), primary::read(trial, 0x958c));
            const uint32_t registers[] = {
                0x3547, 0x397c, 0x397d, 0x3aa5, 0x3aa7, 0x3aa9, 0x3aaa,
                0x3ac9, 0x3ada, 0x3adb, 0x3d48, 0x3d6f,
            };
            for (auto reg : registers)
                std::printf("  0x%04x = 0x%08x\n", reg, primary::read(trial, reg));
            return false;
        }
    }
    if (checkOnly) {
        std::printf("PASS: baseline supports the temporary 4K144 %s trial.\n", desktopMode ? "desktop" : "pattern");
        return true;
    }
    const uint8_t query[dmub::kCmdBytes] = {6, 0, 1, 14};
    if (!sendCommand(device, query)) return false;
    if (desktopMode) logDesktopPipes(trial, "Original macOS framebuffer at 4K60.");

    ModePowerWatch powerWatch;
    if (serve) {
        if (!powerWatch.start()) {
            std::puts("Display power is off or sleep notification registration failed.");
            return false;
        }
    } else protectRestoration();
    std::puts("Starting the blue/green 4K144 DSC pattern.");
    const bool started = dsc::start(trial, saved);
    logStream(trial, "After programming 4K144");
    bool passed = started && device.error == KERN_SUCCESS;
    if (passed && desktopMode && !serve) {
        std::puts("Holding the blue/green pattern for four seconds before switching to the desktop.");
        passed = verify144(trial, false) && verify144(trial, false);
    }
    if (passed && desktopMode) {
        passed = desktop::start(trial.registers, planes, report);
        if (passed) {
            phxdp::compression::update(trial.registers, desktop::kDpg0, 0x71, 0);
            if (!serve) {
                std::puts("Showing the desktop on the left half and holding green on the right for four seconds.");
                primary::delay(trial, 4000000);
                logDesktopPipes(trial, "Left pattern switched off.");
            }
            phxdp::compression::update(trial.registers, desktop::kDpg3, 0x71, 0);
            primary::delay(trial, 100000);
            logDesktopPipes(trial, "Both patterns switched off.");
        } else {
            std::puts("The split desktop planes did not start.");
        }
    }
    bool published = false;
    uint64_t framesBefore = 0;
    const auto sampleStart = std::chrono::steady_clock::now();
    if (passed && publish) {
        published = setInt(kPublishedMode, 144);
        passed = published && setInt(kDoubleBuffer, 1) &&
                 getInt(kPublishedMode, reportedRefresh) && reportedRefresh == 144;
        if (passed) {
            framesBefore = getFlips();
            std::puts("PhxAccel has published 144 Hz. Measuring compositor buffer flips.");
        }
    }
    const unsigned samples = serve ? 1 : desktopMode ? 10 : 3;
    for (unsigned sample = 0; passed && sample < samples; ++sample)
        passed = verify144(trial, desktopMode) && (!desktopMode || verifyDesktop(trial, planes)) &&
                 device.error == KERN_SUCCESS;
    if (serve && passed) {
        std::puts("4K144 active. Waiting for display power, system sleep, or service stop.");
        while (passed && powerWatch.active()) {
            const bool routePresent = (primary::read(trial, 0x53dc) & 2) &&
                !(primary::read(trial, 0x5872) & 1);
            passed = routePresent && verifyDesktop(trial, planes) && device.error == KERN_SUCCESS;
        }
    }
    if (published) {
        const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - sampleStart).count();
        const uint64_t framesAfter = getFlips();
        const uint64_t flips = framesAfter >= framesBefore ? framesAfter - framesBefore : 0;
        std::printf("PhxAccel paired flips: %llu over %.2f seconds (%.1f/s).\n",
                    static_cast<unsigned long long>(flips), elapsed, flips / elapsed);
        const bool dbufOff = setInt(kDoubleBuffer, 0);
        bool home = false;
        for (unsigned i = 0; dbufOff && i < 10 && !home; ++i) {
            home = setInt(kPublishedMode, 0);
            if (!home) primary::delay(trial, 20000);
        }
        passed = passed && home && (serve || flips > 0);
    }
    if (device.error != KERN_SUCCESS) report("Transport error before 4K60 restoration", device.error);
    device.error = KERN_SUCCESS;
    std::puts("Restoring the original 4K60 scanout.");
    const bool planesRestored = desktop::stop(trial.registers, planes, report);
    const bool modeRestored = dsc::stop(trial, saved);
    const bool dppClockRestored = desktop::restoreDppClock(trial.registers, planes);
    if (!dppClockRestored) report("DPPCLK rollback failed", primary::read(trial, desktop::kDppClockCounter));
    const bool publicationRestored = !published || setInt(kPublishedMode, 60);
    const bool restored = planesRestored && modeRestored && dppClockRestored && publicationRestored &&
                          device.error == KERN_SUCCESS;
    logStream(trial, "After restoring 4K60");
    const bool baseline = verifyRate(trial, 0x14);
    std::printf("4K60 rollback: %s, DISPCLK %.1f MHz (baseline %.1f MHz).\n",
                restored && baseline ? "verified" : "not fully verified",
                primary::read(trial, dsc::kDispClockCounter) / 10.0, saved.dispClock / 10.0);
    return passed && restored && baseline;
}

bool restoreClock(Hardware &device) {
    primary::Trial trial{{&device, readReg, writeReg, delay}, phyCommand, report};
    dsc::State saved;
    if (!prepare(device, trial) || !dsc::snapshot(trial, saved) || device.error != KERN_SUCCESS) return false;
    if (dsc::clockNear(trial.registers, 5983)) return true;
    protectRestoration();
    const bool requested = dsc::requestDispClock(trial.registers, 599);
    dsc::resyncDio(trial.registers);
    const bool restored = requested && dsc::clockNear(trial.registers, 5983);
    std::printf("DISPCLK recovery: now %.1f MHz, SMU returned %u, response 0x%x.\n",
                primary::read(trial, dsc::kDispClockCounter) / 10.0,
                primary::read(trial, dsc::kSmuArgument), primary::read(trial, dsc::kSmuResponse));
    const bool baseline = verifyRate(trial, 0x14);
    return restored && baseline;
}

bool recoverHbr2(Hardware &device) {
    primary::Trial trial{{&device, readReg, writeReg, delay}, phyCommand, report};
    const uint32_t stream = primary::read(trial, primary::kStream);
    const uint32_t link = primary::read(trial, primary::kLink);
    const uint32_t fifo = primary::read(trial, primary::kDigFifo);
    const uint32_t steer = primary::read(trial, primary::kSteerFifo);
    std::printf("Before recovery: stream 0x%x, link 0x%x, DIG FIFO 0x%x, steer FIFO 0x%x\n",
                stream, link, fifo, steer);
    if (primary::read(trial, 0x4fea) != 3999 || primary::read(trial, 0x4fef) != 2221 ||
        (readReg(&device, kDigBeEnable) & 0x101) != 0x101 || !(link & primary::kTrained) ||
        !primary::validateLink(trial, 0x14) || device.error != KERN_SUCCESS) return false;
    trial.stream = 0x201;
    trial.mnControl = 0x100;
    trial.m = 0x7e65;
    trial.n = 0x8000;
    if (!(stream & primary::kStreamActive) && !primary::enableStream(trial, 0x14)) {
        report("HBR2 stream failed to reactivate", primary::read(trial, primary::kStream));
        return false;
    }
    return verifyRate(trial, 0x14);
}

bool capture(const phxdp::ScanoutIo &io) {
    constexpr uint32_t modeRegs[] = {0x4fea, 0x4fef, 0x4f8b, 0x56c8, 0x56cc, 0x64c0, 0x65d4};
    uint32_t before[sizeof(modeRegs) / sizeof(modeRegs[0])];
    for (unsigned i = 0; i < sizeof(before) / sizeof(before[0]); ++i) before[i] = readReg(io.context, modeRegs[i]);

    uint8_t caps[16], extended[16], dsc[16], link[2];
    const auto readDpcd = [&](uint32_t offset, uint8_t *data, size_t count) {
        if (!phxdp::aux1::native(io, offset, nullptr, data, count)) {
            std::fprintf(stderr, "DPCD read failed at 0x%05x\n", offset);
            return false;
        }
        std::printf("0x%05x:", offset);
        for (size_t i = 0; i < count; ++i) std::printf(" %02x", data[i]);
        std::putchar('\n');
        return true;
    };
    if (!readDpcd(0, caps, sizeof(caps)) || !(caps[14] & 0x80) ||
        !readDpcd(0x2200, extended, sizeof(extended)) ||
        !readDpcd(0x60, dsc, sizeof(dsc)) || !readDpcd(0x100, link, sizeof(link))) return false;

    for (unsigned i = 0; i < sizeof(before) / sizeof(before[0]); ++i) {
        if (before[i] != readReg(io.context, modeRegs[i])) {
            std::fprintf(stderr, "The active mode changed during the test (register 0x%05x).\n", modeRegs[i]);
            return false;
        }
    }
    if (extended[1] != 0x1e || (extended[2] & 0x1f) != 4 || !(dsc[0] & 1) ||
        link[0] != 0x14 || (link[1] & 0x1f) != 4 || before[0] != 3999 || before[1] != 2221 ||
        (before[4] & 0x10001) != 0x10001) {
        std::fprintf(stderr, "The attached display or active mode differs from the reference.\n");
        return false;
    }
    std::puts("PASS: four-lane HBR3 and DSC advertised; the live four-lane HBR2 4K60 stream stayed active.");
    return true;
}

} // namespace

int main(int argc, char **argv) {
    if (argc == 2 && std::strcmp(argv[1], "--display-awake") == 0)
        return ModePowerWatch::isDisplayAwake() ? 0 : 1;
    const bool stream = argc == 2 && std::strcmp(argv[1], "--stream-4k60") == 0;
    const bool hbr2 = argc == 2 && std::strcmp(argv[1], "--hbr2-retrain") == 0;
    const bool hbr3 = argc == 2 && std::strcmp(argv[1], "--hbr3-trial") == 0;
    const bool recover = argc == 2 && std::strcmp(argv[1], "--recover-hbr2") == 0;
    const bool pattern = argc == 2 && std::strcmp(argv[1], "--4k144-pattern") == 0;
    const bool checkPattern = argc == 2 && std::strcmp(argv[1], "--check-4k144-pattern") == 0;
    const bool serve = argc == 2 && std::strcmp(argv[1], "--4k144-desktop-service") == 0;
    const bool publish = serve || (argc == 2 && std::strcmp(argv[1], "--4k144-desktop-publish") == 0);
    const bool desktopMode = publish || (argc == 2 && std::strcmp(argv[1], "--4k144-desktop") == 0);
    const bool checkDesktop = argc == 2 && std::strcmp(argv[1], "--check-4k144-desktop") == 0;
    const bool clock = argc == 2 && std::strcmp(argv[1], "--restore-4k60-clock") == 0;
    if (argc != 1 && !stream && !hbr2 && !hbr3 && !recover && !pattern && !checkPattern && !desktopMode && !checkDesktop && !clock) return 2;
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    if (geteuid() != 0) {
        std::fputs("Run as root to access the PhxBringup debug transport.\n", stderr);
        return 2;
    }
    io_service_t service = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("PhxBringup"));
    if (service == IO_OBJECT_NULL) return 2;
    Hardware device;
    auto status = IOServiceOpen(service, mach_task_self(), kPhxClient, &device.connect);
    IOObjectRelease(service);
    if (status != KERN_SUCCESS) {
        std::fprintf(stderr, "Could not open PhxBringup: 0x%x\n", status);
        return 2;
    }
    const uint64_t in[] = {1, 1u << 8};
    uint64_t out[4];
    uint32_t count = 4;
    status = IOConnectCallScalarMethod(device.connect, kHello, in, 2, out, &count);
    bool passed = false;
    if (status == KERN_SUCCESS) {
        if (argc == 1) {
            passed = capture({&device, readReg, writeReg, delay});
        } else if (mkdir(kLock, 0700) == 0) {
            device.allowTrial = !checkPattern && !checkDesktop;
            device.allowPattern = pattern || desktopMode || clock;
            device.allowDesktop = desktopMode;
            const auto test = hbr3 ? Test::Hbr3 : hbr2 ? Test::Hbr2 : Test::Stream;
            if (recover) passed = recoverHbr2(device);
            else if (clock) passed = restoreClock(device);
            else if (pattern || checkPattern || desktopMode || checkDesktop)
                passed = run144(device, checkPattern || checkDesktop, desktopMode || checkDesktop, publish, serve);
            else passed = runTrial(device, test);
            rmdir(kLock);
        } else {
            std::perror("Cannot take the display operation lock");
        }
    }
    IOServiceClose(device.connect);
    if (device.error != KERN_SUCCESS || status != KERN_SUCCESS) {
        std::fprintf(stderr, "PhxBringup transport error: 0x%x\n", device.error != KERN_SUCCESS ? device.error : status);
        passed = false;
    }
    return passed ? 0 : 1;
}
