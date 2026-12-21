/*
 * fbshim-rpi.c — LD_PRELOAD shim for the Raspberry Pi 3B+ chroot port (Route B).
 *
 * rbp and its DirectFB layout are hard-wired to a 1280x800 16-bit framebuffer. The
 * Waveshare 7inch HDMI LCD (C) is natively 1024x600, so this shim presents a virtual
 * 1280x800 RGB565 /dev/fb0 to DirectFB (backed by a 2 MB shared-memory file) and a
 * background thread scales every frame to the real /dev/fb0 (1024x600, 16/24/32 bpp).
 *
 * It also blocks /dev/mem (rbp would otherwise poke i.MX6 registers) and turns the
 * resulting mmap(MAP_SHARED, fd=-1) into an anonymous private mapping, as required
 * by docs/PORTING.md route B.
 *
 * LD_PRELOAD order: fbshim-rpi.so MUST come before touchshim-rx3.so, because this
 * shim chains open/open64/ioctl/close/mmap to the next preloaded library (touchshim
 * handles touchshim's tsc2007/panel/udev fds). Active only inside rbp.
 *
 * Env: FBSHIM_DISABLE=1 (no virtual fb; still blocks /dev/mem),
 *      FBSHIM_REAL_DEV=/dev/fb0, FBSHIM_DEV=/dev/fb0,
 *      FBSHIM_W/FBSHIM_H (virtual size, default 1280/800),
 *      FBSHIM_SCALE_MS (default 40 = 25 fps), FBSHIM_VSYNC_MS (default 16 = ~60 fps pacing; 0 off),
 *      FBSHIM_FILTER=nearest|bilinear (default nearest),
 *      FBSHIM_LOG=1 (log to /root/wand/fbshim.log), FBSHIM_ALLOW_DEVMEM=1.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <pthread.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include "rbp_process.h"
#include "fbshim_scale.h"

#ifndef SYS_mmap2
#define SYS_mmap2 192
#endif
/* Avoid <sys/mman.h> from musl headers: musl's off_t is 64-bit, while rbp's glibc 2.13
 * mmap takes a 32-bit off_t and mmap64 a 64-bit one. Declare the exact ARM EABI ABIs. */
#define FBS_PROT_READ  0x1
#define FBS_PROT_WRITE 0x2
#define FBS_MAP_SHARED 0x1
#define FBS_MAP_PRIVATE 0x2
#define FBS_MAP_ANONYMOUS 0x20
#define FBS_MAP_FAILED ((void *)-1)
typedef long fbs_off_t;                      /* 32-bit long on ARM EABI = glibc 2.13 off_t */
#if __SIZEOF_LONG__ == 8
typedef long fbs_off64_t;
#else
typedef long long fbs_off64_t;
#endif
void *mmap(void *addr, size_t len, int prot, int flags, int fd, fbs_off_t off);
void *mmap64(void *addr, size_t len, int prot, int flags, int fd, fbs_off64_t off);

/* Linux framebuffer ioctls and 32-bit ARM ABI structs (include <linux/fb.h> layouts). */
typedef uint32_t u32;
typedef uint16_t u16;
struct fb_bitfield32 { u32 offset, length, msb_right; };
struct fb_var_screeninfo32 {
    u32 xres, yres, xres_virtual, yres_virtual, xoffset, yoffset;
    u32 bits_per_pixel, grayscale;
    struct fb_bitfield32 red, green, blue, transp;
    u32 nonstd, activate, height, width, accel_flags;
    u32 pixclock, left_margin, right_margin, upper_margin, lower_margin;
    u32 hsync_len, vsync_len, sync, vmode, rotate, colorspace;
    u32 reserved[4];
};
struct fb_fix_screeninfo32 {
    char id[16];
    unsigned long smem_start;
    u32 smem_len, type, type_aux, visual;
    u16 xpanstep, ypanstep, ywrapstep;
    u32 line_length;
    unsigned long mmio_start;
    u32 mmio_len, accel;
    u16 capabilities;
    u16 reserved[2];
};
#define FBIOGET_VSCREENINFO 0x4600
#define FBIOPUT_VSCREENINFO 0x4601
#define FBIOGET_FSCREENINFO 0x4602
#define FBIOGETCMAP         0x4604
#define FBIOPUTCMAP         0x4605
#define FBIOPAN_DISPLAY     0x4606
#define FBIOBLANK           0x4611
#define FBIOGET_VBLANK      0x80204612u
#define FBIO_WAITFORVSYNC   0x40044620u
struct fb_vblank32 { u32 flags, count, vcount, hcount, reserved[4]; };
#define FB_VBLANK_HAVE_COUNT 0x010
#define FB_TYPE_PACKED_PIXELS 0
#define FB_VISUAL_TRUECOLOR  2
#define FB_ACTIVATE_NOW      0

