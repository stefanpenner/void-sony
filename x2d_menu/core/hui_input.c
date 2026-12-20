#include "hui_input.h"
#include "hui_render.h"
#include "hui_gfx.h"

static void trigger_exit_to_stock(hui_state_t *st) {
    hui_fsm_apply(st, HUI_FSM_EV_EXIT_STOCK);
    if (st->backend.on_exit_to_stock) {
        st->backend.on_exit_to_stock(st->backend.ctx);
    }
}

void hui_close_modal(hui_state_t *st) {
    if (!st) return;
    hui_fsm_apply(st, HUI_FSM_EV_CLOSE_SHEET);
}

void hui_switch_tab(hui_state_t *st, hui_tab_t tab) {
    if (!st) return;
    int t = hui_clampi((int)tab, 0, HUI_TAB_COUNT - 1);
    bool was_sheet = (st->fsm_screen == HUI_FSM_SHEET);
    hui_fsm_apply(st, HUI_FSM_EV_TAB_JUMP);
    if (st->active_tab != (hui_tab_t)t) {
        st->active_tab = (hui_tab_t)t;
        st->focused_tile = 0;
        st->dirty = true;
    } else if (was_sheet || (st->focused_tile >= 6 && st->active_tab != HUI_TAB_SYSTEM)) {
        if (st->focused_tile >= 6 && st->active_tab != HUI_TAB_SYSTEM) st->focused_tile = 0;
        st->dirty = true;
    }
}

void hui_open_l3_sheet(hui_state_t *st, hui_l3_sheet_t sheet, bool keep_return) {
    (void)keep_return; /* Strict 2-level TLA+ UI: every sheet unwinds directly to GRID */
    if (!st || sheet == HUI_L3_NONE) return;
    if (!hui_fsm_apply(st, HUI_FSM_EV_OPEN_SHEET)) return;
    st->modal           = HUI_MODAL_L3_SHEET;
    st->l3_sheet        = sheet;
    st->l3_return_modal = HUI_MODAL_NONE;
    st->l3_focus        = 0;
    st->l3_page         = 0;
    st->dirty           = true;
}

void hui_open_profiles(hui_state_t *st) {
    if (!st) return;
    if (!hui_fsm_apply(st, HUI_FSM_EV_OPEN_SHEET)) return;
    st->modal           = HUI_MODAL_PROFILES;
    st->l3_sheet        = HUI_L3_NONE;
    st->l3_return_modal = HUI_MODAL_NONE;
    st->profile_focus   = (st->cam.active_profile >= 0) ? st->cam.active_profile : 0;
    st->dirty           = true;
}

void hui_open_find(hui_state_t *st, hui_find_cat_t cat) {
    if (!st) return;
    if (!hui_fsm_apply(st, HUI_FSM_EV_OPEN_SHEET)) return;
    st->modal           = HUI_MODAL_FIND;
    st->l3_sheet        = HUI_L3_NONE;
    st->l3_return_modal = HUI_MODAL_NONE;
    st->find_cat        = (hui_find_cat_t)hui_clampi((int)cat, 0, HUI_FIND_CAT_COUNT - 1);
    st->find_focus      = 0;
    st->dirty           = true;
}

void hui_open_hub(hui_state_t *st) {
    if (!st) return;
    if (!hui_fsm_apply(st, HUI_FSM_EV_OPEN_SHEET)) return;
    st->modal           = HUI_MODAL_HUB;
    st->l3_sheet        = HUI_L3_NONE;
    st->l3_return_modal = HUI_MODAL_NONE;
    st->hub_focus       = (st->active_tab >= HUI_TAB_CAPTURE) ? ((int)st->active_tab - 1) : 0;
    st->dirty           = true;
}

void hui_open_setting_modal(hui_state_t *st, hui_setting_id_t id) {
    if (!st || st->fsm_screen == HUI_FSM_NONE) return;
    st->pressed_tile = -1;
    st->l3_sheet = HUI_L3_NONE;
    st->l3_return_modal = HUI_MODAL_NONE;
    st->l3_page = 0;
    st->wb_tint_view = false;

    if (id == HUI_SET_STORAGE_INFO) {
        if (!hui_fsm_apply(st, HUI_FSM_EV_OPEN_SHEET)) return;
        st->modal = HUI_MODAL_STORAGE_RO;
        st->picker_setting = id;
        st->dirty = true;
        return;
    }
    if (id == HUI_SET_PROFILES_MR) {
        hui_open_profiles(st);
        return;
    }
    if (id == HUI_SET_CONTROLS_DIALS) {
        hui_open_l3_sheet(st, HUI_L3_CONTROLS_HW, false);
        return;
    }
    if (id == HUI_SET_CONNECTIVITY) {
        hui_open_l3_sheet(st, HUI_L3_CONNECTIVITY_PWR, false);
        return;
    }
    if (id == HUI_SET_CAMERA_SAFETY) {
        hui_open_l3_sheet(st, HUI_L3_CAMERA_SAFETY, false);
        return;
    }

    if (hui_setting_is_toggle(id)) {
        int cur = hui_setting_get(st, id);
        hui_setting_set(st, id, cur ? 0 : 1);
        return;
    }

    if (!hui_fsm_apply(st, HUI_FSM_EV_OPEN_SHEET)) return;
    st->picker_setting = id;
    if (hui_setting_is_scale(id)) {
        st->modal = HUI_MODAL_PICKER_SCALE;
    } else {
        st->modal = HUI_MODAL_PICKER_OPTIONS;
        st->picker_focus = hui_setting_get(st, id);
    }
    st->dirty = true;
}

/* ---- Helper: Set setting from horizontal fader touch X ---- */

static void apply_fader_touch(hui_state_t *st, hui_setting_id_t sid, hui_rect_t fr, int x) {
    if (sid == HUI_SET_WHITE_BALANCE) sid = HUI_SET_WB_KELVIN;
    int cnt = hui_setting_count(sid);
    if (cnt <= 1 || fr.w <= 8) return;
    int pad = 6;
    int span = fr.w - pad * 2;
    int rel = hui_clampi(x - (fr.x + pad), 0, span);
    int target = (rel * (cnt - 1) + span / 2) / span;
    hui_setting_set(st, sid, target);
}

/* ---- L0 Live View Bottom Ribbon Touch (SS/F/ISO/EV/WB/AF open picker; MENU opens GRID) ---- */

static bool handle_touch_l0(hui_state_t *st, hui_event_t ev) {
    if (st->l0_mode == HUI_L0_CLEAN) return false;
    if (ev.type != HUI_EVT_TOUCH_DOWN) return false;

    int bot_y = (st->l0_mode == HUI_L0_FULL) ? (HUI_HEIGHT - 72) : (HUI_HEIGHT - 60);
    if (ev.y >= bot_y) {
        hui_rect_t menu_r = hui_layout_l0_ribbon_pill(6);
        if (ev.x >= menu_r.x) {
            return hui_fsm_apply(st, HUI_FSM_EV_MENU);
        }
        int idx = ev.x / 90;
        if (idx >= 0 && idx < 6) {
            bool is_movie = (st->cam.shoot_mode == HUI_MODE_MOVIE);
            hui_setting_id_t ids[6] = {
                HUI_SET_SHUTTER,
                HUI_SET_APERTURE,
                HUI_SET_ISO,
                is_movie ? HUI_SET_AUDIO_GAIN : HUI_SET_EV_COMP,
                HUI_SET_WHITE_BALANCE,
                HUI_SET_AF_MODE
            };
            hui_tab_t tabs[6] = {
                HUI_TAB_CONTROL,
                HUI_TAB_CONTROL,
                HUI_TAB_CONTROL,
                is_movie ? HUI_TAB_VIDEO : HUI_TAB_CONTROL,
                HUI_TAB_CONTROL,
                HUI_TAB_FOCUS
            };
            hui_fsm_apply(st, HUI_FSM_EV_MENU);
            hui_switch_tab(st, tabs[idx]);
            hui_open_setting_modal(st, ids[idx]);
            return true;
        }
    }
    return false;
}

/* ---- Inline Sub-Controls Touch Handler ---- */

static bool handle_touch_inline_ctrls(hui_state_t *st, hui_setting_id_t parent_id, int x, int y) {
    hui_inline_ctrl_t ctrls[HUI_MAX_INLINE];
    int cnt = hui_setting_get_inline_ctrls(parent_id, ctrls, HUI_MAX_INLINE);
    for (int i = 0; i < cnt; ++i) {
        if (hui_rect_contains(hui_layout_picker_inline_btn(i, cnt), x, y)) {
            hui_setting_id_t sid = ctrls[i].setting_id;
            hui_setting_cycle(st, sid);
            if (sid == HUI_SET_PRECAPTURE_ON && st->cam.precapture_on) {
                hui_setting_set(st, HUI_SET_SHUTTER_TYPE, 2);
                hui_show_toast(st, "Pre-Capture Active (Electronic Shutter)");
            }
            return true;
        }
    }
    return false;
}

/* ---- Pure-Integer 2D White Balance Tint Pad Mapping ---- */

static void update_wb_tint_from_point(hui_state_t *st, int x, int y) {
    hui_rect_t pad = hui_layout_wb_tint_pad();
    int cx = pad.x + pad.w / 2;
    int cy = pad.y + pad.h / 2;
    int half_span = (pad.w * 44) / 100;
    if (half_span < 1) half_span = 1;
    int dx = x - cx;
    int dy = cy - y;
    int ab = (dx >= 0) ? ((dx * 14 + half_span / 2) / half_span)
                       : -(((-dx) * 14 + half_span / 2) / half_span);
    int gm = (dy >= 0) ? ((dy * 14 + half_span / 2) / half_span)
                       : -(((-dy) * 14 + half_span / 2) / half_span);
    hui_set_wb_shift(st, ab, gm);
}

