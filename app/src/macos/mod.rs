pub mod sparkle;

use crate::emu::{
    Emulator, HuiEvt, EMU_HEIGHT, EMU_WIDTH, LAYOUT_ACCENTS, LAYOUT_COUNT, LAYOUT_NAMES,
    LAYOUT_SUBTITLES, THEME_ACCENTS, THEME_COUNT, THEME_NAMES, THEME_SUBTITLES,
};
use crate::installer::{Action, InstallerBridge};
use std::cell::{Cell, RefCell};
use std::rc::Rc;

use objc2::rc::Retained;
use objc2::runtime::{AnyClass, AnyObject, NSObject};
use objc2::{define_class, msg_send, sel, AnyThread, DefinedClass, MainThreadMarker, MainThreadOnly};
use objc2_app_kit::{
    NSAlert, NSAlertFirstButtonReturn, NSAppearance, NSAppearanceNameDarkAqua, NSApplication,
    NSApplicationActivationPolicy, NSBackingStoreType, NSColor, NSCursor, NSEvent, NSFont,
    NSFontAttributeName, NSForegroundColorAttributeName, NSGraphicsContext, NSKernAttributeName,
    NSLineBreakMode, NSMenu, NSMenuItem, NSMutableParagraphStyle, NSParagraphStyleAttributeName,
    NSScrollView, NSTextAlignment, NSTextField, NSTextView, NSTrackingArea, NSTrackingAreaOptions,
    NSView, NSWindow, NSWindowStyleMask, NSWorkspace,
};
use objc2_core_foundation::{CFData, CGPoint, CGRect, CGSize};
use objc2_core_graphics::{
    CGBitmapInfo, CGColorRenderingIntent, CGColorSpace, CGContext, CGDataProvider, CGImage,
    CGImageAlphaInfo,
};
use objc2_foundation::{
    NSAttributedString, NSDictionary, NSMutableAttributedString, NSNumber, NSPoint, NSRange,
    NSRect, NSSize, NSString, NSTimer, NSURL,
};
use voidsony::pins::{find_body, DEFAULT_BODY_ID};

// ============================================================================
// Unified Live-Camera Workbench Geometry (1080 x 640 — matches docs/index.html)
// ============================================================================
const WIN_W: f64 = 1080.0;
const WIN_H: f64 = 640.0;
const TOP_H: f64 = 44.0;
const RAIL_W: f64 = 324.0;
const STAGE_W: f64 = WIN_W - RAIL_W; // 756.0
const STAGE_H: f64 = WIN_H - TOP_H;  // 596.0

// Precision Camera Rig inside Left Stage (704 x 516, centered horizontally)
const RIG_X: f64 = 26.0;
const RIG_Y: f64 = 36.0; // relative to stage top (y = TOP_H)

// Recessed 4:3 Monitor inside Rig (exact 0.725x scale of 640x480 = 464x348)
const LCD_W: f64 = 464.0;
const LCD_H: f64 = 348.0;
const MON_RX: f64 = 34.0;
const MON_RY: f64 = 118.0;
const MON_W: f64 = LCD_W + 16.0; // 480.0
const MON_H: f64 = LCD_H + 16.0; // 364.0

// ============================================================================
// SpaceTime Optical Monolith + Steel-Blue Palette
// ============================================================================
const COL_BG: (u8, u8, u8) = (5, 5, 7);                // #050507 void
const COL_OBSIDIAN: (u8, u8, u8) = (9, 10, 14);        // #090A0E top bar & rail
const COL_SURFACE: (u8, u8, u8) = (17, 20, 29);        // #11141D hardware button fill
const COL_HOVER: (u8, u8, u8) = (26, 31, 44);          // #1A1F2C hover lift
const COL_PRESS: (u8, u8, u8) = (36, 44, 62);          // #242C3E pressed
const COL_SEAM: (u8, u8, u8) = (27, 30, 41);           // #1B1E29 hairline
const COL_CAD: (u8, u8, u8) = (50, 56, 76);            // #32384C CAD contour
const COL_CAD_HI: (u8, u8, u8) = (76, 86, 115);        // #4C5673 emphasized CAD edge

const COL_BLUE: (u8, u8, u8) = (122, 162, 240);        // #7AA2F0 optical steel-blue
const COL_BLUE_BTN: (u8, u8, u8) = (42, 71, 125);      // #2A477D primary CTA
const COL_BLUE_BTN_HOVER: (u8, u8, u8) = (53, 88, 152);// #355898 CTA hover
const COL_BLUE_BTN_PRESS: (u8, u8, u8) = (34, 58, 104);
const COL_BLUE_BTN_EDGE: (u8, u8, u8) = (84, 124, 196);// #547CC4 CTA rim
const COL_BLUE_WASH: (u8, u8, u8) = (18, 28, 46);

const COL_INK_1: (u8, u8, u8) = (243, 245, 249);       // #F3F5F9
const COL_INK_2: (u8, u8, u8) = (158, 164, 184);       // #9EA4B8
const COL_INK_3: (u8, u8, u8) = (102, 109, 130);       // #666D82
const COL_INK_4: (u8, u8, u8) = (66, 72, 91);          // #42485B

const COL_SAGE: (u8, u8, u8) = (110, 207, 176);        // #6ECFB0
const COL_SAGE_BG: (u8, u8, u8) = (16, 36, 31);
const COL_AMBER: (u8, u8, u8) = (240, 208, 112);       // #F0D070
const COL_AMBER_BG: (u8, u8, u8) = (38, 33, 18);
const COL_RED: (u8, u8, u8) = (229, 72, 77);           // #E5484D
const COL_RED_BG: (u8, u8, u8) = (46, 17, 20);

const FW_REGULAR: f64 = 0.0;
const FW_MEDIUM: f64 = 0.23;
const FW_SEMIBOLD: f64 = 0.30;

// ============================================================================
// Tags
// ============================================================================
const TAG_TOGGLE_WEBCAM: isize = 150;
const TAG_OPEN_OVERFLOW: isize = 151;
const TAG_TOGGLE_LOG: isize = 152;
const TAG_TOGGLE_LAN: isize = 153;

const TAG_ACT_INSTALL: isize = 160;
const TAG_ACT_CHECK: isize = 161;
const TAG_ACT_REVERT: isize = 162;
const TAG_ACT_DONE_CLEAR: isize = 163;
const TAG_URL_GITHUB: isize = 170;
const TAG_URL_TWITTER: isize = 171;
const TAG_URL_INSTAGRAM: isize = 172;
const TAG_URL_BUG: isize = 173;

// Camera hardware control tags
const TAG_CAM_DRIVE: isize = 200;
const TAG_CAM_FOCUS: isize = 201;
const TAG_CAM_MODE: isize = 202;
const TAG_CAM_SMQ: isize = 203;
const TAG_CAM_TOP_SLOT1: isize = 204; // C1 on a1/a1 II, REC on a7R V
const TAG_CAM_C2: isize = 205;
const TAG_CAM_EV: isize = 206;
const TAG_CAM_SHUTTER: isize = 207;
const TAG_CAM_HALF: isize = 231;
const TAG_CAM_POWER: isize = 208;
const TAG_CAM_C3: isize = 209;
const TAG_CAM_MENU: isize = 210;
const TAG_CAM_REAR_EVF: isize = 211;  // REC on a1/a1 II, C1 on a7R V
const TAG_CAM_REAR_CCW: isize = 212;
const TAG_CAM_REAR_CW: isize = 213;
const TAG_CAM_AFON: isize = 214;
const TAG_CAM_AEL: isize = 215;
const TAG_CAM_JOY_U: isize = 216;
const TAG_CAM_JOY_D: isize = 217;
const TAG_CAM_JOY_L: isize = 218;
const TAG_CAM_JOY_R: isize = 219;
const TAG_CAM_OK: isize = 220;
const TAG_CAM_FN: isize = 221;
const TAG_CAM_WHEEL_U: isize = 222; // DISP
const TAG_CAM_WHEEL_L: isize = 223; // DRV
const TAG_CAM_WHEEL_R: isize = 224; // ISO
const TAG_CAM_WHEEL_D: isize = 225; // EV
const TAG_CAM_FRONT_CCW: isize = 226;
const TAG_CAM_FRONT_CW: isize = 227;
const TAG_CAM_PLAY: isize = 228;
const TAG_CAM_C4: isize = 229;
const TAG_CAM_C5: isize = 230;

// ============================================================================
// Body Hardware Layout Spec (All 9 Sony BIONZ XR bodies, flagship-to-compact)
// ============================================================================
#[derive(Clone, Copy)]
struct BodyHwSpec {
    id: &'static str,
    short: &'static str,
    name: &'static str,
    code: &'static str,
    fw: &'static str,
    spec: &'static str,
    verified: bool,
    has_left_dials: bool,
    has_smq: bool,
    rec_on_rear: bool,
    has_c5: bool,
    four_axis_hinge: bool,
    ev_marked: bool,
}

const BODY_CATALOG: [BodyHwSpec; 9] = [
    BodyHwSpec {
        id: "a1m2_400",
        short: "α1 II",
        name: "Sony α1 II",
        code: "ILCE-1M2",
        fw: "Ver. 4.00",
        spec: "50 MP · 4-axis monitor",
        verified: true,
        has_left_dials: true,
        has_smq: true,
        rec_on_rear: true,
        has_c5: true,
        four_axis_hinge: true,
        ev_marked: false,
    },
    BodyHwSpec {
        id: "a9m3_400",
        short: "α9 III",
        name: "Sony α9 III",
        code: "ILCE-9M3",
        fw: "Ver. 4.00",
        spec: "24 MP Global · 120 fps",
        verified: false,
        has_left_dials: true,
        has_smq: true,
        rec_on_rear: true,
        has_c5: true,
        four_axis_hinge: true,
        ev_marked: false,
    },
    BodyHwSpec {
        id: "a1_400",
        short: "α1",
        name: "Sony α1",
        code: "ILCE-1",
        fw: "Ver. 4.00",
        spec: "50 MP · Tilt monitor",
        verified: false,
        has_left_dials: true,
        has_smq: false,
        rec_on_rear: true,
        has_c5: false,
        four_axis_hinge: false,
        ev_marked: true,
    },
    BodyHwSpec {
        id: "a7r5_400",
        short: "α7R V",
        name: "Sony α7R V",
        code: "ILCE-7RM5",
        fw: "Ver. 4.00",
        spec: "61 MP · 4-axis monitor",
        verified: false,
        has_left_dials: false,
        has_smq: true,
        rec_on_rear: false,
        has_c5: false,
        four_axis_hinge: true,
        ev_marked: false,
    },
    BodyHwSpec {
        id: "a7cm2_201",
        short: "α7C II",
        name: "Sony α7C II",
        code: "ILCE-7CM2",
        fw: "Ver. 2.01",
        spec: "33 MP · Compact FF",
        verified: false,
        has_left_dials: false,
        has_smq: true,
        rec_on_rear: false,
        has_c5: false,
        four_axis_hinge: false,
        ev_marked: false,
    },
    BodyHwSpec {
        id: "a7cr_201",
        short: "α7CR",
        name: "Sony α7CR",
        code: "ILCE-7CR",
        fw: "Ver. 2.01",
        spec: "61 MP · Compact FF",
        verified: false,
        has_left_dials: false,
        has_smq: true,
        rec_on_rear: false,
        has_c5: false,
        four_axis_hinge: false,
        ev_marked: false,
    },
    BodyHwSpec {
        id: "a6700_200",
        short: "α6700",
        name: "Sony α6700",
        code: "ILCE-6700",
        fw: "Ver. 2.00",
        spec: "26 MP APS-C · BIONZ XR",
        verified: false,
        has_left_dials: false,
        has_smq: true,
        rec_on_rear: false,
        has_c5: false,
        four_axis_hinge: false,
        ev_marked: false,
    },
    BodyHwSpec {
        id: "fx2_101",
        short: "FX2",
        name: "Sony FX2",
        code: "ILME-FX2",
        fw: "Ver. 1.01",
        spec: "33 MP · Cinema Line",
        verified: false,
        has_left_dials: false,
        has_smq: true,
        rec_on_rear: false,
        has_c5: false,
        four_axis_hinge: false,
        ev_marked: false,
    },
    BodyHwSpec {
        id: "zve10m2_102",
        short: "ZV-E10 II",
        name: "Sony ZV-E10 II",
        code: "ZV-E10M2",
        fw: "Ver. 1.02",
        spec: "26 MP APS-C · Vlog",
        verified: false,
        has_left_dials: false,
        has_smq: true,
        rec_on_rear: false,
        has_c5: false,
        four_axis_hinge: false,
        ev_marked: false,
    },
];

fn hw_spec(body_id: &str) -> BodyHwSpec {
    BODY_CATALOG
        .iter()
        .copied()
        .find(|b| b.id == body_id)
        .unwrap_or(BODY_CATALOG[0])
}