#define MAX_FAKE_FD 256

static int active, logon;
static int fake_enabled = 1;
static int fake_w = 1280, fake_h = 800;
static int fake_fds[MAX_FAKE_FD];
static int real_fd = -1;
static unsigned char *real_ptr;
static unsigned char *fake_ptr;
static fb_scale_dst_t real_dst;
static int scale_ms = 40, bilinear, scale_started, vsync_ms = 16;
static u32 vblank_count;
static int resolving;

static int (*r_open)(const char *, int, ...);
static int (*r_open64)(const char *, int, ...);
static int (*r_ioctl)(int, unsigned long, ...);
static int (*r_close)(int);
static void *(*r_mmap)(void *, size_t, int, int, int, fbs_off_t);
static void *(*r_mmap64)(void *, size_t, int, int, int, fbs_off64_t);

static int raw_open(const char *p, int fl, int mode) { return (int)syscall(SYS_openat, AT_FDCWD, p, fl, mode); }
static long raw_ioctl(int fd, unsigned long req, void *arg) { return syscall(SYS_ioctl, fd, req, arg); }

static void flog(const char *fmt, ...)
{
    if (!active) return;
    static int fd = -2;
    if (fd == -2) {
        fd = raw_open("/root/wand/fbshim.log", O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fd < 0) fd = raw_open("/tmp/fbshim.log", O_WRONLY | O_CREAT | O_APPEND, 0644);
    }
    if (fd < 0) return;
    char b[256];
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (n > 0) syscall(SYS_write, fd, b, n < (int)sizeof b ? n : (int)sizeof b - 1);
}

static void resolve_real(void)
{
    if (!r_open) r_open = (int (*)(const char *, int, ...))dlsym(RTLD_NEXT, "open");
    if (!r_open64) r_open64 = (int (*)(const char *, int, ...))dlsym(RTLD_NEXT, "open64");
    if (!r_ioctl) r_ioctl = (int (*)(int, unsigned long, ...))dlsym(RTLD_NEXT, "ioctl");
    if (!r_close) r_close = (int (*)(int))dlsym(RTLD_NEXT, "close");
    if (!r_mmap) r_mmap = (void *(*)(void *, size_t, int, int, int, fbs_off_t))dlsym(RTLD_NEXT, "mmap");
    if (!r_mmap64) r_mmap64 = (void *(*)(void *, size_t, int, int, int, fbs_off64_t))dlsym(RTLD_NEXT, "mmap64");
}

static void fill_var(struct fb_var_screeninfo32 *v)
{
    memset(v, 0, sizeof *v);
    v->xres = v->xres_virtual = (u32)fake_w;
    v->yres = v->yres_virtual = (u32)fake_h;
    v->bits_per_pixel = 16;
    v->red.offset = 11; v->red.length = 5;
    v->green.offset = 5; v->green.length = 6;
    v->blue.offset = 0; v->blue.length = 5;
    v->activate = FB_ACTIVATE_NOW;
    v->width = 154; v->height = 86;   /* Waveshare 7" active area, mm */
}

static void fill_fix(struct fb_fix_screeninfo32 *f)
{
    memset(f, 0, sizeof *f);
    strcpy(f->id, "rx3-rpi-fb");
    f->smem_start = 0;
    f->smem_len = (u32)(fake_w * fake_h * 2);
    f->type = FB_TYPE_PACKED_PIXELS;
    f->visual = FB_VISUAL_TRUECOLOR;
    f->line_length = (u32)(fake_w * 2);
}

