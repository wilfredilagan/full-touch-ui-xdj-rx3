/*
 * fbshim_scale.h — RGB565 framebuffer downscaler shared by fbshim-rpi.c and its tests.
 * Source: rbp's 1280x800 RGB565 virtual framebuffer. Destination: the real Pi framebuffer
 * (normally 1024x600 RGB565, but any size/16-24-32 bpp layout with fb bitfields works).
 * Integer-only, no libc calls beyond memcpy, so it builds against the RX3 glibc 2.13.
 */
#ifndef FBSHIM_SCALE_H
#define FBSHIM_SCALE_H

#include <string.h>

typedef struct {
    int w, h;
    int line_length;
    int bpp;                         /* 16, 24 or 32 */
    int ro, go, bo, to;              /* bit offsets of red/green/blue/transp */
    int rl, gl, bl, tl;              /* bit lengths */
} fb_scale_dst_t;

static unsigned char fbs_lut5[32], fbs_lut6[64];
static int fbs_lut_ready;

static void fbs_scale_init(void)
{
    if (fbs_lut_ready) return;
    for (int i = 0; i < 32; i++) fbs_lut5[i] = (unsigned char)((i * 255 + 15) / 31);
    for (int i = 0; i < 64; i++) fbs_lut6[i] = (unsigned char)((i * 255 + 31) / 63);
    fbs_lut_ready = 1;
}

static void fbs_store_px(const fb_scale_dst_t *d, unsigned char *row, int x, unsigned int r, unsigned int g, unsigned int b)
{
    unsigned int v;
    if (d->bpp == 16 && d->ro == 11 && d->rl == 5 && d->go == 5 && d->gl == 6 && d->bo == 0 && d->bl == 5) {
        ((unsigned short *)row)[x] = (unsigned short)(((r & 0xf8u) << 8) | ((g & 0xfcu) << 3) | (b >> 3));
        return;
    }
    if (d->bpp == 16) {
        unsigned int rv = d->rl >= 31 ? r : (r * ((1u << d->rl) - 1u) + 127u) / 255u;
        unsigned int gv = d->gl >= 31 ? g : (g * ((1u << d->gl) - 1u) + 127u) / 255u;
        unsigned int bv = d->bl >= 31 ? b : (b * ((1u << d->bl) - 1u) + 127u) / 255u;
        v = (rv << d->ro) | (gv << d->go) | (bv << d->bo);
        if (d->tl == 8 && d->to < 32) v |= 255u << d->to;
        ((unsigned short *)row)[x] = (unsigned short)v;
    } else if (d->bpp == 32) {
        unsigned int rv = d->rl >= 31 ? r : (r * ((1u << d->rl) - 1u) + 127u) / 255u;
        unsigned int gv = d->gl >= 31 ? g : (g * ((1u << d->gl) - 1u) + 127u) / 255u;
        unsigned int bv = d->bl >= 31 ? b : (b * ((1u << d->bl) - 1u) + 127u) / 255u;
        v = (rv << d->ro) | (gv << d->go) | (bv << d->bo);
        if (d->tl == 8 && d->to < 32) v |= 255u << d->to;
        ((unsigned int *)row)[x] = v;
    } else if (d->bpp == 24) {
        unsigned int rv = d->rl >= 31 ? r : (r * ((1u << d->rl) - 1u) + 127u) / 255u;
        unsigned int gv = d->gl >= 31 ? g : (g * ((1u << d->gl) - 1u) + 127u) / 255u;
        unsigned int bv = d->bl >= 31 ? b : (b * ((1u << d->bl) - 1u) + 127u) / 255u;
        v = (rv << d->ro) | (gv << d->go) | (bv << d->bo);
        row[x * 3 + 0] = (unsigned char)(v & 0xff);
        row[x * 3 + 1] = (unsigned char)((v >> 8) & 0xff);
        row[x * 3 + 2] = (unsigned char)((v >> 16) & 0xff);
    }
}

