// Probe the AuBox DCN 3.1.4 HPD3 / DDC4 path identified by the hot-plug test.
// Uses the PhxBringup debug ABI. Only sends capability/EDID transactions.
#include <IOKit/IOKitLib.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum {
    HPD3_STATUS = 0x53ec,
    AUX_CONTROL = 0x5464, AUX_SW_CONTROL, AUX_ARB_CONTROL,
    AUX_INT_CONTROL, AUX_SW_STATUS, AUX_SW_DATA = 0x546a,
    AUX_RX_CONTROL1 = 0x546f,
    DDC4_MASK = 0x5d9c, DDC4_ENABLE = 0x5d9e,
    GPIO_AUX_CONTROL5 = 0x5ddd,
};

static io_connect_t connection;

static bool read_register(uint32_t reg, uint32_t *value)
{
    uint64_t input[] = {reg, 1, UINT32_MAX};
    size_t size = sizeof(*value);
    kern_return_t rc = IOConnectCallMethod(connection, 2, input, 3, NULL, 0,
                                          NULL, NULL, value, &size);
    if (rc != KERN_SUCCESS)
        fprintf(stderr, "Read 0x%04x: IOKit 0x%x\n", reg, rc);
    return rc == KERN_SUCCESS && size == sizeof(*value);
}

static bool write_register(uint32_t reg, uint32_t value, uint64_t *readback)
{
    uint64_t input[] = {reg, value};
    uint64_t output;
    uint32_t count = 1;
    kern_return_t rc = IOConnectCallScalarMethod(connection, 108, input, 2, &output, &count);
    if (rc != KERN_SUCCESS || count != 1) {
        fprintf(stderr, "Write 0x%04x: IOKit 0x%x\n", reg, rc);
        return false;
    }
    if (readback)
        *readback = output;
    return true;
}

static bool wait_register(uint32_t reg, uint32_t mask, uint32_t expected, uint32_t *value)
{
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        if (!read_register(reg, value))
            return false;
        if ((*value & mask) == expected)
            return true;
        usleep(100);
    }
    fprintf(stderr, "Timed out waiting for register 0x%04x (last value 0x%08x)\n", reg, *value);
    return false;
}

// Explicit byte indices account for the installed kext reading back every write.
static int transfer(uint8_t command, uint8_t address, const uint8_t *payload,
                    unsigned length, uint8_t *data)
{
    uint8_t request[5] = {command << 4, 0, address};
    unsigned bytes = 3;
    if (length)
        request[bytes++] = (uint8_t)(length - 1);
    if (payload)
        request[bytes++] = *payload;

    uint32_t irq, status;
    if (!read_register(AUX_INT_CONTROL, &irq) ||
        !write_register(AUX_INT_CONTROL, (irq & 0x4444) | 2, NULL) ||
        !wait_register(AUX_SW_STATUS, 1, 0, &status))
        return -1;

    for (unsigned i = 0; i < bytes; ++i)
        if (!write_register(AUX_SW_DATA, 0x80000000u | (i << 16) | (request[i] << 8), NULL))
            return -1;
    if (!write_register(AUX_SW_CONTROL, (bytes << 16) | 1, NULL) ||
        !wait_register(AUX_SW_STATUS, 1, 1, &status))
        return -1;

    unsigned received = (status >> 24) & 31;
    if ((status & 0x00000380) || received == 0) {
        fprintf(stderr, "AUX command 0x%x: no valid reply (status 0x%08x)\n", command, status);
        return -1;
    }

    uint64_t reply;
    if (!write_register(AUX_SW_DATA, 0x80000001u, &reply))
        return -1;
    unsigned reply_code = (reply >> 12) & 15;
    if (reply_code == 2 || reply_code == 8)
        return 1;
    if (reply_code || received != (data ? length + 1 : 1)) {
        fprintf(stderr, "AUX command 0x%x: reply 0x%x, %u data bytes\n",
                command, reply_code, received - 1);
        return -1;
    }

    for (unsigned i = 0; data && i < length; ++i) {
        if (!write_register(AUX_SW_DATA, 0x80000001u | ((i + 1) << 16), &reply))
            return -1;
        data[i] = (uint8_t)(reply >> 8);
    }
    return 0;
}

static bool request(uint8_t command, uint8_t address, const uint8_t *payload,
                    unsigned length, uint8_t *data)
{
    for (unsigned attempt = 0; attempt < 8; ++attempt) {
        int result = transfer(command, address, payload, length, data);
        if (result <= 0)
            return result == 0;
        usleep(1000);
    }
    fprintf(stderr, "AUX command 0x%x: sink kept deferring\n", command);
    return false;
}

