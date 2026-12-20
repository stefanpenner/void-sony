#include "hui_state.h"
#include "hui_gfx.h"

/* ---- Freestanding String Helpers ---- */

void hui_str_copy(char *dst, int cap, const char *src) {
    if (!dst || cap <= 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    int i = 0;
    while (i < cap - 1 && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

void hui_str_cat(char *dst, int cap, const char *src) {
    if (!dst || cap <= 0 || !src) return;
    int i = 0;
    while (i < cap - 1 && dst[i] != '\0') ++i;
    int j = 0;
    while (i < cap - 1 && src[j] != '\0') {
        dst[i++] = src[j++];
    }
    dst[i] = '\0';
}

void hui_int_to_str(int val, char *out, int cap) {
    if (!out || cap <= 1) return;
    int pos = 0;
    if (val < 0) {
        out[pos++] = '-';
        val = -val;
    }
    char tmp[16];
    int n = 0;
    if (val == 0) {
        tmp[n++] = '0';
    } else {
        while (val > 0 && n < 15) {
            tmp[n++] = (char)('0' + (val % 10));
            val /= 10;
        }
    }
    while (n > 0 && pos < cap - 1) {
        out[pos++] = tmp[--n];
    }
    out[pos] = '\0';
}

/* ---- 7 Camera UI Design Languages (RGBA4444-Exact, Zero Color Cast) ----
 * Every channel is snapped to exact 4-bit RGBA4444 steps (0x00, 0x11, ..., 0xFF)
 * so the 3.2" 16bpp OSD renders with crisp contrast and zero quantization cast. */

static const hui_theme_colors_t k_theme_signal = {
    /* SIGNAL: Full-bleed 0px hairline grid + Crimson dot */
    .id             = HUI_THEME_SIGNAL,
    .bg_canvas      = 0xFF000000u,
    .bg_chrome      = 0xFF000000u,
    .bg_hist        = 0xFF000000u,
    .surface        = 0xFF000000u,
    .surface_lift   = 0xFF111111u,
    .surface_focus  = 0xFF111111u,
    .surface_press  = 0xFF222222u,
    .surface_well   = 0xFF000000u,
    .border         = 0xFF222222u,
    .border_subtle  = 0xFF111111u,
    .border_bright  = 0xFF444444u,
    .accent         = 0xFFEE2222u,
    .accent_dim     = 0xFF331111u,
    .text_primary   = 0xFFFFFFFFu,
    .text_second    = 0xFFAAAAAAu,
    .text_tertiary  = 0xFF666666u,
    .green          = 0xFF44DD88u,
    .green_bg       = 0xFF112211u,
    .amber          = 0xFFEEBB33u,
    .amber_bg       = 0xFF222211u,
    .teal           = 0xFFCCCCCCu,
    .teal_bg        = 0xFF222222u,
    .red            = 0xFFEE2222u,
    .red_bg         = 0xFF221111u,
    .toast_bg       = 0xFF111111u,
    .is_night_red   = false,
    .is_light       = false,
    .card_radius    = 0,
    .tile_inset     = 0,
    .center_tiles   = false,
    .pill_dock      = false,
    .reticle_focus  = false,
    .caret_ruler    = false,
    .crimson_dot    = true,
    .alpha_left_bar = false
};

static const hui_theme_colors_t k_theme_studio = {
    /* STUDIO: Floating 6px matte cards + Studio Amber */
    .id             = HUI_THEME_STUDIO,
    .bg_canvas      = 0xFF000000u,
    .bg_chrome      = 0xFF000000u,
    .bg_hist        = 0xFF000000u,
    .surface        = 0xFF111111u,
    .surface_lift   = 0xFF222222u,
    .surface_focus  = 0xFF222222u,
    .surface_press  = 0xFF333333u,
    .surface_well   = 0xFF111111u,
    .border         = 0xFF222222u,
    .border_subtle  = 0xFF111111u,
    .border_bright  = 0xFF555555u,
    .accent         = 0xFFFFAA22u,
    .accent_dim     = 0xFF332200u,
    .text_primary   = 0xFFFFFFFFu,
    .text_second    = 0xFFBBBBBBu,
    .text_tertiary  = 0xFF777777u,
    .green          = 0xFF44DD88u,
    .green_bg       = 0xFF112211u,
    .amber          = 0xFFFFAA22u,
    .amber_bg       = 0xFF222211u,
    .teal           = 0xFFBBBBBBu,
    .teal_bg        = 0xFF222222u,
    .red            = 0xFFEE3333u,
    .red_bg         = 0xFF221111u,
    .toast_bg       = 0xFF111111u,
    .is_night_red   = false,
    .is_light       = false,
    .card_radius    = 6,
    .tile_inset     = 5,
    .center_tiles   = true,
    .pill_dock      = false,
    .reticle_focus  = false,
    .caret_ruler    = false,
    .crimson_dot    = false,
    .alpha_left_bar = false
};

static const hui_theme_colors_t k_theme_lumen = {
    /* LUMEN: 12px squircle cards, capsule dock, yellow dial caret, capsule switches */
    .id             = HUI_THEME_LUMEN,
    .bg_canvas      = 0xFF000000u,
    .bg_chrome      = 0xFF000000u,
    .bg_hist        = 0xFF000000u,
    .surface        = 0xFF111111u,
    .surface_lift   = 0xFF222222u,
    .surface_focus  = 0xFF222222u,
    .surface_press  = 0xFF333333u,
    .surface_well   = 0xFF111111u,
    .border         = 0xFF222222u,
    .border_subtle  = 0xFF111111u,
    .border_bright  = 0xFF444444u,
    .accent         = 0xFFFFDD22u,
    .accent_dim     = 0xFF333300u,
    .text_primary   = 0xFFFFFFFFu,
    .text_second    = 0xFFAAAAAAu,
    .text_tertiary  = 0xFF666666u,
    .green          = 0xFF33CC66u,
    .green_bg       = 0xFF112211u,
    .amber          = 0xFFFFAA22u,
    .amber_bg       = 0xFF222211u,
    .teal           = 0xFFFFDD22u,
    .teal_bg        = 0xFF222211u,
    .red            = 0xFFFF3333u,
    .red_bg         = 0xFF221111u,
    .toast_bg       = 0xFF222222u,
    .is_night_red   = false,
    .is_light       = false,
    .card_radius    = 12,
    .tile_inset     = 5,
    .center_tiles   = true,
    .pill_dock      = true,
    .reticle_focus  = false,
    .caret_ruler    = true,
    .crimson_dot    = false,
    .alpha_left_bar = false
};

static const hui_theme_colors_t k_theme_void = {
    /* VOID: Optical Viewfinder / Ground-Glass Telemetry (4-corner white reticles + inverted badges) */
    .id             = HUI_THEME_VOID,
    .bg_canvas      = 0xFF000000u,
    .bg_chrome      = 0xFF000000u,
    .bg_hist        = 0xFF000000u,
    .surface        = 0xFF000000u,
    .surface_lift   = 0xFF111111u,
    .surface_focus  = 0xFF111111u,
    .surface_press  = 0xFF222222u,
    .surface_well   = 0xFF000000u,
    .border         = 0xFF222222u,
    .border_subtle  = 0xFF111111u,
    .border_bright  = 0xFF555555u,
    .accent         = 0xFFFFFFFFu,
    .accent_dim     = 0xFF222222u,
    .text_primary   = 0xFFFFFFFFu,
    .text_second    = 0xFF999999u,
    .text_tertiary  = 0xFF555555u,
    .green          = 0xFF44DD88u,
    .green_bg       = 0xFF112211u,
    .amber          = 0xFFEEBB33u,
    .amber_bg       = 0xFF222211u,
    .teal           = 0xFFDDDDDDu,
    .teal_bg        = 0xFF222222u,
    .red            = 0xFFEE3333u,
    .red_bg         = 0xFF221111u,
    .toast_bg       = 0xFF111111u,
    .is_night_red   = false,
    .is_light       = false,
    .card_radius    = 0,
    .tile_inset     = 0,
    .center_tiles   = false,
    .pill_dock      = false,
    .reticle_focus  = true,
    .caret_ruler    = false,
    .crimson_dot    = false,
    .alpha_left_bar = false
};

static const hui_theme_colors_t k_theme_carbon = {
    /* CARBON: Recessed 2px Fn grid + crisp left-edge orange bar */
    .id             = HUI_THEME_CARBON,
    .bg_canvas      = 0xFF000000u,
    .bg_chrome      = 0xFF000000u,
    .bg_hist        = 0xFF000000u,
    .surface        = 0xFF111111u,
    .surface_lift   = 0xFF222222u,
    .surface_focus  = 0xFF222222u,
    .surface_press  = 0xFF333333u,
    .surface_well   = 0xFF000000u,
    .border         = 0xFF222222u,
    .border_subtle  = 0xFF111111u,
    .border_bright  = 0xFF555555u,
    .accent         = 0xFFFF6611u,
    .accent_dim     = 0xFF331100u,
    .text_primary   = 0xFFFFFFFFu,
    .text_second    = 0xFFAAAAAAu,
    .text_tertiary  = 0xFF666666u,
    .green          = 0xFF44DD88u,
    .green_bg       = 0xFF112211u,
    .amber          = 0xFFFFCC22u,
    .amber_bg       = 0xFF222200u,
    .teal           = 0xFFCCCCCCu,
    .teal_bg        = 0xFF222222u,
    .red            = 0xFFEE3333u,
    .red_bg         = 0xFF221111u,
    .toast_bg       = 0xFF111111u,
    .is_night_red   = false,
    .is_light       = false,
    .card_radius    = 2,
    .tile_inset     = 3,
    .center_tiles   = false,
    .pill_dock      = false,
    .reticle_focus  = false,
    .caret_ruler    = false,
    .crimson_dot    = false,
    .alpha_left_bar = true
};

static const hui_theme_colors_t k_theme_darkroom = {
    /* DARKROOM: Zero-White Optical Safelight / Astro Night Vision (G <= 0x22, B <= 0x11) */
    .id             = HUI_THEME_DARKROOM,
    .bg_canvas      = 0xFF000000u,
    .bg_chrome      = 0xFF000000u,
    .bg_hist        = 0xFF000000u,
    .surface        = 0xFF000000u,
    .surface_lift   = 0xFF110000u,
    .surface_focus  = 0xFF220000u,
    .surface_press  = 0xFF330000u,
    .surface_well   = 0xFF110000u,
    .border         = 0xFF330000u,
    .border_subtle  = 0xFF220000u,
    .border_bright  = 0xFF661111u,
    .accent         = 0xFFFF2211u,
    .accent_dim     = 0xFF330000u,
    .text_primary   = 0xFFEE2211u,
    .text_second    = 0xFF991111u,
    .text_tertiary  = 0xFF661111u,
    .green          = 0xFFCC2211u,
    .green_bg       = 0xFF220000u,
    .amber          = 0xFFEE2211u,
    .amber_bg       = 0xFF220000u,
    .teal           = 0xFFBB1111u,
    .teal_bg        = 0xFF220000u,
    .red            = 0xFFFF2211u,
    .red_bg         = 0xFF330000u,
    .toast_bg       = 0xFF110000u,
    .is_night_red   = true,
    .is_light       = false,
    .card_radius    = 0,
    .tile_inset     = 0,
    .center_tiles   = false,
    .pill_dock      = false,
    .reticle_focus  = true,
    .caret_ruler    = false,
    .crimson_dot    = false,
    .alpha_left_bar = false
};

static const hui_theme_colors_t k_theme_paper = {
    /* PAPER: High-Contrast Matte Daylight / E-Ink Light Instrument */
    .id             = HUI_THEME_PAPER,
    .bg_canvas      = 0xFFEEEEEEu,
    .bg_chrome      = 0xFFEEEEEEu,
    .bg_hist        = 0xFFDDDDDDu,
    .surface        = 0xFFFFFFFFu,
    .surface_lift   = 0xFFFFFFFFu,
    .surface_focus  = 0xFFFFFFFFu,
    .surface_press  = 0xFFDDDDDDu,
    .surface_well   = 0xFFDDDDDDu,
    .border         = 0xFFCCCCCCu,
    .border_subtle  = 0xFFDDDDDDu,
    .border_bright  = 0xFF888888u,
    .accent         = 0xFFEE3322u,
    .accent_dim     = 0xFFEEDDDDu,
    .text_primary   = 0xFF000000u,
    .text_second    = 0xFF555555u,
    .text_tertiary  = 0xFF777777u,
    .green          = 0xFF118844u,
    .green_bg       = 0xFFDDEEDDu,
    .amber          = 0xFFCC7700u,
    .amber_bg       = 0xFFEEEECCu,
    .teal           = 0xFF2266AAu,
    .teal_bg        = 0xFFDDEEFFu,
    .red            = 0xFFEE2222u,
    .red_bg         = 0xFFEEDDDDu,
    .toast_bg       = 0xFFFFFFFFu,
    .is_night_red   = false,
    .is_light       = true,
    .card_radius    = 4,
    .tile_inset     = 5,
    .center_tiles   = false,
    .pill_dock      = false,
    .reticle_focus  = false,
    .caret_ruler    = false,
    .crimson_dot    = true,
    .alpha_left_bar = false
};

static const hui_theme_colors_t k_theme_void_paper = {
    /* VOID PAPER: Obsidian Dark-Polarity Twin of Paper (Floating #111 Cards, White 2px Frame, Vermilion Dot) */
    .id             = HUI_THEME_VOID_PAPER,
    .bg_canvas      = 0xFF000000u,
    .bg_chrome      = 0xFF000000u,
    .bg_hist        = 0xFF111111u,
    .surface        = 0xFF111111u,
    .surface_lift   = 0xFF222222u,
    .surface_focus  = 0xFF111111u,
    .surface_press  = 0xFF222222u,
    .surface_well   = 0xFF000000u,
    .border         = 0xFF222222u,
    .border_subtle  = 0xFF111111u,
    .border_bright  = 0xFF555555u,
    .accent         = 0xFFEE3322u,
    .accent_dim     = 0xFF331111u,
    .text_primary   = 0xFFFFFFFFu,
    .text_second    = 0xFFAAAAAAu,
    .text_tertiary  = 0xFF666666u,
    .green          = 0xFF44DD88u,
    .green_bg       = 0xFF112211u,
    .amber          = 0xFFEEBB33u,
    .amber_bg       = 0xFF222211u,
    .teal           = 0xFFCCCCCCu,
    .teal_bg        = 0xFF222222u,
    .red            = 0xFFEE3322u,
    .red_bg         = 0xFF221111u,
    .toast_bg       = 0xFF111111u,
    .is_night_red   = false,
    .is_light       = false,
    .card_radius    = 4,
    .tile_inset     = 5,
    .center_tiles   = false,
    .pill_dock      = false,
    .reticle_focus  = false,
    .caret_ruler    = false,
    .crimson_dot    = true,
    .alpha_left_bar = false
};

static const hui_theme_colors_t k_theme_void_blue = {
    /* VOID BLUE: Pure Achromatic Void + #66AAFF Optical Blue Reticles & Inverted Detents */
    .id             = HUI_THEME_VOID_BLUE,
    .bg_canvas      = 0xFF000000u,
    .bg_chrome      = 0xFF000000u,
    .bg_hist        = 0xFF000000u,
    .surface        = 0xFF000000u,
    .surface_lift   = 0xFF111111u,
    .surface_focus  = 0xFF111111u,
    .surface_press  = 0xFF222222u,
    .surface_well   = 0xFF000000u,
    .border         = 0xFF222222u,
    .border_subtle  = 0xFF111111u,
    .border_bright  = 0xFF555555u,
    .accent         = 0xFF66AAFFu,
    .accent_dim     = 0xFF112233u,
    .text_primary   = 0xFFFFFFFFu,
    .text_second    = 0xFF999999u,
    .text_tertiary  = 0xFF555555u,
    .green          = 0xFF44DD88u,
    .green_bg       = 0xFF112211u,
    .amber          = 0xFFEEBB33u,
    .amber_bg       = 0xFF222211u,
    .teal           = 0xFF66AAFFu,
    .teal_bg        = 0xFF112233u,
    .red            = 0xFFEE3333u,
    .red_bg         = 0xFF221111u,
    .toast_bg       = 0xFF111111u,
    .is_night_red   = false,
    .is_light       = false,
    .card_radius    = 0,
    .tile_inset     = 0,
    .center_tiles   = false,
    .pill_dock      = false,
    .reticle_focus  = true,
    .caret_ruler    = false,
    .crimson_dot    = false,
    .alpha_left_bar = false
};

static const hui_theme_colors_t k_theme_orange_void = {
    /* ORANGE VOID: Pure Achromatic Void + #FF6611 Cinnabar-Orange Reticles & Inverted Detents */
    .id             = HUI_THEME_ORANGE_VOID,
    .bg_canvas      = 0xFF000000u,
    .bg_chrome      = 0xFF000000u,
    .bg_hist        = 0xFF000000u,
    .surface        = 0xFF000000u,
    .surface_lift   = 0xFF111111u,
    .surface_focus  = 0xFF111111u,
    .surface_press  = 0xFF222222u,
    .surface_well   = 0xFF000000u,
    .border         = 0xFF222222u,
    .border_subtle  = 0xFF111111u,
    .border_bright  = 0xFF555555u,
    .accent         = 0xFFFF6611u,
    .accent_dim     = 0xFF331100u,
    .text_primary   = 0xFFFFFFFFu,
    .text_second    = 0xFF999999u,
    .text_tertiary  = 0xFF555555u,
    .green          = 0xFF44DD88u,
    .green_bg       = 0xFF112211u,
    .amber          = 0xFFFFCC22u,
    .amber_bg       = 0xFF222200u,
    .teal           = 0xFFFF6611u,
    .teal_bg        = 0xFF331100u,
    .red            = 0xFFEE3333u,
    .red_bg         = 0xFF221111u,
    .toast_bg       = 0xFF111111u,
    .is_night_red   = false,
    .is_light       = false,
    .card_radius    = 0,
    .tile_inset     = 0,
    .center_tiles   = false,
    .pill_dock      = false,
    .reticle_focus  = true,
    .caret_ruler    = false,
    .crimson_dot    = false,
    .alpha_left_bar = false
};

const hui_theme_colors_t *hui_theme_palette(hui_theme_t theme) {
    switch (theme) {
    case HUI_THEME_VOID_BLUE:   return &k_theme_void_blue;
    case HUI_THEME_ORANGE_VOID: return &k_theme_orange_void;
    case HUI_THEME_VOID:        return &k_theme_void;
    case HUI_THEME_PAPER:       return &k_theme_paper;
    case HUI_THEME_STUDIO:      return &k_theme_studio;
    case HUI_THEME_SIGNAL:      return &k_theme_signal;
    case HUI_THEME_VOID_PAPER:  return &k_theme_void_paper;
    case HUI_THEME_LUMEN:       return &k_theme_lumen;
    case HUI_THEME_DARKROOM:    return &k_theme_darkroom;
    case HUI_THEME_CARBON:      return &k_theme_carbon;
    default:                    return &k_theme_void_blue;
    }
}

/* ---- Canonical Camera Value Tables (Sony α1 II Ver. 4.00) ---- */

static const char k_shutter_vals[][8] = {
    "30\"", "25\"", "20\"", "15\"", "13\"", "10\"", "8\"", "6\"", "5\"", "4\"",
    "3.2\"", "2.5\"", "2\"", "1.6\"", "1.3\"", "1\"", "0.8\"", "0.6\"", "0.5\"", "0.4\"",
    "1/3", "1/4", "1/5", "1/6", "1/8", "1/10", "1/13", "1/15", "1/20", "1/25",
    "1/30", "1/40", "1/50", "1/60", "1/80", "1/100", "1/125", "1/160", "1/200", "1/250",
    "1/320", "1/400", "1/500", "1/640", "1/800", "1/1000", "1/1250", "1/1600", "1/2000", "1/2500",
    "1/3200", "1/4000", "1/5000", "1/6400", "1/8000", "1/10000", "1/16000", "1/32000"
};
#define K_SHUTTER_COUNT ((int)(sizeof(k_shutter_vals) / sizeof(k_shutter_vals[0])))

static const char k_aperture_vals[][6] = {
    "f/1.2", "f/1.4", "f/1.6", "f/1.8", "f/2.0", "f/2.2", "f/2.5", "f/2.8",
    "f/3.2", "f/3.5", "f/4.0", "f/4.5", "f/5.0", "f/5.6", "f/6.3", "f/7.1",
    "f/8.0", "f/9.0", "f/10",  "f/11",  "f/13",  "f/14",  "f/16",  "f/18",
    "f/20",  "f/22"
};
#define K_APERTURE_COUNT ((int)(sizeof(k_aperture_vals) / sizeof(k_aperture_vals[0])))

static const char k_iso_vals[][7] = {
    "AUTO", "50", "64", "80", "100", "125", "160", "200", "250", "320",
    "400", "500", "640", "800", "1000", "1250", "1600", "2000", "2500", "3200",
    "4000", "5000", "6400", "8000", "10000", "12800", "16000", "20000", "25600", "32000",
    "40000", "51200", "64000", "80000", "102400"
};
#define K_ISO_COUNT ((int)(sizeof(k_iso_vals) / sizeof(k_iso_vals[0])))

/* Full -5.0 to +5.0 EV in 1/3-stop steps (31 steps, index 15 = ±0.0) */
static const char k_ev_vals[][6] = {
    "-5.0", "-4.7", "-4.3", "-4.0", "-3.7", "-3.3",
    "-3.0", "-2.7", "-2.3", "-2.0", "-1.7", "-1.3", "-1.0", "-0.7", "-0.3",
    "±0.0",
    "+0.3", "+0.7", "+1.0", "+1.3", "+1.7", "+2.0", "+2.3", "+2.7", "+3.0",
    "+3.3", "+3.7", "+4.0", "+4.3", "+4.7", "+5.0"
};
#define K_EV_COUNT ((int)(sizeof(k_ev_vals) / sizeof(k_ev_vals[0])))

static const hui_option_item_t k_wb_modes[] = {
    {"AWB",      "Auto White Balance"},
    {"Daylight", "Direct Sun · 5500K"},
    {"Shade",    "Open Shade · 7500K"},
    {"Cloudy",   "Overcast Sky · 6000K"},
    {"Tungsten", "Incandescent · 3200K"},
    {"Fluor",    "Warm Fluorescent"},
    {"Kelvin",   "Custom Color Temp"}
};
#define K_WB_MODE_COUNT ((int)(sizeof(k_wb_modes) / sizeof(k_wb_modes[0])))
#define K_WB_KELVIN_COUNT 75 /* 2500K .. 9900K */

static const hui_option_item_t k_af_modes[] = {
    {"AF-S", "Single-Shot Autofocus"},
    {"AF-C", "Continuous Tracking AF"},
    {"AF-A", "Automatic AF-S / AF-C"},
    {"DMF",  "Direct Manual Focus"},
    {"MF",   "Full Manual Focus"}
};
#define K_AF_MODE_COUNT ((int)(sizeof(k_af_modes) / sizeof(k_af_modes[0])))

static const hui_option_item_t k_drive_modes[] = {
    {"Single", "Single Frame Capture"},
    {"10 fps", "Continuous Hi · Mech/Elec"},
    {"20 fps", "Continuous Hi+ Electronic"},
    {"30 fps", "Blackout-Free 30 fps"}
};
#define K_DRIVE_COUNT ((int)(sizeof(k_drive_modes) / sizeof(k_drive_modes[0])))

static const hui_option_item_t k_shutter_types[] = {
    {"Auto",       "Automatic Switching"},
    {"Mechanical", "1/400s Flash Sync"},
    {"Electronic", "Silent · 1/32000s · 30fps"}
};
#define K_SHUTTER_TYPE_COUNT ((int)(sizeof(k_shutter_types) / sizeof(k_shutter_types[0])))

static const hui_option_item_t k_file_formats[] = {
    {"Uncomp RAW", "14-bit Uncompressed"},
    {"Lossless L", "50MP Lossless RAW"},
    {"Lossless M", "21MP Lossless RAW"},
    {"Lossless S", "12MP Lossless RAW"},
    {"RAW+HEIF",   "RAW + 10-bit HEIF"},
    {"JPEG",       "Extra Fine JPEG"}
};
#define K_FILE_FORMAT_COUNT ((int)(sizeof(k_file_formats) / sizeof(k_file_formats[0])))

static const hui_option_item_t k_metering[] = {
    {"Multi",     "Evaluative Full Frame"},
    {"Center",    "Center-Weighted Avg"},
    {"Spot",      "Standard Spot Meter"},
    {"Highlight", "Protect Bright Areas"}
};
#define K_METERING_COUNT ((int)(sizeof(k_metering) / sizeof(k_metering[0])))

static const hui_option_item_t k_creative_look[] = {
    {"ST",  "Standard Balanced"},
    {"FL",  "Film · Crisp Contrast"},
    {"FL2", "Film 2 · Nostalgic"},
    {"FL3", "Film 3 · Clear"},
    {"IN",  "Instant Matte Tone"},
    {"BW",  "Rich Monochrome"}
};
#define K_CREATIVE_LOOK_COUNT ((int)(sizeof(k_creative_look) / sizeof(k_creative_look[0])))

static const hui_option_item_t k_aspect_ratio[] = {
    {"3:2",  "Full Sensor 50MP"},
    {"16:9", "Widescreen Cinema"},
    {"4:3",  "Medium Format Ratio"},
    {"1:1",  "Classic Square"}
};
#define K_ASPECT_RATIO_COUNT ((int)(sizeof(k_aspect_ratio) / sizeof(k_aspect_ratio[0])))

/* AUTO FIRST — Sony α1 II Ver. 4.00 Real-time Recognition AF+ */
static const hui_option_item_t k_subject_rec[] = {
    {"Auto",        "Real-time Rec AF+ (All)"},
    {"Human",       "Eye · Face · Body"},
    {"Animal",      "Mammal Eye & Head"},
    {"Bird",        "Avian Eye Tracking"},
    {"Animal/Bird", "Combined Wildlife AI"},
    {"Insect",      "Macro Subject AI"},
    {"Car/Train",   "Motorsport & Rail"},
    {"Airplane",    "Aviation Nose & Body"},
    {"Off",         "Standard AF Only"}
};
#define K_SUBJECT_REC_COUNT ((int)(sizeof(k_subject_rec) / sizeof(k_subject_rec[0])))

static const hui_option_item_t k_focus_area[] = {
    {"Wide",          "Full Frame Auto"},
    {"Zone",          "Movable AF Zone"},
    {"Center",        "Center Fix Point"},
    {"Spot S",        "Small Precision Spot"},
    {"Spot M",        "Medium Precision Spot"},
    {"Spot L",        "Large Precision Spot"},
    {"Expand Spot",   "Assisted Spot Area"},
    {"Tracking Spot", "Real-time Lock-On"}
};
#define K_FOCUS_AREA_COUNT ((int)(sizeof(k_focus_area) / sizeof(k_focus_area[0])))

static const char k_tracking_sens[][2] = { "1", "2", "3", "4", "5" };
#define K_TRACKING_SENS_COUNT 5

static const hui_option_item_t k_peaking_level[] = {
    {"Off",  "Peaking Disabled"},
    {"Low",  "Subtle Edge Outline"},
    {"Mid",  "Balanced Visibility"},
    {"High", "Strong Edge Highlight"}
};
#define K_PEAKING_LEVEL_COUNT ((int)(sizeof(k_peaking_level) / sizeof(k_peaking_level[0])))

static const hui_option_item_t k_peaking_color[] = {
    {"Red",    "High-Contrast Red"},
    {"Yellow", "Bright Gold Accent"},
    {"Blue",   "Cool Shadow Edge"},
    {"White",  "Neutral Monochrome"}
};
#define K_PEAKING_COLOR_COUNT ((int)(sizeof(k_peaking_color) / sizeof(k_peaking_color[0])))

static const hui_option_item_t k_video_res[] = {
    {"8K",            "7680×4320 · 16:9 10-bit"},
    {"4K",            "3840×2160 · Oversampled"},
    {"Open Gate 3x3", "Full-Sensor 3:2 Readout"},
    {"HD",            "1920×1080 · High Speed"}
};
#define K_VIDEO_RES_COUNT ((int)(sizeof(k_video_res) / sizeof(k_video_res[0])))

static const hui_option_item_t k_video_fps[] = {
    {"24p",  "23.976 fps Cinema"},
    {"25p",  "25.00 fps PAL"},
    {"30p",  "29.97 fps Broadcast"},
    {"60p",  "59.94 fps Smooth"},
    {"120p", "119.88 fps Slo-Mo"},
    {"S&Q",  "Slow & Quick 1–240 fps"}
};
#define K_VIDEO_FPS_COUNT ((int)(sizeof(k_video_fps) / sizeof(k_video_fps[0])))

static const hui_option_item_t k_video_codec[] = {
    {"XAVC HS",  "H.265 · 10-bit 4:2:2"},
    {"XAVC S",   "H.264 · Long GOP"},
    {"XAVC S-I", "All-Intra · 600 Mbps"}
};
#define K_VIDEO_CODEC_COUNT ((int)(sizeof(k_video_codec) / sizeof(k_video_codec[0])))

static const hui_option_item_t k_picture_prof[] = {
    {"Off",        "Standard Rec.709"},
    {"S-Log3",     "15+ Stops · Base 800/2500"},
    {"S-Cinetone", "Cinema Skin & Roll-off"},
    {"HLG",        "HDR Hybrid Log-Gamma"},
    {"User LUT",   "Custom 3D Monitoring LUT"}
};
#define K_PICTURE_PROF_COUNT ((int)(sizeof(k_picture_prof) / sizeof(k_picture_prof[0])))

static const hui_option_item_t k_desqueeze[] = {
    {"Off",   "Spherical 1.00×"},
    {"1.33×", "Anamorphic 1.33×"},
    {"1.5×",  "Anamorphic 1.50×"},
    {"1.6×",  "Anamorphic 1.60×"},
    {"1.8×",  "Anamorphic 1.80×"},
    {"2.0×",  "CinemaScope 2.00×"}
};
#define K_DESQUEEZE_COUNT ((int)(sizeof(k_desqueeze) / sizeof(k_desqueeze[0])))

static const hui_option_item_t k_steadyshot[] = {
    {"Off",            "Stabilization Off"},
    {"Standard",       "5-Axis Optical IBIS"},
    {"Active",         "Optical + Electronic"},
    {"Dynamic Active", "Maximum Handheld Lock"}
};
#define K_STEADYSHOT_COUNT ((int)(sizeof(k_steadyshot) / sizeof(k_steadyshot[0])))

static const char k_brightness_vals[][3] = { "-2", "-1", "0", "+1", "+2" };
#define K_BRIGHTNESS_COUNT 5

static const hui_option_item_t k_finder_mon[] = {
    {"Auto", "Eye-Sensor Auto Switch"},
    {"EVF",  "OLED Viewfinder Only"},
    {"LCD",  "Rear Monitor Only"}
};
#define K_FINDER_MON_COUNT ((int)(sizeof(k_finder_mon) / sizeof(k_finder_mon[0])))

static const hui_option_item_t k_grid_lines[] = {
    {"Off",          "Clean Live View"},
    {"Rule of 3rds", "3×3 Balanced Thirds"},
    {"Square",       "6×4 Precision Grid"},
    {"Diag+Square",  "Diagonals & Grid"}
};
#define K_GRID_LINES_COUNT ((int)(sizeof(k_grid_lines) / sizeof(k_grid_lines[0])))

/* Extended 2026 α1 II Ver. 4.00 tables (packed 2D char arrays = zero PIC relocations) */
static const char k_iso_min_vals[][4] = { "50", "100", "200", "400", "800" };
static const char k_iso_max_vals[][7] = { "1600", "3200", "6400", "12800", "25600", "51200", "102400" };
static const char k_auto_min_ss[][7]  = { "Slower", "Slow", "Std", "Fast", "Faster", "1/250", "1/500", "1/1000" };
static const char k_awb_prio[][9]     = { "Standard", "Ambience", "White" };
static const char k_precap_buf[][6]   = { "0.05s", "0.1s", "0.2s", "0.5s", "1.0s" };
static const char k_c5_boost[][7]     = { "Off", "15 fps", "20 fps", "30 fps" };
static const char k_dual_slot[][14]   = { "Simultaneous", "Sort RAW+JPEG", "Auto Switch" };
static const char k_jpeg_qual[][11]   = { "Extra Fine", "Fine", "Standard" };
static const char k_dro_vals[][5]     = { "Off", "Auto", "Lv 2", "Lv 4" };
static const char k_color_space[][9]  = { "sRGB", "AdobeRGB" };
static const char k_fine_steps[][3]   = { "-3", "-2", "-1", "0", "+1", "+2", "+3" };
static const char k_flash_modes[][11] = { "Off", "Fill Flash", "Slow Sync", "Rear Sync" };
static const char k_flash_comp[][5]   = { "-3.0", "-2.5", "-2.0", "-1.5", "-1.0", "-0.5", "0.0", "+0.5", "+1.0", "+1.5", "+2.0", "+2.5", "+3.0" };
static const char k_zebras[][5]       = { "Off", "70%", "95%", "100+" };
static const char k_af_prio[][9]      = { "AF", "Balanced", "Release" };
static const char k_eye_prio[][10]    = { "Auto", "Left Eye", "Right Eye" };
static const char k_frame_col[][6]    = { "White", "Red" };
static const char k_trans_spd[][2]    = { "1", "2", "3", "4", "5", "6", "7" };
static const char k_sq_fps[][8]       = { "1 fps", "12 fps", "24 fps", "60 fps", "120 fps", "240 fps" };
static const char k_bitdepth[][13]    = { "10-bit 4:2:2", "10-bit 4:2:0", "8-bit 4:2:0" };
static const char k_cine_ei[][9]      = { "Flexible", "Cine EI", "EI Quick" };
static const char k_audio_ch[][13]    = { "2-Ch Stereo", "4-Ch MI Shoe" };
static const char k_wind_filt[][5]    = { "Off", "Auto", "On" };
static const char k_tc_mode[][9]      = { "Free Run", "Rec Run" };
static const char k_theme_names[][14] = {
    "Blue Void", "Orange Void", "Void", "Paper", "Studio", "Signal", "Void Paper", "Lumen", "Darkroom", "Carbon"
};
static const hui_option_item_t k_theme_options[HUI_THEME_COUNT] = {
    {"Blue Void",   "Blue · Reticle"},
    {"Orange Void", "Orange · Reticle"},
    {"Void",        "Mono · Reticle"},
    {"Paper",       "Daylight · Matte"},
    {"Studio",      "Amber · Floating"},
    {"Signal",      "Crimson · Hairline"},
    {"Void Paper",  "Obsidian · Matte"},
    {"Lumen",       "Yellow · Squircle"},
    {"Darkroom",    "Safelight · Night"},
    {"Carbon",      "Orange · Grid"}
};
static const char k_evf_fps[][8]      = { "60 fps", "120 fps", "240 fps" };
static const char k_asp_markers[][7]  = { "Off", "2.39:1", "16:9", "4:3", "1:1" };
static const char k_hui_trig[][10]    = { "MENU Key", "C4 Custom", "Fn Hold" };
static const char k_usb_modes[][13]   = { "PC Remote", "Mass Storage", "MTP", "UVC Stream" };
static const char k_pwr_temp[][9]     = { "Standard", "High" };
static const char k_focus_pull[][10]  = { "Standby", "Mark A", "Pull -> A", "Inf Astro", "Focus Brk" };
static const char k_osd_alpha[][14]   = { "100% Opaque", "80% Live-View", "65% Ghost" };

static const hui_option_item_t k_multishot_modes[] = {
    {"Off",           "Standard Single/Cont."},
    {"Exp. Bracket",  "HDR Multi-Exposure"},
    {"Focus Bracket", "Focus Stack Sequence"},
    {"Pixel Shift",   "4/16-Shot up to 199MP"},
    {"Comp. RAW NR",  "4–32 Frame Noise Red."}
};
#define K_MULTISHOT_COUNT ((int)(sizeof(k_multishot_modes) / sizeof(k_multishot_modes[0])))

static const char k_brk_shots[][8]  = { "3 Shots", "5 Shots", "7 Shots", "9 Shots" };
static const char k_brk_step[][7]   = { "0.3 EV", "0.7 EV", "1.0 EV", "2.0 EV" };
static const char k_pxshift[][16]   = { "4-Shot (50MP)", "16-Shot (199MP)" };
static const char k_comp_nr[][10]   = { "4 Frames", "8 Frames", "16 Frames", "32 Frames" };

static const hui_option_item_t k_touch_ops[] = {
    {"Touch Tracking", "Tap Subject to Track"},
    {"Touch Focus",    "Tap to Move AF Point"},
    {"Off",            "Touch AF Disabled"}
};
#define K_TOUCH_OP_COUNT ((int)(sizeof(k_touch_ops) / sizeof(k_touch_ops[0])))

/* ---- Tab -> 6 Tiles Mapping ---- */

static const hui_setting_id_t k_tab_tiles_still[HUI_TAB_COUNT][6] = {
    /* CONTROL (STILL) */
    {
        HUI_SET_SHUTTER, HUI_SET_APERTURE, HUI_SET_ISO,
        HUI_SET_EV_COMP, HUI_SET_WHITE_BALANCE, HUI_SET_AF_MODE
    },
    /* CAPTURE */
    {
        HUI_SET_DRIVE_MODE, HUI_SET_SHUTTER_TYPE, HUI_SET_FILE_FORMAT,
        HUI_SET_CREATIVE_LOOK, HUI_SET_MULTISHOT_MODE, HUI_SET_METERING
    },
    /* FOCUS */
    {
        HUI_SET_AF_MODE, HUI_SET_SUBJECT_REC, HUI_SET_FOCUS_AREA,
        HUI_SET_TRACKING_SENS, HUI_SET_PEAKING_LEVEL, HUI_SET_TOUCH_OP
    },
    /* VIDEO */
    {
        HUI_SET_VIDEO_RES, HUI_SET_VIDEO_FPS, HUI_SET_VIDEO_CODEC,
        HUI_SET_PICTURE_PROFILE, HUI_SET_STEADYSHOT, HUI_SET_AUDIO_GAIN
    },
    /* SYSTEM */
    {
        HUI_SET_BRIGHTNESS, HUI_SET_STORAGE_INFO, HUI_SET_PROFILES_MR,
        HUI_SET_CONTROLS_DIALS, HUI_SET_CONNECTIVITY, HUI_SET_CAMERA_SAFETY
    }
};

/* ---- Quick Profiles (MR1–MR4) ---- */

static const hui_profile_info_t k_profiles[HUI_PROFILE_COUNT] = {
    {"MR1", "Birds 30fps",     "30fps · Pre-Cap 0.5s · Bird AF",  "ACTION"},
    {"MR2", "Studio Portrait", "Single · Human Eye-AF · f/1.4",   "PORTRAIT"},
    {"MR3", "Open Gate 24p",   "OG 3×3 · 24p · 1/50 · S-Log3",    "CINEMA"},
    {"MR4", "Silent Event",    "10fps · Silent · Auto+ AF",       "EVENT"}
};

/* ---- Initialization ---- */

static void hui_default_camera_state(hui_camera_state_t *c) {
    c->shoot_mode = HUI_MODE_M;
    hui_str_copy(c->lens_name, sizeof(c->lens_name), "FE 50mm f/1.2 GM");
    c->battery_pct = 84;

    c->slot[0].inserted = true;
    hui_str_copy(c->slot[0].media_type, sizeof(c->slot[0].media_type), "CFexpress Type A");
    hui_str_copy(c->slot[0].capacity_gb, sizeof(c->slot[0].capacity_gb), "160 GB");
    c->slot[0].free_pct = 72;
    c->slot[0].rem_stills = 412;
    c->slot[0].rem_video_min = 42;
    c->slot[0].healthy = true;

    c->slot[1].inserted = true;
    hui_str_copy(c->slot[1].media_type, sizeof(c->slot[1].media_type), "SDXC UHS-II V90");
    hui_str_copy(c->slot[1].capacity_gb, sizeof(c->slot[1].capacity_gb), "128 GB");
    c->slot[1].free_pct = 64;
    c->slot[1].rem_stills = 412;
    c->slot[1].rem_video_min = 58;
    c->slot[1].healthy = true;

    c->shutter_idx       = 45; /* 1/1000 */
    c->aperture_idx      = 1;  /* f/1.4 */
    c->iso_idx           = 13; /* 800 */
    c->ev_idx            = 16; /* +0.3 (15 = ±0.0) */
    c->wb_mode_idx       = 6;  /* Kelvin */
    c->wb_kelvin_idx     = 31; /* 5600K */
    c->wb_shift_ab       = 0;
    c->wb_shift_gm       = 0;
    c->awb_priority_idx  = 0;  /* Standard */

    c->setting_effect      = 1;
    c->anti_flicker        = 0;
    c->var_shutter         = 0;
    c->flash_mode_idx      = 0;
    c->flash_comp_idx      = 6; /* 0.0 */
    c->iso_min_idx         = 1; /* 100 */
    c->iso_max_idx         = 2; /* 6400 */
    c->auto_iso_min_ss_idx = 5; /* 1/250 */

    c->drive_mode_idx     = 2; /* 20 fps */
    c->precapture_on      = 1; /* On (surfaces PRE-CAP 0.5s risk pill!) */
    c->precapture_buf_idx = 3; /* 0.5s */
    c->c5_speed_boost_idx = 3; /* 30 fps */
    c->shutter_type_idx   = 2; /* Electronic */
    c->file_format_idx    = 1; /* Lossless L */
    c->apsc_crop          = 0;
    c->dual_slot_mode_idx = 0; /* Simultaneous */
    c->jpeg_quality_idx   = 0; /* Extra Fine */
    c->metering_idx       = 0; /* Multi */
    c->creative_look_idx  = 1; /* FL */
    c->dro_idx            = 1; /* Auto */
    c->color_space_idx    = 0; /* sRGB */
    c->look_contrast_idx  = 3; /* 0 */
    c->look_sat_idx       = 3; /* 0 */
    c->look_sharp_idx     = 3; /* 0 */
    c->aspect_ratio_idx   = 0; /* 3:2 */
    c->multishot_mode_idx = 0; /* Off */
    c->bracket_shots_idx  = 1; /* 5 Shots */
    c->bracket_step_idx   = 2; /* 1.0 EV */
    c->pixel_shift_idx    = 1; /* 16-Shot 199MP */
    c->comp_nr_frames_idx = 1; /* 8 Frames */
    c->zebras_idx         = 0;
    c->histogram_on       = 1;
    c->level_on           = 1;

    c->af_mode_idx         = 1; /* AF-C */
    c->af_c_priority_idx   = 1; /* Balanced */
    c->af_s_priority_idx   = 0; /* AF */
    c->fulltime_dmf        = 1;
    c->subject_rec_idx     = 0; /* Auto (Real-time Recognition AF+) FIRST! */
    c->eye_priority_idx    = 0; /* Auto */
    c->auto_pool_mask      = 0x7Fu; /* All 7 active */
    c->rec_persistence_idx = 2; /* 3 */
    c->focus_area_idx      = 7; /* Tracking Spot */
    c->focus_frame_col_idx = 0; /* White */
    c->tracking_sens_idx   = 2; /* 3 */
    c->af_trans_speed_idx  = 3; /* 4 */
    c->af_shift_sens_idx   = 2; /* 3 */
    c->peaking_level_idx   = 2; /* Mid */
    c->peaking_color_idx   = 0; /* Red */
    c->focus_map_on        = 0;
    c->mf_assist_on        = 1;
    c->touch_op_idx        = 0; /* Touch Tracking */
    c->breathing_comp      = 1;

    c->video_res_idx      = 2; /* Open Gate 3x3 */
    c->video_fps_idx      = 0; /* 24p */
    c->sq_fps_idx         = 4; /* 120 fps */
    c->proxy_rec          = 0;
    c->video_codec_idx    = 2; /* XAVC S-I */
    c->video_bitdepth_idx = 0; /* 10-bit 4:2:2 */
    c->hdmi_raw_out       = 0;
    c->picture_prof_idx   = 1; /* S-Log3 */
    c->cine_ei_mode_idx   = 0; /* Flexible ISO */
    c->gamma_disp_assist  = 1;
    c->desqueeze_idx      = 0; /* Off */
    c->steadyshot_idx     = 2; /* Active */
    c->framing_stab       = 0;
    c->audio_gain_idx     = 18;
    c->audio_level_l      = 64;
    c->audio_level_r      = 58;
    c->audio_ch_idx       = 0;
    c->wind_filter_idx    = 1; /* Auto */
    c->timecode_mode_idx  = 0; /* Free Run */
    c->tally_lamp         = 1;

    c->brightness_idx       = 2; /* 0 */
    c->theme_idx            = HUI_THEME_SIGNAL;
    c->layout_idx           = HUI_LAYOUT_STANDARD;
    c->saved_manual_iso_idx = 13; /* ISO 800 */
    c->evf_fps_idx       = 1; /* 120 fps */
    c->finder_mon_idx    = 0; /* Auto */
    c->silent_mode       = 1; /* On */
    c->airplane_mode     = 0; /* Off */
    c->grid_lines_idx    = 1; /* Rule of 3rds */
    c->aspect_marker_idx = 0; /* Off */
    c->active_profile    = -1;
    c->hui_trigger_idx   = 0; /* MENU Key */
    c->dial_lock         = 0;
    c->wifi_on           = 0;
    c->usb_mode_idx      = 0; /* PC Remote */
    c->auto_pwr_temp_idx = 1; /* High */
    c->focus_pull_idx    = 0; /* Standby */
    c->osd_alpha_idx     = 0; /* 100% Opaque */
    c->live_hist_valid   = false;
    c->lens_f_min_idx    = 0;
    c->lens_f_max_idx    = K_APERTURE_COUNT - 1;
    c->focus_pos         = 0;
}

void hui_state_init(hui_state_t *st, const hui_camera_backend_t *backend) {
    uint8_t *p = (uint8_t *)st;
    for (size_t i = 0; i < sizeof(*st); ++i) p[i] = 0;

    st->fsm_screen         = HUI_FSM_GRID;
    st->overlay_open       = true;
    st->dirty              = true;
    st->direct_from_l0     = false;
    st->l0_mode            = HUI_L0_FULL;
    st->speed_edit_active  = false;
    st->speed_edit_setting = HUI_SET_SHUTTER;
    st->speed_edit_ticks   = 0;
    st->active_tab         = HUI_TAB_CONTROL;
    st->focused_tile       = 0;
    st->pressed_tile       = -1;
    st->modal              = HUI_MODAL_NONE;
    st->l3_sheet           = HUI_L3_NONE;
    st->dragging_l3_fader  = false;
    st->l3_drag_row        = -1;

    hui_default_camera_state(&st->cam);

    if (backend) {
        st->backend = *backend;
        hui_state_sync_from_backend(st);
    }
}

void hui_state_sync_from_backend(hui_state_t *st) {
    if (st->backend.sync_from_camera) {
        st->backend.sync_from_camera(st->backend.ctx, &st->cam);
        st->dirty = true;
    }
}

bool hui_state_is_dragging(const hui_state_t *st) {
    if (!st) return false;
    return st->dragging_scale || st->dragging_wb_pad || st->dragging_l3_fader;
}

static void clear_all_drags(hui_state_t *st) {
    st->dragging_scale    = false;
    st->dragging_wb_pad   = false;
    st->dragging_l3_fader = false;
    st->l3_drag_row       = -1;
    st->drag_px_accum     = 0;
    st->root_drag_active  = false;
    st->root_drag_slot    = -1;
    st->root_drag_moved   = false;
}

const char *hui_layout_mode_name(hui_layout_mode_t mode) {
    switch (mode) {
    case HUI_LAYOUT_STANDARD:     return "Standard";
    case HUI_LAYOUT_RIGHT_THUMB:  return "Right-Thumb";
    case HUI_LAYOUT_DIRECT_RINGS: return "Direct Rings";
    case HUI_LAYOUT_CINEMA_HOME:  return "Cinema Home";
    default:                      return "Standard";
    }
}

void hui_set_layout_mode(hui_state_t *st, hui_layout_mode_t mode) {
    if (!st) return;
    int m = hui_clampi((int)mode, 0, HUI_LAYOUT_COUNT - 1);
    clear_all_drags(st);
    st->cam.layout_idx = m;
    st->pressed_tile = -1;
    /* Keep focused_tile within valid range for the target layout */
    if (m == HUI_LAYOUT_RIGHT_THUMB) {
        if (st->focused_tile < 0 || st->focused_tile >= 5) st->focused_tile = 0;
    } else if (m == HUI_LAYOUT_DIRECT_RINGS) {
        if (st->focused_tile < 0 || st->focused_tile >= 8) st->focused_tile = 0;
    } else {
        if (st->focused_tile < 0 || st->focused_tile >= 6) st->focused_tile = 0;
    }
    st->dirty = true;
}

static void clear_sheet_fields(hui_state_t *st) {
    st->modal           = HUI_MODAL_NONE;
    st->l3_sheet        = HUI_L3_NONE;
    st->l3_return_modal = HUI_MODAL_NONE;
    st->l3_page         = 0;
    st->wb_tint_view    = false;
    st->direct_from_l0  = false;
    st->pressed_tile    = -1;
    clear_all_drags(st);
}

/*
 * Execute a transition directly from the TLC-verified lookup table in hui_fsm_gen.h.
 * Every screen open/close, unwind, drag clear, and camera-priority override flows here.
 */
bool hui_fsm_apply(hui_state_t *st, hui_fsm_event_t ev) {
    if (!st) return false;
    bool was_open = (st->fsm_screen != HUI_FSM_NONE);
    hui_fsm_screen_t prev_scr = st->fsm_screen;
    hui_fsm_transition_t tr = hui_fsm_step(st->fsm_screen, hui_state_is_dragging(st), ev);

    st->fsm_screen   = (hui_fsm_screen_t)tr.next_screen;
    st->overlay_open = (st->fsm_screen != HUI_FSM_NONE);
    st->direct_from_l0 = false;

    if (st->fsm_screen == HUI_FSM_NONE) {
        clear_sheet_fields(st);
        st->speed_edit_active = false;
        st->speed_edit_ticks  = 0;
    } else if (st->fsm_screen == HUI_FSM_GRID) {
        clear_sheet_fields(st);
        st->speed_edit_active = false;
        st->speed_edit_ticks  = 0;
    } else {
        /* HUI_FSM_SHEET */
        st->speed_edit_active = false;
        st->speed_edit_ticks  = 0;
        if (!tr.next_dragging) {
            clear_all_drags(st);
        }
    }

    if (prev_scr != st->fsm_screen || tr.consume) {
        st->dirty = true;
    }

    if (was_open != st->overlay_open) {
        if (st->overlay_open) {
            hui_state_sync_from_backend(st);
        }
        if (st->backend.on_overlay_toggle) {
            st->backend.on_overlay_toggle(st->backend.ctx, st->overlay_open);
        }
    }
    return tr.consume != 0;
}

void hui_state_set_overlay(hui_state_t *st, bool open) {
    if (!st) return;
    if (st->overlay_open == open && ((st->fsm_screen != HUI_FSM_NONE) == open)) return;
    if (open) {
        hui_fsm_apply(st, HUI_FSM_EV_MENU);
    } else {
        hui_fsm_apply(st, HUI_FSM_EV_EXIT_STOCK);
    }
}

/* ---- Feedback Toast & Zero-Chrome Speed-Edit Timers ---- */

void hui_show_toast(hui_state_t *st, const char *msg) {
    /* On-screen toast popups disabled: settings & HUD show state directly without overlays */
    (void)st;
    (void)msg;
}

void hui_tick_toast(hui_state_t *st) {
    (void)st;
}

void hui_trigger_speed_edit(hui_state_t *st, hui_setting_id_t id) {
    /* TLA+ HUI_UI_FSM: Live View is passive (no interactive L0 Speed-Edit drag plate). */
    (void)st;
    (void)id;
}

void hui_dismiss_speed_edit(hui_state_t *st) {
    if (!st) return;
    st->speed_edit_active = false;
    st->speed_edit_ticks  = 0;
    if (st->fsm_screen != HUI_FSM_SHEET) {
        clear_all_drags(st);
    }
}

void hui_tick_timers(hui_state_t *st) {
    hui_tick_toast(st);
    if (!st) return;
    st->remote_anim_tick++;
    if (st->tap_flash_ticks > 0) {
        st->tap_flash_ticks--;
        st->dirty = true;
    }
    if (st->remote_ack_ticks > 0) {
        st->remote_ack_ticks--;
        st->dirty = true;
    }
    if (st->remote_active && (st->remote_pending_lo != 0 || st->remote_pending_hi != 0)) {
        st->dirty = true;
    }
    if (!st->speed_edit_active || st->speed_edit_ticks <= 0) return;
    st->speed_edit_ticks--;
    if (st->speed_edit_ticks == 0) {
        st->speed_edit_active = false;
        if (st->fsm_screen != HUI_FSM_SHEET) {
            clear_all_drags(st);
        }
        st->dirty = true;
    }
}

/* ---- Dynamic 48-Bin Live Luminance Histogram (Freestanding, Zero libm) ---- */

static float hui_gauss_approx(float x, float mu, float sigma) {
    float z = (x - mu) / sigma;
    float z2 = z * z;
    /* Smooth rational Gaussian approximation 1 / (1 + z^2/2 + z^4/8)^2 */
    float denom = 1.0f + 0.5f * z2 + 0.125f * z2 * z2;
    return 1.0f / (denom * denom);
}

void hui_compute_histogram(const hui_state_t *st, uint8_t bins_out[48],
                           bool *shadow_clip, bool *highlight_clip) {
    if (!bins_out) return;

    /* Real live sensor histogram from appFw.so model_data when available */
    if (st && st->cam.live_hist_valid) {
        for (int i = 0; i < 48; ++i) bins_out[i] = st->cam.live_hist[i];
        if (shadow_clip)    *shadow_clip    = (bins_out[0] > 78);
        if (highlight_clip) *highlight_clip = (bins_out[47] > 78);
        return;
    }

    /* Exposure shift in bins from EV (-5..+5), Shutter, Aperture, and ISO */
    float ev_stops = st ? ((float)(st->cam.ev_idx - 15) / 3.0f) : 0.0f;
    float sh_stops = st ? ((float)(45 - st->cam.shutter_idx) / 9.0f) : 0.0f;
    float ap_stops = st ? ((float)(1 - st->cam.aperture_idx) / 9.0f) : 0.0f;
    float iso_stops = (st && st->cam.iso_idx > 0) ? ((float)(st->cam.iso_idx - 13) / 9.0f) : 0.0f;
    float total_ev = ev_stops + 0.45f * (sh_stops + ap_stops + iso_stops);
    float shift = total_ev * 4.6f; /* ~4.6 bins per EV stop across 48 bins */

    float raw[48];
    float peak = 0.01f;
    for (int i = 0; i < 48; ++i) {
        float x = (float)i;
        /* Bimodal Nordic twilight scene: dark mountain/water shadows + warm horizon sky midtones */
        float v = 0.78f * hui_gauss_approx(x, 12.0f + shift, 5.8f)
                + 0.96f * hui_gauss_approx(x, 24.5f + shift, 6.4f)
                + 0.48f * hui_gauss_approx(x, 35.0f + shift, 4.6f);
        raw[i] = v;
        if (v > peak) peak = v;
    }

    /* Accumulate clipped energy into extreme bins 0 and 47 when pushed past edges */
    if (shift < -4.0f) {
        float extra = (-shift - 4.0f) * 0.18f;
        raw[0] += extra;
        raw[1] += extra * 0.55f;
        if (raw[0] > peak) peak = raw[0];
    }
    if (shift > 4.0f) {
        float extra = (shift - 4.0f) * 0.18f;
        raw[47] += extra;
        raw[46] += extra * 0.55f;
        if (raw[47] > peak) peak = raw[47];
    }

    for (int i = 0; i < 48; ++i) {
        float norm = raw[i] / peak;
        int b = (int)(norm * 238.0f + 0.5f);
        bins_out[i] = (uint8_t)hui_clampi(b, 0, 255);
    }

    if (shadow_clip)    *shadow_clip    = (bins_out[0] > 78);
    if (highlight_clip) *highlight_clip = (bins_out[47] > 78);
}

bool hui_setting_is_l3_fader(hui_setting_id_t id) {
    switch (id) {
    case HUI_SET_REC_PERSISTENCE:
    case HUI_SET_AF_TRANS_SPEED:
    case HUI_SET_AF_SHIFT_SENS:
    case HUI_SET_LOOK_CONTRAST:
    case HUI_SET_LOOK_SAT:
    case HUI_SET_LOOK_SHARP:
    case HUI_SET_FLASH_COMP:
    case HUI_SET_SQ_FPS:
    case HUI_SET_DESQUEEZE:
    case HUI_SET_ASPECT_MARKER:
        return true;
    default:
        return false;
    }
}

/* ---- Layout & Tab Mapping ---- */

hui_setting_id_t hui_tab_tile_setting(hui_tab_t tab, int tile_idx) {
    if ((int)tab < 0 || (int)tab >= HUI_TAB_COUNT) tab = HUI_TAB_CONTROL;
    if (tile_idx < 0 || tile_idx >= 6) tile_idx = 0;
    return k_tab_tiles_still[tab][tile_idx];
}

hui_setting_id_t hui_tab_tile_setting_ex(const hui_state_t *st, hui_tab_t tab, int tile_idx) {
    if (st && tab == HUI_TAB_CONTROL && st->cam.shoot_mode == HUI_MODE_MOVIE) {
        /* MOVIE MODE CONTROL adapts tile 3 to AUDIO dB */
        if (tile_idx == 3) return HUI_SET_AUDIO_GAIN;
    }
    return hui_tab_tile_setting(tab, tile_idx);
}

const char *hui_tab_name(hui_tab_t tab) {
    switch (tab) {
    case HUI_TAB_CONTROL: return "CONTROL";
    case HUI_TAB_CAPTURE: return "CAPTURE";
    case HUI_TAB_FOCUS:   return "FOCUS";
    case HUI_TAB_VIDEO:   return "VIDEO";
    case HUI_TAB_SYSTEM:  return "SYSTEM";
    default:              return "CONTROL";
    }
}

const char *hui_shoot_mode_str(hui_shoot_mode_t m) {
    switch (m) {
    case HUI_MODE_M:     return "M";
    case HUI_MODE_A:     return "A";
    case HUI_MODE_S:     return "S";
    case HUI_MODE_P:     return "P";
    case HUI_MODE_MOVIE: return "MOVIE";
    default:             return "M";
    }
}

const char *hui_setting_title(hui_setting_id_t id) {
    switch (id) {
    case HUI_SET_SHUTTER:         return "SHUTTER";
    case HUI_SET_APERTURE:        return "APERTURE";
    case HUI_SET_ISO:             return "ISO";
    case HUI_SET_EV_COMP:         return "EXPOSURE COMP";
    case HUI_SET_WHITE_BALANCE:   return "WHITE BALANCE";
    case HUI_SET_WB_KELVIN:       return "COLOR TEMP";
    case HUI_SET_AF_MODE:         return "AF MODE";
    case HUI_SET_DRIVE_MODE:      return "DRIVE & SPEED";
    case HUI_SET_SHUTTER_TYPE:    return "SHUTTER & FLASH";
    case HUI_SET_FILE_FORMAT:     return "FILE FORMAT";
    case HUI_SET_METERING:        return "METERING";
    case HUI_SET_CREATIVE_LOOK:   return "COLOR & LOOK";
    case HUI_SET_ASPECT_RATIO:    return "ASPECT RATIO";
    case HUI_SET_SUBJECT_REC:     return "SUBJECT REC";
    case HUI_SET_FOCUS_AREA:      return "FOCUS AREA";
    case HUI_SET_TRACKING_SENS:   return "TRACKING SENS";
    case HUI_SET_PEAKING_LEVEL:   return "MANUAL & PEAKING";
    case HUI_SET_PEAKING_COLOR:   return "PEAKING COLOR";
    case HUI_SET_VIDEO_RES:       return "FORMAT & OG";
    case HUI_SET_VIDEO_FPS:       return "FRAME RATE";
    case HUI_SET_VIDEO_CODEC:     return "CODEC & BITRATE";
    case HUI_SET_PICTURE_PROFILE: return "LOG & LUT";
    case HUI_SET_DESQUEEZE:       return "DE-SQUEEZE";
    case HUI_SET_STEADYSHOT:      return "STABILIZATION";
    case HUI_SET_BRIGHTNESS:      return "DISPLAY & THEME";
    case HUI_SET_FINDER_MONITOR:  return "FINDER / MON";
    case HUI_SET_SILENT_MODE:     return "SILENT MODE";
    case HUI_SET_AIRPLANE_MODE:   return "AIRPLANE MODE";
    case HUI_SET_GRID_LINES:      return "GRID LINES";
    case HUI_SET_STORAGE_INFO:    return "STORAGE & SLOTS";
    case HUI_SET_MULTISHOT_MODE:  return "MULTI-SHOT";
    case HUI_SET_TOUCH_OP:        return "TOUCH & OPTICS";
    case HUI_SET_AUDIO_GAIN:      return "AUDIO LEVEL";
    case HUI_SET_PROFILES_MR:     return "PROFILES (MR)";
    case HUI_SET_CONTROLS_DIALS:  return "CONTROLS & DIALS";
    case HUI_SET_CONNECTIVITY:    return "POWER & WIRELESS";
    case HUI_SET_CAMERA_SAFETY:   return "CAMERA & SAFETY";
    case HUI_SET_ISO_MIN:         return "ISO MIN";
    case HUI_SET_ISO_MAX:         return "ISO MAX";
    case HUI_SET_AUTO_ISO_MIN_SS: return "AUTO MIN SS";
    case HUI_SET_AWB_PRIORITY:    return "AWB PRIORITY";
    case HUI_SET_PRECAPTURE_ON:   return "PRE-CAPTURE";
    case HUI_SET_PRECAPTURE_BUF:  return "PRE-CAP BUFFER";
    case HUI_SET_C5_SPEED_BOOST:  return "C5 SPEED BOOST";
    case HUI_SET_APSC_CROP:       return "APS-C S35 CROP";
    case HUI_SET_DUAL_SLOT_MODE:  return "DUAL-SLOT MODE";
    case HUI_SET_JPEG_QUALITY:    return "JPEG QUALITY";
    case HUI_SET_DRO:             return "DYNAMIC RANGE";
    case HUI_SET_COLOR_SPACE:     return "COLOR SPACE";
    case HUI_SET_LOOK_CONTRAST:   return "CONTRAST";
    case HUI_SET_LOOK_SAT:        return "SATURATION";
    case HUI_SET_LOOK_SHARP:      return "SHARPNESS";
    case HUI_SET_SETTING_EFFECT:  return "SETTING EFFECT";
    case HUI_SET_ANTI_FLICKER:    return "ANTI-FLICKER";
    case HUI_SET_VAR_SHUTTER:     return "HI-FREQ VAR. SS";
    case HUI_SET_FLASH_MODE:      return "FLASH MODE";
    case HUI_SET_FLASH_COMP:      return "FLASH COMP";
    case HUI_SET_BRACKET_SHOTS:   return "BRACKET SHOTS";
    case HUI_SET_BRACKET_STEP:    return "BRACKET STEP";
    case HUI_SET_PIXEL_SHIFT_MODE:return "PIXEL SHIFT";
    case HUI_SET_COMP_NR_FRAMES:  return "COMP. RAW NR";
    case HUI_SET_ZEBRAS:          return "ZEBRAS";
    case HUI_SET_HISTOGRAM:       return "HISTOGRAM";
    case HUI_SET_LEVEL:           return "HORIZON LEVEL";
    case HUI_SET_AF_C_PRIORITY:   return "AF-C PRIORITY";
    case HUI_SET_AF_S_PRIORITY:   return "AF-S PRIORITY";
    case HUI_SET_FULLTIME_DMF:    return "FULL-TIME DMF";
    case HUI_SET_EYE_PRIORITY:    return "EYE PRIORITY";
    case HUI_SET_REC_PERSISTENCE: return "REC PERSISTENCE";
    case HUI_SET_FOCUS_FRAME_COL: return "AF FRAME COLOR";
    case HUI_SET_AF_TRANS_SPEED:  return "AF TRANS. SPEED";
    case HUI_SET_AF_SHIFT_SENS:   return "AF SHIFT SENS";
    case HUI_SET_FOCUS_MAP:       return "FOCUS MAP";
    case HUI_SET_MF_ASSIST:       return "MF MAGNIFY";
    case HUI_SET_BREATHING_COMP:  return "BREATHING COMP";
    case HUI_SET_SQ_FPS:          return "S&Q FRAME RATE";
    case HUI_SET_PROXY_REC:       return "PROXY RECORDING";
    case HUI_SET_VIDEO_BITDEPTH:  return "COLOR SAMPLING";
    case HUI_SET_HDMI_RAW:        return "HDMI 16-BIT RAW";
    case HUI_SET_CINE_EI_MODE:    return "LOG EXPOSURE";
    case HUI_SET_GAMMA_ASSIST:    return "GAMMA ASSIST";
    case HUI_SET_FRAMING_STAB:    return "FRAMING STAB.";
    case HUI_SET_AUDIO_CH:        return "MI SHOE AUDIO";
    case HUI_SET_WIND_FILTER:     return "WIND FILTER";
    case HUI_SET_TIMECODE_MODE:   return "TIMECODE MODE";
    case HUI_SET_TALLY_LAMP:      return "TALLY LAMP";
    case HUI_SET_THEME:           return "UI STYLE";
    case HUI_SET_EVF_FPS:         return "EVF REFRESH";
    case HUI_SET_ASPECT_MARKER:   return "ASPECT MARKER";
    case HUI_SET_HUI_TRIGGER:     return "VOIDSONY TRIGGER KEY";
    case HUI_SET_DIAL_LOCK:       return "DIAL LOCK";
    case HUI_SET_WIFI_ON:         return "WI-FI RADIO";
    case HUI_SET_LINK_REMOTE:     return "VOIDSONY LINK";
    case HUI_SET_USB_MODE:        return "USB CONNECTION";
    case HUI_SET_AUTO_PWR_TEMP:   return "POWER OFF TEMP";
    case HUI_SET_FOCUS_PULL:      return "CINE FOCUS PULL";
    case HUI_SET_OSD_ALPHA:       return "LIVE-VIEW OVERLAY";
    default:                      return "";
    }
}

const char *hui_setting_short_hint(hui_setting_id_t id) {
    switch (id) {
    case HUI_SET_SHUTTER:       return "SECONDS · 1/3 EV STEP";
    case HUI_SET_APERTURE:      return "F-STOP · 1/3 EV STEP";
    case HUI_SET_ISO:           return "DUAL GAIN BASE 100 / 500 (S-LOG3 800 / 2500)";
    case HUI_SET_EV_COMP:       return "EXPOSURE COMPENSATION · ±5.0 EV";
    case HUI_SET_WHITE_BALANCE: return "KELVIN SCALE · 2D A–B / G–M TINT · PRESETS";
    case HUI_SET_WB_KELVIN:     return "2500K – 9900K · 100K STEP";
    case HUI_SET_TRACKING_SENS: return "1 LOCKED ON  –  5 RESPONSIVE";
    case HUI_SET_AUDIO_GAIN:    return "RECORDING GAIN (0–31) · LIVE L/R METER";
    case HUI_SET_BRIGHTNESS:    return "MONITOR LUMINANCE · THEME · FINDER";
    default:                    return "SELECT OPTION";
    }
}

bool hui_setting_is_scale(hui_setting_id_t id) {
    switch (id) {
    case HUI_SET_SHUTTER:
    case HUI_SET_APERTURE:
    case HUI_SET_ISO:
    case HUI_SET_EV_COMP:
    case HUI_SET_WHITE_BALANCE:
    case HUI_SET_WB_KELVIN:
    case HUI_SET_TRACKING_SENS:
    case HUI_SET_AUDIO_GAIN:
    case HUI_SET_BRIGHTNESS:
        return true;
    default:
        return false;
    }
}

bool hui_setting_is_toggle(hui_setting_id_t id) {
    switch (id) {
    case HUI_SET_SILENT_MODE:
    case HUI_SET_AIRPLANE_MODE:
    case HUI_SET_SETTING_EFFECT:
    case HUI_SET_ANTI_FLICKER:
    case HUI_SET_VAR_SHUTTER:
    case HUI_SET_PRECAPTURE_ON:
    case HUI_SET_APSC_CROP:
    case HUI_SET_HISTOGRAM:
    case HUI_SET_LEVEL:
    case HUI_SET_FULLTIME_DMF:
    case HUI_SET_FOCUS_MAP:
    case HUI_SET_MF_ASSIST:
    case HUI_SET_BREATHING_COMP:
    case HUI_SET_PROXY_REC:
    case HUI_SET_HDMI_RAW:
    case HUI_SET_GAMMA_ASSIST:
    case HUI_SET_FRAMING_STAB:
    case HUI_SET_TALLY_LAMP:
    case HUI_SET_DIAL_LOCK:
    case HUI_SET_WIFI_ON:
    case HUI_SET_LINK_REMOTE:
        return true;
    default:
        return false;
    }
}

/* Map an L2 setting to its L3 Pro Drill-In Sheet (if any) */
hui_l3_sheet_t hui_setting_l3_sheet(hui_setting_id_t id) {
    switch (id) {
    case HUI_SET_SHUTTER:
    case HUI_SET_SHUTTER_TYPE:    return HUI_L3_SHUTTER_SYNC;
    case HUI_SET_FILE_FORMAT:     return HUI_L3_FILE_ROUTING;
    case HUI_SET_CREATIVE_LOOK:   return HUI_L3_COLOR_FINE;
    case HUI_SET_MULTISHOT_MODE:  return HUI_L3_MULTISHOT_PARAMS;
    case HUI_SET_AF_MODE:         return HUI_L3_AF_PRIORITY;
    case HUI_SET_SUBJECT_REC:     return HUI_L3_AUTO_SUBJECT_POOL;
    case HUI_SET_TRACKING_SENS:   return HUI_L3_VIDEO_AF_RESP;
    case HUI_SET_PEAKING_LEVEL:   return HUI_L3_MF_ASSISTS;
    case HUI_SET_VIDEO_RES:       return HUI_L3_VIDEO_OPEN_GATE;
    case HUI_SET_VIDEO_FPS:       return HUI_L3_VIDEO_SQ;
    case HUI_SET_VIDEO_CODEC:     return HUI_L3_VIDEO_OPEN_GATE;
    case HUI_SET_PICTURE_PROFILE:
    case HUI_SET_STEADYSHOT:      return HUI_L3_VIDEO_LOG_OPTICS;
    case HUI_SET_AUDIO_GAIN:      return HUI_L3_VIDEO_AUDIO;
    case HUI_SET_BRIGHTNESS:      return HUI_L3_DISPLAY_PRO;
    case HUI_SET_CONTROLS_DIALS:  return HUI_L3_CONTROLS_HW;
    case HUI_SET_CONNECTIVITY:    return HUI_L3_CONNECTIVITY_PWR;
    case HUI_SET_CAMERA_SAFETY:   return HUI_L3_CAMERA_SAFETY;
    default:                      return HUI_L3_NONE;
    }
}

int hui_setting_count(hui_setting_id_t id) {
    switch (id) {
    case HUI_SET_SHUTTER:          return K_SHUTTER_COUNT;
    case HUI_SET_APERTURE:         return K_APERTURE_COUNT;
    case HUI_SET_ISO:              return K_ISO_COUNT;
    case HUI_SET_EV_COMP:          return K_EV_COUNT;
    case HUI_SET_WHITE_BALANCE:    return K_WB_MODE_COUNT;
    case HUI_SET_WB_KELVIN:        return K_WB_KELVIN_COUNT;
    case HUI_SET_AF_MODE:          return K_AF_MODE_COUNT;
    case HUI_SET_DRIVE_MODE:       return K_DRIVE_COUNT;
    case HUI_SET_SHUTTER_TYPE:     return K_SHUTTER_TYPE_COUNT;
    case HUI_SET_FILE_FORMAT:      return K_FILE_FORMAT_COUNT;
    case HUI_SET_METERING:         return K_METERING_COUNT;
    case HUI_SET_CREATIVE_LOOK:    return K_CREATIVE_LOOK_COUNT;
    case HUI_SET_ASPECT_RATIO:     return K_ASPECT_RATIO_COUNT;
    case HUI_SET_SUBJECT_REC:      return K_SUBJECT_REC_COUNT;
    case HUI_SET_FOCUS_AREA:       return K_FOCUS_AREA_COUNT;
    case HUI_SET_TRACKING_SENS:    return K_TRACKING_SENS_COUNT;
    case HUI_SET_PEAKING_LEVEL:    return K_PEAKING_LEVEL_COUNT;
    case HUI_SET_PEAKING_COLOR:    return K_PEAKING_COLOR_COUNT;
    case HUI_SET_VIDEO_RES:        return K_VIDEO_RES_COUNT;
    case HUI_SET_VIDEO_FPS:        return K_VIDEO_FPS_COUNT;
    case HUI_SET_VIDEO_CODEC:      return K_VIDEO_CODEC_COUNT;
    case HUI_SET_PICTURE_PROFILE:  return K_PICTURE_PROF_COUNT;
    case HUI_SET_DESQUEEZE:        return K_DESQUEEZE_COUNT;
    case HUI_SET_STEADYSHOT:       return K_STEADYSHOT_COUNT;
    case HUI_SET_BRIGHTNESS:       return K_BRIGHTNESS_COUNT;
    case HUI_SET_FINDER_MONITOR:   return K_FINDER_MON_COUNT;
    case HUI_SET_GRID_LINES:       return K_GRID_LINES_COUNT;
    case HUI_SET_MULTISHOT_MODE:   return K_MULTISHOT_COUNT;
    case HUI_SET_TOUCH_OP:         return K_TOUCH_OP_COUNT;
    case HUI_SET_AUDIO_GAIN:       return 32; /* 0..31 */
    case HUI_SET_ISO_MIN:          return 5;
    case HUI_SET_ISO_MAX:          return 7;
    case HUI_SET_AUTO_ISO_MIN_SS:  return 8;
    case HUI_SET_AWB_PRIORITY:     return 3;
    case HUI_SET_PRECAPTURE_BUF:   return 5;
    case HUI_SET_C5_SPEED_BOOST:   return 4;
    case HUI_SET_DUAL_SLOT_MODE:   return 3;
    case HUI_SET_JPEG_QUALITY:     return 3;
    case HUI_SET_DRO:              return 4;
    case HUI_SET_COLOR_SPACE:      return 2;
    case HUI_SET_LOOK_CONTRAST:
    case HUI_SET_LOOK_SAT:
    case HUI_SET_LOOK_SHARP:       return 7;
    case HUI_SET_FLASH_MODE:       return 4;
    case HUI_SET_FLASH_COMP:       return 13;
    case HUI_SET_BRACKET_SHOTS:    return 4;
    case HUI_SET_BRACKET_STEP:     return 4;
    case HUI_SET_PIXEL_SHIFT_MODE: return 2;
    case HUI_SET_COMP_NR_FRAMES:   return 4;
    case HUI_SET_ZEBRAS:           return 4;
    case HUI_SET_AF_C_PRIORITY:
    case HUI_SET_AF_S_PRIORITY:    return 3;
    case HUI_SET_EYE_PRIORITY:     return 3;
    case HUI_SET_REC_PERSISTENCE:  return 5;
    case HUI_SET_FOCUS_FRAME_COL:  return 2;
    case HUI_SET_AF_TRANS_SPEED:   return 7;
    case HUI_SET_AF_SHIFT_SENS:    return 5;
    case HUI_SET_SQ_FPS:           return 6;
    case HUI_SET_VIDEO_BITDEPTH:   return 3;
    case HUI_SET_CINE_EI_MODE:     return 3;
    case HUI_SET_AUDIO_CH:         return 2;
    case HUI_SET_WIND_FILTER:      return 3;
    case HUI_SET_TIMECODE_MODE:    return 2;
    case HUI_SET_THEME:            return HUI_THEME_COUNT;
    case HUI_SET_EVF_FPS:          return 3;
    case HUI_SET_ASPECT_MARKER:    return 5;
    case HUI_SET_HUI_TRIGGER:      return 3;
    case HUI_SET_USB_MODE:         return 4;
    case HUI_SET_AUTO_PWR_TEMP:    return 2;
    case HUI_SET_FOCUS_PULL:       return 5;
    case HUI_SET_OSD_ALPHA:        return 3;
    default:
        return hui_setting_is_toggle(id) ? 2 : 0;
    }
}

static int *hui_setting_ptr(hui_camera_state_t *c, hui_setting_id_t id) {
    switch (id) {
    case HUI_SET_SHUTTER:          return &c->shutter_idx;
    case HUI_SET_APERTURE:         return &c->aperture_idx;
    case HUI_SET_ISO:              return &c->iso_idx;
    case HUI_SET_EV_COMP:          return &c->ev_idx;
    case HUI_SET_WHITE_BALANCE:    return &c->wb_mode_idx;
    case HUI_SET_WB_KELVIN:        return &c->wb_kelvin_idx;
    case HUI_SET_AF_MODE:          return &c->af_mode_idx;
    case HUI_SET_DRIVE_MODE:       return &c->drive_mode_idx;
    case HUI_SET_SHUTTER_TYPE:     return &c->shutter_type_idx;
    case HUI_SET_FILE_FORMAT:      return &c->file_format_idx;
    case HUI_SET_METERING:         return &c->metering_idx;
    case HUI_SET_CREATIVE_LOOK:    return &c->creative_look_idx;
    case HUI_SET_ASPECT_RATIO:     return &c->aspect_ratio_idx;
    case HUI_SET_SUBJECT_REC:      return &c->subject_rec_idx;
    case HUI_SET_FOCUS_AREA:       return &c->focus_area_idx;
    case HUI_SET_TRACKING_SENS:    return &c->tracking_sens_idx;
    case HUI_SET_PEAKING_LEVEL:    return &c->peaking_level_idx;
    case HUI_SET_PEAKING_COLOR:    return &c->peaking_color_idx;
    case HUI_SET_VIDEO_RES:        return &c->video_res_idx;
    case HUI_SET_VIDEO_FPS:        return &c->video_fps_idx;
    case HUI_SET_VIDEO_CODEC:      return &c->video_codec_idx;
    case HUI_SET_PICTURE_PROFILE:  return &c->picture_prof_idx;
    case HUI_SET_DESQUEEZE:        return &c->desqueeze_idx;
    case HUI_SET_STEADYSHOT:       return &c->steadyshot_idx;
    case HUI_SET_BRIGHTNESS:       return &c->brightness_idx;
    case HUI_SET_FINDER_MONITOR:   return &c->finder_mon_idx;
    case HUI_SET_SILENT_MODE:      return &c->silent_mode;
    case HUI_SET_AIRPLANE_MODE:    return &c->airplane_mode;
    case HUI_SET_GRID_LINES:       return &c->grid_lines_idx;
    case HUI_SET_SETTING_EFFECT:   return &c->setting_effect;
    case HUI_SET_ANTI_FLICKER:     return &c->anti_flicker;
    case HUI_SET_VAR_SHUTTER:      return &c->var_shutter;
    case HUI_SET_FLASH_MODE:       return &c->flash_mode_idx;
    case HUI_SET_FLASH_COMP:       return &c->flash_comp_idx;
    case HUI_SET_ISO_MIN:          return &c->iso_min_idx;
    case HUI_SET_ISO_MAX:          return &c->iso_max_idx;
    case HUI_SET_AUTO_ISO_MIN_SS:  return &c->auto_iso_min_ss_idx;
    case HUI_SET_AWB_PRIORITY:     return &c->awb_priority_idx;
    case HUI_SET_PRECAPTURE_ON:    return &c->precapture_on;
    case HUI_SET_PRECAPTURE_BUF:   return &c->precapture_buf_idx;
    case HUI_SET_C5_SPEED_BOOST:   return &c->c5_speed_boost_idx;
    case HUI_SET_APSC_CROP:        return &c->apsc_crop;
    case HUI_SET_DUAL_SLOT_MODE:   return &c->dual_slot_mode_idx;
    case HUI_SET_JPEG_QUALITY:     return &c->jpeg_quality_idx;
    case HUI_SET_DRO:              return &c->dro_idx;
    case HUI_SET_COLOR_SPACE:      return &c->color_space_idx;
    case HUI_SET_LOOK_CONTRAST:    return &c->look_contrast_idx;
    case HUI_SET_LOOK_SAT:         return &c->look_sat_idx;
    case HUI_SET_LOOK_SHARP:       return &c->look_sharp_idx;
    case HUI_SET_MULTISHOT_MODE:   return &c->multishot_mode_idx;
    case HUI_SET_BRACKET_SHOTS:    return &c->bracket_shots_idx;
    case HUI_SET_BRACKET_STEP:     return &c->bracket_step_idx;
    case HUI_SET_PIXEL_SHIFT_MODE: return &c->pixel_shift_idx;
    case HUI_SET_COMP_NR_FRAMES:   return &c->comp_nr_frames_idx;
    case HUI_SET_ZEBRAS:           return &c->zebras_idx;
    case HUI_SET_HISTOGRAM:        return &c->histogram_on;
    case HUI_SET_LEVEL:            return &c->level_on;
    case HUI_SET_AF_C_PRIORITY:    return &c->af_c_priority_idx;
    case HUI_SET_AF_S_PRIORITY:    return &c->af_s_priority_idx;
    case HUI_SET_FULLTIME_DMF:     return &c->fulltime_dmf;
    case HUI_SET_EYE_PRIORITY:     return &c->eye_priority_idx;
    case HUI_SET_REC_PERSISTENCE:  return &c->rec_persistence_idx;
    case HUI_SET_FOCUS_FRAME_COL:  return &c->focus_frame_col_idx;
    case HUI_SET_AF_TRANS_SPEED:   return &c->af_trans_speed_idx;
    case HUI_SET_AF_SHIFT_SENS:    return &c->af_shift_sens_idx;
    case HUI_SET_FOCUS_MAP:        return &c->focus_map_on;
    case HUI_SET_MF_ASSIST:        return &c->mf_assist_on;
    case HUI_SET_TOUCH_OP:         return &c->touch_op_idx;
    case HUI_SET_BREATHING_COMP:   return &c->breathing_comp;
    case HUI_SET_SQ_FPS:           return &c->sq_fps_idx;
    case HUI_SET_PROXY_REC:        return &c->proxy_rec;
    case HUI_SET_VIDEO_BITDEPTH:   return &c->video_bitdepth_idx;
    case HUI_SET_HDMI_RAW:         return &c->hdmi_raw_out;
    case HUI_SET_CINE_EI_MODE:     return &c->cine_ei_mode_idx;
    case HUI_SET_GAMMA_ASSIST:     return &c->gamma_disp_assist;
    case HUI_SET_FRAMING_STAB:     return &c->framing_stab;
    case HUI_SET_AUDIO_GAIN:       return &c->audio_gain_idx;
    case HUI_SET_AUDIO_CH:         return &c->audio_ch_idx;
    case HUI_SET_WIND_FILTER:      return &c->wind_filter_idx;
    case HUI_SET_TIMECODE_MODE:    return &c->timecode_mode_idx;
    case HUI_SET_TALLY_LAMP:       return &c->tally_lamp;
    case HUI_SET_THEME:            return &c->theme_idx;
    case HUI_SET_EVF_FPS:          return &c->evf_fps_idx;
    case HUI_SET_ASPECT_MARKER:    return &c->aspect_marker_idx;
    case HUI_SET_HUI_TRIGGER:      return &c->hui_trigger_idx;
    case HUI_SET_DIAL_LOCK:        return &c->dial_lock;
    case HUI_SET_WIFI_ON:          return &c->wifi_on;
    case HUI_SET_LINK_REMOTE:      return &c->link_remote_on;
    case HUI_SET_USB_MODE:         return &c->usb_mode_idx;
    case HUI_SET_AUTO_PWR_TEMP:    return &c->auto_pwr_temp_idx;
    case HUI_SET_FOCUS_PULL:       return &c->focus_pull_idx;
    case HUI_SET_OSD_ALPHA:        return &c->osd_alpha_idx;
    default:                       return NULL;
    }
}

int hui_setting_get(const hui_state_t *st, hui_setting_id_t id) {
    int *p = hui_setting_ptr((hui_camera_state_t *)&st->cam, id);
    return p ? *p : 0;
}

bool hui_setting_set_silent(hui_state_t *st, hui_setting_id_t id, int value) {
    if (!st || id == HUI_SET_STORAGE_INFO) return false;
    int cnt = hui_setting_count(id);
    if (cnt <= 0) return false;
    int clamped = hui_clampi(value, 0, cnt - 1);
    int *p = hui_setting_ptr(&st->cam, id);
    if (!p || *p == clamped) return false;
    *p = clamped;
    if (id == HUI_SET_WB_KELVIN && st->cam.wb_mode_idx != 6) {
        st->cam.wb_mode_idx = 6;
    }
    st->dirty = true;
    return true;
}

bool hui_setting_is_pending(const hui_state_t *st, hui_setting_id_t id) {
    if (!st || !st->remote_active) return false;
    int idx = (int)id;
    bool hit = false;
    if (idx >= 0 && idx < 64) {
        hit = ((st->remote_pending_lo >> (unsigned)idx) & 1ULL) != 0;
    } else if (idx >= 64 && idx < 128) {
        hit = ((st->remote_pending_hi >> (unsigned)(idx - 64)) & 1ULL) != 0;
    }
    if (!hit && id == HUI_SET_WHITE_BALANCE) {
        int kb = (int)HUI_SET_WB_KELVIN;
        if (kb >= 0 && kb < 64) hit = ((st->remote_pending_lo >> (unsigned)kb) & 1ULL) != 0;
    }
    return hit;
}

bool hui_setting_set(hui_state_t *st, hui_setting_id_t id, int value) {
    if (id == HUI_SET_STORAGE_INFO) return false; /* Strictly read-only */
    int cnt = hui_setting_count(id);
    if (cnt <= 0) return false;

    int clamped = hui_clampi(value, 0, cnt - 1);
    if (id == HUI_SET_APERTURE &&
        st->cam.lens_f_min_idx >= 0 &&
        st->cam.lens_f_max_idx < cnt &&
        st->cam.lens_f_min_idx <= st->cam.lens_f_max_idx) {
        clamped = hui_clampi(clamped, st->cam.lens_f_min_idx, st->cam.lens_f_max_idx);
    }
    int *p = hui_setting_ptr(&st->cam, id);
    if (!p) return false;
    if (*p == clamped) return false;

    if (st->backend.apply_setting) {
        if (!st->backend.apply_setting(st->backend.ctx, id, clamped)) {
            return false;
        }
    }
    *p = clamped;
    /* Adjusting Kelvin automatically switches WB mode to Kelvin */
    if (id == HUI_SET_WB_KELVIN && st->cam.wb_mode_idx != 6) {
        st->cam.wb_mode_idx = 6;
        if (st->backend.apply_setting) {
            st->backend.apply_setting(st->backend.ctx, HUI_SET_WHITE_BALANCE, 6);
        }
    }
    st->dirty = true;
    return true;
}

bool hui_setting_step(hui_state_t *st, hui_setting_id_t id, int delta) {
    if (id == HUI_SET_STORAGE_INFO || delta == 0) return false;
    if (id == HUI_SET_WHITE_BALANCE && st->cam.wb_mode_idx == 6) {
        return hui_setting_set(st, HUI_SET_WB_KELVIN, st->cam.wb_kelvin_idx + delta);
    }
    int cur = hui_setting_get(st, id);
    return hui_setting_set(st, id, cur + delta);
}

bool hui_setting_cycle(hui_state_t *st, hui_setting_id_t id) {
    int cnt = hui_setting_count(id);
    if (cnt <= 1) return false;
    int cur = hui_setting_get(st, id);
    return hui_setting_set(st, id, (cur + 1) % cnt);
}

/* ---- Auto-Subject Pool & WB 2D Tint Shift ---- */

void hui_toggle_auto_pool_bit(hui_state_t *st, int bit) {
    if (!st || bit < 0 || bit > 6) return;
    uint8_t next = (uint8_t)(st->cam.auto_pool_mask ^ (1u << bit));
    /* Keep at least 1 subject active in Auto pool */
    if (next == 0) {
        hui_show_toast(st, "At least one subject required in Auto Pool");
        return;
    }
    st->cam.auto_pool_mask = next;
    st->dirty = true;
}

int hui_auto_pool_active_count(const hui_state_t *st) {
    if (!st) return 0;
    int cnt = 0;
    for (int i = 0; i < 7; ++i) {
        if (st->cam.auto_pool_mask & (1u << i)) cnt++;
    }
    return cnt;
}

void hui_set_wb_shift(hui_state_t *st, int ab, int gm) {
    if (!st) return;
    int nab = hui_clampi(ab, -14, 14);
    int ngm = hui_clampi(gm, -14, 14);
    if (st->cam.wb_shift_ab != nab || st->cam.wb_shift_gm != ngm) {
        st->cam.wb_shift_ab = nab;
        st->cam.wb_shift_gm = ngm;
        if (st->backend.apply_setting) {
            st->backend.apply_setting(st->backend.ctx, HUI_SET_WHITE_BALANCE, st->cam.wb_mode_idx);
        }
        st->dirty = true;
    }
}

static void fmt_half_axis(int val, char pos_c, char neg_c, char *out, int cap) {
    if (val == 0) {
        out[0] = pos_c; out[1] = '0'; out[2] = '\0';
        return;
    }
    char sign_c = val > 0 ? pos_c : neg_c;
    int av = val > 0 ? val : -val;
    int whole = av / 2;
    int half = av % 2;
    char num[8];
    hui_int_to_str(whole, num, (int)sizeof(num));
    out[0] = sign_c;
    out[1] = '\0';
    hui_str_cat(out, cap, num);
    if (half) hui_str_cat(out, cap, ".5");
}

void hui_format_wb_shift(const hui_state_t *st, char *out, int cap) {
    char a[12], g[12];
    fmt_half_axis(st->cam.wb_shift_ab, 'A', 'B', a, (int)sizeof(a));
    fmt_half_axis(st->cam.wb_shift_gm, 'G', 'M', g, (int)sizeof(g));
    hui_str_copy(out, cap, a);
    hui_str_cat(out, cap, " ");
    hui_str_cat(out, cap, g);
}

/* ---- Dual-Gain ISO Helpers (Sony Alpha Native Dual Conversion Gain) ---- */

void hui_iso_dual_gain_indices(const hui_state_t *st, int *lo_idx, int *hi_idx) {
    /* Sony a1 II / a1 native dual-gain ISO points:
     *   Stills RAW / Standard / S-Cinetone / HLG: 100 (idx 4) & 500 (idx 11)
     *   Movie S-Log3:                             800 (idx 13) & 2500 (idx 18) */
    int lo = 4;
    int hi = 11;
    if (st && st->cam.shoot_mode == HUI_MODE_MOVIE && st->cam.picture_prof_idx == 1) {
        lo = 13;
        hi = 18;
    }
    if (lo_idx) *lo_idx = lo;
    if (hi_idx) *hi_idx = hi;
}

bool hui_iso_is_between_dual_gain(const hui_state_t *st, int idx) {
    int lo = 4, hi = 11;
    hui_iso_dual_gain_indices(st, &lo, &hi);
    return (idx > lo && idx < hi);
}

bool hui_iso_step_dual_gain(hui_state_t *st, int dir) {
    if (!st || dir == 0) return false;
    int lo = 4, hi = 11;
    hui_iso_dual_gain_indices(st, &lo, &hi);

    /* Anchor stops: AUTO -> LO BASE -> HI BASE -> full stops above HI (+3 indices each) */
    int stops[16];
    int n = 0;
    stops[n++] = 0;
    stops[n++] = lo;
    stops[n++] = hi;
    for (int s = hi + 3; s < K_ISO_COUNT && n < 15; s += 3) {
        stops[n++] = s;
    }
    if (stops[n - 1] != K_ISO_COUNT - 1 && n < 16) {
        stops[n++] = K_ISO_COUNT - 1;
    }

    int cur = st->cam.iso_idx;
    int target = cur;
    if (dir > 0) {
        for (int i = 0; i < n; ++i) {
            if (stops[i] > cur) { target = stops[i]; break; }
        }
    } else {
        for (int i = n - 1; i >= 0; --i) {
            if (stops[i] < cur) { target = stops[i]; break; }
        }
    }
    if (target == cur) return false;
    return hui_setting_set(st, HUI_SET_ISO, target);
}

/* ---- Calm Conflict Detection & 1-Tap Safe Resolution ---- */

bool hui_option_conflict(const hui_state_t *st, hui_setting_id_t id, int opt_idx,
                         char *reason_out, int reason_cap) {
    if (!st) return false;

    /* SHUTTER TYPE: Mechanical locked when 30 fps or Pre-Capture is active */
    if (id == HUI_SET_SHUTTER_TYPE && opt_idx == 1) {
        if (st->cam.precapture_on) {
            if (reason_out) hui_str_copy(reason_out, reason_cap, "Locked by Pre-Cap");
            return true;
        }
        if (st->cam.drive_mode_idx >= 2) {
            if (reason_out) hui_str_copy(reason_out, reason_cap, "Needs Electronic");
            return true;
        }
    }

    /* VIDEO FORMAT: 8K paused when Open Gate active or FPS > 30p or S35 Crop */
    if (id == HUI_SET_VIDEO_RES) {
        if (opt_idx == 0 && st->cam.video_res_idx == 2) {
            if (reason_out) hui_str_copy(reason_out, reason_cap, "Tap to Exit OG 3×3");
            return true;
        }
        if (opt_idx == 0 && st->cam.video_fps_idx >= 3) {
            if (reason_out) hui_str_copy(reason_out, reason_cap, "Max 30p in 8K");
            return true;
        }
        if (opt_idx == 0 && st->cam.apsc_crop) {
            if (reason_out) hui_str_copy(reason_out, reason_cap, "Needs Full Frame");
            return true;
        }
        if (opt_idx == 2 && st->cam.video_fps_idx >= 3) {
            if (reason_out) hui_str_copy(reason_out, reason_cap, "Max 30p Open Gate");
            return true;
        }
    }

    /* VIDEO FPS: 60p / 120p locked when Open Gate 3x3 or 8K is active */
    if (id == HUI_SET_VIDEO_FPS && (opt_idx == 3 || opt_idx == 4)) {
        if (st->cam.video_res_idx == 2) {
            if (reason_out) hui_str_copy(reason_out, reason_cap, "Locked by Open Gate");
            return true;
        }
        if (st->cam.video_res_idx == 0) {
            if (reason_out) hui_str_copy(reason_out, reason_cap, "Locked by 8K Mode");
            return true;
        }
    }

    return false;
}

bool hui_resolve_option_conflict(hui_state_t *st, hui_setting_id_t id, int opt_idx) {
    char why[32];
    if (!hui_option_conflict(st, id, opt_idx, why, (int)sizeof(why))) {
        return hui_setting_set(st, id, opt_idx);
    }

    if (id == HUI_SET_SHUTTER_TYPE && opt_idx == 1) {
        hui_setting_set(st, HUI_SET_PRECAPTURE_ON, 0);
        if (st->cam.drive_mode_idx >= 2) hui_setting_set(st, HUI_SET_DRIVE_MODE, 1);
        hui_setting_set(st, HUI_SET_SHUTTER_TYPE, 1);
        hui_show_toast(st, "Switched to 10fps & Off Pre-Cap for Mechanical");
        return true;
    }
    if (id == HUI_SET_VIDEO_RES && opt_idx == 0) {
        if (st->cam.video_fps_idx >= 3) hui_setting_set(st, HUI_SET_VIDEO_FPS, 2); /* 30p */
        if (st->cam.apsc_crop) hui_setting_set(st, HUI_SET_APSC_CROP, 0);
        hui_setting_set(st, HUI_SET_VIDEO_RES, 0);
        hui_show_toast(st, "Switched to 8K 16:9 (exited Open Gate 3×3)");
        return true;
    }
    if (id == HUI_SET_VIDEO_RES && opt_idx == 2) {
        if (st->cam.video_fps_idx >= 3) hui_setting_set(st, HUI_SET_VIDEO_FPS, 0); /* 24p */
        hui_setting_set(st, HUI_SET_VIDEO_RES, 2);
        hui_show_toast(st, "Switched to 24p for Open Gate 3×3");
        return true;
    }
    if (id == HUI_SET_VIDEO_FPS && (opt_idx == 3 || opt_idx == 4)) {
        hui_setting_set(st, HUI_SET_VIDEO_RES, 1); /* 4K */
        hui_setting_set(st, HUI_SET_VIDEO_FPS, opt_idx);
        hui_show_toast(st, "Switched to 4K to enable High Frame Rate");
        return true;
    }
    return false;
}

/* ---- Formatting ---- */

void hui_setting_format_index(hui_setting_id_t id, int idx, char *out, int cap) {
    int cnt = hui_setting_count(id);
    if (cnt <= 0) {
        hui_str_copy(out, cap, "--");
        return;
    }
    idx = hui_clampi(idx, 0, cnt - 1);

    switch (id) {
    case HUI_SET_SHUTTER:          hui_str_copy(out, cap, k_shutter_vals[idx]); break;
    case HUI_SET_APERTURE:         hui_str_copy(out, cap, k_aperture_vals[idx]); break;
    case HUI_SET_ISO:              hui_str_copy(out, cap, k_iso_vals[idx]); break;
    case HUI_SET_EV_COMP:          hui_str_copy(out, cap, k_ev_vals[idx]); break;
    case HUI_SET_WHITE_BALANCE:    hui_str_copy(out, cap, k_wb_modes[idx].title); break;
    case HUI_SET_WB_KELVIN: {
        char num[16];
        hui_int_to_str(2500 + idx * 100, num, (int)sizeof(num));
        hui_str_copy(out, cap, num);
        hui_str_cat(out, cap, "K");
        break;
    }
    case HUI_SET_AF_MODE:          hui_str_copy(out, cap, k_af_modes[idx].title); break;
    case HUI_SET_DRIVE_MODE:       hui_str_copy(out, cap, k_drive_modes[idx].title); break;
    case HUI_SET_SHUTTER_TYPE:     hui_str_copy(out, cap, k_shutter_types[idx].title); break;
    case HUI_SET_FILE_FORMAT:      hui_str_copy(out, cap, k_file_formats[idx].title); break;
    case HUI_SET_METERING:         hui_str_copy(out, cap, k_metering[idx].title); break;
    case HUI_SET_CREATIVE_LOOK:    hui_str_copy(out, cap, k_creative_look[idx].title); break;
    case HUI_SET_ASPECT_RATIO:     hui_str_copy(out, cap, k_aspect_ratio[idx].title); break;
    case HUI_SET_SUBJECT_REC:      hui_str_copy(out, cap, k_subject_rec[idx].title); break;
    case HUI_SET_FOCUS_AREA:       hui_str_copy(out, cap, k_focus_area[idx].title); break;
    case HUI_SET_TRACKING_SENS:    hui_str_copy(out, cap, k_tracking_sens[idx]); break;
    case HUI_SET_PEAKING_LEVEL:    hui_str_copy(out, cap, k_peaking_level[idx].title); break;
    case HUI_SET_PEAKING_COLOR:    hui_str_copy(out, cap, k_peaking_color[idx].title); break;
    case HUI_SET_VIDEO_RES:        hui_str_copy(out, cap, k_video_res[idx].title); break;
    case HUI_SET_VIDEO_FPS:        hui_str_copy(out, cap, k_video_fps[idx].title); break;
    case HUI_SET_VIDEO_CODEC:      hui_str_copy(out, cap, k_video_codec[idx].title); break;
    case HUI_SET_PICTURE_PROFILE:  hui_str_copy(out, cap, k_picture_prof[idx].title); break;
    case HUI_SET_DESQUEEZE:        hui_str_copy(out, cap, k_desqueeze[idx].title); break;
    case HUI_SET_STEADYSHOT:       hui_str_copy(out, cap, k_steadyshot[idx].title); break;
    case HUI_SET_BRIGHTNESS:       hui_str_copy(out, cap, k_brightness_vals[idx]); break;
    case HUI_SET_FINDER_MONITOR:   hui_str_copy(out, cap, k_finder_mon[idx].title); break;
    case HUI_SET_GRID_LINES:       hui_str_copy(out, cap, k_grid_lines[idx].title); break;
    case HUI_SET_MULTISHOT_MODE:   hui_str_copy(out, cap, k_multishot_modes[idx].title); break;
    case HUI_SET_TOUCH_OP:         hui_str_copy(out, cap, k_touch_ops[idx].title); break;
    case HUI_SET_AUDIO_GAIN: {
        int db = (idx - 24) * 2; /* -48 dB .. +14 dB */
        char n[12];
        hui_int_to_str(db, n, (int)sizeof(n));
        if (db > 0) {
            hui_str_copy(out, cap, "+");
            hui_str_cat(out, cap, n);
        } else {
            hui_str_copy(out, cap, n);
        }
        hui_str_cat(out, cap, " dB");
        break;
    }
    case HUI_SET_ISO_MIN:          hui_str_copy(out, cap, k_iso_min_vals[idx]); break;
    case HUI_SET_ISO_MAX:          hui_str_copy(out, cap, k_iso_max_vals[idx]); break;
    case HUI_SET_AUTO_ISO_MIN_SS:  hui_str_copy(out, cap, k_auto_min_ss[idx]); break;
    case HUI_SET_AWB_PRIORITY:     hui_str_copy(out, cap, k_awb_prio[idx]); break;
    case HUI_SET_PRECAPTURE_BUF:   hui_str_copy(out, cap, k_precap_buf[idx]); break;
    case HUI_SET_C5_SPEED_BOOST:   hui_str_copy(out, cap, k_c5_boost[idx]); break;
    case HUI_SET_DUAL_SLOT_MODE:   hui_str_copy(out, cap, k_dual_slot[idx]); break;
    case HUI_SET_JPEG_QUALITY:     hui_str_copy(out, cap, k_jpeg_qual[idx]); break;
    case HUI_SET_DRO:              hui_str_copy(out, cap, k_dro_vals[idx]); break;
    case HUI_SET_COLOR_SPACE:      hui_str_copy(out, cap, k_color_space[idx]); break;
    case HUI_SET_LOOK_CONTRAST:
    case HUI_SET_LOOK_SAT:
    case HUI_SET_LOOK_SHARP:       hui_str_copy(out, cap, k_fine_steps[idx]); break;
    case HUI_SET_FLASH_MODE:       hui_str_copy(out, cap, k_flash_modes[idx]); break;
    case HUI_SET_FLASH_COMP:       hui_str_copy(out, cap, k_flash_comp[idx]); break;
    case HUI_SET_BRACKET_SHOTS:    hui_str_copy(out, cap, k_brk_shots[idx]); break;
    case HUI_SET_BRACKET_STEP:     hui_str_copy(out, cap, k_brk_step[idx]); break;
    case HUI_SET_PIXEL_SHIFT_MODE: hui_str_copy(out, cap, k_pxshift[idx]); break;
    case HUI_SET_COMP_NR_FRAMES:   hui_str_copy(out, cap, k_comp_nr[idx]); break;
    case HUI_SET_ZEBRAS:           hui_str_copy(out, cap, k_zebras[idx]); break;
    case HUI_SET_AF_C_PRIORITY:
    case HUI_SET_AF_S_PRIORITY:    hui_str_copy(out, cap, k_af_prio[idx]); break;
    case HUI_SET_EYE_PRIORITY:     hui_str_copy(out, cap, k_eye_prio[idx]); break;
    case HUI_SET_REC_PERSISTENCE:  hui_str_copy(out, cap, k_tracking_sens[idx]); break;
    case HUI_SET_FOCUS_FRAME_COL:  hui_str_copy(out, cap, k_frame_col[idx]); break;
    case HUI_SET_AF_TRANS_SPEED:   hui_str_copy(out, cap, k_trans_spd[idx]); break;
    case HUI_SET_AF_SHIFT_SENS:    hui_str_copy(out, cap, k_tracking_sens[idx]); break;
    case HUI_SET_SQ_FPS:           hui_str_copy(out, cap, k_sq_fps[idx]); break;
    case HUI_SET_VIDEO_BITDEPTH:   hui_str_copy(out, cap, k_bitdepth[idx]); break;
    case HUI_SET_CINE_EI_MODE:     hui_str_copy(out, cap, k_cine_ei[idx]); break;
    case HUI_SET_AUDIO_CH:         hui_str_copy(out, cap, k_audio_ch[idx]); break;
    case HUI_SET_WIND_FILTER:      hui_str_copy(out, cap, k_wind_filt[idx]); break;
    case HUI_SET_TIMECODE_MODE:    hui_str_copy(out, cap, k_tc_mode[idx]); break;
    case HUI_SET_THEME:            hui_str_copy(out, cap, k_theme_names[idx]); break;
    case HUI_SET_EVF_FPS:          hui_str_copy(out, cap, k_evf_fps[idx]); break;
    case HUI_SET_ASPECT_MARKER:    hui_str_copy(out, cap, k_asp_markers[idx]); break;
    case HUI_SET_HUI_TRIGGER:      hui_str_copy(out, cap, k_hui_trig[idx]); break;
    case HUI_SET_USB_MODE:         hui_str_copy(out, cap, k_usb_modes[idx]); break;
    case HUI_SET_AUTO_PWR_TEMP:    hui_str_copy(out, cap, k_pwr_temp[idx]); break;
    case HUI_SET_FOCUS_PULL:       hui_str_copy(out, cap, k_focus_pull[idx]); break;
    case HUI_SET_OSD_ALPHA:        hui_str_copy(out, cap, k_osd_alpha[idx]); break;
    default:
        if (hui_setting_is_toggle(id)) {
            hui_str_copy(out, cap, idx ? "On" : "Off");
        } else {
            hui_str_copy(out, cap, "--");
        }
        break;
    }
}

void hui_setting_format_value(const hui_state_t *st, hui_setting_id_t id, char *out, int cap) {
    if (id == HUI_SET_WHITE_BALANCE) {
        if (st->cam.wb_mode_idx == 6) {
            hui_setting_format_index(HUI_SET_WB_KELVIN, st->cam.wb_kelvin_idx, out, cap);
        } else {
            hui_setting_format_index(HUI_SET_WHITE_BALANCE, st->cam.wb_mode_idx, out, cap);
        }
        return;
    }
    if (id == HUI_SET_EV_COMP) {
        hui_setting_format_index(HUI_SET_EV_COMP, st->cam.ev_idx, out, cap);
        hui_str_cat(out, cap, " EV");
        return;
    }
    if (id == HUI_SET_STORAGE_INFO) {
        char n1[12];
        hui_int_to_str(st->cam.slot[0].rem_stills, n1, (int)sizeof(n1));
        hui_str_copy(out, cap, n1);
        hui_str_cat(out, cap, " RAW");
        return;
    }
    if (id == HUI_SET_PROFILES_MR) {
        if (st->cam.active_profile >= 0 && st->cam.active_profile < HUI_PROFILE_COUNT) {
            hui_str_copy(out, cap, k_profiles[st->cam.active_profile].code);
            hui_str_cat(out, cap, " Active");
        } else {
            hui_str_copy(out, cap, "MR1–MR4");
        }
        return;
    }
    if (id == HUI_SET_CONTROLS_DIALS) {
        hui_str_copy(out, cap, "C5: ");
        hui_str_cat(out, cap, k_c5_boost[hui_clampi(st->cam.c5_speed_boost_idx, 0, 3)]);
        return;
    }
    if (id == HUI_SET_CONNECTIVITY) {
        hui_str_copy(out, cap, st->cam.airplane_mode ? "Airplane" : (st->cam.wifi_on ? "Wi-Fi On" : "Ready"));
        return;
    }
    if (id == HUI_SET_CAMERA_SAFETY) {
        hui_str_copy(out, cap, "Ver. 4.00");
        return;
    }
    if (id == HUI_SET_BRIGHTNESS) {
        hui_setting_format_index(HUI_SET_BRIGHTNESS, st->cam.brightness_idx, out, cap);
        return;
    }
    hui_setting_format_index(id, hui_setting_get(st, id), out, cap);
}

void hui_setting_format_sublabel(const hui_state_t *st, hui_setting_id_t id, char *out, int cap) {
    switch (id) {
    case HUI_SET_SHUTTER:
        if (st->cam.shoot_mode == HUI_MODE_MOVIE) {
            hui_str_copy(out, cap, (st->cam.shutter_idx == 32 && st->cam.video_fps_idx == 0)
                                   ? "180° SHUTTER RULE · 24p" : "MOVIE SHUTTER · 180° GUIDE");
        } else {
            hui_str_copy(out, cap, st->cam.shutter_type_idx == 2 ? "SEC · ELECTRONIC" :
                                   st->cam.shutter_type_idx == 1 ? "SEC · MECHANICAL" : "SEC · AUTO");
        }
        break;
    case HUI_SET_APERTURE:
        hui_str_copy(out, cap, st->cam.lens_name);
        break;
    case HUI_SET_ISO: {
        int lo = 4, hi = 11;
        hui_iso_dual_gain_indices(st, &lo, &hi);
        bool slog3 = (st->cam.shoot_mode == HUI_MODE_MOVIE && st->cam.picture_prof_idx == 1);
        if (st->cam.iso_idx == lo) {
            hui_str_copy(out, cap, slog3
                                   ? "DUAL GAIN LO · S-LOG3 BASE"
                                   : "DUAL GAIN LO · NATIVE BASE");
        } else if (st->cam.iso_idx == hi) {
            hui_str_copy(out, cap, slog3
                                   ? "DUAL GAIN HI · S-LOG3 BASE"
                                   : "DUAL GAIN HI · NATIVE BASE");
        } else if (st->cam.iso_idx == 0) {
            hui_str_copy(out, cap, "AUTO ");
            hui_str_cat(out, cap, k_iso_min_vals[hui_clampi(st->cam.iso_min_idx, 0, 4)]);
            hui_str_cat(out, cap, "–");
            hui_str_cat(out, cap, k_iso_max_vals[hui_clampi(st->cam.iso_max_idx, 0, 6)]);
            hui_str_cat(out, cap, " · ");
            hui_str_cat(out, cap, k_auto_min_ss[hui_clampi(st->cam.auto_iso_min_ss_idx, 0, 7)]);
        } else if (hui_iso_is_between_dual_gain(st, st->cam.iso_idx)) {
            hui_str_copy(out, cap, "BETWEEN GAIN · SECONDARY");
        } else {
            hui_str_copy(out, cap, "MANUAL · MIN SS ");
            hui_str_cat(out, cap, k_auto_min_ss[hui_clampi(st->cam.auto_iso_min_ss_idx, 0, 7)]);
        }
        break;
    }
    case HUI_SET_EV_COMP:
        hui_str_copy(out, cap, "±5.0 EV · ");
        hui_str_cat(out, cap, k_metering[hui_clampi(st->cam.metering_idx, 0, K_METERING_COUNT - 1)].title);
        break;
    case HUI_SET_WHITE_BALANCE: {
        char shift[20];
        hui_format_wb_shift(st, shift, (int)sizeof(shift));
        if (st->cam.wb_mode_idx == 6) {
            hui_str_copy(out, cap, "KELVIN · ");
            hui_str_cat(out, cap, shift);
        } else {
            hui_str_copy(out, cap, k_wb_modes[hui_clampi(st->cam.wb_mode_idx, 0, K_WB_MODE_COUNT - 1)].title);
            hui_str_cat(out, cap, " · ");
            hui_str_cat(out, cap, shift);
        }
        break;
    }
    case HUI_SET_AF_MODE: {
        int sub = hui_clampi(st->cam.subject_rec_idx, 0, K_SUBJECT_REC_COUNT - 1);
        if (st->cam.shoot_mode == HUI_MODE_MOVIE && st->cam.focus_map_on) {
            hui_str_copy(out, cap, "FOCUS MAP ON · ");
            hui_str_cat(out, cap, k_subject_rec[sub].title);
        } else if (sub == 0) {
            hui_str_copy(out, cap, "AUTO+ AF · ");
            hui_str_cat(out, cap, k_eye_prio[hui_clampi(st->cam.eye_priority_idx, 0, 2)]);
        } else if (sub == 8) {
            hui_str_copy(out, cap, k_focus_area[hui_clampi(st->cam.focus_area_idx, 0, K_FOCUS_AREA_COUNT - 1)].title);
        } else {
            hui_str_copy(out, cap, "TRACKING · ");
            hui_str_cat(out, cap, k_subject_rec[sub].title);
        }
        break;
    }
    case HUI_SET_DRIVE_MODE:
        if (st->cam.precapture_on) {
            hui_str_copy(out, cap, "PRE-CAP ");
            hui_str_cat(out, cap, k_precap_buf[hui_clampi(st->cam.precapture_buf_idx, 0, 4)]);
            hui_str_cat(out, cap, " · C5 ");
            hui_str_cat(out, cap, k_c5_boost[hui_clampi(st->cam.c5_speed_boost_idx, 0, 3)]);
        } else {
            hui_str_copy(out, cap, "C5 BOOST: ");
            hui_str_cat(out, cap, k_c5_boost[hui_clampi(st->cam.c5_speed_boost_idx, 0, 3)]);
        }
        break;
    case HUI_SET_SHUTTER_TYPE:
        if (st->cam.precapture_on || st->cam.drive_mode_idx >= 2) {
            hui_str_copy(out, cap, st->cam.silent_mode ? "SILENT · ELEC REQ." : "ELEC REQ. (30fps/PRE)");
        } else {
            hui_str_copy(out, cap, st->cam.silent_mode ? "SILENT ON · 1/400 SYNC" : "AUDIO ON · 1/400 SYNC");
        }
        break;
    case HUI_SET_FILE_FORMAT:
        hui_str_copy(out, cap, st->cam.apsc_crop ? "S35 CROP (21MP) · " : "FULL FRAME · ");
        hui_str_cat(out, cap, k_aspect_ratio[hui_clampi(st->cam.aspect_ratio_idx, 0, K_ASPECT_RATIO_COUNT - 1)].title);
        break;
    case HUI_SET_CREATIVE_LOOK:
        hui_str_copy(out, cap, k_creative_look[hui_clampi(st->cam.creative_look_idx, 0, K_CREATIVE_LOOK_COUNT - 1)].desc);
        break;
    case HUI_SET_MULTISHOT_MODE:
        hui_str_copy(out, cap, k_multishot_modes[hui_clampi(st->cam.multishot_mode_idx, 0, K_MULTISHOT_COUNT - 1)].desc);
        break;
    case HUI_SET_METERING:
        hui_str_copy(out, cap, "ZEBRAS ");
        hui_str_cat(out, cap, k_zebras[hui_clampi(st->cam.zebras_idx, 0, 3)]);
        hui_str_cat(out, cap, st->cam.histogram_on ? " · HIST ON" : " · HIST OFF");
        break;
    case HUI_SET_SUBJECT_REC:
        if (st->cam.subject_rec_idx == 0) {
            char n[8];
            hui_int_to_str(hui_auto_pool_active_count(st), n, (int)sizeof(n));
            hui_str_copy(out, cap, "AUTO+ POOL ");
            hui_str_cat(out, cap, n);
            hui_str_cat(out, cap, "/7 · EYE ");
            hui_str_cat(out, cap, k_eye_prio[hui_clampi(st->cam.eye_priority_idx, 0, 2)]);
        } else {
            hui_str_copy(out, cap, k_subject_rec[hui_clampi(st->cam.subject_rec_idx, 0, K_SUBJECT_REC_COUNT - 1)].desc);
        }
        break;
    case HUI_SET_FOCUS_AREA:
        hui_str_copy(out, cap, k_focus_area[hui_clampi(st->cam.focus_area_idx, 0, K_FOCUS_AREA_COUNT - 1)].desc);
        break;
    case HUI_SET_TRACKING_SENS:
        hui_str_copy(out, cap, st->cam.tracking_sens_idx <= 1 ? "LOCKED ON" :
                               st->cam.tracking_sens_idx == 2 ? "BALANCED" : "RESPONSIVE");
        break;
    case HUI_SET_PEAKING_LEVEL:
        hui_str_copy(out, cap, k_peaking_color[hui_clampi(st->cam.peaking_color_idx, 0, 3)].title);
        hui_str_cat(out, cap, st->cam.focus_map_on ? " · FOCUS MAP ON" : " · FOCUS MAP OFF");
        break;
    case HUI_SET_TOUCH_OP:
        hui_str_copy(out, cap, st->cam.breathing_comp ? "BREATHING COMP ON" : "BREATHING COMP OFF");
        break;
    case HUI_SET_VIDEO_RES:
        hui_str_copy(out, cap, k_video_res[hui_clampi(st->cam.video_res_idx, 0, K_VIDEO_RES_COUNT - 1)].desc);
        break;
    case HUI_SET_VIDEO_FPS:
        if (st->cam.video_res_idx == 2) {
            hui_str_copy(out, cap, "MAX 30p IN OPEN GATE");
        } else {
            hui_str_copy(out, cap, k_video_fps[hui_clampi(st->cam.video_fps_idx, 0, K_VIDEO_FPS_COUNT - 1)].desc);
        }
        break;
    case HUI_SET_VIDEO_CODEC:
        hui_str_copy(out, cap, k_bitdepth[hui_clampi(st->cam.video_bitdepth_idx, 0, 2)]);
        break;
    case HUI_SET_PICTURE_PROFILE:
        hui_str_copy(out, cap, k_picture_prof[hui_clampi(st->cam.picture_prof_idx, 0, K_PICTURE_PROF_COUNT - 1)].desc);
        break;
    case HUI_SET_STEADYSHOT:
        hui_str_copy(out, cap, st->cam.desqueeze_idx ? "DE-SQUEEZE ACTIVE" :
                               k_steadyshot[hui_clampi(st->cam.steadyshot_idx, 0, K_STEADYSHOT_COUNT - 1)].desc);
        break;
    case HUI_SET_AUDIO_GAIN:
        hui_str_copy(out, cap, k_audio_ch[hui_clampi(st->cam.audio_ch_idx, 0, 1)]);
        hui_str_cat(out, cap, " · WIND ");
        hui_str_cat(out, cap, k_wind_filt[hui_clampi(st->cam.wind_filter_idx, 0, 2)]);
        break;
    case HUI_SET_BRIGHTNESS:
        hui_str_copy(out, cap, k_theme_names[hui_clampi(st->cam.theme_idx, 0, HUI_THEME_COUNT - 1)]);
        hui_str_cat(out, cap, " · EVF ");
        hui_str_cat(out, cap, k_evf_fps[hui_clampi(st->cam.evf_fps_idx, 0, 2)]);
        break;
    case HUI_SET_STORAGE_INFO:
        hui_str_copy(out, cap, k_dual_slot[hui_clampi(st->cam.dual_slot_mode_idx, 0, 2)]);
        hui_str_cat(out, cap, " · RO SAFE");
        break;
    case HUI_SET_PROFILES_MR:
        if (st->cam.active_profile >= 0 && st->cam.active_profile < HUI_PROFILE_COUNT) {
            hui_str_copy(out, cap, k_profiles[st->cam.active_profile].name);
        } else {
            hui_str_copy(out, cap, "1-TAP MEMORY RECALL");
        }
        break;
    case HUI_SET_CONTROLS_DIALS:
        hui_str_copy(out, cap, st->cam.dial_lock ? "DIALS LOCKED · HUI " : "TRIGGER: ");
        hui_str_cat(out, cap, k_hui_trig[hui_clampi(st->cam.hui_trigger_idx, 0, 2)]);
        break;
    case HUI_SET_CONNECTIVITY:
        hui_str_copy(out, cap, "AUTO PWR TEMP: ");
        hui_str_cat(out, cap, k_pwr_temp[hui_clampi(st->cam.auto_pwr_temp_idx, 0, 1)]);
        break;
    case HUI_SET_CAMERA_SAFETY:
        hui_str_copy(out, cap, "RAM-ONLY · ZERO FLASH WRITES");
        break;
    default:
        hui_str_copy(out, cap, "");
        break;
    }
}

void hui_format_dial_legend(const hui_state_t *st, char *out, int cap) {
    if (!st) return;
    if (st->modal == HUI_MODAL_PICKER_SCALE) {
        hui_str_copy(out, cap, "FRONT DIAL: FINE STEP  ·  REAR DIAL: FULL STOP  ·  CENTER: DONE  ·  MENU: LIVE VIEW");
    } else if (st->modal == HUI_MODAL_PICKER_OPTIONS) {
        hui_str_copy(out, cap, "FRONT / REAR DIAL: SELECT  ·  CENTER: CONFIRM  ·  TRASH: BACK  ·  MENU: LIVE VIEW");
    } else if (st->modal == HUI_MODAL_L3_SHEET) {
        hui_str_copy(out, cap, "D-PAD: NAVIGATE  ·  CENTER / FRONT DIAL: ADJUST  ·  TRASH: PARENT  ·  MENU: LIVE VIEW");
    } else if (st->modal == HUI_MODAL_PROFILES) {
        hui_str_copy(out, cap, "D-PAD / TAP: RECALL PROFILE (MR1–MR4)  ·  TRASH: CLOSE  ·  MENU: LIVE VIEW");
    } else if (st->modal == HUI_MODAL_FIND) {
        hui_str_copy(out, cap, "REAR DIAL: CATEGORY  ·  D-PAD / TAP: JUMP DIRECT  ·  TRASH: BACK  ·  MENU: LIVE VIEW");
    } else if (st->modal == HUI_MODAL_STORAGE_RO) {
        hui_str_copy(out, cap, "READ-ONLY TELEMETRY  ·  TAP ROUTING TO CYCLE  ·  TRASH / DONE: BACK");
    } else {
        hui_setting_id_t id = hui_tab_tile_setting_ex(st, st->active_tab,
                                                      hui_clampi(st->focused_tile, 0, 5));
        hui_str_copy(out, cap, "FRONT: ");
        if (st->focused_tile == 6 && st->active_tab == HUI_TAB_SYSTEM) {
            hui_str_cat(out, cap, "EXIT TO STOCK");
        } else {
            hui_str_cat(out, cap, hui_setting_title(id));
        }
        hui_str_cat(out, cap, "  ·  REAR: TAB  ·  CENTER: PICKER  ·  MENU: LIVE VIEW");
    }
}

/* ---- Options, Presets, Inline Sub-Controls ---- */

static int copy_opts(const hui_option_item_t *src, int n, hui_option_item_t *dst, int max_items) {
    int c = n < max_items ? n : max_items;
    for (int i = 0; i < c; ++i) dst[i] = src[i];
    return c;
}

int hui_setting_get_options(hui_setting_id_t id, hui_option_item_t *out_items, int max_items) {
    switch (id) {
    case HUI_SET_WHITE_BALANCE:   return copy_opts(k_wb_modes, K_WB_MODE_COUNT, out_items, max_items);
    case HUI_SET_AF_MODE:         return copy_opts(k_af_modes, K_AF_MODE_COUNT, out_items, max_items);
    case HUI_SET_DRIVE_MODE:      return copy_opts(k_drive_modes, K_DRIVE_COUNT, out_items, max_items);
    case HUI_SET_SHUTTER_TYPE:    return copy_opts(k_shutter_types, K_SHUTTER_TYPE_COUNT, out_items, max_items);
    case HUI_SET_FILE_FORMAT:     return copy_opts(k_file_formats, K_FILE_FORMAT_COUNT, out_items, max_items);
    case HUI_SET_METERING:        return copy_opts(k_metering, K_METERING_COUNT, out_items, max_items);
    case HUI_SET_CREATIVE_LOOK:   return copy_opts(k_creative_look, K_CREATIVE_LOOK_COUNT, out_items, max_items);
    case HUI_SET_ASPECT_RATIO:    return copy_opts(k_aspect_ratio, K_ASPECT_RATIO_COUNT, out_items, max_items);
    case HUI_SET_SUBJECT_REC:     return copy_opts(k_subject_rec, K_SUBJECT_REC_COUNT, out_items, max_items);
    case HUI_SET_FOCUS_AREA:      return copy_opts(k_focus_area, K_FOCUS_AREA_COUNT, out_items, max_items);
    case HUI_SET_PEAKING_LEVEL:   return copy_opts(k_peaking_level, K_PEAKING_LEVEL_COUNT, out_items, max_items);
    case HUI_SET_PEAKING_COLOR:   return copy_opts(k_peaking_color, K_PEAKING_COLOR_COUNT, out_items, max_items);
    case HUI_SET_VIDEO_RES:       return copy_opts(k_video_res, K_VIDEO_RES_COUNT, out_items, max_items);
    case HUI_SET_VIDEO_FPS:       return copy_opts(k_video_fps, K_VIDEO_FPS_COUNT, out_items, max_items);
    case HUI_SET_VIDEO_CODEC:     return copy_opts(k_video_codec, K_VIDEO_CODEC_COUNT, out_items, max_items);
    case HUI_SET_PICTURE_PROFILE: return copy_opts(k_picture_prof, K_PICTURE_PROF_COUNT, out_items, max_items);
    case HUI_SET_DESQUEEZE:       return copy_opts(k_desqueeze, K_DESQUEEZE_COUNT, out_items, max_items);
    case HUI_SET_STEADYSHOT:      return copy_opts(k_steadyshot, K_STEADYSHOT_COUNT, out_items, max_items);
    case HUI_SET_FINDER_MONITOR:  return copy_opts(k_finder_mon, K_FINDER_MON_COUNT, out_items, max_items);
    case HUI_SET_GRID_LINES:      return copy_opts(k_grid_lines, K_GRID_LINES_COUNT, out_items, max_items);
    case HUI_SET_MULTISHOT_MODE:  return copy_opts(k_multishot_modes, K_MULTISHOT_COUNT, out_items, max_items);
    case HUI_SET_TOUCH_OP:        return copy_opts(k_touch_ops, K_TOUCH_OP_COUNT, out_items, max_items);
    case HUI_SET_THEME:           return copy_opts(k_theme_options, HUI_THEME_COUNT, out_items, max_items);
    default:                      return 0;
    }
}

int hui_setting_get_presets(hui_setting_id_t id, hui_preset_item_t *out, int max_presets) {
    /* 4 spacious presets per primary exposure scale (each 148x74px = 15.6x7.0mm!).
     * Fine 1/3-stop nudges belong to Front/Rear Dials + Scale Ruler drag/tap. */
    static const hui_preset_item_t p_shutter[] = {
        {"1/4000", 51}, {"1/1000", 45}, {"1/250", 39}, {"1/50", 32}
    };
    static const hui_preset_item_t p_aperture[] = {
        {"f/1.4", 1}, {"f/2.8", 7}, {"f/5.6", 13}, {"f/8.0", 16}
    };
    static const hui_preset_item_t p_iso[] = {
        {"AUTO", 0}, {"100", 4}, {"500", 11}, {"6400", 22}
    };
    static const hui_preset_item_t p_ev[] = {
        {"-2.0", 9}, {"-1.0", 12}, {"±0.0", 15}, {"+1.0", 18}
    };
    static const hui_preset_item_t p_kelvin[] = {
        {"3200K", 7}, {"4300K", 18}, {"5600K", 31}, {"7500K", 50}
    };
    static const hui_preset_item_t p_track[] = {
        {"1", 0}, {"2", 1}, {"3", 2}, {"4", 3}, {"5", 4}
    };
    static const hui_preset_item_t p_bright[] = {
        {"-2", 0}, {"-1", 1}, {"0", 2}, {"+1", 3}, {"+2", 4}
    };
    static const hui_preset_item_t p_audio[] = {
        {"-24 dB", 12}, {"-12 dB", 18}, {"-6 dB", 21}, {"0 dB", 24}
    };

    const hui_preset_item_t *src = NULL;
    int n = 0;
    switch (id) {
    case HUI_SET_SHUTTER:       src = p_shutter;  n = 4; break;
    case HUI_SET_APERTURE:      src = p_aperture; n = 4; break;
    case HUI_SET_ISO:           src = p_iso;      n = 4; break;
    case HUI_SET_EV_COMP:       src = p_ev;       n = 4; break;
    case HUI_SET_WB_KELVIN:
    case HUI_SET_WHITE_BALANCE: src = p_kelvin;   n = 4; break;
    case HUI_SET_TRACKING_SENS: src = p_track;    n = 5; break;
    case HUI_SET_BRIGHTNESS:    src = p_bright;   n = 5; break;
    case HUI_SET_AUDIO_GAIN:    src = p_audio;    n = 4; break;
    default: return 0;
    }
    if (n > max_presets) n = max_presets;
    for (int i = 0; i < n; ++i) out[i] = src[i];
    return n;
}

int hui_setting_get_presets_for_state(const hui_state_t *st, hui_setting_id_t id,
                                      hui_preset_item_t *out, int max_presets) {
    if (id == HUI_SET_ISO && st && st->cam.shoot_mode == HUI_MODE_MOVIE && st->cam.picture_prof_idx == 1) {
        static const hui_preset_item_t p_iso_slog3[] = {
            {"AUTO", 0}, {"800", 13}, {"2500", 18}, {"12800", 25}
        };
        int c = 4 < max_presets ? 4 : max_presets;
        for (int i = 0; i < c; ++i) out[i] = p_iso_slog3[i];
        return c;
    }
    return hui_setting_get_presets(id, out, max_presets);
}

int hui_setting_get_inline_ctrls(hui_setting_id_t id, hui_inline_ctrl_t *out, int max_ctrls) {
    int n = 0;
    #define ADD_INLINE(lbl, sid) do { \
        if (n < max_ctrls) { out[n].label = (lbl); out[n].setting_id = (sid); n++; } \
    } while (0)

    switch (id) {
    case HUI_SET_ISO:
        ADD_INLINE("ISO MIN", HUI_SET_ISO_MIN);
        ADD_INLINE("ISO MAX", HUI_SET_ISO_MAX);
        ADD_INLINE("AUTO MIN SS", HUI_SET_AUTO_ISO_MIN_SS);
        break;
    case HUI_SET_APERTURE:
        ADD_INLINE("SETTING EFFECT", HUI_SET_SETTING_EFFECT);
        break;
    case HUI_SET_EV_COMP:
        ADD_INLINE("METERING", HUI_SET_METERING);
        ADD_INLINE("ZEBRAS", HUI_SET_ZEBRAS);
        ADD_INLINE("HISTOGRAM", HUI_SET_HISTOGRAM);
        break;
    case HUI_SET_DRIVE_MODE:
        ADD_INLINE("PRE-CAPTURE", HUI_SET_PRECAPTURE_ON);
        ADD_INLINE("PRE-CAP BUFFER", HUI_SET_PRECAPTURE_BUF);
        ADD_INLINE("C5 SPEED BOOST", HUI_SET_C5_SPEED_BOOST);
        break;
    case HUI_SET_SHUTTER_TYPE:
        ADD_INLINE("SILENT MODE", HUI_SET_SILENT_MODE);
        ADD_INLINE("ANTI-FLICKER", HUI_SET_ANTI_FLICKER);
        ADD_INLINE("FLASH MODE", HUI_SET_FLASH_MODE);
        break;
    case HUI_SET_FILE_FORMAT:
        ADD_INLINE("APS-C S35 CROP", HUI_SET_APSC_CROP);
        ADD_INLINE("ASPECT RATIO", HUI_SET_ASPECT_RATIO);
        ADD_INLINE("SLOT ROUTING", HUI_SET_DUAL_SLOT_MODE);
        break;
    case HUI_SET_METERING:
        ADD_INLINE("ZEBRAS", HUI_SET_ZEBRAS);
        ADD_INLINE("HISTOGRAM", HUI_SET_HISTOGRAM);
        ADD_INLINE("HORIZON LEVEL", HUI_SET_LEVEL);
        break;
    case HUI_SET_SUBJECT_REC:
        ADD_INLINE("EYE PRIORITY", HUI_SET_EYE_PRIORITY);
        ADD_INLINE("PERSISTENCE", HUI_SET_REC_PERSISTENCE);
        break;
    case HUI_SET_PEAKING_LEVEL:
        ADD_INLINE("PEAKING COLOR", HUI_SET_PEAKING_COLOR);
        ADD_INLINE("FOCUS MAP", HUI_SET_FOCUS_MAP);
        ADD_INLINE("MF MAGNIFY", HUI_SET_MF_ASSIST);
        break;
    case HUI_SET_TOUCH_OP:
        ADD_INLINE("BREATHING COMP", HUI_SET_BREATHING_COMP);
        break;
    case HUI_SET_VIDEO_RES:
        ADD_INLINE("S35 MOVIE CROP", HUI_SET_APSC_CROP);
        ADD_INLINE("PROXY REC", HUI_SET_PROXY_REC);
        break;
    case HUI_SET_AUDIO_GAIN:
        ADD_INLINE("MI SHOE AUDIO", HUI_SET_AUDIO_CH);
        ADD_INLINE("WIND FILTER", HUI_SET_WIND_FILTER);
        ADD_INLINE("TALLY LAMP", HUI_SET_TALLY_LAMP);
        break;
    case HUI_SET_BRIGHTNESS:
        ADD_INLINE("UI STYLE", HUI_SET_THEME);
        ADD_INLINE("OVERLAY ALPHA", HUI_SET_OSD_ALPHA);
        ADD_INLINE("FINDER / MON", HUI_SET_FINDER_MONITOR);
        break;
    default:
        break;
    }
    #undef ADD_INLINE
    return n;
}

int hui_setting_major_stride(hui_setting_id_t id) {
    switch (id) {
    case HUI_SET_SHUTTER:       return 3;
    case HUI_SET_APERTURE:      return 3;
    case HUI_SET_ISO:           return 3;
    case HUI_SET_EV_COMP:       return 3;
    case HUI_SET_WB_KELVIN:
    case HUI_SET_WHITE_BALANCE: return 5;
    case HUI_SET_AUDIO_GAIN:    return 4;
    case HUI_SET_TRACKING_SENS: return 1;
    case HUI_SET_BRIGHTNESS:    return 1;
    default:                    return 1;
    }
}

bool hui_setting_is_major_tick(hui_setting_id_t id, int idx) {
    if (id == HUI_SET_WHITE_BALANCE) id = HUI_SET_WB_KELVIN;
    int count = hui_setting_count(id);
    if (idx < 0 || idx >= count) return false;
    if (id == HUI_SET_ISO) {
        return (idx == 0) || (idx >= 4 && (idx - 4) % 3 == 0);
    }
    if (id == HUI_SET_APERTURE) {
        /* Canonical photographic full f-stops: f/1.4, f/2.0, f/2.8, f/4.0, f/5.6, f/8.0, f/11, f/16, f/22 */
        return (idx >= 1 && (idx - 1) % 3 == 0);
    }
    int stride = hui_setting_major_stride(id);
    if (stride <= 1) return true;
    return (idx % stride == 0) || (idx == 0) || (idx == count - 1);
}

/* ---- L3 Pro Drill-In Sheets ---- */

const char *hui_l3_sheet_title(hui_l3_sheet_t sheet) {
    switch (sheet) {
    case HUI_L3_SHUTTER_SYNC:      return "SHUTTER & FLASH SYNC";
    case HUI_L3_FILE_ROUTING:      return "FILE FORMAT & DUAL-SLOT";
    case HUI_L3_COLOR_FINE:        return "COLOR & LOOK FINE-TUNE";
    case HUI_L3_MULTISHOT_PARAMS:  return "MULTI-SHOT PARAMETERS";
    case HUI_L3_AF_PRIORITY:       return "AF PRIORITY & DMF";
    case HUI_L3_AUTO_SUBJECT_POOL: return "AUTO-SUBJECT POOL (AF+)";
    case HUI_L3_VIDEO_AF_RESP:     return "VIDEO AF & RESPONSE";
    case HUI_L3_MF_ASSISTS:        return "MANUAL FOCUS ASSISTS";
    case HUI_L3_VIDEO_OPEN_GATE:   return "OPEN GATE & BITRATE";
    case HUI_L3_VIDEO_SQ:          return "S&Q & RECORDING ASSISTS";
    case HUI_L3_VIDEO_LOG_OPTICS:  return "LOG, ANAMORPHIC & OPTICS";
    case HUI_L3_VIDEO_AUDIO:       return "AUDIO & TIMECODE";
    case HUI_L3_DISPLAY_PRO:       return "DISPLAY, EVF & MARKERS";
    case HUI_L3_CONTROLS_HW:       return "CONTROLS, C5 & DIALS";
    case HUI_L3_CONNECTIVITY_PWR:  return "WIRELESS, USB & POWER";
    case HUI_L3_CAMERA_SAFETY:     return "CAMERA STATUS & SAFETY";
    default:                       return "ADVANCED";
    }
}

const char *hui_l3_sheet_breadcrumb(hui_l3_sheet_t sheet) {
    switch (sheet) {
    case HUI_L3_SHUTTER_SYNC:      return "CAPTURE · SHUTTER";
    case HUI_L3_FILE_ROUTING:      return "CAPTURE · FORMAT";
    case HUI_L3_COLOR_FINE:        return "CAPTURE · COLOR";
    case HUI_L3_MULTISHOT_PARAMS:  return "CAPTURE · MULTI-SHOT";
    case HUI_L3_AF_PRIORITY:       return "FOCUS · AF MODE";
    case HUI_L3_AUTO_SUBJECT_POOL: return "FOCUS · SUBJECT REC";
    case HUI_L3_VIDEO_AF_RESP:     return "FOCUS · TRACKING";
    case HUI_L3_MF_ASSISTS:        return "FOCUS · MANUAL";
    case HUI_L3_VIDEO_OPEN_GATE:   return "VIDEO · FORMAT";
    case HUI_L3_VIDEO_SQ:          return "VIDEO · FRAME RATE";
    case HUI_L3_VIDEO_LOG_OPTICS:  return "VIDEO · LOG & OPTICS";
    case HUI_L3_VIDEO_AUDIO:       return "VIDEO · AUDIO";
    case HUI_L3_DISPLAY_PRO:       return "SYSTEM · DISPLAY";
    case HUI_L3_CONTROLS_HW:       return "SYSTEM · CONTROLS";
    case HUI_L3_CONNECTIVITY_PWR:  return "SYSTEM · POWER";
    case HUI_L3_CAMERA_SAFETY:     return "SYSTEM · SAFETY";
    default:                       return "BACK";
    }
}

int hui_l3_sheet_get_items(const hui_state_t *st, hui_l3_sheet_t sheet,
                           hui_l3_item_t *out, int max_items) {
    int n = 0;
    #define ADD_SET(t, d, sid) do { \
        if (n < max_items) { \
            out[n].kind = HUI_L3_ITEM_SETTING; out[n].title = (t); out[n].desc = (d); \
            out[n].setting_id = (sid); out[n].pool_bit = 0; out[n].ro_value = NULL; n++; \
        } \
    } while (0)
    #define ADD_POOL(t, d, b) do { \
        if (n < max_items) { \
            out[n].kind = HUI_L3_ITEM_POOL_BIT; out[n].title = (t); out[n].desc = (d); \
            out[n].setting_id = HUI_SET_SUBJECT_REC; out[n].pool_bit = (b); out[n].ro_value = NULL; n++; \
        } \
    } while (0)
    #define ADD_RO(t, d, v) do { \
        if (n < max_items) { \
            out[n].kind = HUI_L3_ITEM_READONLY; out[n].title = (t); out[n].desc = (d); \
            out[n].setting_id = HUI_SET_STORAGE_INFO; out[n].pool_bit = 0; out[n].ro_value = (v); n++; \
        } \
    } while (0)
    #define ADD_EXIT(t, d) do { \
        if (n < max_items) { \
            out[n].kind = HUI_L3_ITEM_EXIT_STOCK; out[n].title = (t); out[n].desc = (d); \
            out[n].setting_id = HUI_SET_CAMERA_SAFETY; out[n].pool_bit = 0; out[n].ro_value = "EXIT"; n++; \
        } \
    } while (0)

    (void)st;
    switch (sheet) {
    case HUI_L3_SHUTTER_SYNC:
        ADD_SET("Shutter Type",      "Auto, Mechanical, or Electronic",        HUI_SET_SHUTTER_TYPE);
        ADD_SET("Silent Mode",       "Mute shutter & operational tones",        HUI_SET_SILENT_MODE);
        ADD_SET("Anti-Flicker",      "Match 50/60 Hz indoor lighting",          HUI_SET_ANTI_FLICKER);
        ADD_SET("Hi-Freq Var. SS",   "Fine decimal shutter for LED walls",      HUI_SET_VAR_SHUTTER);
        ADD_SET("Flash Mode",        "Fill, Slow Sync or Rear Curtain",         HUI_SET_FLASH_MODE);
        ADD_SET("Flash Comp",        "Flash output compensation (±3 EV)",       HUI_SET_FLASH_COMP);
        break;

    case HUI_L3_FILE_ROUTING:
        ADD_SET("Dual-Slot Routing", "Simultaneous, Sort, or Auto",            HUI_SET_DUAL_SLOT_MODE);
        ADD_SET("JPEG/HEIF Quality", "Compression quality for stills",          HUI_SET_JPEG_QUALITY);
        ADD_SET("APS-C S35 Crop",    "1.5× crop (21MP / S35 video)",            HUI_SET_APSC_CROP);
        ADD_SET("Aspect Ratio",      "3:2, 16:9, 4:3, or 1:1 framing",          HUI_SET_ASPECT_RATIO);
        break;

    case HUI_L3_COLOR_FINE:
        ADD_SET("Contrast",          "Creative Look tonal contrast (-3..+3)",   HUI_SET_LOOK_CONTRAST);
        ADD_SET("Saturation",        "Color richness adjustment (-3..+3)",      HUI_SET_LOOK_SAT);
        ADD_SET("Sharpness",         "Edge acuity fine-tune (-3..+3)",          HUI_SET_LOOK_SHARP);
        ADD_SET("D-Range Optimizer", "Shadow/highlight tonal recovery",         HUI_SET_DRO);
        ADD_SET("Color Space",       "sRGB standard or AdobeRGB wide gamut",    HUI_SET_COLOR_SPACE);
        break;

    case HUI_L3_MULTISHOT_PARAMS:
        ADD_SET("Bracket Shots",     "Frames per exposure/focus bracket",       HUI_SET_BRACKET_SHOTS);
        ADD_SET("Bracket Step",      "EV step interval between frames",         HUI_SET_BRACKET_STEP);
        ADD_SET("Pixel Shift Mode",  "4-Shot (50MP) or 16-Shot (199MP)",        HUI_SET_PIXEL_SHIFT_MODE);
        ADD_SET("Comp. RAW NR",      "Stack 4–32 frames for low-noise RAW",     HUI_SET_COMP_NR_FRAMES);
        break;

    case HUI_L3_AF_PRIORITY:
        ADD_SET("AF-C Priority",     "Focus accuracy vs. shutter release",      HUI_SET_AF_C_PRIORITY);
        ADD_SET("AF-S Priority",     "Single-shot release priority",            HUI_SET_AF_S_PRIORITY);
        ADD_SET("Full-time DMF",     "Override AF with lens focus ring",        HUI_SET_FULLTIME_DMF);
        ADD_SET("AF Frame Color",    "Focus box tint (White or Red)",           HUI_SET_FOCUS_FRAME_COL);
        break;

    case HUI_L3_AUTO_SUBJECT_POOL:
        ADD_POOL("Human",            "Eye, Face & Pose detection in Auto+",     0);
        ADD_POOL("Animal",           "Mammal eyes, heads & bodies in Auto+",    1);
        ADD_POOL("Bird",             "Avian eye & flight tracking in Auto+",    2);
        ADD_POOL("Insect",           "Macro insect heads & bodies in Auto+",    3);
        ADD_POOL("Car",              "Motorsport & road vehicles in Auto+",     4);
        ADD_POOL("Train",            "Locomotive fronts in Auto+",              5);
        ADD_POOL("Airplane",         "Aircraft noses & cockpits in Auto+",      6);
        ADD_SET("Rec. Persistence",  "Target lock persistence (1–5)",          HUI_SET_REC_PERSISTENCE);
        break;

    case HUI_L3_VIDEO_AF_RESP:
        ADD_SET("AF Trans. Speed",   "Focus pull speed (1–7)",                  HUI_SET_AF_TRANS_SPEED);
        ADD_SET("AF Shift Sens.",    "How quickly AF jumps subjects (1–5)",     HUI_SET_AF_SHIFT_SENS);
        ADD_SET("Touch Operation",   "Live view touch tracking / touch AF",     HUI_SET_TOUCH_OP);
        ADD_SET("Breathing Comp.",   "Stabilize FOV shift during focus pulls",  HUI_SET_BREATHING_COMP);
        break;

    case HUI_L3_MF_ASSISTS:
        ADD_SET("Cine Focus Pull",   "Mark A, Pull, Astro, Focus Brk",         HUI_SET_FOCUS_PULL);
        ADD_SET("Peaking Level",     "Edge outline strength in manual focus",   HUI_SET_PEAKING_LEVEL);
        ADD_SET("Peaking Color",     "Red, Yellow, Blue or White outline",      HUI_SET_PEAKING_COLOR);
        ADD_SET("Focus Map",         "Live depth-of-field color overlay",       HUI_SET_FOCUS_MAP);
        ADD_SET("MF Assist Magnify", "Auto-zoom when turning focus ring",       HUI_SET_MF_ASSIST);
        break;

    case HUI_L3_VIDEO_OPEN_GATE:
        ADD_RO("Open Gate Guard",    "3×3 readout locks 8K & >30p safely",
               (st && st->cam.video_res_idx == 2) ? "OG 3:2 ACTIVE" : "STANDBY");
        ADD_SET("Color Sampling",    "10-bit 4:2:2 / 4:2:0 or 8-bit",           HUI_SET_VIDEO_BITDEPTH);
        ADD_SET("S35 Movie Crop",    "Super 35mm crop window",                  HUI_SET_APSC_CROP);
        ADD_SET("Proxy Recording",   "Record lightweight edit proxies",         HUI_SET_PROXY_REC);
        ADD_SET("HDMI 16-bit RAW",   "Output raw sensor stream over HDMI",      HUI_SET_HDMI_RAW);
        break;

    case HUI_L3_VIDEO_SQ:
        ADD_SET("S&Q Frame Rate",    "Capture rate for Slow & Quick (1–240)",   HUI_SET_SQ_FPS);
        ADD_SET("Timecode Mode",     "Free Run or Record Run timecode",         HUI_SET_TIMECODE_MODE);
        ADD_SET("Proxy Recording",   "Simultaneous proxy clip creation",        HUI_SET_PROXY_REC);
        ADD_SET("Tally Lamp",        "Front/rear red recording tally LED",      HUI_SET_TALLY_LAMP);
        break;

    case HUI_L3_VIDEO_LOG_OPTICS:
        ADD_SET("Log Exposure Mode", "Flexible ISO or Cine EI",               HUI_SET_CINE_EI_MODE);
        ADD_SET("Gamma Disp. Assist","S-Log3 to Rec.709 preview",               HUI_SET_GAMMA_ASSIST);
        ADD_SET("Anamorphic De-Sq.", "1.33× to 2.0× monitor view",              HUI_SET_DESQUEEZE);
        ADD_SET("Framing Stabilizer","Keep subject centered walking",           HUI_SET_FRAMING_STAB);
        ADD_SET("Breathing Comp.",   "Optical focus breathing fix",             HUI_SET_BREATHING_COMP);
        ADD_SET("HDMI 16-bit RAW",   "External 16-bit RAW output",              HUI_SET_HDMI_RAW);
        break;

    case HUI_L3_VIDEO_AUDIO:
        ADD_SET("MI Shoe Audio",     "2-Ch Stereo or 4-Ch MI Shoe",            HUI_SET_AUDIO_CH);
        ADD_SET("Wind Noise Filter", "Low-cut acoustic wind suppression",       HUI_SET_WIND_FILTER);
        ADD_SET("Timecode Mode",     "Free Run or Rec Run sync",                HUI_SET_TIMECODE_MODE);
        ADD_SET("Tally Lamp",        "Recording indicator lamp",                HUI_SET_TALLY_LAMP);
        break;

    case HUI_L3_DISPLAY_PRO:
        ADD_SET("UI Style",          "Camera menu design language",             HUI_SET_THEME);
        ADD_SET("Live-View Overlay", "Menu opacity over live view",             HUI_SET_OSD_ALPHA);
        ADD_SET("EVF Refresh Rate",  "60, 120, or 240 fps viewfinder",          HUI_SET_EVF_FPS);
        ADD_SET("Finder / Monitor",  "Auto eye-sensor, EVF, or LCD",            HUI_SET_FINDER_MONITOR);
        ADD_SET("Grid Lines",        "Rule of 3rds, Square, or Diagonals",      HUI_SET_GRID_LINES);
        ADD_SET("Aspect Markers",    "Cinema guides (2.39:1 / 16:9 / 4:3)",     HUI_SET_ASPECT_MARKER);
        break;

    case HUI_L3_CONTROLS_HW:
        ADD_SET("C5 Speed Boost",    "Front C5 button burst jump rate",         HUI_SET_C5_SPEED_BOOST);
        ADD_SET("VoidSony Trigger Key", "Hardware button to open VoidSony",      HUI_SET_HUI_TRIGGER);
        ADD_SET("Dial Lock",         "Lock dials against accidental bumps",     HUI_SET_DIAL_LOCK);
        ADD_SET("Silent Mode",       "Mute mechanical & audio cues",            HUI_SET_SILENT_MODE);
        break;

    case HUI_L3_CONNECTIVITY_PWR:
        ADD_SET("VoidSony Link",     "Phone & Laptop WebSocket Remote (:4242)", HUI_SET_LINK_REMOTE);
        ADD_SET("Wi-Fi Radio",       "Transfer & Creator's App wireless",       HUI_SET_WIFI_ON);
        ADD_SET("USB Connection",    "USB transfer & control mode",             HUI_SET_USB_MODE);
        ADD_SET("Airplane Mode",     "Disable all wireless radios",             HUI_SET_AIRPLANE_MODE);
        ADD_SET("Power Off Temp.",   "Thermal cutoff (Std / High)",             HUI_SET_AUTO_PWR_TEMP);
        break;

    case HUI_L3_CAMERA_SAFETY:
        ADD_RO("Body & Firmware",    "Sony ILCE-1M2 (α1 II)",                   "Ver. 4.00");
        ADD_RO("Runtime Mode",       "RAM disk only — cold boot = stock",       "RAM-ONLY");
        ADD_RO("Live-Write Lock",    "Flash / NVRAM writes unreachable",        "LOCKED SAFE");
        ADD_RO("Storage Policy",     "Card format compiled out of HUI",         "READ-ONLY");
        ADD_EXIT("Return to Stock Sony UI", "Close VoidSony & restore stock UI");
        break;

    default:
        break;
    }

    #undef ADD_SET
    #undef ADD_POOL
    #undef ADD_RO
    #undef ADD_EXIT
    return n;
}

