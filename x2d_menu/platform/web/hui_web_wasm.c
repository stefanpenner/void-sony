/*
 * hui_web_wasm.c — Freestanding WebAssembly bridge for the HUI menu core.
 *
 * Compiles x2d_menu/core sources directly to wasm32-freestanding with zero libc
 * dependencies. Exposes a 640x480 RGBA8888 framebuffer directly in WASM linear
 * memory for zero-copy HTML5 Canvas rendering, plus simulated Sony A1 II body
 * hardware controls formally modeled in x2d_menu/tla/A1II_HUI.tla.
 */

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "hui_types.h"
#include "hui_backend.h"
#include "hui_gfx.h"
#include "hui_icons.h"
#include "hui_state.h"
#include "hui_render.h"
#include "hui_input.h"

#ifdef HUI_HOSTED_LIBC
#include <string.h>
#define WASM_EXPORT
#else
#define WASM_EXPORT __attribute__((visibility("default")))

/* Compiler-emitted freestanding memory primitives */
void *memcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
    return dst;
}

void *memset(void *dst, int c, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    uint8_t v = (uint8_t)c;
    for (size_t i = 0; i < n; ++i) d[i] = v;
    return dst;
}
#endif

/* Framebuffers: internal ARGB8888, canvas RGBA8888, live browser camera, and last captured photo */
static uint32_t g_fb_argb[HUI_WIDTH * HUI_HEIGHT];
static uint8_t  g_fb_rgba[HUI_WIDTH * HUI_HEIGHT * 4];
static uint8_t  g_cam_rgba[HUI_WIDTH * HUI_HEIGHT * 4];
static uint8_t  g_captured_rgba[HUI_WIDTH * HUI_HEIGHT * 4];
static bool     g_live_cam_active = false;
static bool     g_has_captured_photo = false;

/* Runtime state */
static hui_state_t          g_st;
static hui_camera_backend_t g_backend;
static uint32_t             g_tick = 0;
static bool                 g_rgba4444_preview = false;

/* Simulated A1 II physical body state (aligned with x2d_menu/tla/A1II_HUI.tla) */
static bool             g_power_on = true;
static bool             g_recording = false;
static uint32_t         g_rec_frames = 0;
static bool             g_ae_lock = false;
static bool             g_playback = false;
static bool             g_swap_frozen = true;
static int              g_af_lock_ticks = 0;
static int              g_shutter_flash_ticks = 0;
static int              g_c5_boost_ticks = 0;
static uint32_t         g_shot_count = 0;
static hui_shoot_mode_t g_last_still_mode = HUI_MODE_M;
static int              g_still_movie_pos = 0; /* 0=STILL, 1=MOVIE, 2=S&Q */
static int              g_mode_dial_tla = 0;   /* 0=M, 1=PAS, 2=MR */
static int32_t          g_tla_snap[17];
static char             g_last_shot_meta[96];

/* Last backend log message (null-terminated ASCII) */
static char     g_last_log[128];
static uint32_t g_log_seq = 0;
static void   (*g_apply_cb)(int setting_id, int value) = NULL;

/* Outbound change ring buffer (zero-import WASM bridge for browser remote) */
#define HUI_WEB_CHG_CAP 32
static int32_t  g_chg_ids[HUI_WEB_CHG_CAP];
static int32_t  g_chg_vals[HUI_WEB_CHG_CAP];
static uint32_t g_chg_head = 0;
static uint32_t g_chg_tail = 0;

static void push_outbound_change(int id, int value) {
    uint32_t next = (g_chg_tail + 1u) % HUI_WEB_CHG_CAP;
    if (next == g_chg_head) {
        g_chg_head = (g_chg_head + 1u) % HUI_WEB_CHG_CAP; /* drop oldest */
    }
    g_chg_ids[g_chg_tail]  = (int32_t)id;
    g_chg_vals[g_chg_tail] = (int32_t)value;
    g_chg_tail = next;
}

static void set_log_str(const char *s) {
    hui_str_copy(g_last_log, (int)sizeof(g_last_log), s);
    g_log_seq++;
}

static bool web_apply_setting(void *ctx, hui_setting_id_t id, int value) {
    (void)ctx;
    char val_s[32];
    char buf[128];
    hui_setting_format_index(id, value, val_s, (int)sizeof(val_s));
    hui_str_copy(buf, (int)sizeof(buf), hui_setting_title(id));
    hui_str_cat(buf, (int)sizeof(buf), " = ");
    hui_str_cat(buf, (int)sizeof(buf), val_s);
    set_log_str(buf);
    push_outbound_change((int)id, value);
    if (g_apply_cb) {
        g_apply_cb((int)id, value);
    }
    return true;
}

static void web_overlay_toggle(void *ctx, bool open) {
    (void)ctx;
    g_swap_frozen = open;
    set_log_str(open ? "Menu opened" : "Live View (L0)");
}

static void web_exit_to_stock(void *ctx) {
    (void)ctx;
    g_swap_frozen = false;
    set_log_str("Returned to Sony stock UI (simulated)");
}

static void format_two_digits(int v, char out[3]) {
    if (v < 0) v = 0;
    if (v > 99) v = 99;
    out[0] = (char)('0' + (v / 10));
    out[1] = (char)('0' + (v % 10));
    out[2] = '\0';
}

static void format_exposure_summary(const hui_state_t *st, char *out, int cap) {
    char ss[24], ap[24], iso[24], wb[24];
    hui_setting_format_value(st, HUI_SET_SHUTTER, ss, (int)sizeof(ss));
    hui_setting_format_value(st, HUI_SET_APERTURE, ap, (int)sizeof(ap));
    hui_setting_format_value(st, HUI_SET_ISO, iso, (int)sizeof(iso));
    hui_setting_format_value(st, HUI_SET_WHITE_BALANCE, wb, (int)sizeof(wb));
    hui_str_copy(out, cap, ss);
    hui_str_cat(out, cap, "  ");
    hui_str_cat(out, cap, ap);
    hui_str_cat(out, cap, "  ISO ");
    hui_str_cat(out, cap, iso);
    hui_str_cat(out, cap, "  ");
    hui_str_cat(out, cap, wb);
}

static void close_overlay_and_speed_edit(void) {
    hui_fsm_apply(&g_st, HUI_FSM_EV_CAMERA_PRIORITY);
}

/* ---- Simulated Live View, Playback & Power-Off Renderers ---- */