fn body_catalog_index(body_id: &str) -> usize {
    BODY_CATALOG
        .iter()
        .position(|b| b.id == body_id)
        .unwrap_or(0)
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum RailMode {
    Disconnected,
    WrongUsbMode,
    Connected,
    Loading,
    Done,
    Error,
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum BtnStyle {
    Ghost,     // Top-bar utility button (Webcam, ···)
    Primary,   // Authoritative Steel-Blue CTA
    Secondary, // Hairline bordered secondary CTA
    Link,      // Borderless blue / quiet text link
    HwRect,    // Machined camera hardware key
    HwDial,    // Knurled top/rear dial key
    HwCircle,  // Circular hardware control (REC / Joystick center / OK)
    HwRecDot,  // Circular red dot REC button
    HwArrow,   // Transparent directional hit area on Joystick / Control Wheel
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum OpenDropdown {
    None,
    Camera,
    Layout,
    Theme,
}

#[derive(Clone, Copy)]
struct TextSpec {
    size: f64,
    weight: f64,
    kern: f64,
    mono: bool,
    align: NSTextAlignment,
}

impl TextSpec {
    fn font(self) -> Retained<NSFont> {
        if self.mono {
            NSFont::monospacedSystemFontOfSize_weight(self.size, self.weight)
        } else {
            NSFont::systemFontOfSize_weight(self.size, self.weight)
        }
    }
}

fn color_rgb(rgb: (u8, u8, u8)) -> Retained<NSColor> {
    NSColor::colorWithSRGBRed_green_blue_alpha(
        rgb.0 as f64 / 255.0,
        rgb.1 as f64 / 255.0,
        rgb.2 as f64 / 255.0,
        1.0,
    )
}

fn rect_td(parent_h: f64, x: f64, y_top: f64, w: f64, h: f64) -> NSRect {
    NSRect::new(NSPoint::new(x, parent_h - y_top - h), NSSize::new(w, h))
}

fn set_layer_box(
    view: &NSView,
    bg: Option<(u8, u8, u8)>,
    border: Option<((u8, u8, u8), f64)>,
    radius: f64,
) {
    view.setWantsLayer(true);
    if let Some(layer) = view.layer() {
        if let Some(c) = bg {
            let ns = color_rgb(c);
            let cg = ns.CGColor();
            layer.setBackgroundColor(Some(&cg));
        } else {
            layer.setBackgroundColor(None);
        }
        layer.setCornerRadius(radius);
        layer.setMasksToBounds(true);
        if let Some((bc, bw)) = border {
            let ns = color_rgb(bc);
            let cg = ns.CGColor();
            layer.setBorderColor(Some(&cg));
            layer.setBorderWidth(bw);
        } else {
            layer.setBorderWidth(0.0);
        }
    }
}

fn make_attributed(text: &str, spec: TextSpec, color: (u8, u8, u8)) -> Retained<NSAttributedString> {
    let font = spec.font();
    let fg = color_rgb(color);
    let kern = NSNumber::new_f64(spec.kern);
    let para = NSMutableParagraphStyle::new();
    para.setAlignment(spec.align);
    para.setLineBreakMode(NSLineBreakMode::ByTruncatingTail);

    let keys: [&NSString; 4] = unsafe {
        [
            NSFontAttributeName,
            NSForegroundColorAttributeName,
            NSKernAttributeName,
            NSParagraphStyleAttributeName,
        ]
    };
    let vals: [&AnyObject; 4] = [font.as_ref(), fg.as_ref(), kern.as_ref(), para.as_ref()];
    let attrs = NSDictionary::from_slices(&keys, &vals);
    unsafe {
        NSAttributedString::initWithString_attributes(
            NSAttributedString::alloc(),
            &NSString::from_str(text),
            Some(&attrs),
        )
    }
}

fn make_attributed_wrap(
    text: &str,
    spec: TextSpec,
    color: (u8, u8, u8),
    line_spacing: f64,
) -> Retained<NSAttributedString> {
    let font = spec.font();
    let fg = color_rgb(color);
    let kern = NSNumber::new_f64(spec.kern);
    let para = NSMutableParagraphStyle::new();
    para.setAlignment(spec.align);
    para.setLineBreakMode(NSLineBreakMode::ByWordWrapping);
    para.setLineSpacing(line_spacing);

    let keys: [&NSString; 4] = unsafe {
        [
            NSFontAttributeName,
            NSForegroundColorAttributeName,
            NSKernAttributeName,
            NSParagraphStyleAttributeName,
        ]
    };
    let vals: [&AnyObject; 4] = [font.as_ref(), fg.as_ref(), kern.as_ref(), para.as_ref()];
    let attrs = NSDictionary::from_slices(&keys, &vals);
    unsafe {
        NSAttributedString::initWithString_attributes(
            NSAttributedString::alloc(),
            &NSString::from_str(text),
            Some(&attrs),
        )
    }
}

fn make_text(
    mtm: MainThreadMarker,
    frame: NSRect,
    text: &str,
    spec: TextSpec,
    color: (u8, u8, u8),
) -> Retained<NSTextField> {
    let f = NSTextField::initWithFrame(NSTextField::alloc(mtm), frame);
    f.setEditable(false);
    f.setSelectable(false);
    f.setBordered(false);
    f.setBezeled(false);
    f.setDrawsBackground(false);
    f.setAttributedStringValue(&make_attributed(text, spec, color));
    f
}

fn set_text(lbl: &NSTextField, text: &str, spec: TextSpec, color: (u8, u8, u8)) {
    lbl.setAttributedStringValue(&make_attributed(text, spec, color));
}

fn add_box(
    mtm: MainThreadMarker,
    parent: &NSView,
    parent_h: f64,
    x: f64,
    y_top: f64,
    w: f64,
    h: f64,
    bg: (u8, u8, u8),
    border: Option<((u8, u8, u8), f64)>,
) -> Retained<NSView> {
    let v = NSView::initWithFrame(NSView::alloc(mtm), rect_td(parent_h, x, y_top, w, h));
    set_layer_box(&v, Some(bg), border, 0.0);
    parent.addSubview(&v);
    v
}

fn add_hline(mtm: MainThreadMarker, parent: &NSView, parent_h: f64, x: f64, y_top: f64, w: f64) -> Retained<NSView> {
    add_box(mtm, parent, parent_h, x, y_top, w, 1.0, COL_SEAM, None)
}

fn add_vline(mtm: MainThreadMarker, parent: &NSView, parent_h: f64, x: f64, y_top: f64, h: f64) -> Retained<NSView> {
    add_box(mtm, parent, parent_h, x, y_top, 1.0, h, COL_SEAM, None)
}

// ============================================================================
// CoreGraphics Helper Primitives (top-down coordinate system inside view)
// ============================================================================
fn cg_rgba(cg: &CGContext, rgb: (u8, u8, u8), a: f64, stroke: bool) {
    let r = rgb.0 as f64 / 255.0;
    let g = rgb.1 as f64 / 255.0;
    let b = rgb.2 as f64 / 255.0;
    if stroke {
        CGContext::set_rgb_stroke_color(Some(cg), r, g, b, a);
    } else {
        CGContext::set_rgb_fill_color(Some(cg), r, g, b, a);
    }
}

fn cg_poly(cg: &CGContext, h: f64, pts: &[(f64, f64)], close: bool) {
    if pts.is_empty() {
        return;
    }
    CGContext::begin_path(Some(cg));
    CGContext::move_to_point(Some(cg), pts[0].0, h - pts[0].1);
    for &(x, y) in &pts[1..] {
        CGContext::add_line_to_point(Some(cg), x, h - y);
    }
    if close {
        CGContext::close_path(Some(cg));
    }
}

fn cg_rect_td(h: f64, x: f64, y: f64, w: f64, rh: f64) -> CGRect {
    CGRect::new(CGPoint::new(x, h - y - rh), CGSize::new(w, rh))
}

fn cg_line_td(cg: &CGContext, h: f64, x1: f64, y1: f64, x2: f64, y2: f64) {
    CGContext::begin_path(Some(cg));
    CGContext::move_to_point(Some(cg), x1, h - y1);
    CGContext::add_line_to_point(Some(cg), x2, h - y2);
    CGContext::stroke_path(Some(cg));
}

// ============================================================================
// CameraStageView: Native 2x Retina Vector CAD Sony Camera Blueprint
// ============================================================================
struct StageCadIvars {
    body_id: RefCell<&'static str>,
    rail_mode: Cell<RailMode>,
    usb_connected: Cell<bool>,
    power_on: Cell<bool>,
    recording: Cell<bool>,
}

define_class!(
    #[unsafe(super(NSView))]
    #[thread_kind = MainThreadOnly]
    #[name = "VoidSonyCameraStageView"]
    #[ivars = StageCadIvars]
    struct CameraStageView;

    impl CameraStageView {
        #[unsafe(method(drawRect:))]
        fn draw_rect(&self, _dirty: NSRect) {
            let Some(ctx) = NSGraphicsContext::currentContext() else {
                return;
            };
            let cg = ctx.CGContext();
            let b = self.bounds();
            let w = b.size.width;
            let h = b.size.height;

            let spec = hw_spec(&self.ivars().body_id.borrow());
            let mode = self.ivars().rail_mode.get();
            let usb_conn = self.ivars().usb_connected.get();
            let pwr = self.ivars().power_on.get();
            let rec = self.ivars().recording.get();

            // 1. Deep darkroom backdrop + subtle 36px engineering grid
            cg_rgba(&cg, (5, 6, 9), 1.0, false);
            CGContext::fill_rect(Some(&cg), CGRect::new(CGPoint::new(0.0, 0.0), CGSize::new(w, h)));

            cg_rgba(&cg, COL_BLUE, 0.032, true);
            CGContext::set_line_width(Some(&cg), 1.0);
            let mut gx = 36.0;
            while gx < w {
                cg_line_td(&cg, h, gx + 0.5, 0.0, gx + 0.5, h);
                gx += 36.0;
            }
            let mut gy = 36.0;
            while gy < h {
                cg_line_td(&cg, h, 0.0, gy + 0.5, w, gy + 0.5);
                gy += 36.0;
            }

            // Rig origin in stage top-down coordinates
            let ox = RIG_X;
            let oy = RIG_Y;

            // 2. Strap lugs (left & right)
            let left_lug = [
                (ox + 20.0, oy + 114.0),
                (ox + 12.0, oy + 118.0),
                (ox + 12.0, oy + 138.0),
                (ox + 20.0, oy + 142.0),
            ];
            let right_lug = [
                (ox + 688.0, oy + 114.0),
                (ox + 696.0, oy + 118.0),
                (ox + 696.0, oy + 138.0),
                (ox + 688.0, oy + 142.0),
            ];
            for lug in [&left_lug, &right_lug] {
                cg_rgba(&cg, (11, 13, 19), 1.0, false);
                cg_poly(&cg, h, lug, true);
                CGContext::fill_path(Some(&cg));
                cg_rgba(&cg, (46, 53, 73), 1.0, true);
                CGContext::set_line_width(Some(&cg), 1.0);
                cg_poly(&cg, h, lug, false);
                CGContext::stroke_path(Some(&cg));
            }

            // 3. Left-edge USB-C port indicator (never clipped — x = ox + 12..ox + 20)
            let (usbc_edge, usbc_fill) = match mode {
                RailMode::Disconnected | RailMode::WrongUsbMode => (COL_BLUE, (26, 42, 70)),
                RailMode::Loading => (COL_BLUE, (38, 66, 114)),
                RailMode::Connected | RailMode::Done => (COL_SAGE, (20, 52, 44)),
                RailMode::Error => (COL_RED, COL_RED_BG),
            };
            let port_rect = cg_rect_td(h, ox + 12.0, oy + 244.0, 8.0, 58.0);
            cg_rgba(&cg, usbc_fill, 1.0, false);
            CGContext::fill_rect(Some(&cg), port_rect);
            cg_rgba(&cg, usbc_edge, 1.0, true);
            CGContext::set_line_width(Some(&cg), 1.2);
            CGContext::stroke_rect(Some(&cg), port_rect);

            // 4. Main Sony Magnesium-Alloy Body Silhouette
            let outer = [
                (ox + 20.0, oy + 88.0),
                (ox + 32.0, oy + 72.0),
                (ox + 208.0, oy + 72.0),
                (ox + 226.0, oy + 12.0),
                (ox + 240.0, oy + 6.0),
                (ox + 350.0, oy + 6.0),
                (ox + 364.0, oy + 12.0),
                (ox + 382.0, oy + 72.0),
                (ox + 672.0, oy + 72.0),
                (ox + 688.0, oy + 88.0),
                (ox + 688.0, oy + 480.0),
                (ox + 674.0, oy + 494.0),
                (ox + 34.0, oy + 494.0),
                (ox + 20.0, oy + 480.0),
            ];
            cg_rgba(&cg, (13, 15, 22), 1.0, false);
            cg_poly(&cg, h, &outer, true);
            CGContext::fill_path(Some(&cg));

            cg_rgba(&cg, (49, 56, 77), 1.0, true);
            CGContext::set_line_width(Some(&cg), 1.25);
            cg_poly(&cg, h, &outer, true);
            CGContext::stroke_path(Some(&cg));

            // Inner machining seam
            let inner = [
                (ox + 25.0, oy + 90.0),
                (ox + 36.0, oy + 77.0),
                (ox + 670.0, oy + 77.0),
                (ox + 683.0, oy + 90.0),
                (ox + 683.0, oy + 477.0),
                (ox + 671.0, oy + 489.0),
                (ox + 37.0, oy + 489.0),
                (ox + 25.0, oy + 477.0),
            ];
            cg_rgba(&cg, (26, 30, 43), 1.0, true);
            CGContext::set_line_width(Some(&cg), 1.0);
            cg_poly(&cg, h, &inner, true);
            CGContext::stroke_path(Some(&cg));

            // Top deck subtle bevel highlight
            cg_rgba(&cg, (255, 255, 255), 0.075, true);
            cg_line_td(&cg, h, ox + 36.0, oy + 73.5, ox + 668.0, oy + 73.5);

            // Clean left shoulder bevel detail on a7R V (no Drive/Focus dials)
            if !spec.has_left_dials {
                cg_rgba(&cg, (38, 44, 62), 1.0, true);
                cg_line_td(&cg, h, ox + 46.0, oy + 68.5, ox + 186.0, oy + 68.5);
                cg_rgba(&cg, (28, 32, 46), 1.0, true);
                cg_line_td(&cg, h, ox + 46.0, oy + 64.5, ox + 118.0, oy + 64.5);
            }

            // Sculpted Right Grip Contour (deep ergonomic scoop on a1 II & a7R V; sharper on a1)
            let grip_x = ox + 528.0;
            cg_rgba(&cg, (255, 255, 255), 0.015, false);
            if spec.id == "a1_400" {
                let g = [
                    (grip_x, oy + 78.0),
                    (ox + 670.0, oy + 78.0),
                    (ox + 682.0, oy + 90.0),
                    (ox + 682.0, oy + 476.0),
                    (ox + 670.0, oy + 488.0),
                    (grip_x, oy + 488.0),
                ];
                cg_poly(&cg, h, &g, true);
                CGContext::fill_path(Some(&cg));
                cg_rgba(&cg, (34, 40, 57), 1.0, true);
                cg_poly(&cg, h, &g, false);
                CGContext::stroke_path(Some(&cg));
            } else {
                let g = [
                    (grip_x, oy + 78.0),
                    (ox + 668.0, oy + 78.0),
                    (ox + 682.0, oy + 92.0),
                    (ox + 682.0, oy + 158.0),
                    (ox + 676.0, oy + 170.0),
                    (ox + 676.0, oy + 476.0),
                    (ox + 666.0, oy + 488.0),
                    (grip_x, oy + 488.0),
                ];
                cg_poly(&cg, h, &g, true);
                CGContext::fill_path(Some(&cg));
                cg_rgba(&cg, (34, 40, 57), 1.0, true);
                cg_poly(&cg, h, &g, false);
                CGContext::stroke_path(Some(&cg));
            }

            // 5. EVF Hot Shoe + Eyecup + Sapphire Finder Optical Lens + Diopter
            let hs = cg_rect_td(h, ox + 262.0, oy + 13.0, 66.0, 7.0);
            cg_rgba(&cg, (22, 26, 37), 1.0, false);
            CGContext::fill_rect(Some(&cg), hs);
            cg_rgba(&cg, (54, 61, 84), 1.0, true);
            CGContext::stroke_rect(Some(&cg), hs);
            cg_rgba(&cg, (71, 81, 109), 1.0, true);
            cg_line_td(&cg, h, ox + 286.0, oy + 16.5, ox + 304.0, oy + 16.5);

            let eyecup = [
                (ox + 254.0, oy + 27.0),
                (ox + 336.0, oy + 27.0),
                (ox + 340.0, oy + 31.0),
                (ox + 340.0, oy + 67.0),
                (ox + 336.0, oy + 71.0),
                (ox + 254.0, oy + 71.0),
                (ox + 250.0, oy + 67.0),
                (ox + 250.0, oy + 31.0),
            ];
            cg_rgba(&cg, (6, 7, 11), 1.0, false);
            cg_poly(&cg, h, &eyecup, true);
            CGContext::fill_path(Some(&cg));
            cg_rgba(&cg, (49, 56, 77), 1.0, true);
            cg_poly(&cg, h, &eyecup, true);
            CGContext::stroke_path(Some(&cg));

            // Inner EVF bezel + coated lens
            let evf_in = cg_rect_td(h, ox + 267.0, oy + 35.0, 56.0, 28.0);
            cg_rgba(&cg, (10, 14, 24), 1.0, false);
            CGContext::fill_rect(Some(&cg), evf_in);
            cg_rgba(&cg, (37, 44, 63), 1.0, true);
            CGContext::stroke_rect(Some(&cg), evf_in);

            let lens = cg_rect_td(h, ox + 274.0, oy + 40.0, 42.0, 18.0);
            cg_rgba(&cg, (22, 34, 58), 1.0, false);
            CGContext::fill_rect(Some(&cg), lens);
            cg_rgba(&cg, (48, 64, 98), 1.0, true);
            CGContext::stroke_rect(Some(&cg), lens);

            // Eye sensor & diopter wheel
            cg_rgba(&cg, (31, 37, 54), 1.0, false);
            CGContext::fill_rect(Some(&cg), cg_rect_td(h, ox + 288.0, oy + 29.0, 14.0, 3.0));
            let diop = cg_rect_td(h, ox + 340.0, oy + 41.0, 5.0, 16.0);
            cg_rgba(&cg, (20, 24, 36), 1.0, false);
            CGContext::fill_rect(Some(&cg), diop);
            cg_rgba(&cg, (44, 50, 69), 1.0, true);
            CGContext::stroke_rect(Some(&cg), diop);

            // 6. Recessed Monitor Cavity (480 x 364 outer bezel around 464 x 348 exact 4:3 LCD)
            let mon_outer = cg_rect_td(h, ox + MON_RX, oy + MON_RY, MON_W, MON_H);
            cg_rgba(&cg, (3, 3, 5), 1.0, false);
            CGContext::fill_rect(Some(&cg), mon_outer);
            cg_rgba(&cg, (42, 48, 66), 1.0, true);
            CGContext::set_line_width(Some(&cg), 1.0);
            CGContext::stroke_rect(Some(&cg), mon_outer);

            let mon_inner = cg_rect_td(h, ox + MON_RX + 7.0, oy + MON_RY + 7.0, LCD_W + 2.0, LCD_H + 2.0);
            cg_rgba(&cg, (26, 30, 42), 1.0, true);
            CGContext::stroke_rect(Some(&cg), mon_inner);

            // 4-axis vari-angle hinge notch on a1 II, a9 III & a7R V
            if spec.four_axis_hinge {
                cg_rgba(&cg, (58, 66, 90), 1.0, false);
                CGContext::fill_rect(Some(&cg), cg_rect_td(h, ox + MON_RX - 3.0, oy + MON_RY + 36.0, 2.0, MON_H - 72.0));
            }

            // 7. Circular Multi-Selector Joystick Housing (center at ox+574, oy+220, d=76)
            let joy_r = cg_rect_td(h, ox + 536.0, oy + 182.0, 76.0, 76.0);
            cg_rgba(&cg, (9, 11, 17), 1.0, false);
            CGContext::fill_ellipse_in_rect(Some(&cg), joy_r);
            cg_rgba(&cg, COL_CAD, 1.0, true);
            CGContext::set_line_width(Some(&cg), 1.0);
            CGContext::stroke_ellipse_in_rect(Some(&cg), joy_r);

            let joy_in = cg_rect_td(h, ox + 541.0, oy + 187.0, 66.0, 66.0);
            cg_rgba(&cg, (22, 26, 37), 1.0, true);
            CGContext::stroke_ellipse_in_rect(Some(&cg), joy_in);

            // 8. Circular Control Wheel Housing (center at ox+604, oy+332, d=116)
            let cw_r = cg_rect_td(h, ox + 546.0, oy + 274.0, 116.0, 116.0);
            cg_rgba(&cg, (18, 21, 31), 1.0, false);
            CGContext::fill_ellipse_in_rect(Some(&cg), cw_r);
            cg_rgba(&cg, COL_CAD_HI, 1.0, true);
            CGContext::set_line_width(Some(&cg), 1.15);
            CGContext::stroke_ellipse_in_rect(Some(&cg), cw_r);

            let cw_inner = cg_rect_td(h, ox + 557.0, oy + 285.0, 94.0, 94.0);
            cg_rgba(&cg, (11, 13, 20), 1.0, false);
            CGContext::fill_ellipse_in_rect(Some(&cg), cw_inner);
            cg_rgba(&cg, (32, 37, 52), 1.0, true);
            CGContext::set_line_width(Some(&cg), 1.0);
            CGContext::stroke_ellipse_in_rect(Some(&cg), cw_inner);

            // 9. Left I/O seam, bottom seam, access lamp LED, & C5 leader
            cg_rgba(&cg, (24, 28, 40), 1.0, true);
            cg_line_td(&cg, h, ox + 27.5, oy + 160.0, ox + 27.5, oy + 458.0);
            cg_line_td(&cg, h, ox + 34.0, oy + 488.5, ox + 672.0, oy + 488.5);

            let led_col = if !pwr {
                (38, 43, 58)
            } else if rec {
                COL_RED
            } else if mode == RailMode::Loading {
                COL_BLUE
            } else if usb_conn {
                COL_SAGE
            } else {
                (70, 130, 112)
            };
            cg_rgba(&cg, led_col, 1.0, false);
            CGContext::fill_ellipse_in_rect(Some(&cg), cg_rect_td(h, ox + 670.0, oy + 470.0, 5.0, 5.0));

            if spec.has_c5 {
                cg_rgba(&cg, COL_BLUE_BTN_EDGE, 1.0, true);
                cg_line_td(&cg, h, ox + 52.5, oy + 494.0, ox + 52.5, oy + 497.0);
            }
        }
    }
);

impl CameraStageView {
    fn new(mtm: MainThreadMarker, frame: NSRect) -> Retained<Self> {
        let this = Self::alloc(mtm).set_ivars(StageCadIvars {
            body_id: RefCell::new(DEFAULT_BODY_ID),
            rail_mode: Cell::new(RailMode::Disconnected),
            usb_connected: Cell::new(false),
            power_on: Cell::new(true),
            recording: Cell::new(false),
        });
        unsafe { msg_send![super(this), initWithFrame: frame] }
    }

    fn update_state(&self, body_id: &'static str, mode: RailMode, usb_conn: bool, pwr: bool, rec: bool) {
        *self.ivars().body_id.borrow_mut() = body_id;
        self.ivars().rail_mode.set(mode);
        self.ivars().usb_connected.set(usb_conn);
        self.ivars().power_on.set(pwr);
        self.ivars().recording.set(rec);
        self.setNeedsDisplay(true);
    }
}

// ============================================================================
// VoidButton: Tactile SpaceTime / CAD Button with Hover, Press, Pip & Guide Glow
// ============================================================================
struct VoidButtonIvars {
    tag: isize,
    style: Cell<BtnStyle>,
    spec: Cell<TextSpec>,
    active: Cell<bool>,
    highlighted: Cell<bool>, // USB guidance highlight (e.g. STILL or MENU)
    hovered: Cell<bool>,
    pressed: Cell<bool>,
    title: RefCell<String>,
    hint: RefCell<String>,
    label: RefCell<Option<Retained<NSTextField>>>,
    pip_view: RefCell<Option<Retained<NSView>>>,
    rec_dot: RefCell<Option<Retained<NSView>>>,
    target: RefCell<Option<Retained<AppController>>>,
}

define_class!(
    #[unsafe(super(NSView))]
    #[thread_kind = MainThreadOnly]
    #[name = "VoidSonyC2Button"]
    #[ivars = VoidButtonIvars]
    struct VoidButton;

    impl VoidButton {
        #[unsafe(method(mouseDownCanMoveWindow))]
        fn mouse_down_can_move_window(&self) -> bool {
            false
        }

        #[unsafe(method(updateTrackingAreas))]
        fn update_tracking_areas(&self) {
            let existing = self.trackingAreas();
            for i in 0..existing.count() {
                self.removeTrackingArea(&existing.objectAtIndex(i));
            }
            let opts = NSTrackingAreaOptions::MouseEnteredAndExited
                | NSTrackingAreaOptions::ActiveInKeyWindow
                | NSTrackingAreaOptions::InVisibleRect;
            let area = unsafe {
                NSTrackingArea::initWithRect_options_owner_userInfo(
                    NSTrackingArea::alloc(),
                    self.bounds(),
                    opts,
                    Some(self),
                    None,
                )
            };
            self.addTrackingArea(&area);
        }

        #[unsafe(method(drawRect:))]
        fn draw_rect(&self, _dirty: NSRect) {
            if self.ivars().style.get() != BtnStyle::HwDial {
                return;
            }
            // Subtle knurled metallic vertical grooves on camera dials
            let Some(ctx) = NSGraphicsContext::currentContext() else {
                return;
            };
            let cg = ctx.CGContext();
            let b = self.bounds();
            cg_rgba(&cg, (255, 255, 255), 0.055, true);
            CGContext::set_line_width(Some(&cg), 1.0);
            let mut x = 4.5;
            while x < b.size.width - 3.0 {
                CGContext::begin_path(Some(&cg));
                CGContext::move_to_point(Some(&cg), x, 2.0);
                CGContext::add_line_to_point(Some(&cg), x, b.size.height - 2.0);
                CGContext::stroke_path(Some(&cg));
                x += 4.0;
            }
        }

        #[unsafe(method(mouseEntered:))]
        fn mouse_entered(&self, _event: &NSEvent) {
            self.ivars().hovered.set(true);
            NSCursor::pointingHandCursor().set();
            self.refresh();
            let hint = self.ivars().hint.borrow().clone();
            if !hint.is_empty() {
                if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                    ctrl.set_footer_hint(&hint);
                }
            }
        }

        #[unsafe(method(mouseExited:))]
        fn mouse_exited(&self, _event: &NSEvent) {
            self.ivars().hovered.set(false);
            self.ivars().pressed.set(false);
            NSCursor::arrowCursor().set();
            self.refresh();
        }

        #[unsafe(method(mouseDown:))]
        fn mouse_down(&self, _event: &NSEvent) {
            self.ivars().pressed.set(true);
            self.refresh();
        }

        #[unsafe(method(mouseDragged:))]
        fn mouse_dragged(&self, event: &NSEvent) {
            let pt = self.convertPoint_fromView(event.locationInWindow(), None);
            let b = self.bounds();
            let inside = pt.x >= 0.0 && pt.x <= b.size.width && pt.y >= 0.0 && pt.y <= b.size.height;
            if self.ivars().pressed.get() != inside {
                self.ivars().pressed.set(inside);
                self.refresh();
            }
        }

        #[unsafe(method(mouseUp:))]
        fn mouse_up(&self, event: &NSEvent) {
            let was = self.ivars().pressed.get();
            self.ivars().pressed.set(false);
            self.refresh();
            let pt = self.convertPoint_fromView(event.locationInWindow(), None);
            let b = self.bounds();
            let inside = pt.x >= 0.0 && pt.x <= b.size.width && pt.y >= 0.0 && pt.y <= b.size.height;
            if was && inside {
                if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                    ctrl.handle_tag(self.ivars().tag, Some(self));
                }
            }
        }

        #[unsafe(method(scrollWheel:))]
        fn scroll_wheel(&self, event: &NSEvent) {
            let dy = event.scrollingDeltaY();
            if dy.abs() < 0.5 {
                return;
            }
            if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                ctrl.handle_dial_scroll(self.ivars().tag, dy > 0.0);
            }
        }
    }
);

impl VoidButton {
    #[allow(clippy::too_many_arguments)]
    fn new(
        mtm: MainThreadMarker,
        frame: NSRect,
        title: &str,
        hint: &str,
        tag: isize,
        style: BtnStyle,
        spec: TextSpec,
        target: &Retained<AppController>,
    ) -> Retained<Self> {
        let this = Self::alloc(mtm).set_ivars(VoidButtonIvars {
            tag,
            style: Cell::new(style),
            spec: Cell::new(spec),
            active: Cell::new(false),
            highlighted: Cell::new(false),
            hovered: Cell::new(false),
            pressed: Cell::new(false),
            title: RefCell::new(title.to_string()),
            hint: RefCell::new(hint.to_string()),
            label: RefCell::new(None),
            pip_view: RefCell::new(None),
            rec_dot: RefCell::new(None),
            target: RefCell::new(Some(target.clone())),
        });
        let btn: Retained<Self> = unsafe { msg_send![super(this), initWithFrame: frame] };

        let font = spec.font();
        let line_h = (font.ascender() - font.descender() + 2.0).ceil().min(frame.size.height);
        let ly = ((frame.size.height - line_h) * 0.5).floor();
        let pad_x = 2.0;
        let lbl = make_text(
            mtm,
            NSRect::new(
                NSPoint::new(pad_x, ly),
                NSSize::new((frame.size.width - pad_x * 2.0).max(4.0), line_h),
            ),
            title,
            spec,
            COL_INK_1,
        );
        btn.addSubview(&lbl);
        *btn.ivars().label.borrow_mut() = Some(lbl);

        // 5x5 pip dot for Ghost (Webcam)
        let pip = NSView::initWithFrame(
            NSView::alloc(mtm),
            NSRect::new(
                NSPoint::new(11.0, ((frame.size.height - 5.0) * 0.5).floor()),
                NSSize::new(5.0, 5.0),
            ),
        );
        pip.setHidden(true);
        btn.addSubview(&pip);
        *btn.ivars().pip_view.borrow_mut() = Some(pip);

        // 8x8 circular red dot for HwRecDot
        let rdot = NSView::initWithFrame(
            NSView::alloc(mtm),
            NSRect::new(
                NSPoint::new(((frame.size.width - 8.0) * 0.5).floor(), ((frame.size.height - 8.0) * 0.5).floor()),
                NSSize::new(8.0, 8.0),
            ),
        );
        set_layer_box(&rdot, Some(COL_RED), None, 4.0);
        rdot.setHidden(style != BtnStyle::HwRecDot);
        btn.addSubview(&rdot);
        *btn.ivars().rec_dot.borrow_mut() = Some(rdot);

        btn.updateTrackingAreas();
        btn.refresh();
        btn
    }

    fn set_style(&self, st: BtnStyle) {
        self.ivars().style.set(st);
        if let Some(rdot) = self.ivars().rec_dot.borrow().as_ref() {
            rdot.setHidden(st != BtnStyle::HwRecDot);
        }
        self.refresh();
    }

    fn set_title(&self, title: &str) {
        *self.ivars().title.borrow_mut() = title.to_string();
        self.refresh();
    }

    fn set_hint(&self, hint: &str) {
        *self.ivars().hint.borrow_mut() = hint.to_string();
    }

    fn set_active(&self, active: bool) {
        self.ivars().active.set(active);
        self.refresh();
    }

    fn set_highlighted(&self, hl: bool) {
        self.ivars().highlighted.set(hl);
        self.refresh();
    }

    fn set_pip(&self, color: Option<(u8, u8, u8)>) {
        if let Some(pip) = self.ivars().pip_view.borrow().as_ref() {
            if let Some(c) = color {
                set_layer_box(pip, Some(c), None, 0.0);
                pip.setHidden(false);
            } else {
                pip.setHidden(true);
            }
        }
    }

    fn refresh(&self) {
        let style = self.ivars().style.get();
        let active = self.ivars().active.get();
        let hl = self.ivars().highlighted.get();
        let hovered = self.ivars().hovered.get();
        let pressed = self.ivars().pressed.get();
        let b = self.bounds();

        let radius = match style {
            BtnStyle::HwCircle | BtnStyle::HwRecDot => (b.size.width.min(b.size.height) * 0.5).floor(),
            _ => 0.0,
        };

        let (bg, border, fg): (
            Option<(u8, u8, u8)>,
            Option<(u8, u8, u8)>,
            (u8, u8, u8),
        ) = match style {
            BtnStyle::Ghost => match (active, pressed, hovered) {
                (true, true, _) => (Some(COL_PRESS), Some(COL_BLUE), COL_INK_1),
                (true, false, _) => (Some(COL_BLUE_WASH), Some(COL_BLUE_BTN_EDGE), COL_BLUE),
                (false, true, _) => (Some(COL_PRESS), None, COL_INK_1),
                (false, false, true) => (Some(COL_HOVER), None, COL_INK_1),
                (false, false, false) => (None, None, COL_INK_2),
            },
            BtnStyle::Primary => match (pressed, hovered) {
                (true, _) => (Some(COL_BLUE_BTN_PRESS), Some(COL_BLUE_BTN_EDGE), COL_INK_1),
                (false, true) => (Some(COL_BLUE_BTN_HOVER), Some(COL_BLUE), (255, 255, 255)),
                (false, false) => (Some(COL_BLUE_BTN), Some(COL_BLUE_BTN_EDGE), COL_INK_1),
            },
            BtnStyle::Secondary => match (pressed, hovered) {
                (true, _) => (Some(COL_PRESS), Some(COL_BLUE), COL_INK_1),
                (false, true) => (Some(COL_HOVER), Some(COL_CAD_HI), COL_INK_1),
                (false, false) => (None, Some((42, 47, 64)), COL_INK_2),
            },
            BtnStyle::Link => {
                let c = if hovered { COL_INK_1 } else if active { COL_BLUE } else { COL_INK_3 };
                (None, None, c)
            }
            BtnStyle::HwRect | BtnStyle::HwDial => {
                if pressed {
                    (Some(COL_BLUE_BTN), Some(COL_BLUE), (255, 255, 255))
                } else if active {
                    if self.ivars().tag == TAG_CAM_AEL {
                        (Some(COL_AMBER_BG), Some(COL_AMBER), COL_AMBER)
                    } else if self.ivars().tag == TAG_CAM_TOP_SLOT1 || self.ivars().tag == TAG_CAM_SMQ {
                        (Some(COL_RED_BG), Some(COL_RED), (255, 160, 162))
                    } else {
                        (Some(COL_SAGE_BG), Some(COL_SAGE), COL_SAGE)
                    }
                } else if hl {
                    (Some((26, 44, 78)), Some(COL_BLUE), (255, 255, 255))
                } else if hovered {
                    (Some((29, 35, 50)), Some(COL_BLUE), COL_INK_1)
                } else {
                    (Some(COL_SURFACE), Some(COL_CAD), COL_INK_2)
                }
            }
            BtnStyle::HwCircle => {
                if pressed {
                    (Some(COL_BLUE_BTN), Some(COL_BLUE), (255, 255, 255))
                } else if hovered {
                    (Some((27, 35, 54)), Some(COL_BLUE), COL_INK_1)
                } else {
                    (Some((16, 19, 28)), Some(COL_CAD_HI), COL_INK_1)
                }
            }
            BtnStyle::HwRecDot => {
                if active {
                    (Some(COL_RED_BG), Some(COL_RED), COL_INK_1)
                } else if pressed {
                    (Some(COL_PRESS), Some(COL_RED), COL_INK_1)
                } else if hovered {
                    (Some((29, 35, 50)), Some(COL_BLUE), COL_INK_1)
                } else {
                    (Some(COL_SURFACE), Some(COL_CAD), COL_INK_2)
                }
            }
            BtnStyle::HwArrow => {
                let c = if pressed || hovered { COL_BLUE } else { COL_INK_2 };
                (None, None, c)
            }
        };

        set_layer_box(self, bg, border.map(|c| (c, 1.0)), radius);
        if let Some(lbl) = self.ivars().label.borrow().as_ref() {
            let t = self.ivars().title.borrow();
            lbl.setHidden(style == BtnStyle::HwRecDot || t.is_empty());
            set_text(lbl, &t, self.ivars().spec.get(), fg);
        }
        self.setNeedsDisplay(true);
    }
}

// ============================================================================
// Obsidian Instrument Dropdowns: Camera, Layout, Theme (Trigger + Menu + Scrim)
// ============================================================================
const MENU_PAD_Y: f64 = 5.0;
const MENU_ROW_H: f64 = 30.0;
const CAMERA_MENU_H: f64 = (BODY_CATALOG.len() as f64) * MENU_ROW_H + MENU_PAD_Y * 2.0;
const LAYOUT_MENU_H: f64 = (LAYOUT_COUNT as f64) * MENU_ROW_H + MENU_PAD_Y * 2.0;
const THEME_MENU_H: f64 = (THEME_COUNT as f64) * MENU_ROW_H + MENU_PAD_Y * 2.0;

const PAPER_THEME_IDX: usize = 3;
const VOID_PAPER_THEME_IDX: usize = 6;
const COL_PAPER_VERMILION: (u8, u8, u8) = (238, 51, 34); // #EE3322

fn draw_solid_dot(cg: &CGContext, view_h: f64, x: f64, y_top: f64, d: f64, color: (u8, u8, u8)) {
    let rect = cg_rect_td(view_h, x, y_top, d, d);
    cg_rgba(cg, color, 1.0, false);
    CGContext::fill_ellipse_in_rect(Some(cg), rect);
}

