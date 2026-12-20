#include "hui_render.h"
#include "hui_icons.h"

/*
 * hui_render.c — Sony a1 II (3.2" 67.6x45.1 mm LCD, 640x480 RGBA4444 OSD)
 *
 * Hasselblad X2D II x Apple WatchOS/CarPlay "Zero Sub-7mm" Architecture:
 *   - Every primary touch target >= 72px tall (>= 6.8-7.1mm) & >= 118px wide (>= 12.5mm).
 *   - L1 Control Screen: Pure 2x3 giant exposure tiles (202x190px = 21.3x17.9mm, 56px numerals)
 *     + ONE single 76px bottom thumb bar (4 giant 160x76px targets). ZERO top chrome bar!
 *   - Hasselblad 2x2 Category Hub: 4 giant 304x192px (32x18mm) cards with live status summaries.
 *   - Unified 72px single modal header with Fitts corner-anchored BACK & DONE.
 *   - Dial-first Scale Pickers: 4 giant 148x74px presets (no tiny -/+ clutter).
 *   - Split 2-View White Balance: spacious KELVIN view + giant 384x384px 2D TINT view.
 *   - Paginated 4-Row L3 Pro Sheets: giant 94px (8.8mm) rows & 60px switches, 1/2 page pill.
 */

/* ---- L0-Only Top Bar Geometry (L1 uses ZERO top chrome bar!) ---- */

hui_rect_t hui_layout_mode_mr_btn(const hui_state_t *st) {
    if (st && st->overlay_open && st->modal == HUI_MODAL_NONE) {
        return hui_layout_dock_tab(0);
    }
    bool is_movie = (st && st->cam.shoot_mode == HUI_MODE_MOVIE);
    bool has_mr   = (st && st->cam.active_profile >= 0 && st->cam.active_profile < HUI_PROFILE_COUNT);
    int w = is_movie ? (has_mr ? 156 : 96) : (has_mr ? 118 : 72);
    hui_rect_t r = {0, 0, w, HUI_TOPBAR_H};
    return r;
}

static int compute_risk_start_x(const hui_state_t *st) {
    bool is_movie = (st && st->cam.shoot_mode == HUI_MODE_MOVIE);
    bool has_mr   = (st && st->cam.active_profile >= 0 && st->cam.active_profile < HUI_PROFILE_COUNT);
    int w = is_movie ? (has_mr ? 156 : 96) : (has_mr ? 118 : 72);
    return w + 8;
}

hui_rect_t hui_layout_risk_pill(const hui_state_t *st, int idx) {
    hui_risk_pill_t pills[4];
    int cnt = hui_get_active_risk_pills(st, pills, 4);
    if (idx < 0 || idx >= cnt) {
        hui_rect_t empty = {0, 0, 0, 0};
        return empty;
    }
    int x = compute_risk_start_x(st);
    for (int i = 0; i <= idx; ++i) {
        int pw = 16 + hui_text_width(HUI_FONT_LABEL, pills[i].label, 0) + 10;
        if (pw < 60) pw = 60;
        if (x + pw > 384) {
            hui_rect_t empty = {0, 0, 0, 0};
            return empty;
        }
        if (i == idx) {
            hui_rect_t r = {x, 6, pw, 44};
            return r;
        }
        x += pw + 6;
    }
    hui_rect_t empty = {0, 0, 0, 0};
    return empty;
}

hui_rect_t hui_layout_find_btn(void) {
    return hui_layout_dock_tab(2); /* Giant 160x76 bottom thumb slot */
}

hui_rect_t hui_layout_ibis_btn(void) {
    hui_rect_t r = {0, 0, 0, 0};
    return r;
}

hui_rect_t hui_layout_cards_btn(void) {
    hui_rect_t r = {0, 0, 0, 0};
    return r;
}

hui_rect_t hui_layout_close_btn(void) {
    hui_rect_t r = {540, HUI_DOCK_Y, 100, HUI_DOCK_H}; /* Compact bottom-right Battery + Close X */
    return r;
}

/* ---- L0 Live View Ribbon & Zero-Chrome Speed-Edit Plate ---- */

hui_rect_t hui_layout_l0_ribbon_pill(int idx) {
    int y = HUI_HEIGHT - 72;
    int h = 72;
    if (idx == 6) {
        hui_rect_t menu = {HUI_WIDTH - 100, y, 100, h};
        return menu;
    }
    int cell_w = (HUI_WIDTH - 100) / 6; /* 90px x 6 = 540 */
    hui_rect_t r = {idx * cell_w, y, cell_w, h};
    return r;
}

hui_rect_t hui_layout_l0_speed_plate(void) {
    hui_rect_t r = {(HUI_WIDTH - 380) / 2, HUI_HEIGHT - 158, 380, 76};
    return r;
}

hui_rect_t hui_layout_l0_speed_fader(void) {
    hui_rect_t p = hui_layout_l0_speed_plate();
    hui_rect_t f = {p.x + 16, p.y + 44, p.w - 32, 24};
    return f;
}

/* ---- L1 Slim Single-Row 56px Bottom Spatial Rail (5 x 108px tabs + 100px Batt/X) ---- */

hui_rect_t hui_layout_dock_tab(int idx) {
    int slot = hui_clampi(idx, 0, HUI_TAB_COUNT - 1);
    hui_rect_t r = {slot * 108, HUI_DOCK_Y, 108, HUI_DOCK_H};
    return r;
}

/* ---- Hasselblad 2x2 Giant Category Hub (304x192px = 32.1x18.0mm Cards!) ---- */

hui_rect_t hui_layout_hub_card(int idx) {
    int col = idx % 2;
    int row = idx / 2;
    int card_w = 304;
    int card_h = 192;
    int gap = 8;
    hui_rect_t r = {12 + col * (card_w + gap), 72 + row * (card_h + gap), card_w, card_h};
    return r;
}

/* ---- L1 Full-Bleed 2x3 Hairline Void Matrix (y = 0..436, 91% of screen is pure tiles!) ---- */

hui_rect_t hui_layout_tile(hui_tab_t tab, int tile_idx) {
    int col = tile_idx % 3;
    int row = tile_idx / 3;
    int x0 = (col == 0) ? 0 : (col == 1 ? 213 : 427);
    int w  = (col == 1) ? 214 : 213; /* 213 + 214 + 213 = 640 exact full-bleed */

    if (tab == HUI_TAB_SYSTEM) {
        int tile_h = 186; /* 0..186, 186..372; exit strip 372..436 (64px tall) */
        hui_rect_t r = {x0, row * tile_h, w, tile_h};
        return r;
    } else {
        int tile_h = 218; /* 0..218, 218..436 = HUI_DOCK_Y (213x218px giant hairline cells!) */
        hui_rect_t r = {x0, row * tile_h, w, tile_h};
        return r;
    }
}

hui_rect_t hui_layout_system_exit_btn(void) {
    hui_rect_t r = {0, 372, HUI_WIDTH, 64};
    return r;
}

/* ---- Unified 56px Slim Swiss Sheet Header (Left = < TAB, Right = quiet Close X) ---- */

hui_rect_t hui_layout_picker_back_btn(void) {
    hui_rect_t r = {0, 0, 156, HUI_MODAL_HDR_H};
    return r;
}

hui_rect_t hui_layout_picker_more_btn(void) {
    hui_rect_t r = {456, 0, 112, HUI_MODAL_HDR_H};
    return r;
}

hui_rect_t hui_layout_picker_done_btn(void) {
    hui_rect_t r = {572, 0, 68, HUI_MODAL_HDR_H}; /* Quiet top-right Close X -> Live View */
    return r;
}

/* ---- Dial-First L2 Scale Picker Geometry (y = 72..480, ZERO tiny -/+ buttons!) ---- */

hui_rect_t hui_layout_picker_scale_track(void) {
    hui_rect_t r = {12, 154, 616, 138};
    return r;
}

hui_rect_t hui_layout_iso_dual_card(int slot) {
    /* Primary Dual-Gain ISO Hero Strip (y = 144..238):
     *   0 = LOW GAIN (244px), 1 = HIGH GAIN (244px), 2 = AUTO (112px) */
    if (slot == 0) { hui_rect_t r = {12,  144, 244, 94}; return r; }
    if (slot == 1) { hui_rect_t r = {264, 144, 244, 94}; return r; }
    hui_rect_t r = {516, 144, 112, 94};
    return r;
}

hui_rect_t hui_layout_iso_scale_track(void) {
    /* Secondary Fine / Between-Gain ISO Scale Ruler (below the Dual-Gain hero strip) */
    hui_rect_t r = {12, 260, 616, 118};
    return r;
}

hui_rect_t hui_layout_picker_minus_btn(void) {
    hui_rect_t r = {0, 0, 0, 0}; /* Replaced by Front/Rear Dials + Tap-to-Jump Ruler */
    return r;
}

hui_rect_t hui_layout_picker_plus_btn(void) {
    hui_rect_t r = {0, 0, 0, 0};
    return r;
}

hui_rect_t hui_layout_picker_preset_btn(int idx, int count) {
    if (count <= 0) count = 1;
    int area_x = 12;
    int area_w = 616;
    int gap = 8;
    int btn_w = (area_w - gap * (count - 1)) / count;
    int total_w = btn_w * count + gap * (count - 1);
    int start_x = area_x + (area_w - total_w) / 2;
    hui_rect_t r = {start_x + idx * (btn_w + gap), 302, btn_w, 74}; /* 148x74px for 4 presets! */
    return r;
}

hui_rect_t hui_layout_picker_inline_btn(int idx, int count) {
    if (count <= 0) count = 1;
    int area_x = 12;
    int area_w = 616;
    int gap = 8;
    int btn_w = (area_w - gap * (count - 1)) / count;
    hui_rect_t r = {area_x + idx * (btn_w + gap), 386, btn_w, 86}; /* 8.1 mm tall! */
    return r;
}

/* ---- Split 2-View White Balance (TEMP View | Giant 384x384 TINT View) ---- */

hui_rect_t hui_layout_wb_scale_track(void) {
    return hui_layout_picker_scale_track(); /* Full-width 616x138 prismatic Kelvin ruler! */
}

hui_rect_t hui_layout_wb_minus_btn(void) {
    hui_rect_t r = {0, 0, 0, 0};
    return r;
}

hui_rect_t hui_layout_wb_plus_btn(void) {
    hui_rect_t r = {0, 0, 0, 0};
    return r;
}

hui_rect_t hui_layout_wb_preset_btn(int idx, int count) {
    return hui_layout_picker_preset_btn(idx, count); /* 4 giant 148x74px Kelvin presets! */
}

hui_rect_t hui_layout_wb_mode_card(void) {
    hui_rect_t r = {12, 386, 304, 86}; /* 32.1 x 8.1 mm */
    return r;
}

hui_rect_t hui_layout_wb_tint_card(void) {
    hui_rect_t r = {324, 386, 304, 86}; /* 32.1 x 8.1 mm */
    return r;
}

hui_rect_t hui_layout_wb_tint_pad(void) {
    hui_rect_t r = {12, 84, 384, 384}; /* GIANT 40.6 x 36.1 mm 2D color pad! */
    return r;
}

hui_rect_t hui_layout_wb_tint_reset_btn(void) {
    hui_rect_t r = {408, 180, 220, 88}; /* 23.2 x 8.3 mm */
    return r;
}

hui_rect_t hui_layout_wb_tint_awb_btn(void) {
    hui_rect_t r = {408, 280, 220, 96}; /* 23.2 x 9.0 mm */
    return r;
}

hui_rect_t hui_layout_wb_tint_back_btn(void) {
    hui_rect_t r = {408, 388, 220, 80}; /* 23.2 x 7.5 mm */
    return r;
}

hui_rect_t hui_layout_picker_wb_mode_btn(int idx, int count) {
    (void)idx; (void)count;
    return hui_layout_wb_mode_card();
}

hui_rect_t hui_layout_wb_awb_prio_btn(int idx) {
    (void)idx;
    return hui_layout_wb_tint_awb_btn();
}

/* ---- L2 Option Grid & Read-Only Storage (y = 72..480) ---- */

hui_rect_t hui_layout_picker_option_card(int idx, int count, bool has_inline) {
    int cols = (count <= 4) ? 2 : 3;
    int rows = (count + cols - 1) / cols;
    int area_x = 12;
    int area_y = 82;
    int area_w = 616;
    int area_h = has_inline ? 292 : 386;
    int gap_x = 8;
    int gap_y = 8;

    int card_w = (area_w - gap_x * (cols - 1)) / cols;
    int max_card_h = (area_h - gap_y * (rows - 1)) / rows;
    int card_h = max_card_h;
    if (card_h > 170) card_h = 170;
    if (card_h < 80)  card_h = 80;

    int total_h = rows * card_h + (rows - 1) * gap_y;
    int start_y = area_y + (area_h - total_h) / 2;
    if (start_y < area_y) start_y = area_y;

    int col = idx % cols;
    int row = idx / cols;
    hui_rect_t r = {
        area_x + col * (card_w + gap_x),
        start_y + row * (card_h + gap_y),
        card_w,
        card_h
    };
    return r;
}

hui_rect_t hui_layout_storage_routing_btn(void) {
    hui_rect_t r = {12, 308, 616, 74}; /* 65.1 x 7.0 mm */
    return r;
}

/* ---- Paginated 4-Row L3 Pro Sheet Geometry (ALWAYS 94px = 8.8mm per row!) ---- */

hui_rect_t hui_layout_l3_breadcrumb_btn(void) {
    return hui_layout_picker_back_btn();
}

hui_rect_t hui_layout_l3_card(int idx, int count) {
    int vis_count = (count > HUI_L3_PAGE_SIZE) ? HUI_L3_PAGE_SIZE : count;
    if (vis_count < 1) vis_count = 1;
    int row_in_page = idx % HUI_L3_PAGE_SIZE;
    int row_h = 94; /* 8.8 mm tall per row! 4 * 94 = 376 + 3*4 gaps = 388 */
    int gap = 4;
    int total_h = vis_count * row_h + (vis_count - 1) * gap;
    int avail_y = 82;
    int avail_h = 388;
    int start_y = avail_y + (avail_h - total_h) / 2;
    if (start_y < avail_y) start_y = avail_y;
    hui_rect_t r = {12, start_y + row_in_page * (row_h + gap), 616, row_h};
    return r;
}

hui_rect_t hui_layout_l3_ctrl_col(int idx, int count) {
    hui_rect_t row = hui_layout_l3_card(idx, count);
    int ch = 60; /* Bold 5.6mm visual control inside 8.8mm full-row touch target */
    hui_rect_t ctrl = {320, row.y + (row.h - ch) / 2, 296, ch};
    return ctrl;
}

/* ---- Quick Profiles (MR1-MR4) & FIND Geometry (y = 72..480) ---- */

hui_rect_t hui_layout_profile_mode_btn(int idx) {
    int area_x = 12;
    int area_w = 616;
    int gap = 6;
    int btn_w = (area_w - gap * 4) / 5; /* 118 x 72 px = 12.5 x 6.8 mm */
    hui_rect_t r = {area_x + idx * (btn_w + gap), 82, btn_w, 72};
    return r;
}

hui_rect_t hui_layout_profile_card(int idx) {
    int col = idx % 2;
    int row = idx / 2;
    int area_x = 12;
    int start_y = 166;
    int card_w = 304;
    int card_h = 148;
    int gap_x = 8;
    int gap_y = 8;
    hui_rect_t r = {
        area_x + col * (card_w + gap_x),
        start_y + row * (card_h + gap_y),
        card_w,
        card_h
    };
    return r;
}

hui_rect_t hui_layout_find_cat_tab(int idx) {
    int area_x = 12;
    int area_w = 616;
    int gap = 6;
    int btn_w = (area_w - gap * (HUI_FIND_CAT_COUNT - 1)) / HUI_FIND_CAT_COUNT; /* 118 x 72 px */
    hui_rect_t r = {area_x + idx * (btn_w + gap), 82, btn_w, 72};
    return r;
}

hui_rect_t hui_layout_find_card(int idx) {
    int col = idx % 2;
    int row = idx / 2;
    int area_x = 12;
    int start_y = 166;
    int card_w = 304;
    int card_h = 96;
    int gap_x = 8;
    int gap_y = 8;
    hui_rect_t r = {
        area_x + col * (card_w + gap_x),
        start_y + row * (card_h + gap_y),
        card_w,
        card_h
    };
    return r;
}

int hui_layout_scale_step_px(hui_setting_id_t id) {
    switch (id) {
    case HUI_SET_TRACKING_SENS:
    case HUI_SET_BRIGHTNESS:
        return 88;
    case HUI_SET_EV_COMP:
        return 32;
    case HUI_SET_WB_KELVIN:
    case HUI_SET_WHITE_BALANCE:
        return 28;
    case HUI_SET_AUDIO_GAIN:
        return 30;
    default:
        return 36;
    }
}

/* ---- Pure-Integer Normalized Vernier Helper (Zero Soft-Float!) ---- */

static float setting_norm01(const hui_state_t *st, hui_setting_id_t id) {
    if (id == HUI_SET_WHITE_BALANCE) id = HUI_SET_WB_KELVIN;
    int cnt = hui_setting_count(id);
    if (cnt <= 1) return 0.0f;
    int val = hui_setting_get(st, id);
    return (float)val / (float)(cnt - 1);
}

static bool setting_is_bipolar(hui_setting_id_t id) {
    return (id == HUI_SET_EV_COMP ||
            id == HUI_SET_BRIGHTNESS ||
            id == HUI_SET_LOOK_CONTRAST ||
            id == HUI_SET_LOOK_SAT ||
            id == HUI_SET_LOOK_SHARP ||
            id == HUI_SET_FLASH_COMP);
}

/* ---- Design-Language Helpers (Signal / Studio / Lumen / Void / Carbon / Darkroom / Paper) ---- */

static inline uint32_t theme_accent_ink(const hui_theme_colors_t *pal) {
    if (!pal) return 0xFF000000u;
    if (pal->is_night_red) return pal->bg_canvas; /* pitch-black on ruby — zero white photons */
    if (pal->is_light || pal->crimson_dot) return 0xFFFFFFFFu; /* white on vermilion / crimson */
    return pal->bg_canvas;
}

static void draw_reticle_brackets(hui_surface_t *s, hui_rect_t r,
                                  int inset, int arm, int thick, uint32_t col) {
    int x0 = r.x + inset;
    int y0 = r.y + inset;
    int x1 = r.x + r.w - inset;
    int y1 = r.y + r.h - inset;
    if (x1 - x0 < arm * 2 || y1 - y0 < arm * 2) return;

    hui_rect_t tl_h = {x0, y0, arm, thick};
    hui_rect_t tl_v = {x0, y0, thick, arm};
    hui_rect_t tr_h = {x1 - arm, y0, arm, thick};
    hui_rect_t tr_v = {x1 - thick, y0, thick, arm};
    hui_rect_t bl_h = {x0, y1 - thick, arm, thick};
    hui_rect_t bl_v = {x0, y1 - arm, thick, arm};
    hui_rect_t br_h = {x1 - arm, y1 - thick, arm, thick};
    hui_rect_t br_v = {x1 - thick, y1 - arm, thick, arm};

    hui_fill_rect(s, tl_h, col);
    hui_fill_rect(s, tl_v, col);
    hui_fill_rect(s, tr_h, col);
    hui_fill_rect(s, tr_v, col);
    hui_fill_rect(s, bl_h, col);
    hui_fill_rect(s, bl_v, col);
    hui_fill_rect(s, br_h, col);
    hui_fill_rect(s, br_v, col);
}

/* ---- L0-Only Top Bar (Read-Only Telemetry + Mode/FIND on Live View) ---- */

static void render_l0_top_bar(hui_surface_t *s, const hui_state_t *st, const hui_theme_colors_t *pal) {
    hui_rect_t bar = {0, 0, HUI_WIDTH, HUI_TOPBAR_H};
    hui_fill_rect(s, bar, (pal->bg_chrome & 0x00FFFFFFu) | 0xEE000000u);
    hui_hline(s, 0, HUI_TOPBAR_H - 1, HUI_WIDTH, pal->border);

    hui_rect_t mode_hit = hui_layout_mode_mr_btn(st);
    hui_rect_t mode_vis = {mode_hit.x + 8, 8, mode_hit.w - 12, 40};
    char mode_lbl[24];
    hui_str_copy(mode_lbl, (int)sizeof(mode_lbl), hui_shoot_mode_str(st->cam.shoot_mode));
    if (st->cam.active_profile >= 0 && st->cam.active_profile < HUI_PROFILE_COUNT) {
        hui_str_cat(mode_lbl, (int)sizeof(mode_lbl), " · ");
        hui_str_cat(mode_lbl, (int)sizeof(mode_lbl), hui_profile_info(st->cam.active_profile)->code);
    }
    if (pal->alpha_left_bar) {
        /* Sony Alpha Pro: machined mode badge + crisp 1px border + 3px left α orange bar */
        hui_draw_panel(s, mode_vis, 0, pal->surface_focus, pal->border_bright, 1.0f);
        hui_rect_t lbar = {mode_vis.x, mode_vis.y, 3, mode_vis.h};
        hui_fill_rect(s, lbar, pal->accent);
        hui_rect_t txt_r = {mode_vis.x + 3, mode_vis.y, mode_vis.w - 3, mode_vis.h};
        hui_draw_text_fit(s, HUI_FONT_BODY, HUI_FONT_LABEL, txt_r, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          pal->text_primary, mode_lbl, 0);
    } else if (pal->reticle_focus) {
        /* Void: high-contrast inverted optical mode badge */
        hui_fill_rect(s, mode_vis, pal->accent);
        hui_draw_text_fit(s, HUI_FONT_BODY, HUI_FONT_LABEL, mode_vis, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          pal->bg_canvas, mode_lbl, 0);
    } else if (pal->pill_dock) {
        /* Apple: rounded capsule pill with Cupertino yellow ink */
        hui_draw_panel(s, mode_vis, 12, pal->surface_focus, pal->border_bright, 1.0f);
        hui_draw_text_fit(s, HUI_FONT_BODY, HUI_FONT_LABEL, mode_vis, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          pal->accent, mode_lbl, 0);
    } else if (pal->card_radius > 0) {
        /* Hasselblad: 6px rounded matte studio badge */
        hui_draw_panel(s, mode_vis, pal->card_radius, pal->surface_focus, pal->border_bright, 1.0f);
        hui_draw_text_fit(s, HUI_FONT_BODY, HUI_FONT_LABEL, mode_vis, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          pal->text_primary, mode_lbl, 0);
    } else {
        /* Leica: sharp architectural badge + razor crimson top bar */
        hui_fill_rect(s, mode_vis, pal->surface_focus);
        hui_rect_t top_b = {mode_vis.x, mode_vis.y, mode_vis.w, 2};
        hui_fill_rect(s, top_b, pal->accent);
        hui_draw_text_fit(s, HUI_FONT_BODY, HUI_FONT_LABEL, mode_vis, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          pal->text_primary, mode_lbl, 0);
    }

    hui_risk_pill_t pills[4];
    int pcnt = hui_get_active_risk_pills(st, pills, 4);
    for (int i = 0; i < pcnt && i < 2; ++i) {
        hui_rect_t pr = hui_layout_risk_pill(st, i);
        if (pr.w <= 0) break;
        uint32_t dot_col = (pills[i].kind == HUI_RISK_PRECAP) ? pal->amber :
                           (pills[i].kind == HUI_RISK_S35) ? pal->red :
                           (pills[i].kind == HUI_RISK_OPENGATE) ? pal->teal : pal->text_tertiary;
        hui_fill_circle(s, (float)(pr.x + 6), (float)(pr.y + pr.h / 2), 4.0f, dot_col);
        hui_rect_t tr = {pr.x + 15, pr.y, pr.w - 15, pr.h};
        hui_draw_text_aligned(s, HUI_FONT_LABEL, tr, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              pal->text_primary, pills[i].label, 0);
    }

    hui_draw_battery_icon_pal(s, 542, 20, st->cam.battery_pct, pal);
    char batt_s[12];
    hui_int_to_str(st->cam.battery_pct, batt_s, (int)sizeof(batt_s));
    hui_str_cat(batt_s, (int)sizeof(batt_s), "%");
    hui_rect_t batt_r = {582, 8, 50, 40};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, batt_r, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          st->cam.battery_pct <= 25 ? pal->amber : pal->text_primary, batt_s, 0);
}