/* ---- L2 Scale Picker Touch Handling (Symmetric Drag + Tap-to-Jump + Split WB!) ---- */

static int div_round_nearest(int num, int den) {
    if (den <= 0) return 0;
    int half = den / 2;
    return (num >= 0) ? ((num + half) / den) : -(((-num) + half) / den);
}

static void scale_bounds(const hui_state_t *st, hui_setting_id_t scale_id, int *out_min, int *out_max) {
    int cnt = hui_setting_count(scale_id);
    int lo = 0, hi = (cnt > 0) ? (cnt - 1) : 0;
    if (scale_id == HUI_SET_APERTURE &&
        st->cam.lens_f_min_idx >= 0 && st->cam.lens_f_max_idx < cnt &&
        st->cam.lens_f_min_idx <= st->cam.lens_f_max_idx) {
        lo = st->cam.lens_f_min_idx;
        hi = st->cam.lens_f_max_idx;
    }
    *out_min = lo;
    *out_max = hi;
}

/* Pure deterministic 1:1 finger-position mapping with stronger magnetic detents on big ticks.
 * Major ticks capture +/-76% of step_px (2x wider than minor ticks), strictly monotonic, zero inertia. */
static int scale_snap_target(hui_setting_id_t scale_id, int pos_px, int step_px,
                             int min_idx, int max_idx) {
    int raw = div_round_nearest(pos_px, step_px);
    int target = hui_clampi(raw, min_idx, max_idx);
    if (hui_setting_major_stride(scale_id) > 1 && !hui_setting_is_major_tick(scale_id, target)) {
        int snap_r = (step_px * 76) / 100;
        int best = target;
        int best_d = snap_r + 1;
        for (int dir = -1; dir <= 1; dir += 2) {
            int nb = target + dir;
            if (nb >= min_idx && nb <= max_idx && hui_setting_is_major_tick(scale_id, nb)) {
                int d = pos_px - nb * step_px;
                if (d < 0) d = -d;
                if (d <= snap_r && d < best_d) {
                    best_d = d;
                    best = nb;
                }
            }
        }
        target = best;
    }
    return target;
}

static void handle_touch_scale_picker(hui_state_t *st, hui_event_t ev) {
    hui_setting_id_t setting = st->picker_setting;
    bool is_wb = (setting == HUI_SET_WHITE_BALANCE);
    hui_setting_id_t scale_id = is_wb ? HUI_SET_WB_KELVIN : setting;

    if (ev.type == HUI_EVT_TOUCH_DOWN) {
        if (hui_rect_contains(hui_layout_picker_back_btn(), ev.x, ev.y)) {
            if (is_wb && st->wb_tint_view) {
                st->wb_tint_view = false;
                st->dirty = true;
            } else {
                hui_close_modal(st);
            }
            return;
        }
        if (hui_rect_contains(hui_layout_picker_done_btn(), ev.x, ev.y)) {
            hui_state_set_overlay(st, false);
            return;
        }

        if (is_wb) {
            /* Header aux button toggles TEMP <-> TINT */
            if (hui_rect_contains(hui_layout_picker_more_btn(), ev.x, ev.y)) {
                st->wb_tint_view = !st->wb_tint_view;
                st->dragging_scale = false;
                st->dragging_wb_pad = false;
                st->dirty = true;
                return;
            }
            if (st->wb_tint_view) {
                if (hui_rect_contains(hui_layout_wb_tint_pad(), ev.x, ev.y)) {
                    st->dragging_wb_pad = true;
                    update_wb_tint_from_point(st, ev.x, ev.y);
                    return;
                }
                if (hui_rect_contains(hui_layout_wb_tint_reset_btn(), ev.x, ev.y)) {
                    hui_set_wb_shift(st, 0, 0);
                    hui_show_toast(st, "WB Tint Reset (A0 G0)");
                    return;
                }
                if (hui_rect_contains(hui_layout_wb_tint_awb_btn(), ev.x, ev.y)) {
                    hui_setting_cycle(st, HUI_SET_AWB_PRIORITY);
                    return;
                }
                if (hui_rect_contains(hui_layout_wb_tint_back_btn(), ev.x, ev.y)) {
                    st->wb_tint_view = false;
                    st->dirty = true;
                    return;
                }
                return;
            }
            /* TEMP View */
            if (hui_rect_contains(hui_layout_wb_scale_track(), ev.x, ev.y)) {
                st->dragging_scale = true;
                st->drag_moved     = false;
                st->drag_start_x   = ev.x;
                st->drag_start_val = hui_setting_get(st, scale_id);
                st->drag_px_accum  = 0;
                st->dirty = true;
                return;
            }
            hui_preset_item_t presets[HUI_MAX_PRESETS];
            int pcnt = hui_setting_get_presets(HUI_SET_WB_KELVIN, presets, HUI_MAX_PRESETS);
            for (int i = 0; i < pcnt; ++i) {
                if (hui_rect_contains(hui_layout_wb_preset_btn(i, pcnt), ev.x, ev.y)) {
                    hui_setting_set(st, HUI_SET_WB_KELVIN, presets[i].value_idx);
                    return;
                }
            }
            if (hui_rect_contains(hui_layout_wb_mode_card(), ev.x, ev.y)) {
                hui_setting_cycle(st, HUI_SET_WHITE_BALANCE);
                return;
            }
            if (hui_rect_contains(hui_layout_wb_tint_card(), ev.x, ev.y)) {
                st->wb_tint_view = true;
                st->dirty = true;
                return;
            }
            return;
        }

        hui_l3_sheet_t l3 = hui_setting_l3_sheet(setting);
        if (l3 != HUI_L3_NONE && hui_rect_contains(hui_layout_picker_more_btn(), ev.x, ev.y)) {
            hui_open_l3_sheet(st, l3, true);
            return;
        }

        if (setting == HUI_SET_ISO) {
            int lo = 4, hi = 11;
            hui_iso_dual_gain_indices(st, &lo, &hi);
            int slot_vals[3] = { lo, hi, 0 };
            for (int i = 0; i < 3; ++i) {
                if (hui_rect_contains(hui_layout_iso_dual_card(i), ev.x, ev.y)) {
                    hui_setting_set(st, HUI_SET_ISO, slot_vals[i]);
                    return;
                }
            }
            if (hui_rect_contains(hui_layout_iso_scale_track(), ev.x, ev.y)) {
                st->dragging_scale = true;
                st->drag_moved     = false;
                st->drag_start_x   = ev.x;
                st->drag_start_val = hui_setting_get(st, scale_id);
                st->drag_px_accum  = 0;
                st->dirty = true;
                return;
            }
            handle_touch_inline_ctrls(st, setting, ev.x, ev.y);
            return;
        }

        if (hui_rect_contains(hui_layout_picker_scale_track(), ev.x, ev.y)) {
            st->dragging_scale = true;
            st->drag_moved     = false;
            st->drag_start_x   = ev.x;
            st->drag_start_val = hui_setting_get(st, scale_id);
            st->drag_px_accum  = 0;
            st->dirty = true;
            return;
        }

        hui_preset_item_t presets[HUI_MAX_PRESETS];
        int pcount = hui_setting_get_presets_for_state(st, scale_id, presets, HUI_MAX_PRESETS);
        for (int i = 0; i < pcount; ++i) {
            if (hui_rect_contains(hui_layout_picker_preset_btn(i, pcount), ev.x, ev.y)) {
                hui_setting_set(st, scale_id, presets[i].value_idx);
                return;
            }
        }

        handle_touch_inline_ctrls(st, setting, ev.x, ev.y);
    } else if (ev.type == HUI_EVT_TOUCH_MOVE) {
        if (st->dragging_wb_pad) {
            update_wb_tint_from_point(st, ev.x, ev.y);
            return;
        }
        if (st->dragging_scale) {
            int dx = ev.x - st->drag_start_x;
            if (!st->drag_moved && (dx >= 6 || dx <= -6)) {
                st->drag_moved = true;
            }
            if (!st->drag_moved) return;

            int step_px = hui_layout_scale_step_px(scale_id);
            int min_idx = 0, max_idx = 0;
            scale_bounds(st, scale_id, &min_idx, &max_idx);

            /* Continuous ruler coordinate matching 1:1 finger drag (drag left -> higher index) */
            int pos_px = st->drag_start_val * step_px - dx;
            int min_px = min_idx * step_px;
            int max_px = max_idx * step_px;
            if (pos_px < min_px) {
                pos_px = min_px;
                st->drag_start_x = ev.x + (min_idx - st->drag_start_val) * step_px;
            } else if (pos_px > max_px) {
                pos_px = max_px;
                st->drag_start_x = ev.x + (max_idx - st->drag_start_val) * step_px;
            }

            int target = scale_snap_target(scale_id, pos_px, step_px, min_idx, max_idx);
            int old_val = hui_setting_get(st, scale_id);
            if (target != old_val) {
                hui_setting_set(st, scale_id, target);
            }

            int raw_rem = target * step_px - pos_px;
            int rem_px;
            if ((target == min_idx && raw_rem > 0) || (target == max_idx && raw_rem < 0)) {
                rem_px = 0;
            } else if (hui_setting_major_stride(scale_id) > 1 && hui_setting_is_major_tick(scale_id, target)) {
                /* Tactile major-tick detent: needle hugs the big tick until you pull out of its notch */
                rem_px = (raw_rem * 3) / 8;
            } else {
                rem_px = (raw_rem * 3) / 4;
            }
            if (st->drag_px_accum != rem_px) {
                st->drag_px_accum = rem_px;
                st->dirty = true;
            }
        }
    } else if (ev.type == HUI_EVT_TOUCH_UP) {
        bool was_tap = (st->dragging_scale && !st->drag_moved);
        if (st->dragging_scale || st->dragging_wb_pad) {
            st->dragging_scale  = false;
            st->dragging_wb_pad = false;
            st->drag_moved      = false;
            st->drag_px_accum   = 0;
            st->dirty = true;
        }
        if (was_tap) {
            hui_rect_t trk = is_wb ? hui_layout_wb_scale_track()
                                   : (scale_id == HUI_SET_ISO ? hui_layout_iso_scale_track()
                                                              : hui_layout_picker_scale_track());
            int center_x = trk.x + trk.w / 2;
            int step_px  = hui_layout_scale_step_px(scale_id);
            int min_idx = 0, max_idx = 0;
            scale_bounds(st, scale_id, &min_idx, &max_idx);
            int cur_val = hui_setting_get(st, scale_id);
            int tap_pos_px = cur_val * step_px + (st->drag_start_x - center_x);
            int target = scale_snap_target(scale_id, tap_pos_px, step_px, min_idx, max_idx);
            if (target != cur_val) {
                hui_setting_set(st, scale_id, target);
            }
        }
    }
}