/* ---- Quick Profiles (MR1–MR4) ---- */

const hui_profile_info_t *hui_profile_info(int idx) {
    idx = hui_clampi(idx, 0, HUI_PROFILE_COUNT - 1);
    return &k_profiles[idx];
}

void hui_apply_profile(hui_state_t *st, int idx) {
    if (!st || idx < 0 || idx >= HUI_PROFILE_COUNT) return;
    st->cam.active_profile = idx;

    switch (idx) {
    case 0: /* MR1: Birds 30fps */
        st->cam.shoot_mode = HUI_MODE_M;
        hui_setting_set(st, HUI_SET_DRIVE_MODE, 3);       /* 30 fps */
        hui_setting_set(st, HUI_SET_PRECAPTURE_ON, 1);    /* On */
        hui_setting_set(st, HUI_SET_PRECAPTURE_BUF, 3);   /* 0.5s */
        hui_setting_set(st, HUI_SET_SHUTTER_TYPE, 2);     /* Electronic */
        hui_setting_set(st, HUI_SET_SHUTTER, 50);         /* 1/3200 */
        hui_setting_set(st, HUI_SET_AF_MODE, 1);          /* AF-C */
        hui_setting_set(st, HUI_SET_SUBJECT_REC, 3);      /* Bird */
        hui_setting_set(st, HUI_SET_ISO, 0);              /* AUTO */
        hui_show_toast(st, "Applied MR1 · Birds 30fps");
        break;

    case 1: /* MR2: Studio Portrait */
        st->cam.shoot_mode = HUI_MODE_M;
        hui_setting_set(st, HUI_SET_DRIVE_MODE, 0);       /* Single */
        hui_setting_set(st, HUI_SET_PRECAPTURE_ON, 0);    /* Off */
        hui_setting_set(st, HUI_SET_SHUTTER, 39);         /* 1/250 */
        hui_setting_set(st, HUI_SET_APERTURE, 1);         /* f/1.4 */
        hui_setting_set(st, HUI_SET_ISO, 4);              /* 100 */
        hui_setting_set(st, HUI_SET_AF_MODE, 1);          /* AF-C */
        hui_setting_set(st, HUI_SET_SUBJECT_REC, 1);      /* Human */
        hui_setting_set(st, HUI_SET_FILE_FORMAT, 1);      /* Lossless L */
        hui_show_toast(st, "Applied MR2 · Studio Portrait");
        break;

    case 2: /* MR3: Open Gate 24p */
        st->cam.shoot_mode = HUI_MODE_MOVIE;
        hui_setting_set(st, HUI_SET_VIDEO_RES, 2);        /* Open Gate 3x3 */
        hui_setting_set(st, HUI_SET_VIDEO_FPS, 0);        /* 24p */
        hui_setting_set(st, HUI_SET_SHUTTER, 32);         /* 1/50 (180° rule) */
        hui_setting_set(st, HUI_SET_ISO, 13);             /* 800 Base ISO */
        hui_setting_set(st, HUI_SET_PICTURE_PROFILE, 1);  /* S-Log3 */
        hui_setting_set(st, HUI_SET_VIDEO_CODEC, 2);      /* XAVC S-I */
        hui_setting_set(st, HUI_SET_PRECAPTURE_ON, 0);
        hui_show_toast(st, "Applied MR3 · Open Gate 24p (Movie)");
        break;

    case 3: /* MR4: Silent Event */
        st->cam.shoot_mode = HUI_MODE_A;
        hui_setting_set(st, HUI_SET_DRIVE_MODE, 1);       /* 10 fps */
        hui_setting_set(st, HUI_SET_PRECAPTURE_ON, 0);
        hui_setting_set(st, HUI_SET_SHUTTER_TYPE, 2);     /* Electronic */
        hui_setting_set(st, HUI_SET_SILENT_MODE, 1);      /* Silent */
        hui_setting_set(st, HUI_SET_SUBJECT_REC, 0);      /* Auto+ AF */
        hui_setting_set(st, HUI_SET_ISO, 0);              /* AUTO */
        hui_setting_set(st, HUI_SET_AUTO_ISO_MIN_SS, 5);  /* 1/250 */
        hui_show_toast(st, "Applied MR4 · Silent Event");
        break;
    }
    st->dirty = true;
}