/* ---- Zero-Chrome Speed-Edit Plate (Floating in L0) ---- */

static void render_speed_edit_plate(hui_surface_t *s, const hui_state_t *st,
                                    const hui_theme_colors_t *pal) {
    if (!st || !st->speed_edit_active) return;

    hui_rect_t p = hui_layout_l0_speed_plate();
    int rad = pal->card_radius;
    if (rad > 12) rad = 12;
    if (pal->alpha_left_bar) {
        hui_draw_panel(s, p, 0, (pal->bg_chrome & 0x00FFFFFFu) | 0xEE000000u,
                       pal->accent, 1.0f);
        hui_rect_t lbar = {p.x, p.y, 3, p.h};
        hui_fill_rect(s, lbar, pal->accent);
        if (st->speed_edit_setting == HUI_SET_WHITE_BALANCE) {
            hui_draw_spectral_filament_pal(s, p.x + 3, p.y, p.w - 4, 3, 0xFFu, pal);
        }
    } else {
        hui_draw_panel(s, p, rad, (pal->bg_chrome & 0x00FFFFFFu) | 0xEE000000u,
                       rad > 0 ? pal->accent : pal->border_bright, rad > 0 ? 1.5f : 1.0f);

        if (st->speed_edit_setting == HUI_SET_WHITE_BALANCE) {
            int ins = rad > 1 ? rad : 1;
            hui_draw_spectral_filament_pal(s, p.x + ins, p.y, p.w - ins * 2, 3, 0xFFu, pal);
        } else if (rad == 0) {
            hui_rect_t top_fil = {p.x, p.y, p.w, 3};
            hui_fill_rect(s, top_fil, pal->accent);
        }
    }

    hui_setting_id_t sid = st->speed_edit_setting;
    hui_rect_t lr = {p.x + 16, p.y + 10, 184, 28};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, lr, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_second, hui_setting_title(sid), 0);

    char val_s[32];
    hui_setting_format_value(st, sid, val_s, (int)sizeof(val_s));
    hui_rect_t vr = {p.x + 202, p.y + 8, p.w - 218, 32};
    hui_draw_text_fit(s, HUI_FONT_VALUE_MD, HUI_FONT_BODY, vr, HUI_ALIGN_RIGHT, HUI_VALIGN_MIDDLE,
                      pal->text_primary, val_s, 0);

    hui_rect_t fr = hui_layout_l0_speed_fader();
    hui_draw_vernier_fader(s, fr, setting_norm01(st, sid), setting_is_bipolar(sid),
                           11, true, pal);
}

/* ---- L0 Live View HUD Overlay ---- */

void hui_render_l0_hud(const hui_state_t *st, hui_pixel_t *fb_argb8888) {
    if (!st || !fb_argb8888) return;
    hui_surface_t surf;
    hui_surface_init(&surf, fb_argb8888, HUI_WIDTH, HUI_HEIGHT);
    const hui_theme_colors_t *pal = hui_theme_palette((hui_theme_t)st->cam.theme_idx);

    if (st->l0_mode == HUI_L0_FULL) {
        render_l0_top_bar(&surf, st, pal);

        if (st->cam.histogram_on) {
            uint8_t bins[48];
            bool s_clip = false, h_clip = false;
            hui_compute_histogram(st, bins, &s_clip, &h_clip);
            hui_rect_t hr = {468, 336, 160, 60};
            hui_draw_histogram(&surf, hr, bins, s_clip, h_clip, true, pal);
        }

        hui_rect_t rib = {0, HUI_HEIGHT - 72, HUI_WIDTH, 72};
        hui_fill_rect(&surf, rib, (pal->bg_chrome & 0x00FFFFFFu) | 0xEE000000u);
        hui_draw_spectral_filament_pal(&surf, 0, rib.y, HUI_WIDTH, 2, 0xCCu, pal);

        bool is_movie = (st->cam.shoot_mode == HUI_MODE_MOVIE);
        const char *labels[6] = {"SS", "F/", "ISO", is_movie ? "AUD" : "EV", "WB", "AF"};
        hui_setting_id_t ids[6] = {
            HUI_SET_SHUTTER, HUI_SET_APERTURE, HUI_SET_ISO,
            is_movie ? HUI_SET_AUDIO_GAIN : HUI_SET_EV_COMP,
            HUI_SET_WHITE_BALANCE, HUI_SET_AF_MODE
        };

        for (int i = 0; i < 6; ++i) {
            hui_rect_t pr = hui_layout_l0_ribbon_pill(i);
            if (i > 0) hui_vline(&surf, pr.x, pr.y + 12, pr.h - 24, pal->border);

            hui_rect_t lr = {pr.x + 6, pr.y + 10, pr.w - 12, 20};
            hui_draw_text_aligned(&surf, HUI_FONT_LABEL, lr, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  pal->text_tertiary, labels[i], 0);

            char val[32];
            if (i == 5) {
                hui_setting_format_index(HUI_SET_AF_MODE, st->cam.af_mode_idx, val, (int)sizeof(val));
            } else {
                hui_setting_format_value(st, ids[i], val, (int)sizeof(val));
            }
            hui_rect_t vr = {pr.x + 4, pr.y + 34, pr.w - 8, 28};
            uint32_t vcol = (i == 3 && !is_movie && st->cam.ev_idx != 15) ? pal->accent : pal->text_primary;
            hui_draw_text_fit(&surf, HUI_FONT_BODY, HUI_FONT_LABEL, vr, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                              vcol, val, 0);
        }

        hui_rect_t menu_r = hui_layout_l0_ribbon_pill(6);
        if (pal->alpha_left_bar) {
            hui_rect_t btn = {menu_r.x + 4, menu_r.y + 10, menu_r.w - 8, menu_r.h - 20};
            hui_draw_panel(&surf, btn, 0, pal->surface, pal->border_bright, 1.0f);
            hui_rect_t lbar = {btn.x, btn.y, 3, btn.h};
            hui_fill_rect(&surf, lbar, pal->accent);
            hui_rect_t txt_r = {btn.x + 3, btn.y, btn.w - 3, btn.h};
            hui_draw_text_aligned(&surf, HUI_FONT_BODY, txt_r, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  pal->text_primary, "MENU", 0);
        } else if (pal->pill_dock) {
            hui_rect_t pill = {menu_r.x + 8, menu_r.y + 14, menu_r.w - 16, menu_r.h - 28};
            hui_draw_panel(&surf, pill, 14, pal->surface_focus, pal->accent, 1.5f);
            hui_draw_text_aligned(&surf, HUI_FONT_BODY, pill, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  pal->accent, "MENU", 0);
        } else if (pal->card_radius > 0) {
            hui_rect_t btn = {menu_r.x + 6, menu_r.y + 10, menu_r.w - 12, menu_r.h - 20};
            hui_draw_panel(&surf, btn, pal->card_radius, pal->surface_focus,
                           pal->is_light ? pal->text_primary : pal->accent, 1.5f);
            if (pal->crimson_dot) {
                hui_fill_circle(&surf, (float)(btn.x + btn.w - 9), (float)(btn.y + 9), 2.5f, pal->accent);
            }
            hui_draw_text_aligned(&surf, HUI_FONT_BODY, btn, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  pal->text_primary, "MENU", 0);
        } else if (pal->reticle_focus) {
            hui_fill_rect(&surf, menu_r, pal->surface_focus);
            draw_reticle_brackets(&surf, menu_r, 6, 10, 2, pal->accent);
            hui_draw_text_aligned(&surf, HUI_FONT_BODY, menu_r, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  pal->text_primary, "MENU", 0);
        } else {
            hui_fill_rect(&surf, menu_r, pal->surface_focus);
            hui_rect_t mfil = {menu_r.x, menu_r.y + 2, menu_r.w, 2};
            hui_fill_rect(&surf, mfil, pal->accent);
            if (pal->crimson_dot) {
                hui_fill_circle(&surf, (float)(menu_r.x + menu_r.w - 10), (float)(menu_r.y + 12), 2.5f, pal->accent);
            }
            hui_draw_text_aligned(&surf, HUI_FONT_BODY, menu_r, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  pal->text_primary, "MENU", 0);
        }
    } else if (st->l0_mode == HUI_L0_MINIMAL) {
        hui_rect_t rib = {0, HUI_HEIGHT - 60, HUI_WIDTH, 60};
        hui_fill_rect(&surf, rib, (pal->bg_chrome & 0x00FFFFFFu) | 0xEE000000u);
        hui_draw_spectral_filament_pal(&surf, 0, rib.y, HUI_WIDTH, 1, 0xAAu, pal);

        bool is_movie = (st->cam.shoot_mode == HUI_MODE_MOVIE);
        hui_setting_id_t ids[6] = {
            HUI_SET_SHUTTER, HUI_SET_APERTURE, HUI_SET_ISO,
            is_movie ? HUI_SET_AUDIO_GAIN : HUI_SET_EV_COMP,
            HUI_SET_WHITE_BALANCE, HUI_SET_AF_MODE
        };
        for (int i = 0; i < 6; ++i) {
            hui_rect_t pr = {i * 90, rib.y, 90, rib.h};
            if (i > 0) hui_vline(&surf, pr.x, pr.y + 12, rib.h - 24, pal->border);
            char val[32];
            hui_setting_format_value(st, ids[i], val, (int)sizeof(val));
            uint32_t vcol = (i == 3 && !is_movie && st->cam.ev_idx != 15) ? pal->accent : pal->text_primary;
            hui_draw_text_fit(&surf, HUI_FONT_BODY, HUI_FONT_LABEL, pr, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                              vcol, val, 0);
        }
        hui_rect_t menu_r = {540, rib.y, 100, rib.h};
        if (pal->alpha_left_bar) {
            hui_rect_t lbar = {menu_r.x, menu_r.y + 2, 3, menu_r.h - 2};
            hui_fill_rect(&surf, lbar, pal->accent);
            hui_draw_text_aligned(&surf, HUI_FONT_BODY, menu_r, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  pal->text_primary, "MENU", 0);
        } else {
            hui_vline(&surf, menu_r.x, menu_r.y + 2, menu_r.h - 2, pal->accent);
            hui_draw_text_aligned(&surf, HUI_FONT_BODY, menu_r, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  pal->text_second, "MENU", 0);
        }
    }

    render_speed_edit_plate(&surf, st, pal);
}

static inline bool rects_overlap(hui_rect_t a, hui_rect_t b) {
    return a.x < (b.x + b.w) && (a.x + a.w) > b.x &&
           a.y < (b.y + b.h) && (a.y + a.h) > b.y;
}

/* Theme-aware card panel: uses rounded rects for Hasselblad (6px) & Apple (12px),
 * fast borderless void fast-path for Leica & Void (0px). */
static void draw_themed_card(hui_surface_t *s, hui_rect_t r,
                             uint32_t fill, uint32_t border, float border_w,
                             const hui_theme_colors_t *pal) {
    int rad = pal ? pal->card_radius : 0;
    if (rad <= 2) {
        if (fill == pal->bg_canvas && border_w <= 1.2f) {
            if (r.w > 1 && r.h > 1 && ((border >> 24) & 0xFFu) > 0u) {
                hui_hline(s, r.x, r.y, r.w, border);
                hui_hline(s, r.x, r.y + r.h - 1, r.w, border);
                if (r.h > 2) {
                    hui_vline(s, r.x, r.y + 1, r.h - 2, border);
                    hui_vline(s, r.x + r.w - 1, r.y + 1, r.h - 2, border);
                }
            }
        } else {
            hui_draw_panel(s, r, 0, fill, border, border_w);
        }
    } else {
        hui_draw_panel(s, r, rad, fill, border, border_w);
    }
}

/* Draw card active/focus decoration respecting all 5 UI design languages */
static void draw_card_box_state(hui_surface_t *s, hui_rect_t r,
                                uint32_t fill, bool accent_lit, bool show_dot,
                                const hui_theme_colors_t *pal) {
    if (pal->alpha_left_bar) {
        /* Sony Alpha Pro: machined 2px Fn card + crisp 1px α orange outline & 3px left bar when active */
        draw_themed_card(s, r, fill, accent_lit ? pal->accent : pal->border, 1.0f, pal);
        if (accent_lit) {
            hui_rect_t lbar = {r.x, r.y, 3, r.h};
            hui_fill_rect(s, lbar, pal->accent);
        }
    } else if (pal->card_radius > 0) {
        /* Studio (6px), Lumen (12px), Paper (4px): crisp rounded border when lit */
        uint32_t bd = accent_lit ? pal->accent : pal->border;
        float bw = accent_lit ? (pal->pill_dock ? 1.5f : 2.0f) : 1.0f;
        draw_themed_card(s, r, fill, bd, bw, pal);
        if (accent_lit && show_dot && pal->crimson_dot) {
            hui_fill_circle(s, (float)(r.x + r.w - 14), (float)(r.y + 14), 3.0f, pal->accent);
        }
    } else if (pal->reticle_focus) {
        /* Void: architectural 0px card + 4 optical viewfinder corner brackets when lit */
        draw_themed_card(s, r, fill, accent_lit ? pal->border_bright : pal->border, 1.0f, pal);
        if (accent_lit) {
            draw_reticle_brackets(s, r, 5, 10, 2, pal->accent);
        }
    } else {
        /* Leica: 0px hairline card + razor 2px crimson top bar + optional crimson dot */
        draw_themed_card(s, r, fill, accent_lit ? pal->border_bright : pal->border, 1.0f, pal);
        if (accent_lit) {
            hui_rect_t fil = {r.x, r.y, r.w, 2};
            hui_fill_rect(s, fil, pal->accent);
            if (show_dot && pal->crimson_dot) {
                hui_fill_circle(s, (float)(r.x + r.w - 14), (float)(r.y + 14), 3.0f, pal->accent);
            }
        }
    }
}

/* ---- Bottom Spatial Rail (5 Distinct Dock Treatments: Leica / Hasselblad / Apple / Void / Sony) ---- */

static void render_l1_thumb_bar(hui_surface_t *s, const hui_state_t *st, const hui_theme_colors_t *pal) {
    hui_rect_t dock = {0, HUI_DOCK_Y, HUI_WIDTH, HUI_DOCK_H};
    if (pal->bg_chrome != pal->bg_canvas) {
        hui_fill_rect(s, dock, pal->bg_chrome);
    }
    hui_hline(s, 0, HUI_DOCK_Y, HUI_WIDTH,
              pal->is_light ? pal->border : (pal->tile_inset > 0 ? pal->border_subtle : pal->border));

    static const char *const k_tab_labels[HUI_TAB_COUNT] = {
        "CONTROL", "CAPTURE", "FOCUS", "VIDEO", "SYSTEM"
    };

    for (int i = 0; i < HUI_TAB_COUNT; ++i) {
        hui_rect_t b = hui_layout_dock_tab(i);
        bool active = ((int)st->active_tab == i);

        if (pal->alpha_left_bar) {
            /* Sony Alpha Pro: crisp #222222 tab highlight + bold 3px #FF6611 top Sony tab bar + #FFFFFF label */
            if (active) {
                hui_rect_t tab_bg = {b.x + 2, b.y + 1, b.w - 4, b.h - 2};
                hui_fill_rect(s, tab_bg, pal->surface_focus);
                hui_rect_t top_bar = {b.x + 2, b.y, b.w - 4, 3};
                hui_fill_rect(s, top_bar, pal->accent);
            }
            hui_rect_t lbl = {b.x + 4, b.y + 3, b.w - 8, b.h - 4};
            hui_draw_text_aligned(s, HUI_FONT_LABEL, lbl, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  active ? pal->text_primary : pal->text_tertiary,
                                  k_tab_labels[i], 0);
        } else if (pal->pill_dock) {
            /* Apple: active tab floats inside a rounded capsule pill (#222, r=14, yellow text) */
            if (active) {
                hui_rect_t pill = {b.x + 6, b.y + 7, b.w - 12, 30};
                hui_draw_panel(s, pill, 14, pal->surface_focus, pal->border_bright, 1.0f);
                hui_draw_text_aligned(s, HUI_FONT_LABEL, pill, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                      pal->accent, k_tab_labels[i], 0);
            } else {
                hui_rect_t lbl = {b.x + 4, b.y + 2, b.w - 8, b.h - 2};
                hui_draw_text_aligned(s, HUI_FONT_LABEL, lbl, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                      pal->text_tertiary, k_tab_labels[i], 0);
            }
        } else if (pal->reticle_focus) {
            /* Void: active tab is a high-contrast inverted crisp white block with black text */
            if (active) {
                hui_rect_t blk = {b.x + 6, b.y + 7, b.w - 12, 30};
                hui_fill_rect(s, blk, pal->accent);
                hui_draw_text_aligned(s, HUI_FONT_LABEL, blk, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                      pal->bg_canvas, k_tab_labels[i], 0);
            } else {
                hui_rect_t lbl = {b.x + 4, b.y + 2, b.w - 8, b.h - 2};
                hui_draw_text_aligned(s, HUI_FONT_LABEL, lbl, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                      pal->text_tertiary, k_tab_labels[i], 0);
            }
        } else if (pal->crimson_dot) {
            /* Leica: razor 2px crimson top bar + subtle 2.5px Leica red dot under active label */
            if (active) {
                hui_rect_t fil = {b.x + 18, b.y, b.w - 36, 2};
                hui_fill_rect(s, fil, pal->accent);
                hui_fill_circle(s, (float)(b.x + b.w / 2), (float)(b.y + b.h - 6), 2.5f, pal->accent);
            }
            hui_rect_t lbl = {b.x + 4, b.y + 2, b.w - 8, active ? (b.h - 9) : (b.h - 2)};
            hui_draw_text_aligned(s, HUI_FONT_LABEL, lbl, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  active ? pal->text_primary : pal->text_tertiary,
                                  k_tab_labels[i], 0);
        } else {
            /* Hasselblad: warm studio amber text + crisp 2px bottom indicator bar */
            if (active) {
                hui_rect_t fil = {b.x + 18, b.y + b.h - 3, b.w - 36, 2};
                hui_fill_rect(s, fil, pal->accent);
            }
            hui_rect_t lbl = {b.x + 4, b.y + 1, b.w - 8, b.h - 4};
            hui_draw_text_aligned(s, HUI_FONT_LABEL, lbl, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  active ? pal->accent : pal->text_tertiary,
                                  k_tab_labels[i], 0);
        }
    }

    /* Right corner: clean Close X (no battery clutter on main menu) */
    hui_rect_t c = hui_layout_close_btn();
    hui_vline(s, c.x, c.y + 12, c.h - 24, pal->border);
    int cx = c.x + c.w / 2;
    int cy = c.y + c.h / 2;
    if (pal->pill_dock) {
        hui_fill_circle(s, (float)cx, (float)cy, 13.0f, pal->surface_focus);
        hui_draw_icon(s, HUI_ICON_CLOSE, cx, cy, 11, pal->text_primary);
    } else {
        hui_draw_icon(s, HUI_ICON_CLOSE, cx, cy + 1, 13, pal->text_second);
    }
}

/* ---- Inline Audio VU Meter ---- */

static void render_audio_meter_bars(hui_surface_t *s, int x, int y, int w, int lvl_l, int lvl_r,
                                    const hui_theme_colors_t *pal) {
    const char *ch[2] = {"L", "R"};
    int lvls[2] = { hui_clampi(lvl_l, 0, 100), hui_clampi(lvl_r, 0, 100) };
    int segs = 18;
    int bx = x + 18;
    int bw = w - 18;
    int gap = 2;
    int sw = (bw - gap * (segs - 1)) / segs;
    if (sw < 3) sw = 3;

    for (int row = 0; row < 2; ++row) {
        int ry = y + row * 16;
        hui_rect_t lr = {x, ry - 3, 14, 16};
        hui_draw_text_aligned(s, HUI_FONT_LABEL, lr, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              pal->text_tertiary, ch[row], 0);
        int lit_segs = (lvls[row] * segs + 50) / 100;
        for (int i = 0; i < segs; ++i) {
            hui_rect_t seg = {bx + i * (sw + gap), ry, sw, 9};
            uint32_t col = pal->surface_well;
            if (i < lit_segs) {
                if (i >= 15) col = pal->red;
                else if (i >= 12) col = pal->amber;
                else col = pal->green;
            }
            hui_fill_rect(s, seg, col);
        }
    }
}

