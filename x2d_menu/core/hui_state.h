#ifndef HUI_STATE_H
#define HUI_STATE_H

#include "hui_types.h"
#include "hui_backend.h"
#include "hui_fsm_gen.h"

#define HUI_MAX_PRESETS   6
#define HUI_MAX_INLINE    3
#define HUI_MAX_L3_ROWS   8
#define HUI_L3_PAGE_SIZE  4
#define HUI_MAX_FIND_ITEMS 6
#define HUI_PROFILE_COUNT 4

/* UI runtime state (zero heap allocation — static or caller-owned struct) */
typedef struct {
    hui_fsm_screen_t     fsm_screen;       /* TLA+-driven single source of truth (NONE/GRID/SHEET) */
    bool                 overlay_open;     /* Derived: fsm_screen != HUI_FSM_NONE */
    bool                 dirty;            /* Framebuffer needs re-render */
    bool                 direct_from_l0;   /* Legacy ABI field (always false in 2-level TLA+ UI) */

    hui_tab_t            active_tab;
    int                  focused_tile;     /* 0..5 for tiles, 6 = System "Return to Stock" button */
    int                  pressed_tile;     /* -1 if none */

    /* Active modal / picker / L3 / profiles / FIND state */
    hui_modal_t          modal;
    hui_setting_id_t     picker_setting;
    int                  picker_focus;     /* Focused option index inside option picker */
    bool                 dragging_scale;
    bool                 dragging_wb_pad;  /* Dragging 2D A-B / G-M tint pad */
    bool                 wb_tint_view;     /* false = Kelvin TEMP view, true = giant 2D TINT view */
    bool                 drag_moved;       /* True once drag exceeded tap deadzone */
    int                  drag_start_x;
    int                  drag_start_y;
    int                  drag_start_val;
    int                  drag_px_accum;    /* Sub-step pixel offset for smooth scale feel */

    /* L0 3-Mode HUD & Zero-Chrome Speed-Edit Plate */
    hui_l0_hud_mode_t    l0_mode;          /* Full -> Minimal -> Clean */
    bool                 speed_edit_active;
    hui_setting_id_t     speed_edit_setting;
    int                  speed_edit_ticks; /* Auto-dismiss countdown */

    /* L3 Pro Drill-In Sheet state (paginated 4 giant rows per page) */
    hui_l3_sheet_t       l3_sheet;
    hui_modal_t          l3_return_modal;
    hui_setting_id_t     l3_return_setting;
    int                  l3_focus;
    int                  l3_page;
    bool                 dragging_l3_fader;
    int                  l3_drag_row;

    /* Quick Profiles (MR1-MR4), FIND & Hub state */
    int                  profile_focus;
    hui_find_cat_t       find_cat;
    int                  find_focus;
    int                  hub_focus;

    /* Root-level inline scrub drag (Right-Thumb & Direct-Ring barrels; isolated from L2/L3 sheet drag) */
    bool                 root_drag_active;
    int                  root_drag_slot;
    int                  root_drag_start_x;
    int                  root_drag_start_val;
    bool                 root_drag_moved;

    /* Non-blocking feedback toast */
    char                 toast_text[64];
    int                  toast_ticks;      /* > 0 while visible */

    /* Instant touch/click feedback & network-remote latency reconciliation */
    bool                 touch_down;
    int                  touch_x;
    int                  touch_y;
    int                  tap_flash_ticks;  /* >0 for crisp architectural reticle flash on tap */
    int                  tap_flash_x;
    int                  tap_flash_y;

    bool                 remote_active;    /* True when remote-controlling a LAN Sony camera */
    bool                 remote_connected; /* Live WebSocket state */
    int                  remote_rtt_ms;    /* Latest measured camera ACK RTT in ms (-1=none) */
    uint64_t             remote_pending_lo;/* Bitmask of setting IDs 0..63 awaiting camera ACK */
    uint64_t             remote_pending_hi;/* Bitmask of setting IDs 64..127 awaiting camera ACK */
    int                  remote_ack_ticks; /* >0 brief sage confirmation hairline after ACK */
    uint32_t             remote_anim_tick; /* Monotonic frame counter for subtle sync pulse */

    /* On-camera VoidSony Link pairing QR & URL (populated only when Link Remote is ON) */
    char                 link_url[96];
    int                  link_qr_width;    /* 0 if no QR matrix encoded; else 21..45 modules */
    uint8_t              link_qr_bits[256];/* Packed 1-bit-per-module QR matrix (row-major) */

    /* Camera settings & telemetry */
    hui_camera_state_t   cam;

    /* Backend hooks */
    hui_camera_backend_t backend;
} hui_state_t;