/* ---- L2 Option Grid Touch Handling ---- */

static void handle_touch_option_picker(hui_state_t *st, hui_event_t ev) {
    if (ev.type != HUI_EVT_TOUCH_DOWN) return;

    if (hui_rect_contains(hui_layout_picker_back_btn(), ev.x, ev.y)) {
        hui_close_modal(st);
        return;
    }
    if (hui_rect_contains(hui_layout_picker_done_btn(), ev.x, ev.y)) {
        hui_state_set_overlay(st, false);
        return;
    }

    hui_l3_sheet_t l3 = hui_setting_l3_sheet(st->picker_setting);
    if (l3 != HUI_L3_NONE && hui_rect_contains(hui_layout_picker_more_btn(), ev.x, ev.y)) {
        hui_open_l3_sheet(st, l3, true);
        return;
    }

    hui_inline_ctrl_t ctrls[HUI_MAX_INLINE];
    bool has_inline = (hui_setting_get_inline_ctrls(st->picker_setting, ctrls, HUI_MAX_INLINE) > 0);
    if (has_inline && handle_touch_inline_ctrls(st, st->picker_setting, ev.x, ev.y)) {
        return;
    }

    int count = hui_setting_count(st->picker_setting);
    for (int i = 0; i < count; ++i) {
        if (hui_rect_contains(hui_layout_picker_option_card(i, count, has_inline), ev.x, ev.y)) {
            st->picker_focus = i;
            hui_resolve_option_conflict(st, st->picker_setting, i);
            st->dirty = true;
            return;
        }
    }
}

/* ---- L2 Read-Only Storage Modal Touch Handling ---- */

static void handle_touch_storage_modal(hui_state_t *st, hui_event_t ev) {
    if (ev.type != HUI_EVT_TOUCH_DOWN) return;

    if (hui_rect_contains(hui_layout_picker_back_btn(), ev.x, ev.y)) {
        hui_close_modal(st);
        return;
    }
    if (hui_rect_contains(hui_layout_picker_done_btn(), ev.x, ev.y)) {
        hui_state_set_overlay(st, false);
        return;
    }
    if (hui_rect_contains(hui_layout_storage_routing_btn(), ev.x, ev.y)) {
        hui_setting_cycle(st, HUI_SET_DUAL_SLOT_MODE);
        return;
    }
}

/* ---- Paginated 4-Row L3 Pro Sheet Touch & Scrubbing ---- */

static void activate_l3_item_step(hui_state_t *st, const hui_l3_item_t *item, int delta) {
    if (!item) return;
    if (item->kind == HUI_L3_ITEM_EXIT_STOCK) {
        trigger_exit_to_stock(st);
    } else if (item->kind == HUI_L3_ITEM_POOL_BIT) {
        hui_toggle_auto_pool_bit(st, item->pool_bit);
    } else if (item->kind == HUI_L3_ITEM_SETTING) {
        if (delta == 0) {
            hui_setting_cycle(st, item->setting_id);
        } else {
            hui_setting_step(st, item->setting_id, delta);
        }
    }
}

static void handle_touch_l3_sheet(hui_state_t *st, hui_event_t ev) {
    hui_l3_item_t items[HUI_MAX_L3_ROWS];
    int total = hui_l3_sheet_get_items(st, st->l3_sheet, items, HUI_MAX_L3_ROWS);
    int pages = (total + HUI_L3_PAGE_SIZE - 1) / HUI_L3_PAGE_SIZE;
    if (pages < 1) pages = 1;
    int page = hui_clampi(st->l3_page, 0, pages - 1);
    int start_idx = page * HUI_L3_PAGE_SIZE;
    int vis_count = total - start_idx;
    if (vis_count > HUI_L3_PAGE_SIZE) vis_count = HUI_L3_PAGE_SIZE;

    if (ev.type == HUI_EVT_TOUCH_MOVE) {
        if (st->dragging_l3_fader && st->l3_drag_row >= 0 && st->l3_drag_row < total) {
            int k = st->l3_drag_row - start_idx;
            if (k >= 0 && k < vis_count) {
                hui_rect_t ctrl = hui_layout_l3_ctrl_col(k, vis_count);
                hui_rect_t fader_r = {ctrl.x, ctrl.y, ctrl.w - 82, ctrl.h};
                apply_fader_touch(st, items[st->l3_drag_row].setting_id, fader_r, ev.x);
            }
        }
        return;
    }
    if (ev.type == HUI_EVT_TOUCH_UP) {
        st->dragging_l3_fader = false;
        st->l3_drag_row = -1;
        return;
    }
    if (ev.type != HUI_EVT_TOUCH_DOWN) return;

    if (hui_rect_contains(hui_layout_l3_breadcrumb_btn(), ev.x, ev.y)) {
        hui_close_modal(st);
        return;
    }
    if (pages > 1 && hui_rect_contains(hui_layout_picker_more_btn(), ev.x, ev.y)) {
        st->l3_page = (page + 1) % pages;
        st->l3_focus = st->l3_page * HUI_L3_PAGE_SIZE;
        st->dirty = true;
        return;
    }
    if (hui_rect_contains(hui_layout_picker_done_btn(), ev.x, ev.y)) {
        st->l3_return_modal = HUI_MODAL_NONE;
        hui_state_set_overlay(st, false);
        return;
    }

    for (int k = 0; k < vis_count; ++k) {
        int i = start_idx + k;
        hui_rect_t row = hui_layout_l3_card(k, vis_count);
        if (!hui_rect_contains(row, ev.x, ev.y)) continue;

        st->l3_focus = i;
        st->dirty = true;
        hui_rect_t ctrl = hui_layout_l3_ctrl_col(k, vis_count);

        if (items[i].kind == HUI_L3_ITEM_EXIT_STOCK) {
            trigger_exit_to_stock(st);
            return;
        }
        if (items[i].kind == HUI_L3_ITEM_READONLY) {
            return;
        }
        if (items[i].kind == HUI_L3_ITEM_POOL_BIT) {
            hui_rect_t seg = {ctrl.x + ctrl.w - 196, ctrl.y, 196, ctrl.h};
            if (ev.x >= seg.x && ev.x < seg.x + seg.w) {
                bool want_on = (ev.x >= seg.x + 98);
                bool cur_on  = ((st->cam.auto_pool_mask & (1u << items[i].pool_bit)) != 0);
                if (want_on != cur_on) hui_toggle_auto_pool_bit(st, items[i].pool_bit);
            } else {
                hui_toggle_auto_pool_bit(st, items[i].pool_bit);
            }
            return;
        }

        hui_setting_id_t sid = items[i].setting_id;
        int opt_cnt = hui_setting_count(sid);

        if (hui_setting_is_toggle(sid)) {
            hui_rect_t seg = {ctrl.x + ctrl.w - 196, ctrl.y, 196, ctrl.h};
            if (ev.x >= seg.x && ev.x < seg.x + seg.w) {
                hui_setting_set(st, sid, (ev.x >= seg.x + 98) ? 1 : 0);
            } else {
                hui_setting_cycle(st, sid);
            }
            return;
        }

        if (hui_setting_is_l3_fader(sid)) {
            hui_rect_t fader_r = {ctrl.x, ctrl.y, ctrl.w - 82, ctrl.h};
            if (ev.x >= ctrl.x - 10 && ev.x <= ctrl.x + ctrl.w + 10) {
                st->dragging_l3_fader = true;
                st->l3_drag_row = i;
                apply_fader_touch(st, sid, fader_r, ev.x);
            } else {
                activate_l3_item_step(st, &items[i], 0);
            }
            return;
        }

        if (hui_l3_use_segmented(sid, ctrl.w)) {
            if (ev.x >= ctrl.x && ev.x < ctrl.x + ctrl.w && opt_cnt >= 2) {
                int seg_idx = ((ev.x - ctrl.x) * opt_cnt) / ctrl.w;
                seg_idx = hui_clampi(seg_idx, 0, opt_cnt - 1);
                hui_setting_set(st, sid, seg_idx);
                return;
            }
        } else if (ev.x >= ctrl.x && ev.x < ctrl.x + ctrl.w && opt_cnt >= 2) {
            /* Spacious ‹ Value › stepper: left 48px steps -1, center/right steps +1 */
            if (ev.x < ctrl.x + 48) {
                activate_l3_item_step(st, &items[i], -1);
            } else {
                activate_l3_item_step(st, &items[i], +1);
            }
            return;
        }

        activate_l3_item_step(st, &items[i], 0);
        return;
    }
}

/* ---- Hasselblad 2x2 Category Hub Touch Handling ---- */