/* ---- L1 Giant Matte Tile Renderer (56px Hero Numerals, Borderless Calm) ---- */

static void format_tile_context_hint(const hui_state_t *st, hui_setting_id_t id, char *out, int cap) {
    out[0] = '\0';
    switch (id) {
    case HUI_SET_SHUTTER:
        if (st->cam.shoot_mode == HUI_MODE_MOVIE) hui_str_copy(out, cap, "180° GUIDE");
        else hui_setting_format_index(HUI_SET_SHUTTER_TYPE, st->cam.shutter_type_idx, out, cap);
        break;
    case HUI_SET_ISO: {
        int lo = 4, hi = 11;
        hui_iso_dual_gain_indices(st, &lo, &hi);
        if (st->cam.iso_idx == lo) {
            hui_str_copy(out, cap, "BASE LO");
        } else if (st->cam.iso_idx == hi) {
            hui_str_copy(out, cap, "BASE HI");
        } else if (st->cam.iso_idx == 0) {
            char ms[16];
            hui_setting_format_index(HUI_SET_AUTO_ISO_MIN_SS, st->cam.auto_iso_min_ss_idx, ms, (int)sizeof(ms));
            hui_str_copy(out, cap, "MIN ");
            hui_str_cat(out, cap, ms);
        }
        break;
    }
    case HUI_SET_AF_MODE:
        if (st->cam.subject_rec_idx == 0) hui_str_copy(out, cap, "AUTO+ AF");
        else if (st->cam.subject_rec_idx != 8) hui_setting_format_index(HUI_SET_SUBJECT_REC, st->cam.subject_rec_idx, out, cap);
        break;
    case HUI_SET_DRIVE_MODE:
        if (st->cam.precapture_on) {
            char bs[12];
            hui_setting_format_index(HUI_SET_PRECAPTURE_BUF, st->cam.precapture_buf_idx, bs, (int)sizeof(bs));
            hui_str_copy(out, cap, "PRE-CAP ");
            hui_str_cat(out, cap, bs);
        }
        break;
    case HUI_SET_WHITE_BALANCE:
        if (st->cam.wb_shift_ab != 0 || st->cam.wb_shift_gm != 0) hui_format_wb_shift(st, out, cap);
        break;
    default:
        break;
    }
}

static void render_tile(hui_surface_t *s, const hui_state_t *st, hui_tab_t tab,
                        int tile_idx, const hui_theme_colors_t *pal) {
    hui_rect_t r = hui_layout_tile(tab, tile_idx);
    hui_setting_id_t id = hui_tab_tile_setting_ex(st, tab, tile_idx);

    bool focused = (st->focused_tile == tile_idx);
    bool pressed = (st->pressed_tile == tile_idx);
    bool pending = hui_setting_is_pending(st, id);
    int col = tile_idx % 3;
    int row = tile_idx / 3;

    uint32_t bg = pressed ? pal->surface_press :
                  focused ? pal->surface_focus : pal->surface;

    /* Visual card bounds (strictly inside hit-test rect r so clipped partial renders are bit-exact!) */
    int ins = pal->tile_inset;
    hui_rect_t c = {r.x + ins, r.y + ins, r.w - ins * 2, r.h - ins * 2};

    if (pal->alpha_left_bar) {
        /* Sony Alpha Pro: #111111 recessed Fn-grid tiles (inset=3, 1px #222222 border);
         * focused tile gets #222222 lift + crisp 1px #FF6611 outline + bold 4px vertical #FF6611 left bar */
        uint32_t bd = (focused || pressed) ? pal->accent : pal->border;
        hui_draw_panel(s, c, pal->card_radius, bg, bd, 1.0f);
        if (focused || pressed) {
            hui_rect_t lbar = {c.x, c.y, 4, c.h};
            hui_fill_rect(s, lbar, pal->accent);
        }
    } else if (ins > 0) {
        /* Studio (6px), Lumen (12px), Paper & Void Paper (4px): floating cards with clean gaps */
        uint32_t bd = (focused || pressed)
            ? ((pal->is_light || pal->crimson_dot) ? pal->text_primary : pal->accent)
            : pal->border;
        float bw = (focused || pressed) ? (pal->pill_dock ? 1.5f : 2.0f) : 1.0f;
        hui_draw_panel(s, c, pal->card_radius, bg, bd, bw);
        if ((focused || pressed) && pal->crimson_dot) {
            hui_fill_circle(s, (float)(c.x + c.w - 14), (float)(c.y + 18), 3.5f, pal->accent);
        }
    } else {
        /* Leica & Void: full-bleed 0px architectural hairline grid */
        if (bg != pal->bg_canvas) {
            hui_fill_rect(s, r, bg);
        }
        if (col < 2) hui_vline(s, r.x + r.w - 1, r.y, r.h, pal->border);
        if (row == 0) hui_hline(s, r.x, r.y + r.h - 1, r.w, pal->border);
        if (focused || pressed) {
            if (pal->reticle_focus) {
                /* Void: 4 optical viewfinder corner brackets (12px white L-ticks, 2px thick) */
                hui_rect_t cell = {r.x, r.y, r.w - (col < 2 ? 1 : 0), r.h - (row == 0 ? 1 : 0)};
                draw_reticle_brackets(s, cell, 7, 12, 2, pal->accent);
            } else {
                /* Leica: razor 2px Signal Crimson top bar + minimalist 3px red dot at top-right */
                hui_rect_t fil = {r.x, r.y, r.w - (col < 2 ? 1 : 0), 2};
                hui_fill_rect(s, fil, pal->accent);
                if (pal->crimson_dot) {
                    hui_fill_circle(s, (float)(r.x + r.w - (col < 2 ? 18 : 17)), (float)(r.y + 28),
                                    3.0f, pal->accent);
                }
            }
        }
    }

    if (pending) {
        /* Crisp latency-aware pending-sync indicator while WebSocket ACK is in flight */
        hui_rect_t pbar = {c.x + 2, c.y + 1, c.w - 4, 2};
        hui_fill_rect(s, pbar, pal->amber);
        if ((st->remote_anim_tick & 2u) == 0u) {
            hui_fill_circle(s, (float)(c.x + c.w - 14), (float)(c.y + 14), 3.0f, pal->amber);
        }
    }

    const char *title = hui_setting_title(id);
    if (tab == HUI_TAB_CONTROL && id == HUI_SET_AF_MODE) title = "FOCUS";
    if (tab == HUI_TAB_CONTROL && id == HUI_SET_EV_COMP) title = "EXPOSURE";
    if (tab == HUI_TAB_CONTROL && id == HUI_SET_WHITE_BALANCE) title = "WHITE BAL";

    hui_align_h_t align = pal->center_tiles ? HUI_ALIGN_CENTER : HUI_ALIGN_LEFT;
    hui_rect_t title_r = pal->center_tiles
        ? (hui_rect_t){c.x + 12, c.y + 16, c.w - 24, 22}
        : (hui_rect_t){c.x + 18, c.y + 18, c.w - 36, 22};
    uint32_t title_col = focused
        ? (pal->pill_dock ? pal->accent : pal->text_primary)
        : pal->text_second;
    hui_draw_text_aligned(s, HUI_FONT_LABEL, title_r, align, HUI_VALIGN_MIDDLE,
                          title_col, title, 0);

    char val_s[40];
    if (id == HUI_SET_EV_COMP) {
        hui_setting_format_index(HUI_SET_EV_COMP, st->cam.ev_idx, val_s, (int)sizeof(val_s));
    } else {
        hui_setting_format_value(st, id, val_s, (int)sizeof(val_s));
    }

    bool has_micro = (id == HUI_SET_EV_COMP ||
                      id == HUI_SET_TRACKING_SENS ||
                      id == HUI_SET_BRIGHTNESS ||
                      id == HUI_SET_AUDIO_GAIN);

    int val_y = has_micro ? (c.y + (ins > 0 ? 44 : 52)) : (c.y + (c.h - 56) / 2 + 2);
    hui_rect_t val_r = pal->center_tiles
        ? (hui_rect_t){c.x + 10, val_y, c.w - 20, 56}
        : (hui_rect_t){c.x + 16, val_y, c.w - 28, 56};
    uint32_t val_col = pal->text_primary;
    int val_trk = (hui_text_width(HUI_FONT_VALUE_LG, val_s, 0) > val_r.w &&
                   hui_text_width(HUI_FONT_VALUE_LG, val_s, -2) <= val_r.w) ? -2 : 0;
    hui_draw_text_fit(s, HUI_FONT_VALUE_LG, HUI_FONT_VALUE_MD,
                      val_r, align, HUI_VALIGN_MIDDLE,
                      val_col, val_s, val_trk);

    int pad_x = pal->alpha_left_bar ? 16 : (ins > 0 ? 14 : 18);
    if (id == HUI_SET_EV_COMP) {
        hui_rect_t fr = {c.x + pad_x, c.y + c.h - 50, c.w - pad_x * 2, 20};
        hui_draw_vernier_fader(s, fr, setting_norm01(st, HUI_SET_EV_COMP), true, 11,
                               focused || (st->cam.ev_idx != 15), pal);
        hui_rect_t l0 = {fr.x, fr.y + 22, 30, 16};
        hui_rect_t l1 = {fr.x + fr.w / 2 - 15, fr.y + 22, 30, 16};
        hui_rect_t l2 = {fr.x + fr.w - 30, fr.y + 22, 30, 16};
        hui_draw_text_aligned(s, HUI_FONT_LABEL, l0, HUI_ALIGN_LEFT,   HUI_VALIGN_MIDDLE, pal->text_tertiary, "-5", 0);
        hui_draw_text_aligned(s, HUI_FONT_LABEL, l1, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE, pal->text_second,   "0",  0);
        hui_draw_text_aligned(s, HUI_FONT_LABEL, l2, HUI_ALIGN_RIGHT,  HUI_VALIGN_MIDDLE, pal->text_tertiary, "+5", 0);
    } else if (id == HUI_SET_AUDIO_GAIN) {
        render_audio_meter_bars(s, c.x + pad_x, c.y + c.h - 46, c.w - pad_x * 2,
                                st->cam.audio_level_l, st->cam.audio_level_r, pal);
    } else if (id == HUI_SET_TRACKING_SENS) {
        hui_rect_t fr = {c.x + pad_x, c.y + c.h - 42, c.w - pad_x * 2, 20};
        hui_draw_vernier_fader(s, fr, setting_norm01(st, HUI_SET_TRACKING_SENS), false, 5, true, pal);
    } else if (id == HUI_SET_BRIGHTNESS) {
        hui_rect_t fr = {c.x + pad_x, c.y + c.h - 38, c.w - pad_x * 2, 20};
        hui_draw_vernier_fader(s, fr, setting_norm01(st, HUI_SET_BRIGHTNESS), true, 5, true, pal);
    } else {
        char hint[32];
        format_tile_context_hint(st, id, hint, (int)sizeof(hint));
        if (hint[0] != '\0') {
            uint32_t hcol = pal->text_tertiary;
            if (id == HUI_SET_ISO) {
                int lo = 4, hi = 11;
                hui_iso_dual_gain_indices(st, &lo, &hi);
                if (st->cam.iso_idx == lo || st->cam.iso_idx == hi) {
                    hcol = pal->teal;
                }
            }
            hui_rect_t hr = {c.x + pad_x, c.y + c.h - 32, c.w - pad_x * 2, 20};
            hui_draw_text_aligned(s, HUI_FONT_LABEL, hr, align, HUI_VALIGN_MIDDLE,
                                  hcol, hint, 0);
        }
    }
}

/* ---- System Tab Bottom Return-to-Stock Action Strip (64px) ---- */

static void render_system_action_strip(hui_surface_t *s, const hui_state_t *st,
                                       const hui_theme_colors_t *pal) {
    hui_rect_t strip = hui_layout_system_exit_btn();
    bool focused = (st->focused_tile == 6);
    uint32_t bg = focused ? pal->surface_focus : pal->surface;

    if (pal->alpha_left_bar) {
        int ins = pal->tile_inset;
        hui_rect_t c = {strip.x + ins, strip.y + 4, strip.w - ins * 2, strip.h - 8};
        hui_draw_panel(s, c, pal->card_radius, bg, focused ? pal->accent : pal->border, 1.0f);
        if (focused) {
            hui_rect_t lbar = {c.x, c.y, 4, c.h};
            hui_fill_rect(s, lbar, pal->accent);
        }
        hui_draw_text_aligned(s, HUI_FONT_BODY, c, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                              focused ? pal->text_primary : pal->text_second,
                              "RETURN TO STOCK SONY UI", 0);
    } else if (pal->tile_inset > 0) {
        int ins = pal->tile_inset;
        hui_rect_t c = {strip.x + ins, strip.y + 4, strip.w - ins * 2, strip.h - 8};
        uint32_t bd = focused ? (pal->is_light ? pal->text_primary : pal->accent) : pal->border;
        hui_draw_panel(s, c, pal->card_radius, bg, bd,
                       focused ? (pal->pill_dock ? 1.5f : 2.0f) : 1.0f);
        if (focused && pal->crimson_dot) {
            hui_fill_circle(s, (float)(c.x + c.w - 16), (float)(c.y + c.h / 2), 3.5f, pal->accent);
        }
        hui_draw_text_aligned(s, HUI_FONT_BODY, c, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                              focused ? (pal->pill_dock ? pal->accent : pal->text_primary) : pal->text_second,
                              "RETURN TO STOCK SONY UI", 0);
    } else {
        if (bg != pal->bg_canvas) {
            hui_fill_rect(s, strip, bg);
        }
        hui_hline(s, strip.x, strip.y, strip.w, focused ? pal->accent : pal->border);
        if (focused) {
            if (pal->reticle_focus) {
                draw_reticle_brackets(s, strip, 7, 10, 2, pal->accent);
            } else {
                hui_rect_t fil = {strip.x, strip.y, strip.w, 2};
                hui_fill_rect(s, fil, pal->accent);
                if (pal->crimson_dot) {
                    hui_fill_circle(s, (float)(strip.x + strip.w - 18), (float)(strip.y + strip.h / 2), 3.0f, pal->accent);
                }
            }
        }
        hui_draw_text_aligned(s, HUI_FONT_BODY, strip, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                              focused ? pal->text_primary : pal->text_second, "RETURN TO STOCK SONY UI", 0);
    }
}

/* ---- Minimal Unboxed 48px Swiss Sheet Header (Pure Void + Hairline + Unboxed Controls) ---- */

static void render_modal_header(hui_surface_t *s, const hui_theme_colors_t *pal,
                                const char *back_label,
                                const char *title,
                                const char *aux_label) {
    hui_rect_t hdr = {0, 0, HUI_WIDTH, HUI_MODAL_HDR_H};
    if (pal->bg_chrome != pal->bg_canvas) {
        hui_fill_rect(s, hdr, pal->bg_chrome);
    }
    hui_hline(s, 0, HUI_MODAL_HDR_H - 1, HUI_WIDTH, pal->border);

    hui_rect_t back_hit = hui_layout_picker_back_btn();
    hui_draw_icon(s, HUI_ICON_BACK, back_hit.x + 20, HUI_MODAL_HDR_H / 2, 12, pal->text_second);
    hui_rect_t back_lbl = {back_hit.x + 32, 0, back_hit.w - 36, HUI_MODAL_HDR_H};
    hui_draw_text_fit(s, HUI_FONT_LABEL, HUI_FONT_LABEL, back_lbl,
                      HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                      pal->text_second, back_label, 0);

    bool has_aux = (aux_label && aux_label[0] != '\0');
    int tx0 = back_hit.w + 4;
    int tx1 = has_aux ? 452 : 568;
    hui_rect_t tr = {tx0, 0, tx1 - tx0, HUI_MODAL_HDR_H};
    hui_draw_text_fit(s, HUI_FONT_BODY, HUI_FONT_LABEL, tr, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                      pal->text_primary, title, 0);

    if (has_aux) {
        hui_rect_t aux_hit = hui_layout_picker_more_btn();
        hui_draw_text_fit(s, HUI_FONT_LABEL, HUI_FONT_LABEL, aux_hit, HUI_ALIGN_RIGHT, HUI_VALIGN_MIDDLE,
                          pal->text_second, aux_label, 0);
    }

    /* Unboxed quiet top-right Close X -> Live View */
    hui_rect_t close_hit = hui_layout_picker_done_btn();
    hui_draw_icon(s, HUI_ICON_CLOSE, close_hit.x + close_hit.w / 2 + 4, HUI_MODAL_HDR_H / 2, 14, pal->text_second);
}

/* ---- Hasselblad 2x2 Giant Category Hub Modal ---- */

static void render_hub_modal(hui_surface_t *s, const hui_state_t *st, const hui_theme_colors_t *pal) {
    render_modal_header(s, pal, hui_tab_name(st->active_tab), "SECTIONS", NULL);

    static const hui_tab_t k_hub_tabs[4] = {
        HUI_TAB_CAPTURE, HUI_TAB_FOCUS, HUI_TAB_VIDEO, HUI_TAB_SYSTEM
    };
    static const hui_icon_id_t k_hub_icons[4] = {
        HUI_ICON_CAPTURE, HUI_ICON_FOCUS, HUI_ICON_VIDEO, HUI_ICON_SYSTEM
    };

    for (int i = 0; i < 4; ++i) {
        hui_rect_t r = hui_layout_hub_card(i);
        bool focused = (st->hub_focus == i);
        bool active  = (st->active_tab == k_hub_tabs[i]);

        draw_card_box_state(s, r, (focused || active) ? pal->surface_focus : pal->surface,
                            focused || active, false, pal);

        hui_draw_icon(s, k_hub_icons[i], r.x + 34, r.y + 38, 26,
                      (focused || active) ? pal->accent : pal->text_second);

        hui_rect_t title_r = {r.x + 62, r.y + 20, r.w - 92, 36};
        hui_draw_text_aligned(s, HUI_FONT_VALUE_MD, title_r, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              pal->text_primary, hui_tab_name(k_hub_tabs[i]), 0);

        hui_rect_t chev = {r.x + r.w - 34, r.y + 20, 22, 36};
        hui_draw_text_aligned(s, HUI_FONT_VALUE_MD, chev, HUI_ALIGN_RIGHT, HUI_VALIGN_MIDDLE,
                              (focused || active) ? pal->accent : pal->text_tertiary, "›", 0);

        /* Live 2-item summary inside each giant card */
        char line1[48], line2[48], tmp[24];
        line1[0] = '\0'; line2[0] = '\0';
        if (i == 0) {
            hui_setting_format_value(st, HUI_SET_DRIVE_MODE, line1, (int)sizeof(line1));
            hui_str_cat(line1, (int)sizeof(line1), " · ");
            hui_setting_format_value(st, HUI_SET_FILE_FORMAT, tmp, (int)sizeof(tmp));
            hui_str_cat(line1, (int)sizeof(line1), tmp);
            hui_str_copy(line2, (int)sizeof(line2), st->cam.precapture_on ? "Pre-Capture ON" : "Drive · Shutter · Color");
        } else if (i == 1) {
            hui_setting_format_value(st, HUI_SET_AF_MODE, line1, (int)sizeof(line1));
            hui_str_cat(line1, (int)sizeof(line1), " · ");
            hui_setting_format_value(st, HUI_SET_SUBJECT_REC, tmp, (int)sizeof(tmp));
            hui_str_cat(line1, (int)sizeof(line1), tmp);
            hui_setting_format_value(st, HUI_SET_FOCUS_AREA, line2, (int)sizeof(line2));
        } else if (i == 2) {
            hui_setting_format_value(st, HUI_SET_VIDEO_RES, line1, (int)sizeof(line1));
            hui_str_cat(line1, (int)sizeof(line1), " · ");
            hui_setting_format_value(st, HUI_SET_VIDEO_FPS, tmp, (int)sizeof(tmp));
            hui_str_cat(line1, (int)sizeof(line1), tmp);
            hui_setting_format_value(st, HUI_SET_PICTURE_PROFILE, line2, (int)sizeof(line2));
        } else {
            hui_str_copy(line1, (int)sizeof(line1), "LCD ");
            hui_setting_format_index(HUI_SET_BRIGHTNESS, st->cam.brightness_idx, tmp, (int)sizeof(tmp));
            hui_str_cat(line1, (int)sizeof(line1), tmp);
            hui_str_cat(line1, (int)sizeof(line1), " · ");
            hui_int_to_str(st->cam.battery_pct, tmp, (int)sizeof(tmp));
            hui_str_cat(line1, (int)sizeof(line1), tmp);
            hui_str_cat(line1, (int)sizeof(line1), "%");
            hui_str_copy(line2, (int)sizeof(line2), "Display · Storage · Stock UI");
        }

        hui_rect_t s1 = {r.x + 20, r.y + 92, r.w - 40, 32};
        hui_draw_text_fit(s, HUI_FONT_BODY, HUI_FONT_LABEL, s1, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_primary, line1, 0);
        hui_rect_t s2 = {r.x + 20, r.y + 132, r.w - 40, 26};
        hui_draw_text_aligned(s, HUI_FONT_LABEL, s2, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              pal->text_second, line2, 0);
    }
}

/* ---- Inline Sub-Controls Bar (86px = 8.1mm Tall Cards) ---- */

