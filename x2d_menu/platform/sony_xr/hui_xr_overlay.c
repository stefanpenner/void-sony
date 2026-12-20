/*
 * hui_xr_overlay.c — Sony A1 II (ILCE-1M2, fw 4.00) RAM-Only HUI Overlay Runtime
 *
 * Compiled together with x2d_menu/core/ sources into /tmp_wbshd/libHuiOverlay.so
 * (staged in RAM disk, loaded with RTLD_NOW | RTLD_GLOBAL | RTLD_NODELETE by
 * libJit_xr_hui_install.so).
 *
 * Display / OSD Support (verified against libObj.so):
 *   - Supports BOTH native 1024x682 AND A1 II's 640x480 hardware OSD plane
 *     (hardware-scaled by Sony's display engine to the 1024x682 rear LCD).
 *   - Uses area-averaged box-filtered downscaling from the internal 1024x682
 *     ARGB8888 framebuffer to 640x480 so anti-aliased Avenir Next typography
 *     and 1px hairlines remain crisp without nearest-neighbor aliasing.
 *   - Supports BMP_PixelFormat fmt=1 (RGBA4444, 16bpp) and fmt=2 (RGBA8888, 32bpp)
 *     plus ARGB8888 fallback, auto-detected via GRM_bitmapGetFormat().
 *   - Auto-maps incoming ds_event touch (x, y) from 640x480 or 1024x682 space.
 *
 * SAFETY (AGENTS.md):
 *   - Strictly RAM-only. Zero writes to flash, /etc, /setting, Backup.bin, or media.
 *   - NEVER calls Backup_write* or any card format/partition tool.
 *   - Live camera setting writes are gated behind HUI_ENABLE_LIVE_WRITES (default 0)
 *     until the read-only recon probe confirms exact live enum values on hardware.
 *   - Cleanly detaches OSD lock and hides overlay when hui_xr_shutdown() is called.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "hui_body_addrs.h"
#include "../../core/hui_types.h"
#include "../../core/hui_backend.h"
#include "../../core/hui_state.h"
#include "../../core/hui_input.h"
#include "../../core/hui_render.h"
#ifndef HUI_ENABLE_LINK
#define HUI_ENABLE_LINK 1
#endif
#if HUI_ENABLE_LINK
#include "hui_link_tcb.h"
#endif

#ifndef HUI_ENABLE_LIVE_WRITES
#define HUI_ENABLE_LIVE_WRITES 0
#endif

#ifndef HUI_ENABLE_TRACE
#define HUI_ENABLE_TRACE 0
#endif

/* Dynamic symbol resolution (provided by libdl in host im.elf process) */
extern void *dlsym(void *handle, const char *symbol);

/* ------------------------------------------------------------------ libObj.so GRM & GraphicsEngine API */
typedef int32_t  (*pfn_grm_get_on_bmp)(void **out_bmp);
typedef int32_t  (*pfn_grm_lock_swap)(void);
typedef int32_t  (*pfn_grm_unlock_swap)(void);
typedef int32_t  (*pfn_grm_bmp_get_fmt)(void *bmp, int32_t *out_fmt);
typedef int32_t  (*pfn_grm_bmp_get_size)(void *bmp, size_t *out_sz);
typedef int32_t  (*pfn_grm_bmp_get_rowpx)(void *bmp, int16_t *out_rowpx);
typedef int32_t  (*pfn_grm_bmp_get_rect)(void *bmp, void **out_rect);
typedef int32_t  (*pfn_grm_bmp_wlock)(void *bmp, int32_t flags, void **out_ptr);
typedef int32_t  (*pfn_grm_bmp_wunlock)(void *bmp);
typedef void    *(*pfn_gfx_get_inst)(void);
typedef uint16_t (*pfn_gfx_get_u16)(void *self);
typedef void     (*pfn_gfx_draw_fb)(void *self);
typedef void    *(*pfn_grm_singleton)(void);
typedef void     (*pfn_grm_set_freeze)(void *grm, int freeze);
typedef void     (*pfn_grm_present)(void *grm, int swap, void *rect);

/* appFw.so read-only getter prototypes */
typedef uint32_t *(*pfn_sysmode_acc)(void);
typedef uint32_t  (*pfn_u32_void)(void);
typedef uint32_t  (*pfn_u32_u32)(uint32_t);
typedef void     *(*pfn_void_ptr_void)(void);
typedef void      (*pfn_osd_hide_cp)(void *sender, int32_t mode);
#if HUI_ENABLE_LIVE_WRITES
typedef void      (*pfn_api_void)(void *api);
typedef void      (*pfn_api_i32)(void *api, int32_t val);
typedef void      (*pfn_api_i32_i32)(void *api, int32_t a, int32_t b);
typedef void      (*pfn_vdf_call)(const void *in, int32_t *out_err);
#endif

typedef struct {
    bool     initialized;
    bool     shutting_down;
    uint64_t appfw_base;
    bool     appfw_guards_ok;

    /* Resolved libObj.so GRM/GraphicsEngine pointers */
    pfn_grm_get_on_bmp    grm_get_on_bmp;
    pfn_grm_lock_swap     grm_lock_swap;
    pfn_grm_unlock_swap   grm_unlock_swap;
    pfn_grm_bmp_get_fmt   grm_bmp_get_fmt;
    pfn_grm_bmp_get_size  grm_bmp_get_size;
    pfn_grm_bmp_get_rowpx grm_bmp_get_rowpx;
    pfn_grm_bmp_get_rect  grm_bmp_get_rect;
    pfn_grm_bmp_wlock     grm_bmp_wlock;
    pfn_grm_bmp_wunlock   grm_bmp_wunlock;
    pfn_gfx_get_inst      gfx_get_inst;
    pfn_gfx_get_u16       gfx_get_w;
    pfn_gfx_get_u16       gfx_get_h;
    pfn_gfx_draw_fb       gfx_draw_fb;
    pfn_grm_singleton     grm_singleton;
    pfn_grm_set_freeze    grm_set_freeze;
    pfn_grm_set_freeze    grm_set_visible;
    pfn_grm_present       grm_present;

    /* Live detected OSD dimensions & format (defaults to A1 II hardware 640x480 RGBA4444) */
    int    osd_w;
    int    osd_h;
    int    osd_fmt;

    /* Cached GRM OSD bitmap geometry (avoids 7 cross-DSO libObj.so calls per frame!) */
    void  *cached_bmp;
    int    cached_w;
    int    cached_h;
    int    cached_stride;
    int    cached_fmt;
    size_t cached_bytes;
} xr_runtime_t;

/* Static zero-malloc buffers in BSS (zero ELF binary size overhead!):
 *   g_fb         : 600 KB native 640x480 RGBA4444 render surface (exact A1 II OSD pixel format!)
 *   g_osd16_prev : 600 KB previous RGBA4444 frame for zero-conversion 64-bit span-diff blitting to /dev/mem */
static hui_pixel_t    g_fb[HUI_WIDTH * HUI_HEIGHT];
static uint16_t       g_osd16_prev[HUI_BODY_OSD_PLANE_WIDTH * HUI_BODY_OSD_PLANE_HEIGHT];
static bool           g_osd16_valid = false;
static hui_state_t    g_hui;
static xr_runtime_t   g_rt;

typedef struct {
    volatile uint8_t open_flag;
    uint8_t          _pad[7];
    uint64_t         input_fn;
    uint64_t         touch_fn;
    uint64_t         shutdown_fn;
} hui_tramp_ctx_t;

static hui_tramp_ctx_t g_tramp_ctx = { 0, {0}, 0, 0, 0 };

/* Snapshot of last rendered frame for airtight partial dirty-rect rendering */
typedef struct {
    bool               valid;
    hui_modal_t        modal;
    hui_tab_t          active_tab;
    hui_setting_id_t   picker_setting;
    bool               wb_tint_view;
    int                focused_tile;
    int                pressed_tile;
    bool               dragging_scale;
    int                drag_px_accum;
    hui_camera_state_t cam;
} xr_frame_snap_t;

static xr_frame_snap_t g_snap;

static long hui_sc(long n, long a, long b, long c, long d)
{
    register long x8 __asm__("x8") = n;
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory", "cc");
    return x0;
}

#if HUI_ENABLE_TRACE
/* Compact RAM-disk flight recorder (/tmp_wbshd/hui_trace.txt, opt-in via -DHUI_ENABLE_TRACE=1) */
#define HUI_TRACE_CAP 4096U
static char     g_trace_buf[HUI_TRACE_CAP];
static uint32_t g_trace_len = 0;
static uint32_t g_trace_ev_cnt = 0;

__attribute__((noinline))
static void trace_str(const char *s)
{
    while (*s) {
        if (g_trace_len >= HUI_TRACE_CAP - 128U) {
            uint32_t cut = HUI_TRACE_CAP / 2U;
            while (cut < g_trace_len && g_trace_buf[cut] != '\n') cut++;
            if (cut < g_trace_len) cut++;
            uint32_t rem = g_trace_len - cut;
            for (uint32_t i = 0; i < rem; i++) g_trace_buf[i] = g_trace_buf[cut + i];
            g_trace_len = rem;
        }
        g_trace_buf[g_trace_len++] = *s++;
    }
}

__attribute__((noinline))
static void trace_hex32(uint32_t v)
{
    static const char hx[] = "0123456789abcdef";
    char b[11];
    b[0] = '0'; b[1] = 'x';
    for (int i = 0; i < 8; i++) b[2 + i] = hx[(v >> (28 - 4 * i)) & 0xFu];
    b[10] = 0;
    trace_str(b);
}

__attribute__((noinline))
static void trace_int(int v)
{
    char b[16]; int i = 15, neg = v < 0;
    unsigned int u = neg ? (unsigned int)(-v) : (unsigned int)v;
    b[i] = 0;
    do { b[--i] = (char)('0' + (u % 10u)); u /= 10u; } while (u);
    if (neg) b[--i] = '-';
    trace_str(b + i);
}

static void trace_flush(void)
{
    if (!g_rt.grm_present || g_trace_len == 0) return;
    long fd = hui_sc(56, -100, (long)"/tmp_wbshd/hui_trace.txt", 1 | 0x40 | 0x200, 0644);
    if (fd >= 0) {
        (void)hui_sc(64, fd, (long)g_trace_buf, (long)g_trace_len, 0);
        (void)hui_sc(57, fd, 0, 0, 0);
    }
}
#endif

