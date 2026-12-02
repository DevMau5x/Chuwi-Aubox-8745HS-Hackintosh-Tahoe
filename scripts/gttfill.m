// gttfill: drive the Metal plugin's image allocation until the system (GTT) pool refuses, and check
// that the fix rescues into VRAM instead of returning a nil texture. Private textures go through
// nvmtl_vk_alloc_image_mem, the patched function. Runs in its own PhxBringup client, so WindowServer
// is not involved. Watch /tmp/nvmtl.log for "took VRAM below the soft headroom".
#import <Metal/Metal.h>
#import <Foundation/Foundation.h>

int main(int argc, char **argv) {
    @autoreleasepool {
        const int W = argc > 1 ? atoi(argv[1]) : 4096;
        const int H = argc > 2 ? atoi(argv[2]) : 2160;
        const int MAXN = argc > 3 ? atoi(argv[3]) : 140;
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (!dev) { fprintf(stderr, "no Metal device\n"); return 1; }
        printf("device: %s\n", dev.name.UTF8String);
        const double mb = (double)W * H * 4 / 1048576.0;
        printf("allocating %dx%d BGRA private colour textures (%.1f MB each), up to %d\n", W, H, mb, MAXN);

        NSMutableArray *keep = [NSMutableArray array];
        int nils = 0;
        for (int i = 0; i < MAXN; i++) {
            MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                       width:W height:H mipmapped:NO];
            d.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
            d.storageMode = MTLStorageModePrivate;
            id<MTLTexture> t = [dev newTextureWithDescriptor:d];
            if (!t) {
                nils++;
                printf("NIL texture at #%d (%.0f MB held) - the abort condition\n", i + 1, (i * mb));
                break;
            }
            [keep addObject:t];
            if ((i + 1) % 10 == 0) printf("  %3d textures, %.0f MB held\n", i + 1, (i + 1) * mb);
        }
        printf("held %lu textures (%.0f MB), %d nil\n", (unsigned long)keep.count, keep.count * mb, nils);
        [keep removeAllObjects];
        printf("released\n");
        return nils ? 2 : 0;
    }
}