static bool probe_sink(void)
{
    uint8_t caps[16];
    if (!request(9, 0, NULL, sizeof(caps), caps))
        return false;
    printf("DPCD:");
    for (unsigned i = 0; i < sizeof(caps); ++i)
        printf(" %02x", caps[i]);
    printf("\nDP revision %u.%u, link-rate code 0x%02x, max lanes %u\n",
           caps[0] >> 4, caps[0] & 15, caps[1], caps[2] & 31);

    uint8_t edid[128], offset = 0;
    bool complete = request(4, 0x50, &offset, 1, NULL);
    for (unsigned i = 0; complete && i < sizeof(edid); i += 16)
        complete = request(i + 16 == sizeof(edid) ? 1 : 5, 0x50, NULL, 16, edid + i);
    if (!complete) {
        request(1, 0x50, NULL, 0, NULL);
        return false;
    }

    static const uint8_t header[] = {0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0};
    uint8_t checksum = 0;
    for (unsigned i = 0; i < sizeof(edid); ++i)
        checksum = (uint8_t)(checksum + edid[i]);
    if (memcmp(edid, header, sizeof(header)) || checksum) {
        fprintf(stderr, "EDID base block failed header or checksum validation\n");
        return false;
    }
    printf("EDID base block (valid, %u extension blocks advertised):\n", edid[126]);
    for (unsigned i = 0; i < sizeof(edid); ++i)
        printf("%02x%s", edid[i], i % 16 == 15 ? "\n" : " ");
    return true;
}

static bool probe(void)
{
    uint32_t hpd = 0, arb = 0;
    if (!read_register(HPD3_STATUS, &hpd))
        return false;
    printf("HPD3 status 0x%08x\n", hpd);
    if (!(hpd & 0x10)) {
        fprintf(stderr, "USB-C monitor is not asserting HPD3\n");
        return false;
    }
    if (!read_register(AUX_ARB_CONTROL, &arb) || (arb & 0x0101000c)) {
        fprintf(stderr, "AUX3 is busy (arbitration 0x%08x)\n", arb);
        return false;
    }

    struct {
        uint32_t reg, clear, set, saved;
    } settings[] = {
        {DDC4_ENABLE, 0x101, 0, 0},
        {DDC4_MASK, 0x101, 0x00011010, 0},
        {GPIO_AUX_CONTROL5, 0x00008000, 0, 0},
        {AUX_RX_CONTROL1, UINT32_MAX, 0x4510, 0},
        {AUX_CONTROL, 0x00710010, 0x01340001, 0},
    };
    unsigned applied = 0;
    bool ok = false;
    for (unsigned i = 0; i < sizeof(settings) / sizeof(*settings); ++i) {
        if (!read_register(settings[i].reg, &settings[i].saved))
            goto restore;
        uint32_t value = (settings[i].saved & ~settings[i].clear) | settings[i].set;
        printf("AUX setup 0x%04x: 0x%08x -> 0x%08x\n",
               settings[i].reg, settings[i].saved, value);
        ++applied;
        if (value != settings[i].saved && !write_register(settings[i].reg, value, NULL))
            goto restore;
    }
    if (write_register(AUX_ARB_CONTROL, (arb & 3) | 0x10000, NULL)) {
        if (wait_register(AUX_ARB_CONTROL, 0xc, 4, &arb))
            ok = probe_sink();
        if (!write_register(AUX_ARB_CONTROL, (arb & 3) | 0x20000, NULL))
            ok = false;
    }

restore:
    while (applied > 0) {
        --applied;
        uint32_t value = (settings[applied].saved & ~settings[applied].clear) | settings[applied].set;
        if (value != settings[applied].saved &&
            !write_register(settings[applied].reg, settings[applied].saved, NULL))
            ok = false;
    }
    return ok;
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    io_service_t service = IOServiceGetMatchingService(kIOMainPortDefault,
                                                      IOServiceMatching("PhxBringup"));
    if (!service) {
        fprintf(stderr, "PhxBringup is unavailable\n");
        return 1;
    }
    kern_return_t rc = IOServiceOpen(service, mach_task_self(), 0x4e34384e, &connection);
    IOObjectRelease(service);
    if (rc != KERN_SUCCESS) {
        fprintf(stderr, "Opening PhxBringup: IOKit 0x%x\n", rc);
        return 1;
    }
    uint64_t hello[] = {1, 0}, output[4];
    uint32_t count = 4;
    rc = IOConnectCallScalarMethod(connection, 0, hello, 2, output, &count);
    if (rc != KERN_SUCCESS)
        fprintf(stderr, "PhxBringup HELLO: IOKit 0x%x\n", rc);
    bool ok = rc == KERN_SUCCESS && probe();
    IOServiceClose(connection);
    return ok ? 0 : 1;
}