fn draw_theme_swatch_dot(cg: &CGContext, view_h: f64, x: f64, y_top: f64, d: f64, idx: usize) {
    let accent = THEME_ACCENTS[idx];
    let rect = cg_rect_td(view_h, x, y_top, d, d);
    if idx == VOID_PAPER_THEME_IDX {
        // Void Paper: matte obsidian circle with crisp 1 px vermilion rim (#EE3322)
        cg_rgba(cg, (17, 17, 17), 1.0, false);
        CGContext::fill_ellipse_in_rect(Some(cg), rect);
        cg_rgba(cg, COL_PAPER_VERMILION, 1.0, true);
        CGContext::set_line_width(Some(cg), 1.0);
        CGContext::stroke_ellipse_in_rect(Some(cg), rect);
        return;
    }
    cg_rgba(cg, accent, 1.0, false);
    CGContext::fill_ellipse_in_rect(Some(cg), rect);

    let luma_sum = accent.0 as u16 + accent.1 as u16 + accent.2 as u16;
    if idx == PAPER_THEME_IDX {
        // Matte daylight circle with crisp 1 px vermilion rim (#EE3322)
        cg_rgba(cg, COL_PAPER_VERMILION, 1.0, true);
        CGContext::set_line_width(Some(cg), 1.0);
        CGContext::stroke_ellipse_in_rect(Some(cg), rect);
    } else if luma_sum > 550 {
        // Crisp 1 px dark hairline ring around light monochrome swatches (e.g. Void)
        cg_rgba(cg, COL_CAD_HI, 0.9, true);
        CGContext::set_line_width(Some(cg), 1.0);
        CGContext::stroke_ellipse_in_rect(Some(cg), rect);
    }
}

fn configure_dropdown_menu_layer(v: &NSView) {
    v.setWantsLayer(true);
    if let Some(layer) = v.layer() {
        layer.setMasksToBounds(false);
        layer.setCornerRadius(0.0);
        let bg = color_rgb(COL_OBSIDIAN).CGColor();
        layer.setBackgroundColor(Some(&bg));
        let shadow = color_rgb((0, 0, 0)).CGColor();
        layer.setShadowColor(Some(&shadow));
        layer.setShadowOpacity(0.55);
        layer.setShadowRadius(12.0);
        layer.setShadowOffset(CGSize::new(0.0, -6.0));
    }
}

#[allow(clippy::too_many_arguments)]
fn draw_obsidian_trigger<F: FnOnce(&CGContext, f64, f64, f64, f64)>(
    cg: &CGContext,
    w: f64,
    h: f64,
    label: &str,
    divider_x: f64,
    dot_x: f64,
    draw_dot: F,
    value_text: &str,
    value_x: f64,
    hovered: bool,
    open: bool,
) {
    let cy = h * 0.5;

    // 1. Background fill (0 px corners)
    let fill_col = if open {
        COL_SURFACE
    } else if hovered {
        COL_HOVER
    } else {
        COL_OBSIDIAN
    };
    cg_rgba(cg, fill_col, 1.0, false);
    CGContext::fill_rect(Some(cg), CGRect::new(CGPoint::new(0.0, 0.0), CGSize::new(w, h)));

    // 2. Left label (10 pt medium, x = 10) + 1 px COL_SEAM divider
    let ui_spec = TextSpec {
        size: 10.0,
        weight: FW_MEDIUM,
        kern: 0.1,
        mono: false,
        align: NSTextAlignment::Left,
    };
    let ui_attr = make_attributed(label, ui_spec, COL_INK_3);
    let ui_sz = attr_size(&ui_attr);
    draw_attr_td(&ui_attr, h, 10.0, ((h - ui_sz.height) * 0.5).floor());

    cg_rgba(cg, COL_SEAM, 1.0, true);
    CGContext::set_line_width(Some(cg), 1.0);
    cg_line_td(cg, h, divider_x, 4.0, divider_x, h - 4.0);

    // 3. Middle 5 px dot + 11.5 pt medium value text
    draw_dot(cg, h, dot_x, cy - 2.5, 5.0);

    let name_spec = TextSpec {
        size: 11.5,
        weight: FW_MEDIUM,
        kern: -0.05,
        mono: false,
        align: NSTextAlignment::Left,
    };
    let name_attr = make_attributed(value_text, name_spec, COL_INK_1);
    let name_sz = attr_size(&name_attr);
    draw_attr_td(&name_attr, h, value_x, ((h - name_sz.height) * 0.5).floor());

    // 4. Right quiet vector chevron (x = w - 14, flipping when open)
    let cx = w - 14.0;
    cg_rgba(cg, if open || hovered { COL_INK_1 } else { COL_INK_2 }, 1.0, true);
    CGContext::set_line_width(Some(cg), 1.25);
    if open {
        cg_poly(cg, h, &[(cx - 3.2, cy + 1.4), (cx, cy - 1.8), (cx + 3.2, cy + 1.4)], false);
    } else {
        cg_poly(cg, h, &[(cx - 3.2, cy - 1.4), (cx, cy + 1.8), (cx + 3.2, cy - 1.4)], false);
    }
    CGContext::stroke_path(Some(cg));

    // 5. Crisp 1 px hairline border (0 px corners)
    let border_col = if open {
        COL_BLUE
    } else if hovered {
        COL_CAD_HI
    } else {
        COL_CAD
    };
    cg_rgba(cg, border_col, 1.0, true);
    CGContext::set_line_width(Some(cg), 1.0);
    CGContext::stroke_rect(Some(cg), cg_rect_td(h, 0.5, 0.5, w - 1.0, h - 1.0));
}

fn attr_size(attr: &NSAttributedString) -> NSSize {
    unsafe { msg_send![attr, size] }
}

fn draw_attr_td(attr: &NSAttributedString, view_h: f64, x: f64, y_top: f64) {
    let sz = attr_size(attr);
    let h_box = sz.height.ceil();
    let rect = NSRect::new(
        NSPoint::new(x, view_h - y_top - h_box),
        NSSize::new(sz.width.ceil() + 2.0, h_box),
    );
    unsafe {
        let _: () = msg_send![attr, drawInRect: rect];
    }
}

struct ThemeDropdownTriggerIvars {
    emu: Rc<RefCell<Emulator>>,
    target: RefCell<Option<Retained<AppController>>>,
    hovered: Cell<bool>,
    open: Cell<bool>,
}

define_class!(
    #[unsafe(super(NSView))]
    #[thread_kind = MainThreadOnly]
    #[name = "VoidSonyThemeDropdownTrigger"]
    #[ivars = ThemeDropdownTriggerIvars]
    struct ThemeDropdownTrigger;

    impl ThemeDropdownTrigger {
        #[unsafe(method(mouseDownCanMoveWindow))]
        fn mouse_down_can_move_window(&self) -> bool {
            false
        }

        #[unsafe(method(acceptsFirstMouse:))]
        fn accepts_first_mouse(&self, _event: Option<&NSEvent>) -> bool {
            true
        }

        #[unsafe(method(updateTrackingAreas))]
        fn update_tracking_areas(&self) {
            let existing = self.trackingAreas();
            for i in 0..existing.count() {
                self.removeTrackingArea(&existing.objectAtIndex(i));
            }
            let opts = NSTrackingAreaOptions::MouseEnteredAndExited
                | NSTrackingAreaOptions::ActiveInKeyWindow
                | NSTrackingAreaOptions::InVisibleRect;
            let area = unsafe {
                NSTrackingArea::initWithRect_options_owner_userInfo(
                    NSTrackingArea::alloc(),
                    self.bounds(),
                    opts,
                    Some(self),
                    None,
                )
            };
            self.addTrackingArea(&area);
        }

        #[unsafe(method(drawRect:))]
        fn draw_rect(&self, _dirty: NSRect) {
            let Some(ctx) = NSGraphicsContext::currentContext() else {
                return;
            };
            let cg = ctx.CGContext();
            let b = self.bounds();
            let cur = self.ivars().emu.borrow().theme_idx().clamp(0, THEME_COUNT - 1) as usize;
            draw_obsidian_trigger(
                &cg,
                b.size.width,
                b.size.height,
                "Theme:",
                55.5,
                65.0,
                |cg, vh, x, y, d| draw_theme_swatch_dot(cg, vh, x, y, d, cur),
                THEME_NAMES[cur],
                76.0,
                self.ivars().hovered.get(),
                self.ivars().open.get(),
            );
        }

        #[unsafe(method(mouseEntered:))]
        fn mouse_entered(&self, _event: &NSEvent) {
            self.ivars().hovered.set(true);
            NSCursor::pointingHandCursor().set();
            if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                ctrl.set_footer_hint("Choose camera UI style (T)");
            }
            self.setNeedsDisplay(true);
        }

        #[unsafe(method(mouseExited:))]
        fn mouse_exited(&self, _event: &NSEvent) {
            self.ivars().hovered.set(false);
            NSCursor::arrowCursor().set();
            self.setNeedsDisplay(true);
        }

        #[unsafe(method(mouseDown:))]
        fn mouse_down(&self, _event: &NSEvent) {
            if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                ctrl.toggle_theme_menu();
            }
        }
    }
);

impl ThemeDropdownTrigger {
    fn new(
        mtm: MainThreadMarker,
        frame: NSRect,
        emu: Rc<RefCell<Emulator>>,
        target: &Retained<AppController>,
    ) -> Retained<Self> {
        let this = Self::alloc(mtm).set_ivars(ThemeDropdownTriggerIvars {
            emu,
            target: RefCell::new(Some(target.clone())),
            hovered: Cell::new(false),
            open: Cell::new(false),
        });
        let v: Retained<Self> = unsafe { msg_send![super(this), initWithFrame: frame] };
        v.updateTrackingAreas();
        v
    }

    fn set_open(&self, open: bool) {
        self.ivars().open.set(open);
        self.setNeedsDisplay(true);
    }
}

struct DropdownScrimIvars {
    target: RefCell<Option<Retained<AppController>>>,
}

define_class!(
    #[unsafe(super(NSView))]
    #[thread_kind = MainThreadOnly]
    #[name = "VoidSonyDropdownScrim"]
    #[ivars = DropdownScrimIvars]
    struct DropdownScrim;

    impl DropdownScrim {
        #[unsafe(method(mouseDownCanMoveWindow))]
        fn mouse_down_can_move_window(&self) -> bool {
            false
        }

        #[unsafe(method(acceptsFirstMouse:))]
        fn accepts_first_mouse(&self, _event: Option<&NSEvent>) -> bool {
            true
        }

        #[unsafe(method(mouseDown:))]
        fn mouse_down(&self, event: &NSEvent) {
            if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                ctrl.handle_scrim_click(event);
            }
        }

        #[unsafe(method(rightMouseDown:))]
        fn right_mouse_down(&self, _event: &NSEvent) {
            if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                ctrl.close_all_menus();
            }
        }
    }
);

impl DropdownScrim {
    fn new(
        mtm: MainThreadMarker,
        frame: NSRect,
        target: &Retained<AppController>,
    ) -> Retained<Self> {
        let this = Self::alloc(mtm).set_ivars(DropdownScrimIvars {
            target: RefCell::new(Some(target.clone())),
        });
        let v: Retained<Self> = unsafe { msg_send![super(this), initWithFrame: frame] };
        v.setHidden(true);
        v
    }
}

struct CameraDropdownTriggerIvars {
    target: RefCell<Option<Retained<AppController>>>,
    hovered: Cell<bool>,
    open: Cell<bool>,
}

define_class!(
    #[unsafe(super(NSView))]
    #[thread_kind = MainThreadOnly]
    #[name = "VoidSonyCameraDropdownTrigger"]
    #[ivars = CameraDropdownTriggerIvars]
    struct CameraDropdownTrigger;

    impl CameraDropdownTrigger {
        #[unsafe(method(mouseDownCanMoveWindow))]
        fn mouse_down_can_move_window(&self) -> bool {
            false
        }

        #[unsafe(method(acceptsFirstMouse:))]
        fn accepts_first_mouse(&self, _event: Option<&NSEvent>) -> bool {
            true
        }

        #[unsafe(method(updateTrackingAreas))]
        fn update_tracking_areas(&self) {
            let existing = self.trackingAreas();
            for i in 0..existing.count() {
                self.removeTrackingArea(&existing.objectAtIndex(i));
            }
            let opts = NSTrackingAreaOptions::MouseEnteredAndExited
                | NSTrackingAreaOptions::ActiveInKeyWindow
                | NSTrackingAreaOptions::InVisibleRect;
            let area = unsafe {
                NSTrackingArea::initWithRect_options_owner_userInfo(
                    NSTrackingArea::alloc(),
                    self.bounds(),
                    opts,
                    Some(self),
                    None,
                )
            };
            self.addTrackingArea(&area);
        }

        #[unsafe(method(drawRect:))]
        fn draw_rect(&self, _dirty: NSRect) {
            let Some(ctx) = NSGraphicsContext::currentContext() else {
                return;
            };
            let cg = ctx.CGContext();
            let b = self.bounds();
            let body_id = self
                .ivars()
                .target
                .borrow()
                .as_ref()
                .map(|c| c.selected_body())
                .unwrap_or(DEFAULT_BODY_ID);
            let spec = hw_spec(body_id);
            let status_col = if spec.verified { COL_SAGE } else { COL_AMBER };
            draw_obsidian_trigger(
                &cg,
                b.size.width,
                b.size.height,
                "Camera:",
                60.5,
                70.0,
                |cg, vh, x, y, d| draw_solid_dot(cg, vh, x, y, d, status_col),
                spec.short,
                81.0,
                self.ivars().hovered.get(),
                self.ivars().open.get(),
            );
        }

        #[unsafe(method(mouseEntered:))]
        fn mouse_entered(&self, _event: &NSEvent) {
            self.ivars().hovered.set(true);
            NSCursor::pointingHandCursor().set();
            if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                ctrl.set_footer_hint("Choose Sony BIONZ XR camera body");
            }
            self.setNeedsDisplay(true);
        }

        #[unsafe(method(mouseExited:))]
        fn mouse_exited(&self, _event: &NSEvent) {
            self.ivars().hovered.set(false);
            NSCursor::arrowCursor().set();
            self.setNeedsDisplay(true);
        }

        #[unsafe(method(mouseDown:))]
        fn mouse_down(&self, _event: &NSEvent) {
            if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                ctrl.toggle_camera_menu();
            }
        }
    }
);

impl CameraDropdownTrigger {
    fn new(
        mtm: MainThreadMarker,
        frame: NSRect,
        target: &Retained<AppController>,
    ) -> Retained<Self> {
        let this = Self::alloc(mtm).set_ivars(CameraDropdownTriggerIvars {
            target: RefCell::new(Some(target.clone())),
            hovered: Cell::new(false),
            open: Cell::new(false),
        });
        let v: Retained<Self> = unsafe { msg_send![super(this), initWithFrame: frame] };
        v.updateTrackingAreas();
        v
    }

    fn set_open(&self, open: bool) {
        self.ivars().open.set(open);
        self.setNeedsDisplay(true);
    }
}

struct CameraDropdownMenuIvars {
    target: RefCell<Option<Retained<AppController>>>,
    hovered_row: Cell<Option<usize>>,
}

define_class!(
    #[unsafe(super(NSView))]
    #[thread_kind = MainThreadOnly]
    #[name = "VoidSonyCameraDropdownMenu"]
    #[ivars = CameraDropdownMenuIvars]
    struct CameraDropdownMenu;

    impl CameraDropdownMenu {
        #[unsafe(method(mouseDownCanMoveWindow))]
        fn mouse_down_can_move_window(&self) -> bool {
            false
        }

        #[unsafe(method(acceptsFirstMouse:))]
        fn accepts_first_mouse(&self, _event: Option<&NSEvent>) -> bool {
            true
        }

        #[unsafe(method(acceptsFirstResponder))]
        fn accepts_first_responder(&self) -> bool {
            true
        }

        #[unsafe(method(updateTrackingAreas))]
        fn update_tracking_areas(&self) {
            let existing = self.trackingAreas();
            for i in 0..existing.count() {
                self.removeTrackingArea(&existing.objectAtIndex(i));
            }
            let opts = NSTrackingAreaOptions::MouseEnteredAndExited
                | NSTrackingAreaOptions::MouseMoved
                | NSTrackingAreaOptions::ActiveInKeyWindow
                | NSTrackingAreaOptions::InVisibleRect;
            let area = unsafe {
                NSTrackingArea::initWithRect_options_owner_userInfo(
                    NSTrackingArea::alloc(),
                    self.bounds(),
                    opts,
                    Some(self),
                    None,
                )
            };
            self.addTrackingArea(&area);
        }

        #[unsafe(method(drawRect:))]
        fn draw_rect(&self, _dirty: NSRect) {
            let Some(ctx) = NSGraphicsContext::currentContext() else {
                return;
            };
            let cg = ctx.CGContext();
            let b = self.bounds();
            let w = b.size.width;
            let h = b.size.height;

            let cur_id = self
                .ivars()
                .target
                .borrow()
                .as_ref()
                .map(|c| c.selected_body())
                .unwrap_or(DEFAULT_BODY_ID);
            let hovered_row = self.ivars().hovered_row.get();

            // 1. Solid COL_OBSIDIAN background
            cg_rgba(&cg, COL_OBSIDIAN, 1.0, false);
            CGContext::fill_rect(Some(&cg), CGRect::new(CGPoint::new(0.0, 0.0), CGSize::new(w, h)));

            // 2. Camera rows (30 px each, 5 px top & bottom padding)
            let name_spec = TextSpec {
                size: 11.5,
                weight: FW_SEMIBOLD,
                kern: -0.05,
                mono: false,
                align: NSTextAlignment::Left,
            };
            let sub_spec = TextSpec {
                size: 10.0,
                weight: FW_REGULAR,
                kern: 0.0,
                mono: true,
                align: NSTextAlignment::Right,
            };

            for (row, spec) in BODY_CATALOG.iter().enumerate() {
                let ry = MENU_PAD_Y + (row as f64) * MENU_ROW_H;
                let rcy = ry + MENU_ROW_H * 0.5;
                let is_active = spec.id == cur_id;
                let is_hover = hovered_row == Some(row);
                let status_col = if spec.verified { COL_SAGE } else { COL_AMBER };

                if is_hover {
                    cg_rgba(&cg, COL_HOVER, 1.0, false);
                    CGContext::fill_rect(Some(&cg), cg_rect_td(h, 1.0, ry, w - 2.0, MENU_ROW_H));
                } else if is_active {
                    cg_rgba(&cg, COL_SURFACE, 1.0, false);
                    CGContext::fill_rect(Some(&cg), cg_rect_td(h, 1.0, ry, w - 2.0, MENU_ROW_H));
                }

                if is_active {
                    cg_rgba(&cg, status_col, 1.0, false);
                    CGContext::fill_rect(Some(&cg), cg_rect_td(h, 1.0, ry, 2.0, MENU_ROW_H));
                }

                draw_solid_dot(&cg, h, 14.0, rcy - 2.5, 5.0, status_col);

                let name_attr = make_attributed(spec.short, name_spec, COL_INK_1);
                let name_sz = attr_size(&name_attr);
                draw_attr_td(&name_attr, h, 26.0, (rcy - name_sz.height * 0.5).floor());

                let fw_short = spec.fw.trim_start_matches("Ver. ");
                let right_text = format!("{} · {}", spec.code, fw_short);
                let sub_col = if is_hover || is_active { COL_INK_2 } else { COL_INK_3 };
                let sub_attr = make_attributed(&right_text, sub_spec, sub_col);
                let sub_sz = attr_size(&sub_attr);
                draw_attr_td(
                    &sub_attr,
                    h,
                    (w - 14.0 - sub_sz.width).floor(),
                    (rcy - sub_sz.height * 0.5).floor(),
                );
            }

            // 3. Crisp 1 px COL_CAD_HI outer hairline (0 px corners)
            cg_rgba(&cg, COL_CAD_HI, 1.0, true);
            CGContext::set_line_width(Some(&cg), 1.0);
            CGContext::stroke_rect(Some(&cg), cg_rect_td(h, 0.5, 0.5, w - 1.0, h - 1.0));
        }

        #[unsafe(method(mouseEntered:))]
        fn mouse_entered(&self, event: &NSEvent) {
            NSCursor::pointingHandCursor().set();
            self.update_hover_row(event);
        }

        #[unsafe(method(mouseMoved:))]
        fn mouse_moved(&self, event: &NSEvent) {
            NSCursor::pointingHandCursor().set();
            self.update_hover_row(event);
        }

        #[unsafe(method(mouseExited:))]
        fn mouse_exited(&self, _event: &NSEvent) {
            self.ivars().hovered_row.set(None);
            NSCursor::arrowCursor().set();
            self.setNeedsDisplay(true);
        }

        #[unsafe(method(mouseDown:))]
        fn mouse_down(&self, event: &NSEvent) {
            self.update_hover_row(event);
        }

        #[unsafe(method(mouseDragged:))]
        fn mouse_dragged(&self, event: &NSEvent) {
            self.update_hover_row(event);
        }

        #[unsafe(method(mouseUp:))]
        fn mouse_up(&self, event: &NSEvent) {
            if let Some(row) = self.row_for_event(event) {
                if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                    let body = BODY_CATALOG[row];
                    ctrl.select_body(body.id);
                    ctrl.set_footer_hint(&format!("Camera: {} ({})", body.name, body.code));
                    ctrl.close_all_menus();
                }
            }
        }

        #[unsafe(method(keyDown:))]
        fn key_down(&self, event: &NSEvent) {
            let key_code = event.keyCode();
            let count = BODY_CATALOG.len();
            match key_code {
                53 => {
                    if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                        ctrl.close_all_menus();
                    }
                }
                126 => {
                    let cur = self.ivars().hovered_row.get().unwrap_or_else(|| {
                        self.ivars()
                            .target
                            .borrow()
                            .as_ref()
                            .map(|c| body_catalog_index(c.selected_body()))
                            .unwrap_or(0)
                    });
                    self.ivars().hovered_row.set(Some((cur + count - 1) % count));
                    self.setNeedsDisplay(true);
                }
                125 => {
                    let cur = self.ivars().hovered_row.get().unwrap_or_else(|| {
                        self.ivars()
                            .target
                            .borrow()
                            .as_ref()
                            .map(|c| body_catalog_index(c.selected_body()))
                            .unwrap_or(0)
                    });
                    self.ivars().hovered_row.set(Some((cur + 1) % count));
                    self.setNeedsDisplay(true);
                }
                36 | 76 => {
                    let row = self.ivars().hovered_row.get().unwrap_or_else(|| {
                        self.ivars()
                            .target
                            .borrow()
                            .as_ref()
                            .map(|c| body_catalog_index(c.selected_body()))
                            .unwrap_or(0)
                    });
                    if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                        let body = BODY_CATALOG[row];
                        ctrl.select_body(body.id);
                        ctrl.set_footer_hint(&format!("Camera: {} ({})", body.name, body.code));
                        ctrl.close_all_menus();
                    }
                }
                _ => {}
            }
        }
    }
);

impl CameraDropdownMenu {
    fn new(
        mtm: MainThreadMarker,
        frame: NSRect,
        target: &Retained<AppController>,
    ) -> Retained<Self> {
        let this = Self::alloc(mtm).set_ivars(CameraDropdownMenuIvars {
            target: RefCell::new(Some(target.clone())),
            hovered_row: Cell::new(None),
        });
        let v: Retained<Self> = unsafe { msg_send![super(this), initWithFrame: frame] };
        configure_dropdown_menu_layer(&v);
        v.setHidden(true);
        v.updateTrackingAreas();
        v
    }

    fn set_open(&self, open: bool) {
        self.ivars().hovered_row.set(None);
        self.setHidden(!open);
        if open {
            self.setNeedsDisplay(true);
        }
    }

    fn row_for_event(&self, event: &NSEvent) -> Option<usize> {
        let pt = self.convertPoint_fromView(event.locationInWindow(), None);
        let b = self.bounds();
        if pt.x < 0.0 || pt.x > b.size.width || pt.y < 0.0 || pt.y > b.size.height {
            return None;
        }
        let y_top = b.size.height - pt.y;
        let rel = y_top - MENU_PAD_Y;
        if rel < 0.0 || rel >= (BODY_CATALOG.len() as f64) * MENU_ROW_H {
            return None;
        }
        Some(((rel / MENU_ROW_H).floor() as usize).min(BODY_CATALOG.len() - 1))
    }

    fn update_hover_row(&self, event: &NSEvent) {
        let next = self.row_for_event(event);
        if self.ivars().hovered_row.get() != next {
            self.ivars().hovered_row.set(next);
            self.setNeedsDisplay(true);
        }
    }
}

struct LayoutDropdownTriggerIvars {
    emu: Rc<RefCell<Emulator>>,
    target: RefCell<Option<Retained<AppController>>>,
    hovered: Cell<bool>,
    open: Cell<bool>,
}

define_class!(
    #[unsafe(super(NSView))]
    #[thread_kind = MainThreadOnly]
    #[name = "VoidSonyLayoutDropdownTrigger"]
    #[ivars = LayoutDropdownTriggerIvars]
    struct LayoutDropdownTrigger;

    impl LayoutDropdownTrigger {
        #[unsafe(method(mouseDownCanMoveWindow))]
        fn mouse_down_can_move_window(&self) -> bool {
            false
        }

        #[unsafe(method(acceptsFirstMouse:))]
        fn accepts_first_mouse(&self, _event: Option<&NSEvent>) -> bool {
            true
        }

        #[unsafe(method(updateTrackingAreas))]
        fn update_tracking_areas(&self) {
            let existing = self.trackingAreas();
            for i in 0..existing.count() {
                self.removeTrackingArea(&existing.objectAtIndex(i));
            }
            let opts = NSTrackingAreaOptions::MouseEnteredAndExited
                | NSTrackingAreaOptions::ActiveInKeyWindow
                | NSTrackingAreaOptions::InVisibleRect;
            let area = unsafe {
                NSTrackingArea::initWithRect_options_owner_userInfo(
                    NSTrackingArea::alloc(),
                    self.bounds(),
                    opts,
                    Some(self),
                    None,
                )
            };
            self.addTrackingArea(&area);
        }

        #[unsafe(method(drawRect:))]
        fn draw_rect(&self, _dirty: NSRect) {
            let Some(ctx) = NSGraphicsContext::currentContext() else {
                return;
            };
            let cg = ctx.CGContext();
            let b = self.bounds();
            let cur = self.ivars().emu.borrow().layout_idx().clamp(0, LAYOUT_COUNT - 1) as usize;
            let accent = LAYOUT_ACCENTS[cur];
            draw_obsidian_trigger(
                &cg,
                b.size.width,
                b.size.height,
                "Layout:",
                57.5,
                66.5,
                |cg, vh, x, y, d| draw_solid_dot(cg, vh, x, y, d, accent),
                LAYOUT_NAMES[cur],
                77.5,
                self.ivars().hovered.get(),
                self.ivars().open.get(),
            );
        }

        #[unsafe(method(mouseEntered:))]
        fn mouse_entered(&self, _event: &NSEvent) {
            self.ivars().hovered.set(true);
            NSCursor::pointingHandCursor().set();
            if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                ctrl.set_footer_hint("Choose camera UI layout (L)");
            }
            self.setNeedsDisplay(true);
        }

        #[unsafe(method(mouseExited:))]
        fn mouse_exited(&self, _event: &NSEvent) {
            self.ivars().hovered.set(false);
            NSCursor::arrowCursor().set();
            self.setNeedsDisplay(true);
        }

        #[unsafe(method(mouseDown:))]
        fn mouse_down(&self, _event: &NSEvent) {
            if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                ctrl.toggle_layout_menu();
            }
        }
    }
);