/* ---- FIND Plain-English Quick-Jump Index ---- */

const char *hui_find_cat_name(hui_find_cat_t cat) {
    switch (cat) {
    case HUI_FIND_ACTION:    return "ACTION";
    case HUI_FIND_AUTOFOCUS: return "FOCUS";
    case HUI_FIND_EXPOSURE:  return "COLOR";
    case HUI_FIND_VIDEO:     return "VIDEO";
    case HUI_FIND_HARDWARE:  return "BODY";
    default:                 return "ACTION";
    }
}

int hui_find_get_items(hui_find_cat_t cat, hui_find_item_t *out, int max_items) {
    static const hui_find_item_t k_action[] = {
        {"Pre-Capture Buffer",     "0.05s – 1.0s pre-shutter capture",    HUI_TAB_CAPTURE, HUI_SET_DRIVE_MODE,    HUI_L3_NONE, false},
        {"C5 Speed Boost",         "C5 front button burst jump",          HUI_TAB_SYSTEM,  HUI_SET_CONTROLS_DIALS,HUI_L3_CONTROLS_HW, false},
        {"30 fps Electronic Drive","Blackout-free continuous burst",      HUI_TAB_CAPTURE, HUI_SET_DRIVE_MODE,    HUI_L3_NONE, false},
        {"Silent Shooting",        "Mute shutter & operational beeps",    HUI_TAB_CAPTURE, HUI_SET_SHUTTER_TYPE,  HUI_L3_SHUTTER_SYNC, false},
        {"Hi-Freq Variable Shutter","Eliminate LED wall banding",         HUI_TAB_CAPTURE, HUI_SET_SHUTTER_TYPE,  HUI_L3_SHUTTER_SYNC, false},
        {"Flash Sync & Comp",      "1/400s mech sync & flash output",     HUI_TAB_CAPTURE, HUI_SET_SHUTTER_TYPE,  HUI_L3_SHUTTER_SYNC, false}
    };
    static const hui_find_item_t k_af[] = {
        {"Auto-Subject Pool (AF+)","Enable/disable 7 AI subject types",   HUI_TAB_FOCUS,   HUI_SET_SUBJECT_REC,   HUI_L3_AUTO_SUBJECT_POOL, false},
        {"Subject Recognition",    "Auto, Human, Bird, Animal, Vehicle",  HUI_TAB_FOCUS,   HUI_SET_SUBJECT_REC,   HUI_L3_NONE, false},
        {"AF Priority & Full DMF", "AF-C/AF-S release priority & DMF",    HUI_TAB_FOCUS,   HUI_SET_AF_MODE,       HUI_L3_AF_PRIORITY, false},
        {"Video AF Speed & Shift", "Focus pull transition speed (1–7)",   HUI_TAB_FOCUS,   HUI_SET_TRACKING_SENS, HUI_L3_VIDEO_AF_RESP, false},
        {"Focus Map & Peaking",    "Depth color overlay & edge highlight",HUI_TAB_FOCUS,   HUI_SET_PEAKING_LEVEL, HUI_L3_MF_ASSISTS, false},
        {"Focus Bracketing",       "Automated focus-stack sequences",     HUI_TAB_CAPTURE, HUI_SET_MULTISHOT_MODE,HUI_L3_MULTISHOT_PARAMS, false}
    };
    static const hui_find_item_t k_exp[] = {
        {"Auto ISO Min Shutter",   "Keep shutter fast in Auto ISO",       HUI_TAB_CONTROL, HUI_SET_ISO,           HUI_L3_NONE, false},
        {"WB 2D Tint Pad (A-B/G-M)","Kelvin + Amber/Blue & Green/Mag",    HUI_TAB_CONTROL, HUI_SET_WHITE_BALANCE, HUI_L3_NONE, false},
        {"Pixel Shift 199MP",      "4-Shot or 16-Shot high-res RAW",      HUI_TAB_CAPTURE, HUI_SET_MULTISHOT_MODE,HUI_L3_MULTISHOT_PARAMS, false},
        {"Composite RAW NR",       "4–32 frame low-noise RAW stacking",   HUI_TAB_CAPTURE, HUI_SET_MULTISHOT_MODE,HUI_L3_MULTISHOT_PARAMS, false},
        {"APS-C S35 Crop (21MP)",  "1.5× reach toggle & aspect ratio",    HUI_TAB_CAPTURE, HUI_SET_FILE_FORMAT,   HUI_L3_FILE_ROUTING, false},
        {"Creative Look Fine-Tune","Contrast, saturation, sharpness, DRO",HUI_TAB_CAPTURE, HUI_SET_CREATIVE_LOOK, HUI_L3_COLOR_FINE, false}
    };
    static const hui_find_item_t k_vid[] = {
        {"Open Gate 3×3 Readout",  "Full-sensor 3:2 video & guardrails",  HUI_TAB_VIDEO,   HUI_SET_VIDEO_RES,     HUI_L3_NONE, false},
        {"Anamorphic De-Squeeze",  "1.33×, 1.5×, 1.6×, 1.8×, 2.0×",      HUI_TAB_VIDEO,   HUI_SET_PICTURE_PROFILE,HUI_L3_VIDEO_LOG_OPTICS, false},
        {"S-Log3 & Cine EI",       "Base ISO 800/2500 & Gamma Assist",    HUI_TAB_VIDEO,   HUI_SET_PICTURE_PROFILE,HUI_L3_NONE, false},
        {"S&Q Slow Motion",        "1–240 fps Slow & Quick capture",      HUI_TAB_VIDEO,   HUI_SET_VIDEO_FPS,     HUI_L3_VIDEO_SQ, false},
        {"Dynamic Active & IBIS",  "Stabilization & Framing Stabilizer",  HUI_TAB_VIDEO,   HUI_SET_STEADYSHOT,    HUI_L3_NONE, false},
        {"4-Ch MI Audio & TC",     "Audio gain, wind filter & timecode",  HUI_TAB_VIDEO,   HUI_SET_AUDIO_GAIN,    HUI_L3_VIDEO_AUDIO, false}
    };
    static const hui_find_item_t k_hw[] = {
        {"UI Style",               "Blue Void / Orange Void / Void / Paper / Studio / Signal / Void Paper / Lumen / Darkroom / Carbon", HUI_TAB_SYSTEM,  HUI_SET_THEME,         HUI_L3_NONE, false},
        {"Live-View Overlay Alpha","100% Opaque, 80% Live-View, 65% Ghost",HUI_TAB_SYSTEM,  HUI_SET_BRIGHTNESS,    HUI_L3_DISPLAY_PRO, false},
        {"Dual-Slot Routing (RO)", "Simultaneous / Sort RAW+JPEG (Safe)", HUI_TAB_SYSTEM,  HUI_SET_STORAGE_INFO,  HUI_L3_NONE, false},
        {"Quick Profiles (MR1–4)", "1-tap Birds, Portrait, OG 24p, Event",HUI_TAB_SYSTEM,  HUI_SET_PROFILES_MR,   HUI_L3_NONE, false},
        {"Thermal & Wireless",     "High Auto Power Off Temp & Airplane", HUI_TAB_SYSTEM,  HUI_SET_CONNECTIVITY,  HUI_L3_CONNECTIVITY_PWR, false},
        {"Return to Stock Sony UI","Close VoidSony & restore native Sony menu",HUI_TAB_SYSTEM,  HUI_SET_CAMERA_SAFETY, HUI_L3_NONE, true}
    };

    const hui_find_item_t *src = k_action;
    int n = 6;
    switch (cat) {
    case HUI_FIND_ACTION:    src = k_action; break;
    case HUI_FIND_AUTOFOCUS: src = k_af;     break;
    case HUI_FIND_EXPOSURE:  src = k_exp;    break;
    case HUI_FIND_VIDEO:     src = k_vid;    break;
    case HUI_FIND_HARDWARE:  src = k_hw;     break;
    default: break;
    }
    if (n > max_items) n = max_items;
    for (int i = 0; i < n; ++i) out[i] = src[i];
    return n;
}