static void handle_touch_hub(hui_state_t *st, hui_event_t ev) {
    if (ev.type != HUI_EVT_TOUCH_DOWN) return;

    if (hui_rect_contains(hui_layout_picker_back_btn(), ev.x, ev.y)) {
        hui_close_modal(st);
        return;
    }
    if (hui_rect_contains(hui_layout_picker_done_btn(), ev.x, ev.y)) {
        hui_state_set_overlay(st, false);
        return;
    }

    static const hui_tab_t k_hub_tabs[4] = {
        HUI_TAB_CAPTURE, HUI_TAB_FOCUS, HUI_TAB_VIDEO, HUI_TAB_SYSTEM
    };
    for (int i = 0; i < 4; ++i) {
        if (hui_rect_contains(hui_layout_hub_card(i), ev.x, ev.y)) {
            st->hub_focus = i;
            hui_switch_tab(st, k_hub_tabs[i]);
            return;
        }
    }
}

/* ---- Quick Profiles (MR1-MR4) Touch Handling ---- */

static void handle_touch_profiles(hui_state_t *st, hui_event_t ev) {
    if (ev.type != HUI_EVT_TOUCH_DOWN) return;

    if (hui_rect_contains(hui_layout_picker_back_btn(), ev.x, ev.y)) {
        hui_close_modal(st);
        return;
    }
    if (hui_rect_contains(hui_layout_picker_done_btn(), ev.x, ev.y)) {
        hui_state_set_overlay(st, false);
        return;
    }

    for (int i = 0; i < 5; ++i) {
        if (hui_rect_contains(hui_layout_profile_mode_btn(i), ev.x, ev.y)) {
            st->cam.shoot_mode = (hui_shoot_mode_t)i;
            st->cam.active_profile = -1;
            st->dirty = true;
            char msg[48];
            hui_str_copy(msg, (int)sizeof(msg), "Shooting Mode: ");
            hui_str_cat(msg, (int)sizeof(msg), hui_shoot_mode_str((hui_shoot_mode_t)i));
            hui_show_toast(st, msg);
            return;
        }
    }

    for (int i = 0; i < HUI_PROFILE_COUNT; ++i) {
        if (hui_rect_contains(hui_layout_profile_card(i), ev.x, ev.y)) {
            st->profile_focus = i;
            hui_apply_profile(st, i);
            return;
        }
    }
}

/* ---- FIND Plain-English Quick-Jump Touch Handling ---- */

static void activate_find_item(hui_state_t *st, const hui_find_item_t *it) {
    if (!it) return;
    if (it->is_exit_stock) {
        trigger_exit_to_stock(st);
        return;
    }
    st->active_tab = it->target_tab;
    st->direct_from_l0 = false;
    if (it->target_l3 != HUI_L3_NONE) {
        st->picker_setting = it->target_setting;
        st->modal = hui_setting_is_scale(it->target_setting) ? HUI_MODAL_PICKER_SCALE : HUI_MODAL_PICKER_OPTIONS;
        hui_open_l3_sheet(st, it->target_l3, true);
    } else {
        hui_open_setting_modal(st, it->target_setting);
    }
}

static void handle_touch_find(hui_state_t *st, hui_event_t ev) {
    if (ev.type != HUI_EVT_TOUCH_DOWN) return;

    if (hui_rect_contains(hui_layout_picker_back_btn(), ev.x, ev.y)) {
        hui_close_modal(st);
        return;
    }
    if (hui_rect_contains(hui_layout_picker_done_btn(), ev.x, ev.y)) {
        hui_state_set_overlay(st, false);
        return;
    }

    for (int i = 0; i < HUI_FIND_CAT_COUNT; ++i) {
        if (hui_rect_contains(hui_layout_find_cat_tab(i), ev.x, ev.y)) {
            st->find_cat = (hui_find_cat_t)i;
            st->find_focus = 0;
            st->dirty = true;
            return;
        }
    }

    hui_find_item_t items[HUI_MAX_FIND_ITEMS];
    int cnt = hui_find_get_items(st->find_cat, items, HUI_MAX_FIND_ITEMS);
    for (int i = 0; i < cnt; ++i) {
        if (hui_rect_contains(hui_layout_find_card(i), ev.x, ev.y)) {
            st->find_focus = i;
            activate_find_item(st, &items[i]);
            return;
        }
    }
}

/* ---- Layout 1 Input: Right-Thumb Telephoto Deck ---- */

static void handle_touch_right_thumb(hui_state_t *st, hui_event_t ev) {
    if (ev.type == HUI_EVT_TOUCH_DOWN) {
        st->root_drag_active = false;
        st->root_drag_moved  = false;
        st->root_drag_slot   = -1;

        /* Tap left 60% live view -> instant 1-tap dismiss back to pure viewfinder */
        if (ev.x < HUI_RT_DOCK_X) {
            hui_state_set_overlay(st, false);
            return;
        }
        if (hui_rect_contains(hui_layout_rt_close(), ev.x, ev.y)) {
            hui_state_set_overlay(st, false);
            return;
        }
        for (int i = 0; i < 4; ++i) {
            if (hui_rect_contains(hui_layout_rt_tab(i), ev.x, ev.y)) {
                hui_switch_tab(st, (hui_tab_t)i);
                if (st->focused_tile >= HUI_RT_ROWS) st->focused_tile = 0;
                return;
            }
        }

        int fi = hui_clampi(st->focused_tile, 0, HUI_RT_ROWS - 1);
        hui_setting_id_t cur_sid = hui_rt_row_setting(st, fi);

        if (hui_rect_contains(hui_layout_rt_scrub_minus(), ev.x, ev.y)) {
            hui_setting_step(st, cur_sid, -1);
            return;
        }
        if (hui_rect_contains(hui_layout_rt_scrub_plus(), ev.x, ev.y)) {
            hui_setting_step(st, cur_sid, +1);
            return;
        }
        if (hui_rect_contains(hui_layout_rt_scrub_track(), ev.x, ev.y)) {
            hui_setting_id_t sid = (cur_sid == HUI_SET_WHITE_BALANCE) ? HUI_SET_WB_KELVIN : cur_sid;
            st->root_drag_active    = true;
            st->root_drag_slot      = 100 + fi; /* scrub bar */
            st->root_drag_start_x   = ev.x;
            st->root_drag_start_val = hui_setting_get(st, sid);
            st->root_drag_moved     = false;
            st->dirty = true;
            return;
        }

        for (int i = 0; i < HUI_RT_ROWS; ++i) {
            if (hui_rect_contains(hui_layout_rt_row(i), ev.x, ev.y)) {
                hui_setting_id_t rsid = hui_rt_row_setting(st, i);
                if (hui_rect_contains(hui_layout_rt_row_detail(i), ev.x, ev.y)) {
                    st->focused_tile = i;
                    hui_open_setting_modal(st, rsid);
                    return;
                }
                hui_setting_id_t drag_sid = (rsid == HUI_SET_WHITE_BALANCE) ? HUI_SET_WB_KELVIN : rsid;
                st->root_drag_active    = true;
                st->root_drag_slot      = i;
                st->root_drag_start_x   = ev.x;
                st->root_drag_start_val = hui_setting_get(st, drag_sid);
                st->root_drag_moved     = false;
                st->pressed_tile        = (st->focused_tile == i) ? i : -1;
                st->focused_tile        = i;
                st->dirty = true;
                return;
            }
        }
    } else if (ev.type == HUI_EVT_TOUCH_MOVE) {
        if (!st->root_drag_active) return;
        int dx = ev.x - st->root_drag_start_x;
        if (!st->root_drag_moved && (dx >= 8 || dx <= -8)) {
            st->root_drag_moved = true;
        }
        if (!st->root_drag_moved) return;
        int row = (st->root_drag_slot >= 100) ? (st->root_drag_slot - 100) : st->root_drag_slot;
        if (row < 0 || row >= HUI_RT_ROWS) return;
        hui_setting_id_t rsid = hui_rt_row_setting(st, row);
        hui_setting_id_t sid  = (rsid == HUI_SET_WHITE_BALANCE) ? HUI_SET_WB_KELVIN : rsid;
        int cnt = hui_setting_count(sid);
        if (cnt <= 1) return;
        int step_px = (cnt <= 12) ? 26 : 16;
        int target = hui_clampi(st->root_drag_start_val - div_round_nearest(dx, step_px), 0, cnt - 1);
        if (target != hui_setting_get(st, sid)) {
            hui_setting_set(st, sid, target);
        }
    } else if (ev.type == HUI_EVT_TOUCH_UP) {
        if (st->root_drag_active) {
            bool moved = st->root_drag_moved;
            int slot   = st->root_drag_slot;
            int was_focused_row = st->pressed_tile;
            st->root_drag_active = false;
            st->root_drag_moved  = false;
            st->root_drag_slot   = -1;
            st->pressed_tile     = -1;
            if (!moved) {
                if (slot >= 100) {
                    /* Tap left/right half of scrub track steps -1/+1 */
                    hui_rect_t trk = hui_layout_rt_scrub_track();
                    int row = slot - 100;
                    hui_setting_step(st, hui_rt_row_setting(st, row), (ev.x < trk.x + trk.w / 2) ? -1 : +1);
                } else if (slot >= 0 && slot < HUI_RT_ROWS && slot == was_focused_row) {
                    /* Second tap on already-focused row opens its full L2/L3 picker */
                    hui_open_setting_modal(st, hui_rt_row_setting(st, slot));
                }
            }
            st->dirty = true;
        }
    }
}

/* ---- Layout 2 Input: Direct-Ring Exposure Deck (LOCK / AUTO + Mechanical Barrels) ---- */