static void render_inline_ctrls(hui_surface_t *s, const hui_state_t *st,
                                hui_setting_id_t parent_id, const hui_theme_colors_t *pal) {
    hui_inline_ctrl_t ctrls[HUI_MAX_INLINE];
    int cnt = hui_setting_get_inline_ctrls(parent_id, ctrls, HUI_MAX_INLINE);
    if (cnt <= 0) return;

    for (int i = 0; i < cnt; ++i) {
        hui_rect_t cr = hui_layout_picker_inline_btn(i, cnt);
        hui_setting_id_t sid = ctrls[i].setting_id;
        bool is_tog = hui_setting_is_toggle(sid);
        int val = hui_setting_get(st, sid);
        bool lit = (is_tog && val != 0) ||
                   (sid == HUI_SET_PRECAPTURE_BUF && st->cam.precapture_on) ||
                   (sid == HUI_SET_C5_SPEED_BOOST && val != 0);

        draw_card_box_state(s, cr, lit ? pal->surface_focus : pal->surface, lit, false, pal);

        hui_rect_t lr = {cr.x + 14, cr.y + 12, cr.w - 28, 20};
        hui_draw_text_fit(s, HUI_FONT_LABEL, HUI_FONT_LABEL, lr, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_second, ctrls[i].label, 0);

        if (is_tog) {
            hui_draw_toggle_pill_pal(s, cr.x + cr.w - 100, cr.y + 40, val != 0, pal);
            hui_rect_t vr = {cr.x + 14, cr.y + 40, cr.w - 118, 34};
            hui_draw_text_fit(s, HUI_FONT_VALUE_MD, HUI_FONT_BODY, vr, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              val ? pal->text_primary : pal->text_second,
                              val ? "On" : "Off", 0);
        } else {
            char vs[32];
            hui_setting_format_index(sid, val, vs, (int)sizeof(vs));
            hui_rect_t vr = {cr.x + 14, cr.y + 40, cr.w - 44, 34};
            hui_draw_text_fit(s, HUI_FONT_VALUE_MD, HUI_FONT_BODY, vr, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              pal->text_primary, vs, 0);
            hui_rect_t ar = {cr.x + cr.w - 28, cr.y + 40, 18, 34};
            hui_draw_text_aligned(s, HUI_FONT_BODY, ar, HUI_ALIGN_RIGHT, HUI_VALIGN_MIDDLE,
                                  pal->accent, "›", 0);
        }
    }
}

/* ---- Precision Touch Vernier Scale Track ---- */

static void render_scale_ruler(hui_surface_t *s, const hui_state_t *st,
                               hui_setting_id_t scale_id, hui_rect_t track,
                               bool show_spectral, const hui_theme_colors_t *pal) {
    draw_themed_card(s, track, pal->surface, pal->border, 1.0f, pal);
    if (show_spectral) {
        int ins = pal->card_radius > 1 ? pal->card_radius : 1;
        hui_draw_spectral_filament_pal(s, track.x + ins, track.y, track.w - ins * 2, 2, 0xFFu, pal);
    }

    int count = hui_setting_count(scale_id);
    int min_i = 0, max_i = count - 1;
    if (scale_id == HUI_SET_APERTURE &&
        st->cam.lens_f_min_idx >= 0 && st->cam.lens_f_max_idx < count &&
        st->cam.lens_f_min_idx <= st->cam.lens_f_max_idx) {
        min_i = st->cam.lens_f_min_idx;
        max_i = st->cam.lens_f_max_idx;
    }
    int cur_val = hui_setting_get(st, scale_id);
    int step_px = hui_layout_scale_step_px(scale_id);
    int center_x = track.x + track.w / 2;
    int sub_px = st->dragging_scale ? st->drag_px_accum : 0;

    hui_rect_t clip_r = {track.x + 6, track.y + 4, track.w - 12, track.h - 8};
    hui_set_clip(s, clip_r);

    int base_y = track.y + track.h - (track.h < 126 ? 38 : 46);
    hui_hline(s, track.x + 10, base_y, track.w - 20, pal->border_bright);

    int iso_lo = 4, iso_hi = 11;
    if (scale_id == HUI_SET_ISO) {
        hui_iso_dual_gain_indices(st, &iso_lo, &iso_hi);
        /* Dim the baseline between LOW and HIGH gain so intermediate values read as secondary */
        int lx = center_x + (iso_lo - cur_val) * step_px + sub_px;
        int hx = center_x + (iso_hi - cur_val) * step_px + sub_px;
        int bx0 = lx > (track.x + 10) ? lx : (track.x + 10);
        int bx1 = hx < (track.x + track.w - 10) ? hx : (track.x + track.w - 10);
        if (bx1 > bx0) {
            hui_hline(s, bx0, base_y, bx1 - bx0, pal->border);
        }
    }

    int min_lbl_gap = 72;
    int last_lbl_x = -9999;

    for (int i = min_i; i <= max_i; ++i) {
        int tx = center_x + (i - cur_val) * step_px + sub_px;
        if (tx < track.x - 44 || tx > track.x + track.w + 44) continue;

        bool is_cur = (i == cur_val);
        bool is_iso_lo = (scale_id == HUI_SET_ISO && i == iso_lo);
        bool is_iso_hi = (scale_id == HUI_SET_ISO && i == iso_hi);
        bool is_base_iso = is_iso_lo || is_iso_hi;
        bool is_mid_gain = (scale_id == HUI_SET_ISO && i > iso_lo && i < iso_hi);
        bool is_major = (hui_setting_is_major_tick(scale_id, i) && !is_mid_gain) ||
                        (i == min_i) || (i == max_i) || is_base_iso;

        /* Apple Pro Camera: dense subtle half-step ticks between detents */
        if (pal->caret_ruler && i < max_i && step_px >= 24 && !is_mid_gain) {
            int hx = tx + step_px / 2;
            if (hx > track.x + 8 && hx < track.x + track.w - 8) {
                hui_rect_t htk = {hx, base_y - 10, 1, 10};
                hui_fill_rect(s, htk, pal->border_bright);
            }
        }

        int full_th = (track.h < 126) ? 36 : 48;
        int maj_th  = (track.h < 126) ? 30 : 40;
        int th = is_base_iso ? full_th :
                 is_mid_gain ? 10 :
                 is_major ? maj_th : 18;
        int ty = base_y - th;
        uint32_t col = is_cur ? pal->accent :
                       is_base_iso ? pal->teal :
                       is_mid_gain ? pal->border :
                       is_major ? pal->text_second : pal->border_bright;
        int tw = is_base_iso ? 3 : ((is_cur || is_major) ? 2 : 1);

        hui_rect_t tick = {tx - tw / 2, ty, tw, th};
        hui_fill_rect(s, tick, col);

        /* Dual-Gain jewel dot + engraved LO/HI label cleanly above the needle band (zero collision!) */
        if (is_base_iso && tx >= track.x + 28 && tx <= track.x + track.w - 28) {
            if (!is_cur) {
                hui_fill_circle(s, (float)tx, (float)(ty - 2), 2.5f, pal->teal);
            }
            hui_rect_t br = {tx - 24, track.y + 4, 48, 16};
            hui_draw_text_aligned(s, HUI_FONT_LABEL, br, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  is_cur ? pal->accent : pal->teal, is_iso_lo ? "LO" : "HI", 0);
        }

        /* In Void mode, active value renders as an inverted black-on-white badge below, so avoid colliding neighbor labels */
        bool skip_for_void_badge = false;
        if (pal->reticle_focus) {
            int dist_c = tx - (center_x + sub_px);
            if (dist_c < 0) dist_c = -dist_c;
            if (dist_c < 52) skip_for_void_badge = true;
        }

        if (!skip_for_void_badge && (is_major || is_base_iso) &&
            tx >= track.x + 36 && tx <= track.x + track.w - 36 &&
            (tx - last_lbl_x >= min_lbl_gap || is_cur || is_base_iso)) {
            char lbl[16];
            hui_setting_format_index(scale_id, i, lbl, (int)sizeof(lbl));
            hui_rect_t lr = {tx - 44, base_y + (track.h < 126 ? 6 : 10), 88, 28};
            hui_draw_text_fit(s, HUI_FONT_BODY, HUI_FONT_LABEL, lr, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                              is_cur ? pal->accent : (is_base_iso ? pal->teal : pal->text_second),
                              lbl, 0);
            last_lbl_x = tx;
        }
    }

    /* Void optical detent: active value label inside inverted crisp black-on-white badge */
    if (pal->reticle_focus) {
        char cur_lbl[16];
        hui_setting_format_index(scale_id, cur_val, cur_lbl, (int)sizeof(cur_lbl));
        int tw_lbl = hui_text_width(HUI_FONT_BODY, cur_lbl, 0);
        int bw = tw_lbl + 20;
        if (bw < 52) bw = 52;
        if (bw > 96) bw = 96;
        int bx = center_x + sub_px - bw / 2;
        hui_rect_t badge = {bx, base_y + 11, bw, 26};
        hui_fill_rect(s, badge, pal->accent);
        hui_draw_text_fit(s, HUI_FONT_BODY, HUI_FONT_LABEL, badge, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          pal->bg_canvas, cur_lbl, 0);
    }

    hui_reset_clip(s);

    int iso_needle_off = (scale_id == HUI_SET_ISO) ? 20 : 0;
    if (pal->caret_ruler) {
        /* Apple Pro Camera: downward yellow caret (▾) at top-center + sleek yellow center needle */
        int top_y = track.y + 5 + iso_needle_off;
        for (int row = 0; row < 8; ++row) {
            int half = 7 - row;
            hui_rect_t tri = {center_x - half, top_y + row, half * 2 + 1, 1};
            hui_fill_rect(s, tri, pal->accent);
        }
        int needle_top = top_y + 11;
        hui_rect_t needle = {center_x - 1, needle_top, 2, (base_y - needle_top) + 4};
        hui_fill_rect(s, needle, pal->accent);
    } else if (pal->crimson_dot) {
        /* Leica: razor 2px crimson center needle + sharp crimson crown */
        int needle_top = track.y + 10 + iso_needle_off;
        hui_rect_t needle = {center_x - 1, needle_top, 2, (base_y - needle_top) + 4};
        hui_fill_rect(s, needle, pal->accent);
        hui_fill_circle(s, (float)center_x, (float)(needle_top - 2), 3.0f, pal->accent);
    } else if (pal->reticle_focus) {
        /* Void: crisp monochrome optical reticle needle (clears ISO LOW/HIGH top rail) */
        int needle_top = track.y + 12 + iso_needle_off;
        hui_rect_t needle = {center_x - 1, needle_top, 2, (base_y - needle_top) + 4};
        hui_fill_rect(s, needle, pal->accent);
        hui_rect_t cap = {center_x - 5, needle_top - 6, 10, 2};
        hui_fill_rect(s, cap, pal->accent);
    } else if (pal->alpha_left_bar) {
        /* Sony Alpha Pro: crisp 3px vertical #FF6611 α center indicator + machined top cap */
        int needle_top = track.y + 8 + iso_needle_off;
        hui_rect_t cap = {center_x - 4, needle_top - 4, 9, 4};
        hui_fill_rect(s, cap, pal->accent);
        hui_rect_t needle = {center_x - 1, needle_top, 3, (base_y - needle_top) + 4};
        hui_fill_rect(s, needle, pal->accent);
    } else {
        int needle_top = track.y + 14 + iso_needle_off;
        hui_rect_t needle = {center_x - 1, needle_top, 3, (base_y - needle_top) + 4};
        hui_fill_rect(s, needle, pal->accent);
        for (int row = 0; row < 10; ++row) {
            int half = 9 - row;
            if (half < 1) half = 1;
            hui_rect_t tri = {center_x - half, needle_top - 10 + row, half * 2 + 1, 1};
            hui_fill_rect(s, tri, pal->accent);
        }
    }
}

/* ---- Split 2-View White Balance (TEMP View | Giant 384x384 TINT View) ---- */

static void render_picker_wb(hui_surface_t *s, const hui_state_t *st, const hui_theme_colors_t *pal) {
    char shift_s[24];
    hui_format_wb_shift(st, shift_s, (int)sizeof(shift_s));
    bool shifted = (st->cam.wb_shift_ab != 0 || st->cam.wb_shift_gm != 0);

    if (st->wb_tint_view) {
        render_modal_header(s, pal, "TEMP", "WB TINT PAD", NULL);

        /* Left: GIANT 384x384px (40.6 x 36.1 mm) interactive 2D A-B / G-M pad */
        hui_rect_t pad = hui_layout_wb_tint_pad();
        draw_themed_card(s, pad, pal->surface_well, pal->border_bright, 1.0f, pal);
        {
            int ins = pal->card_radius > 1 ? pal->card_radius : 1;
            hui_draw_spectral_filament_pal(s, pad.x + ins, pad.y, pad.w - ins * 2, 3, 0xFFu, pal);
        }

        if (!pal->is_night_red) {
            int hw = pad.w / 2, hh = pad.h / 2;
            hui_rect_t q_tl = {pad.x + 1,  pad.y + 3,  hw - 1, hh - 3};
            hui_rect_t q_tr = {pad.x + hw, pad.y + 3,  hw - 1, hh - 3};
            hui_rect_t q_bl = {pad.x + 1,  pad.y + hh, hw - 1, hh - 1};
            hui_rect_t q_br = {pad.x + hw, pad.y + hh, hw - 1, hh - 1};
            if (pal->is_light) {
                hui_fill_rect(s, q_tl, 0xFFDDEEEEu);
                hui_fill_rect(s, q_tr, 0xFFEEEEDDu);
                hui_fill_rect(s, q_bl, 0xFFDDEEFFu);
                hui_fill_rect(s, q_br, 0xFFEEDDDDu);
            } else {
                hui_fill_rect(s, q_tl, 0xFF112222u);
                hui_fill_rect(s, q_tr, 0xFF222211u);
                hui_fill_rect(s, q_bl, 0xFF111122u);
                hui_fill_rect(s, q_br, 0xFF221111u);
            }
        }

        for (int i = 1; i < 4; ++i) {
            int gx = pad.x + (pad.w * i) / 4;
            int gy = pad.y + (pad.h * i) / 4;
            uint32_t gc = (i == 2) ? pal->border_bright : pal->border;
            hui_vline(s, gx, pad.y + 3, pad.h - 6, gc);
            hui_hline(s, pad.x + 3, gy, pad.w - 6, gc);
        }

        hui_rect_t lg = {pad.x + pad.w / 2 - 20, pad.y + 8, 40, 26};
        hui_rect_t lm = {pad.x + pad.w / 2 - 20, pad.y + pad.h - 34, 40, 26};
        hui_rect_t lb = {pad.x + 10, pad.y + pad.h / 2 - 13, 28, 26};
        hui_rect_t la = {pad.x + pad.w - 38, pad.y + pad.h / 2 - 13, 28, 26};
        hui_draw_text_aligned(s, HUI_FONT_BODY, lg, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE, pal->green, "G", 0);
        hui_draw_text_aligned(s, HUI_FONT_BODY, lm, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE, pal->red,   "M", 0);
        hui_draw_text_aligned(s, HUI_FONT_BODY, lb, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE, pal->teal,  "B", 0);
        hui_draw_text_aligned(s, HUI_FONT_BODY, la, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE, pal->amber, "A", 0);

        int dot_xi = pad.x + pad.w / 2 + (st->cam.wb_shift_ab * (pad.w * 44)) / (14 * 100);
        int dot_yi = pad.y + pad.h / 2 - (st->cam.wb_shift_gm * (pad.h * 44)) / (14 * 100);
        hui_hline(s, pad.x + 3, dot_yi, pad.w - 6, (pal->accent & 0x00FFFFFFu) | 0x77000000u);
        hui_vline(s, dot_xi, pad.y + 3, pad.h - 6, (pal->accent & 0x00FFFFFFu) | 0x77000000u);
        hui_fill_circle(s, (float)dot_xi, (float)dot_yi, 11.0f, pal->accent);
        hui_fill_circle(s, (float)dot_xi, (float)dot_yi, 4.0f, theme_accent_ink(pal));

        /* Right column: Giant 220px-wide readout + RESET + AWB PRIO + KELVIN */
        hui_rect_t read_c = {408, 84, 220, 84};
        draw_themed_card(s, read_c, pal->surface, pal->border, 1.0f, pal);
        hui_rect_t rl = {read_c.x + 14, read_c.y + 12, read_c.w - 28, 20};
        hui_draw_text_aligned(s, HUI_FONT_LABEL, rl, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              pal->text_second, "SHIFT", 0);
        hui_rect_t rv = {read_c.x + 14, read_c.y + 38, read_c.w - 28, 36};
        hui_draw_text_aligned(s, HUI_FONT_VALUE_MD, rv, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              shifted ? pal->accent : pal->text_primary, shift_s, 0);

        hui_rect_t rst = hui_layout_wb_tint_reset_btn();
        draw_themed_card(s, rst, pal->surface_lift, pal->border, 1.0f, pal);
        hui_draw_text_aligned(s, HUI_FONT_BODY, rst, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                              shifted ? pal->text_primary : pal->text_second, "RESET TINT", 0);

        hui_rect_t awb = hui_layout_wb_tint_awb_btn();
        draw_themed_card(s, awb, pal->surface, pal->border, 1.0f, pal);
        hui_rect_t al = {awb.x + 14, awb.y + 14, awb.w - 28, 20};
        hui_draw_text_aligned(s, HUI_FONT_LABEL, al, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              pal->text_second, "AWB PRIORITY", 0);
        char ap_s[24];
        hui_setting_format_index(HUI_SET_AWB_PRIORITY, st->cam.awb_priority_idx, ap_s, (int)sizeof(ap_s));
        hui_rect_t av = {awb.x + 14, awb.y + 44, awb.w - 40, 36};
        hui_draw_text_fit(s, HUI_FONT_VALUE_MD, HUI_FONT_BODY, av, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_primary, ap_s, 0);
        hui_rect_t aa = {awb.x + awb.w - 28, awb.y + 44, 18, 36};
        hui_draw_text_aligned(s, HUI_FONT_BODY, aa, HUI_ALIGN_RIGHT, HUI_VALIGN_MIDDLE, pal->accent, "›", 0);

        hui_rect_t bkb = hui_layout_wb_tint_back_btn();
        draw_themed_card(s, bkb, pal->surface_lift, pal->border, 1.0f, pal);
        hui_draw_text_aligned(s, HUI_FONT_BODY, bkb, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                              pal->text_primary, "‹ KELVIN", 0);
        return;
    }

    /* TEMP View (Default): Huge 56px Kelvin + 616x138 Ruler + 4 Giant Presets + Mode/Tint Cards */
    render_modal_header(s, pal, hui_tab_name(st->active_tab), "WHITE BALANCE", "TINT ›");

    char val_s[32];
    hui_setting_format_value(st, HUI_SET_WHITE_BALANCE, val_s, (int)sizeof(val_s));
    if (pal->caret_ruler) {
        /* Apple Pro Camera: sleek yellow-accented capsule pill directly above the dial ruler */
        hui_rect_t pill = {(HUI_WIDTH - 236) / 2, 74, 236, 68};
        hui_draw_panel(s, pill, 16, pal->surface, pal->accent, 1.5f);
        hui_draw_text_fit(s, HUI_FONT_VALUE_LG, HUI_FONT_VALUE_MD, pill, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          pal->accent, val_s, 0);
    } else if (pal->alpha_left_bar) {
        /* Sony Alpha Pro: crisp #FF6611 active Kelvin value readout + machined underline */
        hui_rect_t hero_r = {60, 76, HUI_WIDTH - 120, 64};
        hui_draw_text_fit(s, HUI_FONT_VALUE_LG, HUI_FONT_VALUE_MD, hero_r, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          pal->accent, val_s, 0);
        hui_rect_t underline = {(HUI_WIDTH - 48) / 2, 144, 48, 2};
        hui_fill_rect(s, underline, pal->accent);
    } else {
        hui_rect_t hero_r = {60, 76, HUI_WIDTH - 120, 64};
        hui_draw_text_fit(s, HUI_FONT_VALUE_LG, HUI_FONT_VALUE_MD, hero_r, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          pal->text_primary, val_s, 0);
        hui_rect_t underline = {(HUI_WIDTH - 56) / 2, 144, 56, 3};
        hui_fill_rect(s, underline, pal->accent);
    }

    render_scale_ruler(s, st, HUI_SET_WB_KELVIN, hui_layout_wb_scale_track(), true, pal);

    hui_preset_item_t presets[HUI_MAX_PRESETS];
    int pcnt = hui_setting_get_presets(HUI_SET_WB_KELVIN, presets, HUI_MAX_PRESETS);
    for (int i = 0; i < pcnt; ++i) {
        hui_rect_t pr = hui_layout_wb_preset_btn(i, pcnt);
        bool active = (st->cam.wb_mode_idx == 6 && st->cam.wb_kelvin_idx == presets[i].value_idx);
        draw_card_box_state(s, pr, active ? pal->surface_focus : pal->surface, active, false, pal);
        hui_draw_text_aligned(s, HUI_FONT_BODY, pr, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                              active ? (pal->pill_dock ? pal->accent : pal->text_primary) : pal->text_second,
                              presets[i].label, 0);
    }

    /* Bottom Row: 2 giant 304x86 cards (WB MODE cycler + 2D TINT PAD launcher) */
    hui_rect_t mc = hui_layout_wb_mode_card();
    draw_themed_card(s, mc, pal->surface, pal->border, 1.0f, pal);
    hui_rect_t ml = {mc.x + 16, mc.y + 12, mc.w - 32, 20};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, ml, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_second, "WB MODE", 0);
    char wm_s[24];
    hui_setting_format_index(HUI_SET_WHITE_BALANCE, st->cam.wb_mode_idx, wm_s, (int)sizeof(wm_s));
    hui_rect_t mv = {mc.x + 16, mc.y + 40, mc.w - 48, 36};
    hui_draw_text_aligned(s, HUI_FONT_VALUE_MD, mv, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_primary, wm_s, 0);
    hui_rect_t ma = {mc.x + mc.w - 32, mc.y + 40, 20, 36};
    hui_draw_text_aligned(s, HUI_FONT_BODY, ma, HUI_ALIGN_RIGHT, HUI_VALIGN_MIDDLE, pal->accent, "›", 0);

    hui_rect_t tc = hui_layout_wb_tint_card();
    draw_card_box_state(s, tc, shifted ? pal->surface_focus : pal->surface, shifted, false, pal);
    hui_rect_t tl = {tc.x + 16, tc.y + 12, tc.w - 32, 20};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, tl, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_second, "2D A–B / G–M TINT", 0);
    hui_rect_t tv = {tc.x + 16, tc.y + 40, tc.w - 48, 36};
    hui_draw_text_aligned(s, HUI_FONT_VALUE_MD, tv, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          shifted ? pal->accent : pal->text_primary, shift_s, 0);
    hui_rect_t ta = {tc.x + tc.w - 32, tc.y + 40, 20, 36};
    hui_draw_text_aligned(s, HUI_FONT_BODY, ta, HUI_ALIGN_RIGHT, HUI_VALIGN_MIDDLE, pal->accent, "›", 0);
}

