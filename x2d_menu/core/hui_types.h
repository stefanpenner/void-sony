#ifndef HUI_TYPES_H
#define HUI_TYPES_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* Native Sony A1 II hardware OSD framebuffer resolution (1:1 pixel exact!) */
#define HUI_WIDTH  640
#define HUI_HEIGHT 480

/* 3.2-inch Zero-Sub-7mm Camera HCI Metrics (native 640x480 hardware OSD, ~9.5x10.6 px/mm)
 * Every primary touch target is >= 72px tall (>= 6.8-7.1mm) and >= 118px wide (>= 12.5mm). */
#define HUI_TOPBAR_H    56 /* Used ONLY on L0 Live View HUD */
#define HUI_MODAL_HDR_H 48 /* Minimal unboxed Swiss modal header (breadcrumb + title + X) */
#define HUI_DOCK_H      44 /* Razor-slim unboxed bottom tab rail on L1 (zero top chrome bar!) */
#define HUI_DOCK_Y      (HUI_HEIGHT - HUI_DOCK_H) /* 436 */
#define HUI_CANVAS_Y    0
#define HUI_CANVAS_H    HUI_DOCK_Y                /* 436 */

/* RGBA4444-Native Neutral Matte Carbon Palette (zero 4-bit color cast or banding!) */
#define HUI_COL_BG_CANVAS     0xFF000000u /* True black optical well (#000) */
#define HUI_COL_BG_CHROME     0xFF111111u /* Matte carbon command bars (#111) */
#define HUI_COL_BG_HIST       0xFF000000u /* Recessed histogram well (#000) */
#define HUI_COL_SURFACE       0xFF111111u /* Quiet borderless matte tile (#111) */
#define HUI_COL_SURFACE_LIFT  0xFF222222u /* Lifted / elevated control (#222) */
#define HUI_COL_SURFACE_FOCUS 0xFF222222u /* Focused / selected tile (#222) */
#define HUI_COL_SURFACE_PRESS 0xFF333333u /* Active pressed tactile state (#333) */
#define HUI_COL_SURFACE_WELL  0xFF000000u /* Recessed ruler / scale well (#000) */
#define HUI_COL_BORDER        0xFF222222u /* Whisper-quiet seam (#222) */
#define HUI_COL_BORDER_SUBTLE 0xFF222222u /* Internal divider (#222) */
#define HUI_COL_BORDER_BRIGHT 0xFF444444u /* Crisp focused edge (#444) */

#define HUI_COL_ACCENT        0xFFFF6622u /* RGBA4444-exact Hasselblad Shutter Orange (#F62) */
#define HUI_COL_ACCENT_DIM    0xFF331100u /* Deep warm orange wash (#310) */
#define HUI_COL_ACCENT_SOFT   0x66FF6622u /* Translucent orange highlight */

#define HUI_COL_TEXT_PRIMARY  0xFFFFFFFFu /* Pure white daylight ink (#FFF) */
#define HUI_COL_TEXT_SECOND   0xFFAAAAAAu /* Neutral silver metadata (#AAA) */
#define HUI_COL_TEXT_TERTIARY 0xFF777777u /* Quiet secondary hint (#777) */

/* RGBA4444-Native Semantic Optical Accents */
#define HUI_COL_GREEN         0xFF55DDAAu /* Optical sage (#5DA) */
#define HUI_COL_GREEN_BG      0xFF112211u
#define HUI_COL_AMBER         0xFFFFCC44u /* Optical amber (#FC4) */
#define HUI_COL_AMBER_BG      0xFF221100u
#define HUI_COL_TEAL          0xFF66AAFFu /* Optical blue (#6AF) */
#define HUI_COL_TEAL_BG       0xFF111122u
#define HUI_COL_RED           0xFFEE4444u /* Signal red (#E44) */
#define HUI_COL_RED_BG        0xFF221111u

typedef struct {
    int x;
    int y;
    int w;
    int h;
} hui_rect_t;