static void dr_toggle_barrel_lock(hui_state_t *st, int idx) {
    if (idx == 0) {
        /* Toggle Shutter LOCK <-> AUTO (M <-> A, S <-> P) */
        if (st->cam.shoot_mode == HUI_MODE_M || st->cam.shoot_mode == HUI_MODE_MOVIE) st->cam.shoot_mode = HUI_MODE_A;
        else if (st->cam.shoot_mode == HUI_MODE_A) st->cam.shoot_mode = HUI_MODE_M;
        else if (st->cam.shoot_mode == HUI_MODE_S) st->cam.shoot_mode = HUI_MODE_P;
        else if (st->cam.shoot_mode == HUI_MODE_P) st->cam.shoot_mode = HUI_MODE_S;
        st->dirty = true;
    } else if (idx == 1) {
        /* Toggle Aperture LOCK <-> AUTO (M <-> S, A <-> P) */
        if (st->cam.shoot_mode == HUI_MODE_M || st->cam.shoot_mode == HUI_MODE_MOVIE) st->cam.shoot_mode = HUI_MODE_S;
        else if (st->cam.shoot_mode == HUI_MODE_S) st->cam.shoot_mode = HUI_MODE_M;
        else if (st->cam.shoot_mode == HUI_MODE_A) st->cam.shoot_mode = HUI_MODE_P;
        else if (st->cam.shoot_mode == HUI_MODE_P) st->cam.shoot_mode = HUI_MODE_A;
        st->dirty = true;
    } else if (idx == 2) {
        /* Toggle ISO AUTO (0) <-> Manual saved ISO */
        if (st->cam.iso_idx == 0) {
            int restore = st->cam.saved_manual_iso_idx > 0 ? st->cam.saved_manual_iso_idx : 13;
            hui_setting_set(st, HUI_SET_ISO, restore);
        } else {
            st->cam.saved_manual_iso_idx = st->cam.iso_idx;
            hui_setting_set(st, HUI_SET_ISO, 0);
        }
    } else if (idx == 3) {
        /* Zero EV compensation */
        hui_setting_set(st, HUI_SET_EV_COMP, 15);
    }
}

static void dr_ensure_barrel_manual(hui_state_t *st, int idx) {
    if (idx == 0) {
        if (st->cam.shoot_mode == HUI_MODE_A) st->cam.shoot_mode = HUI_MODE_M;
        else if (st->cam.shoot_mode == HUI_MODE_P) st->cam.shoot_mode = HUI_MODE_S;
    } else if (idx == 1) {
        if (st->cam.shoot_mode == HUI_MODE_S) st->cam.shoot_mode = HUI_MODE_M;
        else if (st->cam.shoot_mode == HUI_MODE_P) st->cam.shoot_mode = HUI_MODE_A;
    } else if (idx == 2 && st->cam.iso_idx == 0) {
        int restore = st->cam.saved_manual_iso_idx > 0 ? st->cam.saved_manual_iso_idx : 13;
        hui_setting_set(st, HUI_SET_ISO, restore);
    }
}

static void handle_touch_direct_rings(hui_state_t *st, hui_event_t ev) {
    if (ev.type == HUI_EVT_TOUCH_DOWN) {
        st->root_drag_active = false;
        st->root_drag_moved  = false;
        st->root_drag_slot   = -1;

        if (hui_rect_contains(hui_layout_dr_close(), ev.x, ev.y)) {
            hui_state_set_overlay(st, false);
            return;
        }

        for (int i = 0; i < HUI_DR_BARRELS; ++i) {
            if (!hui_rect_contains(hui_layout_dr_barrel(i), ev.x, ev.y)) continue;
            st->focused_tile = i;
            if (hui_rect_contains(hui_layout_dr_lock_btn(i), ev.x, ev.y)) {
                dr_toggle_barrel_lock(st, i);
                return;
            }
            if (hui_rect_contains(hui_layout_dr_scale_well(i), ev.x, ev.y)) {
                hui_setting_id_t sid = hui_dr_barrel_setting(i);
                st->root_drag_active    = true;
                st->root_drag_slot      = i;
                st->root_drag_start_x   = ev.x;
                st->root_drag_start_val = hui_setting_get(st, sid);
                st->root_drag_moved     = false;
                st->dirty = true;
                return;
            }
            /* Tapping the center value label opens full L2 picker for deep presets / L3 Pro */
            hui_open_setting_modal(st, hui_dr_barrel_setting(i));
            return;
        }

        for (int i = 0; i < 4; ++i) {
            if (hui_rect_contains(hui_layout_dr_bottom_pad(i), ev.x, ev.y)) {
                st->focused_tile = 4 + i;
                if (i == 0)      hui_open_setting_modal(st, HUI_SET_WHITE_BALANCE);
                else if (i == 1) hui_open_setting_modal(st, HUI_SET_AF_MODE);
                else if (i == 2) hui_open_setting_modal(st, HUI_SET_DRIVE_MODE);
                else             hui_open_hub(st);
                return;
            }
        }
    } else if (ev.type == HUI_EVT_TOUCH_MOVE) {
        if (!st->root_drag_active) return;
        int i = st->root_drag_slot;
        if (i < 0 || i >= HUI_DR_BARRELS) return;
        int dx = ev.x - st->root_drag_start_x;
        if (!st->root_drag_moved && (dx >= 6 || dx <= -6)) {
            st->root_drag_moved = true;
            dr_ensure_barrel_manual(st, i);
            if (i == 2 && st->root_drag_start_val == 0) {
                st->root_drag_start_val = hui_setting_get(st, HUI_SET_ISO);
                st->root_drag_start_x   = ev.x;
                dx = 0;
            }
        }
        if (!st->root_drag_moved) return;
        hui_setting_id_t sid = hui_dr_barrel_setting(i);
        int min_idx = 0, max_idx = 0;
        scale_bounds(st, sid, &min_idx, &max_idx);
        if (i == 2 && min_idx == 0) min_idx = 1; /* Keep manual ISO >= 50 while dragging */
        int target = hui_clampi(st->root_drag_start_val - div_round_nearest(dx, 24), min_idx, max_idx);
        if (target != hui_setting_get(st, sid)) {
            hui_setting_set(st, sid, target);
            if (i == 2 && target > 0) st->cam.saved_manual_iso_idx = target;
        }
    } else if (ev.type == HUI_EVT_TOUCH_UP) {
        if (st->root_drag_active) {
            int i = st->root_drag_slot;
            bool moved = st->root_drag_moved;
            st->root_drag_active = false;
            st->root_drag_moved  = false;
            st->root_drag_slot   = -1;
            if (!moved && i >= 0 && i < HUI_DR_BARRELS) {
                /* Tap left/right of center needle steps -1 / +1 */
                hui_rect_t well = hui_layout_dr_scale_well(i);
                dr_ensure_barrel_manual(st, i);
                hui_setting_id_t sid = hui_dr_barrel_setting(i);
                hui_setting_step(st, sid, (ev.x < well.x + well.w / 2) ? -1 : +1);
                if (i == 2 && st->cam.iso_idx > 0) st->cam.saved_manual_iso_idx = st->cam.iso_idx;
            }
            st->dirty = true;
        }
    }
}

/* ---- Layout 3 Input: Cinema Home Status Board (ARRI / RED Home + 1-Tap Bottom Tape) ---- */

static void handle_touch_cinema_home(hui_state_t *st, hui_event_t ev) {
    if (ev.type != HUI_EVT_TOUCH_DOWN) return;

    if (hui_rect_contains(hui_layout_ch_close(), ev.x, ev.y)) {
        hui_state_set_overlay(st, false);
        return;
    }

    int fi = hui_clampi(st->focused_tile, 0, HUI_CH_TILES - 1);
    hui_setting_id_t active_sid = hui_ch_tile_setting(fi);

    /* Bottom inline 1-tap picker tape */
    if (hui_rect_contains(hui_layout_ch_tape_minus(), ev.x, ev.y)) {
        hui_setting_step(st, active_sid, -1);
        return;
    }
    if (hui_rect_contains(hui_layout_ch_tape_plus(), ev.x, ev.y)) {
        hui_setting_step(st, active_sid, +1);
        return;
    }
    if (hui_rect_contains(hui_layout_ch_tape_pro(), ev.x, ev.y)) {
        hui_setting_id_t modal_sid = (fi == 3) ? HUI_SET_WHITE_BALANCE : active_sid;
        hui_open_setting_modal(st, modal_sid);
        return;
    }

    hui_preset_item_t items[HUI_CH_TAPE_SLOTS];
    int cnt = hui_ch_get_tape_items(fi, items, HUI_CH_TAPE_SLOTS);
    for (int i = 0; i < cnt; ++i) {
        if (hui_rect_contains(hui_layout_ch_tape_slot(i), ev.x, ev.y)) {
            hui_setting_set(st, active_sid, items[i].value_idx);
            return;
        }
    }

    /* 2x3 Giant Cinema Status Tiles */
    for (int i = 0; i < HUI_CH_TILES; ++i) {
        if (hui_rect_contains(hui_layout_ch_tile(i), ev.x, ev.y)) {
            if (st->focused_tile == i) {
                hui_setting_id_t modal_sid = (i == 3) ? HUI_SET_WHITE_BALANCE : hui_ch_tile_setting(i);
                hui_open_setting_modal(st, modal_sid);
            } else {
                st->focused_tile = i;
                st->dirty = true;
            }
            return;
        }
    }
}

/* ---- L1 Root Dashboard Touch Handling (Single 76px Bottom Bar + Press/Cancel/Swipe!) ---- */