impl LayoutDropdownTrigger {
    fn new(
        mtm: MainThreadMarker,
        frame: NSRect,
        emu: Rc<RefCell<Emulator>>,
        target: &Retained<AppController>,
    ) -> Retained<Self> {
        let this = Self::alloc(mtm).set_ivars(LayoutDropdownTriggerIvars {
            emu,
            target: RefCell::new(Some(target.clone())),
            hovered: Cell::new(false),
            open: Cell::new(false),
        });
        let v: Retained<Self> = unsafe { msg_send![super(this), initWithFrame: frame] };
        v.updateTrackingAreas();
        v
    }

    fn set_open(&self, open: bool) {
        self.ivars().open.set(open);
        self.setNeedsDisplay(true);
    }
}

struct LayoutDropdownMenuIvars {
    emu: Rc<RefCell<Emulator>>,
    target: RefCell<Option<Retained<AppController>>>,
    hovered_row: Cell<Option<i32>>,
}

define_class!(
    #[unsafe(super(NSView))]
    #[thread_kind = MainThreadOnly]
    #[name = "VoidSonyLayoutDropdownMenu"]
    #[ivars = LayoutDropdownMenuIvars]
    struct LayoutDropdownMenu;

    impl LayoutDropdownMenu {
        #[unsafe(method(mouseDownCanMoveWindow))]
        fn mouse_down_can_move_window(&self) -> bool {
            false
        }

        #[unsafe(method(acceptsFirstMouse:))]
        fn accepts_first_mouse(&self, _event: Option<&NSEvent>) -> bool {
            true
        }

        #[unsafe(method(acceptsFirstResponder))]
        fn accepts_first_responder(&self) -> bool {
            true
        }

        #[unsafe(method(updateTrackingAreas))]
        fn update_tracking_areas(&self) {
            let existing = self.trackingAreas();
            for i in 0..existing.count() {
                self.removeTrackingArea(&existing.objectAtIndex(i));
            }
            let opts = NSTrackingAreaOptions::MouseEnteredAndExited
                | NSTrackingAreaOptions::MouseMoved
                | NSTrackingAreaOptions::ActiveInKeyWindow
                | NSTrackingAreaOptions::InVisibleRect;
            let area = unsafe {
                NSTrackingArea::initWithRect_options_owner_userInfo(
                    NSTrackingArea::alloc(),
                    self.bounds(),
                    opts,
                    Some(self),
                    None,
                )
            };
            self.addTrackingArea(&area);
        }

        #[unsafe(method(drawRect:))]
        fn draw_rect(&self, _dirty: NSRect) {
            let Some(ctx) = NSGraphicsContext::currentContext() else {
                return;
            };
            let cg = ctx.CGContext();
            let b = self.bounds();
            let w = b.size.width;
            let h = b.size.height;

            let cur = self.ivars().emu.borrow().layout_idx().clamp(0, LAYOUT_COUNT - 1);
            let hovered_row = self.ivars().hovered_row.get();

            // 1. Solid COL_OBSIDIAN background
            cg_rgba(&cg, COL_OBSIDIAN, 1.0, false);
            CGContext::fill_rect(Some(&cg), CGRect::new(CGPoint::new(0.0, 0.0), CGSize::new(w, h)));

            // 2. Layout rows (30 px each, 5 px top & bottom padding)
            let name_spec = TextSpec {
                size: 11.5,
                weight: FW_SEMIBOLD,
                kern: -0.05,
                mono: false,
                align: NSTextAlignment::Left,
            };
            let sub_spec = TextSpec {
                size: 10.0,
                weight: FW_REGULAR,
                kern: 0.0,
                mono: false,
                align: NSTextAlignment::Right,
            };

            for row in 0..LAYOUT_COUNT {
                let ry = MENU_PAD_Y + (row as f64) * MENU_ROW_H;
                let rcy = ry + MENU_ROW_H * 0.5;
                let is_active = row == cur;
                let is_hover = hovered_row == Some(row);
                let accent = LAYOUT_ACCENTS[row as usize];

                if is_hover {
                    cg_rgba(&cg, COL_HOVER, 1.0, false);
                    CGContext::fill_rect(Some(&cg), cg_rect_td(h, 1.0, ry, w - 2.0, MENU_ROW_H));
                } else if is_active {
                    cg_rgba(&cg, COL_SURFACE, 1.0, false);
                    CGContext::fill_rect(Some(&cg), cg_rect_td(h, 1.0, ry, w - 2.0, MENU_ROW_H));
                }

                if is_active {
                    cg_rgba(&cg, accent, 1.0, false);
                    CGContext::fill_rect(Some(&cg), cg_rect_td(h, 1.0, ry, 2.0, MENU_ROW_H));
                }

                draw_solid_dot(&cg, h, 14.0, rcy - 2.5, 5.0, accent);

                let name_attr = make_attributed(LAYOUT_NAMES[row as usize], name_spec, COL_INK_1);
                let name_sz = attr_size(&name_attr);
                draw_attr_td(&name_attr, h, 26.0, (rcy - name_sz.height * 0.5).floor());

                let sub_col = if is_hover || is_active { COL_INK_2 } else { COL_INK_3 };
                let sub_attr = make_attributed(LAYOUT_SUBTITLES[row as usize], sub_spec, sub_col);
                let sub_sz = attr_size(&sub_attr);
                draw_attr_td(
                    &sub_attr,
                    h,
                    (w - 14.0 - sub_sz.width).floor(),
                    (rcy - sub_sz.height * 0.5).floor(),
                );
            }

            // 3. Crisp 1 px COL_CAD_HI outer hairline (0 px corners)
            cg_rgba(&cg, COL_CAD_HI, 1.0, true);
            CGContext::set_line_width(Some(&cg), 1.0);
            CGContext::stroke_rect(Some(&cg), cg_rect_td(h, 0.5, 0.5, w - 1.0, h - 1.0));
        }

        #[unsafe(method(mouseEntered:))]
        fn mouse_entered(&self, event: &NSEvent) {
            NSCursor::pointingHandCursor().set();
            self.update_hover_row(event);
        }

        #[unsafe(method(mouseMoved:))]
        fn mouse_moved(&self, event: &NSEvent) {
            NSCursor::pointingHandCursor().set();
            self.update_hover_row(event);
        }

        #[unsafe(method(mouseExited:))]
        fn mouse_exited(&self, _event: &NSEvent) {
            self.ivars().hovered_row.set(None);
            NSCursor::arrowCursor().set();
            self.setNeedsDisplay(true);
        }

        #[unsafe(method(mouseDown:))]
        fn mouse_down(&self, event: &NSEvent) {
            self.update_hover_row(event);
        }

        #[unsafe(method(mouseDragged:))]
        fn mouse_dragged(&self, event: &NSEvent) {
            self.update_hover_row(event);
        }

        #[unsafe(method(mouseUp:))]
        fn mouse_up(&self, event: &NSEvent) {
            if let Some(row) = self.row_for_event(event) {
                if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                    ctrl.select_layout(row);
                }
            }
        }

        #[unsafe(method(keyDown:))]
        fn key_down(&self, event: &NSEvent) {
            let key_code = event.keyCode();
            match key_code {
                53 => {
                    if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                        ctrl.close_all_menus();
                    }
                }
                126 => {
                    let cur = self.ivars().hovered_row.get().unwrap_or_else(|| {
                        self.ivars().emu.borrow().layout_idx().clamp(0, LAYOUT_COUNT - 1)
                    });
                    self.ivars().hovered_row.set(Some((cur - 1).rem_euclid(LAYOUT_COUNT)));
                    self.setNeedsDisplay(true);
                }
                125 => {
                    let cur = self.ivars().hovered_row.get().unwrap_or_else(|| {
                        self.ivars().emu.borrow().layout_idx().clamp(0, LAYOUT_COUNT - 1)
                    });
                    self.ivars().hovered_row.set(Some((cur + 1) % LAYOUT_COUNT));
                    self.setNeedsDisplay(true);
                }
                36 | 76 => {
                    let row = self.ivars().hovered_row.get().unwrap_or_else(|| {
                        self.ivars().emu.borrow().layout_idx().clamp(0, LAYOUT_COUNT - 1)
                    });
                    if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                        ctrl.select_layout(row);
                    }
                }
                37 => {
                    let shift = (event.modifierFlags().0 & (1 << 17)) != 0;
                    if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                        ctrl.step_layout(if shift { -1 } else { 1 });
                    }
                }
                _ => {}
            }
        }
    }
);

impl LayoutDropdownMenu {
    fn new(
        mtm: MainThreadMarker,
        frame: NSRect,
        emu: Rc<RefCell<Emulator>>,
        target: &Retained<AppController>,
    ) -> Retained<Self> {
        let this = Self::alloc(mtm).set_ivars(LayoutDropdownMenuIvars {
            emu,
            target: RefCell::new(Some(target.clone())),
            hovered_row: Cell::new(None),
        });
        let v: Retained<Self> = unsafe { msg_send![super(this), initWithFrame: frame] };
        configure_dropdown_menu_layer(&v);
        v.setHidden(true);
        v.updateTrackingAreas();
        v
    }

    fn set_open(&self, open: bool) {
        self.ivars().hovered_row.set(None);
        self.setHidden(!open);
        if open {
            self.setNeedsDisplay(true);
        }
    }

    fn row_for_event(&self, event: &NSEvent) -> Option<i32> {
        let pt = self.convertPoint_fromView(event.locationInWindow(), None);
        let b = self.bounds();
        if pt.x < 0.0 || pt.x > b.size.width || pt.y < 0.0 || pt.y > b.size.height {
            return None;
        }
        let y_top = b.size.height - pt.y;
        let rel = y_top - MENU_PAD_Y;
        if rel < 0.0 || rel >= (LAYOUT_COUNT as f64) * MENU_ROW_H {
            return None;
        }
        Some(((rel / MENU_ROW_H).floor() as i32).clamp(0, LAYOUT_COUNT - 1))
    }

    fn update_hover_row(&self, event: &NSEvent) {
        let next = self.row_for_event(event);
        if self.ivars().hovered_row.get() != next {
            self.ivars().hovered_row.set(next);
            self.setNeedsDisplay(true);
        }
    }
}

struct ThemeDropdownMenuIvars {
    emu: Rc<RefCell<Emulator>>,
    target: RefCell<Option<Retained<AppController>>>,
    hovered_row: Cell<Option<i32>>,
}

define_class!(
    #[unsafe(super(NSView))]
    #[thread_kind = MainThreadOnly]
    #[name = "VoidSonyThemeDropdownMenu"]
    #[ivars = ThemeDropdownMenuIvars]
    struct ThemeDropdownMenu;

    impl ThemeDropdownMenu {
        #[unsafe(method(mouseDownCanMoveWindow))]
        fn mouse_down_can_move_window(&self) -> bool {
            false
        }

        #[unsafe(method(acceptsFirstMouse:))]
        fn accepts_first_mouse(&self, _event: Option<&NSEvent>) -> bool {
            true
        }

        #[unsafe(method(acceptsFirstResponder))]
        fn accepts_first_responder(&self) -> bool {
            true
        }

        #[unsafe(method(updateTrackingAreas))]
        fn update_tracking_areas(&self) {
            let existing = self.trackingAreas();
            for i in 0..existing.count() {
                self.removeTrackingArea(&existing.objectAtIndex(i));
            }
            let opts = NSTrackingAreaOptions::MouseEnteredAndExited
                | NSTrackingAreaOptions::MouseMoved
                | NSTrackingAreaOptions::ActiveInKeyWindow
                | NSTrackingAreaOptions::InVisibleRect;
            let area = unsafe {
                NSTrackingArea::initWithRect_options_owner_userInfo(
                    NSTrackingArea::alloc(),
                    self.bounds(),
                    opts,
                    Some(self),
                    None,
                )
            };
            self.addTrackingArea(&area);
        }

        #[unsafe(method(drawRect:))]
        fn draw_rect(&self, _dirty: NSRect) {
            let Some(ctx) = NSGraphicsContext::currentContext() else {
                return;
            };
            let cg = ctx.CGContext();
            let b = self.bounds();
            let w = b.size.width;
            let h = b.size.height;

            let cur = self.ivars().emu.borrow().theme_idx().clamp(0, THEME_COUNT - 1);
            let hovered_row = self.ivars().hovered_row.get();

            // 1. Solid COL_OBSIDIAN background
            cg_rgba(&cg, COL_OBSIDIAN, 1.0, false);
            CGContext::fill_rect(Some(&cg), CGRect::new(CGPoint::new(0.0, 0.0), CGSize::new(w, h)));

            // 2. Style rows (30 px each, 5 px top & bottom padding)
            let name_spec = TextSpec {
                size: 11.5,
                weight: FW_SEMIBOLD,
                kern: -0.05,
                mono: false,
                align: NSTextAlignment::Left,
            };
            let sub_spec = TextSpec {
                size: 10.0,
                weight: FW_REGULAR,
                kern: 0.0,
                mono: false,
                align: NSTextAlignment::Right,
            };

            for row in 0..THEME_COUNT {
                let ry = MENU_PAD_Y + (row as f64) * MENU_ROW_H;
                let rcy = ry + MENU_ROW_H * 0.5;
                let is_active = row == cur;
                let is_hover = hovered_row == Some(row);
                let accent = THEME_ACCENTS[row as usize];

                if is_hover {
                    cg_rgba(&cg, COL_HOVER, 1.0, false);
                    CGContext::fill_rect(Some(&cg), cg_rect_td(h, 1.0, ry, w - 2.0, MENU_ROW_H));
                } else if is_active {
                    cg_rgba(&cg, COL_SURFACE, 1.0, false);
                    CGContext::fill_rect(Some(&cg), cg_rect_td(h, 1.0, ry, w - 2.0, MENU_ROW_H));
                }

                if is_active {
                    cg_rgba(&cg, accent, 1.0, false);
                    CGContext::fill_rect(Some(&cg), cg_rect_td(h, 1.0, ry, 2.0, MENU_ROW_H));
                }

                // 5 px colored dot (with vermilion rim for Paper & crisp hairline for light dots)
                draw_theme_swatch_dot(&cg, h, 14.0, rcy - 2.5, 5.0, row as usize);

                // Left 11.5 pt semibold name
                let name_attr = make_attributed(THEME_NAMES[row as usize], name_spec, COL_INK_1);
                let name_sz = attr_size(&name_attr);
                draw_attr_td(&name_attr, h, 26.0, (rcy - name_sz.height * 0.5).floor());

                // Right quiet 10 pt subtitle
                let sub_col = if is_hover || is_active { COL_INK_2 } else { COL_INK_3 };
                let sub_attr = make_attributed(THEME_SUBTITLES[row as usize], sub_spec, sub_col);
                let sub_sz = attr_size(&sub_attr);
                draw_attr_td(
                    &sub_attr,
                    h,
                    (w - 14.0 - sub_sz.width).floor(),
                    (rcy - sub_sz.height * 0.5).floor(),
                );
            }

            // 3. Crisp 1 px COL_CAD_HI outer hairline (0 px corners)
            cg_rgba(&cg, COL_CAD_HI, 1.0, true);
            CGContext::set_line_width(Some(&cg), 1.0);
            CGContext::stroke_rect(Some(&cg), cg_rect_td(h, 0.5, 0.5, w - 1.0, h - 1.0));
        }

        #[unsafe(method(mouseEntered:))]
        fn mouse_entered(&self, event: &NSEvent) {
            NSCursor::pointingHandCursor().set();
            self.update_hover_row(event);
        }

        #[unsafe(method(mouseMoved:))]
        fn mouse_moved(&self, event: &NSEvent) {
            NSCursor::pointingHandCursor().set();
            self.update_hover_row(event);
        }

        #[unsafe(method(mouseExited:))]
        fn mouse_exited(&self, _event: &NSEvent) {
            self.ivars().hovered_row.set(None);
            NSCursor::arrowCursor().set();
            self.setNeedsDisplay(true);
        }

        #[unsafe(method(mouseDown:))]
        fn mouse_down(&self, event: &NSEvent) {
            self.update_hover_row(event);
        }

        #[unsafe(method(mouseDragged:))]
        fn mouse_dragged(&self, event: &NSEvent) {
            self.update_hover_row(event);
        }

        #[unsafe(method(mouseUp:))]
        fn mouse_up(&self, event: &NSEvent) {
            if let Some(row) = self.row_for_event(event) {
                if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                    ctrl.select_theme(row);
                }
            }
        }

        #[unsafe(method(keyDown:))]
        fn key_down(&self, event: &NSEvent) {
            let key_code = event.keyCode();
            match key_code {
                53 => {
                    if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                        ctrl.close_all_menus();
                    }
                }
                126 => {
                    let cur = self.ivars().hovered_row.get().unwrap_or_else(|| {
                        self.ivars().emu.borrow().theme_idx().clamp(0, THEME_COUNT - 1)
                    });
                    self.ivars().hovered_row.set(Some((cur - 1).rem_euclid(THEME_COUNT)));
                    self.setNeedsDisplay(true);
                }
                125 => {
                    let cur = self.ivars().hovered_row.get().unwrap_or_else(|| {
                        self.ivars().emu.borrow().theme_idx().clamp(0, THEME_COUNT - 1)
                    });
                    self.ivars().hovered_row.set(Some((cur + 1) % THEME_COUNT));
                    self.setNeedsDisplay(true);
                }
                36 | 76 => {
                    let row = self.ivars().hovered_row.get().unwrap_or_else(|| {
                        self.ivars().emu.borrow().theme_idx().clamp(0, THEME_COUNT - 1)
                    });
                    if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                        ctrl.select_theme(row);
                    }
                }
                17 => {
                    let shift = (event.modifierFlags().0 & (1 << 17)) != 0;
                    if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                        ctrl.step_theme(if shift { -1 } else { 1 });
                    }
                }
                _ => {}
            }
        }
    }
);

impl ThemeDropdownMenu {
    fn new(
        mtm: MainThreadMarker,
        frame: NSRect,
        emu: Rc<RefCell<Emulator>>,
        target: &Retained<AppController>,
    ) -> Retained<Self> {
        let this = Self::alloc(mtm).set_ivars(ThemeDropdownMenuIvars {
            emu,
            target: RefCell::new(Some(target.clone())),
            hovered_row: Cell::new(None),
        });
        let v: Retained<Self> = unsafe { msg_send![super(this), initWithFrame: frame] };
        configure_dropdown_menu_layer(&v);
        v.setHidden(true);
        v.updateTrackingAreas();
        v
    }

    fn set_open(&self, open: bool) {
        self.ivars().hovered_row.set(None);
        self.setHidden(!open);
        if open {
            self.setNeedsDisplay(true);
        }
    }

    fn row_for_event(&self, event: &NSEvent) -> Option<i32> {
        let pt = self.convertPoint_fromView(event.locationInWindow(), None);
        let b = self.bounds();
        if pt.x < 0.0 || pt.x > b.size.width || pt.y < 0.0 || pt.y > b.size.height {
            return None;
        }
        let y_top = b.size.height - pt.y;
        let rel = y_top - MENU_PAD_Y;
        if rel < 0.0 || rel >= (THEME_COUNT as f64) * MENU_ROW_H {
            return None;
        }
        Some(((rel / MENU_ROW_H).floor() as i32).clamp(0, THEME_COUNT - 1))
    }

    fn update_hover_row(&self, event: &NSEvent) {
        let next = self.row_for_event(event);
        if self.ivars().hovered_row.get() != next {
            self.ivars().hovered_row.set(next);
            self.setNeedsDisplay(true);
        }
    }
}

// ============================================================================
// LcdView: Real 640x480 C99 VoidSony Framebuffer (Mounted at Exact 464x348 4:3)
// ============================================================================
struct LcdIvars {
    emu: Rc<RefCell<Emulator>>,
    interacted: Rc<Cell<bool>>,
    log_label: RefCell<Option<Retained<NSTextField>>>,
    target: RefCell<Option<Retained<AppController>>>,
    loading_overlay: Cell<bool>,
}

define_class!(
    #[unsafe(super(NSView))]
    #[thread_kind = MainThreadOnly]
    #[name = "VoidSonyC2LcdView"]
    #[ivars = LcdIvars]
    struct LcdView;

    impl LcdView {
        #[unsafe(method(mouseDownCanMoveWindow))]
        fn mouse_down_can_move_window(&self) -> bool {
            false
        }

        #[unsafe(method(acceptsFirstMouse:))]
        fn accepts_first_mouse(&self, _event: Option<&NSEvent>) -> bool {
            true
        }

        #[unsafe(method(acceptsFirstResponder))]
        fn accepts_first_responder(&self) -> bool {
            true
        }

        #[unsafe(method(updateTrackingAreas))]
        fn update_tracking_areas(&self) {
            let existing = self.trackingAreas();
            for i in 0..existing.count() {
                self.removeTrackingArea(&existing.objectAtIndex(i));
            }
            let opts = NSTrackingAreaOptions::MouseMoved
                | NSTrackingAreaOptions::MouseEnteredAndExited
                | NSTrackingAreaOptions::ActiveInKeyWindow
                | NSTrackingAreaOptions::InVisibleRect;
            let area = unsafe {
                NSTrackingArea::initWithRect_options_owner_userInfo(
                    NSTrackingArea::alloc(),
                    self.bounds(),
                    opts,
                    Some(self),
                    None,
                )
            };
            self.addTrackingArea(&area);
        }

        #[unsafe(method(drawRect:))]
        fn draw_rect(&self, _dirty: NSRect) {
            let Some(ctx) = NSGraphicsContext::currentContext() else {
                return;
            };
            let cg = ctx.CGContext();
            let b = self.bounds();
            let rect = CGRect::new(
                CGPoint::new(b.origin.x, b.origin.y),
                CGSize::new(b.size.width, b.size.height),
            );

            let mut emu = self.ivars().emu.borrow_mut();
            let rgba = emu.render_rgba();
            let data = CFData::from_bytes(rgba);
            let Some(provider) = CGDataProvider::with_cf_data(Some(&data)) else {
                return;
            };
            let space = CGColorSpace::new_device_rgb();
            let bitmap_info = CGBitmapInfo(CGImageAlphaInfo::PremultipliedLast.0);
            let img = unsafe {
                CGImage::new(
                    EMU_WIDTH,
                    EMU_HEIGHT,
                    8,
                    32,
                    EMU_WIDTH * 4,
                    space.as_deref(),
                    bitmap_info,
                    Some(&provider),
                    std::ptr::null(),
                    true,
                    CGColorRenderingIntent::RenderingIntentDefault,
                )
            };
            if let Some(img) = img {
                CGContext::draw_image(Some(&cg), rect, Some(&img));
            }

            if self.ivars().loading_overlay.get() {
                cg_rgba(&cg, (5, 7, 12), 0.86, false);
                CGContext::fill_rect(Some(&cg), rect);
                let bar_w = 180.0;
                let bx = (b.size.width - bar_w) * 0.5;
                let by = b.size.height * 0.5;
                cg_rgba(&cg, (28, 34, 50), 1.0, false);
                CGContext::fill_rect(Some(&cg), CGRect::new(CGPoint::new(bx, by), CGSize::new(bar_w, 2.0)));
                cg_rgba(&cg, COL_BLUE, 1.0, false);
                CGContext::fill_rect(Some(&cg), CGRect::new(CGPoint::new(bx, by), CGSize::new(bar_w * 0.65, 2.0)));
            }
        }

        #[unsafe(method(mouseMoved:))]
        fn mouse_moved(&self, event: &NSEvent) {
            let (x, y) = self.event_to_lcd(event);
            let kind = self.ivars().emu.borrow_mut().hover_test(x, y);
            match kind {
                1 => NSCursor::pointingHandCursor().set(),
                2 => NSCursor::openHandCursor().set(),
                3 => NSCursor::crosshairCursor().set(),
                _ => NSCursor::arrowCursor().set(),
            }
            self.setNeedsDisplay(true);
        }

        #[unsafe(method(mouseExited:))]
        fn mouse_exited(&self, _event: &NSEvent) {
            NSCursor::arrowCursor().set();
        }

        #[unsafe(method(mouseDown:))]
        fn mouse_down(&self, event: &NSEvent) {
            if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                ctrl.close_all_menus();
            }
            self.ivars().interacted.set(true);
            if let Some(win) = self.window() {
                win.makeFirstResponder(Some(self));
            }
            let (x, y) = self.event_to_lcd(event);
            self.ivars().emu.borrow_mut().touch_down(x, y);
            self.sync_emu_log();
            self.setNeedsDisplay(true);
        }

        #[unsafe(method(mouseDragged:))]
        fn mouse_dragged(&self, event: &NSEvent) {
            let (x, y) = self.event_to_lcd(event);
            self.ivars().emu.borrow_mut().touch_move(x, y);
            self.sync_emu_log();
            self.setNeedsDisplay(true);
        }

        #[unsafe(method(mouseUp:))]
        fn mouse_up(&self, event: &NSEvent) {
            let (x, y) = self.event_to_lcd(event);
            self.ivars().emu.borrow_mut().touch_up(x, y);
            self.sync_emu_log();
            self.setNeedsDisplay(true);
        }

        #[unsafe(method(scrollWheel:))]
        fn scroll_wheel(&self, event: &NSEvent) {
            let dy = event.scrollingDeltaY();
            if dy.abs() < 0.5 {
                return;
            }
            let shift = (event.modifierFlags().0 & (1 << 17)) != 0;
            let evt = match (shift, dy > 0.0) {
                (false, true) => HuiEvt::DialFrontCw,
                (false, false) => HuiEvt::DialFrontCcw,
                (true, true) => HuiEvt::DialRearCw,
                (true, false) => HuiEvt::DialRearCcw,
            };
            self.ivars().emu.borrow_mut().send(evt);
            self.sync_emu_log();
            self.setNeedsDisplay(true);
        }

        #[unsafe(method(keyDown:))]
        fn key_down(&self, event: &NSEvent) {
            let key_code = event.keyCode();
            if key_code == 53 {
                if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                    if ctrl.is_any_menu_open() {
                        ctrl.close_all_menus();
                        return;
                    }
                }
            }
            self.ivars().interacted.set(true);
            {
                let mut emu = self.ivars().emu.borrow_mut();
                match key_code {
                    126 => emu.send(HuiEvt::BtnUp),
                    125 => emu.send(HuiEvt::BtnDown),
                    123 => emu.send(HuiEvt::BtnLeft),
                    124 => emu.send(HuiEvt::BtnRight),
                    36 | 76 => emu.send(HuiEvt::BtnCenter),
                    51 | 53 => emu.send(HuiEvt::BtnTrash),
                    46 => emu.send(HuiEvt::BtnMenu),
                    49 => emu.shutter_full(),
                    33 => emu.send(HuiEvt::DialFrontCcw),
                    30 => emu.send(HuiEvt::DialFrontCw),
                    27 => emu.send(HuiEvt::DialRearCcw),
                    24 => emu.send(HuiEvt::DialRearCw),
                    18 => emu.c_btn(1),
                    19 => emu.c_btn(2),
                    20 => emu.c_btn(3),
                    21 => emu.c_btn(4),
                    23 => emu.c_btn(5),
                    34 => emu.send(HuiEvt::BtnDisp),
                    3 => emu.send(HuiEvt::BtnFn),
                    9 => emu.playback(),
                    5 => emu.open_find(),
                    15 => emu.open_profiles(),
                    17 => {
                        let shift = (event.modifierFlags().0 & (1 << 17)) != 0;
                        emu.step_theme(if shift { -1 } else { 1 });
                    }
                    37 => {
                        let shift = (event.modifierFlags().0 & (1 << 17)) != 0;
                        emu.step_layout(if shift { -1 } else { 1 });
                    }
                    1 => emu.send(HuiEvt::SpeedShutter),
                    0 => emu.send(HuiEvt::SpeedAperture),
                    14 => emu.send(HuiEvt::SpeedEv),
                    13 => emu.send(HuiEvt::SpeedWb),
                    _ => return,
                }
            }
            if key_code == 17 {
                if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                    ctrl.sync_theme_ui();
                }
            } else if key_code == 37 {
                if let Some(ctrl) = self.ivars().target.borrow().as_ref() {
                    let idx = self.ivars().emu.borrow().layout_idx().clamp(0, LAYOUT_COUNT - 1) as usize;
                    ctrl.set_footer_hint(&format!("UI Layout: {}", LAYOUT_NAMES[idx]));
                    ctrl.sync_layout_ui();
                }
            }
            self.sync_emu_log();
            self.setNeedsDisplay(true);
        }
    }
);