static void real_fb_init(void)
{
    if (real_fd >= 0 || real_ptr) return;
    const char *dev = getenv("FBSHIM_REAL_DEV");
    if (!dev || !*dev) dev = "/dev/fb0";
    int fd = raw_open(dev, O_RDWR, 0);
    if (fd < 0) { flog("open real fb %s failed errno %d\n", dev, errno); return; }
    struct fb_var_screeninfo32 var;
    struct fb_fix_screeninfo32 fix;
    memset(&var, 0, sizeof var); memset(&fix, 0, sizeof fix);
    if (raw_ioctl(fd, FBIOGET_FSCREENINFO, &fix) != 0 || raw_ioctl(fd, FBIOGET_VSCREENINFO, &var) != 0) {
        flog("real fb ioctl failed errno %d\n", errno);
        syscall(SYS_close, fd);
        return;
    }
    int ll = (int)fix.line_length;
    if (ll <= 0) ll = (int)(var.xres_virtual * ((var.bits_per_pixel + 7) / 8));
    size_t need = (size_t)ll * var.yres_virtual;
    if (need < (size_t)ll * var.yres) need = (size_t)ll * var.yres;
    size_t maplen = need;   /* sufficient for the visible pixels; avoids bogus smem_len */
    long p = syscall(SYS_mmap2, 0, maplen, FBS_PROT_READ | FBS_PROT_WRITE, FBS_MAP_SHARED, fd, 0);
    if (p < 0 || p == -1) { flog("real fb mmap failed errno %d\n", errno); syscall(SYS_close, fd); return; }
    real_fd = fd;
    real_ptr = (unsigned char *)p;
    real_dst.w = (int)var.xres;
    real_dst.h = (int)var.yres;
    real_dst.line_length = ll;
    real_dst.bpp = (int)var.bits_per_pixel;
    real_dst.ro = (int)var.red.offset; real_dst.rl = (int)var.red.length;
    real_dst.go = (int)var.green.offset; real_dst.gl = (int)var.green.length;
    real_dst.bo = (int)var.blue.offset; real_dst.bl = (int)var.blue.length;
    real_dst.to = (int)var.transp.offset; real_dst.tl = (int)var.transp.length;
    flog("real fb %dx%d %dbpp line %d smem %u\n", real_dst.w, real_dst.h, real_dst.bpp, ll, fix.smem_len);
}

static void *scale_thread(void *arg)
{
    (void)arg;
    /* keep the scaler off rbp's real-time audio core (isolcpus / AUDIO_CPU, default 3) */
    {
        int ac = getenv("AUDIO_CPU") ? atoi(getenv("AUDIO_CPU")) : 3;
        if (ac >= 0 && ac < 31) {
            unsigned long mask = ~(1UL << ac);
            syscall(SYS_sched_setaffinity, 0, sizeof mask, &mask);
        }
    }
    for (;;) {
        usleep((useconds_t)scale_ms * 1000u);
        if (fake_ptr && real_ptr)
            fb_scale_rgb565((const unsigned short *)fake_ptr, fake_w, fake_h, real_ptr, &real_dst, bilinear);
    }
    return NULL;
}

static int open_fake_fb(void)
{
    if (!fake_enabled) { errno = ENODEV; return -1; }
    real_fb_init();
    if (!real_ptr) { errno = ENODEV; return -1; }
    char path[96];
    int fd = -1;
    const char *dirs[2] = { getenv("FBSHIM_SHM_DIR"), "/tmp" };
    if (!dirs[0] || !*dirs[0]) dirs[0] = "/dev/shm";
    for (int i = 0; i < 2 && fd < 0; i++) {
        for (int k = 0; k < 8 && fd < 0; k++) {
            snprintf(path, sizeof path, "%s/.rx3fb-%d-%d-%d", dirs[i], (int)getpid(), i, k);
            fd = raw_open(path, O_RDWR | O_CREAT | O_EXCL, 0600);
            if (fd < 0 && errno != EEXIST) break;
        }
        if (fd >= 0) {
            int sz = fake_w * fake_h * 2;
            if (syscall(SYS_ftruncate, fd, (long)sz) != 0) {
                flog("ftruncate fake fb failed errno %d\n", errno);
                syscall(SYS_close, fd); fd = -1; continue;
            }
            long p = syscall(SYS_mmap2, 0, (size_t)sz, FBS_PROT_READ | FBS_PROT_WRITE, FBS_MAP_SHARED, fd, 0);
            syscall(SYS_unlink, path);
            if (p < 0 || p == -1) {
                flog("mmap fake fb failed errno %d\n", errno);
                syscall(SYS_close, fd); fd = -1; continue;
            }
            fake_ptr = (unsigned char *)p;
            flog("fake fb %dx%d %dbpp fd %d path %s\n", fake_w, fake_h, 16, fd, path);
            if (!scale_started) {
                pthread_t t;
                if (pthread_create(&t, NULL, scale_thread, NULL) == 0) { pthread_detach(t); scale_started = 1; }
            }
        }
    }
    if (fd < 0) { errno = ENODEV; return -1; }
    if (fd >= MAX_FAKE_FD) { syscall(SYS_close, fd); errno = EMFILE; return -1; }
    fake_fds[fd] = 1;
    return fd;
}