/* ---- Active-Risk Status Pills ---- */

int hui_get_active_risk_pills(const hui_state_t *st, hui_risk_pill_t *out, int max_pills) {
    if (!st || !out || max_pills <= 0) return 0;
    int n = 0;

    if (st->cam.precapture_on && n < max_pills) {
        out[n].kind = HUI_RISK_PRECAP;
        hui_str_copy(out[n].label, (int)sizeof(out[n].label), "PRE ");
        hui_str_cat(out[n].label, (int)sizeof(out[n].label),
                    k_precap_buf[hui_clampi(st->cam.precapture_buf_idx, 0, 4)]);
        out[n].jump_setting = HUI_SET_DRIVE_MODE;
        out[n].jump_tab = HUI_TAB_CAPTURE;
        n++;
    }
    if (st->cam.apsc_crop && n < max_pills) {
        out[n].kind = HUI_RISK_S35;
        hui_str_copy(out[n].label, (int)sizeof(out[n].label), "S35 CROP");
        out[n].jump_setting = HUI_SET_FILE_FORMAT;
        out[n].jump_tab = HUI_TAB_CAPTURE;
        n++;
    }
    if (st->cam.video_res_idx == 2 && n < max_pills) {
        out[n].kind = HUI_RISK_OPENGATE;
        hui_str_copy(out[n].label, (int)sizeof(out[n].label), "OG 3:2");
        out[n].jump_setting = HUI_SET_VIDEO_RES;
        out[n].jump_tab = HUI_TAB_VIDEO;
        n++;
    }
    if (st->cam.silent_mode && n < max_pills) {
        out[n].kind = HUI_RISK_SILENT;
        hui_str_copy(out[n].label, (int)sizeof(out[n].label), "SILENT");
        out[n].jump_setting = HUI_SET_SHUTTER_TYPE;
        out[n].jump_tab = HUI_TAB_CAPTURE;
        n++;
    }
    return n;
}