/* 10 Selectable Camera UI Design Languages */
typedef enum {
    HUI_THEME_VOID_BLUE   = 0, /* Blue · Reticle (Blue Void — default) */
    HUI_THEME_ORANGE_VOID = 1, /* Orange · Reticle (Orange Void) */
    HUI_THEME_VOID        = 2, /* Mono · Reticle */
    HUI_THEME_PAPER       = 3, /* Daylight · Matte */
    HUI_THEME_STUDIO      = 4, /* Amber · Floating */
    HUI_THEME_SIGNAL      = 5, /* Crimson · Hairline */
    HUI_THEME_VOID_PAPER  = 6, /* Obsidian · Matte (dark twin of Paper) */
    HUI_THEME_LUMEN       = 7, /* Yellow · Squircle */
    HUI_THEME_DARKROOM    = 8, /* Safelight · Night */
    HUI_THEME_CARBON      = 9, /* Orange · Grid */
    HUI_THEME_COUNT       = 10,
    /* Backwards-compatible aliases */
    HUI_THEME_OBSIDIAN    = HUI_THEME_VOID_BLUE,
    HUI_THEME_SUNLIGHT    = HUI_THEME_PAPER,
    HUI_THEME_NIGHT_RED   = HUI_THEME_DARKROOM
} hui_theme_t;

typedef struct {
    hui_theme_t id;
    uint32_t bg_canvas;
    uint32_t bg_chrome;
    uint32_t bg_hist;
    uint32_t surface;
    uint32_t surface_lift;
    uint32_t surface_focus;
    uint32_t surface_press;
    uint32_t surface_well;
    uint32_t border;
    uint32_t border_subtle;
    uint32_t border_bright;
    uint32_t accent;
    uint32_t accent_dim;
    uint32_t text_primary;
    uint32_t text_second;
    uint32_t text_tertiary;
    uint32_t green;
    uint32_t green_bg;
    uint32_t amber;
    uint32_t amber_bg;
    uint32_t teal;
    uint32_t teal_bg;
    uint32_t red;
    uint32_t red_bg;
    uint32_t toast_bg;
    bool     is_night_red;
    bool     is_light;       /* true ONLY for Paper (high-contrast matte daylight mode) */
    int      card_radius;    /* 0 Signal/Void/Darkroom, 2 Carbon, 4 Paper, 6 Studio, 12 Lumen */
    int      tile_inset;     /* 0 Signal/Void/Darkroom hairline grid, 3 Carbon grid, 5 Studio/Lumen/Paper floating cards */
    bool     center_tiles;   /* false left-aligned, true Studio/Lumen centered numerals */
    bool     pill_dock;      /* true Lumen floating capsule pill for active bottom tab */
    bool     reticle_focus;  /* true Void/Darkroom 4-corner viewfinder brackets + inverted badges */
    bool     caret_ruler;    /* true Lumen downward yellow caret + dense wheel ticks */
    bool     crimson_dot;    /* true Signal/Paper minimalist accent dot + razor needle/bar */
    bool     alpha_left_bar; /* true Carbon left-edge orange bar + 1px orange outline */
} hui_theme_colors_t;

/* 3-Mode L0 Live View HUD Cycle (Full -> Minimal -> Clean) */
typedef enum {
    HUI_L0_FULL = 0,
    HUI_L0_MINIMAL = 1,
    HUI_L0_CLEAN = 2,
    HUI_L0_MODE_COUNT = 3
} hui_l0_hud_mode_t;