static uint64_t hui_now_ms(void)
{
    if (!g_rt.grm_present) return 0; /* skip syscall in unit/Unicorn emulator */
    struct { long tv_sec; long tv_nsec; } ts = { 0, 0 };
    /* Linux AArch64 SYS_clock_gettime = 113, CLOCK_MONOTONIC = 1 */
    if (hui_sc(113, 1, (long)&ts, 0, 0) != 0) return 0;
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

static uint64_t g_last_drag_blit_ms = 0;

extern void *memcpy(void *dst, const void *src, size_t n);
extern void *memset(void *dst, int c, size_t n);

static bool hui_memeq(const void *a, const void *b, size_t n)
{
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    for (size_t i = 0; i < n; i++) {
        if (pa[i] != pb[i]) return false;
    }
    return true;
}

/* ------------------------------------------------------------------ Pixel Format & Box-Filtered Downscaler */
static inline uint32_t quant4(uint32_t c)
{
    /* Fast zero-division nearest-level 8-bit -> 4-bit quantization */
    uint32_t q = (c + 8u) >> 4;
    return (q > 15u) ? 15u : q;
}

static inline uint16_t pack_rgba4444(uint32_t a, uint32_t r, uint32_t g, uint32_t b)
{
    return (uint16_t)((quant4(r) << 12) | (quant4(g) << 8) | (quant4(b) << 4) | quant4(a));
}

static inline uint32_t pack_rgba8888(uint32_t a, uint32_t r, uint32_t g, uint32_t b)
{
    /* Little-endian memory order R, G, B, A */
    return (a << 24) | (b << 16) | (g << 8) | r;
}

static inline uint32_t pack_argb8888(uint32_t a, uint32_t r, uint32_t g, uint32_t b)
{
    return (a << 24) | (r << 16) | (g << 8) | b;
}

static inline uint32_t pack2_argb_to_4444_swar64(uint64_t p01)
{
    /* Branchless 64-bit 2-pixel SWAR exact 8->4 bit nearest-level pack
     * (bit-identical to pack_rgba4444 for all 2^64 pixel pairs; zero NEON!). */
    uint64_t hi   = (p01 >> 4) & 0x0F0F0F0F0F0F0F0FULL;
    uint64_t rnd  = (p01 >> 3) & 0x0101010101010101ULL;
    uint64_t sat  = (hi + 0x0101010101010101ULL) >> 4;
    uint64_t q    = hi + (rnd & ~sat);
    uint64_t rgba = ((q >> 4)  & 0x0000F0000000F000ULL)
                  | ( q        & 0x00000F0000000F00ULL)
                  | ((q << 4)  & 0x000000F0000000F0ULL)
                  | ((q >> 24) & 0x0000000F0000000FULL);
    return (uint32_t)rgba | ((uint32_t)(rgba >> 32) << 16);
}

static inline uint64_t pack4_argb_to_4444_fast(uint64_t p01, uint64_t p23)
{
    /* Fast path for True Void pure opaque black (77%+ of pixels on L1): skips 24 SWAR ALU ops! */
    if (p01 == 0xFF000000FF000000ULL && p23 == 0xFF000000FF000000ULL) {
        return 0x000F000F000F000FULL;
    }
    uint32_t lo = (p01 == 0xFF000000FF000000ULL) ? 0x000F000FU : pack2_argb_to_4444_swar64(p01);
    uint32_t hi = (p23 == 0xFF000000FF000000ULL) ? 0x000F000FU : pack2_argb_to_4444_swar64(p23);
    return (uint64_t)lo | ((uint64_t)hi << 32);
}

/*
 * Blit and convert our 640x480 ARGB8888 framebuffer into the hardware OSD bitmap.
 * Uses branchless 64-bit 2-pixel SWAR packing (4 pixels / 64-bit store) with True Void black fast path.
 */
__attribute__((visibility("default")))
void hui_xr_blit_convert(const uint32_t *src_argb,
                           void *dst_raw,
                           int dst_w, int dst_h, int stride_px,
                           int bmp_fmt)
{
    if (!src_argb || !dst_raw || dst_w <= 0 || dst_h <= 0 || stride_px < dst_w) return;

    const bool is_16bpp = (bmp_fmt == HUI_BODY_BMP_FMT_RGBA4444);
    const bool is_rgba  = (bmp_fmt == HUI_BODY_BMP_FMT_RGBA8888);

    if (dst_w == HUI_WIDTH && dst_h == HUI_HEIGHT) {
        for (int y = 0; y < HUI_HEIGHT; y++) {
            const uint32_t *srow = src_argb + y * HUI_WIDTH;
            if (is_16bpp) {
                const uint64_t *srow64 = (const uint64_t *)srow;
                uint64_t *drow64 = (uint64_t *)((uint16_t *)dst_raw + y * stride_px);
                for (int k = 0; k < HUI_WIDTH / 4; k++) {
                    drow64[k] = pack4_argb_to_4444_fast(srow64[k * 2 + 0], srow64[k * 2 + 1]);
                }
            } else {
                uint32_t *drow = (uint32_t *)dst_raw + y * stride_px;
                if (is_rgba) {
                    for (int x = 0; x < HUI_WIDTH; x++) {
                        uint32_t p = srow[x];
                        drow[x] = pack_rgba8888((p >> 24) & 0xFFu, (p >> 16) & 0xFFu,
                                                (p >> 8) & 0xFFu, p & 0xFFu);
                    }
                } else {
                    for (int x = 0; x < HUI_WIDTH; x++) {
                        drow[x] = srow[x];
                    }
                }
            }
        }
        return;
    }

    /* Fast integer box-filtered downscale (general fallback for other sizes/formats) */
    int sx0_lut[2048], sx1_lut[2048];
    int max_x = (dst_w <= 2048) ? dst_w : 2048;
    for (int x = 0; x < max_x; x++) {
        int a = (x * HUI_WIDTH) / dst_w;
        int b = ((x + 1) * HUI_WIDTH) / dst_w;
        if (b <= a) b = a + 1;
        if (b > HUI_WIDTH) b = HUI_WIDTH;
        sx0_lut[x] = a;
        sx1_lut[x] = b;
    }

    /* Fixed-point reciprocals: (sum * RECIP[cnt] + 32768) >> 16 for cnt in 1..16 */
    static const uint32_t RECIP[17] = {
        0, 65536, 32768, 21845, 16384, 13107, 10923, 9362, 8192,
        7282, 6554, 5958, 5461, 5041, 4681, 4369, 4096
    };

    for (int y = 0; y < dst_h; y++) {
        int sy0 = (y * HUI_HEIGHT) / dst_h;
        int sy1 = ((y + 1) * HUI_HEIGHT) / dst_h;
        if (sy1 <= sy0) sy1 = sy0 + 1;
        if (sy1 > HUI_HEIGHT) sy1 = HUI_HEIGHT;

        uint16_t *drow16 = (uint16_t *)dst_raw + y * stride_px;
        uint32_t *drow32 = (uint32_t *)dst_raw + y * stride_px;

        for (int x = 0; x < max_x; x++) {
            int sx0 = sx0_lut[x];
            int sx1 = sx1_lut[x];

            uint32_t sa = 0, sr = 0, sg = 0, sb = 0, cnt = 0;
            uint32_t mr = 0, mg = 0, mb = 0;
            for (int sy = sy0; sy < sy1; sy++) {
                const uint32_t *srow = src_argb + sy * HUI_WIDTH;
                for (int sx = sx0; sx < sx1; sx++) {
                    uint32_t p = srow[sx];
                    uint32_t cr = (p >> 16) & 0xFFu;
                    uint32_t cg = (p >> 8)  & 0xFFu;
                    uint32_t cb =  p        & 0xFFu;
                    sa += (p >> 24) & 0xFFu;
                    sr += cr;
                    sg += cg;
                    sb += cb;
                    if (cr > mr) mr = cr;
                    if (cg > mg) mg = cg;
                    if (cb > mb) mb = cb;
                    cnt++;
                }
            }
            if (cnt > 1u) {
                if (cnt <= 16u) {
                    uint32_t r = RECIP[cnt];
                    sa = (sa * r + 32768u) >> 16;
                    sr = (sr * r + 32768u) >> 16;
                    sg = (sg * r + 32768u) >> 16;
                    sb = (sb * r + 32768u) >> 16;
                } else {
                    uint32_t half = cnt >> 1;
                    sa = (sa + half) / cnt;
                    sr = (sr + half) / cnt;
                    sg = (sg + half) / cnt;
                    sb = (sb + half) / cnt;
                }
                /* Subtle 3:1 avg:peak edge preservation keeps 1px hairlines & thin text crisp on 640x480 */
                sr = (sr * 3u + mr + 2u) >> 2;
                sg = (sg * 3u + mg + 2u) >> 2;
                sb = (sb * 3u + mb + 2u) >> 2;
            }

            if (is_16bpp) {
                drow16[x] = pack_rgba4444(sa, sr, sg, sb);
            } else if (is_rgba) {
                drow32[x] = pack_rgba8888(sa, sr, sg, sb);
            } else {
                drow32[x] = pack_argb8888(sa, sr, sg, sb);
            }
        }
    }
}

/*
 * Map incoming hardware touch coordinates into HUI's 1024x682 logical coordinate space.
 * Handles BOTH 640x480 OSD-space coordinates and native 1024x682 panel-space coordinates.
 */
__attribute__((visibility("default")))
void hui_xr_map_touch(int raw_x, int raw_y, int osd_w, int osd_h, int *out_x, int *out_y)
{
    int tx = raw_x;
    int ty = raw_y;

    /* If OSD plane is e.g. 640x480 and incoming coordinates fit within it, scale cleanly to 1024x682.
     * If firmware already delivers native 1024x682 coordinates (tx > osd_w or ty > osd_h), keep 1:1. */
    if (osd_w > 0 && osd_h > 0 && (osd_w != HUI_WIDTH || osd_h != HUI_HEIGHT)) {
        if (raw_x >= 0 && raw_x <= osd_w && raw_y >= 0 && raw_y <= osd_h) {
            tx = (raw_x * HUI_WIDTH + (osd_w / 2)) / osd_w;
            ty = (raw_y * HUI_HEIGHT + (osd_h / 2)) / osd_h;
        }
    }
    if (tx < 0) tx = 0;
    if (tx >= HUI_WIDTH) tx = HUI_WIDTH - 1;
    if (ty < 0) ty = 0;
    if (ty >= HUI_HEIGHT) ty = HUI_HEIGHT - 1;
    if (out_x) *out_x = tx;
    if (out_y) *out_y = ty;
}

/* ------------------------------------------------------------------ OSD Blit via libObj.so GRM */
static void xr_resolve_grm(xr_runtime_t *rt)
{
    rt->grm_get_on_bmp    = (pfn_grm_get_on_bmp)   dlsym(NULL, "GRM_screenGetOnBitmap");
    rt->grm_lock_swap     = (pfn_grm_lock_swap)    dlsym(NULL, "GRM_fbrmLockSwap");
    rt->grm_unlock_swap   = (pfn_grm_unlock_swap)  dlsym(NULL, "GRM_fbrmUnlockSwap");
    rt->grm_bmp_get_fmt   = (pfn_grm_bmp_get_fmt)  dlsym(NULL, "GRM_bitmapGetFormat");
    rt->grm_bmp_get_size  = (pfn_grm_bmp_get_size) dlsym(NULL, "GRM_bitmapGetSize");
    rt->grm_bmp_get_rowpx = (pfn_grm_bmp_get_rowpx)dlsym(NULL, "GRM_bitmapGetRowPixelCount");
    rt->grm_bmp_get_rect  = (pfn_grm_bmp_get_rect) dlsym(NULL, "GRM_bitmapGetRectangle");
    rt->grm_bmp_wlock     = (pfn_grm_bmp_wlock)    dlsym(NULL, "GRM_bitmapWriteLockBits");
    rt->grm_bmp_wunlock   = (pfn_grm_bmp_wunlock)  dlsym(NULL, "GRM_bitmapWriteUnlockBits");
    rt->gfx_get_inst      = (pfn_gfx_get_inst)     dlsym(NULL, "_ZN2ux6gfxeng14GraphicsEngine15sys_getInstanceEv");
    rt->gfx_get_w         = (pfn_gfx_get_u16)      dlsym(NULL, "_ZNK2ux6gfxeng14GraphicsEngine19getFramebufferWidthEv");
    rt->gfx_get_h         = (pfn_gfx_get_u16)      dlsym(NULL, "_ZNK2ux6gfxeng14GraphicsEngine20getFramebufferHeightEv");
    rt->gfx_draw_fb       = (pfn_gfx_draw_fb)      dlsym(NULL, "_ZN2ux6gfxeng14GraphicsEngine15drawFramebufferEv");

    /* Resolve internal libObj.so 4.00 swap-freeze (0xf4880) & direct present (0xf4a20) with guard check.
     * Verified on A1 II 4.00 hardware: GRM_screenGetOnBitmap == libObj_base + 0x0f5314. */
    rt->grm_singleton   = NULL;
    rt->grm_set_freeze  = NULL;
    rt->grm_set_visible = NULL;
    rt->grm_present     = NULL;
#if HUI_BODY_HAS_LIBOBJ_INTERNAL
    if (rt->grm_get_on_bmp) {
        uintptr_t on_bmp_va = (uintptr_t)rt->grm_get_on_bmp;
        if ((on_bmp_va & 0xFFFUL) == (HUI_BODY_LIBOBJ_GRM_SCREEN_GET_ON_BMP & 0xFFFUL) &&
            on_bmp_va > HUI_BODY_LIBOBJ_GRM_SCREEN_GET_ON_BMP) {
            uintptr_t obj_base = on_bmp_va - HUI_BODY_LIBOBJ_GRM_SCREEN_GET_ON_BMP;
            const volatile uint32_t *p_sing = (const volatile uint32_t *)(obj_base + HUI_BODY_LIBOBJ_GRM_SINGLETON);
            const volatile uint32_t *p_frz  = (const volatile uint32_t *)(obj_base + HUI_BODY_LIBOBJ_GRM_SET_FREEZE);
            const volatile uint32_t *p_vis  = (const volatile uint32_t *)(obj_base + HUI_BODY_LIBOBJ_GRM_SET_VISIBLE);
            const volatile uint32_t *p_prs  = (const volatile uint32_t *)(obj_base + HUI_BODY_LIBOBJ_GRM_PRESENT);
            if (p_sing[0] == HUI_BODY_GUARD_LIBOBJ_GRM_SINGLETON_W0 && p_sing[1] == HUI_BODY_GUARD_LIBOBJ_GRM_SINGLETON_W1 &&
                p_frz[0]  == HUI_BODY_GUARD_LIBOBJ_GRM_SET_FREEZE_W0 && p_frz[1]  == HUI_BODY_GUARD_LIBOBJ_GRM_SET_FREEZE_W1 &&
                p_vis[0]  == HUI_BODY_GUARD_LIBOBJ_GRM_SET_VISIBLE_W0 && p_vis[1]  == HUI_BODY_GUARD_LIBOBJ_GRM_SET_VISIBLE_W1 &&
                p_prs[0]  == HUI_BODY_GUARD_LIBOBJ_GRM_PRESENT_W0 && p_prs[1]  == HUI_BODY_GUARD_LIBOBJ_GRM_PRESENT_W1) {
                rt->grm_singleton   = (pfn_grm_singleton)(obj_base + HUI_BODY_LIBOBJ_GRM_SINGLETON);
                rt->grm_set_freeze  = (pfn_grm_set_freeze)(obj_base + HUI_BODY_LIBOBJ_GRM_SET_FREEZE);
                rt->grm_set_visible = (pfn_grm_set_freeze)(obj_base + HUI_BODY_LIBOBJ_GRM_SET_VISIBLE);
                rt->grm_present     = (pfn_grm_present)(obj_base + HUI_BODY_LIBOBJ_GRM_PRESENT);
            }
        }
    }
#endif

    rt->osd_w        = (int)HUI_BODY_OSD_PLANE_WIDTH;
    rt->osd_h        = (int)HUI_BODY_OSD_PLANE_HEIGHT;
    rt->osd_fmt      = HUI_BODY_BMP_FMT_RGBA4444; /* measured fmt=1 on A1 II 4.00 */
    rt->cached_bmp   = NULL;
    rt->cached_w     = rt->osd_w;
    rt->cached_h     = rt->osd_h;
    rt->cached_stride = rt->osd_w;
    rt->cached_fmt   = rt->osd_fmt;
    rt->cached_bytes = 0;
}

static void xr_set_swap_freeze(xr_runtime_t *rt, int freeze)
{
    if (rt && rt->grm_singleton && rt->grm_set_freeze) {
        void *grm = rt->grm_singleton();
        if (grm) rt->grm_set_freeze(grm, freeze);
    }
}

__attribute__((noinline))
static void xr_blit_fb(xr_runtime_t *rt, const hui_pixel_t *src_fb, hui_rect_t dirty_r)
{
    if (!rt->grm_get_on_bmp || !rt->grm_bmp_wlock || !rt->grm_bmp_wunlock) return;

    /* Zeroed 16-byte out-buffers for every GRM query (virtual callee store width may be 4 or 8 bytes). */
    uint64_t bmp_buf[2] = { 0, 0 };
    if (rt->grm_get_on_bmp((void **)bmp_buf) != 0 || !bmp_buf[0]) return;
    void *bmp = (void *)bmp_buf[0];

    if (bmp != rt->cached_bmp) {
        int dst_w = (int)HUI_BODY_OSD_PLANE_WIDTH;
        int dst_h = (int)HUI_BODY_OSD_PLANE_HEIGHT;
        int stride_px = dst_w;
        int bmp_fmt = HUI_BODY_BMP_FMT_RGBA4444;
        size_t bmp_bytes = 0;

        if (rt->gfx_get_inst && rt->gfx_get_w && rt->gfx_get_h) {
            void *eng = rt->gfx_get_inst();
            if (eng) {
                uint16_t fw = rt->gfx_get_w(eng);
                uint16_t fh = rt->gfx_get_h(eng);
                if (fw >= 320 && fw <= 2048 && fh >= 240 && fh <= 1200) {
                    dst_w = (int)fw;
                    dst_h = (int)fh;
                    stride_px = dst_w;
                }
            }
        }
        if (rt->grm_bmp_get_rect) {
            uint64_t rec_buf[2] = { 0, 0 };
            if (rt->grm_bmp_get_rect(bmp, (void **)rec_buf) == 0 && rec_buf[0]) {
                const int16_t *q = (const int16_t *)(uintptr_t)rec_buf[0];
                if (q[2] >= 320 && q[2] <= 2048 && q[3] >= 240 && q[3] <= 1200) {
                    dst_w = (int)q[2];
                    dst_h = (int)q[3];
                    stride_px = dst_w;
                }
            }
        }
        if (rt->grm_bmp_get_rowpx) {
            uint64_t rp_buf[2] = { 0, 0 };
            if (rt->grm_bmp_get_rowpx(bmp, (int16_t *)rp_buf) == 0) {
                int16_t rp = (int16_t)(uint16_t)rp_buf[0];
                if (rp >= dst_w && rp <= 2048) stride_px = (int)rp;
            }
        }
        if (rt->grm_bmp_get_fmt) {
            uint64_t fmt_buf[2] = { 0, 0 };
            if (rt->grm_bmp_get_fmt(bmp, (int32_t *)fmt_buf) == 0) {
                int32_t f = (int32_t)(uint32_t)fmt_buf[0];
                if (f >= 0) bmp_fmt = (int)f;
            }
        }
        if (rt->grm_bmp_get_size) {
            uint64_t sz_buf[2] = { 0, 0 };
            if (rt->grm_bmp_get_size(bmp, (size_t *)sz_buf) == 0) {
                bmp_bytes = (size_t)sz_buf[0];
            }
        }

        rt->cached_bmp    = bmp;
        rt->cached_w      = dst_w;
        rt->cached_h      = dst_h;
        rt->cached_stride = stride_px;
        rt->cached_fmt    = bmp_fmt;
        rt->cached_bytes  = bmp_bytes;
        rt->osd_w         = dst_w;
        rt->osd_h         = dst_h;
        rt->osd_fmt       = bmp_fmt;
    }

    int dst_w        = rt->cached_w;
    int dst_h        = rt->cached_h;
    int stride_px    = rt->cached_stride;
    int bmp_fmt      = rt->cached_fmt;
    size_t bmp_bytes = rt->cached_bytes;

    /* Guard against buffer overrun for both 16bpp RGBA4444 and 32bpp RGBA8888 */
    size_t bpp = (bmp_fmt == HUI_BODY_BMP_FMT_RGBA4444) ? 2u : 4u;
    size_t needed = (size_t)stride_px * (size_t)dst_h * bpp;
    if (bmp_bytes != 0 && bmp_bytes < needed) return;

    const bool use_fast16 = (src_fb != NULL && bmp_fmt == HUI_BODY_BMP_FMT_RGBA4444 &&
                             dst_w == HUI_WIDTH && dst_h == HUI_HEIGHT &&
                             stride_px == (int)HUI_BODY_OSD_PLANE_WIDTH);

    if (rt->grm_lock_swap) rt->grm_lock_swap();

    uint64_t dst_buf[2] = { 0, 0 };
    if (rt->grm_bmp_wlock(bmp, 0, (void **)dst_buf) == 0 && dst_buf[0]) {
        void *dst_raw = (void *)(uintptr_t)dst_buf[0];
        if (use_fast16) {
            enum { WORDS_PER_ROW = (int)HUI_BODY_OSD_PLANE_WIDTH / 4 }; /* 160 u64s = 640 RGBA4444 px */
            uint64_t *dst64  = (uint64_t *)dst_raw;
            uint64_t *prev64 = (uint64_t *)g_osd16_prev;
#if HUI_SURFACE_RGBA4444
            /* ZERO-CONVERSION DIRECT 64-BIT SPAN-DIFF BLIT (native 16bpp RGBA4444 -> /dev/mem!) */
            const uint64_t *src64 = (const uint64_t *)src_fb;
            if (!g_osd16_valid) {
                memcpy(dst_raw, src_fb, needed);
                memcpy(g_osd16_prev, src_fb, needed);
                g_osd16_valid = true;
            } else {
                int y0 = dirty_r.y;
                int y1 = dirty_r.y + dirty_r.h;
                int k0 = dirty_r.x >> 2;
                int k1 = (dirty_r.x + dirty_r.w + 3) >> 2;
                if (y0 < 0) y0 = 0;
                if (y1 > HUI_HEIGHT) y1 = HUI_HEIGHT;
                if (k0 < 0) k0 = 0;
                if (k1 > WORDS_PER_ROW) k1 = WORDS_PER_ROW;

                for (int y = y0; y < y1; y++) {
                    int off = y * WORDS_PER_ROW;
                    const uint64_t *cr = src64 + off;
                    uint64_t *pr = prev64 + off;
                    int x0 = k0;
                    while (x0 < k1 && cr[x0] == pr[x0]) x0++;
                    if (x0 >= k1) continue;
                    int x1 = k1 - 1;
                    while (x1 > x0 && cr[x1] == pr[x1]) x1--;
                    size_t span_bytes = (size_t)(x1 - x0 + 1) * sizeof(uint64_t);
                    memcpy(dst64 + off + x0, cr + x0, span_bytes);
                    memcpy(pr + x0, cr + x0, span_bytes);
                }
            }
#else
            uint64_t row_cur[WORDS_PER_ROW];
            if (!g_osd16_valid) {
                for (int y = 0; y < HUI_HEIGHT; y++) {
                    const uint64_t *srow64 = (const uint64_t *)(src_fb + y * HUI_WIDTH);
                    int off = y * WORDS_PER_ROW;
                    for (int k = 0; k < WORDS_PER_ROW; k++) {
                        row_cur[k] = pack4_argb_to_4444_fast(srow64[k * 2 + 0], srow64[k * 2 + 1]);
                    }
                    memcpy(dst64 + off, row_cur, sizeof(row_cur));
                    memcpy(prev64 + off, row_cur, sizeof(row_cur));
                }
                g_osd16_valid = true;
            } else {
                int y0 = dirty_r.y, y1 = dirty_r.y + dirty_r.h;
                int k0 = dirty_r.x >> 2, k1 = (dirty_r.x + dirty_r.w + 3) >> 2;
                if (y0 < 0) y0 = 0;
                if (y1 > HUI_HEIGHT) y1 = HUI_HEIGHT;
                if (k0 < 0) k0 = 0;
                if (k1 > WORDS_PER_ROW) k1 = WORDS_PER_ROW;
                for (int y = y0; y < y1; y++) {
                    const uint64_t *srow64 = (const uint64_t *)(src_fb + y * HUI_WIDTH);
                    int off = y * WORDS_PER_ROW;
                    uint64_t *pr = prev64 + off;
                    int min_k = WORDS_PER_ROW, max_k = -1;
                    for (int k = k0; k < k1; k++) {
                        uint64_t w = pack4_argb_to_4444_fast(srow64[k * 2 + 0], srow64[k * 2 + 1]);
                        row_cur[k] = w;
                        if (w != pr[k]) {
                            if (min_k == WORDS_PER_ROW) min_k = k;
                            max_k = k;
                        }
                    }
                    if (max_k >= min_k) {
                        size_t span_bytes = (size_t)(max_k - min_k + 1) * sizeof(uint64_t);
                        memcpy(dst64 + off + min_k, row_cur + min_k, span_bytes);
                        memcpy(pr + min_k, row_cur + min_k, span_bytes);
                    }
                }
            }
#endif
        } else if (src_fb) {
#if HUI_SURFACE_RGBA4444
            /* Fallback unpack RGBA4444 -> 16bpp/32bpp if non-standard OSD stride/format */
            const bool is_16 = (bmp_fmt == HUI_BODY_BMP_FMT_RGBA4444);
            const bool is_rgba = (bmp_fmt == HUI_BODY_BMP_FMT_RGBA8888);
            int max_y = (dst_h < HUI_HEIGHT) ? dst_h : HUI_HEIGHT;
            int max_x = (dst_w < HUI_WIDTH)  ? dst_w : HUI_WIDTH;
            for (int y = 0; y < max_y; y++) {
                const uint16_t *sr = src_fb + y * HUI_WIDTH;
                if (is_16) {
                    memcpy((uint16_t *)dst_raw + y * stride_px, sr, (size_t)max_x * 2u);
                } else {
                    uint32_t *dr = (uint32_t *)dst_raw + y * stride_px;
                    for (int x = 0; x < max_x; x++) {
                        uint32_t p = sr[x];
                        uint32_t r = ((p >> 12) & 0xFu) * 17u;
                        uint32_t g = ((p >> 8)  & 0xFu) * 17u;
                        uint32_t b = ((p >> 4)  & 0xFu) * 17u;
                        uint32_t a = ( p        & 0xFu) * 17u;
                        dr[x] = is_rgba ? pack_rgba8888(a, r, g, b) : pack_argb8888(a, r, g, b);
                    }
                }
            }
#else
            hui_xr_blit_convert(src_fb, dst_raw, dst_w, dst_h, stride_px, bmp_fmt);
#endif
            g_osd16_valid = false;
        } else {
            /* Clear overlay to transparent (0x0000 in RGBA4444 / 0x00000000 in 32bpp) on close */
            memset(dst_raw, 0, needed);
            g_osd16_valid = false;
        }
        rt->grm_bmp_wunlock(bmp);
    }

    if (rt->grm_unlock_swap) rt->grm_unlock_swap();
    /* Present frozen front bitmap directly via libObj 0xf4a20 (skips Sony's UI tree redraw &
     * keeps swap frozen so Sony's live-view HUD cannot overwrite HUI); fall back to drawFramebuffer. */
    if (src_fb && rt->grm_singleton && rt->grm_present) {
        void *grm = rt->grm_singleton();
        if (grm) {
            if (rt->grm_set_visible) rt->grm_set_visible(grm, 1);
            rt->grm_present(grm, 1, NULL);
        }
    } else if (rt->gfx_get_inst && rt->gfx_draw_fb) {
        void *eng = rt->gfx_get_inst();
        if (eng) rt->gfx_draw_fb(eng);
    }
}

/* ------------------------------------------------------------------ appFw.so Backend Callbacks */
static bool guard_match2(uint64_t base, uint64_t va, uint32_t w0, uint32_t w1)
{
    if (!base) return false;
    const volatile uint32_t *g = (const volatile uint32_t *)(base + va);
    return (g[0] == w0 && g[1] == w1);
}

/* Compact lookup tables matching k_aperture_vals[26] and k_shutter_vals[58] */
static const uint16_t k_f100_tbl[26] = {
    120, 140, 160, 180, 200, 220, 250, 280, 320, 350, 400, 450, 500,
    560, 630, 710, 800, 900, 1000, 1100, 1300, 1400, 1600, 1800, 2000, 2200
};
/* bit 15 = 1: tenths of a second (e.g. 300 = 30.0s); bit 15 = 0: denominator of 1/N s */
static const uint16_t k_shut_tbl[58] = {
    0x812Cu, 0x80FAu, 0x80C8u, 0x8096u, 0x8082u, 0x8064u, 0x8050u, 0x803Cu, 0x8032u, 0x8028u,
    0x8020u, 0x8019u, 0x8014u, 0x8010u, 0x800Du, 0x800Au, 0x8008u, 0x8006u, 0x8005u, 0x8004u,
    3, 4, 5, 6, 8, 10, 13, 15, 20, 25, 30, 40, 50, 60, 80, 100, 125, 160, 200, 250,
    320, 400, 500, 640, 800, 1000, 1250, 1600, 2000, 2500, 3200, 4000, 5000, 6400, 8000,
    10000, 16000, 32000
};

static int match_f100(uint16_t f100)
{
    int best = 0, bd = 99999;
    for (int i = 0; i < 26; ++i) {
        int d = (int)f100 - (int)k_f100_tbl[i];
        if (d < 0) d = -d;
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

static int match_shutter(uint32_t num, uint32_t den)
{
    if (!num || !den) return -1;
    int best = -1;
    uint32_t bd = 0xFFFFFFFFu;
    if (num * 10u >= den * 4u) {
        uint32_t t10 = (num * 10u + den / 2u) / den;
        for (int i = 0; i < 20; ++i) {
            uint32_t v = (uint32_t)(k_shut_tbl[i] & 0x7FFFu);
            uint32_t d = (t10 > v) ? (t10 - v) : (v - t10);
            if (d < bd) { bd = d; best = i; }
        }
    } else {
        uint32_t inv = (den + num / 2u) / num;
        for (int i = 20; i < 58; ++i) {
            uint32_t v = (uint32_t)k_shut_tbl[i];
            uint32_t d = (inv > v) ? (inv - v) : (v - inv);
            if (d < bd) { bd = d; best = i; }
        }
    }
    return best;
}

static void xr_sync_from_camera(void *ctx, hui_camera_state_t *out)
{
    xr_runtime_t *rt = (xr_runtime_t *)ctx;
    if (!rt || !rt->appfw_base || !rt->appfw_guards_ok || !out) return;

    /* System mode (Stills vs Movie): pure address arithmetic, verified on hardware */
    pfn_sysmode_acc fn_sm = (pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_SYSTEM_MODE);
    uint32_t *pmode = fn_sm();
    if (pmode) {
        if (*pmode == HUI_BODY_SYSMODE_MOVIE) out->shoot_mode = HUI_MODE_MOVIE;
        else if (out->shoot_mode == HUI_MODE_MOVIE) out->shoot_mode = HUI_MODE_M;
    }

    /* Live read-only model_data fields (pure 5-instruction accessors, zero locks/writes).
     * Active on real A1 II hardware (where libObj.so internal grm_present is resolved). */
    if (rt->grm_present) {
#if HUI_BODY_HAS_ACC_BATTERY
        if (guard_match2(rt->appfw_base, HUI_BODY_APPFW_ACC_BATTERY,
                         HUI_BODY_GUARD_ACC_BATTERY_W0, HUI_BODY_GUARD_ACC_BATTERY_W1)) {
            uint32_t *pbat = ((pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_BATTERY))();
            if (pbat && *pbat > 0u && *pbat <= 100u) out->battery_pct = (int)(*pbat);
        }
#endif
#if HUI_BODY_HAS_ACC_F_NUMBER
        if (guard_match2(rt->appfw_base, HUI_BODY_APPFW_ACC_F_NUMBER,
                         HUI_BODY_GUARD_ACC_F_NUMBER_W0, HUI_BODY_GUARD_ACC_F_NUMBER_W1)) {
            const volatile uint16_t *pf = (const volatile uint16_t *)((pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_F_NUMBER))();
            if (pf && *pf >= 100u && *pf <= 3200u) out->aperture_idx = match_f100(*pf);
        }
#endif
#if HUI_BODY_HAS_ACC_F_NUM_MIN && HUI_BODY_HAS_ACC_F_NUM_MAX
        if (guard_match2(rt->appfw_base, HUI_BODY_APPFW_ACC_F_NUM_MIN,
                         HUI_BODY_GUARD_ACC_F_NUM_MIN_W0, HUI_BODY_GUARD_ACC_F_NUM_MIN_W1) &&
            guard_match2(rt->appfw_base, HUI_BODY_APPFW_ACC_F_NUM_MAX,
                         HUI_BODY_GUARD_ACC_F_NUM_MAX_W0, HUI_BODY_GUARD_ACC_F_NUM_MAX_W1)) {
            const volatile uint16_t *pmin = (const volatile uint16_t *)((pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_F_NUM_MIN))();
            const volatile uint16_t *pmax = (const volatile uint16_t *)((pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_F_NUM_MAX))();
            if (pmin && pmax && *pmin >= 100u && *pmax <= 3200u && *pmin <= *pmax) {
                out->lens_f_min_idx = match_f100(*pmin);
                out->lens_f_max_idx = match_f100(*pmax);
            }
        }
#endif
#if HUI_BODY_HAS_ACC_SHUTTER_SPD
        if (guard_match2(rt->appfw_base, HUI_BODY_APPFW_ACC_SHUTTER_SPD,
                         HUI_BODY_GUARD_ACC_SHUTTER_SPD_W0, HUI_BODY_GUARD_ACC_SHUTTER_SPD_W1)) {
            const volatile uint32_t *ps = ((pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_SHUTTER_SPD))();
            if (ps) {
                int si = match_shutter(ps[0], ps[1]);
                if (si >= 0) out->shutter_idx = si;
            }
        }
#endif
#if HUI_BODY_HAS_ACC_WB_TEMP_IDX
        if (guard_match2(rt->appfw_base, HUI_BODY_APPFW_ACC_WB_TEMP_IDX,
                         HUI_BODY_GUARD_ACC_WB_TEMP_IDX_W0, HUI_BODY_GUARD_ACC_WB_TEMP_IDX_W1)) {
            uint32_t *pwb = ((pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_WB_TEMP_IDX))();
            if (pwb && *pwb <= 74u) out->wb_kelvin_idx = (int)(*pwb);
        }
#endif
#if HUI_BODY_HAS_ACC_LCD_BRIGHT
        if (guard_match2(rt->appfw_base, HUI_BODY_APPFW_ACC_LCD_BRIGHT,
                         HUI_BODY_GUARD_ACC_LCD_BRIGHT_W0, HUI_BODY_GUARD_ACC_LCD_BRIGHT_W1)) {
            uint32_t *pbr = ((pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_LCD_BRIGHT))();
            if (pbr && *pbr <= 4u) out->brightness_idx = (int)(*pbr);
        }
#endif
#if HUI_BODY_HAS_ACC_NORM_FOCUS_POS
        if (guard_match2(rt->appfw_base, HUI_BODY_APPFW_ACC_NORM_FOCUS_POS,
                         HUI_BODY_GUARD_ACC_NORM_FOCUS_POS_W0, HUI_BODY_GUARD_ACC_NORM_FOCUS_POS_W1)) {
            const volatile uint16_t *pfp = (const volatile uint16_t *)((pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_NORM_FOCUS_POS))();
            if (pfp) out->focus_pos = *pfp;
        }
#endif
#if HUI_BODY_HAS_ACC_HISTOGRAM_YRGB
        if (guard_match2(rt->appfw_base, HUI_BODY_APPFW_ACC_HISTOGRAM_YRGB,
                         HUI_BODY_GUARD_ACC_HISTOGRAM_YRGB_W0, HUI_BODY_GUARD_ACC_HISTOGRAM_YRGB_W1)) {
            const volatile uint8_t *yh = (const volatile uint8_t *)((pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_HISTOGRAM_YRGB))();
            if (yh) {
                uint32_t tmp[48], peak = 0;
                for (int b = 0; b < 48; ++b) {
                    int s0 = (b * 256) / 48, s1 = ((b + 1) * 256) / 48;
                    uint32_t acc = 0;
                    for (int k = s0; k < s1; ++k) acc += yh[k];
                    tmp[b] = acc;
                    if (acc > peak) peak = acc;
                }
                if (peak > 0u) {
                    for (int b = 0; b < 48; ++b) out->live_hist[b] = (uint8_t)((tmp[b] * 238u) / peak);
                    out->live_hist_valid = true;
                }
            }
        }
#endif
    }
}

static bool g_cp_osd_hidden = false;

static void xr_set_cp_osd_hidden(const xr_runtime_t *rt, bool hide)
{
#if HUI_BODY_HAS_OSD_SENDER
    if (!rt || !rt->appfw_base || !rt->appfw_guards_ok || !rt->grm_present) return;
    if (g_cp_osd_hidden == hide) return;
    if (guard_match2(rt->appfw_base, HUI_BODY_APPFW_OSD_SENDER_GET_INST,
                     HUI_BODY_GUARD_OSD_SENDER_INST_W0, HUI_BODY_GUARD_OSD_SENDER_INST_W1) &&
        guard_match2(rt->appfw_base, HUI_BODY_APPFW_OSD_SENDER_HIDE_CP,
                     HUI_BODY_GUARD_OSD_SENDER_HIDE_W0, HUI_BODY_GUARD_OSD_SENDER_HIDE_W1)) {
        void *sender = ((pfn_void_ptr_void)(rt->appfw_base + HUI_BODY_APPFW_OSD_SENDER_GET_INST))();
        if (sender) {
            ((pfn_osd_hide_cp)(rt->appfw_base + HUI_BODY_APPFW_OSD_SENDER_HIDE_CP))(sender, hide ? 1 : 0);
            g_cp_osd_hidden = hide;
        }
    }
#else
    (void)rt; (void)hide;
#endif
}

#if HUI_ENABLE_LIVE_WRITES
static uint8_t g_vdf_osd_alpha = 100u;

static void xr_set_vdf_osd_alpha(const xr_runtime_t *rt, uint8_t pct)
{
#if HUI_BODY_HAS_SET_VDF_SET_OSD_ALPHA
    if (!rt || !rt->appfw_base || !rt->appfw_guards_ok || !rt->grm_present) return;
    if (g_vdf_osd_alpha == pct) return;
    int32_t err = 0;
    if (guard_match2(rt->appfw_base, HUI_BODY_APPFW_VDF_SET_OSD_ALPHA,
                     HUI_BODY_GUARD_SET_VDF_SET_OSD_ALPHA_W0, HUI_BODY_GUARD_SET_VDF_SET_OSD_ALPHA_W1)) {
        ((pfn_vdf_call)(rt->appfw_base + HUI_BODY_APPFW_VDF_SET_OSD_ALPHA))(&pct, &err);
    }
    g_vdf_osd_alpha = pct;
#else
    (void)rt; (void)pct;
#endif
}
#endif

#if HUI_ENABLE_LIVE_WRITES
static void call_api1_g(uint64_t base, uint64_t va, uint32_t w0, uint32_t w1, void **api, int32_t arg)
{
    if (va && guard_match2(base, va, w0, w1)) {
        ((pfn_api_i32)(base + va))(api, arg);
    }
}

static void call_api0_g(uint64_t base, uint64_t va, uint32_t w0, uint32_t w1, void **api)
{
    if (va && guard_match2(base, va, w0, w1)) {
        ((pfn_api_void)(base + va))(api);
    }
}

#define CALL_API1(name, arg) \
    call_api1_g(base, HUI_BODY_APPFW_##name, HUI_BODY_GUARD_SET_##name##_W0, HUI_BODY_GUARD_SET_##name##_W1, &api_obj, (arg))
#define CALL_API0(name) \
    call_api0_g(base, HUI_BODY_APPFW_##name, HUI_BODY_GUARD_SET_##name##_W0, HUI_BODY_GUARD_SET_##name##_W1, &api_obj)

typedef struct {
    uint8_t  sid;
    uint32_t next_va, next_w0, next_w1;
    uint32_t prev_va, prev_w0, prev_w1;
} step_api_t;
#define STEP_ENTRY(sid, nname, pname) { \
    (sid), HUI_BODY_APPFW_##nname, HUI_BODY_GUARD_SET_##nname##_W0, HUI_BODY_GUARD_SET_##nname##_W1, \
           HUI_BODY_APPFW_##pname, HUI_BODY_GUARD_SET_##pname##_W0, HUI_BODY_GUARD_SET_##pname##_W1 \
}
static const step_api_t k_step_apis[] = {
    STEP_ENTRY(HUI_SET_ISO,           API_ISO_NEXT,           API_ISO_PREV),
    STEP_ENTRY(HUI_SET_EV_COMP,       API_EV_NEXT,            API_EV_PREV),
    STEP_ENTRY(HUI_SET_WHITE_BALANCE, API_WB_NEXT,            API_WB_PREV),
    STEP_ENTRY(HUI_SET_FOCUS_AREA,    API_AF_AREA_NEXT,       API_AF_AREA_PREV),
    STEP_ENTRY(HUI_SET_CREATIVE_LOOK, API_CREATIVE_LOOK_NEXT, API_CREATIVE_LOOK_PREV),
};

/* Coalesced hardware dispatch during touch-scale drags: prevents flooding lens motor (iris_drive)
 * and UIThread on every TOUCH_MOVE, sending ONE clean delta on TOUCH_UP. */
static bool             g_drag_hw_pending = false;
static hui_setting_id_t g_drag_hw_sid     = HUI_SET_SHUTTER;
static int              g_drag_hw_base    = 0;
static int              g_drag_hw_target  = 0;

static void xr_dispatch_setting_hw(const xr_runtime_t *rt, hui_setting_id_t setting_id,
                                     int cur, int value)
{
    if (!rt || !rt->appfw_base || !rt->appfw_guards_ok || !rt->grm_present) return;
    uint64_t base = rt->appfw_base;
    void *api_obj = (void *)(base + HUI_BODY_APPFW_MODEL_API_SINGLETON);
    int delta = value - cur;
    if (delta > 64) delta = 64;
    if (delta < -64) delta = -64;

    /* Table-driven next(+N) / prev(-N) steppers: ISO, EV, WB Mode, Focus Area, Creative Look */
    for (size_t i = 0; i < sizeof(k_step_apis) / sizeof(k_step_apis[0]); ++i) {
        if (setting_id == (hui_setting_id_t)k_step_apis[i].sid) {
            if (delta != 0) {
                int rem = delta;
                while (rem != 0) {
                    int chunk = (rem > 12) ? 12 : ((rem < -12) ? -12 : rem);
                    if (chunk > 0)
                        call_api1_g(base, k_step_apis[i].next_va, k_step_apis[i].next_w0, k_step_apis[i].next_w1, &api_obj, chunk);
                    else
                        call_api1_g(base, k_step_apis[i].prev_va, k_step_apis[i].prev_w0, k_step_apis[i].prev_w1, &api_obj, chunk);
                    rem -= chunk;
                }
            } else if (setting_id == HUI_SET_WHITE_BALANCE) {
                int ab = g_hui.cam.wb_shift_ab, gm = g_hui.cam.wb_shift_gm;
                if (ab >= -14 && ab <= 14) CALL_API1(API_SET_WB_AB, ab * 500);
                if (gm >= -14 && gm <= 14) CALL_API1(API_SET_WB_GM, gm * 500);
            }
            return;
        }
    }

    switch (setting_id) {
        case HUI_SET_SHUTTER:
#if HUI_BODY_HAS_SET_API_SET_SHUT_DRIVE
            if (delta && guard_match2(base, HUI_BODY_APPFW_API_SET_SHUT_DRIVE,
                                      HUI_BODY_GUARD_SET_API_SET_SHUT_DRIVE_W0, HUI_BODY_GUARD_SET_API_SET_SHUT_DRIVE_W1)) {
                int rem = delta;
                while (rem != 0) {
                    int chunk = (rem > 12) ? 12 : ((rem < -12) ? -12 : rem);
                    ((pfn_api_i32_i32)(base + HUI_BODY_APPFW_API_SET_SHUT_DRIVE))(&api_obj, chunk, 0);
                    rem -= chunk;
                }
            }
#endif
            break;
        case HUI_SET_APERTURE:
            if (delta) {
                int rem = delta;
                while (rem != 0) {
                    int chunk = (rem > 12) ? 12 : ((rem < -12) ? -12 : rem);
                    CALL_API1(API_SET_IRIS_DRIVE, chunk);
                    rem -= chunk;
                }
            }
            break;
        case HUI_SET_WB_KELVIN:
            if (value >= 0 && value <= 74) CALL_API1(API_SET_WB_TEMP, 2500 + value * 100);
            break;
        case HUI_SET_SILENT_MODE:
            if (delta) CALL_API0(API_TOGGLE_SILENT);
            break;
        case HUI_SET_STEADYSHOT:
            if (delta) {
                if (g_hui.cam.shoot_mode == HUI_MODE_MOVIE) CALL_API0(API_TOGGLE_STEADY_MOVIE);
                else CALL_API0(API_TOGGLE_STEADY_STILL);
            }
            break;
        case HUI_SET_PEAKING_LEVEL:
            if ((cur == 0) != (value == 0)) CALL_API0(API_TOGGLE_PEAKING);
            break;
        case HUI_SET_FOCUS_PULL:
            if (value == 0)      CALL_API0(API_CANCEL_FOCUS_BRACKET);
            else if (value == 1) CALL_API1(API_SET_PRESET_FOCUS, 0);
            else if (value == 2) CALL_API1(API_LOAD_PRESET_FOCUS, 0);
            else if (value == 3) CALL_API1(API_SET_NORM_ABS_FOCUS, 0xFFFF);
            else if (value == 4) CALL_API1(API_START_FOCUS_BRACKET, 1);
            break;
        case HUI_SET_MF_ASSIST:
            if (value) CALL_API0(API_FOCUS_MAG_X3X6);
            else       CALL_API0(API_FOCUS_MAG_OFF);
            break;
        case HUI_SET_MULTISHOT_MODE:
            if (value == 0) {
                CALL_API0(API_CANCEL_FOCUS_BRACKET);
                CALL_API1(API_SET_PX_SHIFT, 0);
                CALL_API1(API_SET_COMPRAW_NR_MODE, 0);
                CALL_API1(API_SET_COMPRAW_HDR_MODE, 0);
            } else if (value == 1) {
                CALL_API1(API_SET_COMPRAW_HDR_MODE, 1);
            } else if (value == 2) {
                CALL_API1(API_START_FOCUS_BRACKET, 1);
            } else if (value == 3) {
                CALL_API1(API_SET_PX_SHIFT, g_hui.cam.pixel_shift_idx ? 2 : 1);
            } else if (value == 4) {
                CALL_API1(API_SET_COMPRAW_NR_MODE, 1);
                CALL_API1(API_SET_COMPRAW_NR_NUM, g_hui.cam.comp_nr_frames_idx);
            }
            break;
        case HUI_SET_PIXEL_SHIFT_MODE:
            CALL_API1(API_SET_PX_SHIFT, value ? 2 : 1);
            break;
        case HUI_SET_COMP_NR_FRAMES:
            CALL_API1(API_SET_COMPRAW_NR_NUM, value);
            break;
        case HUI_SET_C5_SPEED_BOOST:
            CALL_API1(API_HOLD_SPOT_BOOST, value ? 1 : 0);
            break;
        case HUI_SET_OSD_ALPHA: {
            static const uint8_t k_pct[3] = { 100u, 80u, 65u };
            xr_set_vdf_osd_alpha(rt, (value >= 0 && value < 3) ? k_pct[value] : 100u);
            break;
        }
        case HUI_SET_BRIGHTNESS:
#if HUI_BODY_HAS_ACC_LCD_BRIGHT && HUI_BODY_HAS_SET_INC_LCD_BRIGHT && HUI_BODY_HAS_SET_DEC_LCD_BRIGHT
            if (value >= 0 && value <= 4 &&
                guard_match2(base, HUI_BODY_APPFW_ACC_LCD_BRIGHT, HUI_BODY_GUARD_ACC_LCD_BRIGHT_W0, HUI_BODY_GUARD_ACC_LCD_BRIGHT_W1) &&
                guard_match2(base, HUI_BODY_APPFW_INC_LCD_BRIGHT, HUI_BODY_GUARD_SET_INC_LCD_BRIGHT_W0, HUI_BODY_GUARD_SET_INC_LCD_BRIGHT_W1) &&
                guard_match2(base, HUI_BODY_APPFW_DEC_LCD_BRIGHT, HUI_BODY_GUARD_SET_DEC_LCD_BRIGHT_W0, HUI_BODY_GUARD_SET_DEC_LCD_BRIGHT_W1)) {
                uint32_t *pbr = ((pfn_sysmode_acc)(base + HUI_BODY_APPFW_ACC_LCD_BRIGHT))();
                if (pbr && *pbr <= 4u) {
                    int bcur = (int)(*pbr);
                    for (int s = 0; s < 4 && bcur < value; ++s, ++bcur) ((pfn_api_void)(base + HUI_BODY_APPFW_INC_LCD_BRIGHT))(NULL);
                    for (int s = 0; s < 4 && bcur > value; ++s, --bcur) ((pfn_api_void)(base + HUI_BODY_APPFW_DEC_LCD_BRIGHT))(NULL);
                }
            }
#endif
            break;
        default:
            break;
    }
}

static void xr_flush_drag_hw(const xr_runtime_t *rt)
{
    if (!g_drag_hw_pending) return;
    g_drag_hw_pending = false;
    if (g_drag_hw_target != g_drag_hw_base) {
        xr_dispatch_setting_hw(rt, g_drag_hw_sid, g_drag_hw_base, g_drag_hw_target);
    }
}
#endif

static bool xr_apply_setting(void *ctx, hui_setting_id_t setting_id, int value)
{
    xr_runtime_t *rt = (xr_runtime_t *)ctx;
    if (!rt) return false;

    /* STRICT SAFETY (AGENTS.md): Never invoke storage/format operations from hardware code. */
    if (setting_id == HUI_SET_STORAGE_INFO) return false;

#if HUI_ENABLE_LINK
    if (setting_id == HUI_SET_LINK_REMOTE) {
        extern void xr_link_request_desired(int want);
        xr_link_request_desired(value ? 1 : 0);
        return true;
    }
#endif

#if HUI_ENABLE_LIVE_WRITES
    /* Verified zero-Backup_write* public model_api RAM setters (all 6-hop BFS audited). */
    if (rt->appfw_base && rt->appfw_guards_ok && rt->grm_present) {
        int cur = hui_setting_get(&g_hui, setting_id);
        if (g_hui.dragging_scale && setting_id != HUI_SET_WHITE_BALANCE) {
            if (!g_drag_hw_pending || g_drag_hw_sid != setting_id) {
                if (g_drag_hw_pending) xr_flush_drag_hw(rt);
                g_drag_hw_pending = true;
                g_drag_hw_sid     = setting_id;
                g_drag_hw_base    = cur;
            }
            g_drag_hw_target = value;
            return true;
        }
        xr_dispatch_setting_hw(rt, setting_id, cur, value);
    }
#else
    (void)value;
#endif
    return true;
}

static void xr_on_overlay_toggle(void *ctx, bool open)
{
    xr_runtime_t *rt = (xr_runtime_t *)ctx;
    if (!rt) return;
    g_tramp_ctx.open_flag = open ? 1u : 0u;
    if (open) {
        /* Freeze Sony's double-buffer swap and hide RT-coprocessor live-view CP widgets */
        g_osd16_valid = false;
        g_snap.valid  = false;
        xr_set_swap_freeze(rt, 1);
        xr_set_cp_osd_hidden(rt, true);
#if HUI_ENABLE_LIVE_WRITES
        if (g_hui.cam.osd_alpha_idx > 0) {
            static const uint8_t k_pct[3] = { 100u, 80u, 65u };
            xr_set_vdf_osd_alpha(rt, k_pct[g_hui.cam.osd_alpha_idx < 3 ? g_hui.cam.osd_alpha_idx : 0]);
        }
#endif
    } else {
        /* Unfreeze Sony's double-buffer swap, restore CP widgets & stock VDF, clear overlay */
        hui_rect_t full = {0, 0, HUI_WIDTH, HUI_HEIGHT};
        g_osd16_valid = false;
        g_snap.valid  = false;
        xr_set_cp_osd_hidden(rt, false);
#if HUI_ENABLE_LIVE_WRITES
        g_drag_hw_pending = false;
        xr_set_vdf_osd_alpha(rt, 100u);
#endif
        xr_set_swap_freeze(rt, 0);
        xr_blit_fb(rt, NULL, full);
    }
}

static inline hui_rect_t rect_union(hui_rect_t a, hui_rect_t b)
{
    if (a.w <= 0 || a.h <= 0) return b;
    if (b.w <= 0 || b.h <= 0) return a;
    int x0 = (a.x < b.x) ? a.x : b.x;
    int y0 = (a.y < b.y) ? a.y : b.y;
    int ax1 = a.x + a.w, bx1 = b.x + b.w;
    int ay1 = a.y + a.h, by1 = b.y + b.h;
    int x1 = (ax1 > bx1) ? ax1 : bx1;
    int y1 = (ay1 > by1) ? ay1 : by1;
    hui_rect_t r = {x0, y0, x1 - x0, y1 - y0};
    return r;
}

static bool cam_differs_only_in_setting(const hui_camera_state_t *a, const hui_camera_state_t *b,
                                        hui_setting_id_t id)
{
    hui_camera_state_t tmp = *a;
    switch (id) {
        case HUI_SET_SHUTTER:       tmp.shutter_idx       = b->shutter_idx;       break;
        case HUI_SET_APERTURE:      tmp.aperture_idx      = b->aperture_idx;      break;
        case HUI_SET_ISO:           tmp.iso_idx           = b->iso_idx;           break;
        case HUI_SET_EV_COMP:       tmp.ev_idx            = b->ev_idx;            break;
        case HUI_SET_WHITE_BALANCE:
        case HUI_SET_WB_KELVIN:     tmp.wb_kelvin_idx     = b->wb_kelvin_idx;     break;
        case HUI_SET_AF_MODE:       tmp.af_mode_idx       = b->af_mode_idx;       break;
        case HUI_SET_TRACKING_SENS: tmp.tracking_sens_idx = b->tracking_sens_idx; break;
        case HUI_SET_BRIGHTNESS:    tmp.brightness_idx    = b->brightness_idx;    break;
        case HUI_SET_AUDIO_GAIN:    tmp.audio_gain_idx    = b->audio_gain_idx;    break;
        default:                    return false;
    }
    return hui_memeq(&tmp, b, sizeof(tmp));
}

/* Airtight partial dirty-rect computation: defaults to full-screen on ANY structural change. */
static hui_rect_t xr_compute_dirty_rect(const hui_state_t *st)
{
    hui_rect_t full = {0, 0, HUI_WIDTH, HUI_HEIGHT};
    if (!g_snap.valid || !g_osd16_valid ||
        st->modal != g_snap.modal ||
        st->active_tab != g_snap.active_tab ||
        st->wb_tint_view != g_snap.wb_tint_view ||
        st->cam.theme_idx != g_snap.cam.theme_idx ||
        st->cam.shoot_mode != g_snap.cam.shoot_mode) {
        return full;
    }

    if (st->modal == HUI_MODAL_NONE) {
        bool cam_same = hui_memeq(&st->cam, &g_snap.cam, sizeof(st->cam));
        hui_rect_t dirty = {0, 0, 0, 0};

        if (st->focused_tile != g_snap.focused_tile) {
            if (g_snap.focused_tile >= 0 && g_snap.focused_tile < 6)
                dirty = rect_union(dirty, hui_layout_tile(st->active_tab, g_snap.focused_tile));
            else if (g_snap.focused_tile == 6 && st->active_tab == HUI_TAB_SYSTEM)
                dirty = rect_union(dirty, hui_layout_system_exit_btn());
            if (st->focused_tile >= 0 && st->focused_tile < 6)
                dirty = rect_union(dirty, hui_layout_tile(st->active_tab, st->focused_tile));
            else if (st->focused_tile == 6 && st->active_tab == HUI_TAB_SYSTEM)
                dirty = rect_union(dirty, hui_layout_system_exit_btn());
        }
        if (st->pressed_tile != g_snap.pressed_tile) {
            if (g_snap.pressed_tile >= 0 && g_snap.pressed_tile < 6)
                dirty = rect_union(dirty, hui_layout_tile(st->active_tab, g_snap.pressed_tile));
            if (st->pressed_tile >= 0 && st->pressed_tile < 6)
                dirty = rect_union(dirty, hui_layout_tile(st->active_tab, st->pressed_tile));
        }

        if (cam_same) {
            return dirty;
        }

        /* Dial scrub fast path: verify ONLY the focused tile's camera field changed */
        if (st->focused_tile >= 0 && st->focused_tile < 6) {
            hui_setting_id_t sid = hui_tab_tile_setting_ex(st, st->active_tab, st->focused_tile);
            if (cam_differs_only_in_setting(&g_snap.cam, &st->cam, sid)) {
                return rect_union(dirty, hui_layout_tile(st->active_tab, st->focused_tile));
            }
        }
        return full;
    }

    if (st->modal == HUI_MODAL_PICKER_SCALE &&
        !st->wb_tint_view &&
        st->picker_setting == g_snap.picker_setting &&
        st->picker_setting != HUI_SET_WHITE_BALANCE) {
        bool cam_same = hui_memeq(&st->cam, &g_snap.cam, sizeof(st->cam));
        if (cam_same && (st->drag_px_accum != g_snap.drag_px_accum ||
                         st->dragging_scale != g_snap.dragging_scale)) {
            /* Sub-step touch drag: ONLY the vernier ruler track moved! */
            hui_rect_t trk = (st->picker_setting == HUI_SET_ISO)
                ? hui_layout_iso_scale_track()
                : hui_layout_picker_scale_track();
            return trk;
        }
        if (cam_differs_only_in_setting(&g_snap.cam, &st->cam, st->picker_setting)) {
            /* Value step on scale picker: hero readout + histogram + ruler + presets (skips header & inline) */
            hui_rect_t band = {0, HUI_MODAL_HDR_H, HUI_WIDTH, 380 - HUI_MODAL_HDR_H};
            return band;
        }
    }

    return full;
}

static void xr_render_and_blit(xr_runtime_t *rt, hui_state_t *st)
{
    hui_rect_t dirty_r = xr_compute_dirty_rect(st);
    st->dirty = false;
    if (dirty_r.w <= 0 || dirty_r.h <= 0) return;

    hui_render_clipped(st, g_fb, dirty_r);
    xr_blit_fb(rt, g_fb, dirty_r);

    g_snap.valid          = g_osd16_valid;
    g_snap.modal          = st->modal;
    g_snap.active_tab     = st->active_tab;
    g_snap.picker_setting = st->picker_setting;
    g_snap.wb_tint_view   = st->wb_tint_view;
    g_snap.focused_tile   = st->focused_tile;
    g_snap.pressed_tile   = st->pressed_tile;
    g_snap.dragging_scale = st->dragging_scale;
    g_snap.drag_px_accum  = st->drag_px_accum;
    g_snap.cam            = st->cam;
}

/* Stock Sony MENU escape hatch: 2 -> next MENU opens Sony's stock menu, 1 -> next MENU closes it cleanly */
static int g_stock_menu_passthrough = 0;

static void xr_on_exit_to_stock(void *ctx)
{
    g_stock_menu_passthrough = 2;
    xr_on_overlay_toggle(ctx, false);
}

/* TLC-verified UIThread vs USBThread spinlock + DOWN-owner tracking (A1II_OverlayConcurrency.tla) */
static volatile int g_ui_lock = 0;
static uint32_t     g_hui_owned_key = 0;
static bool         g_hui_owned_touch = false;
static int          g_local_drag_busy = 0;

static inline void xr_lock(void) {
    while (__atomic_test_and_set(&g_ui_lock, __ATOMIC_ACQUIRE)) {
        /* short bounded spin — handler runs in microseconds */
    }
}

static inline void xr_unlock(void) {
    __atomic_clear(&g_ui_lock, __ATOMIC_RELEASE);
}

static inline void xr_update_local_drag_busy(void) {
    int busy = g_hui.dragging_scale ? 1 : 0;
#if HUI_ENABLE_LIVE_WRITES
    if (g_drag_hw_pending) busy = 1;
#endif
    __atomic_store_n(&g_local_drag_busy, busy, __ATOMIC_RELEASE);
}

#if HUI_ENABLE_LINK
/* ---- Opt-in RAM-Only VoidSony Link TCB Adapter (VLK1, OFF by default) ----
 * Invariants (docs/specs/VOIDSONY_LINK_TCB_SPEC.md):
 * - Network worker NEVER acquires xr_lock(), NEVER calls xr_render_and_blit(),
 *   NEVER reads/writes g_hui, and NEVER calls generic xr_apply_setting().
 * - Only guarded 5-instruction readback accessors and allowlisted native
 *   MODEL_DATA_LOCK-serialized setters are reachable from the TCB.
 * - Local drag (dragging_scale || g_drag_hw_pending) returns VLK_RES_BUSY.
 */
static int g_link_desired = 0;

void xr_link_request_desired(int want) {
    __atomic_store_n(&g_link_desired, want ? 1 : 0, __ATOMIC_RELEASE);
}

static uint32_t xr_vlk_body_tag(void) {
    const char *s = HUI_BODY_TAG_STR;
    uint32_t t = 0;
    for (int i = 0; i < 4 && s[i]; ++i) {
        t |= ((uint32_t)(uint8_t)s[i]) << (i * 8);
    }
    return t;
}

static uint32_t xr_vlk_fw_ver(void) {
    const char *s = HUI_BODY_FW_VERSION_STR;
    uint32_t maj = 0, min = 0;
    while (*s >= '0' && *s <= '9') { maj = maj * 10u + (uint32_t)(*s++ - '0'); }
    if (*s == '.') {
        s++;
        while (*s >= '0' && *s <= '9') { min = min * 10u + (uint32_t)(*s++ - '0'); }
    }
    return maj * 100u + min;
}

static void xr_vlk_sample_state(void *ctx, vlk_telemetry_t *out) {
    const xr_runtime_t *rt = (const xr_runtime_t *)ctx;
    out->body_tag      = xr_vlk_body_tag();
    out->fw_ver        = xr_vlk_fw_ver();
    out->battery       = 0u;
    out->mode          = 0xFFu;
    out->valid_mask    = 0u;
    out->shutter_idx   = -1;
    out->aperture_idx  = -1;
    out->lens_f_min    = -1;
    out->lens_f_max    = -1;
    out->wb_kelvin_idx = -1;
    out->focus_pos     = 0u;
    out->lcd_bright    = -1;

    if (!rt || !rt->appfw_base || !rt->appfw_guards_ok) return;

    pfn_sysmode_acc fn_sm = (pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_SYSTEM_MODE);
    uint32_t *pmode = fn_sm();
    if (pmode) {
        if (*pmode == HUI_BODY_SYSMODE_STILLS)        { out->mode = 0u; out->valid_mask |= VLK_VALID_MODE; }
        else if (*pmode == HUI_BODY_SYSMODE_MOVIE)    { out->mode = 1u; out->valid_mask |= VLK_VALID_MODE; }
        else if (*pmode == HUI_BODY_SYSMODE_PLAYBACK) { out->mode = 2u; out->valid_mask |= VLK_VALID_MODE; }
    }

    if (!rt->grm_present) return;

#if HUI_BODY_HAS_ACC_BATTERY
    if (guard_match2(rt->appfw_base, HUI_BODY_APPFW_ACC_BATTERY,
                     HUI_BODY_GUARD_ACC_BATTERY_W0, HUI_BODY_GUARD_ACC_BATTERY_W1)) {
        uint32_t *pbat = ((pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_BATTERY))();
        if (pbat && *pbat > 0u && *pbat <= 100u) {
            out->battery = (uint8_t)(*pbat);
            out->valid_mask |= VLK_VALID_BATTERY;
        }
    }
#endif
#if HUI_BODY_HAS_ACC_SHUTTER_SPD
    if (guard_match2(rt->appfw_base, HUI_BODY_APPFW_ACC_SHUTTER_SPD,
                     HUI_BODY_GUARD_ACC_SHUTTER_SPD_W0, HUI_BODY_GUARD_ACC_SHUTTER_SPD_W1)) {
        const volatile uint32_t *ps = ((pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_SHUTTER_SPD))();
        if (ps) {
            int si = match_shutter(ps[0], ps[1]);
            if (si >= 0) {
                out->shutter_idx = (int16_t)si;
                out->valid_mask |= VLK_VALID_SHUTTER;
            }
        }
    }
#endif
#if HUI_BODY_HAS_ACC_F_NUMBER
    if (guard_match2(rt->appfw_base, HUI_BODY_APPFW_ACC_F_NUMBER,
                     HUI_BODY_GUARD_ACC_F_NUMBER_W0, HUI_BODY_GUARD_ACC_F_NUMBER_W1)) {
        const volatile uint16_t *pf = (const volatile uint16_t *)((pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_F_NUMBER))();
        if (pf && *pf >= 100u && *pf <= 3200u) {
            out->aperture_idx = (int16_t)match_f100(*pf);
            out->valid_mask |= VLK_VALID_APERTURE;
        }
    }
#endif
#if HUI_BODY_HAS_ACC_F_NUM_MIN && HUI_BODY_HAS_ACC_F_NUM_MAX
    if (guard_match2(rt->appfw_base, HUI_BODY_APPFW_ACC_F_NUM_MIN,
                     HUI_BODY_GUARD_ACC_F_NUM_MIN_W0, HUI_BODY_GUARD_ACC_F_NUM_MIN_W1) &&
        guard_match2(rt->appfw_base, HUI_BODY_APPFW_ACC_F_NUM_MAX,
                     HUI_BODY_GUARD_ACC_F_NUM_MAX_W0, HUI_BODY_GUARD_ACC_F_NUM_MAX_W1)) {
        const volatile uint16_t *pmin = (const volatile uint16_t *)((pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_F_NUM_MIN))();
        const volatile uint16_t *pmax = (const volatile uint16_t *)((pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_F_NUM_MAX))();
        if (pmin && pmax && *pmin >= 100u && *pmax <= 3200u && *pmin <= *pmax) {
            out->lens_f_min = (int16_t)match_f100(*pmin);
            out->lens_f_max = (int16_t)match_f100(*pmax);
            out->valid_mask |= VLK_VALID_LENS_BOUNDS;
        }
    }
#endif
#if HUI_BODY_HAS_ACC_WB_TEMP_IDX
    if (guard_match2(rt->appfw_base, HUI_BODY_APPFW_ACC_WB_TEMP_IDX,
                     HUI_BODY_GUARD_ACC_WB_TEMP_IDX_W0, HUI_BODY_GUARD_ACC_WB_TEMP_IDX_W1)) {
        uint32_t *pwb = ((pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_WB_TEMP_IDX))();
        if (pwb && *pwb <= 74u) {
            out->wb_kelvin_idx = (int16_t)(*pwb);
            out->valid_mask |= VLK_VALID_WB_KELVIN;
        }
    }
#endif
#if HUI_BODY_HAS_ACC_NORM_FOCUS_POS
    if (guard_match2(rt->appfw_base, HUI_BODY_APPFW_ACC_NORM_FOCUS_POS,
                     HUI_BODY_GUARD_ACC_NORM_FOCUS_POS_W0, HUI_BODY_GUARD_ACC_NORM_FOCUS_POS_W1)) {
        const volatile uint16_t *pfp = (const volatile uint16_t *)((pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_NORM_FOCUS_POS))();
        if (pfp) {
            out->focus_pos = *pfp;
            out->valid_mask |= VLK_VALID_FOCUS_POS;
        }
    }
#endif
#if HUI_BODY_HAS_ACC_LCD_BRIGHT
    if (guard_match2(rt->appfw_base, HUI_BODY_APPFW_ACC_LCD_BRIGHT,
                     HUI_BODY_GUARD_ACC_LCD_BRIGHT_W0, HUI_BODY_GUARD_ACC_LCD_BRIGHT_W1)) {
        uint32_t *pbr = ((pfn_sysmode_acc)(rt->appfw_base + HUI_BODY_APPFW_ACC_LCD_BRIGHT))();
        if (pbr && *pbr <= 4u) {
            out->lcd_bright = (int16_t)(*pbr);
            out->valid_mask |= VLK_VALID_LCD_BRIGHT;
        }
    }
#endif
}

#if HUI_ENABLE_LIVE_WRITES
static bool xr_vlk_call_api1(uint64_t base, uint64_t va, uint32_t w0, uint32_t w1,
                             void **api, int32_t arg) {
    if (!va || !guard_match2(base, va, w0, w1)) return false;
    ((pfn_api_i32)(base + va))(api, arg);
    return true;
}
#endif

static vlk_result_t xr_vlk_exec_cmd(void *ctx, const vlk_cmd_t *cmd) {
    const xr_runtime_t *rt = (const xr_runtime_t *)ctx;
    if (!cmd) return VLK_RES_INVALID;

    if (cmd->op == VLK_OP_PING) {
        return (cmd->arg0 == 0 && cmd->arg1 == 0) ? VLK_RES_OK : VLK_RES_INVALID;
    }

    if (cmd->op == VLK_OP_STEP_RELATIVE) {
        if (cmd->arg1 < -12 || cmd->arg1 > 12 || cmd->arg1 == 0) return VLK_RES_INVALID;
        if (cmd->arg0 < VLK_TGT_SHUTTER || cmd->arg0 > VLK_TGT_CREATIVE_LOOK) return VLK_RES_UNSUPPORTED;
        if (__atomic_load_n(&g_local_drag_busy, __ATOMIC_ACQUIRE)) return VLK_RES_BUSY;
#if HUI_ENABLE_LIVE_WRITES
        if (!rt || !rt->appfw_base || !rt->appfw_guards_ok || !rt->grm_present) return VLK_RES_UNAVAILABLE;
        uint64_t base = rt->appfw_base;
        void *api_obj = (void *)(base + HUI_BODY_APPFW_MODEL_API_SINGLETON);
        int32_t delta = cmd->arg1;
        switch (cmd->arg0) {
            case VLK_TGT_SHUTTER:
#if HUI_BODY_HAS_SET_API_SET_SHUT_DRIVE
                if (guard_match2(base, HUI_BODY_APPFW_API_SET_SHUT_DRIVE,
                                 HUI_BODY_GUARD_SET_API_SET_SHUT_DRIVE_W0, HUI_BODY_GUARD_SET_API_SET_SHUT_DRIVE_W1)) {
                    ((pfn_api_i32_i32)(base + HUI_BODY_APPFW_API_SET_SHUT_DRIVE))(&api_obj, delta, 0);
                    return VLK_RES_OK;
                }
#endif
                return VLK_RES_UNAVAILABLE;
            case VLK_TGT_APERTURE: {
                vlk_telemetry_t tel;
                xr_vlk_sample_state(ctx, &tel);
                if ((tel.valid_mask & (VLK_VALID_APERTURE | VLK_VALID_LENS_BOUNDS)) !=
                    (VLK_VALID_APERTURE | VLK_VALID_LENS_BOUNDS) ||
                    tel.lens_f_min < 0 || tel.lens_f_max < tel.lens_f_min ||
                    tel.aperture_idx < tel.lens_f_min || tel.aperture_idx > tel.lens_f_max) {
                    return VLK_RES_UNAVAILABLE;
                }
                int32_t target = (int32_t)tel.aperture_idx + delta;
                if (target < tel.lens_f_min) target = tel.lens_f_min;
                if (target > tel.lens_f_max) target = tel.lens_f_max;
                int32_t eff = target - (int32_t)tel.aperture_idx;
                if (eff == 0) return VLK_RES_OK;
#if HUI_BODY_HAS_SET_API_SET_IRIS_DRIVE
                return xr_vlk_call_api1(base, HUI_BODY_APPFW_API_SET_IRIS_DRIVE,
                                        HUI_BODY_GUARD_SET_API_SET_IRIS_DRIVE_W0,
                                        HUI_BODY_GUARD_SET_API_SET_IRIS_DRIVE_W1,
                                        &api_obj, eff) ? VLK_RES_OK : VLK_RES_UNAVAILABLE;
#else
                return VLK_RES_UNAVAILABLE;
#endif
            }
            case VLK_TGT_ISO:
            case VLK_TGT_EV:
            case VLK_TGT_WB_MODE:
            case VLK_TGT_AF_AREA:
            case VLK_TGT_CREATIVE_LOOK: {
                size_t idx = (size_t)(cmd->arg0 - VLK_TGT_ISO);
                if (idx >= sizeof(k_step_apis) / sizeof(k_step_apis[0])) return VLK_RES_UNSUPPORTED;
                const step_api_t *sa = &k_step_apis[idx];
                bool ok = (delta > 0)
                    ? xr_vlk_call_api1(base, sa->next_va, sa->next_w0, sa->next_w1, &api_obj, delta)
                    : xr_vlk_call_api1(base, sa->prev_va, sa->prev_w0, sa->prev_w1, &api_obj, delta);
                return ok ? VLK_RES_OK : VLK_RES_UNAVAILABLE;
            }
            default:
                return VLK_RES_UNSUPPORTED;
        }
#else
        (void)rt;
        return VLK_RES_UNAVAILABLE;
#endif
    }

    if (cmd->op == VLK_OP_SET_ABSOLUTE) {
        if (cmd->arg0 == VLK_TGT_WB_KELVIN) {
            if (cmd->arg1 < 0 || cmd->arg1 > 74) return VLK_RES_INVALID;
            if (__atomic_load_n(&g_local_drag_busy, __ATOMIC_ACQUIRE)) return VLK_RES_BUSY;
#if HUI_ENABLE_LIVE_WRITES && HUI_BODY_HAS_SET_API_SET_WB_TEMP
            if (!rt || !rt->appfw_base || !rt->appfw_guards_ok || !rt->grm_present) return VLK_RES_UNAVAILABLE;
            uint64_t base = rt->appfw_base;
            void *api_obj = (void *)(base + HUI_BODY_APPFW_MODEL_API_SINGLETON);
            return xr_vlk_call_api1(base, HUI_BODY_APPFW_API_SET_WB_TEMP,
                                    HUI_BODY_GUARD_SET_API_SET_WB_TEMP_W0,
                                    HUI_BODY_GUARD_SET_API_SET_WB_TEMP_W1,
                                    &api_obj, 2500 + cmd->arg1 * 100) ? VLK_RES_OK : VLK_RES_UNAVAILABLE;
#else
            (void)rt;
            return VLK_RES_UNAVAILABLE;
#endif
        }
        if (cmd->arg0 == VLK_TGT_FOCUS_ABS) {
            if (cmd->arg1 < 0 || cmd->arg1 > 65535) return VLK_RES_INVALID;
            if (__atomic_load_n(&g_local_drag_busy, __ATOMIC_ACQUIRE)) return VLK_RES_BUSY;
#if HUI_ENABLE_LIVE_WRITES && HUI_BODY_HAS_SET_API_SET_NORM_ABS_FOCUS
            if (!rt || !rt->appfw_base || !rt->appfw_guards_ok || !rt->grm_present) return VLK_RES_UNAVAILABLE;
            uint64_t base = rt->appfw_base;
            void *api_obj = (void *)(base + HUI_BODY_APPFW_MODEL_API_SINGLETON);
            return xr_vlk_call_api1(base, HUI_BODY_APPFW_API_SET_NORM_ABS_FOCUS,
                                    HUI_BODY_GUARD_SET_API_SET_NORM_ABS_FOCUS_W0,
                                    HUI_BODY_GUARD_SET_API_SET_NORM_ABS_FOCUS_W1,
                                    &api_obj, cmd->arg1) ? VLK_RES_OK : VLK_RES_UNAVAILABLE;
#else
            (void)rt;
            return VLK_RES_UNAVAILABLE;
#endif
        }
        return VLK_RES_UNSUPPORTED;
    }

    return VLK_RES_UNSUPPORTED;
}

typedef struct {
    int            version;
    int            width;
    unsigned char *data;
} xr_qrcode_t;
typedef xr_qrcode_t *(*pfn_qr_encode_t)(const char *str, int ver, int lvl, int hint, int cs);
typedef void         (*pfn_qr_free_t)(xr_qrcode_t *qr);

static void xr_encode_link_qr(hui_state_t *st, const char *url) {
    st->link_qr_width = 0;
    for (size_t i = 0; i < sizeof(st->link_qr_bits); ++i) st->link_qr_bits[i] = 0;
    if (!url || !url[0]) return;
    pfn_qr_encode_t fn_enc  = (pfn_qr_encode_t)dlsym((void *)0, "QRcode_encodeString");
    pfn_qr_free_t   fn_free = (pfn_qr_free_t)dlsym((void *)0, "QRcode_free");
    if (!fn_enc || !fn_free) return;
    /* level=0 (QR_ECLEVEL_L), hint=2 (QR_MODE_8), casesensitive=1 */
    xr_qrcode_t *qr = fn_enc(url, 0, 0, 2, 1);
    if (!qr) return;
    if (qr->width > 0 && qr->width <= 45 && qr->data) {
        int w = qr->width;
        for (int y = 0; y < w; ++y) {
            for (int x = 0; x < w; ++x) {
                if (qr->data[y * w + x] & 1u) {
                    int bit = y * w + x;
                    if ((bit >> 3) < (int)sizeof(st->link_qr_bits)) {
                        st->link_qr_bits[bit >> 3] |= (uint8_t)(1u << (bit & 7));
                    }
                }
            }
        }
        st->link_qr_width = w;
    }
    fn_free(qr);
}

static void xr_link_sync_lifecycle(void) {
    int  want = __atomic_load_n(&g_link_desired, __ATOMIC_ACQUIRE);
    bool have = hui_link_tcb_is_running();
    if ((want != 0) == have) return;

    if (want) {
        vlk_config_t cfg;
        memset(&cfg, 0, sizeof(cfg));
        cfg.ctx           = &g_rt;
        cfg.exec_cmd      = xr_vlk_exec_cmd;
        cfg.sample_state  = xr_vlk_sample_state;
        cfg.port          = VLK_DEFAULT_PORT;
        cfg.loopback_only = false;

        if (hui_link_tcb_start(&cfg)) {
            char url[VLK_URL_CAP];
            url[0] = '\0';
            (void)hui_link_tcb_get_url(url);
            xr_lock();
            if (!g_rt.shutting_down) {
                hui_str_copy(g_hui.link_url, (int)sizeof(g_hui.link_url), url);
                xr_encode_link_qr(&g_hui, g_hui.link_url);
                g_hui.dirty = true;
                if (g_hui.overlay_open) xr_render_and_blit(&g_rt, &g_hui);
            }
            xr_unlock();
        } else {
            __atomic_store_n(&g_link_desired, 0, __ATOMIC_RELEASE);
            xr_lock();
            if (!g_rt.shutting_down) {
                g_hui.cam.link_remote_on = 0;
                g_hui.link_url[0] = '\0';
                g_hui.link_qr_width = 0;
                g_hui.dirty = true;
                if (g_hui.overlay_open) xr_render_and_blit(&g_rt, &g_hui);
            }
            xr_unlock();
        }
    } else {
        hui_link_tcb_stop();
        xr_lock();
        if (!g_rt.shutting_down) {
            g_hui.link_url[0] = '\0';
            g_hui.link_qr_width = 0;
            g_hui.dirty = true;
            if (g_hui.overlay_open) xr_render_and_blit(&g_rt, &g_hui);
        }
        xr_unlock();
    }
}
#endif

static uint32_t key_on_for_off(uint32_t code) {
    switch (code) {
        case 0x02010001U: return HUI_BODY_EV_KEY_UP_ON;
        case 0x02010004U: return HUI_BODY_EV_KEY_DOWN_ON;
        case 0x02010007U: return HUI_BODY_EV_KEY_LEFT_ON;
        case 0x0201000AU: return HUI_BODY_EV_KEY_RIGHT_ON;
        case 0x0201000DU:
        case 0x0201000EU: return HUI_BODY_EV_KEY_ENTER_ON;
        case 0x02010010U: return HUI_BODY_EV_KEY_MENU_ON;
        case 0x02010012U: return HUI_BODY_EV_JOY_UP_ON;
        case 0x02010015U: return HUI_BODY_EV_JOY_DOWN_ON;
        case 0x02010018U: return HUI_BODY_EV_JOY_LEFT_ON;
        case 0x0201001BU: return HUI_BODY_EV_JOY_RIGHT_ON;
        case 0x0201001EU:
        case 0x0201001FU: return HUI_BODY_EV_JOY_ENTER_ON;
        case 0x02020001U:
        case 0x02020002U: return HUI_BODY_EV_KEY_FN_ON;
        case 0x02030001U: return HUI_BODY_EV_KEY_DELETE_ON;
        case 0x02150001U: return HUI_BODY_EV_KEY_C1_ON;
        case 0x02150004U: return HUI_BODY_EV_KEY_C2_ON;
        case 0x02150007U: return HUI_BODY_EV_KEY_C3_ON;
        case 0x0215000AU: return HUI_BODY_EV_KEY_C4_ON;
        default: return 0;
    }
}

static bool key_has_off_event(uint32_t code) {
    switch (code) {
        case HUI_BODY_EV_KEY_UP_ON:
        case HUI_BODY_EV_KEY_DOWN_ON:
        case HUI_BODY_EV_KEY_LEFT_ON:
        case HUI_BODY_EV_KEY_RIGHT_ON:
        case HUI_BODY_EV_KEY_ENTER_ON:
        case HUI_BODY_EV_KEY_MENU_ON:
        case HUI_BODY_EV_JOY_UP_ON:
        case HUI_BODY_EV_JOY_DOWN_ON:
        case HUI_BODY_EV_JOY_LEFT_ON:
        case HUI_BODY_EV_JOY_RIGHT_ON:
        case HUI_BODY_EV_JOY_ENTER_ON:
        case HUI_BODY_EV_KEY_FN_ON:
        case HUI_BODY_EV_KEY_DELETE_ON:
        case HUI_BODY_EV_KEY_C1_ON:
        case HUI_BODY_EV_KEY_C2_ON:
        case HUI_BODY_EV_KEY_C3_ON:
        case HUI_BODY_EV_KEY_C4_ON:
            return true;
        default:
            return false;
    }
}

/* ------------------------------------------------------------------ Compact Trampoline Context */
__attribute__((visibility("default"))) int  hui_xr_on_input_event(void *ds_event);
__attribute__((visibility("default"))) int  hui_xr_on_touch(int finger, int raw_x, int raw_y, int action);
__attribute__((visibility("default"))) void hui_xr_shutdown(void);

static inline void xr_sync_open_flag(void)
{
    g_tramp_ctx.open_flag = g_hui.overlay_open ? 1u : 0u;
}

__attribute__((visibility("default")))
void *hui_xr_get_tramp_ctx(void)
{
    return (void *)&g_tramp_ctx;
}

/* ------------------------------------------------------------------ Runtime Initialization */
__attribute__((visibility("default")))
void hui_xr_init(uint64_t appfw_base)
{
    if (g_rt.initialized) return;
    g_rt.appfw_base = appfw_base;
    g_rt.shutting_down = false;
    g_rt.appfw_guards_ok = false;

    if (appfw_base != 0) {
#if HUI_BODY_HAS_GET_ISO_GUARD
        const volatile uint32_t *g = (const volatile uint32_t *)(appfw_base + HUI_BODY_APPFW_GET_ISO_SENSITIVITY);
        if (g[0] == HUI_BODY_APPFW_GET_ISO_GUARD_W0 && g[1] == HUI_BODY_APPFW_GET_ISO_GUARD_W1 &&
            g[2] == HUI_BODY_APPFW_GET_ISO_GUARD_W2 && g[3] == HUI_BODY_APPFW_GET_ISO_GUARD_W3) {
            g_rt.appfw_guards_ok = true;
        }
#else
        const volatile uint32_t *h = (const volatile uint32_t *)(appfw_base + HUI_BODY_APPFW_PROCESS_INPUT_EVENT);
        if (h[1] == HUI_BODY_APPFW_HOOK_GUARD_W1 &&
            h[2] == HUI_BODY_APPFW_HOOK_GUARD_W2 &&
            h[3] == HUI_BODY_APPFW_HOOK_GUARD_W3) {
            g_rt.appfw_guards_ok = true;
        }
#endif
    }

    xr_resolve_grm(&g_rt);

    hui_camera_backend_t be;
    be.ctx               = &g_rt;
    be.sync_from_camera  = xr_sync_from_camera;
    be.apply_setting     = xr_apply_setting;
    be.on_overlay_toggle = xr_on_overlay_toggle;
    be.on_exit_to_stock  = xr_on_exit_to_stock;

    hui_gfx_prewarm_fonts();
    hui_state_init(&g_hui, &be);
    g_hui.fsm_screen   = HUI_FSM_NONE;
    g_hui.overlay_open = false;
    g_hui_owned_key    = 0;
    g_hui_owned_touch  = false;
    g_stock_menu_passthrough = 0;
    g_osd16_valid      = false;
    g_snap.valid       = false;
    g_tramp_ctx.open_flag   = 0;
    g_tramp_ctx.input_fn    = (uint64_t)(uintptr_t)&hui_xr_on_input_event;
    g_tramp_ctx.touch_fn    = (uint64_t)(uintptr_t)&hui_xr_on_touch;
    g_tramp_ctx.shutdown_fn = (uint64_t)(uintptr_t)&hui_xr_shutdown;
    __atomic_store_n(&g_local_drag_busy, 0, __ATOMIC_RELEASE);
#if HUI_ENABLE_LINK
    __atomic_store_n(&g_link_desired, 0, __ATOMIC_RELEASE);
    hui_link_tcb_reset_for_init();
#endif
    g_rt.initialized        = true;
}

__attribute__((visibility("default")))
const volatile uint8_t *hui_xr_open_flag_ptr(void)
{
    return &g_tramp_ctx.open_flag;
}

__attribute__((visibility("default")))
void hui_xr_shutdown(void)
{
    /* Synchronized with UIThread so shutdown can NEVER race MENU_ON & leave swap frozen */
    xr_lock();
    g_rt.shutting_down = true;
    g_tramp_ctx.open_flag = 0u;
    if (g_rt.initialized && g_hui.fsm_screen != HUI_FSM_NONE) {
        hui_fsm_apply(&g_hui, HUI_FSM_EV_CAMERA_PRIORITY);
    }
    xr_set_cp_osd_hidden(&g_rt, false);
#if HUI_ENABLE_LIVE_WRITES
    g_drag_hw_pending = false;
    xr_set_vdf_osd_alpha(&g_rt, 100u);
#endif
    g_hui_owned_key    = 0;
    g_hui_owned_touch  = false;
    g_stock_menu_passthrough = 0;
    g_osd16_valid      = false;
    g_snap.valid       = false;
    g_rt.cached_bmp    = NULL;
    __atomic_store_n(&g_local_drag_busy, 0, __ATOMIC_RELEASE);
    xr_sync_open_flag();
    xr_unlock();
#if HUI_ENABLE_LINK
    __atomic_store_n(&g_link_desired, 0, __ATOMIC_RELEASE);
    hui_link_tcb_shutdown();
#endif
}

/* ------------------------------------------------------------------ Input Event Entry (called from cave trampoline) */
static int  g_last_tx = 0;
static int  g_last_ty = 0;
static bool g_have_last_touch = false;

static hui_event_t translate_ds_event(const uint8_t *raw)
{
    hui_event_t ev;
    ev.type = HUI_EVT_NONE;
    ev.x = 0;
    ev.y = 0;

    uint32_t code = *(const uint32_t *)(raw + HUI_BODY_DSEVENT_OFF_EVENT_ID);
    int32_t raw_x = *(const int32_t *)(raw + HUI_BODY_DSEVENT_OFF_TOUCH_X);
    int32_t raw_y = *(const int32_t *)(raw + HUI_BODY_DSEVENT_OFF_TOUCH_Y);

    int tx = 0, ty = 0;
    hui_xr_map_touch((int)raw_x, (int)raw_y, g_rt.osd_w, g_rt.osd_h, &tx, &ty);

    switch (code) {
        case HUI_BODY_EV_TOUCH_PRESS:
        case HUI_BODY_EV_TOUCH_DOUBLE_TAP:
            g_last_tx = tx; g_last_ty = ty; g_have_last_touch = true;
            ev.type = HUI_EVT_TOUCH_DOWN; ev.x = tx; ev.y = ty;
            break;
        case HUI_BODY_EV_TOUCH_MOVE:
        case HUI_BODY_EV_TOUCH_FLICK:
        case HUI_BODY_EV_TOUCH_LONG_PRESS:
            g_last_tx = tx; g_last_ty = ty; g_have_last_touch = true;
            ev.type = HUI_EVT_TOUCH_MOVE; ev.x = tx; ev.y = ty;
            break;
        case HUI_BODY_EV_TOUCH_RELEASE:
            if (raw_x == 0 && raw_y == 0 && g_have_last_touch) {
                tx = g_last_tx; ty = g_last_ty;
            }
            g_have_last_touch = false;
            ev.type = HUI_EVT_TOUCH_UP; ev.x = tx; ev.y = ty;
            break;

        case HUI_BODY_EV_KEY_MENU_ON:      ev.type = HUI_EVT_BTN_MENU;   break;
        case HUI_BODY_EV_KEY_UP_ON:
        case HUI_BODY_EV_KEY_UP_REPEAT:
        case HUI_BODY_EV_JOY_UP_ON:        ev.type = HUI_EVT_BTN_UP;     break;
        case HUI_BODY_EV_KEY_DOWN_ON:
        case HUI_BODY_EV_KEY_DOWN_REPEAT:
        case HUI_BODY_EV_JOY_DOWN_ON:      ev.type = HUI_EVT_BTN_DOWN;   break;
        case HUI_BODY_EV_KEY_LEFT_ON:
        case HUI_BODY_EV_KEY_LEFT_REPEAT:
        case HUI_BODY_EV_JOY_LEFT_ON:      ev.type = HUI_EVT_BTN_LEFT;   break;
        case HUI_BODY_EV_KEY_RIGHT_ON:
        case HUI_BODY_EV_KEY_RIGHT_REPEAT:
        case HUI_BODY_EV_JOY_RIGHT_ON:     ev.type = HUI_EVT_BTN_RIGHT;  break;
        case HUI_BODY_EV_KEY_ENTER_ON:
        case HUI_BODY_EV_JOY_ENTER_ON:     ev.type = HUI_EVT_BTN_CENTER; break;
        case HUI_BODY_EV_KEY_FN_ON:        ev.type = HUI_EVT_BTN_FN;     break;
        case HUI_BODY_EV_KEY_DELETE_ON:    ev.type = HUI_EVT_BTN_TRASH;  break;
        case HUI_BODY_EV_KEY_C1_ON:        ev.type = HUI_EVT_BTN_C1;     break;
        case HUI_BODY_EV_KEY_C2_ON:        ev.type = HUI_EVT_BTN_C2;     break;
        case HUI_BODY_EV_KEY_C3_ON:        ev.type = HUI_EVT_BTN_C3;     break;
        case HUI_BODY_EV_KEY_C4_ON:        ev.type = HUI_EVT_BTN_C4;     break;

        case HUI_BODY_EV_FRONT_DIAL_RIGHT:
        case HUI_BODY_EV_WHEEL_RIGHT:      ev.type = HUI_EVT_DIAL_FRONT_CW;  break;
        case HUI_BODY_EV_FRONT_DIAL_LEFT:
        case HUI_BODY_EV_WHEEL_LEFT:       ev.type = HUI_EVT_DIAL_FRONT_CCW; break;
        case HUI_BODY_EV_REAR_DIAL_RIGHT:
        case HUI_BODY_EV_REAR_DIAL_L_RIGHT:ev.type = HUI_EVT_DIAL_REAR_CW;   break;
        case HUI_BODY_EV_REAR_DIAL_LEFT:
        case HUI_BODY_EV_REAR_DIAL_L_LEFT: ev.type = HUI_EVT_DIAL_REAR_CCW;  break;
        default: break;
    }
    return ev;
}

/*
 * Called by the appFw.so cave trampoline on every process_input_event().
 * Returns 1 if HUI consumed the event (trampoline overwrites ds_event+8 with NOOP),
 * or 0 to pass through untouched to Sony's stock firmware.
 */
__attribute__((visibility("default")))
int hui_xr_on_input_event(void *ds_event)
{
    if (!ds_event) return 0;
    xr_lock();
    if (g_rt.shutting_down) { xr_unlock(); return 0; }
    if (!g_rt.initialized) hui_xr_init(0);

    const uint8_t *raw = (const uint8_t *)ds_event;
    uint32_t code = *(const uint32_t *)(raw + HUI_BODY_DSEVENT_OFF_EVENT_ID);
    hui_event_t ev = translate_ds_event(raw);

    /* DOWN-owner pairing: if HUI consumed the matching KEY_ON, swallow its KEY_OFF
     * even if the overlay just closed (e.g. MENU_ON closed HUI -> swallow MENU_OFF).
     * Conversely, NEVER swallow a KEY_OFF whose KEY_ON went to Sony! */
    uint32_t paired_on = key_on_for_off(code);
    if (paired_on != 0) {
        if (g_hui_owned_key == paired_on) {
            if (code != 0x0201000EU && code != 0x0201001FU && code != 0x02020002U) {
                g_hui_owned_key = 0;
            }
            xr_unlock();
            return 1;
        }
        xr_unlock();
        return 0;
    }

    /* Closed gate (HUI_UI_FSM.tla ClosedGateStrict): when NONE, ONLY MENU opens HUI */
    bool was_open = (g_hui.fsm_screen != HUI_FSM_NONE);
    if (!was_open) {
        if (ev.type != HUI_EVT_BTN_MENU) {
            /* If user pressed Shutter/REC/PLAY/Power while inside Stock Sony Menu, re-arm HUI */
            if (g_stock_menu_passthrough == 1 &&
                (code == 0x02070000U || code == 0x020F00FAU || code == 0x02060002U ||
                 code == HUI_BODY_EV_KEY_PLAY_ON || code == 0x020F0003U || code == 0x020F0005U)) {
                g_stock_menu_passthrough = 0;
            }
            xr_unlock();
            return 0;
        }
        /* Stock Sony MENU escape hatch: pass 1st MENU (open Sony menu) & 2nd MENU (close it) through */
        if (g_stock_menu_passthrough > 0) {
            g_stock_menu_passthrough--;
            xr_unlock();
            return 0;
        }
    }

    bool consumed = false;
    if (ev.type != HUI_EVT_NONE) {
        consumed = hui_handle_event(&g_hui, ev);
        if (consumed && key_has_off_event(code)) {
            g_hui_owned_key = code;
        }
        if (g_hui.fsm_screen == HUI_FSM_NONE) {
            g_hui_owned_touch = false;
        }
        /* Re-sync live camera telemetry on every MENU open so live-view dial changes show immediately */
        if (!was_open && g_hui.overlay_open) {
            xr_sync_from_camera(&g_rt, &g_hui.cam);
            g_hui.dirty = true;
        }
#if HUI_BODY_EV_KEY_MENU_LONG != 0
    } else if (code == HUI_BODY_EV_KEY_MENU_LONG && was_open) {
        /* Long-press MENU inside HUI -> close HUI and arm Stock Sony MENU pass-through */
        g_stock_menu_passthrough = 2;
        hui_fsm_apply(&g_hui, HUI_FSM_EV_CAMERA_PRIORITY);
        g_hui_owned_touch = false;
        consumed = true;
#endif
    } else {
        /* Camera-priority physical controls (HUI_UI_FSM.tla CameraPriorityPasses):
         * Shutter, REC, PLAY, C5, and Power ALWAYS close HUI cleanly and pass to Sony. */
        switch (code) {
            case 0x02070000U:          /* CAP_ON (shutter) */
            case 0x020F00FAU:          /* S1_AND_S2_ON */
            case 0x02060002U:          /* MOVIE_ON */
            case HUI_BODY_EV_KEY_PLAY_ON:  /* PLAY_ON */
#if HUI_BODY_EV_KEY_C5_ON != 0
            case HUI_BODY_EV_KEY_C5_ON:    /* C5_ON (Speed Boost) */
#endif
            case 0x020F0003U:          /* MODEL_POWER */
            case 0x020F0004U:          /* POWER_ON */
            case 0x020F0005U:          /* POWER_OFF */
            case 0x020F0006U:          /* POWER */
                hui_fsm_apply(&g_hui, HUI_FSM_EV_CAMERA_PRIORITY);
                g_hui_owned_touch = false;
                consumed = false;
                break;
            default:
                consumed = false;
                break;
        }
    }
    if (consumed && g_hui.overlay_open && g_hui.dirty) {
        xr_render_and_blit(&g_rt, &g_hui);
    }

#if HUI_ENABLE_TRACE
    trace_str("ev="); trace_hex32(*(const uint32_t *)(raw + HUI_BODY_DSEVENT_OFF_EVENT_ID));
    trace_str(" c="); trace_int((int)*(const uint32_t *)(raw + 0));
    trace_str(" r="); trace_int((int)*(const int32_t *)(raw + HUI_BODY_DSEVENT_OFF_TOUCH_X));
    trace_str(",");   trace_int((int)*(const int32_t *)(raw + HUI_BODY_DSEVENT_OFF_TOUCH_Y));
    trace_str(" m="); trace_int(ev.x); trace_str(","); trace_int(ev.y);
    trace_str(" osd="); trace_int(g_rt.osd_w); trace_str("x"); trace_int(g_rt.osd_h);
    trace_str(" t="); trace_int((int)ev.type);
    trace_str(" o="); trace_int(was_open ? 1 : 0); trace_str("->"); trace_int(g_hui.overlay_open ? 1 : 0);
    trace_str(" con="); trace_int(consumed ? 1 : 0);
    trace_str("\n");
    g_trace_ev_cnt++;
    if (was_open != g_hui.overlay_open) {
        trace_flush();
    }
#endif
    xr_update_local_drag_busy();
    xr_sync_open_flag();
    xr_unlock();
#if HUI_ENABLE_LINK
    xr_link_sync_lifecycle();
#endif
    return consumed ? 1 : 0;
}

/*
 * Direct raw hardware touchscreen handler called from appFw.so pre-WidgetSystem hooks:
 *   0x1681bf8 (PRESS: action=1), 0x1681e90 (MOVE: action=2), 0x1681fa4 (RELEASE: action=0).
 */
__attribute__((visibility("default")))
int hui_xr_on_touch(int finger, int raw_x, int raw_y, int action)
{
    if (finger != 0) return 0;
    xr_lock();
    if (g_rt.shutting_down || !g_rt.initialized || g_hui.fsm_screen == HUI_FSM_NONE) {
        if (action == 0) {
            g_hui_owned_touch = false;
            g_have_last_touch = false;
        }
        xr_unlock();
        return 0;
    }

    hui_event_t ev;
    ev.type = HUI_EVT_NONE;
    ev.x = 0;
    ev.y = 0;

    if (action == 1) {
        g_hui_owned_touch = true;
    } else if (!g_hui_owned_touch) {
        /* Never swallow MOVE/RELEASE for a touch PRESS owned by Sony */
        xr_unlock();
        return 0;
    }

    if (action == 1 || action == 2) {
        int tx = 0, ty = 0;
        hui_xr_map_touch(raw_x, raw_y, g_rt.osd_w, g_rt.osd_h, &tx, &ty);
        if (action == 1) {
            g_last_drag_blit_ms = 0;
        } else if (g_have_last_touch) {
            int dx = tx - g_last_tx; if (dx < 0) dx = -dx;
            int dy = ty - g_last_ty; if (dy < 0) dy = -dy;
            if (dx < 2 && dy < 2) { xr_unlock(); return 0; }
        }
        g_last_tx = tx;
        g_last_ty = ty;
        g_have_last_touch = true;
        ev.type = (action == 1) ? HUI_EVT_TOUCH_DOWN : HUI_EVT_TOUCH_MOVE;
        ev.x = tx;
        ev.y = ty;
    } else if (action == 0) {
        ev.type = HUI_EVT_TOUCH_UP;
        ev.x = g_last_tx;
        ev.y = g_last_ty;
        g_have_last_touch = false;
        g_hui_owned_touch = false;
    } else {
        xr_unlock();
        return 0;
    }

#if HUI_ENABLE_TRACE
    bool was_open = g_hui.overlay_open;
#endif
    bool consumed = hui_handle_event(&g_hui, ev);
    if (consumed && g_hui.overlay_open && g_hui.dirty) {
        uint64_t now = hui_now_ms();
        /* Post-blit timestamp prevents queued TOUCH_MOVE backlog from piling up after finger stops */
        if (action != 2 || now == 0 || (now - g_last_drag_blit_ms) >= 20ULL) {
            xr_render_and_blit(&g_rt, &g_hui);
            g_last_drag_blit_ms = hui_now_ms();
        }
    }
#if HUI_ENABLE_LIVE_WRITES
    /* Commit ONE coalesced hardware command (e.g. iris_drive) right when drag finishes */
    if (!g_hui.dragging_scale && g_drag_hw_pending) {
        xr_flush_drag_hw(&g_rt);
    }
#endif
    xr_update_local_drag_busy();

#if HUI_ENABLE_TRACE
    trace_str("touch a="); trace_int(action);
    trace_str(" r="); trace_int(raw_x); trace_str(","); trace_int(raw_y);
    trace_str(" m="); trace_int(ev.x);  trace_str(","); trace_int(ev.y);
    trace_str(" o="); trace_int(was_open ? 1 : 0); trace_str("->"); trace_int(g_hui.overlay_open ? 1 : 0);
    trace_str("\n");
    if (was_open != g_hui.overlay_open) {
        trace_flush();
    }
#endif
    xr_unlock();
#if HUI_ENABLE_LINK
    xr_link_sync_lifecycle();
#endif
    return 0;
}