static void handle_touch_root(hui_state_t *st, hui_event_t ev) {
    if (st->cam.layout_idx == HUI_LAYOUT_RIGHT_THUMB) {
        handle_touch_right_thumb(st, ev);
        return;
    }
    if (st->cam.layout_idx == HUI_LAYOUT_DIRECT_RINGS) {
        handle_touch_direct_rings(st, ev);
        return;
    }
    if (st->cam.layout_idx == HUI_LAYOUT_CINEMA_HOME) {
        handle_touch_cinema_home(st, ev);
        return;
    }
    if (ev.type == HUI_EVT_TOUCH_DOWN) {
        /* Slim 56px bottom spatial rail: 5 direct tabs + right-corner Battery/Close X */
        if (ev.y >= HUI_DOCK_Y) {
            if (hui_rect_contains(hui_layout_close_btn(), ev.x, ev.y)) {
                hui_state_set_overlay(st, false);
                return;
            }
            for (int i = 0; i < HUI_TAB_COUNT; ++i) {
                if (hui_rect_contains(hui_layout_dock_tab(i), ev.x, ev.y)) {
                    hui_switch_tab(st, (hui_tab_t)i);
                    return;
                }
            }
            return;
        }

        if (st->active_tab == HUI_TAB_SYSTEM &&
            hui_rect_contains(hui_layout_system_exit_btn(), ev.x, ev.y)) {
            st->focused_tile = 6;
            trigger_exit_to_stock(st);
            return;
        }

        st->drag_start_x = ev.x;
        st->drag_start_y = ev.y;
        st->drag_moved   = false;
        st->pressed_tile = -1;
        for (int i = 0; i < 6; ++i) {
            if (hui_rect_contains(hui_layout_tile(st->active_tab, i), ev.x, ev.y)) {
                st->focused_tile = i;
                st->pressed_tile = i;
                st->dirty = true;
                return;
            }
        }
    } else if (ev.type == HUI_EVT_TOUCH_MOVE) {
        if (st->pressed_tile >= 0) {
            int dx = ev.x - st->drag_start_x;
            int dy = ev.y - st->drag_start_y;
            int adx = dx < 0 ? -dx : dx;
            int ady = dy < 0 ? -dy : dy;
            if (adx >= 18 || ady >= 18) st->drag_moved = true;
            if (!hui_rect_contains(hui_layout_tile(st->active_tab, st->pressed_tile), ev.x, ev.y)) {
                st->pressed_tile = -1;
                st->dirty = true;
            }
        }
    } else if (ev.type == HUI_EVT_TOUCH_UP) {
        int dx = ev.x - st->drag_start_x;
        int dy = ev.y - st->drag_start_y;
        int adx = dx < 0 ? -dx : dx;
        int ady = dy < 0 ? -dy : dy;

        if (st->drag_moved && adx >= 72 && adx > ady * 2) {
            st->pressed_tile = -1;
            st->drag_moved = false;
            int next_tab = (dx < 0)
                ? (((int)st->active_tab + 1) % HUI_TAB_COUNT)
                : (((int)st->active_tab + HUI_TAB_COUNT - 1) % HUI_TAB_COUNT);
            hui_switch_tab(st, (hui_tab_t)next_tab);
            return;
        }

        if (st->pressed_tile >= 0) {
            int tile = st->pressed_tile;
            st->pressed_tile = -1;
            st->drag_moved = false;
            if (hui_rect_contains(hui_layout_tile(st->active_tab, tile), ev.x, ev.y)) {
                hui_open_setting_modal(st, hui_tab_tile_setting_ex(st, st->active_tab, tile));
            } else {
                st->dirty = true;
            }
        }
        st->drag_moved = false;
    }
}

/* ---- Physical Button & Dial Handling Inside Modals ---- */

static void handle_physical_modal(hui_state_t *st, hui_event_t ev) {
    if (st->modal == HUI_MODAL_HUB) {
        static const hui_tab_t k_hub_tabs[4] = {
            HUI_TAB_CAPTURE, HUI_TAB_FOCUS, HUI_TAB_VIDEO, HUI_TAB_SYSTEM
        };
        switch (ev.type) {
        case HUI_EVT_BTN_LEFT:
        case HUI_EVT_DIAL_FRONT_CCW:
            st->hub_focus = (st->hub_focus + 3) % 4;
            st->dirty = true;
            break;
        case HUI_EVT_BTN_RIGHT:
        case HUI_EVT_DIAL_FRONT_CW:
            st->hub_focus = (st->hub_focus + 1) % 4;
            st->dirty = true;
            break;
        case HUI_EVT_BTN_UP:
            if (st->hub_focus >= 2) { st->hub_focus -= 2; st->dirty = true; }
            break;
        case HUI_EVT_BTN_DOWN:
            if (st->hub_focus < 2) { st->hub_focus += 2; st->dirty = true; }
            break;
        case HUI_EVT_BTN_CENTER:
            hui_switch_tab(st, k_hub_tabs[hui_clampi(st->hub_focus, 0, 3)]);
            break;
        case HUI_EVT_BTN_TRASH:
            hui_close_modal(st);
            break;
        default:
            break;
        }
        return;
    }

    if (st->modal == HUI_MODAL_STORAGE_RO) {
        if (ev.type == HUI_EVT_DIAL_FRONT_CW || ev.type == HUI_EVT_DIAL_FRONT_CCW) {
            hui_setting_cycle(st, HUI_SET_DUAL_SLOT_MODE);
        } else if (ev.type == HUI_EVT_BTN_CENTER || ev.type == HUI_EVT_BTN_TRASH ||
                   ev.type == HUI_EVT_BTN_LEFT) {
            hui_close_modal(st);
        }
        return;
    }

    if (st->modal == HUI_MODAL_PICKER_SCALE) {
        hui_setting_id_t setting = st->picker_setting;
        hui_setting_id_t scale_id = (setting == HUI_SET_WHITE_BALANCE) ? HUI_SET_WB_KELVIN : setting;
        int stride = hui_setting_major_stride(scale_id);

        if (setting == HUI_SET_WHITE_BALANCE && st->wb_tint_view) {
            switch (ev.type) {
            case HUI_EVT_BTN_LEFT:
            case HUI_EVT_DIAL_FRONT_CCW: hui_set_wb_shift(st, st->cam.wb_shift_ab - 1, st->cam.wb_shift_gm); break;
            case HUI_EVT_BTN_RIGHT:
            case HUI_EVT_DIAL_FRONT_CW:  hui_set_wb_shift(st, st->cam.wb_shift_ab + 1, st->cam.wb_shift_gm); break;
            case HUI_EVT_BTN_UP:
            case HUI_EVT_DIAL_REAR_CW:   hui_set_wb_shift(st, st->cam.wb_shift_ab, st->cam.wb_shift_gm + 1); break;
            case HUI_EVT_BTN_DOWN:
            case HUI_EVT_DIAL_REAR_CCW:  hui_set_wb_shift(st, st->cam.wb_shift_ab, st->cam.wb_shift_gm - 1); break;
            case HUI_EVT_BTN_TRASH:      hui_close_modal(st); break;
            case HUI_EVT_BTN_CENTER:     hui_close_modal(st); break;
            default: break;
            }
            return;
        }

        switch (ev.type) {
        case HUI_EVT_BTN_LEFT:
        case HUI_EVT_DIAL_FRONT_CCW: hui_setting_step(st, scale_id, -1); break;
        case HUI_EVT_BTN_RIGHT:
        case HUI_EVT_DIAL_FRONT_CW:  hui_setting_step(st, scale_id, +1); break;
        case HUI_EVT_DIAL_REAR_CCW:
        case HUI_EVT_BTN_DOWN:
            if (scale_id == HUI_SET_ISO) hui_iso_step_dual_gain(st, -1);
            else hui_setting_step(st, scale_id, -stride);
            break;
        case HUI_EVT_DIAL_REAR_CW:
        case HUI_EVT_BTN_UP:
            if (scale_id == HUI_SET_ISO) hui_iso_step_dual_gain(st, +1);
            else hui_setting_step(st, scale_id, +stride);
            break;
        case HUI_EVT_BTN_TRASH:
        case HUI_EVT_BTN_CENTER:     hui_close_modal(st); break;
        default: break;
        }
        return;
    }

    if (st->modal == HUI_MODAL_PICKER_OPTIONS) {
        int count = hui_setting_count(st->picker_setting);
        if (count <= 0) { hui_close_modal(st); return; }
        int cols = (count <= 4) ? 2 : 3;

        switch (ev.type) {
        case HUI_EVT_BTN_LEFT:
        case HUI_EVT_DIAL_FRONT_CCW:
        case HUI_EVT_DIAL_REAR_CCW:
            st->picker_focus = (st->picker_focus > 0) ? (st->picker_focus - 1) : (count - 1);
            hui_resolve_option_conflict(st, st->picker_setting, st->picker_focus);
            st->dirty = true;
            break;
        case HUI_EVT_BTN_RIGHT:
        case HUI_EVT_DIAL_FRONT_CW:
        case HUI_EVT_DIAL_REAR_CW:
            st->picker_focus = (st->picker_focus + 1) % count;
            hui_resolve_option_conflict(st, st->picker_setting, st->picker_focus);
            st->dirty = true;
            break;
        case HUI_EVT_BTN_UP:
            if (st->picker_focus - cols >= 0) {
                st->picker_focus -= cols;
                hui_resolve_option_conflict(st, st->picker_setting, st->picker_focus);
                st->dirty = true;
            }
            break;
        case HUI_EVT_BTN_DOWN:
            if (st->picker_focus + cols < count) {
                st->picker_focus += cols;
                hui_resolve_option_conflict(st, st->picker_setting, st->picker_focus);
                st->dirty = true;
            }
            break;
        case HUI_EVT_BTN_CENTER:
            hui_resolve_option_conflict(st, st->picker_setting, st->picker_focus);
            hui_close_modal(st);
            break;
        case HUI_EVT_BTN_TRASH:
            hui_close_modal(st);
            break;
        default:
            break;
        }
        return;
    }

    if (st->modal == HUI_MODAL_L3_SHEET) {
        hui_l3_item_t items[HUI_MAX_L3_ROWS];
        int count = hui_l3_sheet_get_items(st, st->l3_sheet, items, HUI_MAX_L3_ROWS);
        if (count <= 0) { hui_close_modal(st); return; }
        int pages = (count + HUI_L3_PAGE_SIZE - 1) / HUI_L3_PAGE_SIZE;
        int fi = hui_clampi(st->l3_focus, 0, count - 1);

        switch (ev.type) {
        case HUI_EVT_BTN_UP:
            st->l3_focus = (fi > 0) ? (fi - 1) : (count - 1);
            st->l3_page  = st->l3_focus / HUI_L3_PAGE_SIZE;
            st->dirty = true;
            break;
        case HUI_EVT_BTN_DOWN:
            st->l3_focus = (fi + 1) % count;
            st->l3_page  = st->l3_focus / HUI_L3_PAGE_SIZE;
            st->dirty = true;
            break;
        case HUI_EVT_DIAL_REAR_CW:
            if (pages > 1) {
                st->l3_page = (st->l3_page + 1) % pages;
                st->l3_focus = st->l3_page * HUI_L3_PAGE_SIZE;
                st->dirty = true;
            }
            break;
        case HUI_EVT_DIAL_REAR_CCW:
            if (pages > 1) {
                st->l3_page = (st->l3_page + pages - 1) % pages;
                st->l3_focus = st->l3_page * HUI_L3_PAGE_SIZE;
                st->dirty = true;
            }
            break;
        case HUI_EVT_BTN_LEFT:
        case HUI_EVT_DIAL_FRONT_CCW:
            activate_l3_item_step(st, &items[fi], -1);
            break;
        case HUI_EVT_BTN_RIGHT:
        case HUI_EVT_DIAL_FRONT_CW:
            activate_l3_item_step(st, &items[fi], +1);
            break;
        case HUI_EVT_BTN_CENTER:
            activate_l3_item_step(st, &items[fi], 0);
            break;
        case HUI_EVT_BTN_TRASH:
            hui_close_modal(st);
            break;
        default:
            break;
        }
        return;
    }

    if (st->modal == HUI_MODAL_PROFILES) {
        switch (ev.type) {
        case HUI_EVT_BTN_LEFT:
        case HUI_EVT_DIAL_FRONT_CCW:
            st->profile_focus = (st->profile_focus + HUI_PROFILE_COUNT - 1) % HUI_PROFILE_COUNT;
            st->dirty = true;
            break;
        case HUI_EVT_BTN_RIGHT:
        case HUI_EVT_DIAL_FRONT_CW:
            st->profile_focus = (st->profile_focus + 1) % HUI_PROFILE_COUNT;
            st->dirty = true;
            break;
        case HUI_EVT_BTN_UP:
            if (st->profile_focus >= 2) { st->profile_focus -= 2; st->dirty = true; }
            break;
        case HUI_EVT_BTN_DOWN:
            if (st->profile_focus + 2 < HUI_PROFILE_COUNT) { st->profile_focus += 2; st->dirty = true; }
            break;
        case HUI_EVT_BTN_CENTER:
            hui_apply_profile(st, st->profile_focus);
            hui_close_modal(st);
            break;
        case HUI_EVT_BTN_TRASH:
            hui_close_modal(st);
            break;
        default:
            break;
        }
        return;
    }

    if (st->modal == HUI_MODAL_FIND) {
        hui_find_item_t items[HUI_MAX_FIND_ITEMS];
        int cnt = hui_find_get_items(st->find_cat, items, HUI_MAX_FIND_ITEMS);
        switch (ev.type) {
        case HUI_EVT_DIAL_REAR_CW:
            st->find_cat = (hui_find_cat_t)(((int)st->find_cat + 1) % HUI_FIND_CAT_COUNT);
            st->find_focus = 0;
            st->dirty = true;
            break;
        case HUI_EVT_DIAL_REAR_CCW:
            st->find_cat = (hui_find_cat_t)(((int)st->find_cat + HUI_FIND_CAT_COUNT - 1) % HUI_FIND_CAT_COUNT);
            st->find_focus = 0;
            st->dirty = true;
            break;
        case HUI_EVT_BTN_LEFT:
            st->find_focus = (st->find_focus > 0) ? (st->find_focus - 1) : (cnt - 1);
            st->dirty = true;
            break;
        case HUI_EVT_BTN_RIGHT:
            st->find_focus = (st->find_focus + 1) % cnt;
            st->dirty = true;
            break;
        case HUI_EVT_BTN_UP:
            if (st->find_focus >= 2) { st->find_focus -= 2; st->dirty = true; }
            break;
        case HUI_EVT_BTN_DOWN:
            if (st->find_focus + 2 < cnt) { st->find_focus += 2; st->dirty = true; }
            break;
        case HUI_EVT_BTN_CENTER:
            activate_find_item(st, &items[hui_clampi(st->find_focus, 0, cnt - 1)]);
            break;
        case HUI_EVT_BTN_TRASH:
            hui_close_modal(st);
            break;
        default:
            break;
        }
    }
}