static inline uint32_t lerp_rgb(uint32_t c0, uint32_t c1, int num, int den) {
    if (den <= 0) return c0;
    if (num < 0) num = 0;
    if (num > den) num = den;
    int r0 = (int)((c0 >> 16) & 0xFFu), g0 = (int)((c0 >> 8) & 0xFFu), b0 = (int)(c0 & 0xFFu);
    int r1 = (int)((c1 >> 16) & 0xFFu), g1 = (int)((c1 >> 8) & 0xFFu), b1 = (int)(c1 & 0xFFu);
    uint32_t r = (uint32_t)(r0 + ((r1 - r0) * num) / den);
    uint32_t g = (uint32_t)(g0 + ((g1 - g0) * num) / den);
    uint32_t b = (uint32_t)(b0 + ((b1 - b0) * num) / den);
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

static void render_scene_backdrop(uint32_t *fb) {
    hui_surface_t s;
    hui_surface_init(&s, fb, HUI_WIDTH, HUI_HEIGHT);

    int horizon = 300;
    for (int y = 0; y < HUI_HEIGHT; ++y) {
        uint32_t row_col;
        if (y < 165) {
            row_col = lerp_rgb(0xFF0E1826u, 0xFF1F3147u, y, 165);
        } else if (y < horizon) {
            row_col = lerp_rgb(0xFF1F3147u, 0xFF6B4E44u, y - 165, horizon - 165);
        } else {
            row_col = lerp_rgb(0xFF171D26u, 0xFF0A0D12u, y - horizon, HUI_HEIGHT - horizon);
        }
        uint32_t *row = &fb[y * HUI_WIDTH];
        for (int x = 0; x < HUI_WIDTH; ++x) {
            row[x] = row_col;
        }
    }

    hui_rect_t sky_clip = {0, 0, HUI_WIDTH, horizon};
    hui_set_clip(&s, sky_clip);
    hui_fill_circle(&s, 430.0f, 294.0f, 180.0f, 0x0EF28A3Eu);
    hui_fill_circle(&s, 430.0f, 294.0f, 130.0f, 0x14F28A3Eu);
    hui_fill_circle(&s, 430.0f, 294.0f, 84.0f,  0x1CF5A558u);
    hui_fill_circle(&s, 430.0f, 294.0f, 48.0f,  0x28F7C47Cu);
    hui_reset_clip(&s);

    for (int x = 0; x < HUI_WIDTH; ++x) {
        int dx1 = x - 180;
        int ridge1 = 282 - (int)(32.0f * (1.0f - ((float)(dx1 * dx1) / 70000.0f)));
        if (ridge1 > 298) ridge1 = 298;
        int dx2 = x - 480;
        int ridge2 = 272 - (int)(42.0f * (1.0f - ((float)(dx2 * dx2) / 85000.0f)));
        if (ridge2 > 298) ridge2 = 298;
        int top = ridge1 < ridge2 ? ridge1 : ridge2;
        if (top < 220) top = 220;
        for (int y = top; y < horizon; ++y) {
            fb[y * HUI_WIDTH + x] = 0xFF151C26u;
        }
        int dx3 = x - 100;
        int fg = 312 - (int)(18.0f * (1.0f - ((float)(dx3 * dx3) / 40000.0f)));
        if (fg < 306) {
            for (int y = fg; y < 322; ++y) {
                fb[y * HUI_WIDTH + x] = 0xFF0D1117u;
            }
        }
    }

    for (int i = 0; i < 12; ++i) {
        int ry = 310 + i * 9;
        int rw = 96 - i * 5;
        if (rw < 16) rw = 16;
        hui_rect_t ref = {430 - rw / 2 + ((i % 3) - 1) * 10, ry, rw, 2};
        hui_fill_rect(&s, ref, 0x28F2A666u);
    }

    hui_fill_circle(&s, 140.0f, 155.0f, 18.0f, 0x10FFFFFFu);
    hui_fill_circle(&s, 520.0f, 128.0f, 24.0f, 0x0EFFFFFFu);
}

static void render_camera_rgba_to_argb(const uint8_t *src_rgba, uint32_t *dst_argb,
                                       int ev_idx, int wb_kelvin_idx) {
    const int n = HUI_WIDTH * HUI_HEIGHT;
    int ev_delta = ev_idx - 15;          /* -15..+15 (0 = neutral) */
    int wb_delta = wb_kelvin_idx - 31;   /* 31 = 5600K neutral */
    if (ev_delta == 0 && wb_delta == 0) {
        for (int i = 0; i < n; ++i) {
            uint32_t r = src_rgba[i * 4 + 0];
            uint32_t g = src_rgba[i * 4 + 1];
            uint32_t b = src_rgba[i * 4 + 2];
            dst_argb[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
        return;
    }
    int gain = 256 + ev_delta * 14;
    if (gain < 64) gain = 64;
    if (gain > 512) gain = 512;
    int r_gain = gain + wb_delta * 2;
    int b_gain = gain - wb_delta * 2;
    if (r_gain < 48) r_gain = 48;
    if (r_gain > 560) r_gain = 560;
    if (b_gain < 48) b_gain = 48;
    if (b_gain > 560) b_gain = 560;

    for (int i = 0; i < n; ++i) {
        int r = ((int)src_rgba[i * 4 + 0] * r_gain) >> 8;
        int g = ((int)src_rgba[i * 4 + 1] * gain)   >> 8;
        int b = ((int)src_rgba[i * 4 + 2] * b_gain) >> 8;
        if (r > 255) r = 255;
        if (g > 255) g = 255;
        if (b > 255) b = 255;
        dst_argb[i] = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
    }
}

static void render_simulated_liveview(const hui_state_t *st, uint32_t *fb) {
    hui_surface_t s;
    hui_surface_init(&s, fb, HUI_WIDTH, HUI_HEIGHT);
    if (g_live_cam_active) {
        render_camera_rgba_to_argb(g_cam_rgba, fb, st->cam.ev_idx, st->cam.wb_kelvin_idx);
    } else {
        render_scene_backdrop(fb);
    }

    if (st->l0_mode != HUI_L0_CLEAN) {
        int g_top = (st->l0_mode == HUI_L0_FULL) ? HUI_TOPBAR_H : 0;
        int g_bot = (st->l0_mode == HUI_L0_FULL) ? (HUI_HEIGHT - 64) : (HUI_HEIGHT - 54);
        if (st->cam.grid_lines_idx == 1 || st->cam.grid_lines_idx == 3) {
            hui_vline(&s, HUI_WIDTH / 3, g_top, g_bot - g_top, 0x24FFFFFFu);
            hui_vline(&s, (HUI_WIDTH * 2) / 3, g_top, g_bot - g_top, 0x24FFFFFFu);
            hui_hline(&s, 0, HUI_HEIGHT / 3, HUI_WIDTH, 0x24FFFFFFu);
            hui_hline(&s, 0, (HUI_HEIGHT * 2) / 3, HUI_WIDTH, 0x24FFFFFFu);
        } else if (st->cam.grid_lines_idx == 2) {
            for (int i = 1; i < 6; ++i) hui_vline(&s, (HUI_WIDTH * i) / 6, g_top, g_bot - g_top, 0x1EFFFFFFu);
            for (int j = 1; j < 4; ++j) hui_hline(&s, 0, (HUI_HEIGHT * j) / 4, HUI_WIDTH, 0x1EFFFFFFu);
        }

        if (st->cam.level_on && st->l0_mode == HUI_L0_FULL) {
            hui_hline(&s, HUI_WIDTH / 2 - 36, HUI_HEIGHT / 2, 24, 0x7755DDAAu);
            hui_hline(&s, HUI_WIDTH / 2 + 12, HUI_HEIGHT / 2, 24, 0x7755DDAAu);
        }

        /* AF tracking reticle (glows bright green during AF-ON / Half-Press lock) */
        hui_rect_t af_box = {398, 248, 64, 64};
        if (g_af_lock_ticks > 0) {
            hui_stroke_round_rect(&s, af_box, 2, 2.6f, 0xFF33FF88u);
            hui_rect_t inner = {416, 266, 28, 28};
            hui_stroke_round_rect(&s, inner, 1, 1.5f, 0xDD33FF88u);
        } else {
            hui_stroke_round_rect(&s, af_box, 2, 1.4f, 0xCC55DDAAu);
        }
    }

    /* Live body status badges (REC tally, AE-L, C5 Speed Boost) */
    int badge_y = (st->l0_mode == HUI_L0_FULL) ? (HUI_TOPBAR_H + 10) : 14;
    int badge_x = 14;
    if (g_recording) {
        uint32_t total_sec = g_rec_frames / 60u;
        char mm[3], ss[3], rec_txt[24];
        format_two_digits((int)((total_sec / 60u) % 100u), mm);
        format_two_digits((int)(total_sec % 60u), ss);
        hui_str_copy(rec_txt, (int)sizeof(rec_txt), "REC ");
        hui_str_cat(rec_txt, (int)sizeof(rec_txt), mm);
        hui_str_cat(rec_txt, (int)sizeof(rec_txt), ":");
        hui_str_cat(rec_txt, (int)sizeof(rec_txt), ss);

        hui_rect_t rec_frame = {0, 0, HUI_WIDTH, HUI_HEIGHT};
        hui_stroke_round_rect(&s, rec_frame, 0, 3.0f, 0xCCEE3333u);

        hui_rect_t pill = {badge_x, badge_y, 132, 30};
        hui_fill_rect(&s, pill, 0xCC1A0808u);
        hui_fill_circle(&s, (float)(badge_x + 14), (float)(badge_y + 15), 5.0f,
                        ((g_rec_frames / 25u) % 2u == 0u) ? 0xFFEE3333u : 0xFF771111u);
        hui_rect_t txt_r = {badge_x + 26, badge_y, 102, 30};
        hui_draw_text_aligned(&s, HUI_FONT_LABEL, txt_r, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              0xFFFFFFFFu, rec_txt, 0);
        badge_x += 140;
    }

    if (g_ae_lock) {
        hui_rect_t pill = {badge_x, badge_y, 72, 30};
        hui_fill_rect(&s, pill, 0xCC1A1508u);
        hui_draw_text_aligned(&s, HUI_FONT_LABEL, pill, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                              0xFFFFCC44u, "AEL *", 0);
        badge_x += 80;
    }

    if (g_c5_boost_ticks > 0) {
        hui_rect_t pill = {badge_x, badge_y, 128, 30};
        hui_fill_rect(&s, pill, 0xCC2A1208u);
        hui_draw_text_aligned(&s, HUI_FONT_LABEL, pill, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                              0xFFFF7733u, "C5 BOOST", 0);
    }

    hui_render_l0_hud(st, fb);

    if (g_shutter_flash_ticks > 0) {
        hui_rect_t full = {0, 0, HUI_WIDTH, HUI_HEIGHT};
        uint32_t col = (g_shutter_flash_ticks >= 5) ? 0xE0000000u : 0x55FFFFFFu;
        hui_fill_rect(&s, full, col);
    }
}

static void render_simulated_playback(const hui_state_t *st, uint32_t *fb) {
    hui_surface_t s;
    hui_surface_init(&s, fb, HUI_WIDTH, HUI_HEIGHT);
    if (g_has_captured_photo) {
        render_camera_rgba_to_argb(g_captured_rgba, fb, 15, 31);
    } else {
        render_scene_backdrop(fb);
    }

    hui_rect_t top = {0, 0, HUI_WIDTH, 52};
    hui_fill_rect(&s, top, 0xD8090A0Du);
    char hdr[64];
    if (g_shot_count > 0) {
        char num[16];
        hui_int_to_str((int)g_shot_count, num, (int)sizeof(num));
        hui_str_copy(hdr, (int)sizeof(hdr), "PLAYBACK  DSC00");
        hui_str_cat(hdr, (int)sizeof(hdr), num);
        hui_str_cat(hdr, (int)sizeof(hdr), ".ARW");
    } else {
        hui_str_copy(hdr, (int)sizeof(hdr), "PLAYBACK  SAMPLE FRAME");
    }
    hui_rect_t top_l = {16, 0, 410, 52};
    hui_rect_t top_r = {426, 0, HUI_WIDTH - 442, 52};
    hui_draw_text_aligned(&s, HUI_FONT_BODY, top_l, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          0xFFFFFFFFu, hdr, 0);
    hui_draw_text_aligned(&s, HUI_FONT_LABEL, top_r, HUI_ALIGN_RIGHT, HUI_VALIGN_MIDDLE,
                          0xFFAAAAAAu, "TAP TO EXIT", 0);

    hui_rect_t bot = {0, HUI_HEIGHT - 64, HUI_WIDTH, 64};
    hui_fill_rect(&s, bot, 0xE0090A0Du);
    hui_rect_t exif_r = {16, HUI_HEIGHT - 60, HUI_WIDTH - 32, 30};
    hui_rect_t lens_r = {16, HUI_HEIGHT - 30, HUI_WIDTH - 32, 24};
    if (g_last_shot_meta[0] != '\0') {
        hui_draw_text_aligned(&s, HUI_FONT_BODY, exif_r, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              0xFFFFFFFFu, g_last_shot_meta, 0);
    } else {
        char meta[96];
        format_exposure_summary(st, meta, (int)sizeof(meta));
        hui_draw_text_aligned(&s, HUI_FONT_BODY, exif_r, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              0xFFFFFFFFu, meta, 0);
    }
    hui_draw_text_aligned(&s, HUI_FONT_LABEL, lens_r, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          0xFF999999u, st->cam.lens_name, 0);
}

static void render_power_off(uint32_t *fb) {
    hui_surface_t s;
    hui_surface_init(&s, fb, HUI_WIDTH, HUI_HEIGHT);
    hui_rect_t full = {0, 0, HUI_WIDTH, HUI_HEIGHT};
    hui_fill_rect(&s, full, 0xFF050608u);
    hui_rect_t r1 = {0, HUI_HEIGHT / 2 - 36, HUI_WIDTH, 36};
    hui_rect_t r2 = {0, HUI_HEIGHT / 2 + 4,  HUI_WIDTH, 28};
    hui_draw_text_aligned(&s, HUI_FONT_VALUE_MD, r1, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          0xFF444852u, "POWER OFF", 0);
    hui_draw_text_aligned(&s, HUI_FONT_LABEL, r2, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          0xFF333740u, "PRESS PWR TO WAKE A1 II", 0);
}

static void convert_argb_to_rgba(const uint32_t *src, uint8_t *dst, bool quant_4444) {
    const int n = HUI_WIDTH * HUI_HEIGHT;
    if (!quant_4444) {
        for (int i = 0; i < n; ++i) {
            uint32_t p = src[i];
            dst[i * 4 + 0] = (uint8_t)((p >> 16) & 0xFFu);
            dst[i * 4 + 1] = (uint8_t)((p >>  8) & 0xFFu);
            dst[i * 4 + 2] = (uint8_t)( p        & 0xFFu);
            dst[i * 4 + 3] = 0xFFu;
        }
    } else {
        for (int i = 0; i < n; ++i) {
            uint32_t p = src[i];
            uint8_t r = (uint8_t)((p >> 16) & 0xF0u);
            uint8_t g = (uint8_t)((p >>  8) & 0xF0u);
            uint8_t b = (uint8_t)( p        & 0xF0u);
            dst[i * 4 + 0] = (uint8_t)(r | (r >> 4));
            dst[i * 4 + 1] = (uint8_t)(g | (g >> 4));
            dst[i * 4 + 2] = (uint8_t)(b | (b >> 4));
            dst[i * 4 + 3] = 0xFFu;
        }
    }
}

/* ---- Exported WASM API ---- */

WASM_EXPORT void hui_web_init(void) {
    g_backend.ctx = NULL;
    g_backend.sync_from_camera = NULL;
    g_backend.apply_setting = web_apply_setting;
    g_backend.on_overlay_toggle = web_overlay_toggle;
    g_backend.on_exit_to_stock = web_exit_to_stock;
    g_tick = 0;
    g_rgba4444_preview = false;
    g_power_on = true;
    g_recording = false;
    g_rec_frames = 0;
    g_ae_lock = false;
    g_playback = false;
    g_af_lock_ticks = 0;
    g_shutter_flash_ticks = 0;
    g_c5_boost_ticks = 0;
    g_shot_count = 0;
    g_live_cam_active = false;
    g_has_captured_photo = false;
    g_last_still_mode = HUI_MODE_M;
    g_still_movie_pos = 0;
    g_mode_dial_tla = 0;
    g_last_shot_meta[0] = '\0';
    g_last_log[0] = '\0';
    g_log_seq = 0;
    hui_state_init(&g_st, &g_backend);
    g_swap_frozen = g_st.overlay_open;
}

WASM_EXPORT int hui_web_width(void)  { return HUI_WIDTH; }
WASM_EXPORT int hui_web_height(void) { return HUI_HEIGHT; }
WASM_EXPORT uint8_t *hui_web_fb_ptr(void) { return g_fb_rgba; }
WASM_EXPORT uint8_t *hui_web_cam_fb_ptr(void) { return g_cam_rgba; }
WASM_EXPORT void hui_web_set_live_cam(int enabled) {
    g_live_cam_active = (enabled != 0);
    g_st.dirty = true;
}
WASM_EXPORT int hui_web_needs_live_bg(void) {
    if (!g_power_on || g_playback) return 0;
    if (!g_st.overlay_open) return 1;
    if (g_st.modal == HUI_MODAL_NONE && g_st.cam.layout_idx == HUI_LAYOUT_RIGHT_THUMB) return 1;
    return 0;
}
WASM_EXPORT void hui_web_mark_cam_frame(void) {
    if (g_live_cam_active && hui_web_needs_live_bg()) {
        g_st.dirty = true;
    }
}
WASM_EXPORT const char *hui_web_last_log_ptr(void) { return g_last_log; }
WASM_EXPORT uint32_t hui_web_log_seq(void) { return g_log_seq; }
WASM_EXPORT int hui_web_is_open(void) { return g_st.overlay_open ? 1 : 0; }
WASM_EXPORT int hui_web_is_power_on(void) { return g_power_on ? 1 : 0; }
WASM_EXPORT int hui_web_is_recording(void) { return g_recording ? 1 : 0; }
WASM_EXPORT int hui_web_is_ael(void) { return g_ae_lock ? 1 : 0; }
WASM_EXPORT int hui_web_is_playback(void) { return g_playback ? 1 : 0; }
WASM_EXPORT int hui_web_shoot_mode(void) { return (int)g_st.cam.shoot_mode; }
WASM_EXPORT int hui_web_still_movie_pos(void) { return g_still_movie_pos; }
WASM_EXPORT uint32_t hui_web_shot_count(void) { return g_shot_count; }
WASM_EXPORT int hui_web_fsm_state(void) {
    return (int)hui_fsm_encode(g_st.fsm_screen, hui_state_is_dragging(&g_st));
}

/*
 * Export abstracted TLA+ state tuple matching x2d_menu/tla/A1II_HUI_Simple.tla
 * & x2d_menu/tla/HUI_UI_FSM.tla for automated TLC trace-refinement verification.
 */
WASM_EXPORT const int32_t *hui_web_tla_state_ptr(void) {
    bool any_drag = hui_state_is_dragging(&g_st);
    g_tla_snap[0]  = g_power_on ? 1 : 0;
    g_tla_snap[1]  = g_still_movie_pos;
    g_tla_snap[2]  = g_mode_dial_tla;
    g_tla_snap[3]  = !g_power_on ? 0 : g_recording ? 2 : g_playback ? 3 : 1;
    g_tla_snap[4]  = 0; /* shutter UP at rest */
    g_tla_snap[5]  = (g_af_lock_ticks > 0) ? 1 : 0;
    g_tla_snap[6]  = g_ae_lock ? 1 : 0;
    g_tla_snap[7]  = (g_st.cam.shutter_type_idx != 1) ? 1 : 0;
    g_tla_snap[8]  = g_st.cam.precapture_on ? 1 : 0;
    g_tla_snap[9]  = (g_st.cam.video_res_idx == 2) ? 1 : 0;
    g_tla_snap[10] = (g_st.cam.video_fps_idx >= 3) ? 1 : 0;
    g_tla_snap[11] = (g_st.fsm_screen != HUI_FSM_NONE) ? 1 : 0;
    g_tla_snap[12] = g_swap_frozen ? 1 : 0;
    g_tla_snap[13] = (int)g_st.fsm_screen; /* 0=NONE, 1=GRID, 2=SHEET */
    g_tla_snap[14] = 0; /* direct_l0 eliminated */
    g_tla_snap[15] = any_drag ? 1 : 0;
    g_tla_snap[16] = 0; /* speed_edit eliminated */
    return g_tla_snap;
}

/*
 * Runtime check of every safety invariant from HUI_UI_FSM.tla & A1II_HUI_Simple.tla.
 * Returns 0 if all invariants hold, or a non-zero invariant bitmask on violation.
 */
WASM_EXPORT uint32_t hui_web_check_invariants(void) {
    uint32_t fail = 0;
    bool any_drag = hui_state_is_dragging(&g_st);

    /* 0. Generated TLA+ FSM invariants (DragOnlyInSheet, OverlayMatchesScreen, SwapMatchesOpen) */
    if (!hui_fsm_invariants_ok(g_st.fsm_screen, any_drag, g_st.overlay_open, g_swap_frozen)) {
        fail |= (1u << 0);
    }
    /* 1. PowerOffNoResidue */
    if (!g_power_on) {
        if (g_recording || g_playback || g_st.fsm_screen != HUI_FSM_NONE || g_swap_frozen ||
            g_ae_lock || g_af_lock_ticks > 0 || any_drag || g_st.speed_edit_active) {
            fail |= (1u << 1);
        }
    }
    /* 2. RecordingConsistent */
    if (g_recording) {
        if (!g_power_on || g_still_movie_pos == 0 || g_playback ||
            g_st.fsm_screen != HUI_FSM_NONE || g_swap_frozen || any_drag) {
            fail |= (1u << 2);
        }
    }
    /* 3. PlaybackExclusive */
    if (g_playback) {
        if (!g_power_on || g_recording || g_st.fsm_screen != HUI_FSM_NONE || g_swap_frozen ||
            g_ae_lock || g_af_lock_ticks > 0 || any_drag) {
            fail |= (1u << 3);
        }
    }
    /* 4. Strict 2-level invariants: no direct_from_l0, no l3_return_modal, no speed_edit */
    if (g_st.direct_from_l0 || g_st.l3_return_modal != HUI_MODAL_NONE || g_st.speed_edit_active) {
        fail |= (1u << 4);
    }
    /* 5. Modal matches fsm_screen */
    if (g_st.fsm_screen == HUI_FSM_SHEET && g_st.modal == HUI_MODAL_NONE) {
        fail |= (1u << 5);
    }
    if (g_st.fsm_screen != HUI_FSM_SHEET && g_st.modal != HUI_MODAL_NONE) {
        fail |= (1u << 6);
    }
    return fail;
}

WASM_EXPORT void hui_web_set_rgba4444_preview(int enabled) {
    bool v = (enabled != 0);
    if (g_rgba4444_preview != v) {
        g_rgba4444_preview = v;
        g_st.dirty = true;
    }
}

WASM_EXPORT int hui_web_render(void) {
    if (!g_st.dirty) return 0;
    if (!g_power_on) {
        render_power_off(g_fb_argb);
    } else if (g_playback) {
        render_simulated_playback(&g_st, g_fb_argb);
    } else if (!g_st.overlay_open) {
        render_simulated_liveview(&g_st, g_fb_argb);
    } else {
        if (g_st.modal == HUI_MODAL_NONE && g_st.cam.layout_idx == HUI_LAYOUT_RIGHT_THUMB) {
            /* Keep real live viewfinder / webcam visible on the left 60% in Telephoto Right-Thumb mode */
            if (g_live_cam_active) {
                render_camera_rgba_to_argb(g_cam_rgba, g_fb_argb, g_st.cam.ev_idx, g_st.cam.wb_kelvin_idx);
            } else {
                render_scene_backdrop(g_fb_argb);
            }
            /* Subtle AF tracking box in the visible left viewfinder region */
            hui_surface_t lvs;
            hui_surface_init(&lvs, g_fb_argb, HUI_WIDTH, HUI_HEIGHT);
            hui_rect_t af_box = {160, 208, 64, 64};
            hui_stroke_round_rect(&lvs, af_box, 2, g_af_lock_ticks > 0 ? 2.4f : 1.4f,
                                  g_af_lock_ticks > 0 ? 0xFF33FF88u : 0xCC55DDAAu);
        }
        hui_render(&g_st, g_fb_argb);
    }
    convert_argb_to_rgba(g_fb_argb, g_fb_rgba, g_rgba4444_preview);
    g_st.dirty = false;
    return 1;
}

WASM_EXPORT int hui_web_tick(void) {
    if (!g_power_on) return 0;
    bool was_se = g_st.speed_edit_active;
    hui_tick_timers(&g_st);
    if (was_se && !g_st.speed_edit_active) {
        g_st.dragging_scale = false;
    }
    g_tick++;
    if (g_af_lock_ticks > 0) {
        g_af_lock_ticks--;
        if (g_af_lock_ticks == 0) g_st.dirty = true;
    }
    if (g_shutter_flash_ticks > 0) {
        g_shutter_flash_ticks--;
        g_st.dirty = true;
    }
    if (g_c5_boost_ticks > 0) {
        g_c5_boost_ticks--;
        if (g_c5_boost_ticks == 0) g_st.dirty = true;
    }
    if (g_recording) {
        g_rec_frames++;
        if ((g_rec_frames % 15u) == 0u) g_st.dirty = true;
    }
    if ((g_tick % 10u) == 0u && g_st.cam.shoot_mode == HUI_MODE_MOVIE) {
        g_st.cam.audio_level_l = 52 + (int)((g_tick / 10u * 7u) % 28u);
        g_st.cam.audio_level_r = 46 + (int)((g_tick / 10u * 11u) % 26u);
        g_st.dirty = true;
    }
    return g_st.dirty ? 1 : 0;
}

WASM_EXPORT void hui_web_touch(int kind, int x, int y) {
    if (!g_power_on) return;
    if (g_recording) return; /* Touch menu/L0 overlay locked during REC (RecordingConsistent) */
    if (g_playback) {
        if (kind == 0) {
            g_playback = false;
            g_st.dirty = true;
            set_log_str("Exited Playback");
        }
        return;
    }
    hui_event_t ev;
    ev.x = x;
    ev.y = y;
    if (kind == 0)      ev.type = HUI_EVT_TOUCH_DOWN;
    else if (kind == 1) ev.type = HUI_EVT_TOUCH_MOVE;
    else                ev.type = HUI_EVT_TOUCH_UP;
    hui_handle_event(&g_st, ev);
    if (!g_st.overlay_open && !g_st.speed_edit_active) {
        g_st.dragging_scale = false;
    }
}

WASM_EXPORT void hui_web_event(int evt_type) {
    if (!g_power_on) return;
    if (evt_type <= HUI_EVT_NONE || evt_type > HUI_EVT_SPEED_WB) return;

    /* Block menu & speed-edit inputs during active video recording (RecordingConsistent) */
    if (g_recording) {
        if (evt_type == HUI_EVT_BTN_DISP) {
            hui_event_t ev = {HUI_EVT_BTN_DISP, 0, 0};
            hui_handle_event(&g_st, ev);
        } else if (evt_type == HUI_EVT_BTN_MENU) {
            hui_show_toast(&g_st, "MENU LOCKED DURING REC");
            set_log_str("MENU locked while recording");
        }
        return;
    }

    if (g_playback) {
        if (evt_type == HUI_EVT_BTN_MENU) {
            g_playback = false;
            hui_state_set_overlay(&g_st, true);
            return;
        }
        if (evt_type == HUI_EVT_BTN_TRASH) {
            g_playback = false;
            g_st.dirty = true;
            set_log_str("Exited Playback");
            return;
        }
        return;
    }

    hui_event_t ev;
    ev.type = (hui_event_type_t)evt_type;
    ev.x = 0;
    ev.y = 0;
    bool was_se = g_st.speed_edit_active;
    hui_handle_event(&g_st, ev);
    if (was_se && !g_st.speed_edit_active) {
        g_st.dragging_scale = false;
    }
}

/* ---- Full Sony A1 II Body Controls (TLA+ verified transitions) ---- */

WASM_EXPORT void hui_web_power_toggle(void) {
    g_power_on = !g_power_on;
    if (!g_power_on) {
        g_recording = false;
        g_rec_frames = 0;
        g_playback = false;
        g_ae_lock = false;
        g_af_lock_ticks = 0;
        g_shutter_flash_ticks = 0;
        g_c5_boost_ticks = 0;
        close_overlay_and_speed_edit();
        set_log_str("Power OFF");
    } else {
        set_log_str("Power ON — A1 II Live View");
    }
    g_st.dirty = true;
}

WASM_EXPORT void hui_web_shutter_half(void) {
    if (!g_power_on) return;
    g_playback = false;
    close_overlay_and_speed_edit();
    g_af_lock_ticks = 45;
    hui_show_toast(&g_st, "AF LOCK (HALF-PRESS)");
    set_log_str("Shutter half-press -> AF lock");
    g_st.dirty = true;
}

WASM_EXPORT void hui_web_shutter_full(void) {
    if (!g_power_on) return;
    /* TLA+ ShutterFull guard: still capture blocked while actively recording video */
    if (g_recording) {
        hui_show_toast(&g_st, "STILL BLOCKED DURING REC");
        set_log_str("Shutter ignored while recording");
        return;
    }
    g_playback = false;
    close_overlay_and_speed_edit();
    g_shot_count++;
    if (g_st.cam.slot[0].rem_stills > 0) g_st.cam.slot[0].rem_stills--;
    if (g_live_cam_active) {
        /* Snapshot live camera frame (with current EV/WB preview baked in) for Playback! */
        render_camera_rgba_to_argb(g_cam_rgba, g_fb_argb, g_st.cam.ev_idx, g_st.cam.wb_kelvin_idx);
        convert_argb_to_rgba(g_fb_argb, g_captured_rgba, false);
        g_has_captured_photo = true;
    }
    g_af_lock_ticks = 0;
    g_shutter_flash_ticks = 7;

    format_exposure_summary(&g_st, g_last_shot_meta, (int)sizeof(g_last_shot_meta));

    char msg[64], num[16];
    hui_int_to_str((int)g_shot_count, num, (int)sizeof(num));
    hui_str_copy(msg, (int)sizeof(msg), "CAPTURED #");
    hui_str_cat(msg, (int)sizeof(msg), num);
    hui_show_toast(&g_st, msg);

    char logb[128];
    hui_str_copy(logb, (int)sizeof(logb), "Shutter #");
    hui_str_cat(logb, (int)sizeof(logb), num);
    hui_str_cat(logb, (int)sizeof(logb), ": ");
    hui_str_cat(logb, (int)sizeof(logb), g_last_shot_meta);
    set_log_str(logb);
    g_st.dirty = true;
}

WASM_EXPORT void hui_web_movie_rec(void) {
    if (!g_power_on) return;
    if (g_recording) {
        g_recording = false;
        hui_show_toast(&g_st, "MOVIE REC STOPPED");
        set_log_str("Movie REC stopped");
    } else {
        g_playback = false;
        close_overlay_and_speed_edit();
        g_recording = true;
        g_rec_frames = 0;
        if (g_still_movie_pos == 0) {
            g_still_movie_pos = 1;
        }
        g_st.cam.shoot_mode = HUI_MODE_MOVIE;
        hui_show_toast(&g_st, "MOVIE REC STARTED");
        set_log_str("Movie REC started");
    }
    g_st.dirty = true;
}

WASM_EXPORT void hui_web_af_on(void) {
    if (!g_power_on) return;
    g_playback = false;
    close_overlay_and_speed_edit();
    g_af_lock_ticks = 55;
    hui_show_toast(&g_st, "AF-ON TRACKING");
    set_log_str("AF-ON engaged");
    g_st.dirty = true;
}

WASM_EXPORT void hui_web_ael(void) {
    /* TLA+ AelToggle guard: only active in Live View / Recording with overlay closed */
    if (!g_power_on || g_playback || g_st.overlay_open) return;
    g_ae_lock = !g_ae_lock;
    hui_show_toast(&g_st, g_ae_lock ? "AE LOCK ON" : "AE LOCK OFF");
    set_log_str(g_ae_lock ? "AE-L locked" : "AE-L released");
    g_st.dirty = true;
}

WASM_EXPORT void hui_web_c_btn(int c_num) {
    if (!g_power_on || g_recording) return;
    g_playback = false;
    if (c_num == 5) {
        close_overlay_and_speed_edit();
        g_c5_boost_ticks = 70;
        char val[32], msg[64];
        hui_setting_format_value(&g_st, HUI_SET_C5_SPEED_BOOST, val, (int)sizeof(val));
        hui_str_copy(msg, (int)sizeof(msg), "C5 BOOST: ");
        hui_str_cat(msg, (int)sizeof(msg), val);
        hui_show_toast(&g_st, msg);
        set_log_str(msg);
        g_st.dirty = true;
        return;
    }
    /* TLA+ HUI_UI_FSM ClosedGateStrict: C1-C4 switch tabs when HUI is open, pass to Sony when closed */
    if (g_st.fsm_screen == HUI_FSM_NONE) {
        if (g_playback) { g_playback = false; g_st.dirty = true; }
        const char *lbl = (c_num == 1) ? "C1 -> Sony (Focus Area)" :
                          (c_num == 2) ? "C2 -> Sony (AF Subject)" :
                          (c_num == 3) ? "C3 -> Sony (Video Rec)" :
                                         "C4 -> Sony (Custom)";
        hui_show_toast(&g_st, lbl);
        set_log_str(lbl);
        return;
    }
    if (c_num == 1)      hui_switch_tab(&g_st, HUI_TAB_FOCUS);
    else if (c_num == 2) hui_switch_tab(&g_st, HUI_TAB_CAPTURE);
    else if (c_num == 3) hui_switch_tab(&g_st, HUI_TAB_VIDEO);
    else if (c_num == 4) hui_switch_tab(&g_st, HUI_TAB_SYSTEM);
    g_st.dirty = true;
}

WASM_EXPORT void hui_web_playback(void) {
    if (!g_power_on || g_recording) return;
    if (g_playback) {
        g_playback = false;
        set_log_str("Live View (L0)");
    } else {
        close_overlay_and_speed_edit();
        g_af_lock_ticks = 0;
        g_ae_lock = false;
        g_c5_boost_ticks = 0;
        g_playback = true;
        set_log_str("Playback mode");
    }
    g_st.dirty = true;
}

WASM_EXPORT void hui_web_set_mode_dial(int mode) {
    if (!g_power_on || g_recording) return;
    g_playback = false;
    if (mode >= 0 && mode <= 3) {
        g_last_still_mode = (hui_shoot_mode_t)mode;
        g_mode_dial_tla = (mode == 0) ? 0 : 1;
        if (g_still_movie_pos == 0) {
            g_st.cam.shoot_mode = g_last_still_mode;
        }
        char msg[48];
        hui_str_copy(msg, (int)sizeof(msg), "MODE DIAL: ");
        hui_str_cat(msg, (int)sizeof(msg), hui_shoot_mode_str((hui_shoot_mode_t)mode));
        hui_show_toast(&g_st, msg);
        set_log_str(msg);
        g_st.dirty = true;
    } else if (mode >= 4 && mode <= 7) {
        int idx = mode - 4;
        g_mode_dial_tla = 2;
        hui_apply_profile(&g_st, idx);
        g_still_movie_pos = (g_st.cam.shoot_mode == HUI_MODE_MOVIE) ? 1 : 0;
        const hui_profile_info_t *pi = hui_profile_info(idx);
        char msg[64];
        hui_str_copy(msg, (int)sizeof(msg), "RECALL ");
        hui_str_cat(msg, (int)sizeof(msg), pi ? pi->code : "MR");
        hui_str_cat(msg, (int)sizeof(msg), " · ");
        hui_str_cat(msg, (int)sizeof(msg), pi ? pi->name : "");
        set_log_str(msg);
        g_st.dirty = true;
    }
}

WASM_EXPORT void hui_web_set_still_movie(int pos) {
    if (pos < 0 || pos > 2) return;
    g_still_movie_pos = pos;
    if (!g_power_on) {
        if (pos == 0) g_st.cam.shoot_mode = g_last_still_mode;
        else g_st.cam.shoot_mode = HUI_MODE_MOVIE;
        return;
    }
    g_playback = false;
    if (pos == 0) {
        g_recording = false; /* TLA+ SetStillMovie("STILL") stops active REC */
        g_st.cam.shoot_mode = g_last_still_mode;
        hui_show_toast(&g_st, "STILL MODE");
        set_log_str("Still / Movie switch -> STILL");
    } else if (pos == 1) {
        g_st.cam.shoot_mode = HUI_MODE_MOVIE;
        hui_show_toast(&g_st, "MOVIE MODE");
        set_log_str("Still / Movie switch -> MOVIE");
    } else {
        g_st.cam.shoot_mode = HUI_MODE_MOVIE;
        hui_show_toast(&g_st, "S&Q MOTION MODE");
        set_log_str("Still / Movie switch -> S&Q");
    }
    g_st.dirty = true;
}

WASM_EXPORT void hui_web_step_drive_dial(int delta) {
    if (!g_power_on || g_recording) return;
    g_playback = false;
    hui_setting_step(&g_st, HUI_SET_DRIVE_MODE, delta >= 0 ? +1 : -1);
    char val[32], msg[64];
    hui_setting_format_value(&g_st, HUI_SET_DRIVE_MODE, val, (int)sizeof(val));
    hui_str_copy(msg, (int)sizeof(msg), "DRIVE: ");
    hui_str_cat(msg, (int)sizeof(msg), val);
    hui_show_toast(&g_st, msg);
}

WASM_EXPORT void hui_web_step_focus_dial(int delta) {
    if (!g_power_on || g_recording) return;
    g_playback = false;
    hui_setting_step(&g_st, HUI_SET_AF_MODE, delta >= 0 ? +1 : -1);
    char val[32], msg[64];
    hui_setting_format_value(&g_st, HUI_SET_AF_MODE, val, (int)sizeof(val));
    hui_str_copy(msg, (int)sizeof(msg), "FOCUS: ");
    hui_str_cat(msg, (int)sizeof(msg), val);
    hui_show_toast(&g_st, msg);
}

WASM_EXPORT void hui_web_step_ev_dial(int delta) {
    if (!g_power_on) return;
    if (g_playback) g_playback = false;
    hui_setting_step(&g_st, HUI_SET_EV_COMP, delta >= 0 ? +1 : -1);
    char val[32], msg[64];
    hui_setting_format_value(&g_st, HUI_SET_EV_COMP, val, (int)sizeof(val));
    hui_str_copy(msg, (int)sizeof(msg), "EV DIAL: ");
    hui_str_cat(msg, (int)sizeof(msg), val);
    hui_show_toast(&g_st, msg);
}

WASM_EXPORT void hui_web_step_iso_dial(int delta) {
    if (!g_power_on) return;
    if (g_playback) g_playback = false;
    hui_setting_step(&g_st, HUI_SET_ISO, delta >= 0 ? +1 : -1);
    char val[32], msg[64];
    hui_setting_format_value(&g_st, HUI_SET_ISO, val, (int)sizeof(val));
    hui_str_copy(msg, (int)sizeof(msg), "ISO DIAL: ");
    hui_str_cat(msg, (int)sizeof(msg), val);
    hui_show_toast(&g_st, msg);
}

/* Control Wheel 4-way buttons: Sony live-view shortcuts when closed, D-pad when open */
WASM_EXPORT void hui_web_wheel_dir(int dir) {
    if (!g_power_on) return;
    if (g_recording) {
        if (dir == 0) {
            hui_event_t ev = {HUI_EVT_BTN_DISP, 0, 0};
            hui_handle_event(&g_st, ev);
        }
        return;
    }
    if (g_playback) {
        g_playback = false;
        g_st.dirty = true;
        return;
    }
    if (g_st.fsm_screen == HUI_FSM_NONE) {
        if (dir == 0) {
            hui_event_t ev = {HUI_EVT_BTN_DISP, 0, 0};
            hui_handle_event(&g_st, ev);
        } else if (dir == 1) {
            hui_web_step_iso_dial(1);
        } else if (dir == 2) {
            hui_web_step_ev_dial(1);
        } else if (dir == 3) {
            hui_web_step_drive_dial(1);
        }
        return;
    }
    hui_event_t ev = {HUI_EVT_NONE, 0, 0};
    if (dir == 0)      ev.type = HUI_EVT_BTN_UP;
    else if (dir == 1) ev.type = HUI_EVT_BTN_RIGHT;
    else if (dir == 2) ev.type = HUI_EVT_BTN_DOWN;
    else if (dir == 3) ev.type = HUI_EVT_BTN_LEFT;
    hui_handle_event(&g_st, ev);
}

WASM_EXPORT void hui_web_jump_tab(int tab) {
    if (!g_power_on || g_recording) return;
    g_playback = false;
    if (tab < 0 || tab >= HUI_TAB_COUNT) return;
    hui_state_set_overlay(&g_st, true);
    hui_switch_tab(&g_st, (hui_tab_t)tab);
    g_st.dirty = true;
}

WASM_EXPORT void hui_web_open_find(void) {
    if (!g_power_on || g_recording) return;
    g_playback = false;
    hui_state_set_overlay(&g_st, true);
    hui_open_find(&g_st, g_st.find_cat);
}

WASM_EXPORT void hui_web_open_profiles(void) {
    if (!g_power_on || g_recording) return;
    g_playback = false;
    hui_state_set_overlay(&g_st, true);
    hui_open_profiles(&g_st);
}

WASM_EXPORT void hui_web_open_hub(void) {
    if (!g_power_on || g_recording) return;
    g_playback = false;
    hui_state_set_overlay(&g_st, true);
    hui_open_hub(&g_st);
}

WASM_EXPORT int hui_web_get_layout(void) {
    return g_st.cam.layout_idx;
}

WASM_EXPORT void hui_web_set_layout(int idx) {
    if (!g_power_on || g_playback) return;
    if (idx < 0 || idx >= HUI_LAYOUT_COUNT) return;
    hui_set_layout_mode(&g_st, (hui_layout_mode_t)idx);
    if (!g_st.overlay_open && !g_recording) {
        hui_state_set_overlay(&g_st, true);
    } else if (g_st.modal != HUI_MODAL_NONE) {
        hui_close_modal(&g_st);
    }
    char msg[64];
    hui_str_copy(msg, (int)sizeof(msg), "Layout -> ");
    hui_str_cat(msg, (int)sizeof(msg), hui_layout_mode_name((hui_layout_mode_t)g_st.cam.layout_idx));
    set_log_str(msg);
    g_st.dirty = true;
}

WASM_EXPORT void hui_web_cycle_layout(void) {
    if (!g_power_on || g_playback) return;
    hui_web_set_layout((g_st.cam.layout_idx + 1) % HUI_LAYOUT_COUNT);
}

WASM_EXPORT int hui_web_get_theme(void) {
    return g_st.cam.theme_idx;
}

WASM_EXPORT void hui_web_set_theme(int idx) {
    if (!g_power_on || g_playback) return;
    if (idx < 0 || idx >= HUI_THEME_COUNT) return;
    hui_setting_set(&g_st, HUI_SET_THEME, idx);
    char ts[24], msg[48];
    hui_setting_format_index(HUI_SET_THEME, g_st.cam.theme_idx, ts, (int)sizeof(ts));
    hui_str_copy(msg, (int)sizeof(msg), "UI Style -> ");
    hui_str_cat(msg, (int)sizeof(msg), ts);
    set_log_str(msg);
    g_st.dirty = true;
}

WASM_EXPORT void hui_web_cycle_theme(void) {
    if (!g_power_on || g_playback) return;
    hui_setting_cycle(&g_st, HUI_SET_THEME);
    char ts[24], msg[48];
    hui_setting_format_index(HUI_SET_THEME, g_st.cam.theme_idx, ts, (int)sizeof(ts));
    hui_str_copy(msg, (int)sizeof(msg), "UI Style -> ");
    hui_str_cat(msg, (int)sizeof(msg), ts);
    set_log_str(msg);
    hui_show_toast(&g_st, msg);
}

/* ---- Web Emulator Hover Focus & Cursor Hit-Testing ---- */

static int set_focus_hover(int *field, int target, int kind) {
    if (field && *field != target) {
        *field = target;
        g_st.dirty = true;
    }
    return kind;
}

static int hover_inline_ctrls(hui_setting_id_t parent_id, int x, int y) {
    hui_inline_ctrl_t ctrls[HUI_MAX_INLINE];
    int cnt = hui_setting_get_inline_ctrls(parent_id, ctrls, HUI_MAX_INLINE);
    for (int i = 0; i < cnt; ++i) {
        if (hui_rect_contains(hui_layout_picker_inline_btn(i, cnt), x, y)) return 1;
    }
    return 0;
}

/* Returns cursor kind: 0=default, 1=pointer, 2=grab (slider/ruler), 3=crosshair (WB pad).
 * Updates the UI's native focus highlight when hovering tiles/cards/rows. */
WASM_EXPORT int hui_web_hover_test(int x, int y) {
    if (!g_power_on || g_recording) return 0;
    if (x < 0 || y < 0 || x >= HUI_WIDTH || y >= HUI_HEIGHT) return 0;

    if (g_playback) {
        return 1;
    }

    if (!g_st.overlay_open) {
        if (g_st.l0_mode == HUI_L0_CLEAN) return 0;
        int bot_y = (g_st.l0_mode == HUI_L0_FULL) ? (HUI_HEIGHT - 72) : (HUI_HEIGHT - 60);
        return (y >= bot_y) ? 1 : 0;
    }

    /* L1 Root Grid (Standard, Right-Thumb, Direct Rings, Cinema Home) */
    if (g_st.modal == HUI_MODAL_NONE) {
        if (g_st.cam.layout_idx == HUI_LAYOUT_RIGHT_THUMB) {
            if (x < HUI_RT_DOCK_X) return 1;
            if (hui_rect_contains(hui_layout_rt_close(), x, y)) return 1;
            for (int i = 0; i < 4; ++i) {
                if (hui_rect_contains(hui_layout_rt_tab(i), x, y)) return 1;
            }
            if (hui_rect_contains(hui_layout_rt_scrub_minus(), x, y)) return 1;
            if (hui_rect_contains(hui_layout_rt_scrub_plus(), x, y)) return 1;
            if (hui_rect_contains(hui_layout_rt_scrub_track(), x, y)) return 2;
            for (int i = 0; i < HUI_RT_ROWS; ++i) {
                if (hui_rect_contains(hui_layout_rt_row(i), x, y)) {
                    int kind = hui_rect_contains(hui_layout_rt_row_detail(i), x, y) ? 1 : 2;
                    return set_focus_hover(&g_st.focused_tile, i, kind);
                }
            }
            return 0;
        }
        if (g_st.cam.layout_idx == HUI_LAYOUT_DIRECT_RINGS) {
            if (hui_rect_contains(hui_layout_dr_close(), x, y)) return 1;
            for (int i = 0; i < HUI_DR_BARRELS; ++i) {
                if (hui_rect_contains(hui_layout_dr_barrel(i), x, y)) {
                    int kind = hui_rect_contains(hui_layout_dr_scale_well(i), x, y) ? 2 : 1;
                    return set_focus_hover(&g_st.focused_tile, i, kind);
                }
            }
            for (int i = 0; i < 4; ++i) {
                if (hui_rect_contains(hui_layout_dr_bottom_pad(i), x, y)) {
                    return set_focus_hover(&g_st.focused_tile, 4 + i, 1);
                }
            }
            return 0;
        }
        if (g_st.cam.layout_idx == HUI_LAYOUT_CINEMA_HOME) {
            if (hui_rect_contains(hui_layout_ch_close(), x, y)) return 1;
            if (hui_rect_contains(hui_layout_ch_tape_minus(), x, y)) return 1;
            if (hui_rect_contains(hui_layout_ch_tape_plus(), x, y)) return 1;
            if (hui_rect_contains(hui_layout_ch_tape_pro(), x, y)) return 1;
            for (int i = 0; i < HUI_CH_TAPE_SLOTS; ++i) {
                if (hui_rect_contains(hui_layout_ch_tape_slot(i), x, y)) return 1;
            }
            for (int i = 0; i < HUI_CH_TILES; ++i) {
                if (hui_rect_contains(hui_layout_ch_tile(i), x, y)) {
                    return set_focus_hover(&g_st.focused_tile, i, 1);
                }
            }
            return 0;
        }
        if (y >= HUI_DOCK_Y) {
            if (hui_rect_contains(hui_layout_close_btn(), x, y)) return 1;
            for (int i = 0; i < HUI_TAB_COUNT; ++i) {
                if (hui_rect_contains(hui_layout_dock_tab(i), x, y)) return 1;
            }
            return 0;
        }
        if (g_st.active_tab == HUI_TAB_SYSTEM &&
            hui_rect_contains(hui_layout_system_exit_btn(), x, y)) {
            return set_focus_hover(&g_st.focused_tile, 6, 1);
        }
        for (int i = 0; i < 6; ++i) {
            if (hui_rect_contains(hui_layout_tile(g_st.active_tab, i), x, y)) {
                return set_focus_hover(&g_st.focused_tile, i, 1);
            }
        }
        return 0;
    }

    /* L2 Scale Picker (Shutter / Aperture / ISO / EV / WB) */
    if (g_st.modal == HUI_MODAL_PICKER_SCALE) {
        hui_setting_id_t setting = g_st.picker_setting;
        bool is_wb = (setting == HUI_SET_WHITE_BALANCE);
        if (hui_rect_contains(hui_layout_picker_back_btn(), x, y)) return 1;
        if (hui_rect_contains(hui_layout_picker_done_btn(), x, y)) return 1;

        if (is_wb) {
            if (hui_rect_contains(hui_layout_picker_more_btn(), x, y)) return 1;
            if (g_st.wb_tint_view) {
                if (hui_rect_contains(hui_layout_wb_tint_pad(), x, y)) return 3;
                if (hui_rect_contains(hui_layout_wb_tint_reset_btn(), x, y)) return 1;
                if (hui_rect_contains(hui_layout_wb_tint_awb_btn(), x, y)) return 1;
                if (hui_rect_contains(hui_layout_wb_tint_back_btn(), x, y)) return 1;
                return 0;
            }
            if (hui_rect_contains(hui_layout_wb_scale_track(), x, y)) return 2;
            hui_preset_item_t presets[HUI_MAX_PRESETS];
            int pcnt = hui_setting_get_presets(HUI_SET_WB_KELVIN, presets, HUI_MAX_PRESETS);
            for (int i = 0; i < pcnt; ++i) {
                if (hui_rect_contains(hui_layout_wb_preset_btn(i, pcnt), x, y)) return 1;
            }
            if (hui_rect_contains(hui_layout_wb_mode_card(), x, y)) return 1;
            if (hui_rect_contains(hui_layout_wb_tint_card(), x, y)) return 1;
            return 0;
        }

        if (hui_setting_l3_sheet(setting) != HUI_L3_NONE &&
            hui_rect_contains(hui_layout_picker_more_btn(), x, y)) return 1;
        if (setting == HUI_SET_ISO) {
            for (int i = 0; i < 3; ++i) {
                if (hui_rect_contains(hui_layout_iso_dual_card(i), x, y)) return 1;
            }
            if (hui_rect_contains(hui_layout_iso_scale_track(), x, y)) return 2;
            return hover_inline_ctrls(setting, x, y);
        }
        if (hui_rect_contains(hui_layout_picker_scale_track(), x, y)) return 2;

        hui_preset_item_t presets[HUI_MAX_PRESETS];
        int pcount = hui_setting_get_presets(setting, presets, HUI_MAX_PRESETS);
        for (int i = 0; i < pcount; ++i) {
            if (hui_rect_contains(hui_layout_picker_preset_btn(i, pcount), x, y)) return 1;
        }
        return hover_inline_ctrls(setting, x, y);
    }

    /* L2 Option Grid */
    if (g_st.modal == HUI_MODAL_PICKER_OPTIONS) {
        if (hui_rect_contains(hui_layout_picker_back_btn(), x, y)) return 1;
        if (hui_rect_contains(hui_layout_picker_done_btn(), x, y)) return 1;
        if (hui_setting_l3_sheet(g_st.picker_setting) != HUI_L3_NONE &&
            hui_rect_contains(hui_layout_picker_more_btn(), x, y)) return 1;
        hui_inline_ctrl_t ctrls[HUI_MAX_INLINE];
        bool has_inline = (hui_setting_get_inline_ctrls(g_st.picker_setting, ctrls, HUI_MAX_INLINE) > 0);
        if (has_inline && hover_inline_ctrls(g_st.picker_setting, x, y)) return 1;
        int count = hui_setting_count(g_st.picker_setting);
        for (int i = 0; i < count; ++i) {
            if (hui_rect_contains(hui_layout_picker_option_card(i, count, has_inline), x, y)) {
                return set_focus_hover(&g_st.picker_focus, i, 1);
            }
        }
        return 0;
    }

    /* L2 Storage Read-Only Modal */
    if (g_st.modal == HUI_MODAL_STORAGE_RO) {
        if (hui_rect_contains(hui_layout_picker_back_btn(), x, y)) return 1;
        if (hui_rect_contains(hui_layout_picker_done_btn(), x, y)) return 1;
        if (hui_rect_contains(hui_layout_storage_routing_btn(), x, y)) return 1;
        return 0;
    }

    /* L3 Pro Sheet */
    if (g_st.modal == HUI_MODAL_L3_SHEET) {
        hui_l3_item_t items[HUI_MAX_L3_ROWS];
        int total = hui_l3_sheet_get_items(&g_st, g_st.l3_sheet, items, HUI_MAX_L3_ROWS);
        int pages = (total + HUI_L3_PAGE_SIZE - 1) / HUI_L3_PAGE_SIZE;
        if (pages < 1) pages = 1;
        int page = hui_clampi(g_st.l3_page, 0, pages - 1);
        int start_idx = page * HUI_L3_PAGE_SIZE;
        int vis_count = total - start_idx;
        if (vis_count > HUI_L3_PAGE_SIZE) vis_count = HUI_L3_PAGE_SIZE;

        if (hui_rect_contains(hui_layout_l3_breadcrumb_btn(), x, y)) return 1;
        if (pages > 1 && hui_rect_contains(hui_layout_picker_more_btn(), x, y)) return 1;
        if (hui_rect_contains(hui_layout_picker_done_btn(), x, y)) return 1;

        for (int k = 0; k < vis_count; ++k) {
            int i = start_idx + k;
            if (!hui_rect_contains(hui_layout_l3_card(k, vis_count), x, y)) continue;
            if (items[i].kind == HUI_L3_ITEM_READONLY) return 0;
            int kind = 1;
            if (items[i].kind == HUI_L3_ITEM_SETTING) {
                hui_setting_id_t sid = items[i].setting_id;
                int opt_cnt = hui_setting_count(sid);
                hui_rect_t ctrl = hui_layout_l3_ctrl_col(k, vis_count);
                if ((hui_setting_is_l3_fader(sid) || opt_cnt > 4) &&
                    x >= ctrl.x - 10 && x <= ctrl.x + ctrl.w + 10) {
                    kind = 2;
                }
            }
            return set_focus_hover(&g_st.l3_focus, i, kind);
        }
        return 0;
    }

    /* 2x2 Hub */
    if (g_st.modal == HUI_MODAL_HUB) {
        if (hui_rect_contains(hui_layout_picker_back_btn(), x, y)) return 1;
        if (hui_rect_contains(hui_layout_picker_done_btn(), x, y)) return 1;
        for (int i = 0; i < 4; ++i) {
            if (hui_rect_contains(hui_layout_hub_card(i), x, y)) {
                return set_focus_hover(&g_st.hub_focus, i, 1);
            }
        }
        return 0;
    }

    /* Profiles (MR1-MR4) */
    if (g_st.modal == HUI_MODAL_PROFILES) {
        if (hui_rect_contains(hui_layout_picker_back_btn(), x, y)) return 1;
        if (hui_rect_contains(hui_layout_picker_done_btn(), x, y)) return 1;
        for (int i = 0; i < 5; ++i) {
            if (hui_rect_contains(hui_layout_profile_mode_btn(i), x, y)) return 1;
        }
        for (int i = 0; i < HUI_PROFILE_COUNT; ++i) {
            if (hui_rect_contains(hui_layout_profile_card(i), x, y)) {
                return set_focus_hover(&g_st.profile_focus, i, 1);
            }
        }
        return 0;
    }

    /* FIND */
    if (g_st.modal == HUI_MODAL_FIND) {
        if (hui_rect_contains(hui_layout_picker_back_btn(), x, y)) return 1;
        if (hui_rect_contains(hui_layout_picker_done_btn(), x, y)) return 1;
        for (int i = 0; i < HUI_FIND_CAT_COUNT; ++i) {
            if (hui_rect_contains(hui_layout_find_cat_tab(i), x, y)) return 1;
        }
        hui_find_item_t items[HUI_MAX_FIND_ITEMS];
        int cnt = hui_find_get_items(g_st.find_cat, items, HUI_MAX_FIND_ITEMS);
        for (int i = 0; i < cnt; ++i) {
            if (hui_rect_contains(hui_layout_find_card(i), x, y)) {
                return set_focus_hover(&g_st.find_focus, i, 1);
            }
        }
        return 0;
    }

    return 0;
}

/* ---- Hosted Remote-Control Reconciliation Hooks (iOS / macOS / Windows) ---- */

WASM_EXPORT void hui_web_set_apply_cb(void (*cb)(int setting_id, int value)) {
    g_apply_cb = cb;
}

WASM_EXPORT void hui_web_sync_remote_setting(int setting_id, int value) {
    if (setting_id < 0 || setting_id >= (int)HUI_SET_COUNT) return;
    hui_setting_set_silent(&g_st, (hui_setting_id_t)setting_id, value);
}

WASM_EXPORT int hui_web_get_setting_val(int setting_id) {
    if (setting_id < 0 || setting_id >= (int)HUI_SET_COUNT) return 0;
    return hui_setting_get(&g_st, (hui_setting_id_t)setting_id);
}

WASM_EXPORT void hui_web_set_remote_status(int active, int connected, int rtt_ms,
                                           uint64_t pending_lo, uint64_t pending_hi,
                                           int ack_flash) {
    bool changed = (g_st.remote_active != (active != 0)) ||
                   (g_st.remote_connected != (connected != 0)) ||
                   (g_st.remote_pending_lo != pending_lo) ||
                   (g_st.remote_pending_hi != pending_hi);
    g_st.remote_active     = (active != 0);
    g_st.remote_connected  = (connected != 0);
    g_st.remote_rtt_ms     = rtt_ms;
    g_st.remote_pending_lo = pending_lo;
    g_st.remote_pending_hi = pending_hi;
    if (ack_flash) {
        g_st.remote_ack_ticks = 6;
        changed = true;
    }
    if (changed) g_st.dirty = true;
}

WASM_EXPORT void hui_web_set_remote_status32(int active, int connected, int rtt_ms,
                                             uint32_t p0, uint32_t p1, uint32_t p2,
                                             int ack_flash) {
    uint64_t lo = (uint64_t)p0 | ((uint64_t)p1 << 32);
    uint64_t hi = (uint64_t)p2;
    hui_web_set_remote_status(active, connected, rtt_ms, lo, hi, ack_flash);
}

WASM_EXPORT int hui_web_poll_change_id(void) {
    if (g_chg_head == g_chg_tail) return -1;
    return (int)g_chg_ids[g_chg_head];
}

WASM_EXPORT int hui_web_poll_change_val(void) {
    if (g_chg_head == g_chg_tail) return 0;
    return (int)g_chg_vals[g_chg_head];
}

WASM_EXPORT void hui_web_pop_change(void) {
    if (g_chg_head != g_chg_tail) {
        g_chg_head = (g_chg_head + 1u) % HUI_WEB_CHG_CAP;
    }
}

WASM_EXPORT void hui_web_clear_changes(void) {
    g_chg_head = g_chg_tail = 0;
}

WASM_EXPORT void hui_web_sync_remote_telemetry(int battery_pct, int shoot_mode,
                                               uint32_t focus_pos, int recording,
                                               int playback, uint32_t shots) {
    if (battery_pct >= 0 && battery_pct <= 100 && g_st.cam.battery_pct != battery_pct) {
        g_st.cam.battery_pct = battery_pct;
        g_st.dirty = true;
    }
    if (shoot_mode >= 0 && shoot_mode <= 4 && (int)g_st.cam.shoot_mode != shoot_mode) {
        g_st.cam.shoot_mode = (hui_shoot_mode_t)shoot_mode;
        g_st.dirty = true;
    }
    if (g_st.cam.focus_pos != (uint16_t)focus_pos) {
        g_st.cam.focus_pos = (uint16_t)focus_pos;
        g_st.dirty = true;
    }
    g_recording  = (recording != 0);
    g_playback   = (playback != 0);
    g_shot_count = shots;
}