typedef struct {
    const char *title;
    const char *desc;
} hui_option_item_t;

typedef struct {
    const char *label;
    int         value_idx;
} hui_preset_item_t;

/* L2 inline sub-control descriptor */
typedef struct {
    const char      *label;
    hui_setting_id_t setting_id;
} hui_inline_ctrl_t;

/* L3 Pro Sheet item descriptor */
typedef enum {
    HUI_L3_ITEM_SETTING = 0,  /* Cycles/toggles a hui_setting_id_t */
    HUI_L3_ITEM_POOL_BIT,     /* Toggles bit (0..6) of cam.auto_pool_mask */
    HUI_L3_ITEM_READONLY,     /* Read-only status telemetry card */
    HUI_L3_ITEM_EXIT_STOCK    /* Prominent Return to Stock Sony UI action */
} hui_l3_item_kind_t;

typedef struct {
    hui_l3_item_kind_t kind;
    const char        *title;
    const char        *desc;
    hui_setting_id_t   setting_id;
    int                pool_bit;
    const char        *ro_value;
} hui_l3_item_t;

/* Quick Profile (MR1-MR4) metadata */
typedef struct {
    const char *code;     /* e.g. "MR1" */
    const char *name;     /* e.g. "Birds 30fps" */
    const char *summary;  /* e.g. "30fps · Pre-Cap 0.5s · Bird AF · 1/3200" */
    const char *badge;    /* e.g. "ACTION" / "STILL" / "CINEMA" / "EVENT" */
} hui_profile_info_t;

/* FIND Plain-English Quick-Jump entry */
typedef struct {
    const char      *title;
    const char      *subtitle;
    hui_tab_t        target_tab;
    hui_setting_id_t target_setting; /* If target_l3 == HUI_L3_NONE, opens this L2 modal */
    hui_l3_sheet_t   target_l3;      /* If != HUI_L3_NONE, jumps straight into L3 sheet */
    bool             is_exit_stock;  /* If true, returns directly to Stock Sony UI */
} hui_find_item_t;

/* Active-Risk Status Pill descriptor */
typedef enum {
    HUI_RISK_PRECAP = 0,
    HUI_RISK_S35,
    HUI_RISK_OPENGATE,
    HUI_RISK_SILENT
} hui_risk_kind_t;

typedef struct {
    hui_risk_kind_t  kind;
    char             label[24];
    hui_setting_id_t jump_setting;
    hui_tab_t        jump_tab;
} hui_risk_pill_t;

/* Lifecycle & TLA+-generated FSM entrypoint */
void hui_state_init(hui_state_t *st, const hui_camera_backend_t *backend);
void hui_state_sync_from_backend(hui_state_t *st);
void hui_state_set_overlay(hui_state_t *st, bool open);
bool hui_fsm_apply(hui_state_t *st, hui_fsm_event_t ev);
bool hui_state_is_dragging(const hui_state_t *st);

/* Theme palette & Layout Modes */
const hui_theme_colors_t *hui_theme_palette(hui_theme_t theme);
const char               *hui_layout_mode_name(hui_layout_mode_t mode);
void                      hui_set_layout_mode(hui_state_t *st, hui_layout_mode_t mode);

/* Feedback toast & Speed-Edit timers */
void hui_show_toast(hui_state_t *st, const char *msg);
void hui_tick_toast(hui_state_t *st);
void hui_trigger_speed_edit(hui_state_t *st, hui_setting_id_t id);
void hui_dismiss_speed_edit(hui_state_t *st);

/* Latency-aware remote sync & silent telemetry reconciliation */
bool hui_setting_set_silent(hui_state_t *st, hui_setting_id_t id, int value);
bool hui_setting_is_pending(const hui_state_t *st, hui_setting_id_t id);
void hui_tick_timers(hui_state_t *st);

/* Dynamic 48-bin live luminance histogram curve (responds to EV, Shutter, Aperture, ISO) */
void hui_compute_histogram(const hui_state_t *st, uint8_t bins_out[48],
                           bool *shadow_clip, bool *highlight_clip);

/* L3 Swiss table control-style classifier */
bool hui_setting_is_l3_fader(hui_setting_id_t id);

