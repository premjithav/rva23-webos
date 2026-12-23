#include <fcntl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

static inline uint32_t rgba(uint8_t r, uint8_t g, uint8_t b) {
    return 0xFF000000U | ((uint32_t)b << 16) | ((uint32_t)g << 8) | r;
}

int main(void) {
    int fd = open("/dev/fb0", O_RDWR);
    if (fd < 0) { perror("open /dev/fb0"); return 1; }

    struct fb_var_screeninfo vinfo;
    struct fb_fix_screeninfo finfo;
    if (ioctl(fd, FBIOGET_VSCREENINFO, &vinfo) < 0 || ioctl(fd, FBIOGET_FSCREENINFO, &finfo) < 0) {
        perror("ioctl fb0"); close(fd); return 1;
    }

    size_t sz = finfo.smem_len;
    uint32_t *fb = (uint32_t *)mmap(NULL, sz, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (fb == MAP_FAILED) { perror("mmap"); close(fd); return 1; }

    uint32_t w = vinfo.xres, h = vinfo.yres, stride = finfo.line_length / 4;
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            uint8_t r = (uint8_t)(12 + (x * 24) / w);
            uint8_t g = (uint8_t)(18 + (y * 36) / h);
            uint8_t b = (uint8_t)(38 + ((x + y) * 52) / (w + h));
            if ((x % 32 == 0 || y % 32 == 0)) { r += 8; g += 10; b += 14; }
            fb[y * stride + x] = rgba(r, g, b);
        }
    }

    /* RISC-V accent bars (navy, gold, cyan) */
    for (uint32_t y = 380; y < 420; y++) {
        for (uint32_t x = 60; x < 240; x++) fb[y * stride + x] = rgba(36, 56, 132);
        for (uint32_t x = 240; x < 410; x++) fb[y * stride + x] = rgba(245, 180, 30);
        for (uint32_t x = 410; x < 580; x++) fb[y * stride + x] = rgba(56, 225, 255);
    }

    /* Border frame */
    for (uint32_t x = 24; x < w - 24; x++) {
        fb[24 * stride + x] = rgba(56, 225, 255);
        fb[(h - 25) * stride + x] = rgba(56, 225, 255);
    }
    for (uint32_t y = 24; y < h - 24; y++) {
        fb[y * stride + 24] = rgba(56, 225, 255);
        fb[y * stride + (w - 25)] = rgba(56, 225, 255);
    }

    munmap(fb, sz);
    close(fd);
    printf("fb-demo: drew %ux%u (%u bpp) to /dev/fb0\n", w, h, vinfo.bits_per_pixel);
    return 0;
}