/* ---- Physical Button & Dial Handling on L1 Dashboard ---- */

static void handle_physical_root(hui_state_t *st, hui_event_t ev) {
    if (st->cam.layout_idx == HUI_LAYOUT_RIGHT_THUMB) {
        int fi = hui_clampi(st->focused_tile, 0, HUI_RT_ROWS - 1);
        hui_setting_id_t sid = hui_rt_row_setting(st, fi);
        switch (ev.type) {
        case HUI_EVT_BTN_UP:
            st->focused_tile = (fi > 0) ? (fi - 1) : (HUI_RT_ROWS - 1);
            st->dirty = true;
            break;
        case HUI_EVT_BTN_DOWN:
            st->focused_tile = (fi + 1) % HUI_RT_ROWS;
            st->dirty = true;
            break;
        case HUI_EVT_BTN_LEFT:
        case HUI_EVT_DIAL_FRONT_CCW:
            hui_setting_step(st, sid, -1);
            break;
        case HUI_EVT_BTN_RIGHT:
        case HUI_EVT_DIAL_FRONT_CW:
            hui_setting_step(st, sid, +1);
            break;
        case HUI_EVT_DIAL_REAR_CW:
            hui_switch_tab(st, (hui_tab_t)(((int)st->active_tab + 1) % 4));
            if (st->focused_tile >= HUI_RT_ROWS) st->focused_tile = 0;
            break;
        case HUI_EVT_DIAL_REAR_CCW:
            hui_switch_tab(st, (hui_tab_t)(((int)st->active_tab + 3) % 4));
            if (st->focused_tile >= HUI_RT_ROWS) st->focused_tile = 0;
            break;
        case HUI_EVT_BTN_CENTER:
            hui_open_setting_modal(st, sid);
            break;
        case HUI_EVT_BTN_TRASH:
            hui_fsm_apply(st, HUI_FSM_EV_BACK);
            break;
        default:
            break;
        }
        return;
    }

    if (st->cam.layout_idx == HUI_LAYOUT_DIRECT_RINGS) {
        int fi = hui_clampi(st->focused_tile, 0, 7);
        switch (ev.type) {
        case HUI_EVT_BTN_UP:
            st->focused_tile = (fi >= 4) ? 3 : ((fi > 0) ? (fi - 1) : 4);
            st->dirty = true;
            break;
        case HUI_EVT_BTN_DOWN:
            st->focused_tile = (fi < 4) ? (fi + 1) : 0;
            st->dirty = true;
            break;
        case HUI_EVT_BTN_LEFT:
        case HUI_EVT_DIAL_FRONT_CCW:
            if (fi < 4) {
                dr_ensure_barrel_manual(st, fi);
                hui_setting_step(st, hui_dr_barrel_setting(fi), -1);
                if (fi == 2 && st->cam.iso_idx > 0) st->cam.saved_manual_iso_idx = st->cam.iso_idx;
            } else {
                st->focused_tile = 4 + ((fi - 4 + 3) % 4);
                st->dirty = true;
            }
            break;
        case HUI_EVT_BTN_RIGHT:
        case HUI_EVT_DIAL_FRONT_CW:
            if (fi < 4) {
                dr_ensure_barrel_manual(st, fi);
                hui_setting_step(st, hui_dr_barrel_setting(fi), +1);
                if (fi == 2 && st->cam.iso_idx > 0) st->cam.saved_manual_iso_idx = st->cam.iso_idx;
            } else {
                st->focused_tile = 4 + ((fi - 4 + 1) % 4);
                st->dirty = true;
            }
            break;
        case HUI_EVT_DIAL_REAR_CW:
            if (fi < 4) {
                dr_ensure_barrel_manual(st, fi);
                hui_setting_step(st, hui_dr_barrel_setting(fi), +3); /* Full 1-stop jump */
                if (fi == 2 && st->cam.iso_idx > 0) st->cam.saved_manual_iso_idx = st->cam.iso_idx;
            } else {
                hui_setting_step(st, HUI_SET_APERTURE, +1);
            }
            break;
        case HUI_EVT_DIAL_REAR_CCW:
            if (fi < 4) {
                dr_ensure_barrel_manual(st, fi);
                hui_setting_step(st, hui_dr_barrel_setting(fi), -3); /* Full 1-stop jump */
                if (fi == 2 && st->cam.iso_idx > 0) st->cam.saved_manual_iso_idx = st->cam.iso_idx;
            } else {
                hui_setting_step(st, HUI_SET_APERTURE, -1);
            }
            break;
        case HUI_EVT_BTN_CENTER:
            if (fi < 4) dr_toggle_barrel_lock(st, fi);
            else if (fi == 4) hui_open_setting_modal(st, HUI_SET_WHITE_BALANCE);
            else if (fi == 5) hui_open_setting_modal(st, HUI_SET_AF_MODE);
            else if (fi == 6) hui_open_setting_modal(st, HUI_SET_DRIVE_MODE);
            else hui_open_hub(st);
            break;
        case HUI_EVT_BTN_TRASH:
            hui_fsm_apply(st, HUI_FSM_EV_BACK);
            break;
        default:
            break;
        }
        return;
    }

    if (st->cam.layout_idx == HUI_LAYOUT_CINEMA_HOME) {
        int fi = hui_clampi(st->focused_tile, 0, HUI_CH_TILES - 1);
        hui_setting_id_t sid = hui_ch_tile_setting(fi);
        switch (ev.type) {
        case HUI_EVT_BTN_LEFT:
            st->focused_tile = ((fi % 3) > 0) ? (fi - 1) : (fi + 2);
            st->dirty = true;
            break;
        case HUI_EVT_BTN_RIGHT:
            st->focused_tile = ((fi % 3) < 2) ? (fi + 1) : (fi - 2);
            st->dirty = true;
            break;
        case HUI_EVT_BTN_UP:
        case HUI_EVT_BTN_DOWN:
            st->focused_tile = (fi >= 3) ? (fi - 3) : (fi + 3);
            st->dirty = true;
            break;
        case HUI_EVT_DIAL_FRONT_CW:
            hui_setting_step(st, sid, +1);
            break;
        case HUI_EVT_DIAL_FRONT_CCW:
            hui_setting_step(st, sid, -1);
            break;
        case HUI_EVT_DIAL_REAR_CW:
            hui_setting_step(st, HUI_SET_APERTURE, +1);
            break;
        case HUI_EVT_DIAL_REAR_CCW:
            hui_setting_step(st, HUI_SET_APERTURE, -1);
            break;
        case HUI_EVT_BTN_CENTER:
            hui_open_setting_modal(st, (fi == 3) ? HUI_SET_WHITE_BALANCE : sid);
            break;
        case HUI_EVT_BTN_TRASH:
            hui_fsm_apply(st, HUI_FSM_EV_BACK);
            break;
        default:
            break;
        }
        return;
    }
    switch (ev.type) {
    case HUI_EVT_BTN_LEFT:
        if (st->focused_tile == 6) st->focused_tile = 3;
        else if ((st->focused_tile % 3) > 0) st->focused_tile -= 1;
        else st->focused_tile += 2;
        st->dirty = true;
        break;
    case HUI_EVT_BTN_RIGHT:
        if (st->focused_tile == 6) st->focused_tile = 5;
        else if ((st->focused_tile % 3) < 2) st->focused_tile += 1;
        else st->focused_tile -= 2;
        st->dirty = true;
        break;
    case HUI_EVT_BTN_UP:
        if (st->focused_tile == 6) st->focused_tile = 4;
        else if (st->focused_tile >= 3) st->focused_tile -= 3;
        else st->focused_tile += 3;
        st->dirty = true;
        break;
    case HUI_EVT_BTN_DOWN:
        if (st->focused_tile < 3) st->focused_tile += 3;
        else if (st->focused_tile < 6 && st->active_tab == HUI_TAB_SYSTEM) st->focused_tile = 6;
        else if (st->focused_tile == 6) st->focused_tile = 1;
        else st->focused_tile -= 3;
        st->dirty = true;
        break;
    case HUI_EVT_BTN_CENTER:
        if (st->focused_tile == 6 && st->active_tab == HUI_TAB_SYSTEM) {
            trigger_exit_to_stock(st);
        } else if (st->focused_tile >= 0 && st->focused_tile < 6) {
            hui_open_setting_modal(st, hui_tab_tile_setting_ex(st, st->active_tab, st->focused_tile));
        }
        break;
    case HUI_EVT_DIAL_FRONT_CW:
        if (st->focused_tile >= 0 && st->focused_tile < 6) {
            hui_setting_id_t id = hui_tab_tile_setting_ex(st, st->active_tab, st->focused_tile);
            if (hui_setting_is_toggle(id)) hui_setting_set(st, id, 1);
            else hui_setting_step(st, id, +1);
        }
        break;
    case HUI_EVT_DIAL_FRONT_CCW:
        if (st->focused_tile >= 0 && st->focused_tile < 6) {
            hui_setting_id_t id = hui_tab_tile_setting_ex(st, st->active_tab, st->focused_tile);
            if (hui_setting_is_toggle(id)) hui_setting_set(st, id, 0);
            else hui_setting_step(st, id, -1);
        }
        break;
    case HUI_EVT_DIAL_REAR_CW:
        hui_switch_tab(st, (hui_tab_t)(((int)st->active_tab + 1) % HUI_TAB_COUNT));
        break;
    case HUI_EVT_DIAL_REAR_CCW:
        hui_switch_tab(st, (hui_tab_t)(((int)st->active_tab + HUI_TAB_COUNT - 1) % HUI_TAB_COUNT));
        break;
    case HUI_EVT_BTN_TRASH:
        hui_fsm_apply(st, HUI_FSM_EV_BACK);
        break;
    default:
        break;
    }
}