/* ---- Dial-First L2 Precision Scale Picker ---- */

static void render_picker_scale(hui_surface_t *s, const hui_state_t *st, const hui_theme_colors_t *pal) {
    if (st->picker_setting == HUI_SET_WHITE_BALANCE) {
        render_picker_wb(s, st, pal);
        return;
    }

    hui_setting_id_t setting = st->picker_setting;
    bool has_l3 = (hui_setting_l3_sheet(setting) != HUI_L3_NONE);
    hui_rect_t saved_clip = s->clip;

    if (saved_clip.y < HUI_MODAL_HDR_H) {
        render_modal_header(s, pal, hui_tab_name(st->active_tab), hui_setting_title(setting), has_l3 ? "MORE ›" : NULL);
    }

    char val_s[40];
    hui_setting_format_value(st, setting, val_s, (int)sizeof(val_s));
    if (setting == HUI_SET_BRIGHTNESS) {
        hui_setting_format_index(HUI_SET_BRIGHTNESS, st->cam.brightness_idx, val_s, (int)sizeof(val_s));
    }

    if (setting == HUI_SET_ISO) {
        int lo = 4, hi = 11;
        hui_iso_dual_gain_indices(st, &lo, &hi);
        int cur_val = st->cam.iso_idx;

        /* Clean centered hero value — zero boxed status toast */
        if (saved_clip.y < 144) {
            if (pal->caret_ruler) {
                hui_rect_t pill = {(HUI_WIDTH - 240) / 2, 72, 240, 62};
                hui_draw_panel(s, pill, 16, pal->surface, pal->accent, 1.5f);
                hui_draw_text_fit(s, HUI_FONT_VALUE_LG, HUI_FONT_VALUE_MD, pill, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  pal->accent, val_s, 0);
            } else {
                hui_rect_t hero_r = {60, 72, HUI_WIDTH - 120, 60};
                hui_draw_text_fit(s, HUI_FONT_VALUE_LG, HUI_FONT_VALUE_MD, hero_r, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  pal->alpha_left_bar ? pal->accent : pal->text_primary, val_s, 0);
                hui_rect_t underline = {(HUI_WIDTH - 56) / 2, 136, 56, 3};
                hui_fill_rect(s, underline, pal->accent);
            }
        }

        /* PRIMARY: Giant Dual-Gain Low / High / Auto Cards (1-tap immediate access!) */
        if (saved_clip.y < 242 && saved_clip.y + saved_clip.h > 142) {
            bool slog3 = (st->cam.shoot_mode == HUI_MODE_MOVIE && st->cam.picture_prof_idx == 1);
            int slot_vals[3] = { lo, hi, 0 };
            const char *slot_hdr[3] = { "LOW GAIN", "HIGH GAIN", "MODE" };
            const char *slot_sub[3] = {
                slog3 ? "S-LOG3 BASE" : "NATIVE BASE",
                slog3 ? "S-LOG3 BASE" : "NATIVE BASE",
                "ISO"
            };
            for (int i = 0; i < 3; ++i) {
                hui_rect_t cr = hui_layout_iso_dual_card(i);
                bool active = (cur_val == slot_vals[i]);
                bool is_gain = (i < 2);
                if (active) {
                    draw_card_box_state(s, cr, pal->surface_focus, true, false, pal);
                } else {
                    draw_themed_card(s, cr, pal->surface,
                                     is_gain ? pal->border_bright : pal->border,
                                     1.0f, pal);
                    if (is_gain) {
                        hui_rect_t top_bar = {cr.x + 1, cr.y + 1, cr.w - 2, 2};
                        hui_fill_rect(s, top_bar, pal->teal);
                    }
                }

                hui_rect_t hr = {cr.x + 12, cr.y + 7, cr.w - 24, 18};
                hui_draw_text_aligned(s, HUI_FONT_LABEL, hr, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                      active ? pal->accent : (is_gain ? pal->teal : pal->text_tertiary),
                                      slot_hdr[i], 0);

                char num_s[16];
                hui_setting_format_index(HUI_SET_ISO, slot_vals[i], num_s, (int)sizeof(num_s));
                hui_rect_t vr = {cr.x + 8, cr.y + 24, cr.w - 16, 46};
                hui_draw_text_fit(s, is_gain ? HUI_FONT_VALUE_LG : HUI_FONT_VALUE_MD, HUI_FONT_BODY,
                                  vr, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  active ? (pal->pill_dock ? pal->accent : pal->text_primary)
                                         : (is_gain ? pal->text_primary : pal->text_second),
                                  num_s, 0);

                hui_rect_t sr = {cr.x + 10, cr.y + cr.h - 20, cr.w - 20, 16};
                hui_draw_text_aligned(s, HUI_FONT_LABEL, sr, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                      active ? pal->text_second : pal->text_tertiary,
                                      slot_sub[i], 0);
            }
        }

        /* SECONDARY: Fine / Between-Gain Ruler */
        if (saved_clip.y < 260 && saved_clip.y + saved_clip.h > 240) {
            hui_rect_t sl = {14, 242, 240, 16};
            hui_rect_t sr = {260, 242, 366, 16};
            hui_draw_text_aligned(s, HUI_FONT_LABEL, sl, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                                  pal->text_tertiary, "FINE · BETWEEN GAIN", 0);
            hui_draw_text_aligned(s, HUI_FONT_LABEL, sr, HUI_ALIGN_RIGHT, HUI_VALIGN_MIDDLE,
                                  pal->text_tertiary, "REAR DIAL: GAIN  ·  FRONT: FINE", 0);
        }

        render_scale_ruler(s, st, HUI_SET_ISO, hui_layout_iso_scale_track(), false, pal);
        hui_set_clip(s, saved_clip);

        if (saved_clip.y + saved_clip.h > 386) {
            render_inline_ctrls(s, st, setting, pal);
        }
        return;
    }

    if (setting == HUI_SET_EV_COMP) {
        hui_rect_t hero_r = {16, 78, 254, 66};
        hui_draw_text_fit(s, HUI_FONT_VALUE_LG, HUI_FONT_VALUE_MD, hero_r, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->alpha_left_bar ? pal->accent : pal->text_primary, val_s, 0);

        uint8_t bins[48];
        bool s_clip = false, h_clip = false;
        hui_compute_histogram(st, bins, &s_clip, &h_clip);

        hui_rect_t hist_r = {284, 78, 344, 68};
        hui_draw_histogram(s, hist_r, bins, s_clip, h_clip, true, pal);
    } else if (setting == HUI_SET_AUDIO_GAIN) {
        hui_rect_t hero_r = {16, 78, 210, 66};
        hui_draw_text_fit(s, HUI_FONT_VALUE_LG, HUI_FONT_VALUE_MD, hero_r, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->alpha_left_bar ? pal->accent : pal->text_primary, val_s, 0);
        render_audio_meter_bars(s, 236, 94, 392, st->cam.audio_level_l, st->cam.audio_level_r, pal);
    } else if (pal->caret_ruler) {
        /* Apple Pro Camera: centered rounded pill above scale ruler */
        hui_rect_t pill = {(HUI_WIDTH - 252) / 2, 74, 252, 68};
        hui_draw_panel(s, pill, 16, pal->surface, pal->accent, 1.5f);
        hui_draw_text_fit(s, HUI_FONT_VALUE_LG, HUI_FONT_VALUE_MD, pill, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          pal->accent, val_s, 0);
    } else if (pal->alpha_left_bar) {
        /* Sony Alpha Pro: crisp #FF6611 active value readout + machined underline */
        hui_rect_t hero_r = {60, 76, HUI_WIDTH - 120, 64};
        hui_draw_text_fit(s, HUI_FONT_VALUE_LG, HUI_FONT_VALUE_MD, hero_r, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          pal->accent, val_s, 0);
        hui_rect_t underline = {(HUI_WIDTH - 48) / 2, 144, 48, 2};
        hui_fill_rect(s, underline, pal->accent);
    } else {
        hui_rect_t hero_r = {60, 76, HUI_WIDTH - 120, 64};
        hui_draw_text_fit(s, HUI_FONT_VALUE_LG, HUI_FONT_VALUE_MD, hero_r, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          pal->text_primary, val_s, 0);
        hui_rect_t underline = {(HUI_WIDTH - 56) / 2, 144, 56, 3};
        hui_fill_rect(s, underline, pal->accent);
    }

    render_scale_ruler(s, st, setting, hui_layout_picker_scale_track(), false, pal);
    hui_set_clip(s, saved_clip);

    /* 4 Giant Quick-Preset Buttons (148x74px = 15.6x7.0mm!) */
    if (saved_clip.y + saved_clip.h > 302) {
        hui_preset_item_t presets[HUI_MAX_PRESETS];
        int pcount = hui_setting_get_presets_for_state(st, setting, presets, HUI_MAX_PRESETS);
        int cur_val = hui_setting_get(st, setting);
        int iso_lo = -1, iso_hi = -1;
        if (setting == HUI_SET_ISO) hui_iso_dual_gain_indices(st, &iso_lo, &iso_hi);
        for (int i = 0; i < pcount; ++i) {
            hui_rect_t pr = hui_layout_picker_preset_btn(i, pcount);
            bool active = (cur_val == presets[i].value_idx);
            bool is_base = (setting == HUI_SET_ISO &&
                            (presets[i].value_idx == iso_lo || presets[i].value_idx == iso_hi));
            draw_card_box_state(s, pr, active ? pal->surface_focus : pal->surface, active, false, pal);
            if (is_base) {
                hui_fill_circle(s, (float)(pr.x + pr.w / 2), (float)(pr.y + 11), 2.5f,
                                active ? pal->accent : pal->teal);
            }
            hui_draw_text_fit(s, HUI_FONT_VALUE_MD, HUI_FONT_BODY, pr, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                              active ? (pal->pill_dock ? pal->accent : pal->text_primary) : pal->text_second,
                              presets[i].label, 0);
        }
    }

    if (saved_clip.y + saved_clip.h > 386) {
        render_inline_ctrls(s, st, setting, pal);
    }
}

/* ---- L2 Discrete Option Grid ---- */

static void render_picker_options(hui_surface_t *s, const hui_state_t *st, const hui_theme_colors_t *pal) {
    hui_setting_id_t setting = st->picker_setting;
    bool has_l3 = (hui_setting_l3_sheet(setting) != HUI_L3_NONE);

    hui_inline_ctrl_t inline_ctrls[HUI_MAX_INLINE];
    bool has_inline = (hui_setting_get_inline_ctrls(setting, inline_ctrls, HUI_MAX_INLINE) > 0);

    render_modal_header(s, pal, hui_tab_name(st->active_tab), hui_setting_title(setting), has_l3 ? "MORE ›" : NULL);

    hui_option_item_t items[12];
    int count = hui_setting_get_options(setting, items, 12);
    int cur = hui_setting_get(st, setting);
    bool is_sun = false;

    for (int i = 0; i < count; ++i) {
        hui_rect_t r = hui_layout_picker_option_card(i, count, has_inline);
        bool selected = (i == cur);
        bool focused  = (i == st->picker_focus);

        char conflict_why[32];
        bool conflict = !selected && hui_option_conflict(st, setting, i, conflict_why, (int)sizeof(conflict_why));

        uint32_t fill = selected ? pal->surface_focus :
                        conflict ? pal->surface_well :
                        focused  ? pal->surface_lift : pal->surface;

        if (selected) {
            draw_card_box_state(s, r, fill, true, false, pal);
            if (!pal->reticle_focus) {
                hui_fill_circle(s, (float)(r.x + r.w - 18), (float)(r.y + 20), 4.5f, pal->accent);
            }
        } else {
            if (focused && pal->alpha_left_bar) {
                draw_card_box_state(s, r, fill, true, false, pal);
            } else {
                draw_themed_card(s, r, fill, focused ? pal->border_bright : pal->border, 1.0f, pal);
            }
            if (conflict) {
                hui_fill_circle(s, (float)(r.x + 16), (float)(r.y + 18), 4.0f, pal->amber);
                hui_rect_t cb = {r.x + 26, r.y + 8, r.w - 34, 20};
                hui_draw_text_fit(s, HUI_FONT_LABEL, HUI_FONT_LABEL, cb, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                                  pal->amber, conflict_why, 0);
            }
        }
        (void)is_sun;

        bool show_desc = (r.h >= 112);

        if (show_desc) {
            int top_off = conflict ? 34 : 24;
            hui_rect_t tr = {r.x + 16, r.y + top_off, r.w - 46, 36};
            hui_draw_text_fit(s, HUI_FONT_VALUE_MD, HUI_FONT_BODY,
                              tr, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              conflict ? pal->text_tertiary : pal->text_primary,
                              items[i].title, 0);

            hui_rect_t dr = {r.x + 16, r.y + top_off + 40, r.w - 28, 22};
            hui_draw_text_fit(s, HUI_FONT_LABEL, HUI_FONT_LABEL,
                              dr, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              conflict ? pal->text_tertiary : pal->text_second,
                              items[i].desc, 0);
        } else {
            hui_rect_t tr = {r.x + 14, r.y + 8, r.w - 36, r.h - 16};
            hui_draw_text_fit(s, HUI_FONT_VALUE_MD, HUI_FONT_BODY,
                              tr, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              conflict ? pal->text_tertiary : pal->text_primary,
                              items[i].title, 0);
        }
    }

    if (has_inline) {
        render_inline_ctrls(s, st, setting, pal);
    }
}

/* ---- L2 Read-Only Storage & Dual-Slot Routing Modal ---- */

static void render_slot_card(hui_surface_t *s, hui_rect_t r, int slot_num,
                             const hui_card_slot_t *slot, const hui_theme_colors_t *pal) {
    draw_themed_card(s, r, pal->surface, pal->border, 1.0f, pal);

    hui_rect_t hr = {r.x + 16, r.y + 12, 100, 22};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, hr, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_second, slot_num == 1 ? "SLOT 1" : "SLOT 2", 0);

    bool ok = slot->inserted && slot->healthy;
    hui_fill_circle(s, (float)(r.x + r.w - 86), (float)(r.y + 23), 4.0f, ok ? pal->green : pal->amber);
    hui_rect_t badge = {r.x + r.w - 76, r.y + 12, 64, 22};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, badge, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          ok ? pal->green : pal->amber,
                          slot->inserted ? (slot->healthy ? "READY" : "CHECK") : "EMPTY", 0);

    hui_rect_t mt = {r.x + 16, r.y + 40, r.w - 32, 32};
    hui_draw_text_fit(s, HUI_FONT_VALUE_MD, HUI_FONT_BODY, mt, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                      pal->text_primary, slot->inserted ? slot->media_type : "No Card", 0);

    char cap_s[48], pct_s[12];
    hui_int_to_str(slot->free_pct, pct_s, (int)sizeof(pct_s));
    hui_str_copy(cap_s, (int)sizeof(cap_s), slot->capacity_gb);
    hui_str_cat(cap_s, (int)sizeof(cap_s), " · ");
    hui_str_cat(cap_s, (int)sizeof(cap_s), pct_s);
    hui_str_cat(cap_s, (int)sizeof(cap_s), "% FREE");
    hui_rect_t cr = {r.x + 16, r.y + 76, r.w - 32, 22};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, cr, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_second, cap_s, 0);

    int bar_w = r.w - 32;
    hui_rect_t bar_bg = {r.x + 16, r.y + 106, bar_w, 8};
    hui_fill_rect(s, bar_bg, pal->surface_well);
    int used_pct = 100 - hui_clampi(slot->free_pct, 0, 100);
    int fill_w = (bar_w * used_pct) / 100;
    if (fill_w < 8 && used_pct > 0) fill_w = 8;
    if (fill_w > 0) {
        hui_rect_t bar_fg = {r.x + 16, r.y + 106, fill_w, 8};
        hui_fill_rect(s, bar_fg, used_pct > 85 ? pal->amber : pal->accent);
    }

    hui_hline(s, r.x + 16, r.y + 128, r.w - 32, pal->border);

    char stills_s[32], vid_s[32];
    hui_int_to_str(slot->rem_stills, stills_s, (int)sizeof(stills_s));
    hui_str_cat(stills_s, (int)sizeof(stills_s), " RAW");
    hui_int_to_str(slot->rem_video_min, vid_s, (int)sizeof(vid_s));
    hui_str_cat(vid_s, (int)sizeof(vid_s), " MIN");

    hui_rect_t m1_l = {r.x + 16, r.y + 140, 130, 26};
    hui_rect_t m1_v = {r.x + r.w - 136, r.y + 140, 120, 26};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, m1_l, HUI_ALIGN_LEFT,  HUI_VALIGN_MIDDLE, pal->text_tertiary, "STILLS", 0);
    hui_draw_text_aligned(s, HUI_FONT_BODY,  m1_v, HUI_ALIGN_RIGHT, HUI_VALIGN_MIDDLE, pal->text_primary, stills_s, 0);

    hui_rect_t m2_l = {r.x + 16, r.y + 174, 130, 26};
    hui_rect_t m2_v = {r.x + r.w - 136, r.y + 174, 120, 26};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, m2_l, HUI_ALIGN_LEFT,  HUI_VALIGN_MIDDLE, pal->text_tertiary, "VIDEO", 0);
    hui_draw_text_aligned(s, HUI_FONT_BODY,  m2_v, HUI_ALIGN_RIGHT, HUI_VALIGN_MIDDLE, pal->text_primary, vid_s, 0);
}

static void render_storage_readonly_modal(hui_surface_t *s, const hui_state_t *st, const hui_theme_colors_t *pal) {
    render_modal_header(s, pal, hui_tab_name(st->active_tab), "STORAGE & SLOTS", NULL);

    hui_rect_t c1 = {12,  82, 304, 216};
    hui_rect_t c2 = {324, 82, 304, 216};
    render_slot_card(s, c1, 1, &st->cam.slot[0], pal);
    render_slot_card(s, c2, 2, &st->cam.slot[1], pal);

    hui_rect_t rt = hui_layout_storage_routing_btn();
    draw_themed_card(s, rt, pal->surface_focus, pal->border_bright, 1.0f, pal);
    hui_rect_t rl = {rt.x + 16, rt.y, 240, rt.h};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, rl, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_second, "DUAL-SLOT ROUTING", 0);
    char route_s[32];
    hui_setting_format_index(HUI_SET_DUAL_SLOT_MODE, st->cam.dual_slot_mode_idx, route_s, (int)sizeof(route_s));
    hui_rect_t rv = {rt.x + 260, rt.y, rt.w - 300, rt.h};
    hui_draw_text_aligned(s, HUI_FONT_BODY, rv, HUI_ALIGN_RIGHT, HUI_VALIGN_MIDDLE,
                          pal->text_primary, route_s, 0);
    hui_rect_t ra = {rt.x + rt.w - 32, rt.y, 20, rt.h};
    hui_draw_text_aligned(s, HUI_FONT_BODY, ra, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE, pal->accent, "›", 0);

    hui_rect_t banner = {12, 392, 616, 78};
    draw_themed_card(s, banner, pal->amber_bg, pal->amber, 1.0f, pal);
    if (pal->card_radius == 0 || pal->alpha_left_bar) {
        hui_rect_t lfil = {banner.x, banner.y, 3, banner.h};
        hui_fill_rect(s, lfil, pal->amber);
    }
    hui_draw_icon(s, HUI_ICON_LOCK, banner.x + 28, banner.y + banner.h / 2, 22, pal->amber);

    hui_rect_t b_title = {banner.x + 54, banner.y + 14, banner.w - 66, 24};
    hui_draw_text_fit(s, HUI_FONT_BODY, HUI_FONT_LABEL, b_title, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                      pal->amber, "READ-ONLY TELEMETRY (ZERO FORMAT)", 0);
    hui_rect_t b_sub = {banner.x + 54, banner.y + 44, banner.w - 66, 22};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, b_sub, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_second, "Format cards via SYSTEM -> Return to Stock Sony UI.", 0);
}

/* ---- Paginated 4-Row L3 Pro Drill-In Sheet (Giant 94px = 8.8mm Rows!) ---- */

/* Decide whether an L3 setting's option labels cleanly fit side-by-side in a
 * segmented bar without clipping; otherwise use the spacious ‹ Value › stepper. */
bool hui_l3_use_segmented(hui_setting_id_t sid, int box_w) {
    int cnt = hui_setting_count(sid);
    if (cnt < 2 || cnt > 3) return false;
    int seg_w = box_w / cnt;
    int max_text_w = seg_w - 16;
    if (max_text_w < 24) return false;
    for (int i = 0; i < cnt; ++i) {
        char lbl[32];
        hui_setting_format_index(sid, i, lbl, (int)sizeof(lbl));
        if (hui_text_width(HUI_FONT_LABEL, lbl, 0) > max_text_w) {
            return false;
        }
    }
    return true;
}