/* 4 Selectable Field-Ready Camera UI Layout Modes */
typedef enum {
    HUI_LAYOUT_STANDARD     = 0, /* 2x3 Void Matrix + Bottom Tab Rail */
    HUI_LAYOUT_RIGHT_THUMB  = 1, /* Telephoto One-Handed Deck: Live View left 60%, Thumb Rail right 40% */
    HUI_LAYOUT_DIRECT_RINGS = 2, /* Direct-Ring Exposure Deck: 4 Engraved Stop Barrels + LOCK/AUTO */
    HUI_LAYOUT_CINEMA_HOME  = 3, /* Cinema Home Status Board: 6 Giant Status Tiles + Inline Bottom Tape */
    HUI_LAYOUT_COUNT        = 4
} hui_layout_mode_t;

/* 5 Flat HUI Screens (L1) */
typedef enum {
    HUI_TAB_CONTROL = 0,
    HUI_TAB_CAPTURE = 1,
    HUI_TAB_FOCUS   = 2,
    HUI_TAB_VIDEO   = 3,
    HUI_TAB_SYSTEM  = 4,
    HUI_TAB_COUNT   = 5
} hui_tab_t;

/* Every editable/viewable setting in HUI (v1 enum IDs preserved for ABI compat) */
typedef enum {
    /* CONTROL */
    HUI_SET_SHUTTER = 0,
    HUI_SET_APERTURE,
    HUI_SET_ISO,
    HUI_SET_EV_COMP,
    HUI_SET_WHITE_BALANCE,
    HUI_SET_AF_MODE,

    /* CAPTURE */
    HUI_SET_DRIVE_MODE,
    HUI_SET_SHUTTER_TYPE,
    HUI_SET_FILE_FORMAT,
    HUI_SET_METERING,
    HUI_SET_CREATIVE_LOOK,
    HUI_SET_ASPECT_RATIO,

    /* FOCUS */
    HUI_SET_SUBJECT_REC,
    HUI_SET_FOCUS_AREA,
    HUI_SET_TRACKING_SENS,
    HUI_SET_PEAKING_LEVEL,
    HUI_SET_PEAKING_COLOR,

    /* VIDEO */
    HUI_SET_VIDEO_RES,
    HUI_SET_VIDEO_FPS,
    HUI_SET_VIDEO_CODEC,
    HUI_SET_PICTURE_PROFILE,
    HUI_SET_DESQUEEZE,
    HUI_SET_STEADYSHOT,

    /* SYSTEM */
    HUI_SET_BRIGHTNESS,
    HUI_SET_FINDER_MONITOR,
    HUI_SET_SILENT_MODE,
    HUI_SET_AIRPLANE_MODE,
    HUI_SET_GRID_LINES,
    HUI_SET_STORAGE_INFO, /* Strictly READ-ONLY telemetry */

    /* Auxiliary WB Kelvin */
    HUI_SET_WB_KELVIN,

    /* ---- 2026 UX Spec Extended α1 II Ver. 4.00 Settings ---- */
    HUI_SET_SETTING_EFFECT,
    HUI_SET_ANTI_FLICKER,
    HUI_SET_VAR_SHUTTER,
    HUI_SET_FLASH_MODE,
    HUI_SET_FLASH_COMP,

    HUI_SET_ISO_MIN,
    HUI_SET_ISO_MAX,
    HUI_SET_AUTO_ISO_MIN_SS,
    HUI_SET_AWB_PRIORITY,

    HUI_SET_PRECAPTURE_ON,
    HUI_SET_PRECAPTURE_BUF,
    HUI_SET_C5_SPEED_BOOST,

    HUI_SET_APSC_CROP,
    HUI_SET_DUAL_SLOT_MODE,
    HUI_SET_JPEG_QUALITY,
    HUI_SET_DRO,
    HUI_SET_COLOR_SPACE,
    HUI_SET_LOOK_CONTRAST,
    HUI_SET_LOOK_SAT,
    HUI_SET_LOOK_SHARP,

    HUI_SET_MULTISHOT_MODE,
    HUI_SET_BRACKET_SHOTS,
    HUI_SET_BRACKET_STEP,
    HUI_SET_PIXEL_SHIFT_MODE,
    HUI_SET_COMP_NR_FRAMES,

    HUI_SET_ZEBRAS,
    HUI_SET_HISTOGRAM,
    HUI_SET_LEVEL,

    HUI_SET_AF_C_PRIORITY,
    HUI_SET_AF_S_PRIORITY,
    HUI_SET_FULLTIME_DMF,
    HUI_SET_EYE_PRIORITY,
    HUI_SET_REC_PERSISTENCE,
    HUI_SET_FOCUS_FRAME_COL,
    HUI_SET_AF_TRANS_SPEED,
    HUI_SET_AF_SHIFT_SENS,
    HUI_SET_FOCUS_MAP,
    HUI_SET_MF_ASSIST,
    HUI_SET_TOUCH_OP,
    HUI_SET_BREATHING_COMP,

    HUI_SET_SQ_FPS,
    HUI_SET_PROXY_REC,
    HUI_SET_VIDEO_BITDEPTH,
    HUI_SET_HDMI_RAW,
    HUI_SET_CINE_EI_MODE,
    HUI_SET_GAMMA_ASSIST,
    HUI_SET_FRAMING_STAB,
    HUI_SET_AUDIO_GAIN,
    HUI_SET_AUDIO_CH,
    HUI_SET_WIND_FILTER,
    HUI_SET_TIMECODE_MODE,
    HUI_SET_TALLY_LAMP,

    HUI_SET_THEME,
    HUI_SET_EVF_FPS,
    HUI_SET_ASPECT_MARKER,
    HUI_SET_HUI_TRIGGER,
    HUI_SET_DIAL_LOCK,
    HUI_SET_WIFI_ON,
    HUI_SET_USB_MODE,
    HUI_SET_AUTO_PWR_TEMP,
    HUI_SET_FOCUS_PULL,   /* Cine Focus Pull / Mark A / Pull->A / Inf Astro / Focus Bracket */
    HUI_SET_OSD_ALPHA,    /* Hardware VDF OSD Transparency (100% / 80% Live-View / 65% Ghost) */

    /* Virtual L1 tile dispatch IDs */
    HUI_SET_PROFILES_MR,
    HUI_SET_CONTROLS_DIALS,
    HUI_SET_CONNECTIVITY,
    HUI_SET_CAMERA_SAFETY,
    HUI_SET_LINK_REMOTE,  /* Opt-in VoidSony Link LAN WebSocket remote (OFF by default) */

    HUI_SET_COUNT
} hui_setting_id_t;