impl LcdView {
    fn new(
        mtm: MainThreadMarker,
        frame: NSRect,
        emu: Rc<RefCell<Emulator>>,
        interacted: Rc<Cell<bool>>,
        target: &Retained<AppController>,
    ) -> Retained<Self> {
        let this = Self::alloc(mtm).set_ivars(LcdIvars {
            emu,
            interacted,
            log_label: RefCell::new(None),
            target: RefCell::new(Some(target.clone())),
            loading_overlay: Cell::new(false),
        });
        let v: Retained<Self> = unsafe { msg_send![super(this), initWithFrame: frame] };
        v.updateTrackingAreas();
        v
    }

    fn set_log_label(&self, lbl: Retained<NSTextField>) {
        *self.ivars().log_label.borrow_mut() = Some(lbl);
    }

    fn set_loading_overlay(&self, on: bool) {
        if self.ivars().loading_overlay.get() != on {
            self.ivars().loading_overlay.set(on);
            self.setNeedsDisplay(true);
        }
    }

    fn sync_emu_log(&self) {
        if let Some(msg) = self.ivars().emu.borrow_mut().poll_log() {
            if let Some(lbl) = self.ivars().log_label.borrow().as_ref() {
                set_text(
                    lbl,
                    &msg,
                    TextSpec {
                        size: 11.5,
                        weight: FW_REGULAR,
                        kern: -0.05,
                        mono: false,
                        align: NSTextAlignment::Left,
                    },
                    COL_INK_2,
                );
            }
        }
    }

    fn event_to_lcd(&self, event: &NSEvent) -> (i32, i32) {
        let pt: NSPoint = self.convertPoint_fromView(event.locationInWindow(), None);
        let b = self.bounds();
        let x = ((pt.x / b.size.width) * EMU_WIDTH as f64).round() as i32;
        let y = (((b.size.height - pt.y) / b.size.height) * EMU_HEIGHT as f64).round() as i32;
        (
            x.clamp(0, (EMU_WIDTH - 1) as i32),
            y.clamp(0, (EMU_HEIGHT - 1) as i32),
        )
    }
}

// ============================================================================
// AppController: Unified Camera Hardware + USB State Machine
// ============================================================================
struct ControllerIvars {
    emu: Rc<RefCell<Emulator>>,
    bridge: InstallerBridge,
    selected_body: RefCell<&'static str>,
    auto_selected_usb: Cell<bool>,
    has_interacted: Rc<Cell<bool>>,
    log_expanded: Cell<bool>,
    last_log_count: Cell<usize>,
    last_theme_idx: Cell<i32>,
    last_layout_idx: Cell<i32>,
    open_dropdown: Cell<OpenDropdown>,
    tick_count: Cell<u32>,

    // Stage & Camera controls
    stage_view: RefCell<Option<Retained<CameraStageView>>>,
    lcd_view: RefCell<Option<Retained<LcdView>>>,
    stage_code_lbl: RefCell<Option<Retained<NSTextField>>>,
    stage_spec_lbl: RefCell<Option<Retained<NSTextField>>>,
    chassis_badge_lbl: RefCell<Option<Retained<NSTextField>>>,
    rear_dial_lbl: RefCell<Option<Retained<NSTextField>>>,
    usbc_lbl: RefCell<Option<Retained<NSTextField>>>,
    footer_dot: RefCell<Option<Retained<NSView>>>,
    footer_lbl: RefCell<Option<Retained<NSTextField>>>,

    dropdown_scrim: RefCell<Option<Retained<DropdownScrim>>>,
    camera_trigger: RefCell<Option<Retained<CameraDropdownTrigger>>>,
    camera_menu: RefCell<Option<Retained<CameraDropdownMenu>>>,
    layout_trigger: RefCell<Option<Retained<LayoutDropdownTrigger>>>,
    layout_menu: RefCell<Option<Retained<LayoutDropdownMenu>>>,
    theme_trigger: RefCell<Option<Retained<ThemeDropdownTrigger>>>,
    theme_menu: RefCell<Option<Retained<ThemeDropdownMenu>>>,
    btn_webcam: RefCell<Option<Retained<VoidButton>>>,
    btn_lan: RefCell<Option<Retained<VoidButton>>>,
    last_lan_url: RefCell<String>,
    btn_drive: RefCell<Option<Retained<VoidButton>>>,
    btn_focus: RefCell<Option<Retained<VoidButton>>>,
    btn_mode: RefCell<Option<Retained<VoidButton>>>,
    btn_smq: RefCell<Option<Retained<VoidButton>>>,
    btn_top_slot1: RefCell<Option<Retained<VoidButton>>>,
    btn_ev: RefCell<Option<Retained<VoidButton>>>,
    btn_power: RefCell<Option<Retained<VoidButton>>>,
    btn_menu: RefCell<Option<Retained<VoidButton>>>,
    btn_rear_evf: RefCell<Option<Retained<VoidButton>>>,
    btn_ael: RefCell<Option<Retained<VoidButton>>>,
    btn_play: RefCell<Option<Retained<VoidButton>>>,
    btn_c5: RefCell<Option<Retained<VoidButton>>>,

    // Right USB State-Machine Rail views
    rail_dot: RefCell<Option<Retained<NSView>>>,
    rail_eyebrow: RefCell<Option<Retained<NSTextField>>>,
    rail_title: RefCell<Option<Retained<NSTextField>>>,
    rail_sub: RefCell<Option<Retained<NSTextField>>>,

    // 4 reusable horizontal ledger/spec/step rows
    row_lines: RefCell<Vec<Retained<NSView>>>,
    row_lefts: RefCell<Vec<Retained<NSTextField>>>,
    row_rights: RefCell<Vec<Retained<NSTextField>>>,
    row_bottom_line: RefCell<Option<Retained<NSView>>>,

    // Collapsible log drawer inside right rail
    btn_log_toggle: RefCell<Option<Retained<VoidButton>>>,
    log_scroll: RefCell<Option<Retained<NSScrollView>>>,
    log_text: RefCell<Option<Retained<NSTextView>>>,

    // Bottom CTA area of right rail
    btn_primary: RefCell<Option<Retained<VoidButton>>>,
    btn_secondary: RefCell<Option<Retained<VoidButton>>>,
    rail_foot: RefCell<Option<Retained<NSTextField>>>,
    btn_unload_link: RefCell<Option<Retained<VoidButton>>>,
}

define_class!(
    #[unsafe(super(NSObject))]
    #[thread_kind = MainThreadOnly]
    #[name = "VoidSonyC2Controller"]
    #[ivars = ControllerIvars]
    struct AppController;

    impl AppController {
        #[unsafe(method(onCheckUpdates:))]
        fn on_check_updates(&self, _sender: Option<&AnyObject>) {
            let mtm = MainThreadMarker::from(self);
            self.trigger_updates(mtm);
        }

        #[unsafe(method(onMenuUnload:))]
        fn on_menu_unload(&self, _sender: Option<&AnyObject>) {
            self.start_installer_action(Action::Revert);
        }

        #[unsafe(method(onMenuReadOnly:))]
        fn on_menu_readonly(&self, _sender: Option<&AnyObject>) {
            self.start_installer_action(Action::Check);
        }

        #[unsafe(method(onMenuDryRun:))]
        fn on_menu_dryrun(&self, _sender: Option<&AnyObject>) {
            self.start_installer_action(Action::DryRunInstall);
        }

        #[unsafe(method(onMenuOsd16:))]
        fn on_menu_osd16(&self, _sender: Option<&AnyObject>) {
            let next = !self.ivars().emu.borrow().rgba4444();
            self.ivars().emu.borrow_mut().set_rgba4444(next);
            self.set_footer_hint(if next { "16-bit RGBA4444 OSD preview on" } else { "24-bit OSD preview" });
            self.redraw_lcd();
        }

        #[unsafe(method(onMenuFind:))]
        fn on_menu_find(&self, _sender: Option<&AnyObject>) {
            self.ivars().emu.borrow_mut().open_find();
            self.redraw_lcd();
        }

        #[unsafe(method(onMenuProfiles:))]
        fn on_menu_profiles(&self, _sender: Option<&AnyObject>) {
            self.ivars().emu.borrow_mut().open_profiles();
            self.redraw_lcd();
        }

        #[unsafe(method(onMenuCycleTheme:))]
        fn on_menu_cycle_theme(&self, _sender: Option<&AnyObject>) {
            self.step_theme(1);
        }

        #[unsafe(method(onMenuCycleLayout:))]
        fn on_menu_cycle_layout(&self, _sender: Option<&AnyObject>) {
            self.step_layout(1);
        }

        #[unsafe(method(onMenuLanToggle:))]
        fn on_menu_lan_toggle(&self, _sender: Option<&AnyObject>) {
            self.toggle_lan_remote();
        }

        #[unsafe(method(onMenuLanPhotos:))]
        fn on_menu_lan_photos(&self, _sender: Option<&AnyObject>) {
            self.pull_lan_photos();
        }

        #[unsafe(method(onMenuReset:))]
        fn on_menu_reset(&self, _sender: Option<&AnyObject>) {
            {
                let mut emu = self.ivars().emu.borrow_mut();
                emu.reset();
                emu.set_layout(0);
            }
            self.set_footer_hint("Simulator reset");
            self.sync_all();
            self.redraw_lcd();
        }

        #[unsafe(method(onReportBug:))]
        fn on_report_bug(&self, _sender: Option<&AnyObject>) {
            self.open_bug_report();
        }

        #[unsafe(method(onTick:))]
        fn on_tick(&self, _timer: &NSTimer) {
            let tick = self.ivars().tick_count.get().wrapping_add(1);
            self.ivars().tick_count.set(tick);

            if tick == 45 {
                let mtm = MainThreadMarker::from(self);
                let _ = sparkle::init_if_bundled(mtm);
            }

            let dirty = self.ivars().emu.borrow_mut().tick();
            if dirty {
                if let Some(lcd) = self.ivars().lcd_view.borrow().as_ref() {
                    lcd.sync_emu_log();
                    lcd.setNeedsDisplay(true);
                }
                self.sync_camera_buttons();
            }

            let (cur_theme, cur_layout) = {
                let emu = self.ivars().emu.borrow();
                (emu.theme_idx(), emu.layout_idx())
            };
            if cur_theme != self.ivars().last_theme_idx.get() {
                self.sync_theme_ui();
            }
            if cur_layout != self.ivars().last_layout_idx.get() {
                self.sync_layout_ui();
            }

            if tick % 45 == 0 {
                let usb = self.ivars().bridge.refresh_usb();
                if let Some(det) = usb.detected_body_id {
                    if !self.ivars().auto_selected_usb.get() {
                        self.ivars().auto_selected_usb.set(true);
                        self.select_body(det);
                    }
                } else {
                    self.ivars().auto_selected_usb.set(false);
                }
            }

            if tick % 8 == 0 {
                self.sync_body_hardware();
                self.sync_rail_and_stage();
            }
        }
    }
);

