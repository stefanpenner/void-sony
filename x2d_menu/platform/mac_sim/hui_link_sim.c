/*
 * hui_link_sim.c — Live macOS VoidSony Link Camera Simulator.
 *
 * Runs the exact same C99 hui_link.c substrate + x2d_menu/core/ engine as the camera,
 * JPEG-encodes the live 640x480 viewfinder/menu into /api/liveview.mjpg via ImageIO,
 * saves captured photos to a temporary DCIM folder served O_RDONLY via /api/media,
 * and supports live dlopen() hot-reload of x2d_menu/core/ via POST /api/dev/reload!
 */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE 1

#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#include <dlfcn.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "hui_gfx.h"
#include "hui_input.h"
#include "hui_link.h"
#include "hui_render.h"
#include "hui_state.h"

static volatile sig_atomic_t g_quit = 0;
static void on_sig(int s) { (void)s; g_quit = 1; }

static pthread_mutex_t g_fb_mu = PTHREAD_MUTEX_INITIALIZER;
static uint32_t g_fb_argb[HUI_WIDTH * HUI_HEIGHT];
static uint8_t  g_fb_rgba[HUI_WIDTH * HUI_HEIGHT * 4];
static hui_state_t g_st;
static bool g_recording = false;
static bool g_playback = false;
static uint32_t g_shot_count = 0;
static char g_dcim_dir[256] = "/tmp/voidsony_sim_dcim";

/* Hot-reloaded UI function pointers (default to statically linked core) */
typedef void (*pfn_render_t)(const hui_state_t *, hui_pixel_t *);
typedef bool (*pfn_handle_t)(hui_state_t *, hui_event_t);
typedef void (*pfn_tick_t)(hui_state_t *);

static void *g_ui_dl = NULL;
static char  g_ui_path[256] = {0};
static pfn_render_t g_fn_render = hui_render;
static pfn_handle_t g_fn_handle = hui_handle_event;
static pfn_tick_t   g_fn_tick   = hui_tick_timers;

static void render_sim_scene(uint32_t *fb, const hui_state_t *st, uint32_t tick) {
    /* Smooth darkroom optical horizon + subtle exposure/WB response */
    int ev_shift = (st->cam.ev_idx - 15) * 4;
    int wb_warm  = (st->cam.wb_kelvin_idx - 31) / 2;
    for (int y = 0; y < HUI_HEIGHT; ++y) {
        int grad = (y < 260) ? (18 + (y * 34) / 260) : (14 + ((HUI_HEIGHT - y) * 16) / 220);
        for (int x = 0; x < HUI_WIDTH; ++x) {
            int dx = x - 320, dy = y - 210;
            int glow = 26 - (dx * dx + dy * dy) / 2600;
            if (glow < 0) glow = 0;
            int r = grad + glow + ev_shift + wb_warm;
            int g = grad + glow + ev_shift + 4;
            int b = grad + glow + ev_shift + 16 - wb_warm;
            if (r < 4) r = 4; if (r > 240) r = 240;
            if (g < 4) g = 4; if (g > 240) g = 240;
            if (b < 6) b = 6; if (b > 245) b = 245;
            fb[y * HUI_WIDTH + x] = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
        }
    }
    /* Animated subtle AF box so live MJPEG visibly streams at 15+ fps */
    hui_surface_t s;
    hui_surface_init(&s, fb, HUI_WIDTH, HUI_HEIGHT);
    int ox = 288 + (int)((tick % 40u) < 20u ? (tick % 20u) : (40u - (tick % 40u))) - 10;
    hui_rect_t af = {ox, 204, 64, 64};
    hui_stroke_round_rect(&s, af, 2, 1.5f, g_recording ? 0xFFEE4444u : 0xCC55DDAAu);
    if (!st->overlay_open) {
        hui_render_l0_hud(st, fb);
    }
}