/* Shooting mode displayed in top status bar */
typedef enum {
    HUI_MODE_M = 0,
    HUI_MODE_A,
    HUI_MODE_S,
    HUI_MODE_P,
    HUI_MODE_MOVIE
} hui_shoot_mode_t;

/* Active modal overlay (Strict 3-layer max depth) */
typedef enum {
    HUI_MODAL_NONE = 0,
    HUI_MODAL_PICKER_SCALE,   /* L2: Precision vernier wheel/scrubber + 4 giant presets + inline */
    HUI_MODAL_PICKER_OPTIONS, /* L2: Option grid + conflict dimming + inline sub-controls */
    HUI_MODAL_STORAGE_RO,     /* L2: Read-only dual card telemetry + dual-slot routing (ZERO format) */
    HUI_MODAL_L3_SHEET,       /* L3: Paginated 4-row giant Swiss table (94px/row) */
    HUI_MODAL_PROFILES,       /* Quick Profiles Drawer (MR1-MR4 + Still/Movie Mode strip) */
    HUI_MODAL_FIND,           /* Plain-English Quick-Jump Index */
    HUI_MODAL_HUB             /* Hasselblad 2x2 Giant Category Hub (Capture / Focus / Video / System) */
} hui_modal_t;

/* L3 Pro Drill-In Sheets */
typedef enum {
    HUI_L3_NONE = 0,
    HUI_L3_SHUTTER_SYNC,
    HUI_L3_FILE_ROUTING,
    HUI_L3_COLOR_FINE,
    HUI_L3_MULTISHOT_PARAMS,
    HUI_L3_AF_PRIORITY,
    HUI_L3_AUTO_SUBJECT_POOL,
    HUI_L3_VIDEO_AF_RESP,
    HUI_L3_MF_ASSISTS,
    HUI_L3_VIDEO_OPEN_GATE,
    HUI_L3_VIDEO_SQ,
    HUI_L3_VIDEO_LOG_OPTICS,
    HUI_L3_VIDEO_AUDIO,
    HUI_L3_DISPLAY_PRO,
    HUI_L3_CONTROLS_HW,
    HUI_L3_CONNECTIVITY_PWR,
    HUI_L3_CAMERA_SAFETY,
    HUI_L3_COUNT
} hui_l3_sheet_t;