/* Layout & tab mapping */
hui_setting_id_t hui_tab_tile_setting(hui_tab_t tab, int tile_idx);
hui_setting_id_t hui_tab_tile_setting_ex(const hui_state_t *st, hui_tab_t tab, int tile_idx);
const char      *hui_tab_name(hui_tab_t tab);
const char      *hui_setting_title(hui_setting_id_t id);
const char      *hui_setting_short_hint(hui_setting_id_t id);
bool             hui_setting_is_scale(hui_setting_id_t id);
bool             hui_setting_is_toggle(hui_setting_id_t id);
hui_l3_sheet_t   hui_setting_l3_sheet(hui_setting_id_t id);

/* Value accessors & mutation (automatically notifies backend) */
int  hui_setting_count(hui_setting_id_t id);
int  hui_setting_get(const hui_state_t *st, hui_setting_id_t id);
bool hui_setting_set(hui_state_t *st, hui_setting_id_t id, int value);
bool hui_setting_step(hui_state_t *st, hui_setting_id_t id, int delta);
bool hui_setting_cycle(hui_state_t *st, hui_setting_id_t id);

/* Dual-Gain ISO helpers (Stills: 100/500, S-Log3: 800/2500) */
void hui_iso_dual_gain_indices(const hui_state_t *st, int *lo_idx, int *hi_idx);
bool hui_iso_is_between_dual_gain(const hui_state_t *st, int idx);
bool hui_iso_step_dual_gain(hui_state_t *st, int dir);

/* Auto-Subject Pool & WB 2D Tint Shift */
void hui_toggle_auto_pool_bit(hui_state_t *st, int bit);
int  hui_auto_pool_active_count(const hui_state_t *st);
void hui_set_wb_shift(hui_state_t *st, int ab, int gm);
void hui_format_wb_shift(const hui_state_t *st, char *out, int cap);

/* Conflict detection & calm 1-tap resolution */
bool hui_option_conflict(const hui_state_t *st, hui_setting_id_t id, int opt_idx,
                         char *reason_out, int reason_cap);
bool hui_resolve_option_conflict(hui_state_t *st, hui_setting_id_t id, int opt_idx);

/* Formatting helpers (freestanding, safe bounded output) */
void hui_setting_format_value(const hui_state_t *st, hui_setting_id_t id, char *out, int cap);
void hui_setting_format_sublabel(const hui_state_t *st, hui_setting_id_t id, char *out, int cap);
void hui_setting_format_index(hui_setting_id_t id, int idx, char *out, int cap);
void hui_format_dial_legend(const hui_state_t *st, char *out, int cap);

/* Option list, preset, inline sub-controls, L3, MR Profiles, FIND, Active-Risk Pills */
int  hui_setting_get_options(hui_setting_id_t id, hui_option_item_t *out_items, int max_items);
int  hui_setting_get_presets(hui_setting_id_t id, hui_preset_item_t *out_presets, int max_presets);
int  hui_setting_get_presets_for_state(const hui_state_t *st, hui_setting_id_t id,
                                       hui_preset_item_t *out_presets, int max_presets);
int  hui_setting_get_inline_ctrls(hui_setting_id_t id, hui_inline_ctrl_t *out_ctrls, int max_ctrls);
int  hui_setting_major_stride(hui_setting_id_t id);
bool hui_setting_is_major_tick(hui_setting_id_t id, int idx);

const char *hui_l3_sheet_title(hui_l3_sheet_t sheet);
const char *hui_l3_sheet_breadcrumb(hui_l3_sheet_t sheet);
int         hui_l3_sheet_get_items(const hui_state_t *st, hui_l3_sheet_t sheet,
                                   hui_l3_item_t *out_items, int max_items);

const hui_profile_info_t *hui_profile_info(int idx);
void                      hui_apply_profile(hui_state_t *st, int idx);

const char *hui_find_cat_name(hui_find_cat_t cat);
int         hui_find_get_items(hui_find_cat_t cat, hui_find_item_t *out_items, int max_items);

int         hui_get_active_risk_pills(const hui_state_t *st, hui_risk_pill_t *out_pills, int max_pills);

/* Shoot mode string */
const char *hui_shoot_mode_str(hui_shoot_mode_t m);

/* Safe freestanding string utilities */
void hui_str_copy(char *dst, int cap, const char *src);
void hui_str_cat(char *dst, int cap, const char *src);
void hui_int_to_str(int val, char *out, int cap);

#endif /* HUI_STATE_H */