static int fake_ioctl(unsigned long req, void *arg)
{
    switch (req) {
    case FBIOGET_VSCREENINFO:
        if (arg) fill_var((struct fb_var_screeninfo32 *)arg);
        return 0;
    case FBIOPUT_VSCREENINFO:
        /* Keep the virtual 1280x800 mode regardless of what DirectFB asks for. */
        if (arg) fill_var((struct fb_var_screeninfo32 *)arg);
        return 0;
    case FBIOGET_FSCREENINFO:
        if (arg) fill_fix((struct fb_fix_screeninfo32 *)arg);
        return 0;
    case FBIOPAN_DISPLAY:
        if (arg) fill_var((struct fb_var_screeninfo32 *)arg);
        return 0;
    case FBIOGET_VBLANK:
        if (arg) {
            struct fb_vblank32 *v = (struct fb_vblank32 *)arg;
            memset(v, 0, sizeof *v);
            v->flags = FB_VBLANK_HAVE_COUNT;
            v->count = ++vblank_count;
        }
        return 0;
    case FBIO_WAITFORVSYNC:
        if (vsync_ms > 0) usleep((useconds_t)vsync_ms * 1000u);   /* pace rbp to ~60 fps */
        return 0;
    case FBIOBLANK:
    case FBIOPUTCMAP:
        return 0;
    case FBIOGETCMAP:
        errno = ENOTTY;
        return -1;
    default:
        errno = ENOTTY;
        return -1;
    }
}

static int is_fb_path(const char *path)
{
    const char *dev = getenv("FBSHIM_DEV");
    if (!dev || !*dev) dev = "/dev/fb0";
    return path && strcmp(path, dev) == 0;
}

static int is_blocked_dev(const char *path)
{
    if (getenv("FBSHIM_ALLOW_DEVMEM") && atoi(getenv("FBSHIM_ALLOW_DEVMEM"))) return 0;
    return path && (strcmp(path, "/dev/mem") == 0 || strcmp(path, "/dev/kmem") == 0);
}

int open(const char *path, int flags, ...)
{
    mode_t mode = 0;
    if (flags & O_CREAT) { va_list ap; va_start(ap, flags); mode = (mode_t)va_arg(ap, int); va_end(ap); }
    if (active) {
        if (is_blocked_dev(path)) { errno = EACCES; return -1; }
        if (fake_enabled && is_fb_path(path)) return open_fake_fb();
    }
    resolve_real();
    if (r_open) return r_open(path, flags, mode);
    return raw_open(path, flags, (int)mode);
}

int open64(const char *path, int flags, ...)
{
    mode_t mode = 0;
    if (flags & O_CREAT) { va_list ap; va_start(ap, flags); mode = (mode_t)va_arg(ap, int); va_end(ap); }
    if (active) {
        if (is_blocked_dev(path)) { errno = EACCES; return -1; }
        if (fake_enabled && is_fb_path(path)) return open_fake_fb();
    }
    resolve_real();
    if (r_open64) return r_open64(path, flags, mode);
    if (r_open) return r_open(path, flags, mode);
    return raw_open(path, flags, (int)mode);
}