static size_t encode_rgba_jpeg(const uint8_t *rgba, uint8_t *out, size_t out_cap) {
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGDataProviderRef prov = CGDataProviderCreateWithData(NULL, rgba, HUI_WIDTH * HUI_HEIGHT * 4, NULL);
    CGImageRef img = CGImageCreate(
        HUI_WIDTH, HUI_HEIGHT, 8, 32, HUI_WIDTH * 4, cs,
        kCGBitmapByteOrderDefault | kCGImageAlphaNoneSkipLast,
        prov, NULL, false, kCGRenderingIntentDefault);
    CGDataProviderRelease(prov);
    CGColorSpaceRelease(cs);
    if (!img) return 0;

    CFMutableDataRef data = CFDataCreateMutable(NULL, 0);
    CFStringRef uti = CFSTR("public.jpeg");
    CGImageDestinationRef dest = CGImageDestinationCreateWithData(data, uti, 1, NULL);
    if (dest) {
        float q = 0.72f;
        CFNumberRef qnum = CFNumberCreate(NULL, kCFNumberFloatType, &q);
        const void *keys[1] = { kCGImageDestinationLossyCompressionQuality };
        const void *vals[1] = { qnum };
        CFDictionaryRef opts = CFDictionaryCreate(NULL, keys, vals, 1,
            &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        CGImageDestinationAddImage(dest, img, opts);
        CGImageDestinationFinalize(dest);
        CFRelease(opts);
        CFRelease(qnum);
        CFRelease(dest);
    }
    CGImageRelease(img);

    size_t len = (size_t)CFDataGetLength(data);
    if (len > 0 && len <= out_cap) {
        memcpy(out, CFDataGetBytePtr(data), len);
    } else {
        len = 0;
    }
    CFRelease(data);
    return len;
}

static size_t sim_jpeg_cb(void *ctx, uint8_t *out, size_t cap) {
    (void)ctx;
    const size_t sz = (size_t)HUI_WIDTH * (size_t)HUI_HEIGHT * 4u;
    uint8_t *local = (uint8_t *)malloc(sz);
    if (!local) return 0;
    pthread_mutex_lock(&g_fb_mu);
    memcpy(local, g_fb_rgba, sz);
    pthread_mutex_unlock(&g_fb_mu);
    size_t n = encode_rgba_jpeg(local, out, cap);
    free(local);
    return n;
}

static void save_captured_photo(void) {
    g_shot_count++;
    uint8_t jbuf[256 * 1024];
    size_t n = sim_jpeg_cb(NULL, jbuf, sizeof(jbuf));
    if (n > 0) {
        char path[320];
        snprintf(path, sizeof(path), "%s/DSC%05u.JPG", g_dcim_dir, g_shot_count);
        FILE *f = fopen(path, "wb");
        if (f) {
            fwrite(jbuf, 1, n, f);
            fclose(f);
            printf("[sim] Captured %s (%zu B)\n", path, n);
        }
    }
}

static bool sim_reload_cb(void *ctx, const char *staged_path, const char *sha) {
    (void)ctx;
    void *h = dlopen(staged_path, RTLD_NOW | RTLD_LOCAL);
    if (!h) {
        fprintf(stderr, "[reload] dlopen failed: %s\n", dlerror());
        return false;
    }
    pfn_render_t r = (pfn_render_t)dlsym(h, "hui_render");
    pfn_handle_t e = (pfn_handle_t)dlsym(h, "hui_handle_event");
    pfn_tick_t   t = (pfn_tick_t)dlsym(h, "hui_tick_timers");
    if (!r || !e || !t) {
        fprintf(stderr, "[reload] missing symbols in %s\n", staged_path);
        dlclose(h);
        return false;
    }
    if (g_ui_dl) {
        dlclose(g_ui_dl);
        if (g_ui_path[0]) unlink(g_ui_path);
    }
    g_ui_dl = h;
    snprintf(g_ui_path, sizeof(g_ui_path), "%s", staged_path);
    g_fn_render = r;
    g_fn_handle = e;
    g_fn_tick   = t;
    g_st.dirty  = true;
    printf("[reload] Hot-swapped UI module -> %.12s (%s)\n", sha, staged_path);
    return true;
}

static void redraw_frame(uint32_t tick) {
    /* Stream pure live optical viewfinder (just like Sony PtptIpEe::MmapEEJpeg hardware!),
     * reacting live to exposure, WB, focus, and REC state while remote apps composite the
     * native 60 fps VoidSony C99 UI cleanly on top. */
    render_sim_scene(g_fb_argb, &g_st, tick);
    pthread_mutex_lock(&g_fb_mu);
    for (int i = 0; i < HUI_WIDTH * HUI_HEIGHT; ++i) {
        uint32_t p = g_fb_argb[i];
        g_fb_rgba[i * 4 + 0] = (uint8_t)((p >> 16) & 0xFFu);
        g_fb_rgba[i * 4 + 1] = (uint8_t)((p >>  8) & 0xFFu);
        g_fb_rgba[i * 4 + 2] = (uint8_t)( p        & 0xFFu);
        g_fb_rgba[i * 4 + 3] = 0xFFu;
    }
    pthread_mutex_unlock(&g_fb_mu);
    g_st.dirty = false;
}

int main(int argc, char **argv) {
    uint16_t port = HUI_LINK_DEFAULT_PORT;
    const char *tok = NULL;
    const char *wasm_path = NULL;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) port = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--token") == 0 && i + 1 < argc) tok = argv[++i];
        else if (strcmp(argv[i], "--wasm") == 0 && i + 1 < argc) wasm_path = argv[++i];
    }
    if (!wasm_path) {
        static const char *const k_wasm_candidates[] = {
            "docs/hui_menu.wasm",
            "../../../docs/hui_menu.wasm",
            "../../docs/hui_menu.wasm"
        };
        for (size_t i = 0; i < sizeof(k_wasm_candidates) / sizeof(k_wasm_candidates[0]); ++i) {
            if (access(k_wasm_candidates[i], R_OK) == 0) {
                wasm_path = k_wasm_candidates[i];
                break;
            }
        }
    }

    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    mkdir(g_dcim_dir, 0755);

    hui_state_init(&g_st, NULL);
    hui_setting_set(&g_st, HUI_SET_THEME, HUI_THEME_VOID_BLUE);

    hui_link_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.port             = port;
    cfg.allow_dev_reload = true;
    cfg.token_override   = tok;
    cfg.model_name       = "Sony a1 II (Link Sim)";
    cfg.model_code       = "ILCE-1M2";
    cfg.firmware         = "4.00";
    cfg.stage_dir        = "/tmp";
    cfg.media_dir        = g_dcim_dir;
    cfg.wasm_path        = wasm_path;
    cfg.live_jpeg_cb     = sim_jpeg_cb;
    cfg.reload_cb        = sim_reload_cb;

    hui_link_server_t *srv = hui_link_start(&cfg);
    if (!srv) {
        fprintf(stderr, "Failed to start VoidSony Link simulator on port %u\n", (unsigned)port);
        return 1;
    }

    redraw_frame(0);
    hui_link_publish_state(srv, &g_st, g_recording, g_playback, g_shot_count);

    printf("=============================================================\n");
    printf("VoidSony Link Live Camera Simulator (a1 II 4.00)\n");
    printf("  Phone / Browser URL : %s\n", hui_link_url(srv));
    printf("  Localhost URL       : http://127.0.0.1:%u/#t=%s\n", (unsigned)hui_link_port(srv), hui_link_token(srv));
    printf("  Dev Hot-Reload      : voidsony watch --native --url '%s'\n", hui_link_url(srv));
    printf("  DCIM Photo Folder   : %s (O_RDONLY served at /api/media)\n", g_dcim_dir);
    printf("=============================================================\n");
    fflush(stdout);

    uint32_t tick = 0;
    while (!g_quit) {
        bool changed = false;
        hui_link_cmd_t cmds[16];
        int n = hui_link_drain_cmds(srv, cmds, 16);
        for (int i = 0; i < n; ++i) {
            if (cmds[i].kind == HUI_LCMD_CAPTURE) {
                if (cmds[i].arg0 == 0) save_captured_photo();
                changed = true;
            } else if (cmds[i].kind == HUI_LCMD_REC_TOGGLE) {
                g_recording = !g_recording;
                changed = true;
            } else if (cmds[i].kind == HUI_LCMD_PLAYBACK_TOGGLE) {
                g_playback = !g_playback;
                changed = true;
            } else {
                hui_link_apply_cmd_to_state(&g_st, &cmds[i]);
                changed = true;
            }
        }
        if (hui_link_apply_pending_reload(srv)) {
            changed = true;
        }
        g_fn_tick(&g_st);
        tick++;
        if (changed || g_st.dirty || (tick % 3u) == 0u) {
            redraw_frame(tick);
        }
        if (changed) {
            hui_link_publish_state(srv, &g_st, g_recording, g_playback, g_shot_count);
        }
        struct timespec ts = {0, 16 * 1000 * 1000};
        nanosleep(&ts, NULL);
    }

    printf("\nShutting down VoidSony Link simulator...\n");
    hui_link_stop(srv);
    if (g_ui_dl) dlclose(g_ui_dl);
    return 0;
}