impl AppController {
    fn selected_body(&self) -> &'static str {
        *self.ivars().selected_body.borrow()
    }

    fn set_footer_hint(&self, text: &str) {
        if let Some(lbl) = self.ivars().footer_lbl.borrow().as_ref() {
            set_text(
                lbl,
                text,
                TextSpec {
                    size: 11.5,
                    weight: FW_REGULAR,
                    kern: -0.05,
                    mono: false,
                    align: NSTextAlignment::Left,
                },
                COL_INK_2,
            );
        }
    }

    fn redraw_lcd(&self) {
        if let Some(lcd) = self.ivars().lcd_view.borrow().as_ref() {
            lcd.sync_emu_log();
            lcd.setNeedsDisplay(true);
        }
    }

    fn select_body(&self, body_id: &'static str) {
        let canonical = find_body(body_id).map(|b| b.id).unwrap_or(DEFAULT_BODY_ID);
        *self.ivars().selected_body.borrow_mut() = canonical;
        self.sync_all();
    }

    fn start_installer_action(&self, action: Action) {
        let body_id = self.selected_body();
        if self.ivars().bridge.start_action(body_id, action) {
            self.ivars().log_expanded.set(false);
            self.sync_rail_and_stage();
        }
    }

    fn open_bug_report(&self) {
        let spec = hw_spec(self.selected_body());
        let url_str = format!(
            "https://github.com/stefanpenner/void-sony/issues/new?labels=bug&title=%5BmacOS%5D%20&body=App%3A%20VoidSony%20v{}%20(macOS)%0ACamera%3A%20{}%20({})%0A%0ASteps%20to%20reproduce%3A%0A1.%20",
            env!("CARGO_PKG_VERSION"),
            spec.code,
            spec.fw
        );
        if let Some(url) = NSURL::URLWithString(&NSString::from_str(&url_str)) {
            NSWorkspace::sharedWorkspace().openURL(&url);
        }
    }

    fn trigger_updates(&self, mtm: MainThreadMarker) {
        if sparkle::check_for_updates(mtm) {
            self.set_footer_hint("Checking for updates via Sparkle…");
        } else if let Some(url) = NSURL::URLWithString(&NSString::from_str(
            "https://github.com/stefanpenner/void-sony/releases/latest",
        )) {
            NSWorkspace::sharedWorkspace().openURL(&url);
        }
    }

    fn open_overflow_menu(&self, anchor: &VoidButton) {
        let mtm = MainThreadMarker::from(self);
        let menu = NSMenu::initWithTitle(NSMenu::alloc(mtm), &NSString::from_str("Options"));
        menu.setAutoenablesItems(false);

        let osd_label = if self.ivars().emu.borrow().rgba4444() {
            "✓ 16-bit RGBA4444 OSD"
        } else {
            "16-bit RGBA4444 OSD"
        };

        let items: &[(&str, objc2::runtime::Sel)] = &[
            ("Unload over USB", sel!(onMenuUnload:)),
            ("Read-only check", sel!(onMenuReadOnly:)),
            ("Dry-run check (offline)", sel!(onMenuDryRun:)),
        ];
        for &(title, action) in items {
            let it = unsafe {
                NSMenuItem::initWithTitle_action_keyEquivalent(
                    NSMenuItem::alloc(mtm),
                    &NSString::from_str(title),
                    Some(action),
                    &NSString::from_str(""),
                )
            };
            unsafe { it.setTarget(Some(self)) };
            menu.addItem(&it);
        }
        menu.addItem(&NSMenuItem::separatorItem(mtm));

        let lan_label = if self.ivars().emu.borrow().is_link_active() {
            "Disconnect LAN Camera"
        } else {
            "Connect LAN Camera…"
        };
        let sim_items: &[(&str, objc2::runtime::Sel)] = &[
            (lan_label, sel!(onMenuLanToggle:)),
            ("Pull Photos from LAN Camera…", sel!(onMenuLanPhotos:)),
            (osd_label, sel!(onMenuOsd16:)),
            ("Cycle Camera UI Style (T)", sel!(onMenuCycleTheme:)),
            ("Cycle Camera UI Layout (L)", sel!(onMenuCycleLayout:)),
            ("Search settings (G)", sel!(onMenuFind:)),
            ("Memory profiles (R)", sel!(onMenuProfiles:)),
            ("Reset simulator", sel!(onMenuReset:)),
        ];
        for &(title, action) in sim_items {
            let it = unsafe {
                NSMenuItem::initWithTitle_action_keyEquivalent(
                    NSMenuItem::alloc(mtm),
                    &NSString::from_str(title),
                    Some(action),
                    &NSString::from_str(""),
                )
            };
            unsafe { it.setTarget(Some(self)) };
            menu.addItem(&it);
        }
        menu.addItem(&NSMenuItem::separatorItem(mtm));

        let upd = unsafe {
            NSMenuItem::initWithTitle_action_keyEquivalent(
                NSMenuItem::alloc(mtm),
                &NSString::from_str("Check for Updates…"),
                Some(sel!(onCheckUpdates:)),
                &NSString::from_str(""),
            )
        };
        unsafe { upd.setTarget(Some(self)) };
        menu.addItem(&upd);

        let bug = unsafe {
            NSMenuItem::initWithTitle_action_keyEquivalent(
                NSMenuItem::alloc(mtm),
                &NSString::from_str("Report a Bug…"),
                Some(sel!(onReportBug:)),
                &NSString::from_str(""),
            )
        };
        unsafe { bug.setTarget(Some(self)) };
        menu.addItem(&bug);

        let pt = NSPoint::new(0.0, -4.0);
        let _ = menu.popUpMenuPositioningItem_atLocation_inView(None, pt, Some(anchor));
    }

    fn handle_dial_scroll(&self, tag: isize, cw: bool) {
        {
            let mut emu = self.ivars().emu.borrow_mut();
            match tag {
                TAG_CAM_DRIVE => emu.step_drive_dial(if cw { 1 } else { -1 }),
                TAG_CAM_FOCUS => emu.step_focus_dial(if cw { 1 } else { -1 }),
                TAG_CAM_MODE => emu.cycle_mode_dial(),
                TAG_CAM_SMQ => emu.cycle_still_movie(),
                TAG_CAM_EV => emu.step_ev_dial(if cw { 1 } else { -1 }),
                TAG_CAM_REAR_CCW | TAG_CAM_REAR_CW => {
                    emu.send(if cw { HuiEvt::DialRearCw } else { HuiEvt::DialRearCcw });
                }
                TAG_CAM_WHEEL_U | TAG_CAM_WHEEL_D | TAG_CAM_WHEEL_L | TAG_CAM_WHEEL_R
                | TAG_CAM_OK | TAG_CAM_FRONT_CCW | TAG_CAM_FRONT_CW => {
                    emu.send(if cw { HuiEvt::DialFrontCw } else { HuiEvt::DialFrontCcw });
                }
                _ => return,
            }
        }
        self.sync_camera_buttons();
        self.redraw_lcd();
    }

    fn handle_tag(&self, tag: isize, sender: Option<&VoidButton>) {
        self.close_all_menus();
        match tag {
            TAG_TOGGLE_WEBCAM => {
                let msg = self.ivars().emu.borrow_mut().toggle_webcam();
                self.set_footer_hint(msg);
                self.sync_camera_buttons();
                self.redraw_lcd();
                return;
            }
            TAG_TOGGLE_LAN => {
                self.toggle_lan_remote();
                return;
            }
            TAG_OPEN_OVERFLOW => {
                if let Some(btn) = sender {
                    self.open_overflow_menu(btn);
                }
                return;
            }
            TAG_TOGGLE_LOG => {
                self.ivars().log_expanded.set(!self.ivars().log_expanded.get());
                self.sync_rail_and_stage();
                return;
            }
            TAG_ACT_INSTALL => {
                self.start_installer_action(Action::Install);
                return;
            }
            TAG_ACT_CHECK => {
                let snap = self.ivars().bridge.snapshot();
                let mode = self.compute_rail_mode(&snap);
                if matches!(mode, RailMode::Done | RailMode::Error) {
                    self.ivars().bridge.clear_status();
                    self.ivars().log_expanded.set(false);
                    self.sync_rail_and_stage();
                } else {
                    self.start_installer_action(Action::Check);
                }
                return;
            }
            TAG_ACT_REVERT => {
                self.start_installer_action(Action::Revert);
                return;
            }
            TAG_ACT_DONE_CLEAR => {
                self.ivars().bridge.clear_status();
                self.ivars().log_expanded.set(false);
                self.sync_rail_and_stage();
                return;
            }
            TAG_URL_GITHUB => {
                if let Some(url) = NSURL::URLWithString(&NSString::from_str("https://github.com/stefanpenner/void-sony")) {
                    NSWorkspace::sharedWorkspace().openURL(&url);
                }
                return;
            }
            TAG_URL_TWITTER => {
                if let Some(url) = NSURL::URLWithString(&NSString::from_str("https://twitter.com/stefanpenner")) {
                    NSWorkspace::sharedWorkspace().openURL(&url);
                }
                return;
            }
            TAG_URL_INSTAGRAM => {
                if let Some(url) = NSURL::URLWithString(&NSString::from_str("https://instagram.com/stefanpenner")) {
                    NSWorkspace::sharedWorkspace().openURL(&url);
                }
                return;
            }
            TAG_URL_BUG => {
                self.open_bug_report();
                return;
            }
            _ => {}
        }

        let spec = hw_spec(self.selected_body());
        if !self.ivars().has_interacted.get() {
            self.ivars().has_interacted.set(true);
            self.sync_body_hardware();
        }
        {
            let mut emu = self.ivars().emu.borrow_mut();
            match tag {
                TAG_CAM_DRIVE => emu.step_drive_dial(1),
                TAG_CAM_FOCUS => emu.step_focus_dial(1),
                TAG_CAM_MODE => emu.cycle_mode_dial(),
                TAG_CAM_SMQ => emu.cycle_still_movie(),
                TAG_CAM_TOP_SLOT1 => {
                    if spec.rec_on_rear {
                        emu.c_btn(1);
                    } else {
                        emu.movie_rec();
                    }
                }
                TAG_CAM_C2 => emu.c_btn(2),
                TAG_CAM_EV => emu.step_ev_dial(1),
                TAG_CAM_HALF => emu.shutter_half(),
                TAG_CAM_SHUTTER => emu.shutter_full(),
                TAG_CAM_POWER => emu.power_toggle(),
                TAG_CAM_C3 => emu.c_btn(3),
                TAG_CAM_MENU => emu.send(HuiEvt::BtnMenu),
                TAG_CAM_REAR_EVF => {
                    if spec.rec_on_rear {
                        emu.movie_rec();
                    } else {
                        emu.c_btn(1);
                    }
                }
                TAG_CAM_REAR_CCW => emu.send(HuiEvt::DialRearCcw),
                TAG_CAM_REAR_CW => emu.send(HuiEvt::DialRearCw),
                TAG_CAM_AFON => emu.af_on(),
                TAG_CAM_AEL => emu.ael(),
                TAG_CAM_JOY_U => emu.send(HuiEvt::BtnUp),
                TAG_CAM_JOY_D => emu.send(HuiEvt::BtnDown),
                TAG_CAM_JOY_L => emu.send(HuiEvt::BtnLeft),
                TAG_CAM_JOY_R => emu.send(HuiEvt::BtnRight),
                TAG_CAM_OK => emu.send(HuiEvt::BtnCenter),
                TAG_CAM_FN => emu.send(HuiEvt::BtnFn),
                TAG_CAM_WHEEL_U => emu.wheel_dir(0),
                TAG_CAM_WHEEL_R => emu.wheel_dir(1),
                TAG_CAM_WHEEL_D => emu.wheel_dir(2),
                TAG_CAM_WHEEL_L => emu.wheel_dir(3),
                TAG_CAM_FRONT_CCW => emu.send(HuiEvt::DialFrontCcw),
                TAG_CAM_FRONT_CW => emu.send(HuiEvt::DialFrontCw),
                TAG_CAM_PLAY => emu.playback(),
                TAG_CAM_C4 => {
                    if emu.is_open() || emu.is_playback() {
                        emu.send(HuiEvt::BtnTrash);
                    } else {
                        emu.c_btn(4);
                    }
                }
                TAG_CAM_C5 => emu.c_btn(5),
                _ => return,
            }
        }
        self.sync_camera_buttons();
        self.redraw_lcd();
    }

    fn sync_all(&self) {
        self.sync_body_hardware();
        self.sync_camera_buttons();
        self.sync_camera_ui();
        self.sync_layout_ui();
        self.sync_theme_ui();
        self.sync_rail_and_stage();
    }

    fn is_any_menu_open(&self) -> bool {
        self.ivars().open_dropdown.get() != OpenDropdown::None
    }

    fn point_in_view(view: &NSView, event: &NSEvent) -> bool {
        let pt = view.convertPoint_fromView(event.locationInWindow(), None);
        let b = view.bounds();
        pt.x >= 0.0 && pt.x <= b.size.width && pt.y >= 0.0 && pt.y <= b.size.height
    }

    fn handle_scrim_click(&self, event: &NSEvent) {
        if let Some(t) = self.ivars().camera_trigger.borrow().as_ref() {
            if Self::point_in_view(t, event) {
                self.toggle_camera_menu();
                return;
            }
        }
        if let Some(t) = self.ivars().layout_trigger.borrow().as_ref() {
            if Self::point_in_view(t, event) {
                self.toggle_layout_menu();
                return;
            }
        }
        if let Some(t) = self.ivars().theme_trigger.borrow().as_ref() {
            if Self::point_in_view(t, event) {
                self.toggle_theme_menu();
                return;
            }
        }
        self.close_all_menus();
    }

    fn set_open_dropdown(&self, next: OpenDropdown) {
        if self.ivars().open_dropdown.get() == next {
            return;
        }
        self.ivars().open_dropdown.set(next);
        let any_open = next != OpenDropdown::None;
        let cam_open = next == OpenDropdown::Camera;
        let lay_open = next == OpenDropdown::Layout;
        let thm_open = next == OpenDropdown::Theme;

        if let Some(scrim) = self.ivars().dropdown_scrim.borrow().as_ref() {
            scrim.setHidden(!any_open);
        }
        if let Some(t) = self.ivars().camera_trigger.borrow().as_ref() {
            t.set_open(cam_open);
        }
        if let Some(t) = self.ivars().layout_trigger.borrow().as_ref() {
            t.set_open(lay_open);
        }
        if let Some(t) = self.ivars().theme_trigger.borrow().as_ref() {
            t.set_open(thm_open);
        }
        if let Some(m) = self.ivars().camera_menu.borrow().as_ref() {
            m.set_open(cam_open);
        }
        if let Some(m) = self.ivars().layout_menu.borrow().as_ref() {
            m.set_open(lay_open);
        }
        if let Some(m) = self.ivars().theme_menu.borrow().as_ref() {
            m.set_open(thm_open);
        }

        match next {
            OpenDropdown::Camera => {
                if let Some(m) = self.ivars().camera_menu.borrow().as_ref() {
                    if let Some(win) = m.window() {
                        win.makeFirstResponder(Some(m));
                    }
                }
            }
            OpenDropdown::Layout => {
                if let Some(m) = self.ivars().layout_menu.borrow().as_ref() {
                    if let Some(win) = m.window() {
                        win.makeFirstResponder(Some(m));
                    }
                }
            }
            OpenDropdown::Theme => {
                if let Some(m) = self.ivars().theme_menu.borrow().as_ref() {
                    if let Some(win) = m.window() {
                        win.makeFirstResponder(Some(m));
                    }
                }
            }
            OpenDropdown::None => {
                if let Some(lcd) = self.ivars().lcd_view.borrow().as_ref() {
                    if let Some(win) = lcd.window() {
                        win.makeFirstResponder(Some(lcd));
                    }
                }
                NSCursor::arrowCursor().set();
            }
        }
    }

    fn close_all_menus(&self) {
        self.set_open_dropdown(OpenDropdown::None);
    }

    fn toggle_camera_menu(&self) {
        let next = if self.ivars().open_dropdown.get() == OpenDropdown::Camera {
            OpenDropdown::None
        } else {
            OpenDropdown::Camera
        };
        self.set_open_dropdown(next);
    }

    fn toggle_layout_menu(&self) {
        let next = if self.ivars().open_dropdown.get() == OpenDropdown::Layout {
            OpenDropdown::None
        } else {
            OpenDropdown::Layout
        };
        self.set_open_dropdown(next);
    }

    fn toggle_theme_menu(&self) {
        let next = if self.ivars().open_dropdown.get() == OpenDropdown::Theme {
            OpenDropdown::None
        } else {
            OpenDropdown::Theme
        };
        self.set_open_dropdown(next);
    }

    fn select_layout(&self, idx: i32) {
        let idx = idx.clamp(0, LAYOUT_COUNT - 1);
        if !self.ivars().has_interacted.get() {
            self.ivars().has_interacted.set(true);
            self.sync_body_hardware();
        }
        self.ivars().emu.borrow_mut().set_layout(idx);
        let name = LAYOUT_NAMES[idx as usize];
        self.set_footer_hint(&format!("UI Layout: {name}"));
        self.close_all_menus();
        self.sync_layout_ui();
        self.redraw_lcd();
    }

    fn step_layout(&self, delta: i32) {
        if !self.ivars().has_interacted.get() {
            self.ivars().has_interacted.set(true);
            self.sync_body_hardware();
        }
        let idx = {
            let mut emu = self.ivars().emu.borrow_mut();
            emu.step_layout(delta);
            emu.layout_idx().clamp(0, LAYOUT_COUNT - 1)
        };
        let name = LAYOUT_NAMES[idx as usize];
        self.set_footer_hint(&format!("UI Layout: {name}"));
        self.sync_layout_ui();
        self.redraw_lcd();
    }

    fn select_theme(&self, idx: i32) {
        let idx = idx.clamp(0, THEME_COUNT - 1);
        if !self.ivars().has_interacted.get() {
            self.ivars().has_interacted.set(true);
            self.sync_body_hardware();
        }
        self.ivars().emu.borrow_mut().set_theme(idx);
        let name = THEME_NAMES[idx as usize];
        self.set_footer_hint(&format!("UI Style: {name}"));
        self.close_all_menus();
        self.sync_theme_ui();
        self.redraw_lcd();
    }

    fn step_theme(&self, delta: i32) {
        if !self.ivars().has_interacted.get() {
            self.ivars().has_interacted.set(true);
            self.sync_body_hardware();
        }
        let idx = {
            let mut emu = self.ivars().emu.borrow_mut();
            emu.step_theme(delta);
            emu.theme_idx().clamp(0, THEME_COUNT - 1)
        };
        let name = THEME_NAMES[idx as usize];
        self.set_footer_hint(&format!("UI Style: {name}"));
        self.sync_theme_ui();
        self.redraw_lcd();
    }

    fn sync_camera_ui(&self) {
        if let Some(trigger) = self.ivars().camera_trigger.borrow().as_ref() {
            trigger.setNeedsDisplay(true);
        }
        if let Some(menu) = self.ivars().camera_menu.borrow().as_ref() {
            menu.setNeedsDisplay(true);
        }
    }

    fn sync_layout_ui(&self) {
        let idx = self.ivars().emu.borrow().layout_idx();
        self.ivars().last_layout_idx.set(idx);
        if let Some(trigger) = self.ivars().layout_trigger.borrow().as_ref() {
            trigger.setNeedsDisplay(true);
        }
        if let Some(menu) = self.ivars().layout_menu.borrow().as_ref() {
            menu.setNeedsDisplay(true);
        }
    }

    fn sync_theme_ui(&self) {
        let idx = self.ivars().emu.borrow().theme_idx();
        self.ivars().last_theme_idx.set(idx);
        if let Some(trigger) = self.ivars().theme_trigger.borrow().as_ref() {
            trigger.setNeedsDisplay(true);
        }
        if let Some(menu) = self.ivars().theme_menu.borrow().as_ref() {
            menu.setNeedsDisplay(true);
        }
    }

    fn sync_body_hardware(&self) {
        let spec = hw_spec(self.selected_body());

        if let Some(lbl) = self.ivars().stage_code_lbl.borrow().as_ref() {
            set_text(
                lbl,
                &format!("{}  ·  {}", spec.code, spec.fw),
                TextSpec {
                    size: 11.0,
                    weight: FW_MEDIUM,
                    kern: 0.15,
                    mono: true,
                    align: NSTextAlignment::Left,
                },
                COL_INK_2,
            );
        }
        if let Some(lbl) = self.ivars().stage_spec_lbl.borrow().as_ref() {
            if self.ivars().has_interacted.get() {
                set_text(
                    lbl,
                    spec.spec,
                    TextSpec {
                        size: 11.5,
                        weight: FW_REGULAR,
                        kern: -0.05,
                        mono: false,
                        align: NSTextAlignment::Right,
                    },
                    COL_INK_3,
                );
            } else {
                set_text(
                    lbl,
                    "● Interactive — click to try",
                    TextSpec {
                        size: 11.5,
                        weight: FW_MEDIUM,
                        kern: -0.05,
                        mono: false,
                        align: NSTextAlignment::Right,
                    },
                    COL_SAGE,
                );
            }
        }
        if let Some(lbl) = self.ivars().chassis_badge_lbl.borrow().as_ref() {
            let combined = NSMutableAttributedString::new();
            combined.appendAttributedString(&make_attributed(
                "SONY   ",
                TextSpec {
                    size: 10.5,
                    weight: FW_MEDIUM,
                    kern: 1.8,
                    mono: false,
                    align: NSTextAlignment::Center,
                },
                COL_INK_4,
            ));
            combined.appendAttributedString(&make_attributed(
                spec.short,
                TextSpec {
                    size: 11.0,
                    weight: FW_SEMIBOLD,
                    kern: 0.4,
                    mono: false,
                    align: NSTextAlignment::Center,
                },
                COL_INK_2,
            ));
            lbl.setAttributedStringValue(&combined);
        }

        // Morph physical hardware controls per camera body!
        if let Some(b) = self.ivars().btn_drive.borrow().as_ref() {
            b.setHidden(!spec.has_left_dials);
        }
        if let Some(b) = self.ivars().btn_focus.borrow().as_ref() {
            b.setHidden(!spec.has_left_dials);
        }
        if let Some(b) = self.ivars().btn_smq.borrow().as_ref() {
            b.setHidden(!spec.has_smq);
        }
        if let Some(b) = self.ivars().btn_c5.borrow().as_ref() {
            b.setHidden(!spec.has_c5);
            b.set_hint(&format!("C5 ({} Front Button) — Continuous Shooting Speed Boost", spec.short));
        }
        if let Some(b) = self.ivars().btn_ev.borrow().as_ref() {
            b.set_title(if spec.ev_marked { "±3 EV" } else { "DIAL R" });
            b.set_hint(if spec.ev_marked {
                "Marked ±3 EV Dial (α1) — Click or scroll exposure"
            } else {
                "Lockable Rear Dial R — Click or scroll exposure"
            });
        }
        if let Some(lbl) = self.ivars().rear_dial_lbl.borrow().as_ref() {
            set_text(
                lbl,
                if spec.ev_marked { "REAR DIAL" } else { "REAR DIAL L" },
                TextSpec { size: 8.0, weight: FW_SEMIBOLD, kern: 1.0, mono: false, align: NSTextAlignment::Center },
                COL_INK_4,
            );
        }
        if let Some(top1) = self.ivars().btn_top_slot1.borrow().as_ref() {
            if spec.rec_on_rear {
                top1.set_title("C1");
                top1.set_hint(&format!("C1 (Top Plate on {}) — Focus tab", spec.short));
            } else {
                top1.set_title("● REC");
                top1.set_hint(&format!("MOVIE REC (Top Plate on {}) — Start / stop recording", spec.short));
            }
        }
        if let Some(rear) = self.ivars().btn_rear_evf.borrow().as_ref() {
            if spec.rec_on_rear {
                rear.set_style(BtnStyle::HwRecDot);
                rear.set_title("");
                rear.set_hint(&format!("MOVIE REC (Rear EVF on {}) — Start / stop recording", spec.short));
            } else {
                rear.set_style(BtnStyle::HwRect);
                rear.set_title("C1");
                rear.set_hint(&format!("C1 (Rear EVF on {}) — Focus tab", spec.short));
            }
        }
    }

    fn toggle_lan_remote(&self) {
        if self.ivars().emu.borrow().is_link_active() {
            self.ivars().emu.borrow_mut().disconnect_link();
            self.set_footer_hint("LAN Remote disconnected — Local Simulator active");
            self.sync_camera_buttons();
            self.redraw_lcd();
            return;
        }
        let mtm = MainThreadMarker::from(self);
        let alert = NSAlert::new(mtm);
        alert.setMessageText(&NSString::from_str("Connect LAN Camera Remote"));
        alert.setInformativeText(&NSString::from_str(
            "Paste the camera's VoidSony Link URL (from the α1 II QR code or hui_link_sim), e.g. http://192.168.1.42:4242/#t=...",
        ));
        alert.addButtonWithTitle(&NSString::from_str("Connect"));
        alert.addButtonWithTitle(&NSString::from_str("Cancel"));

        let field = NSTextField::initWithFrame(
            NSTextField::alloc(mtm),
            NSRect::new(NSPoint::new(0.0, 0.0), NSSize::new(340.0, 24.0)),
        );
        let default_url = {
            let saved = self.ivars().last_lan_url.borrow();
            if saved.is_empty() {
                "http://127.0.0.1:4242/#t=".to_string()
            } else {
                saved.clone()
            }
        };
        field.setStringValue(&NSString::from_str(&default_url));
        alert.setAccessoryView(Some(&field));
        let resp = alert.runModal();
        if resp != NSAlertFirstButtonReturn {
            return;
        }
        let url = field.stringValue().to_string();
        if url.trim().is_empty() {
            return;
        }
        *self.ivars().last_lan_url.borrow_mut() = url.clone();
        let res = self.ivars().emu.borrow_mut().connect_link(&url);
        match res {
            Ok(msg) => self.set_footer_hint(&msg),
            Err(e) => self.set_footer_hint(&format!("LAN connect failed: {e}")),
        }
        self.sync_camera_buttons();
        self.redraw_lcd();
    }

    fn pull_lan_photos(&self) {
        let home = std::env::var("HOME").unwrap_or_else(|_| "/tmp".into());
        let dest = std::path::PathBuf::from(home).join("Pictures/VoidSony");
        let res = self.ivars().emu.borrow().download_link_photos(&dest);
        match res {
            Ok(0) => self.set_footer_hint("LAN Camera: no photos found on card yet"),
            Ok(n) => {
                self.set_footer_hint(&format!("Saved {n} photo(s) -> {}", dest.display()));
                let url = NSURL::fileURLWithPath(&NSString::from_str(&dest.to_string_lossy()));
                NSWorkspace::sharedWorkspace().openURL(&url);
            }
            Err(e) => self.set_footer_hint(&format!("Photo pull failed: {e}")),
        }
    }

    fn sync_camera_buttons(&self) {
        let emu = self.ivars().emu.borrow();
        let spec = hw_spec(self.selected_body());
        let mode_lbl = match emu.mode_dial_pos() {
            0 => "MODE  M",
            1 => "MODE  A",
            2 => "MODE  S",
            3 => "MODE  P",
            4 => "MODE  1",
            5 => "MODE  2",
            6 => "MODE  3",
            _ => "MODE  4",
        };
        let sm_pos = emu.still_movie_pos();
        let sm_lbl = match sm_pos {
            0 => "SUB  STILL",
            1 => "SUB  MOVIE",
            _ => "SUB  S&Q",
        };
        let pwr = emu.is_power_on();
        let rec = emu.is_recording();

        if let Some(b) = self.ivars().btn_mode.borrow().as_ref() {
            b.set_title(mode_lbl);
        }
        if let Some(b) = self.ivars().btn_smq.borrow().as_ref() {
            b.set_title(sm_lbl);
            b.set_active(sm_pos > 0);
        }
        if let Some(b) = self.ivars().btn_top_slot1.borrow().as_ref() {
            b.set_active(!spec.rec_on_rear && rec);
        }
        if let Some(b) = self.ivars().btn_rear_evf.borrow().as_ref() {
            b.set_active(spec.rec_on_rear && rec);
        }
        if let Some(b) = self.ivars().btn_ael.borrow().as_ref() {
            b.set_active(emu.is_ael());
        }
        if let Some(b) = self.ivars().btn_play.borrow().as_ref() {
            b.set_active(emu.is_playback());
        }
        if let Some(b) = self.ivars().btn_power.borrow().as_ref() {
            b.set_title(if pwr { "● ON" } else { "○ OFF" });
            b.set_active(pwr);
        }
        if let Some(b) = self.ivars().btn_webcam.borrow().as_ref() {
            b.set_active(emu.webcam_on());
            b.set_pip(Some(if emu.webcam_on() { COL_BLUE } else { COL_INK_3 }));
        }
        if let Some(b) = self.ivars().btn_lan.borrow().as_ref() {
            let active = emu.is_link_active();
            let conn = emu.link_connected();
            b.set_active(active);
            b.set_title(if active { "  LIVE" } else { "  LAN" });
            b.set_pip(Some(if active && conn {
                COL_SAGE
            } else if active {
                COL_AMBER
            } else {
                COL_INK_3
            }));
        }
        if let Some(dot) = self.ivars().footer_dot.borrow().as_ref() {
            let c = if !pwr { COL_INK_4 } else if rec { COL_RED } else { COL_SAGE };
            set_layer_box(dot, Some(c), None, 0.0);
        }
    }

    fn compute_rail_mode(&self, snap: &crate::installer::InstallerSnapshot) -> RailMode {
        if snap.running {
            RailMode::Loading
        } else if snap.status_ok == Some(true) {
            RailMode::Done
        } else if snap.status_ok == Some(false) {
            RailMode::Error
        } else if snap.usb.connected {
            RailMode::Connected
        } else if snap.usb.wrong_mode {
            RailMode::WrongUsbMode
        } else {
            RailMode::Disconnected
        }
    }

    fn set_row(&self, idx: usize, visible: bool, left: &str, left_col: (u8, u8, u8), left_mono: bool, right: &str, right_col: (u8, u8, u8), right_mono: bool) {
        if let Some(line) = self.ivars().row_lines.borrow().get(idx) {
            line.setHidden(!visible);
        }
        if let Some(lbl) = self.ivars().row_lefts.borrow().get(idx) {
            lbl.setHidden(!visible);
            if visible {
                set_text(
                    lbl,
                    left,
                    TextSpec {
                        size: if left_mono { 11.0 } else { 12.5 },
                        weight: if left_mono { FW_SEMIBOLD } else { FW_REGULAR },
                        kern: if left_mono { 0.1 } else { -0.05 },
                        mono: left_mono,
                        align: NSTextAlignment::Left,
                    },
                    left_col,
                );
            }
        }
        if let Some(lbl) = self.ivars().row_rights.borrow().get(idx) {
            lbl.setHidden(!visible);
            if visible {
                set_text(
                    lbl,
                    right,
                    TextSpec {
                        size: if right_mono { 11.5 } else { 12.5 },
                        weight: FW_MEDIUM,
                        kern: if right_mono { 0.05 } else { -0.05 },
                        mono: right_mono,
                        align: NSTextAlignment::Right,
                    },
                    right_col,
                );
            }
        }
    }

    fn set_step_row(&self, idx: usize, num: &str, runs: &[(&str, bool)]) {
        if let Some(line) = self.ivars().row_lines.borrow().get(idx) {
            line.setHidden(false);
        }
        if let Some(lbl) = self.ivars().row_lefts.borrow().get(idx) {
            lbl.setHidden(false);
            set_text(
                lbl,
                num,
                TextSpec {
                    size: 11.0,
                    weight: FW_SEMIBOLD,
                    kern: 0.1,
                    mono: true,
                    align: NSTextAlignment::Left,
                },
                COL_BLUE,
            );
        }
        if let Some(lbl) = self.ivars().row_rights.borrow().get(idx) {
            lbl.setHidden(false);
            let combined = NSMutableAttributedString::new();
            let reg = TextSpec {
                size: 12.5,
                weight: FW_REGULAR,
                kern: -0.05,
                mono: false,
                align: NSTextAlignment::Left,
            };
            let emph = TextSpec {
                size: 12.5,
                weight: FW_MEDIUM,
                kern: -0.05,
                mono: false,
                align: NSTextAlignment::Left,
            };
            for &(part, bold) in runs {
                combined.appendAttributedString(&make_attributed(
                    part,
                    if bold { emph } else { reg },
                    if bold { COL_INK_1 } else { COL_INK_2 },
                ));
            }
            lbl.setAttributedStringValue(&combined);
        }
    }

    fn sync_rail_and_stage(&self) {
        let snap = self.ivars().bridge.snapshot();
        let mode = self.compute_rail_mode(&snap);
        let body_id = self.selected_body();
        let spec = hw_spec(body_id);
        let emu = self.ivars().emu.borrow();
        let pwr = emu.is_power_on();
        let rec = emu.is_recording();
        drop(emu);

        // 1. Update CAD blueprint highlights & LCD transfer overlay
        if let Some(st) = self.ivars().stage_view.borrow().as_ref() {
            st.update_state(body_id, mode, snap.usb.connected, pwr, rec);
        }
        if let Some(lbl) = self.ivars().usbc_lbl.borrow().as_ref() {
            let uc = match mode {
                RailMode::Disconnected | RailMode::WrongUsbMode | RailMode::Loading => COL_BLUE,
                RailMode::Connected | RailMode::Done => COL_SAGE,
                RailMode::Error => COL_RED,
            };
            set_text(
                lbl,
                "USB",
                TextSpec {
                    size: 8.5,
                    weight: FW_SEMIBOLD,
                    kern: 0.6,
                    mono: true,
                    align: NSTextAlignment::Center,
                },
                uc,
            );
        }
        if let Some(b) = self.ivars().btn_smq.borrow().as_ref() {
            b.set_highlighted(mode == RailMode::Disconnected);
        }
        if let Some(b) = self.ivars().btn_menu.borrow().as_ref() {
            let done_hl = mode == RailMode::Done && snap.last_action == Some(Action::Install);
            let try_hl = mode == RailMode::Disconnected && !self.ivars().has_interacted.get();
            b.set_highlighted(done_hl || try_hl);
        }
        if let Some(lcd) = self.ivars().lcd_view.borrow().as_ref() {
            lcd.set_loading_overlay(mode == RailMode::Loading);
        }

        // 3. Update Right USB State-Machine Rail
        let (dot_col, eyebrow, title, sub): ((u8, u8, u8), String, String, String) = match mode {
            RailMode::Disconnected => (
                COL_INK_4,
                "No camera connected".into(),
                format!("Connect your {}", spec.short),
                "A design experiment exploring possible Sony UI alternatives. Loads into temporary RAM only — never writes to flash.".into(),
            ),
            RailMode::WrongUsbMode => (
                COL_AMBER,
                "Wrong USB mode".into(),
                "Switch to Mass Storage".into(),
                "Sony camera detected, but USB mode is not Mass Storage (MSC).".into(),
            ),
            RailMode::Connected => (
                if spec.verified { COL_SAGE } else { COL_AMBER },
                if spec.verified {
                    "Connected over USB".into()
                } else {
                    "Connected · Emulated".into()
                },
                spec.name.into(),
                if spec.verified {
                    "Detected automatically in Mass Storage mode.".into()
                } else {
                    "Verified in firmware emulation. Not yet confirmed on hardware.".into()
                },
            ),
            RailMode::Loading => (
                COL_BLUE,
                match snap.active_action {
                    Some(Action::Check) => "Running read-only check".into(),
                    Some(Action::Revert) => "Unloading from RAM".into(),
                    Some(Action::DryRunInstall) => "Running offline verifier".into(),
                    _ => "Loading into RAM".into(),
                },
                spec.name.into(),
                "Keep the USB cable connected until transfer finishes.".into(),
            ),
            RailMode::Done => match snap.last_action {
                Some(Action::Install) => (
                    COL_SAGE,
                    "Ready in camera RAM".into(),
                    "VoidSony loaded".into(),
                    format!("Active on your {} until you pull the battery for 10 s.", spec.short),
                ),
                Some(Action::Revert) => (
                    COL_SAGE,
                    "Restored stock Sony".into(),
                    "VoidSony unloaded".into(),
                    format!("{} is back to stock Sony menu in RAM.", spec.short),
                ),
                Some(Action::DryRunInstall) => (
                    COL_SAGE,
                    "Offline verifier passed".into(),
                    format!("{} ready", spec.short),
                    "All 7 steps passed in firmware simulation. Nothing sent over USB.".into(),
                ),
                _ => (
                    COL_SAGE,
                    "Read-only check passed".into(),
                    format!("{} verified", spec.short),
                    "Firmware pins matched with zero memory writes.".into(),
                ),
            },
            RailMode::Error => (
                COL_RED,
                "Stopped".into(),
                "Could not complete".into(),
                snap.status_line.clone(),
            ),
        };

        if let Some(d) = self.ivars().rail_dot.borrow().as_ref() {
            set_layer_box(d, Some(dot_col), None, 0.0);
        }
        if let Some(lbl) = self.ivars().rail_eyebrow.borrow().as_ref() {
            set_text(
                lbl,
                &eyebrow,
                TextSpec {
                    size: 12.0,
                    weight: FW_MEDIUM,
                    kern: -0.05,
                    mono: false,
                    align: NSTextAlignment::Left,
                },
                COL_INK_2,
            );
        }
        if let Some(lbl) = self.ivars().rail_title.borrow().as_ref() {
            set_text(
                lbl,
                &title,
                TextSpec {
                    size: 25.0,
                    weight: FW_MEDIUM,
                    kern: -0.65,
                    mono: false,
                    align: NSTextAlignment::Left,
                },
                COL_INK_1,
            );
        }
        if let Some(lbl) = self.ivars().rail_sub.borrow().as_ref() {
            lbl.setAttributedStringValue(&make_attributed_wrap(
                &sub,
                TextSpec {
                    size: 12.5,
                    weight: FW_REGULAR,
                    kern: -0.05,
                    mono: false,
                    align: NSTextAlignment::Left,
                },
                COL_INK_3,
                3.0,
            ));
        }

        // Layout rows per state
        let visible_rows: usize = match mode {
            RailMode::Disconnected => {
                let s1 = if spec.has_smq { "STILL" } else { "M / STILL" };
                self.set_step_row(0, "01", &[("Turn the camera to ", false), (s1, true), (" mode.", false)]);
                self.set_step_row(1, "02", &[("Set USB to ", false), ("Mass Storage (MSC)", true), (".", false)]);
                self.set_step_row(2, "03", &[("Connect the ", false), ("USB-C cable", true), (".", false)]);
                self.set_row(3, false, "", COL_INK_3, false, "", COL_INK_1, false);
                3
            }
            RailMode::WrongUsbMode => {
                self.set_step_row(0, "01", &[("Open ", false), ("MENU → Setup → USB", true), (".", false)]);
                self.set_step_row(1, "02", &[("Select ", false), ("Mass Storage (MSC)", true), (".", false)]);
                self.set_step_row(2, "03", &[("Reconnect the ", false), ("USB-C cable", true), (".", false)]);
                self.set_row(3, false, "", COL_INK_3, false, "", COL_INK_1, false);
                3
            }
            RailMode::Connected => {
                self.set_row(0, true, "Model", COL_INK_3, false, spec.code, COL_INK_1, true);
                self.set_row(1, true, "Firmware", COL_INK_3, false, spec.fw, COL_INK_1, true);
                self.set_row(
                    2,
                    true,
                    "Status",
                    COL_INK_3,
                    false,
                    if spec.verified { "Hardware verified" } else { "Emulated" },
                    if spec.verified { COL_SAGE } else { COL_AMBER },
                    true,
                );
                self.set_row(3, true, "Target", COL_INK_3, false, "Camera RAM only", COL_INK_1, true);
                4
            }
            RailMode::Loading => {
                let nlogs = snap.logs.len();
                let step2 = if nlogs > 5 { "OK" } else { "…" };
                let step3 = if nlogs > 8 { "STAGING" } else { "…" };
                self.set_row(0, true, "Connect over USB", COL_INK_2, false, "OK", COL_SAGE, true);
                self.set_row(1, true, &format!("Verify {}", spec.fw), COL_INK_1, false, step2, COL_BLUE, true);
                self.set_row(2, true, "Load into RAM", COL_INK_1, false, step3, COL_BLUE, true);
                self.set_row(3, false, "", COL_INK_3, false, "", COL_INK_1, false);
                3
            }
            RailMode::Done => {
                if snap.last_action == Some(Action::Install) {
                    self.set_step_row(0, "01", &[("Unplug", true), (" the USB cable.", false)]);
                    self.set_step_row(1, "02", &[("Press ", false), ("MENU", true), (" on your camera.", false)]);
                } else {
                    self.set_row(0, true, "Model", COL_INK_3, false, spec.code, COL_INK_1, true);
                    self.set_row(1, true, "Target", COL_INK_3, false, "Zero flash written", COL_SAGE, true);
                }
                self.set_row(2, false, "", COL_INK_3, false, "", COL_INK_1, false);
                self.set_row(3, false, "", COL_INK_3, false, "", COL_INK_1, false);
                2
            }
            RailMode::Error => {
                for i in 0..4 {
                    self.set_row(i, false, "", COL_INK_3, false, "", COL_INK_1, false);
                }
                0
            }
        };
        if let Some(bl) = self.ivars().row_bottom_line.borrow().as_ref() {
            bl.setHidden(visible_rows == 0);
            if visible_rows > 0 {
                let by = 172.0 + (visible_rows as f64) * 38.0;
                bl.setFrame(rect_td(STAGE_H, 26.0, by, RAIL_W - 52.0, 1.0));
            }
        }

        // Collapsible Log Drawer (available in Loading, Error, Done; auto-expanded on Error)
        let show_log_ctrl = matches!(mode, RailMode::Loading | RailMode::Error | RailMode::Done);
        let log_open = show_log_ctrl && (mode == RailMode::Error || self.ivars().log_expanded.get());
        let (log_btn_y, log_scroll_y, log_scroll_h) = if mode == RailMode::Error {
            (172.0, 196.0, 222.0)
        } else {
            (310.0, 334.0, 84.0)
        };
        if let Some(btn) = self.ivars().btn_log_toggle.borrow().as_ref() {
            btn.setHidden(!show_log_ctrl);
            btn.setFrame(rect_td(STAGE_H, 26.0, log_btn_y, 72.0, 20.0));
            btn.set_title(if log_open { "Log ▾" } else { "Log ▸" });
        }
        if let Some(sc) = self.ivars().log_scroll.borrow().as_ref() {
            sc.setHidden(!log_open);
            sc.setFrame(rect_td(STAGE_H, 26.0, log_scroll_y, RAIL_W - 52.0, log_scroll_h));
        }
        if snap.logs.len() != self.ivars().last_log_count.get() {
            self.ivars().last_log_count.set(snap.logs.len());
            if let Some(tv) = self.ivars().log_text.borrow().as_ref() {
                let joined = snap.logs.join("\n");
                tv.setString(&NSString::from_str(&joined));
                tv.setTextColor(Some(&color_rgb(COL_INK_2)));
                tv.setFont(Some(&NSFont::monospacedSystemFontOfSize_weight(10.5, FW_REGULAR)));
                let len = joined.encode_utf16().count();
                tv.scrollRangeToVisible(NSRange::new(len, 0));
            }
        }

        // Bottom CTAs & Footnote
        let primary = self.ivars().btn_primary.borrow();
        let secondary = self.ivars().btn_secondary.borrow();
        let foot = self.ivars().rail_foot.borrow();
        let unload = self.ivars().btn_unload_link.borrow();

        match mode {
            RailMode::Disconnected => {
                if let Some(b) = primary.as_ref() { b.setHidden(true); }
                if let Some(b) = secondary.as_ref() { b.setHidden(true); }
                if let Some(b) = unload.as_ref() { b.setHidden(true); }
                if let Some(f) = foot.as_ref() {
                    f.setHidden(false);
                    f.setAttributedStringValue(&make_attributed_wrap(
                        &format!("Try the live {} controls on the left.", spec.short),
                        TextSpec { size: 12.0, weight: FW_REGULAR, kern: -0.05, mono: false, align: NSTextAlignment::Left },
                        COL_INK_3,
                        2.5,
                    ));
                }
            }
            RailMode::WrongUsbMode => {
                if let Some(b) = primary.as_ref() { b.setHidden(true); }
                if let Some(b) = secondary.as_ref() { b.setHidden(true); }
                if let Some(b) = unload.as_ref() { b.setHidden(true); }
                if let Some(f) = foot.as_ref() {
                    f.setHidden(false);
                    f.setAttributedStringValue(&make_attributed_wrap(
                        "VoidSony connects only in USB Mass Storage (MSC) mode.",
                        TextSpec { size: 12.0, weight: FW_REGULAR, kern: -0.05, mono: false, align: NSTextAlignment::Left },
                        COL_INK_3,
                        2.5,
                    ));
                }
            }
            RailMode::Connected => {
                if let Some(b) = primary.as_ref() {
                    b.setHidden(false);
                    b.set_title("Load VoidSony");
                }
                if let Some(b) = secondary.as_ref() {
                    b.setHidden(spec.verified);
                    b.set_title("Run read-only check first");
                }
                if let Some(b) = unload.as_ref() { b.setHidden(true); }
                if let Some(f) = foot.as_ref() {
                    f.setHidden(false);
                    f.setAttributedStringValue(&make_attributed_wrap(
                        "Remove the battery for 10 s at any time to restore stock Sony.",
                        TextSpec { size: 11.5, weight: FW_REGULAR, kern: -0.05, mono: false, align: NSTextAlignment::Left },
                        COL_INK_3,
                        2.5,
                    ));
                }
            }
            RailMode::Loading => {
                if let Some(b) = primary.as_ref() { b.setHidden(true); }
                if let Some(b) = secondary.as_ref() { b.setHidden(true); }
                if let Some(b) = unload.as_ref() { b.setHidden(true); }
                if let Some(f) = foot.as_ref() {
                    f.setHidden(false);
                    f.setAttributedStringValue(&make_attributed_wrap(
                        "macOS may ask for admin authorization to release Sony's USB Mass Storage driver.",
                        TextSpec { size: 11.5, weight: FW_REGULAR, kern: -0.05, mono: false, align: NSTextAlignment::Left },
                        COL_INK_3,
                        2.5,
                    ));
                }
            }
            RailMode::Done => {
                if let Some(b) = primary.as_ref() { b.setHidden(true); }
                if let Some(b) = secondary.as_ref() {
                    b.setHidden(false);
                    b.set_title("Done");
                }
                if let Some(b) = unload.as_ref() {
                    b.setHidden(snap.last_action != Some(Action::Install));
                }
                if let Some(f) = foot.as_ref() {
                    f.setHidden(false);
                    f.setAttributedStringValue(&make_attributed_wrap(
                        "Zero flash written.",
                        TextSpec { size: 11.5, weight: FW_REGULAR, kern: -0.05, mono: false, align: NSTextAlignment::Left },
                        COL_INK_3,
                        2.0,
                    ));
                }
            }
            RailMode::Error => {
                if let Some(b) = primary.as_ref() {
                    b.setHidden(false);
                    b.set_title("Try again");
                }
                if let Some(b) = secondary.as_ref() {
                    b.setHidden(false);
                    b.set_title("Dismiss");
                }
                if let Some(b) = unload.as_ref() { b.setHidden(true); }
                if let Some(f) = foot.as_ref() { f.setHidden(true); }
            }
        }
    }
}