/* FIND Quick-Jump task categories */
typedef enum {
    HUI_FIND_ACTION = 0,
    HUI_FIND_AUTOFOCUS,
    HUI_FIND_EXPOSURE,
    HUI_FIND_VIDEO,
    HUI_FIND_HARDWARE,
    HUI_FIND_CAT_COUNT
} hui_find_cat_t;

/* Input event types (Touch + Sony A1 II physical controls; appended cleanly for ABI compat) */
typedef enum {
    HUI_EVT_NONE = 0,
    /* Touchscreen */
    HUI_EVT_TOUCH_DOWN,
    HUI_EVT_TOUCH_MOVE,
    HUI_EVT_TOUCH_UP,
    /* D-pad & center */
    HUI_EVT_BTN_UP,
    HUI_EVT_BTN_DOWN,
    HUI_EVT_BTN_LEFT,
    HUI_EVT_BTN_RIGHT,
    HUI_EVT_BTN_CENTER,
    /* Camera dedicated buttons */
    HUI_EVT_BTN_MENU,   /* Toggle HUI overlay on/off (or instant return to L0) */
    HUI_EVT_BTN_FN,     /* Cycle tabs / quick jump */
    HUI_EVT_BTN_TRASH,  /* Deterministic Esc/Back unwind chain */
    HUI_EVT_BTN_C1,     /* Direct jump: Focus */
    HUI_EVT_BTN_C2,     /* Direct jump: Capture */
    HUI_EVT_BTN_C3,     /* Direct jump: Video */
    HUI_EVT_BTN_C4,     /* Direct jump: System */
    /* Command dials */
    HUI_EVT_DIAL_FRONT_CW,
    HUI_EVT_DIAL_FRONT_CCW,
    HUI_EVT_DIAL_REAR_CW,
    HUI_EVT_DIAL_REAR_CCW,
    /* Optical Monolith L0 Display Cycle & Zero-Chrome Speed-Edit triggers */
    HUI_EVT_BTN_DISP,       /* Cycle L0 Full -> Minimal -> Clean */
    HUI_EVT_SPEED_SHUTTER,  /* Pop Speed-Edit Plate: Shutter */
    HUI_EVT_SPEED_APERTURE, /* Pop Speed-Edit Plate: Aperture */
    HUI_EVT_SPEED_EV,       /* Pop Speed-Edit Plate: Exposure Comp */
    HUI_EVT_SPEED_WB        /* Pop Speed-Edit Plate: White Balance */
} hui_event_type_t;

typedef struct {
    hui_event_type_t type;
    int              x; /* 0..1023 for touch */
    int              y; /* 0..681 for touch */
} hui_event_t;

/* Read-only storage slot telemetry */
typedef struct {
    bool     inserted;
    char     media_type[24];
    char     capacity_gb[16];
    int      free_pct;
    int      rem_stills;
    int      rem_video_min;
    bool     healthy;
} hui_card_slot_t;

