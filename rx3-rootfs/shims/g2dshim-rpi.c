/*
 * g2dshim-rpi.c — stub replacement for Pioneer's i.MX libg2d.so on boards without
 * the Vivante G2D (Raspberry Pi 3B+). rbp only uses G2D for album-art scaling;
 * wrapping the whole API in failing/empty stubs makes rbp fall back to its
 * software path instead of touching missing i.MX6 registers. Built as a shared
 * library and installed over the rootfs libg2d.so* files by rx3-rpi/install.sh
 * (the originals are kept as *.pioneer).
 */

struct g2d_buf {
    void *buf_handle;
    void *buf_vaddr;
    int buf_paddr;
    int buf_size;
};

int g2d_open(void **handle)
{
    if (handle) *handle = 0;
    return -1;
}

int g2d_close(void *handle) { (void)handle; return -1; }
int g2d_make_current(void *handle, int type) { (void)handle; (void)type; return -1; }
int g2d_clear(void *handle, void *area) { (void)handle; (void)area; return -1; }
int g2d_blit(void *handle, void *src, void *dst) { (void)handle; (void)src; (void)dst; return -1; }
int g2d_copy(void *handle, struct g2d_buf d, struct g2d_buf s, int size)
{
    (void)handle; (void)d; (void)s; (void)size; return -1;
}
int g2d_multi_blit(void *handle, void *sp, int layers) { (void)handle; (void)sp; (void)layers; return -1; }
int g2d_query_hardware(void *handle, int type, int *available)
{
    (void)handle; (void)type; if (available) *available = 0; return 0;
}
int g2d_query_feature(void *handle, int feature, int *available)
{
    (void)handle; (void)feature; if (available) *available = 0; return 0;
}
int g2d_query_cap(void *handle, int cap, int *enable)
{
    (void)handle; (void)cap; if (enable) *enable = 0; return 0;
}
int g2d_enable(void *handle, int cap) { (void)handle; (void)cap; return -1; }
int g2d_disable(void *handle, int cap) { (void)handle; (void)cap; return -1; }
int g2d_cache_op(struct g2d_buf buf, int op) { (void)buf; (void)op; return -1; }

struct g2d_buf g2d_alloc(int size, int cacheable)
{
    struct g2d_buf b;
    (void)size; (void)cacheable;
    b.buf_handle = 0; b.buf_vaddr = 0; b.buf_paddr = 0; b.buf_size = 0;
    return b;
}

int g2d_free(struct g2d_buf buf) { (void)buf; return -1; }
int g2d_flush(void *handle) { (void)handle; return -1; }
int g2d_finish(void *handle) { (void)handle; return -1; }
int g2d_get_mem_info(void *handle, unsigned int *avail, unsigned int *total)
{
    (void)handle; if (avail) *avail = 0; if (total) *total = 0; return -1;
}