int ioctl(int fd, unsigned long req, ...)
{
    va_list ap; va_start(ap, req);
    void *arg = va_arg(ap, void *);
    va_end(ap);
    if (active && fd >= 0 && fd < MAX_FAKE_FD && fake_fds[fd]) return fake_ioctl(req, arg);
    resolve_real();
    if (r_ioctl) return r_ioctl(fd, req, arg);
    return (int)raw_ioctl(fd, req, arg);
}

int close(int fd)
{
    if (fd >= 0 && fd < MAX_FAKE_FD) fake_fds[fd] = 0;
    resolve_real();
    if (r_close) return r_close(fd);
    return (int)syscall(SYS_close, fd);
}

static void *manual_mmap(void *addr, size_t len, int prot, int flags, int fd, long long off)
{
    (void)fd;
    flags = (flags & ~FBS_MAP_SHARED) | FBS_MAP_PRIVATE | FBS_MAP_ANONYMOUS;
    long r = syscall(SYS_mmap2, addr, len, prot, flags, -1, (long)(off >> 12));
    if (r == -1) return FBS_MAP_FAILED;
    return (void *)r;
}

void *mmap(void *addr, size_t len, int prot, int flags, int fd, fbs_off_t off)
{
    if (active && fd == -1 && (flags & FBS_MAP_SHARED))
        return manual_mmap(addr, len, prot, flags, fd, (long long)off);
    if (!resolving) {
        resolving = 1;
        if (!r_mmap) r_mmap = (void *(*)(void *, size_t, int, int, int, fbs_off_t))dlsym(RTLD_NEXT, "mmap");
        resolving = 0;
    }
    if (r_mmap) return r_mmap(addr, len, prot, flags, fd, off);
    long r = syscall(SYS_mmap2, addr, len, prot, flags, fd, (long)(off >> 12));
    return r == -1 ? FBS_MAP_FAILED : (void *)r;
}

void *mmap64(void *addr, size_t len, int prot, int flags, int fd, fbs_off64_t off)
{
    if (active && fd == -1 && (flags & FBS_MAP_SHARED))
        return manual_mmap(addr, len, prot, flags, fd, (long long)off);
    if (!resolving) {
        resolving = 1;
        if (!r_mmap64) r_mmap64 = (void *(*)(void *, size_t, int, int, int, fbs_off64_t))dlsym(RTLD_NEXT, "mmap64");
        resolving = 0;
    }
    if (r_mmap64) return r_mmap64(addr, len, prot, flags, fd, off);
    if (r_mmap) return r_mmap(addr, len, prot, flags, fd, (fbs_off_t)off);
    long r = syscall(SYS_mmap2, addr, len, prot, flags, fd, (long)(off >> 12));
    return r == -1 ? FBS_MAP_FAILED : (void *)r;
}

__attribute__((constructor)) static void fbshim_init(void)
{
    active = rbp_process_check();
    if (!active) return;
    logon = getenv("FBSHIM_LOG") && atoi(getenv("FBSHIM_LOG"));
    fake_enabled = !(getenv("FBSHIM_DISABLE") && atoi(getenv("FBSHIM_DISABLE")));
    if (getenv("FBSHIM_W") && atoi(getenv("FBSHIM_W")) > 0) fake_w = atoi(getenv("FBSHIM_W"));
    if (getenv("FBSHIM_H") && atoi(getenv("FBSHIM_H")) > 0) fake_h = atoi(getenv("FBSHIM_H"));
    if (getenv("FBSHIM_SCALE_MS")) {
        int v = atoi(getenv("FBSHIM_SCALE_MS"));
        if (v < 1) v = 1;
        if (v > 2000) v = 2000;
        scale_ms = v;
    }
    if (getenv("FBSHIM_VSYNC_MS")) {
        int v = atoi(getenv("FBSHIM_VSYNC_MS"));
        if (v < 0) v = 0;
        if (v > 100) v = 100;
        vsync_ms = v;
    }
    const char *f = getenv("FBSHIM_FILTER");
    if (f && (strcmp(f, "bilinear") == 0 || strcmp(f, "1") == 0)) bilinear = 1;
    resolve_real();
    if (logon) flog("fbshim init: fake %dx%d scale %dms %s\n", fake_w, fake_h, scale_ms, bilinear ? "bilinear" : "nearest");
}