/* Complete synchronized Sony α1 II (Ver. 4.00) camera settings & telemetry */
typedef struct {
    hui_shoot_mode_t shoot_mode;
    char             lens_name[32];
    int              battery_pct;
    hui_card_slot_t  slot[2];

    /* Core Exposure */
    int shutter_idx;
    int aperture_idx;
    int iso_idx;
    int ev_idx;
    int wb_mode_idx;
    int wb_kelvin_idx;
    int wb_shift_ab;
    int wb_shift_gm;
    int awb_priority_idx;

    /* Exposure & Shutter Pro */
    int setting_effect;
    int anti_flicker;
    int var_shutter;
    int flash_mode_idx;
    int flash_comp_idx;
    int iso_min_idx;
    int iso_max_idx;
    int auto_iso_min_ss_idx;

    /* Drive, Speed & Capture */
    int drive_mode_idx;
    int precapture_on;
    int precapture_buf_idx;
    int c5_speed_boost_idx;
    int shutter_type_idx;
    int file_format_idx;
    int apsc_crop;
    int dual_slot_mode_idx;
    int jpeg_quality_idx;
    int metering_idx;
    int creative_look_idx;
    int dro_idx;
    int color_space_idx;
    int look_contrast_idx;
    int look_sat_idx;
    int look_sharp_idx;
    int aspect_ratio_idx;
    int multishot_mode_idx;
    int bracket_shots_idx;
    int bracket_step_idx;
    int pixel_shift_idx;
    int comp_nr_frames_idx;
    int zebras_idx;
    int histogram_on;
    int level_on;

    /* Focus (Real-time Recognition AF+ Ver. 4.00) */
    int af_mode_idx;
    int af_c_priority_idx;
    int af_s_priority_idx;
    int fulltime_dmf;
    int subject_rec_idx;
    int eye_priority_idx;
    uint8_t auto_pool_mask;
    int rec_persistence_idx;
    int focus_area_idx;
    int focus_frame_col_idx;
    int tracking_sens_idx;
    int af_trans_speed_idx;
    int af_shift_sens_idx;
    int peaking_level_idx;
    int peaking_color_idx;
    int focus_map_on;
    int mf_assist_on;
    int touch_op_idx;
    int breathing_comp;

    /* Video & Audio */
    int video_res_idx;
    int video_fps_idx;
    int sq_fps_idx;
    int proxy_rec;
    int video_codec_idx;
    int video_bitdepth_idx;
    int hdmi_raw_out;
    int picture_prof_idx;
    int cine_ei_mode_idx;
    int gamma_disp_assist;
    int desqueeze_idx;
    int steadyshot_idx;
    int framing_stab;
    int audio_gain_idx;
    int audio_level_l;
    int audio_level_r;
    int audio_ch_idx;
    int wind_filter_idx;
    int timecode_mode_idx;
    int tally_lamp;

    /* System, Display, Profiles & Hardware */
    int brightness_idx;
    int theme_idx;
    int layout_idx;          /* hui_layout_mode_t (0=Standard, 1=Right-Thumb, 2=Direct Rings, 3=Cinema Home) */
    int saved_manual_iso_idx;/* Last non-AUTO ISO index for Direct-Ring AUTO/LOCK toggle */
    int evf_fps_idx;
    int finder_mon_idx;
    int silent_mode;
    int airplane_mode;
    int grid_lines_idx;
    int aspect_marker_idx;
    int active_profile;
    int hui_trigger_idx;
    int dial_lock;
    int wifi_on;
    int link_remote_on;      /* Opt-in VoidSony Link LAN WebSocket server (0=OFF default, 1=ON) */
    int usb_mode_idx;
    int auto_pwr_temp_idx;
    int focus_pull_idx;
    int osd_alpha_idx;

    /* Live Hardware Telemetry (synced read-only from appFw.so model_data) */
    uint8_t  live_hist[48];
    bool     live_hist_valid;
    int      lens_f_min_idx;
    int      lens_f_max_idx;
    uint16_t focus_pos;
} hui_camera_state_t;

#endif /* HUI_TYPES_H */