static void render_l3_stepper(hui_surface_t *s, hui_rect_t box, int cur, int cnt,
                              const char *val_str, bool focused,
                              const hui_theme_colors_t *pal) {
    int rad = pal->card_radius > 10 ? 10 : pal->card_radius;
    hui_draw_panel(s, box, rad, pal->surface_well,
                   focused ? pal->border_bright : pal->border, 1.0f);

    if (pal->alpha_left_bar && focused) {
        hui_rect_t lbar = {box.x, box.y + 1, 3, box.h - 2};
        hui_fill_rect(s, lbar, pal->accent);
    }

    int arrow_w = 48;
    hui_rect_t left_r  = {box.x + 2, box.y, arrow_w, box.h};
    hui_rect_t right_r = {box.x + box.w - arrow_w - 2, box.y, arrow_w, box.h};
    hui_rect_t mid_r   = {box.x + arrow_w, box.y + 4, box.w - arrow_w * 2, box.h - (cnt > 1 && cnt <= 8 ? 18 : 8)};

    hui_vline(s, box.x + arrow_w, box.y + 12, box.h - 24, pal->border);
    hui_vline(s, box.x + box.w - arrow_w, box.y + 12, box.h - 24, pal->border);

    uint32_t arrow_col = focused ? pal->text_second : pal->text_tertiary;
    hui_draw_text_aligned(s, HUI_FONT_BODY, left_r,  HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE, arrow_col, "‹", 0);
    hui_draw_text_aligned(s, HUI_FONT_BODY, right_r, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE, arrow_col, "›", 0);

    uint32_t val_col = focused ? (pal->pill_dock || pal->alpha_left_bar ? pal->accent : pal->text_primary)
                               : pal->text_primary;
    hui_draw_text_fit(s, HUI_FONT_BODY, HUI_FONT_LABEL, mid_r, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                      val_col, val_str, 0);

    /* Subtle position indicator dots along bottom of stepper */
    if (cnt > 1 && cnt <= 8) {
        int step = 10;
        int span = (cnt - 1) * step;
        int x0 = box.x + (box.w - span) / 2;
        int dy = box.y + box.h - 10;
        for (int i = 0; i < cnt; ++i) {
            bool active = (i == cur);
            hui_fill_circle(s, (float)(x0 + i * step), (float)dy,
                            active ? 2.6f : 1.8f,
                            active ? pal->accent : pal->border_bright);
        }
    }
}

static void render_l3_segmented(hui_surface_t *s, hui_rect_t box, int cur, int cnt,
                                hui_setting_id_t sid, bool is_bool_labels,
                                const hui_theme_colors_t *pal) {
    if (cnt < 2) cnt = 2;
    int rad = pal->card_radius > 10 ? 10 : pal->card_radius;
    hui_draw_panel(s, box, rad, pal->surface_well, pal->border_bright, 1.0f);
    int seg_w = box.w / cnt;
    int pad = rad > 2 ? 3 : 1;
    int in_rad = rad > 2 ? (rad - 2) : 0;

    for (int i = 0; i < cnt; ++i) {
        int sx = box.x + i * seg_w;
        int sw = (i == cnt - 1) ? (box.x + box.w - sx) : seg_w;
        hui_rect_t sr = {sx + pad, box.y + pad, sw - pad * 2, box.h - pad * 2};
        bool active = (i == cur);
        if (i > 0 && rad <= 2) hui_vline(s, sx, box.y + 2, box.h - 4, pal->border);

        uint32_t fg = active ? pal->text_primary : pal->text_tertiary;
        if (active) {
            if (is_bool_labels && i == 1) {
                uint32_t on_col = pal->pill_dock ? pal->green : pal->accent;
                if (in_rad > 0) hui_fill_round_rect(s, sr, in_rad, on_col);
                else            hui_fill_rect(s, sr, on_col);
                fg = pal->pill_dock ? pal->bg_canvas : theme_accent_ink(pal);
            } else if (pal->alpha_left_bar) {
                /* Sony Alpha Pro: machined #222222 active segment + crisp 3px left bar */
                hui_fill_rect(s, sr, pal->surface_focus);
                hui_rect_t lbar = {sr.x, sr.y, 3, sr.h};
                hui_fill_rect(s, lbar, (is_bool_labels && i == 0) ? pal->border_bright : pal->accent);
                fg = pal->text_primary;
            } else if (pal->reticle_focus) {
                /* Void: active segment is crisp inverted white-on-black */
                hui_fill_rect(s, sr, pal->accent);
                fg = pal->bg_canvas;
            } else {
                if (in_rad > 0) {
                    hui_fill_round_rect(s, sr, in_rad, pal->surface_focus);
                    fg = (is_bool_labels && i == 0) ? pal->text_primary : pal->accent;
                } else {
                    hui_fill_rect(s, sr, pal->surface_focus);
                    hui_rect_t fil = {sr.x, sr.y + sr.h - 3, sr.w, 3};
                    hui_fill_rect(s, fil, (is_bool_labels && i == 0) ? pal->text_second : pal->accent);
                }
            }
        }

        char lbl[24];
        if (is_bool_labels) {
            hui_str_copy(lbl, (int)sizeof(lbl), i ? "ON" : "OFF");
        } else {
            hui_setting_format_index(sid, i, lbl, (int)sizeof(lbl));
        }
        int trk = (!is_bool_labels && hui_text_width(HUI_FONT_LABEL, lbl, 0) > sr.w - 4) ? -1 : 0;
        hui_set_clip(s, sr);
        hui_draw_text_fit(s, is_bool_labels ? HUI_FONT_BODY : HUI_FONT_LABEL, HUI_FONT_LABEL,
                          sr, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE, fg, lbl, trk);
        hui_reset_clip(s);
    }
}

static void render_l3_sheet(hui_surface_t *s, const hui_state_t *st, const hui_theme_colors_t *pal) {
    hui_l3_item_t items[HUI_MAX_L3_ROWS];
    int total = hui_l3_sheet_get_items(st, st->l3_sheet, items, HUI_MAX_L3_ROWS);
    int pages = (total + HUI_L3_PAGE_SIZE - 1) / HUI_L3_PAGE_SIZE;
    if (pages < 1) pages = 1;
    int page = hui_clampi(st->l3_page, 0, pages - 1);

    char page_lbl[16];
    page_lbl[0] = '\0';
    if (pages > 1) {
        char p1[4], p2[4];
        hui_int_to_str(page + 1, p1, (int)sizeof(p1));
        hui_int_to_str(pages, p2, (int)sizeof(p2));
        hui_str_copy(page_lbl, (int)sizeof(page_lbl), p1);
        hui_str_cat(page_lbl, (int)sizeof(page_lbl), " / ");
        hui_str_cat(page_lbl, (int)sizeof(page_lbl), p2);
        hui_str_cat(page_lbl, (int)sizeof(page_lbl), " ›");
    }

    render_modal_header(s, pal, hui_tab_name(st->active_tab), hui_l3_sheet_title(st->l3_sheet), pages > 1 ? page_lbl : NULL);

    if (total <= 0) return;

    int start_idx = page * HUI_L3_PAGE_SIZE;
    int vis_count = total - start_idx;
    if (vis_count > HUI_L3_PAGE_SIZE) vis_count = HUI_L3_PAGE_SIZE;

    for (int k = 0; k < vis_count; ++k) {
        int i = start_idx + k;
        hui_rect_t r = hui_layout_l3_card(k, vis_count);
        hui_rect_t ctrl = hui_layout_l3_ctrl_col(k, vis_count);
        bool focused = (i == st->l3_focus);

        if (focused) {
            if (pal->alpha_left_bar) {
                draw_themed_card(s, r, pal->surface_focus, pal->accent, 1.0f, pal);
                hui_rect_t lbar = {r.x, r.y, 3, r.h};
                hui_fill_rect(s, lbar, pal->accent);
            } else if (pal->card_radius > 0) {
                draw_themed_card(s, r, pal->surface_focus, pal->accent, pal->pill_dock ? 1.5f : 2.0f, pal);
            } else if (pal->reticle_focus) {
                draw_themed_card(s, r, pal->surface_focus, pal->border_bright, 1.0f, pal);
                draw_reticle_brackets(s, r, 5, 10, 2, pal->accent);
            } else {
                draw_themed_card(s, r, pal->surface_focus, pal->border_bright, 1.0f, pal);
                hui_rect_t lbar = {r.x, r.y, 2, r.h};
                hui_fill_rect(s, lbar, pal->accent);
            }
        } else {
            draw_themed_card(s, r, pal->surface, pal->border, 1.0f, pal);
        }

        int left_w = (ctrl.x - 14) - (r.x + 16);
        hui_rect_t left_clip = {r.x + 16, r.y + 4, left_w, r.h - 8};
        hui_set_clip(s, left_clip);

        hui_rect_t col1_t = {r.x + 16, r.y + 18, left_w, 28};
        hui_rect_t col1_d = {r.x + 16, r.y + 52, left_w, 22};
        hui_draw_text_fit(s, HUI_FONT_BODY, HUI_FONT_LABEL, col1_t, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_primary, items[i].title, 0);
        hui_draw_text_aligned(s, HUI_FONT_LABEL, col1_d, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              focused ? pal->text_second : pal->text_tertiary, items[i].desc, 0);
        hui_reset_clip(s);

        if (items[i].kind == HUI_L3_ITEM_EXIT_STOCK) {
            int btn_r = pal->card_radius > 10 ? 10 : pal->card_radius;
            hui_draw_panel(s, ctrl, btn_r, focused ? pal->accent : pal->accent_dim,
                           focused ? pal->accent : pal->border_bright, 1.0f);
            hui_draw_text_aligned(s, HUI_FONT_BODY, ctrl, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  focused ? theme_accent_ink(pal) : pal->text_primary, "RETURN TO SONY ›", 0);
        } else if (items[i].kind == HUI_L3_ITEM_POOL_BIT) {
            bool on = ((st->cam.auto_pool_mask & (1u << items[i].pool_bit)) != 0);
            hui_rect_t seg = {ctrl.x + ctrl.w - 196, ctrl.y, 196, ctrl.h};
            render_l3_segmented(s, seg, on ? 1 : 0, 2, HUI_SET_SUBJECT_REC, true, pal);
        } else if (items[i].kind == HUI_L3_ITEM_READONLY) {
            const char *rv = items[i].ro_value ? items[i].ro_value : "SAFE";
            int rw = hui_text_width(HUI_FONT_BODY, rv, 0);
            hui_fill_circle(s, (float)(ctrl.x + ctrl.w - rw - 16), (float)(r.y + r.h / 2), 4.0f, pal->green);
            hui_draw_text_aligned(s, HUI_FONT_BODY, ctrl, HUI_ALIGN_RIGHT, HUI_VALIGN_MIDDLE,
                                  pal->green, rv, 0);
        } else {
            hui_setting_id_t sid = items[i].setting_id;
            int cnt = hui_setting_count(sid);
            int cur = hui_setting_get(st, sid);
            char vs[32];
            hui_setting_format_index(sid, cur, vs, (int)sizeof(vs));

            if (hui_setting_is_toggle(sid)) {
                hui_rect_t seg = {ctrl.x + ctrl.w - 196, ctrl.y, 196, ctrl.h};
                render_l3_segmented(s, seg, cur ? 1 : 0, 2, sid, true, pal);
            } else if (hui_setting_is_l3_fader(sid)) {
                hui_rect_t fader_r = {ctrl.x, ctrl.y, ctrl.w - 82, ctrl.h};
                hui_rect_t val_r   = {ctrl.x + ctrl.w - 76, ctrl.y, 76, ctrl.h};
                hui_draw_vernier_fader(s, fader_r, setting_norm01(st, sid), setting_is_bipolar(sid),
                                       cnt <= 13 ? cnt : 9, focused, pal);
                hui_draw_text_fit(s, HUI_FONT_BODY, HUI_FONT_LABEL, val_r, HUI_ALIGN_RIGHT, HUI_VALIGN_MIDDLE,
                                  focused ? pal->accent : pal->text_primary, vs, 0);
            } else if (hui_l3_use_segmented(sid, ctrl.w)) {
                render_l3_segmented(s, ctrl, cur, cnt, sid, false, pal);
            } else {
                render_l3_stepper(s, ctrl, cur, cnt, vs, focused, pal);
            }
        }
    }

    /* When VoidSony Link is ON on Connectivity page 0, show a crisp scannable Pairing QR + URL card */
    if (st->l3_sheet == HUI_L3_CONNECTIVITY_PWR && page == 0 &&
        st->cam.link_remote_on && st->link_url[0] != '\0') {
        hui_rect_t card = {14, 178, HUI_WIDTH - 28, 286};
        draw_themed_card(s, card, pal->bg_chrome, pal->accent, 1.5f, pal);

        int qr_size = 224;
        hui_rect_t qbox = {card.x + 18, card.y + 31, qr_size, qr_size};
        hui_fill_rect(s, qbox, 0xFFFFFFFFu);
        if (st->link_qr_width > 0 && st->link_qr_width <= 45) {
            int w = st->link_qr_width;
            int pad = 12;
            int cell = (qr_size - pad * 2) / w;
            if (cell < 2) cell = 2;
            int total_px = cell * w;
            int ox = qbox.x + (qr_size - total_px) / 2;
            int oy = qbox.y + (qr_size - total_px) / 2;
            for (int y = 0; y < w; ++y) {
                for (int x = 0; x < w; ++x) {
                    int bit = y * w + x;
                    if ((bit >> 3) < (int)sizeof(st->link_qr_bits) &&
                        ((st->link_qr_bits[bit >> 3] >> (bit & 7)) & 1u)) {
                        hui_rect_t mod = {ox + x * cell, oy + y * cell, cell, cell};
                        hui_fill_rect(s, mod, 0xFF000000u);
                    }
                }
            }
        } else {
            hui_draw_text_aligned(s, HUI_FONT_LABEL, qbox, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  0xFF111111u, "SCAN / TYPE URL", 0);
        }

        int tx = qbox.x + qbox.w + 20;
        int tw = (card.x + card.w - 16) - tx;
        hui_rect_t r1 = {tx, card.y + 34, tw, 24};
        hui_rect_t r2 = {tx, card.y + 66, tw, 24};
        hui_rect_t r3 = {tx, card.y + 102, tw, 36};
        hui_rect_t r4 = {tx, card.y + 150, tw, 22};
        hui_rect_t r5 = {tx, card.y + 176, tw, 22};
        hui_rect_t r6 = {tx, card.y + 216, tw, 24};
        hui_draw_text_aligned(s, HUI_FONT_BODY, r1, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              pal->accent, "SCAN WITH IPHONE", 0);
        hui_draw_text_aligned(s, HUI_FONT_LABEL, r2, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              pal->text_second, "VoidSony App or Safari:", 0);
        hui_draw_text_fit(s, HUI_FONT_LABEL, HUI_FONT_LABEL, r3, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_primary, st->link_url, 0);
        hui_draw_text_aligned(s, HUI_FONT_LABEL, r4, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              pal->text_tertiary, "WebSocket :4242 · RAM-only", 0);
        hui_draw_text_aligned(s, HUI_FONT_LABEL, r5, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              pal->text_tertiary, "Same Wi-Fi or USB-C tether", 0);
        hui_draw_text_aligned(s, HUI_FONT_LABEL, r6, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              pal->green, "● LISTENING", 0);
    }
}

/* ---- Quick Profiles Sheet (MR1-MR4 + Still/Movie Mode Strip) ---- */

static void render_profiles_modal(hui_surface_t *s, const hui_state_t *st, const hui_theme_colors_t *pal) {
    render_modal_header(s, pal, hui_tab_name(st->active_tab), "MODE & PROFILES", NULL);

    const char *m_names[5] = {"M", "A", "S", "P", "MOVIE"};
    for (int i = 0; i < 5; ++i) {
        hui_rect_t mr = hui_layout_profile_mode_btn(i);
        bool active = ((int)st->cam.shoot_mode == i);
        if (active && pal->reticle_focus) {
            hui_fill_rect(s, mr, pal->accent);
            hui_draw_text_aligned(s, HUI_FONT_BODY, mr, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  pal->bg_canvas, m_names[i], 0);
        } else {
            draw_card_box_state(s, mr, active ? pal->surface_focus : pal->surface, active, false, pal);
            hui_draw_text_aligned(s, HUI_FONT_BODY, mr, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  active ? (pal->pill_dock ? pal->accent : pal->text_primary) : pal->text_second,
                                  m_names[i], 0);
        }
    }

    for (int i = 0; i < HUI_PROFILE_COUNT; ++i) {
        hui_rect_t r = hui_layout_profile_card(i);
        const hui_profile_info_t *pi = hui_profile_info(i);
        bool active  = (st->cam.active_profile == i);
        bool focused = (st->profile_focus == i);

        uint32_t bg_c = active ? pal->surface_focus : (focused ? pal->surface_lift : pal->surface);
        if (active || (focused && pal->alpha_left_bar)) {
            draw_card_box_state(s, r, bg_c, true, false, pal);
        } else {
            draw_themed_card(s, r, bg_c, focused ? pal->border_bright : pal->border, 1.0f, pal);
        }

        hui_rect_t code_b = {r.x + 16, r.y + 16, 60, 28};
        int badge_r = pal->card_radius > 6 ? 6 : pal->card_radius;
        if (active) {
            hui_draw_panel(s, code_b, badge_r, pal->accent, pal->accent, 1.0f);
        } else {
            hui_draw_panel(s, code_b, badge_r, pal->surface_well, pal->border, 1.0f);
        }
        hui_draw_text_aligned(s, HUI_FONT_LABEL, code_b, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                              active ? theme_accent_ink(pal) : pal->text_primary, pi->code, 0);

        hui_rect_t cat_b = {r.x + 86, r.y + 16, 120, 28};
        hui_draw_text_aligned(s, HUI_FONT_LABEL, cat_b, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              pal->text_tertiary, pi->badge, 0);

        if (active) {
            hui_fill_circle(s, (float)(r.x + r.w - 22), (float)(r.y + 30), 5.0f, pal->accent);
        }

        hui_rect_t name_r = {r.x + 16, r.y + 58, r.w - 32, 36};
        hui_draw_text_fit(s, HUI_FONT_VALUE_MD, HUI_FONT_BODY, name_r, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_primary, pi->name, 0);

        hui_rect_t sum_r = {r.x + 16, r.y + 104, r.w - 32, 26};
        hui_set_clip(s, sum_r);
        hui_draw_text_aligned(s, HUI_FONT_LABEL, sum_r, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              active ? pal->text_primary : pal->text_second, pi->summary, 0);
        hui_reset_clip(s);
    }
}

/* ---- FIND Plain-English Quick-Jump Index ---- */

static void render_find_modal(hui_surface_t *s, const hui_state_t *st, const hui_theme_colors_t *pal) {
    render_modal_header(s, pal, hui_tab_name(st->active_tab), "FIND SETTING", NULL);

    for (int i = 0; i < HUI_FIND_CAT_COUNT; ++i) {
        hui_rect_t tr = hui_layout_find_cat_tab(i);
        bool active = ((int)st->find_cat == i);
        if (active && pal->reticle_focus) {
            hui_fill_rect(s, tr, pal->accent);
            hui_draw_text_aligned(s, HUI_FONT_LABEL, tr, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  pal->bg_canvas, hui_find_cat_name((hui_find_cat_t)i), 0);
        } else {
            draw_card_box_state(s, tr, active ? pal->surface_focus : pal->surface, active, false, pal);
            hui_draw_text_aligned(s, HUI_FONT_LABEL, tr, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  active ? (pal->pill_dock ? pal->accent : pal->text_primary) : pal->text_second,
                                  hui_find_cat_name((hui_find_cat_t)i), 0);
        }
    }

    hui_find_item_t items[HUI_MAX_FIND_ITEMS];
    int cnt = hui_find_get_items(st->find_cat, items, HUI_MAX_FIND_ITEMS);

    for (int i = 0; i < cnt; ++i) {
        hui_rect_t r = hui_layout_find_card(i);
        bool focused = (i == st->find_focus);
        bool is_exit = items[i].is_exit_stock;

        uint32_t bg_c = is_exit ? pal->accent_dim : (focused ? pal->surface_focus : pal->surface);
        draw_card_box_state(s, r, bg_c, focused || is_exit, false, pal);

        hui_rect_t tb = {r.x + 14, r.y + 10, 92, 20};
        hui_draw_text_aligned(s, HUI_FONT_LABEL, tb, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              pal->text_tertiary, hui_tab_name(items[i].target_tab), 0);

        if (items[i].target_l3 != HUI_L3_NONE) {
            hui_fill_circle(s, (float)(r.x + 114), (float)(r.y + 20), 3.5f, pal->teal);
            hui_rect_t l3b = {r.x + 122, r.y + 10, 64, 20};
            hui_draw_text_aligned(s, HUI_FONT_LABEL, l3b, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                                  pal->teal, "PRO", 0);
        }

        hui_rect_t title_r = {r.x + 14, r.y + 34, r.w - 44, 28};
        hui_set_clip(s, title_r);
        hui_draw_text_fit(s, HUI_FONT_BODY, HUI_FONT_LABEL, title_r, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_primary, items[i].title, 0);
        hui_reset_clip(s);

        hui_rect_t sub_r = {r.x + 14, r.y + 64, r.w - 44, 22};
        hui_set_clip(s, sub_r);
        hui_draw_text_aligned(s, HUI_FONT_LABEL, sub_r, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              is_exit ? pal->text_primary : pal->text_second, items[i].subtitle, 0);
        hui_reset_clip(s);

        hui_rect_t arr = {r.x + r.w - 30, r.y + r.h / 2 - 14, 20, 28};
        hui_draw_text_aligned(s, HUI_FONT_VALUE_MD, arr, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                              (focused || is_exit) ? pal->accent : pal->text_tertiary, "›", 0);
    }
}

/* ============================================================================
 * 3 LEGIT FIELD-READY LAYOUT MODES (Right-Thumb, Direct Rings, Cinema Home)
 * ============================================================================ */

/* ---- Shared Geometry & Mapping: Right-Thumb Telephoto Deck ---- */

hui_rect_t hui_layout_rt_tab(int idx) {
    int i = hui_clampi(idx, 0, 3);
    hui_rect_t r = {HUI_RT_DOCK_X + i * 52, 0, 52, 42};
    return r;
}

hui_rect_t hui_layout_rt_close(void) {
    hui_rect_t r = {HUI_WIDTH - 48, 0, 48, 42};
    return r;
}

