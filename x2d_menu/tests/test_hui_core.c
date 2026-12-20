#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "hui_types.h"
#include "hui_backend.h"
#include "hui_state.h"
#include "hui_render.h"
#include "hui_input.h"

static int g_pass = 0;
static int g_fail = 0;

#define ASSERT_TRUE(cond) do { \
    if (cond) { g_pass++; } \
    else { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
        g_fail++; \
    } \
} while (0)

#define ASSERT_EQ(a, b) do { \
    int _a = (int)(a), _b = (int)(b); \
    if (_a == _b) { g_pass++; } \
    else { \
        fprintf(stderr, "FAIL [%s:%d]: %s (%d) != %s (%d)\n", __FILE__, __LINE__, #a, _a, #b, _b); \
        g_fail++; \
    } \
} while (0)

#define ASSERT_STR_EQ(a, b) do { \
    if (strcmp((a), (b)) == 0) { g_pass++; } \
    else { \
        fprintf(stderr, "FAIL [%s:%d]: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b)); \
        g_fail++; \
    } \
} while (0)

typedef struct {
    int  sync_calls;
    int  apply_calls;
    hui_setting_id_t last_setting;
    int  last_value;
    int  toggle_calls;
    bool last_open;
    int  exit_stock_calls;
} mock_ctx_t;

static void mock_sync(void *ctx, hui_camera_state_t *out) {
    mock_ctx_t *m = (mock_ctx_t *)ctx;
    m->sync_calls++;
    (void)out;
}

static bool mock_apply(void *ctx, hui_setting_id_t id, int val) {
    mock_ctx_t *m = (mock_ctx_t *)ctx;
    m->apply_calls++;
    m->last_setting = id;
    m->last_value = val;
    return true;
}

static void mock_toggle(void *ctx, bool open) {
    mock_ctx_t *m = (mock_ctx_t *)ctx;
    m->toggle_calls++;
    m->last_open = open;
}

static void mock_exit_stock(void *ctx) {
    mock_ctx_t *m = (mock_ctx_t *)ctx;
    m->exit_stock_calls++;
}

static hui_camera_backend_t make_backend(mock_ctx_t *m) {
    memset(m, 0, sizeof(*m));
    hui_camera_backend_t b = {m, mock_sync, mock_apply, mock_toggle, mock_exit_stock};
    return b;
}

static void test_ranges_and_clamping(void) {
    mock_ctx_t m;
    hui_camera_backend_t b = make_backend(&m);
    hui_state_t st;
    hui_state_init(&st, &b);

    ASSERT_EQ(m.sync_calls, 1);

    for (int id = 0; id < HUI_SET_COUNT; ++id) {
        if (id == HUI_SET_STORAGE_INFO ||
            id == HUI_SET_PROFILES_MR ||
            id == HUI_SET_CONTROLS_DIALS ||
            id == HUI_SET_CONNECTIVITY ||
            id == HUI_SET_CAMERA_SAFETY) {
            ASSERT_TRUE(!hui_setting_set(&st, (hui_setting_id_t)id, 1));
            continue;
        }
        int cnt = hui_setting_count((hui_setting_id_t)id);
        ASSERT_TRUE(cnt >= 2);
        hui_setting_set(&st, (hui_setting_id_t)id, -999);
        ASSERT_EQ(hui_setting_get(&st, (hui_setting_id_t)id), 0);
        hui_setting_set(&st, (hui_setting_id_t)id, 99999);
        ASSERT_EQ(hui_setting_get(&st, (hui_setting_id_t)id), cnt - 1);

        char buf[40];
        hui_setting_format_value(&st, (hui_setting_id_t)id, buf, (int)sizeof(buf));
        ASSERT_TRUE(buf[0] != '\0');
    }

    char buf[40];
    hui_setting_format_index(HUI_SET_SHUTTER, 0, buf, (int)sizeof(buf));
    ASSERT_STR_EQ(buf, "30\"");
    hui_setting_format_index(HUI_SET_SHUTTER, hui_setting_count(HUI_SET_SHUTTER) - 1, buf, (int)sizeof(buf));
    ASSERT_STR_EQ(buf, "1/32000");

    ASSERT_EQ(hui_setting_count(HUI_SET_EV_COMP), 31);
    hui_setting_format_index(HUI_SET_EV_COMP, 0, buf, (int)sizeof(buf));
    ASSERT_STR_EQ(buf, "-5.0");
    hui_setting_format_index(HUI_SET_EV_COMP, 15, buf, (int)sizeof(buf));
    ASSERT_STR_EQ(buf, "±0.0");
    hui_setting_format_index(HUI_SET_EV_COMP, 30, buf, (int)sizeof(buf));
    ASSERT_STR_EQ(buf, "+5.0");

    hui_setting_format_index(HUI_SET_SUBJECT_REC, 0, buf, (int)sizeof(buf));
    ASSERT_STR_EQ(buf, "Auto");
    hui_setting_format_index(HUI_SET_AF_MODE, 2, buf, (int)sizeof(buf));
    ASSERT_STR_EQ(buf, "AF-A");
}

static void test_l0_modes_speed_edit_and_unwind(void) {
    mock_ctx_t m;
    hui_camera_backend_t b = make_backend(&m);
    hui_state_t st;
    hui_state_init(&st, &b);
    ASSERT_EQ(st.fsm_screen, HUI_FSM_GRID);

    /* Close to L0 Live View */
    hui_event_t menu = {HUI_EVT_BTN_MENU, 0, 0};
    ASSERT_TRUE(hui_handle_event(&st, menu));
    ASSERT_TRUE(!st.overlay_open);
    ASSERT_EQ(st.fsm_screen, HUI_FSM_NONE);
    ASSERT_EQ(st.l0_mode, HUI_L0_FULL);

    /* Closed gate (HUI_UI_FSM.tla ClosedGateStrict): live-view touch, D-pad, dials pass to Sony */
    hui_event_t mid_touch = {HUI_EVT_TOUCH_DOWN, 512, 340};
    hui_event_t btn_up    = {HUI_EVT_BTN_UP, 0, 0};
    hui_event_t dial_cw   = {HUI_EVT_DIAL_FRONT_CW, 0, 0};
    ASSERT_TRUE(!hui_handle_event(&st, mid_touch));
    ASSERT_TRUE(!hui_handle_event(&st, btn_up));
    int orig_sh = st.cam.shutter_idx;
    ASSERT_TRUE(!hui_handle_event(&st, dial_cw));
    ASSERT_EQ(st.cam.shutter_idx, orig_sh + 1);
    ASSERT_TRUE(!st.speed_edit_active);
    ASSERT_TRUE(!st.overlay_open);

    /* Passive L0 HUD cycle: Full -> Minimal -> Clean -> Full (returns false, never steals Sony DISP) */
    hui_event_t disp = {HUI_EVT_BTN_DISP, 0, 0};
    ASSERT_TRUE(!hui_handle_event(&st, disp));
    ASSERT_EQ(st.l0_mode, HUI_L0_MINIMAL);
    ASSERT_TRUE(!hui_handle_event(&st, disp));
    ASSERT_EQ(st.l0_mode, HUI_L0_CLEAN);
    ASSERT_TRUE(!hui_handle_event(&st, disp));
    ASSERT_EQ(st.l0_mode, HUI_L0_FULL);

    /* Tap MENU pill in L0 HUD -> opens GRID (no direct_from_l0) */
    hui_rect_t menu_pill = hui_layout_l0_ribbon_pill(6);
    hui_event_t tap_menu = {HUI_EVT_TOUCH_DOWN, menu_pill.x + 10, menu_pill.y + 10};
    ASSERT_TRUE(hui_handle_event(&st, tap_menu));
    ASSERT_TRUE(st.overlay_open);
    ASSERT_EQ(st.fsm_screen, HUI_FSM_GRID);
    ASSERT_TRUE(!st.direct_from_l0);

    /* Strict 2-level unwind (HUI_UI_FSM.tla BoundedUnwind & MaxDepthTwo): SHEET -> GRID -> NONE */
    hui_event_t esc = {HUI_EVT_BTN_TRASH, 0, 0};
    hui_switch_tab(&st, HUI_TAB_FOCUS);
    hui_open_setting_modal(&st, HUI_SET_SUBJECT_REC);
    ASSERT_EQ(st.fsm_screen, HUI_FSM_SHEET);
    hui_open_l3_sheet(&st, HUI_L3_AUTO_SUBJECT_POOL, true);
    ASSERT_EQ(st.modal, HUI_MODAL_L3_SHEET);
    ASSERT_EQ(st.fsm_screen, HUI_FSM_SHEET);

    ASSERT_TRUE(hui_handle_event(&st, esc)); /* SHEET -> GRID (1 press!) */
    ASSERT_EQ(st.fsm_screen, HUI_FSM_GRID);
    ASSERT_EQ(st.modal, HUI_MODAL_NONE);
    ASSERT_TRUE(st.overlay_open);

    ASSERT_TRUE(hui_handle_event(&st, esc)); /* GRID -> NONE (2nd press!) */
    ASSERT_EQ(st.fsm_screen, HUI_FSM_NONE);
    ASSERT_TRUE(!st.overlay_open);

    /* Same-tab C-button jump from SHEET returns to GRID and marks dirty */
    ASSERT_TRUE(hui_handle_event(&st, menu));
    hui_switch_tab(&st, HUI_TAB_FOCUS);
    hui_open_setting_modal(&st, HUI_SET_SUBJECT_REC);
    st.dirty = false;
    hui_switch_tab(&st, HUI_TAB_FOCUS);
    ASSERT_EQ(st.fsm_screen, HUI_FSM_GRID);
    ASSERT_EQ(st.modal, HUI_MODAL_NONE);
    ASSERT_TRUE(st.dirty);

    /* Camera-priority event from active SHEET drag closes immediately & passes through (consume=0) */
    hui_open_setting_modal(&st, HUI_SET_ISO);
    st.dragging_scale = true;
    ASSERT_TRUE(!hui_fsm_apply(&st, HUI_FSM_EV_CAMERA_PRIORITY));
    ASSERT_EQ(st.fsm_screen, HUI_FSM_NONE);
    ASSERT_TRUE(!st.overlay_open);
    ASSERT_TRUE(!hui_state_is_dragging(&st));
    ASSERT_TRUE(hui_fsm_invariants_ok(st.fsm_screen, hui_state_is_dragging(&st), st.overlay_open, st.overlay_open));
}

static void test_histogram_shifts_with_ev(void) {
    hui_state_t st;
    hui_state_init(&st, NULL);

    uint8_t b_dark[48], b_bright[48];
    bool sc_d = false, hc_d = false, sc_b = false, hc_b = false;

    /* Very dark exposure (-4.0 EV): shadow clip lights up, mass on left */
    hui_setting_set(&st, HUI_SET_EV_COMP, 3);
    hui_compute_histogram(&st, b_dark, &sc_d, &hc_d);
    ASSERT_TRUE(sc_d);
    ASSERT_TRUE(!hc_d);

    /* Very bright exposure (+4.0 EV): highlight clip lights up, mass shifts right */
    hui_setting_set(&st, HUI_SET_EV_COMP, 27);
    hui_compute_histogram(&st, b_bright, &sc_b, &hc_b);
    ASSERT_TRUE(!sc_b);
    ASSERT_TRUE(hc_b);

    int sum_left_dark = 0, sum_left_bright = 0;
    for (int i = 0; i < 16; ++i) {
        sum_left_dark += b_dark[i];
        sum_left_bright += b_bright[i];
    }
    ASSERT_TRUE(sum_left_dark > sum_left_bright);
}

static void test_l3_swiss_table_controls(void) {
    mock_ctx_t m;
    hui_camera_backend_t b = make_backend(&m);
    hui_state_t st;
    hui_state_init(&st, &b);

    /* Open L3 Video Log & Optics (paginated 4 giant rows/page: page 0 = rows 0..3, page 1 = rows 4..5) */
    hui_open_l3_sheet(&st, HUI_L3_VIDEO_LOG_OPTICS, false);
    ASSERT_EQ(st.modal, HUI_MODAL_L3_SHEET);
    ASSERT_EQ(st.l3_page, 0);

    /* Click segment 2 ("EI Quick") directly in row 0 */
    hui_rect_t ctrl0 = hui_layout_l3_ctrl_col(0, HUI_L3_PAGE_SIZE);
    hui_event_t tap_seg2 = {HUI_EVT_TOUCH_DOWN, ctrl0.x + (ctrl0.w * 5) / 6, ctrl0.y + ctrl0.h / 2};
    hui_handle_event(&st, tap_seg2);
    ASSERT_EQ(st.cam.cine_ei_mode_idx, 2);

    /* Click OFF side of row 1 toggle (Gamma Display Assist, default 1) */
    hui_rect_t ctrl1 = hui_layout_l3_ctrl_col(1, HUI_L3_PAGE_SIZE);
    hui_event_t tap_off = {HUI_EVT_TOUCH_DOWN, ctrl1.x + 20, ctrl1.y + ctrl1.h / 2};
    hui_handle_event(&st, tap_off);
    ASSERT_EQ(st.cam.gamma_disp_assist, 0);

    /* Drag row 2 inline vernier fader (Anamorphic De-Squeeze 0..5) to right edge */
    hui_rect_t ctrl2 = hui_layout_l3_ctrl_col(2, HUI_L3_PAGE_SIZE);
    hui_event_t tap_f = {HUI_EVT_TOUCH_DOWN, ctrl2.x + ctrl2.w - 6, ctrl2.y + ctrl2.h / 2};
    hui_event_t rel_f = {HUI_EVT_TOUCH_UP,   ctrl2.x + ctrl2.w - 6, ctrl2.y + ctrl2.h / 2};
    hui_handle_event(&st, tap_f);
    hui_handle_event(&st, rel_f);
    ASSERT_EQ(st.cam.desqueeze_idx, 5); /* 2.0x */

    /* Page flip via header 1/2 button -> page 1, and Rear Dial back -> page 0 */
    hui_rect_t pg_btn = hui_layout_picker_more_btn();
    hui_event_t tap_pg = {HUI_EVT_TOUCH_DOWN, pg_btn.x + pg_btn.w / 2, pg_btn.y + pg_btn.h / 2};
    hui_handle_event(&st, tap_pg);
    ASSERT_EQ(st.l3_page, 1);
    hui_event_t r_ccw = {HUI_EVT_DIAL_REAR_CCW, 0, 0};
    hui_handle_event(&st, r_ccw);
    ASSERT_EQ(st.l3_page, 0);

    /* Test Auto-Subject Pool bit toggle & non-empty guard */
    hui_open_l3_sheet(&st, HUI_L3_AUTO_SUBJECT_POOL, true);
    ASSERT_EQ(hui_auto_pool_active_count(&st), 7);
    hui_rect_t p0 = hui_layout_l3_ctrl_col(0, HUI_L3_PAGE_SIZE);
    hui_event_t mute_human = {HUI_EVT_TOUCH_DOWN, p0.x + 20, p0.y + p0.h / 2}; /* OFF half */
    hui_handle_event(&st, mute_human);
    ASSERT_EQ(hui_auto_pool_active_count(&st), 6);
    for (int bit = 1; bit < 7; ++bit) hui_toggle_auto_pool_bit(&st, bit);
    ASSERT_EQ(hui_auto_pool_active_count(&st), 1);
}

static void test_still_movie_profiles_wb_conflicts_find_ro(void) {
    mock_ctx_t m;
    hui_camera_backend_t b = make_backend(&m);
    hui_state_t st;
    hui_state_init(&st, &b);

    /* Adaptive Control Still vs Movie */
    ASSERT_EQ(hui_tab_tile_setting_ex(&st, HUI_TAB_CONTROL, 3), HUI_SET_EV_COMP);
    hui_apply_profile(&st, 2); /* MR3 Open Gate 24p */
    ASSERT_EQ(st.cam.shoot_mode, HUI_MODE_MOVIE);
    ASSERT_EQ(hui_tab_tile_setting_ex(&st, HUI_TAB_CONTROL, 3), HUI_SET_AUDIO_GAIN);
    ASSERT_EQ(st.toast_ticks, 0);

    /* Split 2-View WB: TEMP view -> tap 2D Tint Card -> Giant 384x384 Tint Pad -> Reset -> Back to TEMP */
    hui_open_setting_modal(&st, HUI_SET_WHITE_BALANCE);
    ASSERT_TRUE(!st.wb_tint_view);
    hui_rect_t tint_card = hui_layout_wb_tint_card();
    hui_event_t open_tint = {HUI_EVT_TOUCH_DOWN, tint_card.x + tint_card.w / 2, tint_card.y + tint_card.h / 2};
    hui_handle_event(&st, open_tint);
    ASSERT_TRUE(st.wb_tint_view);

    hui_rect_t pad = hui_layout_wb_tint_pad();
    hui_event_t p_dn = {HUI_EVT_TOUCH_DOWN, pad.x + pad.w - 20, pad.y + 20};
    hui_event_t p_up = {HUI_EVT_TOUCH_UP,   pad.x + pad.w - 20, pad.y + 20};
    hui_handle_event(&st, p_dn);
    hui_handle_event(&st, p_up);
    ASSERT_TRUE(st.cam.wb_shift_ab > 0);
    ASSERT_TRUE(st.cam.wb_shift_gm > 0);
    hui_rect_t rst = hui_layout_wb_tint_reset_btn();
    hui_event_t tap_rst = {HUI_EVT_TOUCH_DOWN, rst.x + rst.w / 2, rst.y + rst.h / 2};
    hui_handle_event(&st, tap_rst);
    ASSERT_EQ(st.cam.wb_shift_ab, 0);
    ASSERT_EQ(st.cam.wb_shift_gm, 0);
    hui_rect_t back_temp = hui_layout_wb_tint_back_btn();
    hui_event_t tap_bt = {HUI_EVT_TOUCH_DOWN, back_temp.x + back_temp.w / 2, back_temp.y + back_temp.h / 2};
    hui_handle_event(&st, tap_bt);
    ASSERT_TRUE(!st.wb_tint_view);

    /* Permanent 5-Tab Bottom Spatial Rail: 1 tap directly to CAPTURE / VIDEO / SYSTEM! */
    hui_close_modal(&st);
    hui_rect_t cap_tab = hui_layout_dock_tab(1);
    hui_event_t tap_cap = {HUI_EVT_TOUCH_DOWN, cap_tab.x + cap_tab.w / 2, cap_tab.y + cap_tab.h / 2};
    hui_handle_event(&st, tap_cap);
    ASSERT_EQ(st.modal, HUI_MODAL_NONE);
    ASSERT_EQ(st.active_tab, HUI_TAB_CAPTURE);
    hui_rect_t vid_tab = hui_layout_dock_tab(3);
    hui_event_t tap_vid = {HUI_EVT_TOUCH_DOWN, vid_tab.x + vid_tab.w / 2, vid_tab.y + vid_tab.h / 2};
    hui_handle_event(&st, tap_vid);
    ASSERT_EQ(st.modal, HUI_MODAL_NONE);
    ASSERT_EQ(st.active_tab, HUI_TAB_VIDEO);
    /* Sheet header top-right X closes straight to Live View */
    hui_open_profiles(&st);
    ASSERT_EQ(st.modal, HUI_MODAL_PROFILES);
    hui_rect_t hdr_x = hui_layout_picker_done_btn();
    hui_event_t tap_hx = {HUI_EVT_TOUCH_DOWN, hdr_x.x + hdr_x.w / 2, hdr_x.y + hdr_x.h / 2};
    hui_handle_event(&st, tap_hx);
    ASSERT_TRUE(!st.overlay_open);
    hui_state_set_overlay(&st, true);
    /* Legacy Hub still works if opened programmatically */
    hui_open_hub(&st);
    st.hub_focus = 0;
    hui_event_t k_r = {HUI_EVT_BTN_RIGHT, 0, 0};
    hui_event_t k_d = {HUI_EVT_BTN_DOWN,  0, 0};
    hui_event_t k_c = {HUI_EVT_BTN_CENTER, 0, 0};
    hui_handle_event(&st, k_r);
    hui_handle_event(&st, k_d);
    ASSERT_EQ(st.hub_focus, 3);
    hui_handle_event(&st, k_c);
    ASSERT_EQ(st.active_tab, HUI_TAB_SYSTEM);
    ASSERT_EQ(st.modal, HUI_MODAL_NONE);

    /* Conflict dimming & 1-tap safe resolution */
    st.cam.video_res_idx = 2; /* Open Gate */
    st.cam.video_fps_idx = 0; /* 24p */
    char why[32];
    ASSERT_TRUE(hui_option_conflict(&st, HUI_SET_VIDEO_FPS, 3, why, (int)sizeof(why)));
    ASSERT_STR_EQ(why, "Locked by Open Gate");
    ASSERT_TRUE(hui_resolve_option_conflict(&st, HUI_SET_VIDEO_FPS, 3));
    ASSERT_EQ(st.cam.video_res_idx, 1); /* 4K */
    ASSERT_EQ(st.cam.video_fps_idx, 3); /* 60p */

    /* FIND -> Hardware -> Return to Stock Sony UI */
    hui_open_find(&st, HUI_FIND_HARDWARE);
    hui_rect_t exit_card = hui_layout_find_card(5);
    hui_event_t tap_exit = {HUI_EVT_TOUCH_DOWN, exit_card.x + 20, exit_card.y + 20};
    hui_handle_event(&st, tap_exit);
    ASSERT_TRUE(!st.overlay_open);
    ASSERT_EQ(m.exit_stock_calls, 1);

    /* Read-Only Storage safety */
    hui_state_set_overlay(&st, true);
    int applies_before = m.apply_calls;
    hui_open_setting_modal(&st, HUI_SET_STORAGE_INFO);
    ASSERT_EQ(st.modal, HUI_MODAL_STORAGE_RO);
    ASSERT_EQ(m.apply_calls, applies_before);
    ASSERT_TRUE(!hui_setting_set(&st, HUI_SET_STORAGE_INFO, 1));
}

static bool rect_in_bounds(hui_rect_t r) {
    return r.w > 0 && r.h > 0 && r.x >= 0 && r.y >= 0 &&
           (r.x + r.w) <= HUI_WIDTH && (r.y + r.h) <= HUI_HEIGHT;
}

static bool col_is_rgba4444_exact(uint32_t c) {
    uint32_t r = (c >> 16) & 0xFFu;
    uint32_t g = (c >> 8)  & 0xFFu;
    uint32_t b =  c        & 0xFFu;
    return ((r >> 4) == (r & 0xFu)) && ((g >> 4) == (g & 0xFu)) && ((b >> 4) == (b & 0xFu));
}

static void test_32in_hci_ergonomics_and_bounds(void) {
    mock_ctx_t m;
    hui_camera_backend_t b = make_backend(&m);
    hui_state_t st;
    hui_state_init(&st, &b);

    /* Verify every layout rect fits strictly inside 640x480 with Zero-Sub-7mm ergonomics (>= 72px H) */
    ASSERT_TRUE(rect_in_bounds(hui_layout_mode_mr_btn(&st)));
    ASSERT_TRUE(rect_in_bounds(hui_layout_find_btn()));
    ASSERT_TRUE(rect_in_bounds(hui_layout_close_btn()));
    ASSERT_TRUE(hui_layout_close_btn().w >= 96 && hui_layout_close_btn().h >= 44);
    ASSERT_TRUE(rect_in_bounds(hui_layout_picker_back_btn()));
    ASSERT_TRUE(hui_layout_picker_back_btn().w >= 140 && hui_layout_picker_back_btn().h >= 48);
    ASSERT_TRUE(rect_in_bounds(hui_layout_picker_more_btn()));
    ASSERT_TRUE(hui_layout_picker_more_btn().w >= 110 && hui_layout_picker_more_btn().h >= 48);
    ASSERT_TRUE(rect_in_bounds(hui_layout_picker_done_btn()));
    ASSERT_TRUE(hui_layout_picker_done_btn().w >= 64 && hui_layout_picker_done_btn().h >= 48);
    ASSERT_TRUE(rect_in_bounds(hui_layout_picker_scale_track()));
    ASSERT_TRUE(hui_layout_picker_scale_track().h >= 130);
    ASSERT_TRUE(rect_in_bounds(hui_layout_wb_scale_track()));
    ASSERT_TRUE(hui_layout_wb_scale_track().h >= 130);
    ASSERT_TRUE(rect_in_bounds(hui_layout_wb_mode_card()) && hui_layout_wb_mode_card().h >= 84);
    ASSERT_TRUE(rect_in_bounds(hui_layout_wb_tint_card()) && hui_layout_wb_tint_card().h >= 84);
    ASSERT_TRUE(rect_in_bounds(hui_layout_wb_tint_pad()));
    ASSERT_TRUE(hui_layout_wb_tint_pad().w >= 380 && hui_layout_wb_tint_pad().h >= 380);
    ASSERT_TRUE(rect_in_bounds(hui_layout_wb_tint_reset_btn()));
    ASSERT_TRUE(hui_layout_wb_tint_reset_btn().w >= 200 && hui_layout_wb_tint_reset_btn().h >= 84);
    ASSERT_TRUE(rect_in_bounds(hui_layout_wb_tint_awb_btn()) && hui_layout_wb_tint_awb_btn().h >= 84);
    ASSERT_TRUE(rect_in_bounds(hui_layout_wb_tint_back_btn()) && hui_layout_wb_tint_back_btn().h >= 76);
    ASSERT_TRUE(rect_in_bounds(hui_layout_storage_routing_btn()) && hui_layout_storage_routing_btn().h >= 72);
    ASSERT_TRUE(rect_in_bounds(hui_layout_system_exit_btn()) && hui_layout_system_exit_btn().h >= 56);
    ASSERT_TRUE(rect_in_bounds(hui_layout_l0_speed_plate()));
    ASSERT_TRUE(rect_in_bounds(hui_layout_l0_speed_fader()));

    for (int i = 0; i < HUI_TAB_COUNT; ++i) {
        hui_rect_t d = hui_layout_dock_tab(i);
        ASSERT_TRUE(rect_in_bounds(d) && d.w >= 104 && d.h >= 44);
    }
    for (int i = 0; i < 4; ++i) {
        hui_rect_t h = hui_layout_hub_card(i);
        ASSERT_TRUE(rect_in_bounds(h) && h.w >= 300 && h.h >= 190);
        hui_rect_t p = hui_layout_picker_preset_btn(i, 4);
        ASSERT_TRUE(rect_in_bounds(p) && p.w >= 140 && p.h >= 74);
        hui_rect_t wbp = hui_layout_wb_preset_btn(i, 4);
        ASSERT_TRUE(rect_in_bounds(wbp) && wbp.w >= 140 && wbp.h >= 74);
    }
    for (int i = 0; i < HUI_TAB_COUNT; ++i) {
        for (int t = 0; t < 6; ++t) {
            hui_rect_t tr = hui_layout_tile((hui_tab_t)i, t);
            ASSERT_TRUE(rect_in_bounds(tr) && tr.w >= 200 && tr.h >= 132);
        }
    }
    for (int i = 0; i < 7; ++i) {
        ASSERT_TRUE(rect_in_bounds(hui_layout_l0_ribbon_pill(i)));
    }
    for (int i = 0; i < 5; ++i) {
        hui_rect_t pm = hui_layout_profile_mode_btn(i);
        ASSERT_TRUE(rect_in_bounds(pm) && pm.h >= 72);
    }
    for (int i = 0; i < HUI_PROFILE_COUNT; ++i) ASSERT_TRUE(rect_in_bounds(hui_layout_profile_card(i)));
    for (int i = 0; i < HUI_FIND_CAT_COUNT; ++i) {
        hui_rect_t ft = hui_layout_find_cat_tab(i);
        ASSERT_TRUE(rect_in_bounds(ft) && ft.h >= 72);
    }
    for (int i = 0; i < HUI_MAX_FIND_ITEMS; ++i) {
        hui_rect_t fc = hui_layout_find_card(i);
        ASSERT_TRUE(rect_in_bounds(fc) && fc.h >= 94);
    }
    for (int i = 0; i < 9; ++i) {
        hui_rect_t oc = hui_layout_picker_option_card(i, 9, true);
        ASSERT_TRUE(rect_in_bounds(oc) && oc.h >= 84);
    }
    for (int i = 0; i < HUI_L3_PAGE_SIZE; ++i) {
        hui_rect_t lr = hui_layout_l3_card(i, HUI_L3_PAGE_SIZE);
        hui_rect_t lc = hui_layout_l3_ctrl_col(i, HUI_L3_PAGE_SIZE);
        ASSERT_TRUE(rect_in_bounds(lr) && lr.h >= 90);
        ASSERT_TRUE(rect_in_bounds(lc) && lc.h >= 56);
    }

    /* Dual-Gain ISO primary cards + secondary fine/between-gain ruler + Rear/Front dial split */
    hui_state_set_overlay(&st, true);
    hui_setting_set(&st, HUI_SET_PICTURE_PROFILE, 0); /* Stills: LO=100 (4), HI=500 (11) */
    hui_setting_set(&st, HUI_SET_ISO, 10);
    hui_open_setting_modal(&st, HUI_SET_ISO);
    for (int i = 0; i < 3; ++i) {
        ASSERT_TRUE(rect_in_bounds(hui_layout_iso_dual_card(i)));
    }
    hui_rect_t trk = hui_layout_iso_scale_track();
    ASSERT_TRUE(rect_in_bounds(trk));
    int cx = trk.x + trk.w / 2;
    int step = hui_layout_scale_step_px(HUI_SET_ISO);
    hui_event_t tap_dn = {HUI_EVT_TOUCH_DOWN, cx + step * 2, trk.y + 40};
    hui_event_t tap_up = {HUI_EVT_TOUCH_UP,   cx + step * 2, trk.y + 40};
    hui_handle_event(&st, tap_dn);
    hui_handle_event(&st, tap_up);
    ASSERT_EQ(st.cam.iso_idx, 12);

    /* 1-tap LOW GAIN -> 100 (4), HIGH GAIN -> 500 (11), AUTO -> 0 */
    hui_rect_t lo_card = hui_layout_iso_dual_card(0);
    hui_rect_t hi_card = hui_layout_iso_dual_card(1);
    hui_rect_t au_card = hui_layout_iso_dual_card(2);
    hui_handle_event(&st, (hui_event_t){HUI_EVT_TOUCH_DOWN, lo_card.x + 20, lo_card.y + 20});
    ASSERT_EQ(st.cam.iso_idx, 4);
    ASSERT_TRUE(!hui_iso_is_between_dual_gain(&st, st.cam.iso_idx));
    hui_handle_event(&st, (hui_event_t){HUI_EVT_TOUCH_DOWN, hi_card.x + 20, hi_card.y + 20});
    ASSERT_EQ(st.cam.iso_idx, 11);
    hui_handle_event(&st, (hui_event_t){HUI_EVT_TOUCH_DOWN, au_card.x + 20, au_card.y + 20});
    ASSERT_EQ(st.cam.iso_idx, 0);

    /* Rear dial jumps AUTO -> LO (100) -> HI (500) skipping secondary between-gain steps */
    hui_handle_event(&st, (hui_event_t){HUI_EVT_DIAL_REAR_CW, 0, 0});
    ASSERT_EQ(st.cam.iso_idx, 4);
    hui_handle_event(&st, (hui_event_t){HUI_EVT_DIAL_REAR_CW, 0, 0});
    ASSERT_EQ(st.cam.iso_idx, 11);
    /* Front dial steps fine into between-gain (400 = idx 10), then Rear CW snaps straight back to HI (500) */
    hui_handle_event(&st, (hui_event_t){HUI_EVT_DIAL_FRONT_CCW, 0, 0});
    ASSERT_EQ(st.cam.iso_idx, 10);
    ASSERT_TRUE(hui_iso_is_between_dual_gain(&st, st.cam.iso_idx));
    hui_handle_event(&st, (hui_event_t){HUI_EVT_DIAL_REAR_CW, 0, 0});
    ASSERT_EQ(st.cam.iso_idx, 11);

    /* Movie + S-Log3 switches Dual-Gain points to 800 (13) / 2500 (18) */
    st.cam.shoot_mode = HUI_MODE_MOVIE;
    hui_setting_set(&st, HUI_SET_PICTURE_PROFILE, 1);
    hui_handle_event(&st, (hui_event_t){HUI_EVT_TOUCH_DOWN, lo_card.x + 20, lo_card.y + 20});
    ASSERT_EQ(st.cam.iso_idx, 13);
    hui_handle_event(&st, (hui_event_t){HUI_EVT_TOUCH_DOWN, hi_card.x + 20, hi_card.y + 20});
    ASSERT_EQ(st.cam.iso_idx, 18);
    st.cam.shoot_mode = HUI_MODE_M;
    hui_setting_set(&st, HUI_SET_PICTURE_PROFILE, 0);

    /* L1 tile press-highlight, slide-off cancel, tap-open, and horizontal swipe tab switch */
    hui_close_modal(&st);
    ASSERT_EQ(st.active_tab, HUI_TAB_CONTROL);
    hui_rect_t t0 = hui_layout_tile(HUI_TAB_CONTROL, 0);
    hui_event_t p_dn = {HUI_EVT_TOUCH_DOWN, t0.x + 20, t0.y + 20};
    hui_event_t p_mv = {HUI_EVT_TOUCH_MOVE, t0.x + 260, t0.y + 20}; /* slide outside */
    hui_event_t p_up = {HUI_EVT_TOUCH_UP,   t0.x + 260, t0.y + 20};
    hui_handle_event(&st, p_dn);
    ASSERT_EQ(st.pressed_tile, 0);
    hui_handle_event(&st, p_mv);
    ASSERT_EQ(st.pressed_tile, -1); /* cancelled highlight */
    hui_handle_event(&st, p_up);
    ASSERT_EQ(st.modal, HUI_MODAL_NONE); /* did NOT accidentally open modal */
    /* Swipe right -> switched tab backwards to SYSTEM */
    ASSERT_EQ(st.active_tab, HUI_TAB_SYSTEM);

    /* Clean tap-and-release inside tile 0 opens modal */
    hui_switch_tab(&st, HUI_TAB_CONTROL);
    hui_event_t c_dn = {HUI_EVT_TOUCH_DOWN, t0.x + 40, t0.y + 40};
    hui_event_t c_up = {HUI_EVT_TOUCH_UP,   t0.x + 42, t0.y + 41};
    hui_handle_event(&st, c_dn);
    hui_handle_event(&st, c_up);
    ASSERT_EQ(st.modal, HUI_MODAL_PICKER_SCALE);
    ASSERT_EQ(st.picker_setting, HUI_SET_SHUTTER);
}

static bool col_is_neutral_grey(uint32_t c) {
    uint32_t r = (c >> 16) & 0xFFu;
    uint32_t g = (c >> 8)  & 0xFFu;
    uint32_t b =  c        & 0xFFu;
    return (r == g) && (g == b);
}

static bool col_is_darkroom_safe(uint32_t c) {
    uint32_t g = (c >> 8) & 0xFFu;
    uint32_t b =  c       & 0xFFu;
    return (g <= 0x22u) && (b <= 0x11u);
}

static void assert_fb_darkroom_safe(const uint32_t *fb) {
    int violations = 0;
    for (int i = 0; i < HUI_WIDTH * HUI_HEIGHT; ++i) {
        if (!col_is_darkroom_safe(fb[i])) {
            violations++;
        }
    }
    ASSERT_EQ(violations, 0);
}

static void assert_palette_valid(const hui_theme_colors_t *p) {
    ASSERT_TRUE(p != NULL);
    /* Every channel of every palette field must be exact 4-bit RGBA4444 */
    ASSERT_TRUE(col_is_rgba4444_exact(p->bg_canvas));
    ASSERT_TRUE(col_is_rgba4444_exact(p->bg_chrome));
    ASSERT_TRUE(col_is_rgba4444_exact(p->bg_hist));
    ASSERT_TRUE(col_is_rgba4444_exact(p->surface));
    ASSERT_TRUE(col_is_rgba4444_exact(p->surface_lift));
    ASSERT_TRUE(col_is_rgba4444_exact(p->surface_focus));
    ASSERT_TRUE(col_is_rgba4444_exact(p->surface_press));
    ASSERT_TRUE(col_is_rgba4444_exact(p->surface_well));
    ASSERT_TRUE(col_is_rgba4444_exact(p->border));
    ASSERT_TRUE(col_is_rgba4444_exact(p->border_subtle));
    ASSERT_TRUE(col_is_rgba4444_exact(p->border_bright));
    ASSERT_TRUE(col_is_rgba4444_exact(p->accent));
    ASSERT_TRUE(col_is_rgba4444_exact(p->accent_dim));
    ASSERT_TRUE(col_is_rgba4444_exact(p->text_primary));
    ASSERT_TRUE(col_is_rgba4444_exact(p->text_second));
    ASSERT_TRUE(col_is_rgba4444_exact(p->text_tertiary));
    ASSERT_TRUE(col_is_rgba4444_exact(p->green));
    ASSERT_TRUE(col_is_rgba4444_exact(p->green_bg));
    ASSERT_TRUE(col_is_rgba4444_exact(p->amber));
    ASSERT_TRUE(col_is_rgba4444_exact(p->amber_bg));
    ASSERT_TRUE(col_is_rgba4444_exact(p->teal));
    ASSERT_TRUE(col_is_rgba4444_exact(p->teal_bg));
    ASSERT_TRUE(col_is_rgba4444_exact(p->red));
    ASSERT_TRUE(col_is_rgba4444_exact(p->red_bg));
    ASSERT_TRUE(col_is_rgba4444_exact(p->toast_bg));

    if (p->is_night_red) {
        /* STRICT NIGHT-VISION RULE: G <= 0x22 && B <= 0x11 on EVERY field */
        ASSERT_TRUE(col_is_darkroom_safe(p->bg_canvas));
        ASSERT_TRUE(col_is_darkroom_safe(p->bg_chrome));
        ASSERT_TRUE(col_is_darkroom_safe(p->bg_hist));
        ASSERT_TRUE(col_is_darkroom_safe(p->surface));
        ASSERT_TRUE(col_is_darkroom_safe(p->surface_lift));
        ASSERT_TRUE(col_is_darkroom_safe(p->surface_focus));
        ASSERT_TRUE(col_is_darkroom_safe(p->surface_press));
        ASSERT_TRUE(col_is_darkroom_safe(p->surface_well));
        ASSERT_TRUE(col_is_darkroom_safe(p->border));
        ASSERT_TRUE(col_is_darkroom_safe(p->border_subtle));
        ASSERT_TRUE(col_is_darkroom_safe(p->border_bright));
        ASSERT_TRUE(col_is_darkroom_safe(p->accent));
        ASSERT_TRUE(col_is_darkroom_safe(p->accent_dim));
        ASSERT_TRUE(col_is_darkroom_safe(p->text_primary));
        ASSERT_TRUE(col_is_darkroom_safe(p->text_second));
        ASSERT_TRUE(col_is_darkroom_safe(p->text_tertiary));
        ASSERT_TRUE(col_is_darkroom_safe(p->green));
        ASSERT_TRUE(col_is_darkroom_safe(p->green_bg));
        ASSERT_TRUE(col_is_darkroom_safe(p->amber));
        ASSERT_TRUE(col_is_darkroom_safe(p->amber_bg));
        ASSERT_TRUE(col_is_darkroom_safe(p->teal));
        ASSERT_TRUE(col_is_darkroom_safe(p->teal_bg));
        ASSERT_TRUE(col_is_darkroom_safe(p->red));
        ASSERT_TRUE(col_is_darkroom_safe(p->red_bg));
        ASSERT_TRUE(col_is_darkroom_safe(p->toast_bg));
    } else {
        /* ZERO blue cast in any neutral surface or grey text/border */
        ASSERT_TRUE(col_is_neutral_grey(p->bg_canvas));
        ASSERT_TRUE(col_is_neutral_grey(p->bg_chrome));
        ASSERT_TRUE(col_is_neutral_grey(p->bg_hist));
        ASSERT_TRUE(col_is_neutral_grey(p->surface));
        ASSERT_TRUE(col_is_neutral_grey(p->surface_lift));
        ASSERT_TRUE(col_is_neutral_grey(p->surface_focus));
        ASSERT_TRUE(col_is_neutral_grey(p->surface_press));
        ASSERT_TRUE(col_is_neutral_grey(p->surface_well));
        ASSERT_TRUE(col_is_neutral_grey(p->border));
        ASSERT_TRUE(col_is_neutral_grey(p->border_subtle));
        ASSERT_TRUE(col_is_neutral_grey(p->border_bright));
        ASSERT_TRUE(col_is_neutral_grey(p->text_primary));
        ASSERT_TRUE(col_is_neutral_grey(p->text_second));
        ASSERT_TRUE(col_is_neutral_grey(p->text_tertiary));
        ASSERT_TRUE(col_is_neutral_grey(p->toast_bg));
    }
}

static void test_themes_and_render_smoke(void) {
    static uint32_t fb[HUI_WIDTH * HUI_HEIGHT];
    hui_state_t st;
    hui_state_init(&st, NULL);

    /* 10 Distinct Brand-Free Camera UI Design Languages:
     * Signal, Studio, Lumen, Void, Carbon, Darkroom, Paper, Void Paper, Blue Void, Orange Void */
    ASSERT_EQ(HUI_THEME_COUNT, 10);
    ASSERT_EQ(HUI_THEME_OBSIDIAN,  HUI_THEME_VOID_BLUE);
    ASSERT_EQ(HUI_THEME_SUNLIGHT,  HUI_THEME_PAPER);
    ASSERT_EQ(HUI_THEME_NIGHT_RED, HUI_THEME_DARKROOM);

    const hui_theme_colors_t *pals[HUI_THEME_COUNT];
    for (int i = 0; i < HUI_THEME_COUNT; ++i) {
        pals[i] = hui_theme_palette((hui_theme_t)i);
        assert_palette_valid(pals[i]);
        ASSERT_EQ(pals[i]->id, i);
        ASSERT_EQ(pals[i]->is_night_red, (i == HUI_THEME_DARKROOM));
        ASSERT_EQ(pals[i]->is_light,     (i == HUI_THEME_PAPER));
    }
    for (int i = 0; i < HUI_THEME_COUNT; ++i) {
        for (int j = i + 1; j < HUI_THEME_COUNT; ++j) {
            ASSERT_TRUE(pals[i] != pals[j]);
        }
    }
    ASSERT_TRUE(hui_theme_palette((hui_theme_t)99) == pals[HUI_THEME_VOID_BLUE]);

    const hui_theme_colors_t *p_signal   = pals[HUI_THEME_SIGNAL];
    const hui_theme_colors_t *p_studio   = pals[HUI_THEME_STUDIO];
    const hui_theme_colors_t *p_lumen    = pals[HUI_THEME_LUMEN];
    const hui_theme_colors_t *p_void     = pals[HUI_THEME_VOID];
    const hui_theme_colors_t *p_carbon   = pals[HUI_THEME_CARBON];
    const hui_theme_colors_t *p_darkroom = pals[HUI_THEME_DARKROOM];
    const hui_theme_colors_t *p_paper      = pals[HUI_THEME_PAPER];
    const hui_theme_colors_t *p_void_paper = pals[HUI_THEME_VOID_PAPER];
    const hui_theme_colors_t *p_void_blue   = pals[HUI_THEME_VOID_BLUE];
    const hui_theme_colors_t *p_orange_void = pals[HUI_THEME_ORANGE_VOID];

    /* Structural design language tokens */
    ASSERT_EQ(p_signal->card_radius, 0);
    ASSERT_EQ(p_signal->tile_inset, 0);
    ASSERT_TRUE(!p_signal->center_tiles && !p_signal->pill_dock && !p_signal->reticle_focus &&
                !p_signal->caret_ruler && p_signal->crimson_dot && !p_signal->alpha_left_bar);
    ASSERT_EQ((int)p_signal->accent, (int)0xFFEE2222u);

    ASSERT_EQ(p_studio->card_radius, 6);
    ASSERT_EQ(p_studio->tile_inset, 5);
    ASSERT_TRUE(p_studio->center_tiles && !p_studio->pill_dock && !p_studio->reticle_focus &&
                !p_studio->caret_ruler && !p_studio->crimson_dot && !p_studio->alpha_left_bar);
    ASSERT_EQ((int)p_studio->accent, (int)0xFFFFAA22u);

    ASSERT_EQ(p_lumen->card_radius, 12);
    ASSERT_EQ(p_lumen->tile_inset, 5);
    ASSERT_TRUE(p_lumen->center_tiles && p_lumen->pill_dock && !p_lumen->reticle_focus &&
                p_lumen->caret_ruler && !p_lumen->crimson_dot && !p_lumen->alpha_left_bar);
    ASSERT_EQ((int)p_lumen->accent, (int)0xFFFFDD22u);
    ASSERT_EQ((int)p_lumen->green,  (int)0xFF33CC66u);

    ASSERT_EQ(p_void->card_radius, 0);
    ASSERT_EQ(p_void->tile_inset, 0);
    ASSERT_TRUE(!p_void->center_tiles && !p_void->pill_dock && p_void->reticle_focus &&
                !p_void->caret_ruler && !p_void->crimson_dot && !p_void->alpha_left_bar);
    ASSERT_EQ((int)p_void->accent, (int)0xFFFFFFFFu);

    ASSERT_EQ(p_carbon->card_radius, 2);
    ASSERT_EQ(p_carbon->tile_inset, 3);
    ASSERT_TRUE(!p_carbon->center_tiles && !p_carbon->pill_dock && !p_carbon->reticle_focus &&
                !p_carbon->caret_ruler && !p_carbon->crimson_dot && p_carbon->alpha_left_bar);
    ASSERT_EQ((int)p_carbon->accent, (int)0xFFFF6611u);
    ASSERT_EQ((int)p_carbon->accent_dim, (int)0xFF331100u);

    /* Darkroom: Zero-White Optical Safelight / Astro Night Vision */
    ASSERT_EQ(p_darkroom->card_radius, 0);
    ASSERT_EQ(p_darkroom->tile_inset, 0);
    ASSERT_TRUE(p_darkroom->is_night_red && !p_darkroom->is_light);
    ASSERT_TRUE(!p_darkroom->center_tiles && !p_darkroom->pill_dock && p_darkroom->reticle_focus &&
                !p_darkroom->caret_ruler && !p_darkroom->crimson_dot && !p_darkroom->alpha_left_bar);
    ASSERT_EQ((int)p_darkroom->accent, (int)0xFFFF2211u);
    ASSERT_EQ((int)p_darkroom->text_primary, (int)0xFFEE2211u);

    /* Paper: High-Contrast Matte Daylight Light Mode */
    ASSERT_EQ(p_paper->card_radius, 4);
    ASSERT_EQ(p_paper->tile_inset, 5);
    ASSERT_TRUE(!p_paper->is_night_red && p_paper->is_light);
    ASSERT_TRUE(!p_paper->center_tiles && !p_paper->pill_dock && !p_paper->reticle_focus &&
                !p_paper->caret_ruler && p_paper->crimson_dot && !p_paper->alpha_left_bar);
    ASSERT_EQ((int)p_paper->bg_canvas, (int)0xFFEEEEEEu);
    ASSERT_EQ((int)p_paper->surface, (int)0xFFFFFFFFu);
    ASSERT_EQ((int)p_paper->text_primary, (int)0xFF000000u);
    ASSERT_EQ((int)p_paper->accent, (int)0xFFEE3322u);

    /* Void Paper: Obsidian Dark-Polarity Twin of Paper */
    ASSERT_EQ(p_void_paper->card_radius, 4);
    ASSERT_EQ(p_void_paper->tile_inset, 5);
    ASSERT_TRUE(!p_void_paper->is_night_red && !p_void_paper->is_light);
    ASSERT_TRUE(!p_void_paper->center_tiles && !p_void_paper->pill_dock && !p_void_paper->reticle_focus &&
                !p_void_paper->caret_ruler && p_void_paper->crimson_dot && !p_void_paper->alpha_left_bar);
    ASSERT_EQ((int)p_void_paper->bg_canvas, (int)0xFF000000u);
    ASSERT_EQ((int)p_void_paper->surface, (int)0xFF111111u);
    ASSERT_EQ((int)p_void_paper->text_primary, (int)0xFFFFFFFFu);
    ASSERT_EQ((int)p_void_paper->accent, (int)0xFFEE3322u);

    /* Void Blue: Pure Achromatic Void + #66AAFF Optical Blue Reticles */
    ASSERT_EQ(p_void_blue->card_radius, 0);
    ASSERT_EQ(p_void_blue->tile_inset, 0);
    ASSERT_TRUE(!p_void_blue->is_night_red && !p_void_blue->is_light);
    ASSERT_TRUE(!p_void_blue->center_tiles && !p_void_blue->pill_dock && p_void_blue->reticle_focus &&
                !p_void_blue->caret_ruler && !p_void_blue->crimson_dot && !p_void_blue->alpha_left_bar);
    ASSERT_EQ((int)p_void_blue->bg_canvas, (int)0xFF000000u);
    ASSERT_EQ((int)p_void_blue->accent, (int)0xFF66AAFFu);
    ASSERT_EQ((int)p_void_blue->teal, (int)0xFF66AAFFu);

    /* Orange Void: Pure Achromatic Void + #FF6611 Cinnabar-Orange Reticles */
    ASSERT_EQ(p_orange_void->card_radius, 0);
    ASSERT_EQ(p_orange_void->tile_inset, 0);
    ASSERT_TRUE(!p_orange_void->is_night_red && !p_orange_void->is_light);
    ASSERT_TRUE(!p_orange_void->center_tiles && !p_orange_void->pill_dock && p_orange_void->reticle_focus &&
                !p_orange_void->caret_ruler && !p_orange_void->crimson_dot && !p_orange_void->alpha_left_bar);
    ASSERT_EQ((int)p_orange_void->bg_canvas, (int)0xFF000000u);
    ASSERT_EQ((int)p_orange_void->accent, (int)0xFFFF6611u);
    ASSERT_EQ((int)p_orange_void->teal, (int)0xFFFF6611u);

    /* HUI_SET_THEME ("UI STYLE") wiring: count=10, brand-free options, L3 Display Pro row 0, Brightness inline, FIND */
    ASSERT_STR_EQ(hui_setting_title(HUI_SET_THEME), "UI STYLE");
    ASSERT_EQ(hui_setting_count(HUI_SET_THEME), 10);
    hui_option_item_t t_opts[12];
    ASSERT_EQ(hui_setting_get_options(HUI_SET_THEME, t_opts, 12), 10);
    ASSERT_STR_EQ(t_opts[0].title, "Blue Void");
    ASSERT_STR_EQ(t_opts[0].desc,  "Blue · Reticle");
    ASSERT_STR_EQ(t_opts[1].title, "Orange Void");
    ASSERT_STR_EQ(t_opts[1].desc,  "Orange · Reticle");
    ASSERT_STR_EQ(t_opts[2].title, "Void");
    ASSERT_STR_EQ(t_opts[2].desc,  "Mono · Reticle");
    ASSERT_STR_EQ(t_opts[3].title, "Paper");
    ASSERT_STR_EQ(t_opts[3].desc,  "Daylight · Matte");
    ASSERT_STR_EQ(t_opts[4].title, "Studio");
    ASSERT_STR_EQ(t_opts[4].desc,  "Amber · Floating");
    ASSERT_STR_EQ(t_opts[5].title, "Signal");
    ASSERT_STR_EQ(t_opts[5].desc,  "Crimson · Hairline");
    ASSERT_STR_EQ(t_opts[6].title, "Void Paper");
    ASSERT_STR_EQ(t_opts[6].desc,  "Obsidian · Matte");
    ASSERT_STR_EQ(t_opts[7].title, "Lumen");
    ASSERT_STR_EQ(t_opts[7].desc,  "Yellow · Squircle");
    ASSERT_STR_EQ(t_opts[8].title, "Darkroom");
    ASSERT_STR_EQ(t_opts[8].desc,  "Safelight · Night");
    ASSERT_STR_EQ(t_opts[9].title, "Carbon");
    ASSERT_STR_EQ(t_opts[9].desc,  "Orange · Grid");

    /* Verify zero third-party brand names in theme names/subtitles */
    for (int i = 0; i < HUI_THEME_COUNT; ++i) {
        ASSERT_TRUE(strstr(t_opts[i].title, "Leica") == NULL && strstr(t_opts[i].desc, "Leica") == NULL);
        ASSERT_TRUE(strstr(t_opts[i].title, "Hasselblad") == NULL && strstr(t_opts[i].desc, "Hasselblad") == NULL);
        ASSERT_TRUE(strstr(t_opts[i].title, "Apple") == NULL && strstr(t_opts[i].desc, "Apple") == NULL);
        ASSERT_TRUE(strstr(t_opts[i].title, "Sony") == NULL && strstr(t_opts[i].desc, "Sony") == NULL);
    }

    hui_l3_item_t disp_items[HUI_MAX_L3_ROWS];
    int dcnt = hui_l3_sheet_get_items(&st, HUI_L3_DISPLAY_PRO, disp_items, HUI_MAX_L3_ROWS);
    ASSERT_TRUE(dcnt >= 5);
    ASSERT_EQ(disp_items[0].setting_id, HUI_SET_THEME);

    hui_inline_ctrl_t b_inl[HUI_MAX_INLINE];
    int bcnt = hui_setting_get_inline_ctrls(HUI_SET_BRIGHTNESS, b_inl, HUI_MAX_INLINE);
    bool has_theme_inline = false;
    for (int i = 0; i < bcnt; ++i) {
        if (b_inl[i].setting_id == HUI_SET_THEME) has_theme_inline = true;
    }
    ASSERT_TRUE(has_theme_inline);

    hui_find_item_t hw_find[HUI_MAX_FIND_ITEMS];
    int hw_cnt = hui_find_get_items(HUI_FIND_HARDWARE, hw_find, HUI_MAX_FIND_ITEMS);
    bool has_theme_find = false;
    for (int i = 0; i < hw_cnt; ++i) {
        if (hw_find[i].target_setting == HUI_SET_THEME) {
            has_theme_find = true;
            ASSERT_STR_EQ(hw_find[i].subtitle, "Blue Void / Orange Void / Void / Paper / Studio / Signal / Void Paper / Lumen / Darkroom / Carbon");
        }
    }
    ASSERT_TRUE(has_theme_find);

    /* Smoke-render all 7 themes across L0, L1, L2 scale, L2 options, L3 sheet, Hub, and WB pad.
     * For Darkroom, also verify ZERO leaked white/blue/green pixels across every full 640x480 frame! */
    for (int th = 0; th < HUI_THEME_COUNT; ++th) {
        bool check_darkroom = (th == HUI_THEME_DARKROOM);
        hui_state_init(&st, NULL);
        hui_setting_set(&st, HUI_SET_THEME, th);
        ASSERT_EQ(st.cam.theme_idx, th);

        for (int t = 0; t < HUI_TAB_COUNT; ++t) {
            hui_switch_tab(&st, (hui_tab_t)t);
            hui_render(&st, fb);
            ASSERT_EQ((int)(fb[0] >> 24), 0xFF);
            if (check_darkroom) assert_fb_darkroom_safe(fb);
        }

        hui_open_hub(&st);
        hui_render(&st, fb);
        ASSERT_EQ((int)(fb[HUI_WIDTH * 200 + 200] >> 24), 0xFF);
        if (check_darkroom) assert_fb_darkroom_safe(fb);

        hui_open_setting_modal(&st, HUI_SET_SHUTTER);
        hui_render(&st, fb);
        ASSERT_EQ((int)(fb[HUI_WIDTH * 200 + 320] >> 24), 0xFF);
        if (check_darkroom) assert_fb_darkroom_safe(fb);

        hui_open_setting_modal(&st, HUI_SET_EV_COMP);
        hui_render(&st, fb);
        ASSERT_EQ((int)(fb[HUI_WIDTH * 120 + (HUI_WIDTH * 3) / 4] >> 24), 0xFF);
        if (check_darkroom) assert_fb_darkroom_safe(fb);

        hui_open_setting_modal(&st, HUI_SET_THEME);
        hui_render(&st, fb);
        ASSERT_EQ((int)(fb[HUI_WIDTH * 200 + 200] >> 24), 0xFF);
        if (check_darkroom) assert_fb_darkroom_safe(fb);

        hui_open_setting_modal(&st, HUI_SET_SUBJECT_REC);
        hui_render(&st, fb);
        ASSERT_EQ((int)(fb[HUI_WIDTH * 200 + 200] >> 24), 0xFF);
        if (check_darkroom) assert_fb_darkroom_safe(fb);

        hui_open_setting_modal(&st, HUI_SET_WHITE_BALANCE);
        hui_render(&st, fb);
        ASSERT_EQ((int)(fb[HUI_WIDTH * 200 + (HUI_WIDTH * 4) / 5] >> 24), 0xFF);
        if (check_darkroom) assert_fb_darkroom_safe(fb);
        st.wb_tint_view = true;
        hui_render(&st, fb);
        ASSERT_EQ((int)(fb[HUI_WIDTH * 240 + 200] >> 24), 0xFF);
        if (check_darkroom) assert_fb_darkroom_safe(fb);
        st.wb_tint_view = false;

        hui_open_setting_modal(&st, HUI_SET_STORAGE_INFO);
        hui_render(&st, fb);
        ASSERT_EQ((int)(fb[HUI_WIDTH * 200 + 160] >> 24), 0xFF);
        if (check_darkroom) assert_fb_darkroom_safe(fb);

        hui_open_l3_sheet(&st, HUI_L3_DISPLAY_PRO, false);
        hui_render(&st, fb);
        ASSERT_EQ((int)(fb[HUI_WIDTH * 240 + (HUI_WIDTH / 2)] >> 24), 0xFF);
        if (check_darkroom) assert_fb_darkroom_safe(fb);

        hui_open_l3_sheet(&st, HUI_L3_VIDEO_LOG_OPTICS, false);
        hui_render(&st, fb);
        ASSERT_EQ((int)(fb[HUI_WIDTH * 240 + (HUI_WIDTH / 2)] >> 24), 0xFF);
        if (check_darkroom) assert_fb_darkroom_safe(fb);

        hui_open_profiles(&st);
        hui_render(&st, fb);
        ASSERT_EQ((int)(fb[HUI_WIDTH * 240 + 200] >> 24), 0xFF);
        if (check_darkroom) assert_fb_darkroom_safe(fb);

        hui_open_find(&st, HUI_FIND_HARDWARE);
        hui_render(&st, fb);
        ASSERT_EQ((int)(fb[HUI_WIDTH * 240 + 200] >> 24), 0xFF);
        if (check_darkroom) assert_fb_darkroom_safe(fb);

        hui_state_set_overlay(&st, false);
        hui_render(&st, fb);
        ASSERT_EQ((int)fb[0], 0);
        st.l0_mode = HUI_L0_FULL;
        hui_render_l0_hud(&st, fb);
        hui_rect_t rb = hui_layout_l0_ribbon_pill(0);
        ASSERT_EQ((int)(fb[HUI_WIDTH * (rb.y + rb.h / 2) + (rb.x + rb.w / 2)] >> 24), 0xFF);
        if (check_darkroom) assert_fb_darkroom_safe(fb);
        st.l0_mode = HUI_L0_MINIMAL;
        hui_render(&st, fb);
        hui_render_l0_hud(&st, fb);
        if (check_darkroom) assert_fb_darkroom_safe(fb);
    }

    /* Bit-exact proof: hui_render_clipped() must match full hui_render() across ALL 7 themes! */
    for (int th = 0; th < HUI_THEME_COUNT; ++th) {
        static uint32_t fb_partial[HUI_WIDTH * HUI_HEIGHT];
        static uint32_t fb_full[HUI_WIDTH * HUI_HEIGHT];
        hui_state_t ps;
        hui_state_init(&ps, NULL);
        hui_setting_set(&ps, HUI_SET_THEME, th);
        hui_render(&ps, fb_partial);

        /* 1) L1 single-tile dial scrub */
        hui_setting_step(&ps, HUI_SET_SHUTTER, 1);
        hui_render_clipped(&ps, fb_partial, hui_layout_tile(ps.active_tab, 0));
        hui_render(&ps, fb_full);
        ASSERT_EQ(memcmp(fb_partial, fb_full, sizeof(fb_full)), 0);

        /* 2) L1 2-tile focus move (tile 0 -> tile 1) */
        ps.focused_tile = 1;
        hui_rect_t t0 = hui_layout_tile(ps.active_tab, 0);
        hui_rect_t t1 = hui_layout_tile(ps.active_tab, 1);
        hui_rect_t u01 = {t0.x, t0.y, (t1.x + t1.w) - t0.x, t0.h};
        hui_render_clipped(&ps, fb_partial, u01);
        hui_render(&ps, fb_full);
        ASSERT_EQ(memcmp(fb_partial, fb_full, sizeof(fb_full)), 0);

        /* 3) L2 EV scale step (hero + histogram + ruler + presets band) */
        hui_open_setting_modal(&ps, HUI_SET_EV_COMP);
        hui_render(&ps, fb_partial);
        hui_setting_step(&ps, HUI_SET_EV_COMP, 1);
        hui_rect_t band = {0, HUI_MODAL_HDR_H, HUI_WIDTH, 380 - HUI_MODAL_HDR_H};
        hui_render_clipped(&ps, fb_partial, band);
        hui_render(&ps, fb_full);
        ASSERT_EQ(memcmp(fb_partial, fb_full, sizeof(fb_full)), 0);

        /* 4) L2 sub-step touch drag (ruler track only) */
        ps.dragging_scale = true;
        ps.drag_px_accum  = 7;
        hui_render_clipped(&ps, fb_partial, hui_layout_picker_scale_track());
        hui_render(&ps, fb_full);
        ASSERT_EQ(memcmp(fb_partial, fb_full, sizeof(fb_full)), 0);
    }
}

static void test_scale_major_tick_snap_and_aperture_bounds(void) {
    hui_state_t st;
    hui_state_init(&st, NULL);

    /* Canonical full f-stops are major ticks: f/1.4(1), f/2.0(4), f/2.8(7), f/4.0(10), ... */
    ASSERT_TRUE(!hui_setting_is_major_tick(HUI_SET_APERTURE, 0)); /* f/1.2 */
    ASSERT_TRUE(hui_setting_is_major_tick(HUI_SET_APERTURE, 1));  /* f/1.4 */
    ASSERT_TRUE(!hui_setting_is_major_tick(HUI_SET_APERTURE, 2)); /* f/1.6 */
    ASSERT_TRUE(!hui_setting_is_major_tick(HUI_SET_APERTURE, 3)); /* f/1.8 */
    ASSERT_TRUE(hui_setting_is_major_tick(HUI_SET_APERTURE, 4));  /* f/2.0 */
    ASSERT_TRUE(hui_setting_is_major_tick(HUI_SET_APERTURE, 7));  /* f/2.8 */
    ASSERT_TRUE(hui_setting_is_major_tick(HUI_SET_APERTURE, 10)); /* f/4.0 */
    ASSERT_TRUE(hui_setting_is_major_tick(HUI_SET_APERTURE, 22)); /* f/16 */

    /* Simulate f/1.4 - f/16 lens starting at f/2.0 (idx=4) */
    st.cam.lens_f_min_idx = 1;
    st.cam.lens_f_max_idx = 22;
    hui_setting_set(&st, HUI_SET_APERTURE, 4);
    hui_open_setting_modal(&st, HUI_SET_APERTURE);
    hui_rect_t trk = hui_layout_picker_scale_track();
    int cx = trk.x + trk.w / 2;
    int cy = trk.y + trk.h / 2;

    /* Strong magnetic detent holds on f/2.0 at -24px (76% of 36px = 27px),
     * clicks to minor f/2.2 at -36px, and snaps early to major f/2.8 at -84px (within 27px of 108px) */
    hui_event_t dn = {HUI_EVT_TOUCH_DOWN, cx, cy};
    hui_handle_event(&st, dn);
    hui_event_t m1 = {HUI_EVT_TOUCH_MOVE, cx - 24, cy};
    hui_handle_event(&st, m1);
    ASSERT_EQ(st.cam.aperture_idx, 4); /* still magnetically held on f/2.0 */

    hui_event_t m2 = {HUI_EVT_TOUCH_MOVE, cx - 36, cy};
    hui_handle_event(&st, m2);
    ASSERT_EQ(st.cam.aperture_idx, 5); /* minor f/2.2 reachable */

    hui_event_t m3 = {HUI_EVT_TOUCH_MOVE, cx - 84, cy};
    hui_handle_event(&st, m3);
    ASSERT_EQ(st.cam.aperture_idx, 7); /* snapped into full stop f/2.8 */

    /* Drag far right past f/1.4 min bound -> clamps cleanly at f/1.4 with zero overshoot dead-zone */
    hui_event_t m4 = {HUI_EVT_TOUCH_MOVE, cx + 400, cy};
    hui_handle_event(&st, m4);
    ASSERT_EQ(st.cam.aperture_idx, 1);
    ASSERT_EQ(st.drag_px_accum, 0);

    /* Reversing left by 108px immediately moves 1 full stop from f/1.4 -> f/2.0 (no dead-zone!) */
    hui_event_t m5 = {HUI_EVT_TOUCH_MOVE, (cx + 400) - 108, cy};
    hui_handle_event(&st, m5);
    ASSERT_EQ(st.cam.aperture_idx, 4);

    hui_event_t up = {HUI_EVT_TOUCH_UP, (cx + 400) - 108, cy};
    hui_handle_event(&st, up);
    ASSERT_TRUE(!st.dragging_scale);
    ASSERT_EQ(st.drag_px_accum, 0);
}

static void test_l3_no_clipped_segments_or_descs(void) {
    hui_state_t st;
    hui_state_init(&st, NULL);
    /* Wide 4-option USB Connection and 5-option UI Style MUST use spacious ‹ Value › stepper */
    hui_rect_t ctrl = hui_layout_l3_ctrl_col(0, 4);
    ASSERT_TRUE(!hui_l3_use_segmented(HUI_SET_USB_MODE, ctrl.w));
    ASSERT_TRUE(!hui_l3_use_segmented(HUI_SET_THEME, ctrl.w));
    /* Compact 2-option Power Off Temp ("Standard" / "High") cleanly uses segmented bar */
    ASSERT_TRUE(hui_l3_use_segmented(HUI_SET_AUTO_PWR_TEMP, ctrl.w));

    /* Every L3 sheet's segmented options must fit comfortably without clipping */
    for (int s = 1; s < HUI_L3_COUNT; ++s) {
        hui_l3_item_t items[HUI_MAX_L3_ROWS];
        int n = hui_l3_sheet_get_items(&st, (hui_l3_sheet_t)s, items, HUI_MAX_L3_ROWS);
        for (int i = 0; i < n; ++i) {
            if (items[i].kind != HUI_L3_ITEM_SETTING) continue;
            hui_setting_id_t sid = items[i].setting_id;
            if (!hui_setting_is_toggle(sid) && !hui_setting_is_l3_fader(sid) &&
                hui_l3_use_segmented(sid, ctrl.w)) {
                int cnt = hui_setting_count(sid);
                int seg_w = ctrl.w / cnt;
                for (int o = 0; o < cnt; ++o) {
                    char lbl[32];
                    hui_setting_format_index(sid, o, lbl, (int)sizeof(lbl));
                    ASSERT_TRUE(hui_text_width(HUI_FONT_LABEL, lbl, 0) <= seg_w - 16);
                }
            }
        }
    }
}

int main(void) {
    test_ranges_and_clamping();
    test_l0_modes_speed_edit_and_unwind();
    test_histogram_shifts_with_ev();
    test_l3_swiss_table_controls();
    test_still_movie_profiles_wb_conflicts_find_ro();
    test_32in_hci_ergonomics_and_bounds();
    test_themes_and_render_smoke();
    test_scale_major_tick_snap_and_aperture_bounds();
    test_l3_no_clipped_segments_or_descs();

    printf("HUI Optical Monolith Unit Tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