static void fb_scale_rgb565(const unsigned short *src, int sw, int sh,
                            unsigned char *dst, const fb_scale_dst_t *d, int bilinear)
{
    if (!src || !dst || sw <= 0 || sh <= 0 || d->w <= 0 || d->h <= 0) return;
    fbs_scale_init();
    const int dw = d->w, dh = d->h;

    if (!bilinear) {
        for (int y = 0; y < dh; y++) {
            int sy = (int)(((long)y * sh) / dh);
            if (sy < 0) sy = 0; else if (sy >= sh) sy = sh - 1;
            const unsigned short *srow = src + (long)sy * sw;
            unsigned char *drow = dst + (long)y * d->line_length;
            for (int x = 0; x < dw; x++) {
                int sx = (int)(((long)x * sw) / dw);
                if (sx < 0) sx = 0; else if (sx >= sw) sx = sw - 1;
                unsigned short p = srow[sx];
                unsigned int r = fbs_lut5[(p >> 11) & 0x1f];
                unsigned int g = fbs_lut6[(p >> 5) & 0x3f];
                unsigned int b = fbs_lut5[p & 0x1f];
                fbs_store_px(d, drow, x, r, g, b);
            }
        }
        return;
    }

    /* Bilinear with 8 fractional bits; two source rows per destination row. */
    for (int y = 0; y < dh; y++) {
        long fy = (((long)(2 * y + 1) * sh * 128) / dh) - 128;
        if (fy < 0) fy = 0;
        long fymax = ((long)(sh - 1)) << 8;
        if (fy > fymax) fy = fymax;
        int y0 = (int)(fy >> 8), y1 = y0 + 1;
        int fyf = (int)(fy & 255);
        if (y1 >= sh) { y1 = sh - 1; fyf = 0; }
        const unsigned short *r0 = src + (long)y0 * sw;
        const unsigned short *r1 = src + (long)y1 * sw;
        unsigned char *drow = dst + (long)y * d->line_length;
        int nfy = 256 - fyf;
        for (int x = 0; x < dw; x++) {
            long fx = (((long)(2 * x + 1) * sw * 128) / dw) - 128;
            if (fx < 0) fx = 0;
            long fxmax = ((long)(sw - 1)) << 8;
            if (fx > fxmax) fx = fxmax;
            int x0 = (int)(fx >> 8), x1 = x0 + 1;
            int fxf = (int)(fx & 255);
            if (x1 >= sw) { x1 = sw - 1; fxf = 0; }
            int nfx = 256 - fxf;
            unsigned short p00 = r0[x0], p10 = r0[x1], p01 = r1[x0], p11 = r1[x1];
            int rt = (((p00 >> 11) & 0x1f) * nfx + ((p10 >> 11) & 0x1f) * fxf) >> 8;
            int gt = (((p00 >> 5) & 0x3f) * nfx + ((p10 >> 5) & 0x3f) * fxf) >> 8;
            int bt = ((p00 & 0x1f) * nfx + (p10 & 0x1f) * fxf) >> 8;
            int rb = (((p01 >> 11) & 0x1f) * nfx + ((p11 >> 11) & 0x1f) * fxf) >> 8;
            int gb = (((p01 >> 5) & 0x3f) * nfx + ((p11 >> 5) & 0x3f) * fxf) >> 8;
            int bb = ((p01 & 0x1f) * nfx + (p11 & 0x1f) * fxf) >> 8;
            int r5 = (rt * nfy + rb * fyf) >> 8;
            int g6 = (gt * nfy + gb * fyf) >> 8;
            int b5 = (bt * nfy + bb * fyf) >> 8;
            if (r5 < 0) r5 = 0; else if (r5 > 31) r5 = 31;
            if (g6 < 0) g6 = 0; else if (g6 > 63) g6 = 63;
            if (b5 < 0) b5 = 0; else if (b5 > 31) b5 = 31;
            fbs_store_px(d, drow, x, fbs_lut5[r5], fbs_lut6[g6], fbs_lut5[b5]);
        }
    }
}

#endif