// ============================================================================
// Application Entrypoint
// ============================================================================
pub fn run_app() {
    let mtm = MainThreadMarker::new().expect("macOS GUI must run on main thread");
    let app = NSApplication::sharedApplication(mtm);
    app.setActivationPolicy(NSApplicationActivationPolicy::Regular);

    if let Some(dark) = unsafe { NSAppearance::appearanceNamed(NSAppearanceNameDarkAqua) } {
        app.setAppearance(Some(&dark));
    }

    let emu = Rc::new(RefCell::new(Emulator::new()));
    let interacted = Rc::new(Cell::new(false));
    let bridge = InstallerBridge::new();

    let ctrl_alloc = AppController::alloc(mtm).set_ivars(ControllerIvars {
        emu: emu.clone(),
        bridge,
        selected_body: RefCell::new(DEFAULT_BODY_ID),
        auto_selected_usb: Cell::new(false),
        has_interacted: interacted.clone(),
        log_expanded: Cell::new(false),
        last_log_count: Cell::new(usize::MAX),
        last_theme_idx: Cell::new(-1),
        last_layout_idx: Cell::new(-1),
        open_dropdown: Cell::new(OpenDropdown::None),
        tick_count: Cell::new(0),
        stage_view: RefCell::new(None),
        lcd_view: RefCell::new(None),
        stage_code_lbl: RefCell::new(None),
        stage_spec_lbl: RefCell::new(None),
        chassis_badge_lbl: RefCell::new(None),
        rear_dial_lbl: RefCell::new(None),
        usbc_lbl: RefCell::new(None),
        footer_dot: RefCell::new(None),
        footer_lbl: RefCell::new(None),
        dropdown_scrim: RefCell::new(None),
        camera_trigger: RefCell::new(None),
        camera_menu: RefCell::new(None),
        layout_trigger: RefCell::new(None),
        layout_menu: RefCell::new(None),
        theme_trigger: RefCell::new(None),
        theme_menu: RefCell::new(None),
        btn_webcam: RefCell::new(None),
        btn_lan: RefCell::new(None),
        last_lan_url: RefCell::new(std::env::var("VOIDSONY_LINK_URL").unwrap_or_default()),
        btn_drive: RefCell::new(None),
        btn_focus: RefCell::new(None),
        btn_mode: RefCell::new(None),
        btn_smq: RefCell::new(None),
        btn_top_slot1: RefCell::new(None),
        btn_ev: RefCell::new(None),
        btn_power: RefCell::new(None),
        btn_menu: RefCell::new(None),
        btn_rear_evf: RefCell::new(None),
        btn_ael: RefCell::new(None),
        btn_play: RefCell::new(None),
        btn_c5: RefCell::new(None),
        rail_dot: RefCell::new(None),
        rail_eyebrow: RefCell::new(None),
        rail_title: RefCell::new(None),
        rail_sub: RefCell::new(None),
        row_lines: RefCell::new(Vec::new()),
        row_lefts: RefCell::new(Vec::new()),
        row_rights: RefCell::new(Vec::new()),
        row_bottom_line: RefCell::new(None),
        btn_log_toggle: RefCell::new(None),
        log_scroll: RefCell::new(None),
        log_text: RefCell::new(None),
        btn_primary: RefCell::new(None),
        btn_secondary: RefCell::new(None),
        rail_foot: RefCell::new(None),
        btn_unload_link: RefCell::new(None),
    });
    let controller: Retained<AppController> = unsafe { msg_send![super(ctrl_alloc), init] };

    // Native macOS Menu Bar
    let menubar = NSMenu::new(mtm);
    let app_menu_item = NSMenuItem::new(mtm);
    menubar.addItem(&app_menu_item);
    let app_menu = NSMenu::initWithTitle(NSMenu::alloc(mtm), &NSString::from_str("VoidSony"));
    let check_upd = unsafe {
        NSMenuItem::initWithTitle_action_keyEquivalent(
            NSMenuItem::alloc(mtm),
            &NSString::from_str("Check for Updates…"),
            Some(sel!(onCheckUpdates:)),
            &NSString::from_str(""),
        )
    };
    unsafe { check_upd.setTarget(Some(&controller)) };
    app_menu.addItem(&check_upd);
    let report_bug = unsafe {
        NSMenuItem::initWithTitle_action_keyEquivalent(
            NSMenuItem::alloc(mtm),
            &NSString::from_str("Report a Bug…"),
            Some(sel!(onReportBug:)),
            &NSString::from_str(""),
        )
    };
    unsafe { report_bug.setTarget(Some(&controller)) };
    app_menu.addItem(&report_bug);
    app_menu.addItem(&NSMenuItem::separatorItem(mtm));
    let quit_item = unsafe {
        NSMenuItem::initWithTitle_action_keyEquivalent(
            NSMenuItem::alloc(mtm),
            &NSString::from_str("Quit VoidSony"),
            Some(sel!(terminate:)),
            &NSString::from_str("q"),
        )
    };
    app_menu.addItem(&quit_item);
    app_menu_item.setSubmenu(Some(&app_menu));
    app.setMainMenu(Some(&menubar));

    // Unified Window (1080 x 640, Flush Dark Titlebar)
    let style = NSWindowStyleMask::Titled
        | NSWindowStyleMask::Closable
        | NSWindowStyleMask::Miniaturizable
        | NSWindowStyleMask::FullSizeContentView;
    let win = unsafe {
        NSWindow::initWithContentRect_styleMask_backing_defer(
            NSWindow::alloc(mtm),
            NSRect::new(NSPoint::new(140.0, 120.0), NSSize::new(WIN_W, WIN_H)),
            style,
            NSBackingStoreType::Buffered,
            false,
        )
    };
    win.setTitle(&NSString::from_str("VoidSony"));
    win.setTitleVisibility(objc2_app_kit::NSWindowTitleVisibility::Hidden);
    win.setTitlebarAppearsTransparent(true);
    win.setMovableByWindowBackground(true);
    win.setBackgroundColor(Some(&color_rgb(COL_BG)));
    win.center();

    let content = win.contentView().expect("window has content view");
    set_layer_box(&content, Some(COL_BG), None, 0.0);

    // ========================================================================
    // 1. TOP CHROME BAR (y = 0..44)
    // ========================================================================
    let topbar = add_box(mtm, &content, WIN_H, 0.0, 0.0, WIN_W, TOP_H, COL_OBSIDIAN, None);
    let _ = add_hline(mtm, &content, WIN_H, 0.0, TOP_H, WIN_W);

    topbar.addSubview(&make_text(
        mtm,
        rect_td(TOP_H, 82.0, 13.0, 96.0, 18.0),
        "VoidSony",
        TextSpec {
            size: 13.5,
            weight: FW_SEMIBOLD,
            kern: -0.25,
            mono: false,
            align: NSTextAlignment::Left,
        },
        COL_INK_1,
    ));

    // Centered Obsidian Camera Body Dropdown Trigger (x = 448..632, w = 184, y = 9..35, h = 26)
    let camera_trigger = CameraDropdownTrigger::new(
        mtm,
        rect_td(TOP_H, 448.0, 9.0, 184.0, 26.0),
        &controller,
    );
    topbar.addSubview(&camera_trigger);
    *controller.ivars().camera_trigger.borrow_mut() = Some(camera_trigger);

    // Right Topbar: Report bug + LAN Remote + Webcam toggle + ··· Overflow
    topbar.addSubview(&VoidButton::new(
        mtm,
        rect_td(TOP_H, WIN_W - 294.0, 8.0, 82.0, 28.0),
        "Report bug",
        "Open a new GitHub issue on stefanpenner/void-sony",
        TAG_URL_BUG,
        BtnStyle::Ghost,
        TextSpec {
            size: 12.0,
            weight: FW_REGULAR,
            kern: -0.05,
            mono: false,
            align: NSTextAlignment::Center,
        },
        &controller,
    ));

    let btn_lan = VoidButton::new(
        mtm,
        rect_td(TOP_H, WIN_W - 206.0, 8.0, 66.0, 28.0),
        "  LAN",
        "Connect to a live Sony camera over Wi-Fi / Ethernet / USB-C Tether (VoidSony Link)",
        TAG_TOGGLE_LAN,
        BtnStyle::Ghost,
        TextSpec {
            size: 12.0,
            weight: FW_MEDIUM,
            kern: -0.05,
            mono: false,
            align: NSTextAlignment::Center,
        },
        &controller,
    );
    topbar.addSubview(&btn_lan);
    *controller.ivars().btn_lan.borrow_mut() = Some(btn_lan);

    let btn_webcam = VoidButton::new(
        mtm,
        rect_td(TOP_H, WIN_W - 134.0, 8.0, 82.0, 28.0),
        "  Webcam",
        "Stream laptop camera live inside the camera LCD",
        TAG_TOGGLE_WEBCAM,
        BtnStyle::Ghost,
        TextSpec {
            size: 12.0,
            weight: FW_MEDIUM,
            kern: -0.05,
            mono: false,
            align: NSTextAlignment::Center,
        },
        &controller,
    );
    topbar.addSubview(&btn_webcam);
    *controller.ivars().btn_webcam.borrow_mut() = Some(btn_webcam);

    let btn_more = VoidButton::new(
        mtm,
        rect_td(TOP_H, WIN_W - 46.0, 8.0, 34.0, 28.0),
        "···",
        "Tools, read-only check, dry-run, and updates",
        TAG_OPEN_OVERFLOW,
        BtnStyle::Ghost,
        TextSpec {
            size: 13.0,
            weight: FW_SEMIBOLD,
            kern: 0.4,
            mono: false,
            align: NSTextAlignment::Center,
        },
        &controller,
    );
    topbar.addSubview(&btn_more);

    // ========================================================================
    // 2. LEFT CAMERA STAGE (x = 0..756, y = 44..640)
    // ========================================================================
    let stage = CameraStageView::new(mtm, rect_td(WIN_H, 0.0, TOP_H, STAGE_W, STAGE_H));
    content.addSubview(&stage);
    *controller.ivars().stage_view.borrow_mut() = Some(stage.clone());

    let stage_code = make_text(
        mtm,
        rect_td(STAGE_H, 24.0, 12.0, 168.0, 16.0),
        "ILCE-1M2  ·  Ver. 4.00",
        TextSpec { size: 11.0, weight: FW_MEDIUM, kern: 0.15, mono: true, align: NSTextAlignment::Left },
        COL_INK_2,
    );
    stage.addSubview(&stage_code);
    *controller.ivars().stage_code_lbl.borrow_mut() = Some(stage_code);

    let stage_spec = make_text(
        mtm,
        rect_td(STAGE_H, 566.0, 12.0, 166.0, 16.0),
        "● Interactive — click to try",
        TextSpec { size: 11.5, weight: FW_MEDIUM, kern: -0.05, mono: false, align: NSTextAlignment::Right },
        COL_SAGE,
    );
    stage.addSubview(&stage_spec);
    *controller.ivars().stage_spec_lbl.borrow_mut() = Some(stage_spec);

    // Unclipped USB-C label beside the left port
    let usbc_lbl = make_text(
        mtm,
        rect_td(STAGE_H, 6.0, RIG_Y + 266.0, 30.0, 14.0),
        "USB",
        TextSpec { size: 8.5, weight: FW_SEMIBOLD, kern: 0.6, mono: true, align: NSTextAlignment::Center },
        COL_BLUE,
    );
    stage.addSubview(&usbc_lbl);
    *controller.ivars().usbc_lbl.borrow_mut() = Some(usbc_lbl);

    let hw_spec_txt = TextSpec {
        size: 9.5,
        weight: FW_SEMIBOLD,
        kern: 0.5,
        mono: false,
        align: NSTextAlignment::Center,
    };
    let dial_txt = TextSpec {
        size: 9.5,
        weight: FW_SEMIBOLD,
        kern: 0.4,
        mono: true,
        align: NSTextAlignment::Center,
    };
    let add_hw = |rx: f64, ry: f64, w: f64, h: f64, lbl: &str, hint: &str, tag: isize, st: BtnStyle, sp: TextSpec| {
        let b = VoidButton::new(
            mtm,
            rect_td(STAGE_H, RIG_X + rx, RIG_Y + ry, w, h),
            lbl,
            hint,
            tag,
            st,
            sp,
            &controller,
        );
        stage.addSubview(&b);
        b
    };

    // Left Shoulder Stacked Dials (a1 II & a1)
    let btn_drive = add_hw(
        44.0, 20.0, 140.0, 24.0, "DRIVE  ±",
        "Drive Mode Dial — Click or scroll burst speed",
        TAG_CAM_DRIVE, BtnStyle::HwDial, dial_txt,
    );
    *controller.ivars().btn_drive.borrow_mut() = Some(btn_drive);

    let btn_focus = add_hw(
        40.0, 47.0, 148.0, 20.0, "FOCUS  ±",
        "Focus Mode Dial — Click or scroll AF-C / AF-S / DMF / MF",
        TAG_CAM_FOCUS, BtnStyle::HwDial, dial_txt,
    );
    *controller.ivars().btn_focus.borrow_mut() = Some(btn_focus);

    // Right Top Deck
    let btn_mode = add_hw(
        386.0, 20.0, 90.0, 24.0, "MODE  M",
        "Mode Dial — Click to cycle M / A / S / P / MR",
        TAG_CAM_MODE, BtnStyle::HwDial, dial_txt,
    );
    *controller.ivars().btn_mode.borrow_mut() = Some(btn_mode);

    let btn_smq = add_hw(
        386.0, 47.0, 90.0, 20.0, "SUB  STILL",
        "Still / Movie / S&Q Sub-Dial — Set to STILL for USB",
        TAG_CAM_SMQ, BtnStyle::HwRect, dial_txt,
    );
    *controller.ivars().btn_smq.borrow_mut() = Some(btn_smq);

    let btn_top_slot1 = add_hw(
        482.0, 20.0, 48.0, 22.0, "C1",
        "C1 — Focus tab",
        TAG_CAM_TOP_SLOT1, BtnStyle::HwRect, hw_spec_txt,
    );
    *controller.ivars().btn_top_slot1.borrow_mut() = Some(btn_top_slot1);

    let _ = add_hw(
        482.0, 45.0, 48.0, 22.0, "C2",
        "C2 (Top Plate) — Capture tab",
        TAG_CAM_C2, BtnStyle::HwRect, hw_spec_txt,
    );

    let btn_ev = add_hw(
        536.0, 20.0, 64.0, 47.0, "DIAL R",
        "Rear Dial R — Click or scroll exposure",
        TAG_CAM_EV, BtnStyle::HwDial, dial_txt,
    );
    *controller.ivars().btn_ev.borrow_mut() = Some(btn_ev);

    let _ = add_hw(
        606.0, 20.0, 24.0, 25.0, "½",
        "Half-Press Shutter — Acquire AF Lock",
        TAG_CAM_HALF, BtnStyle::HwRect, dial_txt,
    );
    let _ = add_hw(
        632.0, 20.0, 48.0, 25.0, "SHOT",
        "Shutter Release — Space to capture frame",
        TAG_CAM_SHUTTER, BtnStyle::HwRect, hw_spec_txt,
    );
    let btn_power = add_hw(
        606.0, 48.0, 74.0, 19.0, "● ON",
        "Power Switch — Toggle camera power",
        TAG_CAM_POWER, BtnStyle::HwRect, dial_txt,
    );
    *controller.ivars().btn_power.borrow_mut() = Some(btn_power);

    // Rear Upper Row (above recessed monitor)
    let _ = add_hw(
        34.0, 83.0, 48.0, 28.0, "C3",
        "C3 / Protect — Video tab",
        TAG_CAM_C3, BtnStyle::HwRect, hw_spec_txt,
    );
    let btn_menu = add_hw(
        89.0, 83.0, 62.0, 28.0, "MENU",
        "MENU — Switch between VoidSony Menu and Live View (M)",
        TAG_CAM_MENU, BtnStyle::HwRect, hw_spec_txt,
    );
    *controller.ivars().btn_menu.borrow_mut() = Some(btn_menu);

    let chassis_badge = make_text(
        mtm,
        rect_td(STAGE_H, RIG_X + 210.0, RIG_Y + 89.0, 160.0, 16.0),
        "SONY   α1 II",
        TextSpec { size: 11.0, weight: FW_SEMIBOLD, kern: 0.8, mono: false, align: NSTextAlignment::Center },
        COL_INK_2,
    );
    stage.addSubview(&chassis_badge);
    *controller.ivars().chassis_badge_lbl.borrow_mut() = Some(chassis_badge);

    let btn_rear_evf = add_hw(
        482.0, 82.0, 30.0, 30.0, "",
        "MOVIE REC — Start / stop recording",
        TAG_CAM_REAR_EVF, BtnStyle::HwRecDot, hw_spec_txt,
    );
    *controller.ivars().btn_rear_evf.borrow_mut() = Some(btn_rear_evf);

    // Recessed Live 640x480 C99 VoidSony LCD (mounted at exact 464x348 4:3)
    let lcd = LcdView::new(
        mtm,
        rect_td(STAGE_H, RIG_X + MON_RX + 8.0, RIG_Y + MON_RY + 8.0, LCD_W, LCD_H),
        emu.clone(),
        interacted,
        &controller,
    );
    stage.addSubview(&lcd);
    *controller.ivars().lcd_view.borrow_mut() = Some(lcd.clone());

    // Rear Right Thumb Grip Column (x = ox+536..ox+672)
    let _ = add_hw(
        536.0, 84.0, 66.0, 23.0, "−",
        "Rear Dial − — Decrease value",
        TAG_CAM_REAR_CCW, BtnStyle::HwDial, dial_txt,
    );
    let _ = add_hw(
        606.0, 84.0, 66.0, 23.0, "+",
        "Rear Dial + — Increase value",
        TAG_CAM_REAR_CW, BtnStyle::HwDial, dial_txt,
    );
    let rear_dial_lbl = make_text(
        mtm,
        rect_td(STAGE_H, RIG_X + 536.0, RIG_Y + 111.0, 136.0, 12.0),
        "REAR DIAL L",
        TextSpec { size: 8.0, weight: FW_SEMIBOLD, kern: 1.0, mono: false, align: NSTextAlignment::Center },
        COL_INK_4,
    );
    stage.addSubview(&rear_dial_lbl);
    *controller.ivars().rear_dial_lbl.borrow_mut() = Some(rear_dial_lbl);

    let _ = add_hw(
        536.0, 132.0, 65.0, 30.0, "AF-ON",
        "AF-ON — Tracking autofocus",
        TAG_CAM_AFON, BtnStyle::HwRect, hw_spec_txt,
    );
    let btn_ael = add_hw(
        607.0, 132.0, 65.0, 30.0, "AEL",
        "AEL — Toggle Auto Exposure Lock",
        TAG_CAM_AEL, BtnStyle::HwRect, hw_spec_txt,
    );
    *controller.ivars().btn_ael.borrow_mut() = Some(btn_ael);

    // Circular Multi-Selector Joystick (centered over CAD circle at rx=536..612, ry=182..258)
    let arrow_spec = TextSpec { size: 8.5, weight: FW_SEMIBOLD, kern: 0.0, mono: false, align: NSTextAlignment::Center };
    let _ = add_hw(564.0, 184.0, 20.0, 18.0, "▲", "Joystick Up", TAG_CAM_JOY_U, BtnStyle::HwArrow, arrow_spec);
    let _ = add_hw(564.0, 238.0, 20.0, 18.0, "▼", "Joystick Down", TAG_CAM_JOY_D, BtnStyle::HwArrow, arrow_spec);
    let _ = add_hw(538.0, 210.0, 18.0, 20.0, "◀", "Joystick Left", TAG_CAM_JOY_L, BtnStyle::HwArrow, arrow_spec);
    let _ = add_hw(592.0, 210.0, 18.0, 20.0, "▶", "Joystick Right", TAG_CAM_JOY_R, BtnStyle::HwArrow, arrow_spec);
    let _ = add_hw(560.0, 206.0, 28.0, 28.0, "", "Joystick Center Press (OK)", TAG_CAM_OK, BtnStyle::HwCircle, arrow_spec);

    let _ = add_hw(
        622.0, 203.0, 50.0, 34.0, "Fn",
        "Fn — Quick function menu (F)",
        TAG_CAM_FN, BtnStyle::HwRect, hw_spec_txt,
    );

    // Circular Control Wheel (centered over CAD wheel at rx=546..662, ry=274..390)
    let cw_lbl = TextSpec { size: 8.5, weight: FW_SEMIBOLD, kern: 0.4, mono: false, align: NSTextAlignment::Center };
    let _ = add_hw(584.0, 280.0, 40.0, 18.0, "DISP", "DISP — Cycle Live View HUD (I)", TAG_CAM_WHEEL_U, BtnStyle::HwArrow, cw_lbl);
    let _ = add_hw(584.0, 368.0, 40.0, 18.0, "EV", "Control Wheel Down — Exposure", TAG_CAM_WHEEL_D, BtnStyle::HwArrow, cw_lbl);
    let _ = add_hw(550.0, 322.0, 32.0, 20.0, "DRV", "Control Wheel Left — Drive", TAG_CAM_WHEEL_L, BtnStyle::HwArrow, cw_lbl);
    let _ = add_hw(626.0, 322.0, 32.0, 20.0, "ISO", "Control Wheel Right — ISO", TAG_CAM_WHEEL_R, BtnStyle::HwArrow, cw_lbl);
    let _ = add_hw(585.0, 313.0, 38.0, 38.0, "OK", "Center OK — Confirm / Select (Enter)", TAG_CAM_OK, BtnStyle::HwCircle, cw_lbl);

    let _ = add_hw(
        546.0, 398.0, 55.0, 20.0, "⟲",
        "Rotate Control Wheel CCW",
        TAG_CAM_FRONT_CCW, BtnStyle::HwRect, dial_txt,
    );
    let _ = add_hw(
        607.0, 398.0, 55.0, 20.0, "⟳",
        "Rotate Control Wheel CW",
        TAG_CAM_FRONT_CW, BtnStyle::HwRect, dial_txt,
    );

    // Bottom Playback + C4/Trash
    let btn_play = add_hw(
        536.0, 436.0, 65.0, 30.0, "▶",
        "Playback — Review captured shots (V)",
        TAG_CAM_PLAY, BtnStyle::HwRect, hw_spec_txt,
    );
    *controller.ivars().btn_play.borrow_mut() = Some(btn_play);

    let _ = add_hw(
        607.0, 436.0, 65.0, 30.0, "C4 🗑",
        "C4 / Trash — System tab in Live View, Back / Delete in Menu & Playback",
        TAG_CAM_C4, BtnStyle::HwRect, hw_spec_txt,
    );

    // a1 II Exclusive Front-Grip C5 Speed Boost Tab
    let btn_c5 = add_hw(
        34.0, 496.0, 152.0, 20.0, "C5  FRONT SPEED BOOST",
        "C5 (α1 II Front Button) — Continuous Shooting Speed Boost",
        TAG_CAM_C5, BtnStyle::HwRect,
        TextSpec { size: 8.5, weight: FW_SEMIBOLD, kern: 0.6, mono: false, align: NSTextAlignment::Center },
    );
    *controller.ivars().btn_c5.borrow_mut() = Some(btn_c5);

    // Front Command Dial on Front-Right Grip Edge (Present on all 3 bodies: a1 II, a1, a7R V)
    let _ = add_box(mtm, &stage, STAGE_H, RIG_X + 536.0, RIG_Y + 496.0, 82.0, 20.0, (15, 18, 27), Some((COL_CAD, 1.0)));
    stage.addSubview(&make_text(
        mtm,
        rect_td(STAGE_H, RIG_X + 538.0, RIG_Y + 500.0, 78.0, 12.0),
        "FRONT DIAL",
        TextSpec { size: 8.0, weight: FW_SEMIBOLD, kern: 0.8, mono: false, align: NSTextAlignment::Center },
        COL_INK_3,
    ));
    let _ = add_hw(
        618.0, 496.0, 27.0, 20.0, "−",
        "Front Command Dial − ([)",
        TAG_CAM_FRONT_CCW, BtnStyle::HwDial, dial_txt,
    );
    let _ = add_hw(
        645.0, 496.0, 27.0, 20.0, "+",
        "Front Command Dial + (])",
        TAG_CAM_FRONT_CW, BtnStyle::HwDial, dial_txt,
    );

    // Stage Footer Readout (Zero LCD Toasts — clean status bar below camera)
    let footer_dot = add_box(mtm, &stage, STAGE_H, 24.0, STAGE_H - 22.0, 6.0, 6.0, COL_SAGE, None);
    *controller.ivars().footer_dot.borrow_mut() = Some(footer_dot);

    let footer_lbl = make_text(
        mtm,
        rect_td(STAGE_H, 38.0, STAGE_H - 27.0, 356.0, 16.0),
        "Click the camera screen or any hardware control",
        TextSpec { size: 11.5, weight: FW_REGULAR, kern: -0.05, mono: false, align: NSTextAlignment::Left },
        COL_INK_2,
    );
    stage.addSubview(&footer_lbl);
    *controller.ivars().footer_lbl.borrow_mut() = Some(footer_lbl.clone());
    lcd.set_log_label(footer_lbl);

    stage.addSubview(&make_text(
        mtm,
        rect_td(STAGE_H, STAGE_W - 354.0, STAGE_H - 27.0, 330.0, 16.0),
        "Scroll · M Menu · T Style · L Layout · Space Shutter",
        TextSpec { size: 10.5, weight: FW_REGULAR, kern: 0.0, mono: true, align: NSTextAlignment::Right },
        COL_INK_3,
    ));

    // Centered Side-by-Side Obsidian Layout + Theme Dropdown Triggers above the camera rig
    // Layout: x = 196..378 (w = 182), 8 px gap, Theme: x = 386..560 (w = 174)
    let layout_trigger = LayoutDropdownTrigger::new(
        mtm,
        rect_td(STAGE_H, 196.0, 8.0, 182.0, 24.0),
        emu.clone(),
        &controller,
    );
    stage.addSubview(&layout_trigger);
    *controller.ivars().layout_trigger.borrow_mut() = Some(layout_trigger);

    let theme_trigger = ThemeDropdownTrigger::new(
        mtm,
        rect_td(STAGE_H, 386.0, 8.0, 174.0, 24.0),
        emu.clone(),
        &controller,
    );
    stage.addSubview(&theme_trigger);
    *controller.ivars().theme_trigger.borrow_mut() = Some(theme_trigger);

    // ========================================================================
    // 3. RIGHT USB STATE-MACHINE RAIL (x = 756..1080, y = 44..640)
    // ========================================================================
    let rail = add_box(mtm, &content, WIN_H, STAGE_W, TOP_H, RAIL_W, STAGE_H, COL_OBSIDIAN, None);
    let _ = add_vline(mtm, &content, WIN_H, STAGE_W, TOP_H, STAGE_H);

    let rx = 26.0;
    let rw = RAIL_W - rx * 2.0; // 272.0

    let rail_dot = add_box(mtm, &rail, STAGE_H, rx, 36.0, 6.0, 6.0, COL_INK_4, None);
    *controller.ivars().rail_dot.borrow_mut() = Some(rail_dot);

    let rail_eyebrow = make_text(
        mtm,
        rect_td(STAGE_H, rx + 14.0, 31.0, rw - 14.0, 16.0),
        "No camera connected",
        TextSpec { size: 12.0, weight: FW_MEDIUM, kern: -0.05, mono: false, align: NSTextAlignment::Left },
        COL_INK_2,
    );
    rail.addSubview(&rail_eyebrow);
    *controller.ivars().rail_eyebrow.borrow_mut() = Some(rail_eyebrow);

    let rail_title = make_text(
        mtm,
        rect_td(STAGE_H, rx, 56.0, rw, 34.0),
        "Connect your α1 II",
        TextSpec { size: 25.0, weight: FW_MEDIUM, kern: -0.65, mono: false, align: NSTextAlignment::Left },
        COL_INK_1,
    );
    rail.addSubview(&rail_title);
    *controller.ivars().rail_title.borrow_mut() = Some(rail_title);

    let rail_sub = NSTextField::initWithFrame(NSTextField::alloc(mtm), rect_td(STAGE_H, rx, 94.0, rw, 60.0));
    rail_sub.setEditable(false);
    rail_sub.setSelectable(false);
    rail_sub.setBordered(false);
    rail_sub.setBezeled(false);
    rail_sub.setDrawsBackground(false);
    rail_sub.setMaximumNumberOfLines(4);
    rail_sub.setPreferredMaxLayoutWidth(rw);
    rail.addSubview(&rail_sub);
    *controller.ivars().rail_sub.borrow_mut() = Some(rail_sub);

    // 4 clean horizontal rows (steps / specs / loading ledger)
    let rows_y0 = 172.0;
    let row_h = 38.0;
    for i in 0..4 {
        let ry = rows_y0 + (i as f64) * row_h;
        let line = add_hline(mtm, &rail, STAGE_H, rx, ry, rw);
        let left = make_text(
            mtm,
            rect_td(STAGE_H, rx, ry + 10.0, 128.0, 18.0),
            "",
            TextSpec { size: 12.5, weight: FW_REGULAR, kern: 0.0, mono: false, align: NSTextAlignment::Left },
            COL_INK_3,
        );
        let right = make_text(
            mtm,
            rect_td(STAGE_H, rx + 28.0, ry + 10.0, rw - 28.0, 18.0),
            "",
            TextSpec { size: 12.5, weight: FW_MEDIUM, kern: 0.0, mono: false, align: NSTextAlignment::Right },
            COL_INK_1,
        );
        rail.addSubview(&left);
        rail.addSubview(&right);
        controller.ivars().row_lines.borrow_mut().push(line);
        controller.ivars().row_lefts.borrow_mut().push(left);
        controller.ivars().row_rights.borrow_mut().push(right);
    }
    let row_bottom = add_hline(mtm, &rail, STAGE_H, rx, rows_y0 + 4.0 * row_h, rw);
    *controller.ivars().row_bottom_line.borrow_mut() = Some(row_bottom);

    // Collapsible Log Toggle + Monospace Log ScrollView
    let btn_log = VoidButton::new(
        mtm,
        rect_td(STAGE_H, rx, 330.0, 72.0, 20.0),
        "Log ▸",
        "Show or hide USB transfer log",
        TAG_TOGGLE_LOG,
        BtnStyle::Link,
        TextSpec { size: 11.0, weight: FW_MEDIUM, kern: 0.1, mono: true, align: NSTextAlignment::Left },
        &controller,
    );
    btn_log.setHidden(true);
    rail.addSubview(&btn_log);
    *controller.ivars().btn_log_toggle.borrow_mut() = Some(btn_log);

    let scroll = NSScrollView::initWithFrame(
        NSScrollView::alloc(mtm),
        rect_td(STAGE_H, rx, 354.0, rw, 72.0),
    );
    scroll.setHasVerticalScroller(true);
    scroll.setDrawsBackground(true);
    scroll.setBackgroundColor(&color_rgb(COL_BG));
    set_layer_box(&scroll, Some(COL_BG), Some((COL_SEAM, 1.0)), 0.0);

    let tv = NSTextView::initWithFrame(
        NSTextView::alloc(mtm),
        NSRect::new(NSPoint::new(0.0, 0.0), NSSize::new(rw - 4.0, 84.0)),
    );
    tv.setEditable(false);
    tv.setSelectable(true);
    tv.setDrawsBackground(true);
    tv.setBackgroundColor(&color_rgb(COL_BG));
    tv.setTextContainerInset(NSSize::new(8.0, 8.0));
    scroll.setDocumentView(Some(&tv));
    scroll.setHidden(true);
    rail.addSubview(&scroll);
    *controller.ivars().log_scroll.borrow_mut() = Some(scroll);
    *controller.ivars().log_text.borrow_mut() = Some(tv);

    // Bottom Rail CTAs & Footer
    let btn_primary = VoidButton::new(
        mtm,
        rect_td(STAGE_H, rx, STAGE_H - 180.0, rw, 44.0),
        "Load VoidSony",
        "Load VoidSony into camera temporary RAM over USB",
        TAG_ACT_INSTALL,
        BtnStyle::Primary,
        TextSpec { size: 13.5, weight: FW_MEDIUM, kern: -0.1, mono: false, align: NSTextAlignment::Center },
        &controller,
    );
    rail.addSubview(&btn_primary);
    *controller.ivars().btn_primary.borrow_mut() = Some(btn_primary);

    let btn_secondary = VoidButton::new(
        mtm,
        rect_td(STAGE_H, rx, STAGE_H - 130.0, rw, 34.0),
        "Run read-only check first",
        "Verify firmware pins with zero writes",
        TAG_ACT_CHECK,
        BtnStyle::Secondary,
        TextSpec { size: 12.5, weight: FW_MEDIUM, kern: -0.05, mono: false, align: NSTextAlignment::Center },
        &controller,
    );
    rail.addSubview(&btn_secondary);
    *controller.ivars().btn_secondary.borrow_mut() = Some(btn_secondary);

    let rail_foot = NSTextField::initWithFrame(
        NSTextField::alloc(mtm),
        rect_td(STAGE_H, rx, STAGE_H - 92.0, rw, 26.0),
    );
    rail_foot.setEditable(false);
    rail_foot.setSelectable(false);
    rail_foot.setBordered(false);
    rail_foot.setBezeled(false);
    rail_foot.setDrawsBackground(false);
    rail_foot.setMaximumNumberOfLines(2);
    rail_foot.setPreferredMaxLayoutWidth(rw);
    rail.addSubview(&rail_foot);
    *controller.ivars().rail_foot.borrow_mut() = Some(rail_foot);

    let btn_unload = VoidButton::new(
        mtm,
        rect_td(STAGE_H, rx + rw - 110.0, STAGE_H - 92.0, 110.0, 20.0),
        "Unload over USB",
        "Restore stock Sony menu in RAM over USB",
        TAG_ACT_REVERT,
        BtnStyle::Link,
        TextSpec { size: 11.5, weight: FW_REGULAR, kern: -0.05, mono: false, align: NSTextAlignment::Right },
        &controller,
    );
    btn_unload.setHidden(true);
    rail.addSubview(&btn_unload);
    *controller.ivars().btn_unload_link.borrow_mut() = Some(btn_unload);

    // Architectural Caution Plate: Experimental & No-Warranty Notice (always visible)
    let warn_plate = NSView::initWithFrame(
        NSView::alloc(mtm),
        rect_td(STAGE_H, rx, STAGE_H - 64.0, rw, 24.0),
    );
    set_layer_box(&warn_plate, Some((28, 24, 14)), Some(((74, 62, 32), 1.0)), 0.0);
    let warn_bar = NSView::initWithFrame(
        NSView::alloc(mtm),
        rect_td(24.0, 0.0, 0.0, 2.0, 24.0),
    );
    set_layer_box(&warn_bar, Some(COL_AMBER), None, 0.0);
    warn_plate.addSubview(&warn_bar);
    warn_plate.addSubview(&make_text(
        mtm,
        rect_td(24.0, 9.0, 4.0, rw - 14.0, 16.0),
        "Experimental · No warranty · Use at your own risk.",
        TextSpec { size: 10.5, weight: FW_MEDIUM, kern: -0.05, mono: false, align: NSTextAlignment::Left },
        COL_AMBER,
    ));
    rail.addSubview(&warn_plate);

    // Subtle Creator Credit Strip (@stefanpenner · GitHub · Twitter · Instagram)
    let _ = add_hline(mtm, &rail, STAGE_H, rx, STAGE_H - 34.0, rw);
    rail.addSubview(&make_text(
        mtm,
        rect_td(STAGE_H, rx, STAGE_H - 25.0, 96.0, 16.0),
        "@stefanpenner",
        TextSpec { size: 10.5, weight: FW_REGULAR, kern: 0.0, mono: false, align: NSTextAlignment::Left },
        COL_INK_4,
    ));
    let credit_spec = TextSpec {
        size: 10.5,
        weight: FW_REGULAR,
        kern: 0.0,
        mono: false,
        align: NSTextAlignment::Right,
    };
    rail.addSubview(&VoidButton::new(
        mtm,
        rect_td(STAGE_H, rx + rw - 162.0, STAGE_H - 27.0, 44.0, 18.0),
        "GitHub",
        "github.com/stefanpenner/void-sony",
        TAG_URL_GITHUB,
        BtnStyle::Link,
        credit_spec,
        &controller,
    ));
    rail.addSubview(&VoidButton::new(
        mtm,
        rect_td(STAGE_H, rx + rw - 114.0, STAGE_H - 27.0, 44.0, 18.0),
        "Twitter",
        "twitter.com/stefanpenner",
        TAG_URL_TWITTER,
        BtnStyle::Link,
        credit_spec,
        &controller,
    ));
    rail.addSubview(&VoidButton::new(
        mtm,
        rect_td(STAGE_H, rx + rw - 66.0, STAGE_H - 27.0, 66.0, 18.0),
        "Instagram",
        "instagram.com/stefanpenner",
        TAG_URL_INSTAGRAM,
        BtnStyle::Link,
        credit_spec,
        &controller,
    ));

    // ========================================================================
    // 4. TOP-MOST UNIFIED DROPDOWN SCRIM + OBSIDIAN POPOVER OVERLAYS
    // ========================================================================
    let dropdown_scrim = DropdownScrim::new(
        mtm,
        rect_td(WIN_H, 0.0, 0.0, WIN_W, WIN_H),
        &controller,
    );
    content.addSubview(&dropdown_scrim);
    *controller.ivars().dropdown_scrim.borrow_mut() = Some(dropdown_scrim);

    let camera_menu = CameraDropdownMenu::new(
        mtm,
        rect_td(WIN_H, 418.0, 38.0, 244.0, CAMERA_MENU_H),
        &controller,
    );
    content.addSubview(&camera_menu);
    *controller.ivars().camera_menu.borrow_mut() = Some(camera_menu);

    let layout_menu = LayoutDropdownMenu::new(
        mtm,
        rect_td(WIN_H, 173.0, TOP_H + 35.0, 228.0, LAYOUT_MENU_H),
        emu.clone(),
        &controller,
    );
    content.addSubview(&layout_menu);
    *controller.ivars().layout_menu.borrow_mut() = Some(layout_menu);

    let theme_menu = ThemeDropdownMenu::new(
        mtm,
        rect_td(WIN_H, 359.0, TOP_H + 35.0, 228.0, THEME_MENU_H),
        emu,
        &controller,
    );
    content.addSubview(&theme_menu);
    *controller.ivars().theme_menu.borrow_mut() = Some(theme_menu);

    let _ = AnyClass::get(c"NSObject");

    // Re-wire secondary button tag dynamically when Done/Error vs Emulated-Connected:
    // Let's handle Done/Dismiss cleanly inside handle_tag by checking rail mode!
    controller.select_body(DEFAULT_BODY_ID);
    if let Ok(url) = std::env::var("VOIDSONY_LINK_URL") {
        if !url.trim().is_empty() {
            let res = controller.ivars().emu.borrow_mut().connect_link(&url);
            match res {
                Ok(msg) => controller.set_footer_hint(&msg),
                Err(e) => controller.set_footer_hint(&format!("LAN connect failed: {e}")),
            }
            controller.sync_camera_buttons();
        }
    }

    let _timer = unsafe {
        NSTimer::scheduledTimerWithTimeInterval_target_selector_userInfo_repeats(
            1.0 / 30.0,
            &controller,
            sel!(onTick:),
            None,
            true,
        )
    };

    win.makeKeyAndOrderFront(None);
    win.makeFirstResponder(Some(&lcd));
    #[allow(deprecated)]
    app.activateIgnoringOtherApps(true);

    app.run();
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn body_catalog_covers_all_9_bionz_xr_bodies_in_order() {
        let expected_ids = [
            "a1m2_400",
            "a9m3_400",
            "a1_400",
            "a7r5_400",
            "a7cm2_201",
            "a7cr_201",
            "a6700_200",
            "fx2_101",
            "zve10m2_102",
        ];
        assert_eq!(BODY_CATALOG.len(), 9);
        assert_eq!(voidsony::pins::BODIES.len(), 9);
        for (idx, id) in expected_ids.iter().enumerate() {
            let entry = BODY_CATALOG[idx];
            assert_eq!(entry.id, *id);
            assert!(
                find_body(id).is_ok(),
                "BODY_CATALOG entry {id} must exist in voidsony::pins::BODIES"
            );
            assert_eq!(hw_spec(id).id, *id);
            assert_eq!(body_catalog_index(id), idx);
            assert_eq!(entry.verified, *id == "a1m2_400");
        }
        assert_eq!(hw_spec("unknown_body").id, "a1m2_400");
        assert!(hw_spec("a9m3_400").has_c5);
        assert!(hw_spec("a1_400").ev_marked);
        assert!(!hw_spec("a1_400").has_smq);
        assert!(hw_spec("a7r5_400").four_axis_hinge);
        assert!(!hw_spec("a7cm2_201").four_axis_hinge);
    }
}