hui_rect_t hui_layout_rt_row(int row) {
    int i = hui_clampi(row, 0, HUI_RT_ROWS - 1);
    hui_rect_t r = {HUI_RT_DOCK_X, 44 + i * 72, HUI_RT_DOCK_W, 72};
    return r;
}

hui_rect_t hui_layout_rt_row_detail(int row) {
    hui_rect_t b = hui_layout_rt_row(row);
    hui_rect_t r = {b.x + b.w - 42, b.y, 42, b.h};
    return r;
}

hui_rect_t hui_layout_rt_scrub_minus(void) {
    hui_rect_t r = {HUI_RT_DOCK_X + 6, 430, 44, 42};
    return r;
}

hui_rect_t hui_layout_rt_scrub_track(void) {
    hui_rect_t r = {HUI_RT_DOCK_X + 54, 430, 148, 42};
    return r;
}

hui_rect_t hui_layout_rt_scrub_plus(void) {
    hui_rect_t r = {HUI_RT_DOCK_X + 206, 430, 44, 42};
    return r;
}

hui_setting_id_t hui_rt_row_setting(const hui_state_t *st, int row) {
    int r = hui_clampi(row, 0, HUI_RT_ROWS - 1);
    hui_tab_t tab = st ? st->active_tab : HUI_TAB_CONTROL;
    if (tab == HUI_TAB_CONTROL) {
        static const hui_setting_id_t k_exp[5] = {
            HUI_SET_SHUTTER, HUI_SET_APERTURE, HUI_SET_ISO, HUI_SET_EV_COMP, HUI_SET_WHITE_BALANCE
        };
        return k_exp[r];
    }
    if (tab == HUI_TAB_CAPTURE) {
        static const hui_setting_id_t k_cap[5] = {
            HUI_SET_DRIVE_MODE, HUI_SET_SHUTTER_TYPE, HUI_SET_FILE_FORMAT, HUI_SET_METERING, HUI_SET_CREATIVE_LOOK
        };
        return k_cap[r];
    }
    if (tab == HUI_TAB_FOCUS) {
        static const hui_setting_id_t k_foc[5] = {
            HUI_SET_AF_MODE, HUI_SET_SUBJECT_REC, HUI_SET_FOCUS_AREA, HUI_SET_TRACKING_SENS, HUI_SET_PEAKING_LEVEL
        };
        return k_foc[r];
    }
    if (tab == HUI_TAB_VIDEO) {
        static const hui_setting_id_t k_vid[5] = {
            HUI_SET_VIDEO_RES, HUI_SET_VIDEO_FPS, HUI_SET_VIDEO_CODEC, HUI_SET_PICTURE_PROFILE, HUI_SET_STEADYSHOT
        };
        return k_vid[r];
    }
    static const hui_setting_id_t k_sys[5] = {
        HUI_SET_BRIGHTNESS, HUI_SET_SILENT_MODE, HUI_SET_GRID_LINES, HUI_SET_STORAGE_INFO, HUI_SET_PROFILES_MR
    };
    return k_sys[r];
}

/* ---- Shared Geometry & Mapping: Direct-Ring Exposure Deck ---- */

hui_rect_t hui_layout_dr_close(void) {
    hui_rect_t r = {HUI_WIDTH - 56, 0, 56, 40};
    return r;
}

hui_rect_t hui_layout_dr_barrel(int idx) {
    int i = hui_clampi(idx, 0, HUI_DR_BARRELS - 1);
    hui_rect_t r = {0, 44 + i * 86, HUI_WIDTH, 86};
    return r;
}

hui_rect_t hui_layout_dr_lock_btn(int idx) {
    hui_rect_t b = hui_layout_dr_barrel(idx);
    hui_rect_t r = {12, b.y + 16, 86, 54};
    return r;
}

hui_rect_t hui_layout_dr_scale_well(int idx) {
    hui_rect_t b = hui_layout_dr_barrel(idx);
    hui_rect_t r = {264, b.y + 10, 364, 66};
    return r;
}

hui_rect_t hui_layout_dr_bottom_pad(int idx) {
    int i = hui_clampi(idx, 0, 3);
    hui_rect_t r = {i * 160, 396, 160, 84};
    return r;
}

hui_setting_id_t hui_dr_barrel_setting(int idx) {
    static const hui_setting_id_t k_barrels[HUI_DR_BARRELS] = {
        HUI_SET_SHUTTER, HUI_SET_APERTURE, HUI_SET_ISO, HUI_SET_EV_COMP
    };
    return k_barrels[hui_clampi(idx, 0, HUI_DR_BARRELS - 1)];
}

/* ---- Shared Geometry & Mapping: Cinema Home Status Board ---- */

hui_rect_t hui_layout_ch_close(void) {
    hui_rect_t r = {HUI_WIDTH - 56, 0, 56, 42};
    return r;
}

hui_rect_t hui_layout_ch_tile(int idx) {
    int i = hui_clampi(idx, 0, HUI_CH_TILES - 1);
    int col = i % 3;
    int row = i / 3;
    int x0 = (col == 0) ? 0 : (col == 1 ? 213 : 427);
    int w  = (col == 1) ? 214 : 213;
    hui_rect_t r = {x0, 46 + row * 156, w, 156};
    return r;
}

hui_rect_t hui_layout_ch_tape_minus(void) {
    hui_rect_t r = {8, 396, 48, 72};
    return r;
}

hui_rect_t hui_layout_ch_tape_slot(int idx) {
    int i = hui_clampi(idx, 0, HUI_CH_TAPE_SLOTS - 1);
    hui_rect_t r = {62 + i * 88, 396, 84, 72};
    return r;
}

hui_rect_t hui_layout_ch_tape_plus(void) {
    hui_rect_t r = {502, 396, 48, 72};
    return r;
}

hui_rect_t hui_layout_ch_tape_pro(void) {
    hui_rect_t r = {556, 396, 76, 72};
    return r;
}

hui_setting_id_t hui_ch_tile_setting(int idx) {
    static const hui_setting_id_t k_cinema[HUI_CH_TILES] = {
        HUI_SET_VIDEO_FPS,
        HUI_SET_SHUTTER,
        HUI_SET_ISO,
        HUI_SET_WB_KELVIN,
        HUI_SET_SUBJECT_REC,
        HUI_SET_PICTURE_PROFILE
    };
    return k_cinema[hui_clampi(idx, 0, HUI_CH_TILES - 1)];
}

int hui_ch_get_tape_items(int tile_idx, hui_preset_item_t *out, int max_items) {
    if (!out || max_items <= 0) return 0;
    int n = max_items < HUI_CH_TAPE_SLOTS ? max_items : HUI_CH_TAPE_SLOTS;
    int t = hui_clampi(tile_idx, 0, HUI_CH_TILES - 1);

    if (t == 0) { /* FPS: 24p / 25p / 30p / 60p / 120p */
        static const hui_preset_item_t k_fps[5] = {
            {"24p", 0}, {"25p", 1}, {"30p", 2}, {"60p", 3}, {"120p", 4}
        };
        for (int i = 0; i < n; ++i) out[i] = k_fps[i];
        return n;
    }
    if (t == 1) { /* Shutter: 1/50, 1/60, 1/125, 1/250, 1/1000 */
        static const hui_preset_item_t k_ss[5] = {
            {"1/50", 32}, {"1/60", 33}, {"1/125", 36}, {"1/250", 39}, {"1/1000", 45}
        };
        for (int i = 0; i < n; ++i) out[i] = k_ss[i];
        return n;
    }
    if (t == 2) { /* EI / ISO: AUTO, 100 (LO), 500 (HI), 800, 2500 */
        static const hui_preset_item_t k_iso[5] = {
            {"AUTO", 0}, {"100", 4}, {"500", 11}, {"800", 13}, {"2500", 18}
        };
        for (int i = 0; i < n; ++i) out[i] = k_iso[i];
        return n;
    }
    if (t == 3) { /* WB Kelvin: 3200K, 4300K, 5600K, 6500K, 7500K */
        static const hui_preset_item_t k_wb[5] = {
            {"3200K", 7}, {"4300K", 18}, {"5600K", 31}, {"6500K", 40}, {"7500K", 50}
        };
        for (int i = 0; i < n; ++i) out[i] = k_wb[i];
        return n;
    }
    if (t == 4) { /* Subject Rec: Auto, Human, Animal, Bird, Off */
        static const hui_preset_item_t k_sub[5] = {
            {"Auto", 1}, {"Human", 2}, {"Animal", 3}, {"Bird", 4}, {"Off", 0}
        };
        for (int i = 0; i < n; ++i) out[i] = k_sub[i];
        return n;
    }
    /* Look / Picture Profile: Off, S-Log3, S-Cine, HLG, LUT */
    static const hui_preset_item_t k_pp[5] = {
        {"Off", 0}, {"S-Log3", 1}, {"S-Cine", 2}, {"HLG", 3}, {"LUT", 4}
    };
    for (int i = 0; i < n; ++i) out[i] = k_pp[i];
    return n;
}

/* ---- Engraved Mechanical Vernier Renderer (shared by Direct Rings & Right-Thumb Scrub) ---- */

static void draw_inline_vernier(hui_surface_t *s, hui_rect_t well,
                                const hui_state_t *st, hui_setting_id_t sid,
                                bool lit, bool dimmed_auto, bool show_labels,
                                const hui_theme_colors_t *pal) {
    if (sid == HUI_SET_WHITE_BALANCE) sid = HUI_SET_WB_KELVIN;
    int cnt = hui_setting_count(sid);
    int cur = hui_clampi(hui_setting_get(st, sid), 0, cnt > 0 ? cnt - 1 : 0);

    int rad = pal->card_radius > 4 ? 4 : pal->card_radius;
    hui_draw_panel(s, well, rad, pal->surface_well,
                   lit ? pal->accent : pal->border, lit ? 1.5f : 1.0f);

    hui_rect_t inner = {well.x + 2, well.y + 2, well.w - 4, well.h - 4};
    hui_set_clip(s, inner);

    int cx = well.x + well.w / 2;
    int step_px = (cnt <= 12) ? 28 : (show_labels ? 24 : 18);
    int base_y = well.y + well.h - 10;

    int iso_lo = 4, iso_hi = 11;
    if (sid == HUI_SET_ISO) hui_iso_dual_gain_indices(st, &iso_lo, &iso_hi);

    if (cnt > 1) {
        int half_vis = (well.w / 2) / step_px + 2;
        for (int delta = -half_vis; delta <= half_vis; ++delta) {
            int idx = cur + delta;
            if (idx < 0 || idx >= cnt) continue;
            int tx = cx + delta * step_px;
            bool is_base = (sid == HUI_SET_ISO && (idx == iso_lo || idx == iso_hi));
            bool is_mid  = (sid == HUI_SET_ISO && idx > iso_lo && idx < iso_hi);
            bool major = is_base || (((cnt <= 10) || hui_setting_is_major_tick(sid, idx)) && !is_mid);
            int th = is_base ? (show_labels ? 24 : 18) :
                     is_mid  ? (show_labels ? 8 : 6) :
                     major   ? (show_labels ? 22 : 16) : (show_labels ? 12 : 9);
            uint32_t tcol = (delta == 0)
                ? (dimmed_auto ? pal->text_tertiary : (is_base ? pal->teal : pal->accent))
                : is_base ? pal->teal
                : is_mid  ? pal->border
                : (major ? (dimmed_auto ? pal->border_bright : pal->text_second)
                         : pal->border_bright);
            hui_vline(s, tx, base_y - th, th, tcol);

            int dx_c = tx - cx;
            if (dx_c < 0) dx_c = -dx_c;
            if (show_labels && (major || is_base) && dx_c >= 30 && (tx > well.x + 30) && (tx < well.x + well.w - 30)) {
                int stride = hui_setting_major_stride(sid);
                if (stride <= 1 && !is_base && (delta % 2) != 0) continue;
                char lbl[16];
                hui_setting_format_index(sid, idx, lbl, (int)sizeof(lbl));
                hui_rect_t lr = {tx - 34, well.y + 5, 68, 18};
                hui_draw_text_aligned(s, HUI_FONT_LABEL, lr, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                      is_base ? pal->teal : (dimmed_auto ? pal->text_tertiary : pal->text_second), lbl, 0);
            }
        }
    }

    /* Center fixed mechanical needle + top caret */
    uint32_t needle = dimmed_auto ? pal->text_tertiary : pal->accent;
    hui_rect_t nbar = {cx - 1, well.y + 4, 2, well.h - 8};
    hui_fill_rect(s, nbar, needle);
    hui_rect_t cap1 = {cx - 5, well.y + 2, 10, 3};
    hui_rect_t cap2 = {cx - 3, well.y + 5, 6, 2};
    hui_fill_rect(s, cap1, needle);
    hui_fill_rect(s, cap2, needle);

    hui_reset_clip(s);
}

/* ---- Layout 1 Renderer: Right-Thumb Telephoto Deck ---- */

static void render_layout_right_thumb(hui_surface_t *s, const hui_state_t *st, const hui_theme_colors_t *pal) {
    /* Left 60% (x=0..383) stays LIVE VIEW! Draw only a whisper-quiet viewfinder readout strip. */
    uint32_t hud_bg = (pal->bg_chrome & 0x00FFFFFFu) | 0xCC000000u;
    hui_rect_t top_pill = {12, 12, 232, 28};
    hui_draw_panel(s, top_pill, pal->card_radius > 4 ? 4 : 0, hud_bg, pal->border, 1.0f);
    char vf_top[48];
    hui_str_copy(vf_top, (int)sizeof(vf_top), hui_shoot_mode_str(st->cam.shoot_mode));
    hui_str_cat(vf_top, (int)sizeof(vf_top), " · ");
    char af_s[16], drv_s[16];
    hui_setting_format_value(st, HUI_SET_AF_MODE, af_s, (int)sizeof(af_s));
    hui_setting_format_value(st, HUI_SET_DRIVE_MODE, drv_s, (int)sizeof(drv_s));
    hui_str_cat(vf_top, (int)sizeof(vf_top), af_s);
    hui_str_cat(vf_top, (int)sizeof(vf_top), " · ");
    hui_str_cat(vf_top, (int)sizeof(vf_top), drv_s);
    hui_rect_t top_txt = {top_pill.x + 10, top_pill.y, top_pill.w - 20, top_pill.h};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, top_txt, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_primary, vf_top, 0);

    /* Bottom-left quiet exposure summary over live view */
    hui_rect_t bot_pill = {12, 440, 296, 28};
    hui_draw_panel(s, bot_pill, pal->card_radius > 4 ? 4 : 0, hud_bg, pal->border, 1.0f);
    char ss_s[16], ap_s[16], iso_s[16], vf_bot[64];
    hui_setting_format_value(st, HUI_SET_SHUTTER, ss_s, (int)sizeof(ss_s));
    hui_setting_format_value(st, HUI_SET_APERTURE, ap_s, (int)sizeof(ap_s));
    hui_setting_format_value(st, HUI_SET_ISO, iso_s, (int)sizeof(iso_s));
    hui_str_copy(vf_bot, (int)sizeof(vf_bot), ss_s);
    hui_str_cat(vf_bot, (int)sizeof(vf_bot), "   ");
    hui_str_cat(vf_bot, (int)sizeof(vf_bot), ap_s);
    hui_str_cat(vf_bot, (int)sizeof(vf_bot), "   ISO ");
    hui_str_cat(vf_bot, (int)sizeof(vf_bot), iso_s);
    hui_rect_t bot_txt = {bot_pill.x + 10, bot_pill.y, bot_pill.w - 20, bot_pill.h};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, bot_txt, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_primary, vf_bot, 0);

    /* Right-thumb panel backdrop (x = 384..639) */
    hui_rect_t panel = {HUI_RT_DOCK_X, 0, HUI_RT_DOCK_W, HUI_HEIGHT};
    hui_fill_rect(s, panel, pal->bg_canvas);
    hui_vline(s, HUI_RT_DOCK_X, 0, HUI_HEIGHT, pal->border_bright);

    /* Top compact 4-tab bar + Close X */
    static const char *const k_rt_tabs[4] = {"EXP", "CAP", "AF", "VID"};
    for (int i = 0; i < 4; ++i) {
        hui_rect_t tr = hui_layout_rt_tab(i);
        bool active = ((int)st->active_tab == i);
        if (active) {
            hui_fill_rect(s, tr, pal->surface_focus);
            hui_rect_t bar = {tr.x + 6, tr.y + tr.h - 2, tr.w - 12, 2};
            hui_fill_rect(s, bar, pal->accent);
        }
        hui_draw_text_aligned(s, HUI_FONT_LABEL, tr, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                              active ? pal->text_primary : pal->text_tertiary, k_rt_tabs[i], 0);
    }
    hui_rect_t cl = hui_layout_rt_close();
    hui_vline(s, cl.x, 8, cl.h - 16, pal->border);
    hui_draw_icon(s, HUI_ICON_CLOSE, cl.x + cl.w / 2, cl.y + cl.h / 2, 13, pal->text_second);
    hui_hline(s, HUI_RT_DOCK_X, 42, HUI_RT_DOCK_W, pal->border);

    /* 5 Stacked Right-Thumb Control Rows */
    int fi = hui_clampi(st->focused_tile, 0, HUI_RT_ROWS - 1);
    for (int i = 0; i < HUI_RT_ROWS; ++i) {
        hui_rect_t r = hui_layout_rt_row(i);
        hui_setting_id_t sid = hui_rt_row_setting(st, i);
        bool focused = (i == fi);

        hui_rect_t box = {r.x + 4, r.y + 2, r.w - 8, r.h - 4};
        draw_card_box_state(s, box, focused ? pal->surface_focus : pal->surface, focused, true, pal);

        hui_rect_t lbl_r = {box.x + 12, box.y + 8, box.w - 50, 18};
        hui_draw_text_aligned(s, HUI_FONT_LABEL, lbl_r, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              focused ? pal->accent : pal->text_tertiary, hui_setting_title(sid), 0);

        char val[32];
        hui_setting_format_value(st, sid, val, (int)sizeof(val));
        hui_rect_t val_r = {box.x + 12, box.y + 28, box.w - 50, 32};
        hui_draw_text_fit(s, HUI_FONT_VALUE_MD, HUI_FONT_BODY, val_r, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_primary, val, 0);

        /* Right-edge chevron to open full L2/L3 picker */
        hui_rect_t chv_r = {box.x + box.w - 34, box.y, 30, box.h};
        hui_draw_text_aligned(s, HUI_FONT_VALUE_MD, chv_r, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                              focused ? pal->accent : pal->text_tertiary, "›", 0);

        /* Subtle scale progress hairline inside scale rows (inset clear of reticle corners) */
        if (hui_setting_is_scale(sid)) {
            float n01 = setting_norm01(st, sid);
            int bw = box.w - 36;
            hui_rect_t trk = {box.x + 18, box.y + box.h - 7, bw, 2};
            hui_fill_rect(s, trk, pal->border);
            int fw = (int)((float)bw * n01);
            if (fw < 2) fw = 2;
            hui_rect_t fill = {box.x + 18, box.y + box.h - 7, fw, 2};
            hui_fill_rect(s, fill, focused ? pal->accent : pal->text_tertiary);
        }
    }

    /* Bottom Right-Thumb Scrub Bar for focused row */
    hui_hline(s, HUI_RT_DOCK_X, 406, HUI_RT_DOCK_W, pal->border);
    hui_setting_id_t cur_sid = hui_rt_row_setting(st, fi);
    hui_rect_t shdr = {HUI_RT_DOCK_X + 10, 410, HUI_RT_DOCK_W - 20, 16};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, shdr, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_second, hui_setting_title(cur_sid), 0);
    hui_draw_text_aligned(s, HUI_FONT_LABEL, shdr, HUI_ALIGN_RIGHT, HUI_VALIGN_MIDDLE,
                          pal->text_tertiary, "SCRUB / DIAL", 0);

    hui_rect_t mbtn = hui_layout_rt_scrub_minus();
    hui_rect_t trk  = hui_layout_rt_scrub_track();
    hui_rect_t pbtn = hui_layout_rt_scrub_plus();
    int br = pal->card_radius > 4 ? 4 : pal->card_radius;
    hui_draw_panel(s, mbtn, br, pal->surface_lift, pal->border_bright, 1.0f);
    hui_draw_text_aligned(s, HUI_FONT_VALUE_MD, mbtn, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          pal->text_primary, "‹", 0);
    hui_draw_panel(s, pbtn, br, pal->surface_lift, pal->border_bright, 1.0f);
    hui_draw_text_aligned(s, HUI_FONT_VALUE_MD, pbtn, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          pal->text_primary, "›", 0);

    draw_inline_vernier(s, trk, st, cur_sid, st->root_drag_active, false, false, pal);
}

/* ---- Layout 2 Renderer: Direct-Ring Exposure Deck (Leica SL / Hasselblad Barrel Lock) ---- */

static bool dr_barrel_is_auto(const hui_state_t *st, int idx) {
    if (idx == 0) return (st->cam.shoot_mode == HUI_MODE_A || st->cam.shoot_mode == HUI_MODE_P);
    if (idx == 1) return (st->cam.shoot_mode == HUI_MODE_S || st->cam.shoot_mode == HUI_MODE_P);
    if (idx == 2) return (st->cam.iso_idx == 0);
    return false;
}