/* ---- Main Event Entrypoint (driven by TLA+-generated hui_fsm_gen.h) ---- */

bool hui_handle_event(hui_state_t *st, hui_event_t ev) {
    if (!st || ev.type == HUI_EVT_NONE) return false;

    if (ev.type == HUI_EVT_BTN_MENU) {
        return hui_fsm_apply(st, HUI_FSM_EV_MENU);
    }

    bool is_touch = (ev.type == HUI_EVT_TOUCH_DOWN ||
                     ev.type == HUI_EVT_TOUCH_MOVE ||
                     ev.type == HUI_EVT_TOUCH_UP);

    /* Instant 0ms tactile tap/press tracking for crisp visual confirmation */
    if (ev.type == HUI_EVT_TOUCH_DOWN) {
        st->touch_down      = true;
        st->touch_x         = ev.x;
        st->touch_y         = ev.y;
        st->tap_flash_x     = ev.x;
        st->tap_flash_y     = ev.y;
        st->tap_flash_ticks = 6;
        st->dirty           = true;
    } else if (ev.type == HUI_EVT_TOUCH_MOVE) {
        st->touch_x         = ev.x;
        st->touch_y         = ev.y;
    } else if (ev.type == HUI_EVT_TOUCH_UP) {
        st->touch_down      = false;
        st->dirty           = true;
    }

    /* Closed (HUI_FSM_NONE): Sony owns Live View (passive simulator HUD only) */
    if (st->fsm_screen == HUI_FSM_NONE) {
        if (ev.type == HUI_EVT_BTN_DISP) {
            st->l0_mode = (hui_l0_hud_mode_t)(((int)st->l0_mode + 1) % HUI_L0_MODE_COUNT);
            const char *m_lbl = (st->l0_mode == HUI_L0_FULL)    ? "HUD: FULL" :
                                (st->l0_mode == HUI_L0_MINIMAL) ? "HUD: MINIMAL" :
                                                                  "HUD: CLEAN";
            hui_show_toast(st, m_lbl);
            return false; /* Passive display cycle — never steals Sony's DISP */
        }
        if (ev.type == HUI_EVT_DIAL_FRONT_CW || ev.type == HUI_EVT_DIAL_FRONT_CCW) {
            hui_setting_step(st, HUI_SET_SHUTTER, (ev.type == HUI_EVT_DIAL_FRONT_CW) ? +1 : -1);
            return false;
        }
        if (ev.type == HUI_EVT_DIAL_REAR_CW || ev.type == HUI_EVT_DIAL_REAR_CCW) {
            hui_setting_step(st, HUI_SET_APERTURE, (ev.type == HUI_EVT_DIAL_REAR_CW) ? +1 : -1);
            return false;
        }
        if (is_touch) return handle_touch_l0(st, ev);
        return false;
    }

    if (ev.type == HUI_EVT_BTN_TRASH) {
        return hui_fsm_apply(st, HUI_FSM_EV_BACK);
    }

    if (ev.type == HUI_EVT_BTN_FN) {
        if (st->fsm_screen == HUI_FSM_SHEET) hui_close_modal(st);
        else hui_switch_tab(st, (hui_tab_t)(((int)st->active_tab + 1) % HUI_TAB_COUNT));
        return true;
    }
    if (ev.type == HUI_EVT_BTN_C1) { hui_switch_tab(st, HUI_TAB_FOCUS);   return true; }
    if (ev.type == HUI_EVT_BTN_C2) { hui_switch_tab(st, HUI_TAB_CAPTURE); return true; }
    if (ev.type == HUI_EVT_BTN_C3) { hui_switch_tab(st, HUI_TAB_VIDEO);   return true; }
    if (ev.type == HUI_EVT_BTN_C4) { hui_switch_tab(st, HUI_TAB_SYSTEM);  return true; }

    if (st->modal == HUI_MODAL_PICKER_SCALE) {
        if (is_touch) handle_touch_scale_picker(st, ev);
        else          handle_physical_modal(st, ev);
    } else if (st->modal == HUI_MODAL_PICKER_OPTIONS) {
        if (is_touch) handle_touch_option_picker(st, ev);
        else          handle_physical_modal(st, ev);
    } else if (st->modal == HUI_MODAL_STORAGE_RO) {
        if (is_touch) handle_touch_storage_modal(st, ev);
        else          handle_physical_modal(st, ev);
    } else if (st->modal == HUI_MODAL_L3_SHEET) {
        if (is_touch) handle_touch_l3_sheet(st, ev);
        else          handle_physical_modal(st, ev);
    } else if (st->modal == HUI_MODAL_PROFILES) {
        if (is_touch) handle_touch_profiles(st, ev);
        else          handle_physical_modal(st, ev);
    } else if (st->modal == HUI_MODAL_FIND) {
        if (is_touch) handle_touch_find(st, ev);
        else          handle_physical_modal(st, ev);
    } else if (st->modal == HUI_MODAL_HUB) {
        if (is_touch) handle_touch_hub(st, ev);
        else          handle_physical_modal(st, ev);
    } else {
        if (is_touch) handle_touch_root(st, ev);
        else          handle_physical_root(st, ev);
    }

    return true;
}
