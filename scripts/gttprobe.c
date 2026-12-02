/* gttprobe — measure the GTT (system) heap ceiling the kext enforces, in this process's own
 * PhxBringup client. Allocates non-device-local memory in fixed chunks until vkAllocateMemory
 * refuses, printing RADV's reported heap budget/usage as it goes.
 *
 * Hypothesis under test (docs/SLEEP.md): the display-cycle capture abort is the kext's GTT cap
 * (kGttCap) refusing every further system allocation regardless of size, after the Metal plugin
 * spills colour images into GTT unmanaged. If this probe refuses at ~kGttCap with plenty of VRAM
 * free, that mechanism is confirmed independently of WindowServer.
 *
 * Build: see build-gttprobe.sh. Run: VK_ICD_FILENAMES=/Library/GPUBundles/nvmtl/radeon_icd.json ./gttprobe
 * Everything allocated is freed before exit.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

static const char *vkerr(VkResult r) {
    switch (r) {
    case VK_SUCCESS: return "SUCCESS";
    case VK_ERROR_OUT_OF_HOST_MEMORY: return "OUT_OF_HOST_MEMORY";
    case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "OUT_OF_DEVICE_MEMORY";
    default: return "other";
    }
}

int main(int argc, char **argv) {
    const uint64_t chunk = (argc > 1 ? (uint64_t)strtoul(argv[1], NULL, 0) : 16ull) << 20;
    const int maxn = argc > 2 ? atoi(argv[2]) : 400;

    VkApplicationInfo ai = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "gttprobe",
                             .apiVersion = VK_API_VERSION_1_2 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai };
    VkInstance inst;
    VkResult r = vkCreateInstance(&ici, NULL, &inst);
    if (r) { printf("vkCreateInstance -> %s (%d)\n", vkerr(r), r); return 1; }

    uint32_t n = 0;
    vkEnumeratePhysicalDevices(inst, &n, NULL);
    if (!n) { printf("no physical device\n"); return 1; }
    VkPhysicalDevice pd[8]; if (n > 8) n = 8;
    vkEnumeratePhysicalDevices(inst, &n, pd);
    VkPhysicalDeviceProperties pp; vkGetPhysicalDeviceProperties(pd[0], &pp);
    printf("device: %s (%04x:%04x)\n", pp.deviceName, pp.vendorID, pp.deviceID);

    uint32_t qf = 0, found = 0;
    uint32_t nq = 0; vkGetPhysicalDeviceQueueFamilyProperties(pd[0], &nq, NULL);
    VkQueueFamilyProperties qp[16]; if (nq > 16) nq = 16;
    vkGetPhysicalDeviceQueueFamilyProperties(pd[0], &nq, qp);
    for (uint32_t i = 0; i < nq; i++) if (qp[i].queueFlags & VK_QUEUE_COMPUTE_BIT) { qf = i; found = 1; break; }
    if (!found) { printf("no compute queue\n"); return 1; }

    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qf,
                                    .queueCount = 1, .pQueuePriorities = &prio };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1,
                               .pQueueCreateInfos = &qci };
    VkDevice dev;
    r = vkCreateDevice(pd[0], &dci, NULL, &dev);
    if (r) { printf("vkCreateDevice -> %s (%d)\n", vkerr(r), r); return 1; }

    VkPhysicalDeviceMemoryBudgetPropertiesEXT bud = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT };
    VkPhysicalDeviceMemoryProperties2 mp2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, .pNext = &bud };
    vkGetPhysicalDeviceMemoryProperties2(pd[0], &mp2);
    VkPhysicalDeviceMemoryProperties mp = mp2.memoryProperties;

    printf("heaps:\n");
    for (uint32_t i = 0; i < mp.memoryHeapCount; i++)
        printf("  heap %u  %s  size %llu MB  budget %llu MB  usage %llu MB\n", i,
               (mp.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) ? "DEVICE_LOCAL" : "SYSTEM      ",
               (unsigned long long)(mp.memoryHeaps[i].size >> 20),
               (unsigned long long)(bud.heapBudget[i] >> 20),
               (unsigned long long)(bud.heapUsage[i] >> 20));

    /* a non-device-local type, the same choice the plugin's system fallback makes */
    int sys = -1, loc = -1;
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++) {
        int dl = (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) != 0;
        if (!dl && sys < 0) sys = (int)i;
        if (dl && loc < 0) loc = (int)i;
    }
    if (sys < 0) { printf("no system memory type\n"); return 1; }
    printf("using system type %d (heap %u), device-local type %d (heap %u)\n",
           sys, mp.memoryTypes[sys].heapIndex, loc, loc >= 0 ? mp.memoryTypes[loc].heapIndex : 0);

    VkDeviceMemory mem[4096]; int held = 0;
    uint64_t total = 0;
    printf("\nallocating %llu MB chunks of system memory:\n", (unsigned long long)(chunk >> 20));
    for (int i = 0; i < maxn && held < 4096; i++) {
        VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = chunk,
                                     .memoryTypeIndex = (uint32_t)sys };
        r = vkAllocateMemory(dev, &mai, NULL, &mem[held]);
        if (r) {
            printf("REFUSED at chunk %d: total %llu MB held, vkAllocateMemory -> %s (%d)\n",
                   i + 1, (unsigned long long)(total >> 20), vkerr(r), r);
            vkGetPhysicalDeviceMemoryProperties2(pd[0], &mp2);
            for (uint32_t h = 0; h < mp.memoryHeapCount; h++)
                printf("  at refusal: heap %u budget %llu MB usage %llu MB\n", h,
                       (unsigned long long)(bud.heapBudget[h] >> 20),
                       (unsigned long long)(bud.heapUsage[h] >> 20));
            /* does a tiny allocation fail too? that is the signature of a full pool, not of size */
            VkMemoryAllocateInfo tiny = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = 4096,
                                          .memoryTypeIndex = (uint32_t)sys };
            VkDeviceMemory tm;
            VkResult tr = vkAllocateMemory(dev, &tiny, NULL, &tm);
            printf("  4 KB system allocation at the same moment -> %s (%d)\n", vkerr(tr), tr);
            if (tr == VK_SUCCESS) vkFreeMemory(dev, tm, NULL);
            if (loc >= 0) {
                VkMemoryAllocateInfo lm = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = 16ull << 20,
                                            .memoryTypeIndex = (uint32_t)loc };
                VkDeviceMemory lmem;
                VkResult lr = vkAllocateMemory(dev, &lm, NULL, &lmem);
                printf("  16 MB DEVICE-LOCAL allocation at the same moment -> %s (%d)\n", vkerr(lr), lr);
                if (lr == VK_SUCCESS) vkFreeMemory(dev, lmem, NULL);
            }
            break;
        }
        held++; total += chunk;
        if ((i + 1) % 16 == 0) {
            vkGetPhysicalDeviceMemoryProperties2(pd[0], &mp2);
            printf("  %4d chunks, %5llu MB held; system heap usage %llu MB / budget %llu MB\n", i + 1,
                   (unsigned long long)(total >> 20),
                   (unsigned long long)(bud.heapUsage[mp.memoryTypes[sys].heapIndex] >> 20),
                   (unsigned long long)(bud.heapBudget[mp.memoryTypes[sys].heapIndex] >> 20));
        }
    }
    if (held == maxn) printf("no refusal within %d chunks (%llu MB)\n", maxn, (unsigned long long)(total >> 20));

    for (int i = 0; i < held; i++) vkFreeMemory(dev, mem[i], NULL);
    printf("freed %d allocations\n", held);
    vkDestroyDevice(dev, NULL);
    vkDestroyInstance(inst, NULL);
    return 0;
}