static void render_layout_direct_rings(hui_surface_t *s, const hui_state_t *st, const hui_theme_colors_t *pal) {
    /* Top minimal telemetry header */
    hui_rect_t hdr = {0, 0, HUI_WIDTH, 40};
    hui_fill_rect(s, hdr, pal->bg_chrome);
    hui_hline(s, 0, 40, HUI_WIDTH, pal->border);

    const char *mode_txt = "MANUAL";
    if (st->cam.shoot_mode == HUI_MODE_MOVIE) mode_txt = "MOVIE";
    else if (st->cam.shoot_mode == HUI_MODE_P) mode_txt = "PROGRAM";
    else if (st->cam.shoot_mode == HUI_MODE_A) mode_txt = "A-PRIO";
    else if (st->cam.shoot_mode == HUI_MODE_S) mode_txt = "S-PRIO";
    else if (st->cam.iso_idx == 0) mode_txt = "M · AUTO ISO";

    hui_rect_t mb = {12, 6, 136, 28};
    int rad = pal->card_radius > 4 ? 4 : pal->card_radius;
    hui_draw_panel(s, mb, rad, pal->accent, pal->accent, 1.0f);
    hui_draw_text_aligned(s, HUI_FONT_LABEL, mb, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          theme_accent_ink(pal), mode_txt, 0);

    char lens_bat[64];
    hui_str_copy(lens_bat, (int)sizeof(lens_bat), st->cam.lens_name);
    hui_str_cat(lens_bat, (int)sizeof(lens_bat), "   ·   ");
    char bs[12];
    hui_int_to_str(st->cam.battery_pct, bs, (int)sizeof(bs));
    hui_str_cat(lens_bat, (int)sizeof(lens_bat), bs);
    hui_str_cat(lens_bat, (int)sizeof(lens_bat), "%");
    hui_rect_t lb_r = {160, 0, 416, 40};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, lb_r, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_second, lens_bat, 0);

    hui_rect_t cl = hui_layout_dr_close();
    hui_vline(s, cl.x, 8, 24, pal->border);
    hui_draw_icon(s, HUI_ICON_CLOSE, cl.x + cl.w / 2, cl.y + cl.h / 2, 13, pal->text_second);

    /* 4 Giant Engraved Mechanical Barrels */
    static const char *const k_ring_lbl[HUI_DR_BARRELS] = {"SHUTTER", "APERTURE", "ISO", "EV COMP"};
    int fi = hui_clampi(st->focused_tile, 0, 7);

    for (int i = 0; i < HUI_DR_BARRELS; ++i) {
        hui_rect_t row = hui_layout_dr_barrel(i);
        hui_setting_id_t sid = hui_dr_barrel_setting(i);
        bool focused = (fi == i);
        bool is_auto = dr_barrel_is_auto(st, i);

        hui_fill_rect(s, row, focused ? pal->surface_focus : pal->surface);
        hui_hline(s, 0, row.y + row.h - 1, HUI_WIDTH, pal->border);
        if (focused) {
            hui_rect_t lbar = {0, row.y, 3, row.h - 1};
            hui_fill_rect(s, lbar, pal->accent);
        }

        /* Left LOCK / AUTO (or 0.0 reset for EV) tactile toggle pill */
        hui_rect_t lbtn = hui_layout_dr_lock_btn(i);
        if (i < 3) {
            uint32_t bg = is_auto ? pal->amber_bg : pal->surface_well;
            uint32_t bd = is_auto ? pal->amber : (focused ? pal->accent : pal->border_bright);
            uint32_t tc = is_auto ? pal->amber : pal->text_primary;
            hui_draw_panel(s, lbtn, rad, bg, bd, 1.2f);
            hui_fill_circle(s, (float)(lbtn.x + 16), (float)(lbtn.y + lbtn.h / 2), 3.5f,
                            is_auto ? pal->amber : pal->accent);
            hui_rect_t lt = {lbtn.x + 22, lbtn.y, lbtn.w - 26, lbtn.h};
            hui_draw_text_aligned(s, HUI_FONT_LABEL, lt, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  tc, is_auto ? "AUTO" : "LOCK", 0);
        } else {
            bool nonzero = (st->cam.ev_idx != 15);
            hui_draw_panel(s, lbtn, rad, nonzero ? pal->surface_lift : pal->surface_well,
                           nonzero ? pal->border_bright : pal->border, 1.0f);
            hui_draw_text_aligned(s, HUI_FONT_LABEL, lbtn, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                                  nonzero ? pal->text_primary : pal->text_tertiary, "ZERO", 0);
        }

        /* Center Value Readout */
        hui_rect_t lbl_r = {110, row.y + 12, 144, 18};
        hui_draw_text_aligned(s, HUI_FONT_LABEL, lbl_r, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              focused ? pal->accent : pal->text_tertiary, k_ring_lbl[i], 0);
        char val[32];
        hui_setting_format_value(st, sid, val, (int)sizeof(val));
        hui_rect_t val_r = {110, row.y + 32, 146, 40};
        hui_draw_text_fit(s, HUI_FONT_VALUE_MD, HUI_FONT_BODY, val_r, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          is_auto ? pal->amber : pal->text_primary, val, 0);

        /* Right Engraved Vernier Barrel */
        hui_rect_t well = hui_layout_dr_scale_well(i);
        draw_inline_vernier(s, well, st, sid, focused, is_auto, true, pal);
    }

    /* Bottom 4 Direct Utility Pads */
    hui_hline(s, 0, 394, HUI_WIDTH, pal->border_bright);
    static const char *const k_pad_lbl[4] = {"WHITE BAL", "AF MODE", "DRIVE", "ALL MENUS"};
    for (int i = 0; i < 4; ++i) {
        hui_rect_t pr = hui_layout_dr_bottom_pad(i);
        bool focused = (fi == 4 + i);
        hui_rect_t box = {pr.x + 4, pr.y + 6, pr.w - 8, pr.h - 12};
        draw_card_box_state(s, box, focused ? pal->surface_focus : pal->surface, focused, false, pal);

        hui_rect_t lr = {box.x + 12, box.y + 10, box.w - 24, 18};
        hui_draw_text_aligned(s, HUI_FONT_LABEL, lr, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              focused ? pal->accent : pal->text_tertiary, k_pad_lbl[i], 0);

        char pv[32];
        if (i == 0)      hui_setting_format_value(st, HUI_SET_WHITE_BALANCE, pv, (int)sizeof(pv));
        else if (i == 1) hui_setting_format_value(st, HUI_SET_AF_MODE, pv, (int)sizeof(pv));
        else if (i == 2) hui_setting_format_value(st, HUI_SET_DRIVE_MODE, pv, (int)sizeof(pv));
        else             hui_str_copy(pv, (int)sizeof(pv), "HUB ›");

        hui_rect_t vr = {box.x + 12, box.y + 30, box.w - 24, 34};
        hui_draw_text_fit(s, HUI_FONT_BODY, HUI_FONT_LABEL, vr, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_primary, pv, 0);
    }
}

/* ---- Layout 3 Renderer: Cinema Home Status Board (ARRI / RED Home + Bottom Tape) ---- */

static void render_layout_cinema_home(hui_surface_t *s, const hui_state_t *st, const hui_theme_colors_t *pal) {
    /* Top Cinema Status Bar */
    hui_rect_t hdr = {0, 0, HUI_WIDTH, 42};
    hui_fill_rect(s, hdr, pal->bg_chrome);
    hui_hline(s, 0, 42, HUI_WIDTH, pal->border);

    char fmt_s[64], res_s[16], cod_s[16], pp_s[20];
    hui_setting_format_value(st, HUI_SET_VIDEO_RES, res_s, (int)sizeof(res_s));
    hui_setting_format_value(st, HUI_SET_VIDEO_CODEC, cod_s, (int)sizeof(cod_s));
    hui_setting_format_value(st, HUI_SET_PICTURE_PROFILE, pp_s, (int)sizeof(pp_s));
    hui_str_copy(fmt_s, (int)sizeof(fmt_s), res_s);
    hui_str_cat(fmt_s, (int)sizeof(fmt_s), " · ");
    hui_str_cat(fmt_s, (int)sizeof(fmt_s), cod_s);
    hui_str_cat(fmt_s, (int)sizeof(fmt_s), " · ");
    hui_str_cat(fmt_s, (int)sizeof(fmt_s), pp_s);
    hui_rect_t fl = {14, 0, 360, 42};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, fl, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->text_primary, fmt_s, 0);

    char stat_s[48], m_s[12], b_s[12];
    hui_int_to_str(st->cam.slot[0].rem_video_min, m_s, (int)sizeof(m_s));
    hui_int_to_str(st->cam.battery_pct, b_s, (int)sizeof(b_s));
    hui_str_copy(stat_s, (int)sizeof(stat_s), "CF-A ");
    hui_str_cat(stat_s, (int)sizeof(stat_s), m_s);
    hui_str_cat(stat_s, (int)sizeof(stat_s), "m  ·  ");
    hui_str_cat(stat_s, (int)sizeof(stat_s), b_s);
    hui_str_cat(stat_s, (int)sizeof(stat_s), "%");
    hui_rect_t sr = {380, 0, 196, 42};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, sr, HUI_ALIGN_RIGHT, HUI_VALIGN_MIDDLE,
                          pal->text_second, stat_s, 0);

    hui_rect_t cl = hui_layout_ch_close();
    hui_vline(s, cl.x, 9, 24, pal->border);
    hui_draw_icon(s, HUI_ICON_CLOSE, cl.x + cl.w / 2, cl.y + cl.h / 2, 13, pal->text_second);

    /* Main 2x3 Giant Arm's-Length Cinema Status Tiles */
    static const char *const k_ch_lbl[HUI_CH_TILES] = {
        "FPS", "SHUTTER", "EI / ISO", "WHITE BAL", "AF / SUBJECT", "LOOK / LOG"
    };
    int fi = hui_clampi(st->focused_tile, 0, HUI_CH_TILES - 1);

    for (int i = 0; i < HUI_CH_TILES; ++i) {
        hui_rect_t tr = hui_layout_ch_tile(i);
        hui_setting_id_t sid = hui_ch_tile_setting(i);
        bool focused = (i == fi);

        int ins = pal->tile_inset > 0 ? pal->tile_inset : 2;
        hui_rect_t box = {tr.x + ins, tr.y + ins, tr.w - ins * 2, tr.h - ins * 2};
        draw_card_box_state(s, box, focused ? pal->surface_focus : pal->surface, focused, true, pal);

        hui_rect_t lbl_r = {box.x + 14, box.y + 12, box.w - 28, 20};
        hui_draw_text_aligned(s, HUI_FONT_LABEL, lbl_r, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                              focused ? pal->accent : pal->text_tertiary, k_ch_lbl[i], 0);

        char val[32];
        hui_setting_format_value(st, sid, val, (int)sizeof(val));
        hui_rect_t val_r = {box.x + 12, box.y + 42, box.w - 24, 62};
        hui_draw_text_fit(s, HUI_FONT_VALUE_LG, HUI_FONT_VALUE_MD, val_r,
                          pal->center_tiles ? HUI_ALIGN_CENTER : HUI_ALIGN_LEFT,
                          HUI_VALIGN_MIDDLE, pal->text_primary, val, 0);

        /* Contextual secondary telemetry line */
        char sub[32];
        sub[0] = '\0';
        if (i == 0) {
            hui_setting_format_value(st, HUI_SET_VIDEO_RES, sub, (int)sizeof(sub));
        } else if (i == 1) {
            if (st->cam.shutter_idx == 32 && st->cam.video_fps_idx == 0) hui_str_copy(sub, (int)sizeof(sub), "180° · 24p SYNC");
            else if (st->cam.shutter_idx == 33 && st->cam.video_fps_idx == 2) hui_str_copy(sub, (int)sizeof(sub), "180° · 30p SYNC");
            else if (st->cam.shutter_idx == 36 && st->cam.video_fps_idx == 3) hui_str_copy(sub, (int)sizeof(sub), "180° · 60p SYNC");
            else hui_setting_format_value(st, HUI_SET_APERTURE, sub, (int)sizeof(sub));
        } else if (i == 2) {
            int lo = 4, hi = 11;
            hui_iso_dual_gain_indices(st, &lo, &hi);
            if (st->cam.iso_idx == lo) hui_str_copy(sub, (int)sizeof(sub), "DUAL GAIN LO");
            else if (st->cam.iso_idx == hi) hui_str_copy(sub, (int)sizeof(sub), "DUAL GAIN HI");
            else if (hui_iso_is_between_dual_gain(st, st->cam.iso_idx)) hui_str_copy(sub, (int)sizeof(sub), "BETWEEN GAIN");
            else hui_str_copy(sub, (int)sizeof(sub), "CINE EI");
        } else if (i == 3) {
            hui_format_wb_shift(st, sub, (int)sizeof(sub));
        } else if (i == 4) {
            hui_setting_format_value(st, HUI_SET_AF_MODE, sub, (int)sizeof(sub));
        } else {
            hui_setting_format_value(st, HUI_SET_STEADYSHOT, sub, (int)sizeof(sub));
        }
        int ch_lo = 4, ch_hi = 11;
        hui_iso_dual_gain_indices(st, &ch_lo, &ch_hi);
        uint32_t sub_col = (i == 2 && (st->cam.iso_idx == ch_lo || st->cam.iso_idx == ch_hi))
            ? pal->teal : pal->text_second;
        hui_rect_t sub_r = {box.x + 14, box.y + box.h - 32, box.w - 28, 22};
        hui_draw_text_aligned(s, HUI_FONT_LABEL, sub_r,
                              pal->center_tiles ? HUI_ALIGN_CENTER : HUI_ALIGN_LEFT,
                              HUI_VALIGN_MIDDLE, sub_col, sub, 0);
    }

    /* Bottom Always-Ready Inline 1-Tap Picker Tape */
    hui_rect_t tape_bg = {0, 362, HUI_WIDTH, HUI_HEIGHT - 362};
    hui_fill_rect(s, tape_bg, pal->bg_chrome);
    hui_hline(s, 0, 362, HUI_WIDTH, pal->border_bright);

    hui_setting_id_t active_sid = hui_ch_tile_setting(fi);
    char thdr[48];
    hui_str_copy(thdr, (int)sizeof(thdr), "TAPE · ");
    hui_str_cat(thdr, (int)sizeof(thdr), k_ch_lbl[fi]);
    hui_rect_t th_l = {12, 368, 280, 22};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, th_l, HUI_ALIGN_LEFT, HUI_VALIGN_MIDDLE,
                          pal->accent, thdr, 0);
    hui_rect_t th_r = {300, 368, 328, 22};
    hui_draw_text_aligned(s, HUI_FONT_LABEL, th_r, HUI_ALIGN_RIGHT, HUI_VALIGN_MIDDLE,
                          pal->text_tertiary, "1-TAP COMMIT · DIAL TO STEP", 0);

    int br = pal->card_radius > 4 ? 4 : pal->card_radius;
    hui_rect_t mbtn = hui_layout_ch_tape_minus();
    hui_rect_t pbtn = hui_layout_ch_tape_plus();
    hui_rect_t prob = hui_layout_ch_tape_pro();
    hui_draw_panel(s, mbtn, br, pal->surface_lift, pal->border_bright, 1.0f);
    hui_draw_text_aligned(s, HUI_FONT_VALUE_MD, mbtn, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          pal->text_primary, "‹", 0);
    hui_draw_panel(s, pbtn, br, pal->surface_lift, pal->border_bright, 1.0f);
    hui_draw_text_aligned(s, HUI_FONT_VALUE_MD, pbtn, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          pal->text_primary, "›", 0);
    hui_draw_panel(s, prob, br, pal->surface_focus, pal->border_bright, 1.0f);
    hui_draw_text_aligned(s, HUI_FONT_LABEL, prob, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                          pal->text_primary, "PRO ›", 0);

    hui_preset_item_t items[HUI_CH_TAPE_SLOTS];
    int cnt = hui_ch_get_tape_items(fi, items, HUI_CH_TAPE_SLOTS);
    int cur_val = hui_setting_get(st, active_sid);
    for (int i = 0; i < cnt; ++i) {
        hui_rect_t sr2 = hui_layout_ch_tape_slot(i);
        bool match = (cur_val == items[i].value_idx);
        if (match) {
            hui_draw_panel(s, sr2, br, pal->accent, pal->accent, 1.5f);
            hui_draw_text_fit(s, HUI_FONT_BODY, HUI_FONT_LABEL, sr2, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                              theme_accent_ink(pal), items[i].label, 0);
        } else {
            hui_draw_panel(s, sr2, br, pal->surface, pal->border_bright, 1.0f);
            hui_draw_text_fit(s, HUI_FONT_BODY, HUI_FONT_LABEL, sr2, HUI_ALIGN_CENTER, HUI_VALIGN_MIDDLE,
                              pal->text_primary, items[i].label, 0);
        }
    }
}

/* ---- Main Frame Render Entrypoints ---- */

static void render_remote_and_tap_feedback(hui_surface_t *s, const hui_state_t *st,
                                           const hui_theme_colors_t *pal) {
    if (!s || !st || !pal) return;

    /* 1. Razor-thin 2px remote sync status hairline at very top of 640x480 screen */
    if (st->remote_active) {
        bool any_pending = (st->remote_pending_lo != 0 || st->remote_pending_hi != 0);
        if (!st->remote_connected) {
            hui_rect_t bar = {0, 0, HUI_WIDTH, 2};
            hui_fill_rect(s, bar, pal->red);
        } else if (any_pending) {
            int seg_w = 180;
            int pos = (int)((st->remote_anim_tick * 24u) % (uint32_t)(HUI_WIDTH + seg_w)) - seg_w;
            hui_rect_t bg = {0, 0, HUI_WIDTH, 2};
            hui_fill_rect(s, bg, (pal->amber & 0x00FFFFFFu) | 0x44000000u);
            hui_rect_t bar = {pos, 0, seg_w, 2};
            hui_fill_rect(s, bar, pal->amber);
        } else if (st->remote_ack_ticks > 0) {
            uint32_t a = (uint32_t)(st->remote_ack_ticks * 40);
            if (a > 240) a = 240;
            hui_rect_t bar = {0, 0, HUI_WIDTH, 2};
            hui_fill_rect(s, bar, (pal->green & 0x00FFFFFFu) | (a << 24));
        }
    }

    /* 2. Crisp VoidSony architectural reticle pulse on click/tap (instant 0ms feedback) */
    if (st->tap_flash_ticks > 0) {
        int step = 7 - st->tap_flash_ticks; /* 1..6 */
        int half = 8 + step * 3;
        int arm  = 6;
        uint32_t alpha = (uint32_t)(st->tap_flash_ticks * 38);
        if (alpha > 220) alpha = 220;
        uint32_t col = (pal->accent & 0x00FFFFFFu) | (alpha << 24);
        int x0 = st->tap_flash_x - half;
        int y0 = st->tap_flash_y - half;
        int x1 = st->tap_flash_x + half;
        int y1 = st->tap_flash_y + half;
        /* 4 precision reticle corner brackets (zero bubbly circles!) */
        hui_hline(s, x0, y0, arm, col);          hui_vline(s, x0, y0, arm, col);
        hui_hline(s, x1 - arm, y0, arm, col);    hui_vline(s, x1, y0, arm, col);
        hui_hline(s, x0, y1, arm, col);          hui_vline(s, x0, y1 - arm, arm, col);
        hui_hline(s, x1 - arm, y1, arm, col);    hui_vline(s, x1, y1 - arm, arm, col);
    }
}

void hui_render_clipped(const hui_state_t *st, hui_pixel_t *fb_argb8888, hui_rect_t dirty_r) {
    if (!st || !fb_argb8888) return;

    hui_surface_t surf;
    hui_surface_init(&surf, fb_argb8888, HUI_WIDTH, HUI_HEIGHT);

    if (!st->overlay_open) {
        hui_clear(&surf, 0x00000000u);
        return;
    }

    hui_set_clip(&surf, dirty_r);
    if (surf.clip.w <= 0 || surf.clip.h <= 0) return;

    const hui_theme_colors_t *pal = hui_theme_palette((hui_theme_t)st->cam.theme_idx);
    bool keep_live_left = (st->modal == HUI_MODAL_NONE &&
                           st->cam.layout_idx == HUI_LAYOUT_RIGHT_THUMB);

    if (!keep_live_left) {
        if (surf.clip.x == 0 && surf.clip.y == 0 && surf.clip.w == HUI_WIDTH && surf.clip.h == HUI_HEIGHT) {
            hui_clear(&surf, pal->bg_canvas);
        } else {
            hui_fill_rect(&surf, surf.clip, pal->bg_canvas);
        }
    }

    if (st->modal == HUI_MODAL_PICKER_SCALE) {
        render_picker_scale(&surf, st, pal);
    } else if (st->modal == HUI_MODAL_PICKER_OPTIONS) {
        render_picker_options(&surf, st, pal);
    } else if (st->modal == HUI_MODAL_STORAGE_RO) {
        render_storage_readonly_modal(&surf, st, pal);
    } else if (st->modal == HUI_MODAL_L3_SHEET) {
        render_l3_sheet(&surf, st, pal);
    } else if (st->modal == HUI_MODAL_PROFILES) {
        render_profiles_modal(&surf, st, pal);
    } else if (st->modal == HUI_MODAL_FIND) {
        render_find_modal(&surf, st, pal);
    } else if (st->modal == HUI_MODAL_HUB) {
        render_hub_modal(&surf, st, pal);
    } else if (st->cam.layout_idx == HUI_LAYOUT_RIGHT_THUMB) {
        render_layout_right_thumb(&surf, st, pal);
    } else if (st->cam.layout_idx == HUI_LAYOUT_DIRECT_RINGS) {
        render_layout_direct_rings(&surf, st, pal);
    } else if (st->cam.layout_idx == HUI_LAYOUT_CINEMA_HOME) {
        render_layout_cinema_home(&surf, st, pal);
    } else {
        hui_rect_t c = surf.clip;
        for (int i = 0; i < 6; ++i) {
            if (rects_overlap(hui_layout_tile(st->active_tab, i), c)) {
                render_tile(&surf, st, st->active_tab, i, pal);
            }
        }
        if (st->active_tab == HUI_TAB_SYSTEM &&
            rects_overlap(hui_layout_system_exit_btn(), c)) {
            render_system_action_strip(&surf, st, pal);
        }
        if (c.y + c.h > HUI_DOCK_Y) {
            render_l1_thumb_bar(&surf, st, pal);
        }
    }
    render_remote_and_tap_feedback(&surf, st, pal);
}

void hui_render(const hui_state_t *st, hui_pixel_t *fb_argb8888) {
    hui_rect_t full = {0, 0, HUI_WIDTH, HUI_HEIGHT};
    hui_render_clipped(st, fb_argb8888, full);
}
