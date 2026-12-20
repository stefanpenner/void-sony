pub mod updater;

use crate::emu::{
    Emulator, HuiEvt, EMU_HEIGHT, EMU_WIDTH, LAYOUT_ACCENTS, LAYOUT_COUNT, LAYOUT_NAMES,
    LAYOUT_SUBTITLES, THEME_ACCENTS, THEME_COUNT, THEME_NAMES, THEME_SUBTITLES,
};
use crate::installer::{Action, InstallerBridge};
use std::cell::RefCell;
use std::ffi::OsStr;
use std::os::windows::ffi::OsStrExt;
use std::thread;
use voidsony::pins::{find_body, DEFAULT_BODY_ID};
use windows::core::PCWSTR;
use windows::Win32::Foundation::{COLORREF, HINSTANCE, HWND, LPARAM, LRESULT, POINT, RECT, WPARAM};
use windows::Win32::Graphics::Dwm::{DwmSetWindowAttribute, DWMWA_USE_IMMERSIVE_DARK_MODE};
use windows::Win32::Graphics::Gdi::{
    BeginPaint, CreateFontW, CreatePen, CreateSolidBrush, DeleteObject, DrawTextW, Ellipse,
    EndPaint, FillRect, InvalidateRect, LineTo, MoveToEx, Polygon, Rectangle, SelectObject,
    SetBkMode, SetTextColor, StretchDIBits, BITMAPINFO, BITMAPINFOHEADER, BI_RGB,
    CLEARTYPE_QUALITY, DIB_RGB_COLORS, DRAW_TEXT_FORMAT, DT_CENTER, DT_LEFT, DT_RIGHT,
    DT_SINGLELINE, DT_VCENTER, DT_WORDBREAK, HBRUSH, HDC, HFONT, PAINTSTRUCT, PS_SOLID, SRCCOPY,
    TRANSPARENT,
};
use windows::Win32::System::LibraryLoader::GetModuleHandleW;
use windows::Win32::UI::Input::KeyboardAndMouse::{
    GetKeyState, ReleaseCapture, SetCapture, TrackMouseEvent, TME_LEAVE, TRACKMOUSEEVENT, VK_BACK,
    VK_CONTROL, VK_DOWN, VK_ESCAPE, VK_LEFT, VK_RETURN, VK_RIGHT, VK_SHIFT, VK_SPACE, VK_UP,
};
use windows::Win32::UI::WindowsAndMessaging::{
    CreateWindowExW, DefWindowProcW, DispatchMessageW, GetMessageW, LoadCursorW, PostQuitMessage,
    RegisterClassW, SetCursor, SetTimer, SetWindowTextW, ShowWindow, TranslateMessage,
    CW_USEDEFAULT, ES_AUTOVSCROLL, ES_MULTILINE, ES_READONLY, IDC_ARROW, IDC_HAND, MSG, SW_HIDE,
    SW_SHOW, WM_CLOSE, WM_CTLCOLORSTATIC, WM_DESTROY, WM_KEYDOWN, WM_LBUTTONDOWN, WM_LBUTTONUP,
    WM_MOUSEMOVE, WM_MOUSEWHEEL, WM_PAINT, WM_TIMER, WNDCLASSW, WS_CHILD, WS_MINIMIZEBOX,
    WS_OVERLAPPED, WS_SYSMENU, WS_VISIBLE, WS_VSCROLL,
};

const WM_MOUSELEAVE: u32 = 0x02A3;

// Unified 1080 x 640 Live-Camera Workbench (matches macOS AppKit & docs/index.html)
const CLIENT_W: i32 = 1080;
const CLIENT_H: i32 = 640;
const WIN_W: i32 = CLIENT_W + 16;
const WIN_H: i32 = CLIENT_H + 38;
const TOP_H: i32 = 44;
const RAIL_W: i32 = 324;
const STAGE_W: i32 = CLIENT_W - RAIL_W; // 756

const RIG_X: i32 = 26;
const RIG_Y: i32 = TOP_H + 36; // 80
const MON_RX: i32 = 34;
const MON_RY: i32 = 118;
const LCD_X: i32 = RIG_X + MON_RX + 8; // 68
const LCD_Y: i32 = RIG_Y + MON_RY + 8; // 206
const LCD_W: i32 = 464;
const LCD_H: i32 = 348;

const MENU_PAD_Y: i32 = 5;
const MENU_ROW_H: i32 = 30;

const CAMERA_DROP_RECT: RECT = RECT {
    left: 440,
    top: 10,
    right: 640,
    bottom: 34,
};
const CAMERA_MENU_RECT: RECT = RECT {
    left: 410,
    top: 37,
    right: 670,
    bottom: 37 + MENU_PAD_Y * 2 + CAMERA_COUNT * MENU_ROW_H,
};

const LAYOUT_DROP_RECT: RECT = RECT {
    left: 198,
    top: TOP_H + 7,
    right: 374,
    bottom: TOP_H + 31,
};
const LAYOUT_MENU_RECT: RECT = RECT {
    left: 172,
    top: TOP_H + 34,
    right: 400,
    bottom: TOP_H + 34 + MENU_PAD_Y * 2 + LAYOUT_COUNT * MENU_ROW_H,
};

const THEME_DROP_RECT: RECT = RECT {
    left: 382,
    top: TOP_H + 7,
    right: 558,
    bottom: TOP_H + 31,
};
const THEME_MENU_RECT: RECT = RECT {
    left: 356,
    top: TOP_H + 34,
    right: 584,
    bottom: TOP_H + 34 + MENU_PAD_Y * 2 + THEME_COUNT * MENU_ROW_H,
};

const TIMER_ID: usize = 1;

fn rgb(r: u8, g: u8, b: u8) -> COLORREF {
    COLORREF((r as u32) | ((g as u32) << 8) | ((b as u32) << 16))
}

const C_BG: (u8, u8, u8) = (5, 5, 7);
const C_OBSIDIAN: (u8, u8, u8) = (9, 10, 14);
const C_SURFACE: (u8, u8, u8) = (17, 20, 29);
const C_HOVER: (u8, u8, u8) = (26, 31, 44);
const C_PRESS: (u8, u8, u8) = (36, 44, 62);
const C_SEAM: (u8, u8, u8) = (27, 30, 41);
const C_CAD: (u8, u8, u8) = (50, 56, 76);
const C_CAD_HI: (u8, u8, u8) = (76, 86, 115);

const C_BLUE: (u8, u8, u8) = (122, 162, 240);
const C_BLUE_BTN: (u8, u8, u8) = (42, 71, 125);
const C_BLUE_BTN_HOVER: (u8, u8, u8) = (53, 88, 152);
const C_BLUE_BTN_PRESS: (u8, u8, u8) = (34, 58, 104);
const C_BLUE_BTN_EDGE: (u8, u8, u8) = (84, 124, 196);

const C_INK_1: (u8, u8, u8) = (243, 245, 249);
const C_INK_2: (u8, u8, u8) = (158, 164, 184);
const C_INK_3: (u8, u8, u8) = (102, 109, 130);
const C_INK_4: (u8, u8, u8) = (66, 72, 91);

const C_SAGE: (u8, u8, u8) = (110, 207, 176);
const C_SAGE_BG: (u8, u8, u8) = (16, 36, 31);
const C_AMBER: (u8, u8, u8) = (240, 208, 112);
const C_AMBER_BG: (u8, u8, u8) = (38, 33, 18);
const C_RED: (u8, u8, u8) = (229, 72, 77);
const C_RED_BG: (u8, u8, u8) = (46, 17, 20);

fn c(t: (u8, u8, u8)) -> COLORREF {
    rgb(t.0, t.1, t.2)
}

fn wide(s: &str) -> Vec<u16> {
    OsStr::new(s).encode_wide().chain(Some(0)).collect()
}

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
    hinge_4axis: bool,
    ev_marked: bool,
}

const CAMERA_SPECS: [BodyHwSpec; 9] = [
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
        hinge_4axis: true,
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
        hinge_4axis: true,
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
        hinge_4axis: false,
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
        hinge_4axis: true,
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
        hinge_4axis: false,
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
        hinge_4axis: false,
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
        hinge_4axis: false,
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
        hinge_4axis: false,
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
        hinge_4axis: false,
        ev_marked: false,
    },
];

const CAMERA_COUNT: i32 = CAMERA_SPECS.len() as i32;

fn hw_spec(body_id: &str) -> BodyHwSpec {
    CAMERA_SPECS
        .iter()
        .copied()
        .find(|s| s.id == body_id)
        .unwrap_or(CAMERA_SPECS[0])
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum DropKind {
    Camera,
    Layout,
    Theme,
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
    Ghost,
    Primary,
    Secondary,
    Link,
    HwRect,
    HwDial,
    HwCircle,
    HwArrow,
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum BtnKind {
    CheckUpdates,
    DryRun,
    ToggleLog,
    PrimaryAct,
    SecondaryAct,
    UnloadAct,
    OpenUrl(&'static str),
    CamDrive,
    CamFocus,
    CamMode,
    CamSmq,
    CamTopSlot1,
    CamC(i32),
    CamEv,
    CamHalf,
    CamShutter,
    CamPower,
    CamRearEvf,
    CamAfOn,
    CamAel,
    CamPlay,
    CamC4Smart,
    CamWheel(i32),
    Emu(HuiEvt),
}

#[derive(Clone)]
struct UiButton {
    rect: RECT,
    label: String,
    kind: BtnKind,
    style: BtnStyle,
}

struct WinState {
    emu: Emulator,
    bridge: InstallerBridge,
    selected_body: &'static str,
    has_interacted: bool,
    log_expanded: bool,
    dragging_lcd: bool,
    open_drop: Option<DropKind>,
    hovered_drop: Option<DropKind>,
    drop_menu_hover: Option<usize>,
    hover_idx: Option<usize>,
    pressed_idx: Option<usize>,
    tracking_mouse: bool,
    buttons: Vec<UiButton>,
    log_hwnd: HWND,
    log_brush: HBRUSH,
    font_brand: HFONT,
    font_title: HFONT,
    font_cta: HFONT,
    font_ui: HFONT,
    font_hw: HFONT,
    font_menu_bold: HFONT,
    font_small: HFONT,
    font_mono: HFONT,
    last_log_count: usize,
    tick_count: u32,
    auto_selected_usb: bool,
    emu_hint: String,
}

thread_local! {
    static STATE: RefCell<Option<WinState>> = const { RefCell::new(None) };
}

fn compute_rail_mode(snap: &crate::installer::InstallerSnapshot) -> RailMode {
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

fn build_buttons() -> Vec<UiButton> {
    let mut btns = Vec::new();
    let mut add = |x: i32, y: i32, w: i32, h: i32, label: &str, kind: BtnKind, style: BtnStyle| {
        btns.push(UiButton {
            rect: RECT {
                left: x,
                top: y,
                right: x + w,
                bottom: y + h,
            },
            label: label.to_string(),
            kind,
            style,
        });
    };

    // Top Bar Utilities (Camera selector is a custom-drawn obsidian dropdown)
    add(CLIENT_W - 246, 8, 82, 28, "Report bug", BtnKind::OpenUrl("https://github.com/stefanpenner/void-sony/issues/new?labels=bug&title=%5BWindows%5D%20"), BtnStyle::Ghost);
    add(
        CLIENT_W - 160,
        8,
        72,
        28,
        "Dry-Run",
        BtnKind::DryRun,
        BtnStyle::Ghost,
    );
    add(
        CLIENT_W - 84,
        8,
        72,
        28,
        "Updates",
        BtnKind::CheckUpdates,
        BtnStyle::Ghost,
    );

    // Camera Hardware Buttons (relative to RIG_X, RIG_Y)
    let ox = RIG_X;
    let oy = RIG_Y;

    // Left shoulder stacked dials (a1 II & a1)
    add(
        ox + 44,
        oy + 20,
        140,
        24,
        "DRIVE ±",
        BtnKind::CamDrive,
        BtnStyle::HwDial,
    );
    add(
        ox + 40,
        oy + 47,
        148,
        20,
        "FOCUS ±",
        BtnKind::CamFocus,
        BtnStyle::HwDial,
    );

    // Right top deck
    add(
        ox + 386,
        oy + 20,
        90,
        24,
        "MODE M",
        BtnKind::CamMode,
        BtnStyle::HwDial,
    );
    add(
        ox + 386,
        oy + 47,
        90,
        20,
        "SUB STILL",
        BtnKind::CamSmq,
        BtnStyle::HwRect,
    );
    add(
        ox + 482,
        oy + 20,
        48,
        22,
        "C1",
        BtnKind::CamTopSlot1,
        BtnStyle::HwRect,
    );
    add(
        ox + 482,
        oy + 45,
        48,
        22,
        "C2",
        BtnKind::CamC(2),
        BtnStyle::HwRect,
    );
    add(
        ox + 536,
        oy + 20,
        64,
        47,
        "DIAL R",
        BtnKind::CamEv,
        BtnStyle::HwDial,
    );
    add(
        ox + 606,
        oy + 20,
        24,
        25,
        "1/2",
        BtnKind::CamHalf,
        BtnStyle::HwRect,
    );
    add(
        ox + 632,
        oy + 20,
        48,
        25,
        "SHOT",
        BtnKind::CamShutter,
        BtnStyle::HwRect,
    );
    add(
        ox + 606,
        oy + 48,
        74,
        19,
        "ON",
        BtnKind::CamPower,
        BtnStyle::HwRect,
    );

    // Rear upper strip
    add(
        ox + 34,
        oy + 83,
        48,
        28,
        "C3",
        BtnKind::CamC(3),
        BtnStyle::HwRect,
    );
    add(
        ox + 89,
        oy + 83,
        62,
        28,
        "MENU",
        BtnKind::Emu(HuiEvt::BtnMenu),
        BtnStyle::HwRect,
    );
    add(
        ox + 482,
        oy + 82,
        30,
        30,
        "REC",
        BtnKind::CamRearEvf,
        BtnStyle::HwCircle,
    );

    // Rear right grip
    add(
        ox + 536,
        oy + 84,
        66,
        23,
        "-",
        BtnKind::Emu(HuiEvt::DialRearCcw),
        BtnStyle::HwDial,
    );
    add(
        ox + 606,
        oy + 84,
        66,
        23,
        "+",
        BtnKind::Emu(HuiEvt::DialRearCw),
        BtnStyle::HwDial,
    );
    add(
        ox + 536,
        oy + 132,
        65,
        30,
        "AF-ON",
        BtnKind::CamAfOn,
        BtnStyle::HwRect,
    );
    add(
        ox + 607,
        oy + 132,
        65,
        30,
        "AEL",
        BtnKind::CamAel,
        BtnStyle::HwRect,
    );

    // Joystick
    add(
        ox + 564,
        oy + 184,
        20,
        18,
        "^",
        BtnKind::Emu(HuiEvt::BtnUp),
        BtnStyle::HwArrow,
    );
    add(
        ox + 564,
        oy + 238,
        20,
        18,
        "v",
        BtnKind::Emu(HuiEvt::BtnDown),
        BtnStyle::HwArrow,
    );
    add(
        ox + 538,
        oy + 210,
        18,
        20,
        "<",
        BtnKind::Emu(HuiEvt::BtnLeft),
        BtnStyle::HwArrow,
    );
    add(
        ox + 592,
        oy + 210,
        18,
        20,
        ">",
        BtnKind::Emu(HuiEvt::BtnRight),
        BtnStyle::HwArrow,
    );
    add(
        ox + 560,
        oy + 206,
        28,
        28,
        "",
        BtnKind::Emu(HuiEvt::BtnCenter),
        BtnStyle::HwCircle,
    );
    add(
        ox + 622,
        oy + 203,
        50,
        34,
        "Fn",
        BtnKind::Emu(HuiEvt::BtnFn),
        BtnStyle::HwRect,
    );

    // Control Wheel
    add(
        ox + 584,
        oy + 280,
        40,
        18,
        "DISP",
        BtnKind::CamWheel(0),
        BtnStyle::HwArrow,
    );
    add(
        ox + 584,
        oy + 368,
        40,
        18,
        "EV",
        BtnKind::CamWheel(2),
        BtnStyle::HwArrow,
    );
    add(
        ox + 550,
        oy + 322,
        32,
        20,
        "DRV",
        BtnKind::CamWheel(3),
        BtnStyle::HwArrow,
    );
    add(
        ox + 626,
        oy + 322,
        32,
        20,
        "ISO",
        BtnKind::CamWheel(1),
        BtnStyle::HwArrow,
    );
    add(
        ox + 585,
        oy + 313,
        38,
        38,
        "OK",
        BtnKind::Emu(HuiEvt::BtnCenter),
        BtnStyle::HwCircle,
    );
    add(
        ox + 546,
        oy + 398,
        55,
        20,
        "<",
        BtnKind::Emu(HuiEvt::DialFrontCcw),
        BtnStyle::HwRect,
    );
    add(
        ox + 607,
        oy + 398,
        55,
        20,
        ">",
        BtnKind::Emu(HuiEvt::DialFrontCw),
        BtnStyle::HwRect,
    );

    // Lower rear + front C5 + Front Dial
    add(
        ox + 536,
        oy + 436,
        65,
        30,
        "PLAY",
        BtnKind::CamPlay,
        BtnStyle::HwRect,
    );
    add(
        ox + 607,
        oy + 436,
        65,
        30,
        "C4/DEL",
        BtnKind::CamC4Smart,
        BtnStyle::HwRect,
    );
    add(
        ox + 34,
        oy + 496,
        152,
        20,
        "C5 FRONT SPEED BOOST",
        BtnKind::CamC(5),
        BtnStyle::HwRect,
    );
    add(
        ox + 618,
        oy + 496,
        27,
        20,
        "-",
        BtnKind::Emu(HuiEvt::DialFrontCcw),
        BtnStyle::HwDial,
    );
    add(
        ox + 645,
        oy + 496,
        27,
        20,
        "+",
        BtnKind::Emu(HuiEvt::DialFrontCw),
        BtnStyle::HwDial,
    );

    // Right USB Rail Controls
    let rx = STAGE_W + 26;
    let rw = RAIL_W - 52;
    add(
        rx,
        TOP_H + 330,
        72,
        20,
        "Log >",
        BtnKind::ToggleLog,
        BtnStyle::Link,
    );
    add(
        rx,
        CLIENT_H - 178,
        rw,
        44,
        "Load VoidSony",
        BtnKind::PrimaryAct,
        BtnStyle::Primary,
    );
    add(
        rx,
        CLIENT_H - 128,
        rw,
        34,
        "Run read-only check first",
        BtnKind::SecondaryAct,
        BtnStyle::Secondary,
    );
    add(
        rx + rw - 110,
        CLIENT_H - 92,
        110,
        20,
        "Unload over USB",
        BtnKind::UnloadAct,
        BtnStyle::Link,
    );
    add(
        rx + rw - 162,
        CLIENT_H - 27,
        44,
        18,
        "GitHub",
        BtnKind::OpenUrl("https://github.com/stefanpenner/void-sony"),
        BtnStyle::Link,
    );
    add(
        rx + rw - 114,
        CLIENT_H - 27,
        44,
        18,
        "Twitter",
        BtnKind::OpenUrl("https://twitter.com/stefanpenner"),
        BtnStyle::Link,
    );
    add(
        rx + rw - 66,
        CLIENT_H - 27,
        66,
        18,
        "Instagram",
        BtnKind::OpenUrl("https://instagram.com/stefanpenner"),
        BtnStyle::Link,
    );

    btns
}

fn button_visible(
    st: &WinState,
    kind: BtnKind,
    mode: RailMode,
    snap: &crate::installer::InstallerSnapshot,
) -> bool {
    let spec = hw_spec(st.selected_body);
    match kind {
        BtnKind::CamDrive | BtnKind::CamFocus => spec.has_left_dials,
        BtnKind::CamSmq => spec.has_smq,
        BtnKind::CamC(5) => spec.has_c5,
        BtnKind::ToggleLog => matches!(mode, RailMode::Loading | RailMode::Error | RailMode::Done),
        BtnKind::PrimaryAct => matches!(mode, RailMode::Connected | RailMode::Error),
        BtnKind::SecondaryAct => {
            (mode == RailMode::Connected && !spec.verified)
                || matches!(mode, RailMode::Done | RailMode::Error)
        }
        BtnKind::UnloadAct => mode == RailMode::Done && snap.last_action == Some(Action::Install),
        _ => true,
    }
}

fn button_label(st: &WinState, btn: &UiButton, mode: RailMode) -> String {
    let spec = hw_spec(st.selected_body);
    match btn.kind {
        BtnKind::CamMode => match st.emu.mode_dial_pos() {
            0 => "MODE M".into(),
            1 => "MODE A".into(),
            2 => "MODE S".into(),
            3 => "MODE P".into(),
            4 => "MODE 1".into(),
            5 => "MODE 2".into(),
            6 => "MODE 3".into(),
            _ => "MODE 4".into(),
        },
        BtnKind::CamSmq => match st.emu.still_movie_pos() {
            0 => "SUB STILL".into(),
            1 => "SUB MOVIE".into(),
            _ => "SUB S&Q".into(),
        },
        BtnKind::CamTopSlot1 => {
            if spec.rec_on_rear {
                "C1".into()
            } else {
                "REC".into()
            }
        }
        BtnKind::CamRearEvf => {
            if spec.rec_on_rear {
                "".into()
            } else {
                "C1".into()
            }
        }
        BtnKind::CamEv => {
            if spec.ev_marked {
                "+/-3 EV".into()
            } else {
                "DIAL R".into()
            }
        }
        BtnKind::CamPower => {
            if st.emu.is_power_on() {
                "ON".into()
            } else {
                "OFF".into()
            }
        }
        BtnKind::ToggleLog => {
            if st.log_expanded || mode == RailMode::Error {
                "Log v".into()
            } else {
                "Log >".into()
            }
        }
        BtnKind::PrimaryAct => {
            if mode == RailMode::Error {
                "Try again".into()
            } else {
                "Load VoidSony".into()
            }
        }
        BtnKind::SecondaryAct => match mode {
            RailMode::Done => "Done".into(),
            RailMode::Error => "Dismiss".into(),
            _ => "Run read-only check first".into(),
        },
        _ => btn.label.clone(),
    }
}

fn fill_solid(hdc: HDC, l: i32, t: i32, r: i32, b: i32, col: COLORREF) {
    unsafe {
        let br = CreateSolidBrush(col);
        FillRect(
            hdc,
            &RECT {
                left: l,
                top: t,
                right: r,
                bottom: b,
            },
            br,
        );
        let _ = DeleteObject(br);
    }
}

fn draw_box(hdc: HDC, r: RECT, fill: COLORREF, border: COLORREF) {
    unsafe {
        let br = CreateSolidBrush(fill);
        let pen = CreatePen(PS_SOLID, 1, border);
        let old_b = SelectObject(hdc, br);
        let old_p = SelectObject(hdc, pen);
        let _ = Rectangle(hdc, r.left, r.top, r.right, r.bottom);
        SelectObject(hdc, old_b);
        SelectObject(hdc, old_p);
        let _ = DeleteObject(br);
        let _ = DeleteObject(pen);
    }
}

fn draw_circle(hdc: HDC, r: RECT, fill: COLORREF, border: COLORREF) {
    unsafe {
        let br = CreateSolidBrush(fill);
        let pen = CreatePen(PS_SOLID, 1, border);
        let old_b = SelectObject(hdc, br);
        let old_p = SelectObject(hdc, pen);
        let _ = Ellipse(hdc, r.left, r.top, r.right, r.bottom);
        SelectObject(hdc, old_b);
        SelectObject(hdc, old_p);
        let _ = DeleteObject(br);
        let _ = DeleteObject(pen);
    }
}

fn draw_poly(hdc: HDC, pts: &[(i32, i32)], fill: COLORREF, border: COLORREF) {
    let win_pts: Vec<POINT> = pts.iter().map(|&(x, y)| POINT { x, y }).collect();
    unsafe {
        let br = CreateSolidBrush(fill);
        let pen = CreatePen(PS_SOLID, 1, border);
        let old_b = SelectObject(hdc, br);
        let old_p = SelectObject(hdc, pen);
        let _ = Polygon(hdc, &win_pts);
        SelectObject(hdc, old_b);
        SelectObject(hdc, old_p);
        let _ = DeleteObject(br);
        let _ = DeleteObject(pen);
    }
}

fn draw_line(hdc: HDC, x1: i32, y1: i32, x2: i32, y2: i32, col: COLORREF) {
    unsafe {
        let pen = CreatePen(PS_SOLID, 1, col);
        let old_p = SelectObject(hdc, pen);
        let _ = MoveToEx(hdc, x1, y1, None);
        let _ = LineTo(hdc, x2, y2);
        SelectObject(hdc, old_p);
        let _ = DeleteObject(pen);
    }
}

fn draw_text(
    hdc: HDC,
    mut r: RECT,
    text: &str,
    col: COLORREF,
    font: HFONT,
    align: DRAW_TEXT_FORMAT,
) {
    unsafe {
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, col);
        let old_f = SelectObject(hdc, font);
        let mut w = wide(text);
        let _ = w.pop();
        let flags = align | DT_VCENTER | DT_SINGLELINE;
        let _ = DrawTextW(hdc, &mut w, &mut r, flags);
        SelectObject(hdc, old_f);
    }
}

fn draw_text_wrap(hdc: HDC, mut r: RECT, text: &str, col: COLORREF, font: HFONT) {
    unsafe {
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, col);
        let old_f = SelectObject(hdc, font);
        let mut w = wide(text);
        let _ = w.pop();
        let flags = DT_LEFT | DT_WORDBREAK;
        let _ = DrawTextW(hdc, &mut w, &mut r, flags);
        SelectObject(hdc, old_f);
    }
}

fn pt_in_rect(r: RECT, x: i32, y: i32) -> bool {
    x >= r.left && x < r.right && y >= r.top && y < r.bottom
}

fn drop_trigger_rect(kind: DropKind) -> RECT {
    match kind {
        DropKind::Camera => CAMERA_DROP_RECT,
        DropKind::Layout => LAYOUT_DROP_RECT,
        DropKind::Theme => THEME_DROP_RECT,
    }
}

fn drop_menu_rect(kind: DropKind) -> RECT {
    match kind {
        DropKind::Camera => CAMERA_MENU_RECT,
        DropKind::Layout => LAYOUT_MENU_RECT,
        DropKind::Theme => THEME_MENU_RECT,
    }
}

fn drop_menu_count(kind: DropKind) -> i32 {
    match kind {
        DropKind::Camera => CAMERA_COUNT,
        DropKind::Layout => LAYOUT_COUNT,
        DropKind::Theme => THEME_COUNT,
    }
}

fn hit_drop_trigger(x: i32, y: i32) -> Option<DropKind> {
    if pt_in_rect(CAMERA_DROP_RECT, x, y) {
        Some(DropKind::Camera)
    } else if pt_in_rect(LAYOUT_DROP_RECT, x, y) {
        Some(DropKind::Layout)
    } else if pt_in_rect(THEME_DROP_RECT, x, y) {
        Some(DropKind::Theme)
    } else {
        None
    }
}

fn hit_drop_menu_row(kind: DropKind, x: i32, y: i32) -> Option<usize> {
    let menu = drop_menu_rect(kind);
    if x < menu.left + 1 || x >= menu.right - 1 {
        return None;
    }
    let rel_y = y - (menu.top + MENU_PAD_Y);
    if rel_y < 0 {
        return None;
    }
    let row = rel_y / MENU_ROW_H;
    if row >= 0 && row < drop_menu_count(kind) {
        Some(row as usize)
    } else {
        None
    }
}

fn theme_dot_fill(idx: usize) -> (u8, u8, u8) {
    if idx == 6 {
        (17, 17, 17)
    } else {
        THEME_ACCENTS[idx]
    }
}

fn theme_dot_border(idx: usize) -> (u8, u8, u8) {
    if idx == 3 || idx == 6 {
        (238, 51, 34)
    } else {
        THEME_ACCENTS[idx]
    }
}

fn draw_obsidian_dropdown(
    hdc: HDC,
    st: &WinState,
    kind: DropKind,
    label: &str,
    label_w: i32,
    dot_fill: (u8, u8, u8),
    dot_border: (u8, u8, u8),
    value: &str,
) {
    let r = drop_trigger_rect(kind);
    let mid_y = (r.top + r.bottom) / 2;
    let is_open = st.open_drop == Some(kind);
    let is_hovered = st.hovered_drop == Some(kind);

    let bg = if is_open {
        C_SURFACE
    } else if is_hovered {
        C_HOVER
    } else {
        C_OBSIDIAN
    };
    let border = if is_open || is_hovered {
        C_CAD_HI
    } else {
        C_CAD
    };
    draw_box(hdc, r, c(bg), c(border));

    // Left: label + 1 px seam divider
    let div_x = r.left + label_w;
    draw_text(
        hdc,
        RECT {
            left: r.left + 1,
            top: r.top,
            right: div_x,
            bottom: r.bottom,
        },
        label,
        c(C_INK_3),
        st.font_hw,
        DT_CENTER,
    );
    fill_solid(hdc, div_x, r.top + 1, div_x + 1, r.bottom - 1, c(C_SEAM));

    // Middle: 5 px colored dot + active value name
    let dot_x = div_x + 8;
    let dot_d = 5;
    draw_circle(
        hdc,
        RECT {
            left: dot_x,
            top: mid_y - 2,
            right: dot_x + dot_d,
            bottom: mid_y - 2 + dot_d,
        },
        c(dot_fill),
        c(dot_border),
    );
    draw_text(
        hdc,
        RECT {
            left: dot_x + dot_d + 6,
            top: r.top,
            right: r.right - 20,
            bottom: r.bottom,
        },
        value,
        c(C_INK_1),
        st.font_menu_bold,
        DT_LEFT,
    );

    // Right: quiet vector caret (flips up when open)
    let cx = r.right - 11;
    let caret = if is_open {
        [(cx - 3, mid_y + 1), (cx + 3, mid_y + 1), (cx, mid_y - 2)]
    } else {
        [(cx - 3, mid_y - 1), (cx + 3, mid_y - 1), (cx, mid_y + 2)]
    };
    draw_poly(hdc, &caret, c(C_INK_2), c(C_INK_2));
}

fn draw_camera_dropdown(hdc: HDC, st: &WinState) {
    let spec = hw_spec(st.selected_body);
    let pip = if spec.verified { C_SAGE } else { C_AMBER };
    draw_obsidian_dropdown(
        hdc,
        st,
        DropKind::Camera,
        "Camera:",
        58,
        pip,
        pip,
        spec.short,
    );
}

fn draw_layout_dropdown(hdc: HDC, st: &WinState) {
    let cur = st.emu.layout_idx().clamp(0, LAYOUT_COUNT - 1) as usize;
    let accent = LAYOUT_ACCENTS[cur];
    draw_obsidian_dropdown(
        hdc,
        st,
        DropKind::Layout,
        "Layout:",
        52,
        accent,
        accent,
        LAYOUT_NAMES[cur],
    );
}

fn draw_theme_dropdown(hdc: HDC, st: &WinState) {
    let cur = st.emu.theme_idx().clamp(0, THEME_COUNT - 1) as usize;
    draw_obsidian_dropdown(
        hdc,
        st,
        DropKind::Theme,
        "Theme:",
        52,
        theme_dot_fill(cur),
        theme_dot_border(cur),
        THEME_NAMES[cur],
    );
}

fn draw_camera_menu(hdc: HDC, st: &WinState) {
    let r = CAMERA_MENU_RECT;
    draw_box(hdc, r, c(C_OBSIDIAN), c(C_CAD_HI));

    for (i, spec) in CAMERA_SPECS.iter().enumerate() {
        let row_top = r.top + MENU_PAD_Y + (i as i32) * MENU_ROW_H;
        let row_bot = row_top + MENU_ROW_H;
        let row_l = r.left + 1;
        let row_r = r.right - 1;
        let mid_y = (row_top + row_bot) / 2;

        let is_active = spec.id == st.selected_body;
        let is_hovered = st.drop_menu_hover == Some(i);
        let pip = if spec.verified { C_SAGE } else { C_AMBER };

        if is_hovered {
            fill_solid(hdc, row_l, row_top, row_r, row_bot, c(C_HOVER));
        } else if is_active {
            fill_solid(hdc, row_l, row_top, row_r, row_bot, c(C_SURFACE));
        }

        if is_active {
            fill_solid(hdc, row_l, row_top, row_l + 2, row_bot, c(pip));
        }

        let dot_x = row_l + 11;
        let dot_d = 5;
        draw_circle(
            hdc,
            RECT {
                left: dot_x,
                top: mid_y - 2,
                right: dot_x + dot_d,
                bottom: mid_y - 2 + dot_d,
            },
            c(pip),
            c(pip),
        );

        draw_text(
            hdc,
            RECT {
                left: dot_x + dot_d + 7,
                top: row_top,
                right: row_l + 110,
                bottom: row_bot,
            },
            spec.short,
            c(C_INK_1),
            st.font_menu_bold,
            DT_LEFT,
        );

        draw_text(
            hdc,
            RECT {
                left: row_l + 104,
                top: row_top,
                right: row_r - 10,
                bottom: row_bot,
            },
            &format!("{} · {}", spec.code, spec.fw),
            c(C_INK_3),
            st.font_small,
            DT_RIGHT,
        );
    }
}

fn draw_layout_menu(hdc: HDC, st: &WinState) {
    let r = LAYOUT_MENU_RECT;
    let cur = st.emu.layout_idx().clamp(0, LAYOUT_COUNT - 1) as usize;

    draw_box(hdc, r, c(C_OBSIDIAN), c(C_CAD_HI));

    for i in 0..(LAYOUT_COUNT as usize) {
        let row_top = r.top + MENU_PAD_Y + (i as i32) * MENU_ROW_H;
        let row_bot = row_top + MENU_ROW_H;
        let row_l = r.left + 1;
        let row_r = r.right - 1;
        let mid_y = (row_top + row_bot) / 2;

        let is_active = i == cur;
        let is_hovered = st.drop_menu_hover == Some(i);
        let accent = LAYOUT_ACCENTS[i];

        if is_hovered {
            fill_solid(hdc, row_l, row_top, row_r, row_bot, c(C_HOVER));
        } else if is_active {
            fill_solid(hdc, row_l, row_top, row_r, row_bot, c(C_SURFACE));
        }

        if is_active {
            fill_solid(hdc, row_l, row_top, row_l + 2, row_bot, c(accent));
        }

        let dot_x = row_l + 11;
        let dot_d = 5;
        draw_circle(
            hdc,
            RECT {
                left: dot_x,
                top: mid_y - 2,
                right: dot_x + dot_d,
                bottom: mid_y - 2 + dot_d,
            },
            c(accent),
            c(accent),
        );

        draw_text(
            hdc,
            RECT {
                left: dot_x + dot_d + 7,
                top: row_top,
                right: row_l + 116,
                bottom: row_bot,
            },
            LAYOUT_NAMES[i],
            c(C_INK_1),
            st.font_menu_bold,
            DT_LEFT,
        );

        draw_text(
            hdc,
            RECT {
                left: row_l + 110,
                top: row_top,
                right: row_r - 10,
                bottom: row_bot,
            },
            LAYOUT_SUBTITLES[i],
            c(C_INK_3),
            st.font_small,
            DT_RIGHT,
        );
    }
}

fn draw_theme_menu(hdc: HDC, st: &WinState) {
    let r = THEME_MENU_RECT;
    let cur = st.emu.theme_idx().clamp(0, THEME_COUNT - 1) as usize;

    draw_box(hdc, r, c(C_OBSIDIAN), c(C_CAD_HI));

    for i in 0..(THEME_COUNT as usize) {
        let row_top = r.top + MENU_PAD_Y + (i as i32) * MENU_ROW_H;
        let row_bot = row_top + MENU_ROW_H;
        let row_l = r.left + 1;
        let row_r = r.right - 1;
        let mid_y = (row_top + row_bot) / 2;

        let is_active = i == cur;
        let is_hovered = st.drop_menu_hover == Some(i);

        if is_hovered {
            fill_solid(hdc, row_l, row_top, row_r, row_bot, c(C_HOVER));
        } else if is_active {
            fill_solid(hdc, row_l, row_top, row_r, row_bot, c(C_SURFACE));
        }

        if is_active {
            fill_solid(hdc, row_l, row_top, row_l + 2, row_bot, c(THEME_ACCENTS[i]));
        }

        let dot_x = row_l + 11;
        let dot_d = 5;
        draw_circle(
            hdc,
            RECT {
                left: dot_x,
                top: mid_y - 2,
                right: dot_x + dot_d,
                bottom: mid_y - 2 + dot_d,
            },
            c(theme_dot_fill(i)),
            c(theme_dot_border(i)),
        );

        draw_text(
            hdc,
            RECT {
                left: dot_x + dot_d + 7,
                top: row_top,
                right: row_l + 110,
                bottom: row_bot,
            },
            THEME_NAMES[i],
            c(C_INK_1),
            st.font_menu_bold,
            DT_LEFT,
        );

        draw_text(
            hdc,
            RECT {
                left: row_l + 104,
                top: row_top,
                right: row_r - 10,
                bottom: row_bot,
            },
            THEME_SUBTITLES[i],
            c(C_INK_3),
            st.font_small,
            DT_RIGHT,
        );
    }
}

fn paint_window(hdc: HDC, st: &mut WinState) {
    let snap = st.bridge.snapshot();
    let mode = compute_rail_mode(&snap);
    let spec = hw_spec(st.selected_body);

    // 1. Backgrounds & Top Bar
    fill_solid(hdc, 0, 0, CLIENT_W, CLIENT_H, c(C_BG));
    fill_solid(hdc, 0, 0, CLIENT_W, TOP_H, c(C_OBSIDIAN));
    fill_solid(hdc, STAGE_W, TOP_H, CLIENT_W, CLIENT_H, c(C_OBSIDIAN));
    fill_solid(hdc, 0, TOP_H, CLIENT_W, TOP_H + 1, c(C_SEAM));
    fill_solid(hdc, STAGE_W, TOP_H, STAGE_W + 1, CLIENT_H, c(C_SEAM));

    draw_text(
        hdc,
        RECT {
            left: 20,
            top: 0,
            right: 160,
            bottom: TOP_H,
        },
        "VoidSony",
        c(C_INK_1),
        st.font_brand,
        DT_LEFT,
    );
    draw_camera_dropdown(hdc, st);

    // 2. Left Stage Grid + Header
    let mut gx = 36;
    while gx < STAGE_W {
        draw_line(hdc, gx, TOP_H + 1, gx, CLIENT_H, rgb(11, 14, 21));
        gx += 36;
    }
    let mut gy = TOP_H + 36;
    while gy < CLIENT_H {
        draw_line(hdc, 0, gy, STAGE_W, gy, rgb(11, 14, 21));
        gy += 36;
    }

    draw_text(
        hdc,
        RECT {
            left: 24,
            top: TOP_H + 10,
            right: 194,
            bottom: TOP_H + 28,
        },
        &format!("{} · {}", spec.code, spec.fw),
        c(C_INK_2),
        st.font_mono,
        DT_LEFT,
    );
    draw_layout_dropdown(hdc, st);
    draw_theme_dropdown(hdc, st);
    draw_text(
        hdc,
        RECT {
            left: 564,
            top: TOP_H + 10,
            right: STAGE_W - 24,
            bottom: TOP_H + 28,
        },
        if st.has_interacted {
            spec.spec
        } else {
            "● Interactive — click to try"
        },
        c(if st.has_interacted { C_INK_3 } else { C_SAGE }),
        st.font_small,
        DT_RIGHT,
    );

    // 3. Sony Magnesium CAD Silhouette
    let ox = RIG_X;
    let oy = RIG_Y;

    let (usbc_edge, usbc_fill) = match mode {
        RailMode::Disconnected | RailMode::WrongUsbMode => (C_BLUE, (26, 42, 70)),
        RailMode::Loading => (C_BLUE, (38, 66, 114)),
        RailMode::Connected | RailMode::Done => (C_SAGE, (20, 52, 44)),
        RailMode::Error => (C_RED, C_RED_BG),
    };
    draw_box(
        hdc,
        RECT {
            left: ox + 12,
            top: oy + 244,
            right: ox + 20,
            bottom: oy + 302,
        },
        c(usbc_fill),
        c(usbc_edge),
    );
    draw_text(
        hdc,
        RECT {
            left: 2,
            top: oy + 266,
            right: 36,
            bottom: oy + 282,
        },
        "USB",
        c(usbc_edge),
        st.font_small,
        DT_CENTER,
    );

    let outer = [
        (ox + 20, oy + 88),
        (ox + 32, oy + 72),
        (ox + 208, oy + 72),
        (ox + 226, oy + 12),
        (ox + 240, oy + 6),
        (ox + 350, oy + 6),
        (ox + 364, oy + 12),
        (ox + 382, oy + 72),
        (ox + 672, oy + 72),
        (ox + 688, oy + 88),
        (ox + 688, oy + 480),
        (ox + 674, oy + 494),
        (ox + 34, oy + 494),
        (ox + 20, oy + 480),
    ];
    draw_poly(hdc, &outer, rgb(13, 15, 22), rgb(49, 56, 77));
    draw_line(hdc, ox + 36, oy + 73, ox + 668, oy + 73, rgb(36, 42, 58));

    // EVF + Hot Shoe
    draw_box(
        hdc,
        RECT {
            left: ox + 262,
            top: oy + 13,
            right: ox + 328,
            bottom: oy + 20,
        },
        rgb(22, 26, 37),
        rgb(54, 61, 84),
    );
    draw_box(
        hdc,
        RECT {
            left: ox + 252,
            top: oy + 27,
            right: ox + 338,
            bottom: oy + 71,
        },
        rgb(6, 7, 11),
        rgb(49, 56, 77),
    );
    draw_box(
        hdc,
        RECT {
            left: ox + 274,
            top: oy + 40,
            right: ox + 316,
            bottom: oy + 58,
        },
        rgb(22, 34, 58),
        rgb(48, 64, 98),
    );

    // Recessed Monitor Housing
    draw_box(
        hdc,
        RECT {
            left: ox + MON_RX,
            top: oy + MON_RY,
            right: ox + MON_RX + LCD_W + 16,
            bottom: oy + MON_RY + LCD_H + 16,
        },
        rgb(3, 3, 5),
        rgb(42, 48, 66),
    );
    if spec.hinge_4axis {
        fill_solid(
            hdc,
            ox + MON_RX - 3,
            oy + MON_RY + 36,
            ox + MON_RX - 1,
            oy + MON_RY + LCD_H - 20,
            rgb(58, 66, 90),
        );
    }

    // Joystick & Control Wheel circular housings
    draw_circle(
        hdc,
        RECT {
            left: ox + 536,
            top: oy + 182,
            right: ox + 612,
            bottom: oy + 258,
        },
        rgb(9, 11, 17),
        c(C_CAD),
    );
    draw_circle(
        hdc,
        RECT {
            left: ox + 546,
            top: oy + 274,
            right: ox + 662,
            bottom: oy + 390,
        },
        rgb(18, 21, 31),
        c(C_CAD_HI),
    );
    draw_circle(
        hdc,
        RECT {
            left: ox + 557,
            top: oy + 285,
            right: ox + 651,
            bottom: oy + 379,
        },
        rgb(11, 13, 20),
        rgb(32, 37, 52),
    );

    draw_text(
        hdc,
        RECT {
            left: ox + 210,
            top: oy + 88,
            right: ox + 370,
            bottom: oy + 106,
        },
        &format!("SONY   {}", spec.short),
        c(C_INK_2),
        st.font_hw,
        DT_CENTER,
    );
    draw_text(
        hdc,
        RECT {
            left: ox + 536,
            top: oy + 109,
            right: ox + 672,
            bottom: oy + 123,
        },
        if spec.ev_marked {
            "REAR DIAL"
        } else {
            "REAR DIAL L"
        },
        c(C_INK_4),
        st.font_small,
        DT_CENTER,
    );
    draw_box(
        hdc,
        RECT {
            left: ox + 536,
            top: oy + 496,
            right: ox + 618,
            bottom: oy + 516,
        },
        rgb(15, 18, 27),
        c(C_CAD),
    );
    draw_text(
        hdc,
        RECT {
            left: ox + 536,
            top: oy + 496,
            right: ox + 618,
            bottom: oy + 516,
        },
        "FRONT DIAL",
        c(C_INK_3),
        st.font_small,
        DT_CENTER,
    );

    // 4. Live 640x480 C99 VoidSony LCD Blit (Exact 464x348 4:3)
    let bgra = st.emu.render_bgra();
    let bmi = BITMAPINFO {
        bmiHeader: BITMAPINFOHEADER {
            biSize: std::mem::size_of::<BITMAPINFOHEADER>() as u32,
            biWidth: EMU_WIDTH as i32,
            biHeight: -(EMU_HEIGHT as i32),
            biPlanes: 1,
            biBitCount: 32,
            biCompression: BI_RGB.0,
            ..Default::default()
        },
        ..Default::default()
    };
    unsafe {
        StretchDIBits(
            hdc,
            LCD_X,
            LCD_Y,
            LCD_W,
            LCD_H,
            0,
            0,
            EMU_WIDTH as i32,
            EMU_HEIGHT as i32,
            Some(bgra.as_ptr() as *const _),
            &bmi,
            DIB_RGB_COLORS,
            SRCCOPY,
        );
    }

    // 5. Stage Footer
    let dot_col = if !st.emu.is_power_on() {
        C_INK_4
    } else if st.emu.is_recording() {
        C_RED
    } else {
        C_SAGE
    };
    fill_solid(hdc, 24, CLIENT_H - 22, 30, CLIENT_H - 16, c(dot_col));
    draw_text(
        hdc,
        RECT {
            left: 38,
            top: CLIENT_H - 28,
            right: 390,
            bottom: CLIENT_H - 10,
        },
        &st.emu_hint,
        c(C_INK_2),
        st.font_small,
        DT_LEFT,
    );
    draw_text(
        hdc,
        RECT {
            left: STAGE_W - 360,
            top: CLIENT_H - 28,
            right: STAGE_W - 24,
            bottom: CLIENT_H - 10,
        },
        "Scroll dials · M Menu · L Layout · T Style · Space Shutter",
        c(C_INK_3),
        st.font_small,
        DT_RIGHT,
    );

    // 6. Right USB State-Machine Rail
    let rx = STAGE_W + 26;
    let rw = RAIL_W - 52;
    let (eyebrow_col, eyebrow, title, sub): ((u8, u8, u8), String, String, String) = match mode {
        RailMode::Disconnected => (
            C_INK_4,
            "No camera connected".into(),
            format!("Connect your {}", spec.short),
            "A design experiment exploring possible Sony UI alternatives. Loads into temporary RAM only — never writes to flash.".into(),
        ),
        RailMode::WrongUsbMode => (
            C_AMBER,
            "Wrong USB mode".into(),
            "Switch to Mass Storage".into(),
            "Sony camera detected, but USB mode is not Mass Storage (MSC).".into(),
        ),
        RailMode::Connected => (
            if spec.verified { C_SAGE } else { C_AMBER },
            if spec.verified { "Connected over USB".into() } else { "Connected · Emulated".into() },
            spec.name.into(),
            if spec.verified {
                "Detected automatically in Mass Storage mode.".into()
            } else {
                "Verified in firmware emulation. Not yet confirmed on hardware.".into()
            },
        ),
        RailMode::Loading => (
            C_BLUE,
            "Loading into RAM".into(),
            spec.name.into(),
            "Keep the USB cable connected until transfer finishes.".into(),
        ),
        RailMode::Done => (
            C_SAGE,
            "Ready in camera RAM".into(),
            "VoidSony loaded".into(),
            format!("Active on your {} until you pull the battery for 10 s.", spec.short),
        ),
        RailMode::Error => (C_RED, "Stopped".into(), "Could not complete".into(), snap.status_line.clone()),
    };

    fill_solid(hdc, rx, TOP_H + 36, rx + 6, TOP_H + 42, c(eyebrow_col));
    draw_text(
        hdc,
        RECT {
            left: rx + 14,
            top: TOP_H + 30,
            right: rx + rw,
            bottom: TOP_H + 48,
        },
        &eyebrow,
        c(C_INK_2),
        st.font_small,
        DT_LEFT,
    );
    draw_text(
        hdc,
        RECT {
            left: rx,
            top: TOP_H + 54,
            right: rx + rw,
            bottom: TOP_H + 88,
        },
        &title,
        c(C_INK_1),
        st.font_title,
        DT_LEFT,
    );
    draw_text_wrap(
        hdc,
        RECT {
            left: rx,
            top: TOP_H + 94,
            right: rx + rw,
            bottom: TOP_H + 158,
        },
        &sub,
        c(C_INK_3),
        st.font_small,
    );

    let rows: Vec<(String, String, (u8, u8, u8))> = match mode {
        RailMode::Disconnected => vec![
            (
                "01".into(),
                format!(
                    "Turn dial to {} mode.",
                    if spec.has_smq { "STILL" } else { "M / STILL" }
                ),
                C_INK_1,
            ),
            (
                "02".into(),
                "Set USB to Mass Storage (MSC).".into(),
                C_INK_1,
            ),
            ("03".into(), "Connect the USB-C cable.".into(), C_INK_1),
        ],
        RailMode::WrongUsbMode => vec![
            ("01".into(), "Open MENU -> Setup -> USB.".into(), C_INK_1),
            ("02".into(), "Select Mass Storage (MSC).".into(), C_INK_1),
            ("03".into(), "Reconnect the USB-C cable.".into(), C_INK_1),
        ],
        RailMode::Connected => vec![
            ("Model".into(), spec.code.into(), C_INK_1),
            ("Firmware".into(), spec.fw.into(), C_INK_1),
            (
                "Status".into(),
                if spec.verified {
                    "Hardware verified".into()
                } else {
                    "Emulated".into()
                },
                if spec.verified { C_SAGE } else { C_AMBER },
            ),
            ("Target".into(), "Camera RAM only".into(), C_INK_1),
        ],
        RailMode::Loading => vec![
            ("Connect over USB".into(), "OK".into(), C_SAGE),
            (format!("Verify {}", spec.fw), "OK".into(), C_BLUE),
            ("Load into RAM".into(), "STAGING".into(), C_BLUE),
        ],
        RailMode::Done => vec![
            ("01".into(), "Unplug the USB cable.".into(), C_INK_1),
            ("02".into(), "Press MENU on your camera.".into(), C_INK_1),
        ],
        RailMode::Error => vec![],
    };

    let y0 = TOP_H + 172;
    for (i, (k, v, vc)) in rows.iter().enumerate() {
        let ry = y0 + (i as i32) * 38;
        fill_solid(hdc, rx, ry, rx + rw, ry + 1, c(C_SEAM));
        let is_step = k.starts_with('0');
        draw_text(
            hdc,
            RECT {
                left: rx,
                top: ry + 7,
                right: rx + 120,
                bottom: ry + 31,
            },
            k,
            c(if is_step { C_BLUE } else { C_INK_3 }),
            if is_step { st.font_mono } else { st.font_ui },
            DT_LEFT,
        );
        draw_text(
            hdc,
            RECT {
                left: rx + 30,
                top: ry + 7,
                right: rx + rw,
                bottom: ry + 31,
            },
            v,
            c(*vc),
            if is_step { st.font_ui } else { st.font_mono },
            if is_step { DT_LEFT } else { DT_RIGHT },
        );
    }
    if !rows.is_empty() {
        let end_y = y0 + (rows.len() as i32) * 38;
        fill_solid(hdc, rx, end_y, rx + rw, end_y + 1, c(C_SEAM));
    }

    let foot_msg = match mode {
        RailMode::Disconnected => format!("Try the live {} controls on the left.", spec.short),
        RailMode::WrongUsbMode => "VoidSony connects only in USB Mass Storage (MSC) mode.".into(),
        RailMode::Connected => {
            "Remove the battery for 10 s at any time to restore stock Sony.".into()
        }
        RailMode::Loading => {
            "Use Zadig (libusb-win32) if Windows has not bound the USB device.".into()
        }
        RailMode::Done => "Zero flash written.".into(),
        RailMode::Error => String::new(),
    };
    if !foot_msg.is_empty() {
        draw_text_wrap(
            hdc,
            RECT {
                left: rx,
                top: CLIENT_H - 96,
                right: rx + rw,
                bottom: CLIENT_H - 66,
            },
            &foot_msg,
            c(C_INK_3),
            st.font_small,
        );
    }
    let warn_r = RECT {
        left: rx,
        top: CLIENT_H - 64,
        right: rx + rw,
        bottom: CLIENT_H - 40,
    };
    draw_box(hdc, warn_r, rgb(28, 24, 14), rgb(74, 62, 32));
    fill_solid(
        hdc,
        warn_r.left,
        warn_r.top,
        warn_r.left + 2,
        warn_r.bottom,
        c(C_AMBER),
    );
    draw_text(
        hdc,
        RECT {
            left: warn_r.left + 9,
            top: warn_r.top,
            right: warn_r.right - 6,
            bottom: warn_r.bottom,
        },
        "Experimental · No warranty · Use at your own risk.",
        c(C_AMBER),
        st.font_small,
        DT_LEFT,
    );
    fill_solid(hdc, rx, CLIENT_H - 34, rx + rw, CLIENT_H - 33, c(C_SEAM));
    draw_text(
        hdc,
        RECT {
            left: rx,
            top: CLIENT_H - 27,
            right: rx + 112,
            bottom: CLIENT_H - 9,
        },
        "@stefanpenner",
        c(C_INK_4),
        st.font_small,
        DT_LEFT,
    );

    // 7. Interactive Buttons
    for (idx, btn) in st.buttons.iter().enumerate() {
        if !button_visible(st, btn.kind, mode, &snap) {
            continue;
        }
        let hovered = st.hover_idx == Some(idx);
        let pressed = st.pressed_idx == Some(idx);
        let active = match btn.kind {
            BtnKind::CamAel => st.emu.is_ael(),
            BtnKind::CamPlay => st.emu.is_playback(),
            BtnKind::CamPower => st.emu.is_power_on(),
            BtnKind::CamRearEvf => spec.rec_on_rear && st.emu.is_recording(),
            BtnKind::CamTopSlot1 => !spec.rec_on_rear && st.emu.is_recording(),
            BtnKind::CamSmq => st.emu.still_movie_pos() > 0,
            _ => false,
        };
        let label = button_label(st, btn, mode);

        match btn.style {
            BtnStyle::Ghost => {
                if pressed {
                    fill_solid(
                        hdc,
                        btn.rect.left,
                        btn.rect.top,
                        btn.rect.right,
                        btn.rect.bottom,
                        c(C_PRESS),
                    );
                } else if hovered {
                    fill_solid(
                        hdc,
                        btn.rect.left,
                        btn.rect.top,
                        btn.rect.right,
                        btn.rect.bottom,
                        c(C_HOVER),
                    );
                }
                draw_text(
                    hdc,
                    btn.rect,
                    &label,
                    c(if hovered { C_INK_1 } else { C_INK_2 }),
                    st.font_small,
                    DT_CENTER,
                );
            }
            BtnStyle::Primary => {
                let (bg, br) = if pressed {
                    (C_BLUE_BTN_PRESS, C_BLUE_BTN_EDGE)
                } else if hovered {
                    (C_BLUE_BTN_HOVER, C_BLUE)
                } else {
                    (C_BLUE_BTN, C_BLUE_BTN_EDGE)
                };
                draw_box(hdc, btn.rect, c(bg), c(br));
                draw_text(hdc, btn.rect, &label, c(C_INK_1), st.font_cta, DT_CENTER);
            }
            BtnStyle::Secondary => {
                let (bg, br, fg) = if pressed {
                    (C_PRESS, C_BLUE, C_INK_1)
                } else if hovered {
                    (C_HOVER, C_CAD_HI, C_INK_1)
                } else {
                    (C_OBSIDIAN, (42, 47, 64), C_INK_2)
                };
                draw_box(hdc, btn.rect, c(bg), c(br));
                draw_text(hdc, btn.rect, &label, c(fg), st.font_ui, DT_CENTER);
            }
            BtnStyle::Link => {
                draw_text(
                    hdc,
                    btn.rect,
                    &label,
                    c(if hovered { C_INK_1 } else { C_INK_3 }),
                    st.font_small,
                    DT_LEFT,
                );
            }
            BtnStyle::HwRect | BtnStyle::HwDial => {
                let hl = (btn.kind == BtnKind::CamSmq && mode == RailMode::Disconnected)
                    || (btn.kind == BtnKind::Emu(HuiEvt::BtnMenu)
                        && ((mode == RailMode::Done && snap.last_action == Some(Action::Install))
                            || (mode == RailMode::Disconnected && !st.has_interacted)));
                let (bg, br, fg) = if pressed {
                    (C_BLUE_BTN, C_BLUE, C_INK_1)
                } else if active {
                    if btn.kind == BtnKind::CamAel {
                        (C_AMBER_BG, C_AMBER, C_AMBER)
                    } else if btn.kind == BtnKind::CamTopSlot1 || btn.kind == BtnKind::CamSmq {
                        (C_RED_BG, C_RED, C_RED)
                    } else {
                        (C_SAGE_BG, C_SAGE, C_SAGE)
                    }
                } else if hl {
                    ((26, 44, 78), C_BLUE, C_INK_1)
                } else if hovered {
                    ((29, 35, 50), C_BLUE, C_INK_1)
                } else {
                    (C_SURFACE, C_CAD, C_INK_2)
                };
                draw_box(hdc, btn.rect, c(bg), c(br));
                draw_text(hdc, btn.rect, &label, c(fg), st.font_hw, DT_CENTER);
            }
            BtnStyle::HwCircle => {
                if btn.kind == BtnKind::CamRearEvf && !spec.rec_on_rear {
                    draw_box(
                        hdc,
                        btn.rect,
                        c(if hovered { (29, 35, 50) } else { C_SURFACE }),
                        c(if hovered { C_BLUE } else { C_CAD }),
                    );
                    draw_text(hdc, btn.rect, "C1", c(C_INK_2), st.font_hw, DT_CENTER);
                } else {
                    let br = if active {
                        C_RED
                    } else if hovered {
                        C_BLUE
                    } else {
                        C_CAD_HI
                    };
                    let bg = if active {
                        C_RED_BG
                    } else if pressed {
                        C_BLUE_BTN
                    } else {
                        C_SURFACE
                    };
                    draw_circle(hdc, btn.rect, c(bg), c(br));
                    if btn.kind == BtnKind::CamRearEvf {
                        let cx = (btn.rect.left + btn.rect.right) / 2;
                        let cy = (btn.rect.top + btn.rect.bottom) / 2;
                        draw_circle(
                            hdc,
                            RECT {
                                left: cx - 4,
                                top: cy - 4,
                                right: cx + 4,
                                bottom: cy + 4,
                            },
                            c(C_RED),
                            c(C_RED),
                        );
                    } else if !label.is_empty() {
                        draw_text(hdc, btn.rect, &label, c(C_INK_1), st.font_hw, DT_CENTER);
                    }
                }
            }
            BtnStyle::HwArrow => {
                draw_text(
                    hdc,
                    btn.rect,
                    &label,
                    c(if hovered || pressed { C_BLUE } else { C_INK_2 }),
                    st.font_small,
                    DT_CENTER,
                );
            }
        }
    }

    // 8. Custom Obsidian Dropdown Menu Overlays (painted LAST)
    match st.open_drop {
        Some(DropKind::Camera) => draw_camera_menu(hdc, st),
        Some(DropKind::Layout) => draw_layout_menu(hdc, st),
        Some(DropKind::Theme) => draw_theme_menu(hdc, st),
        None => {}
    }
}

fn hit_button(st: &WinState, x: i32, y: i32) -> Option<usize> {
    let snap = st.bridge.snapshot();
    let mode = compute_rail_mode(&snap);
    for (i, b) in st.buttons.iter().enumerate() {
        if !button_visible(st, b.kind, mode, &snap) {
            continue;
        }
        if x >= b.rect.left && x < b.rect.right && y >= b.rect.top && y < b.rect.bottom {
            return Some(i);
        }
    }
    None
}

fn sync_log_visibility(st: &WinState) {
    let snap = st.bridge.snapshot();
    let mode = compute_rail_mode(&snap);
    let show = matches!(mode, RailMode::Loading | RailMode::Error | RailMode::Done)
        && (mode == RailMode::Error || st.log_expanded);
    unsafe {
        let _ = ShowWindow(st.log_hwnd, if show { SW_SHOW } else { SW_HIDE });
    }
}

fn activate_button(hwnd: HWND, st: &mut WinState, kind: BtnKind) {
    let spec = hw_spec(st.selected_body);
    let snap = st.bridge.snapshot();
    let mode = compute_rail_mode(&snap);

    match kind {
        BtnKind::CheckUpdates => {
            let bridge = st.bridge.clone();
            thread::spawn(move || match updater::check_for_updates() {
                Ok(updater::UpdateCheck::UpToDate(v)) => {
                    bridge.push_log(format!("VoidSony v{v} is up to date."));
                }
                Ok(updater::UpdateCheck::Available { version, url }) => {
                    bridge.push_log(format!(
                        "Update available: v{version} — opening download page..."
                    ));
                    updater::open_url(&url);
                }
                Err(e) => {
                    bridge.push_log(format!("Update check failed: {e}"));
                }
            });
        }
        BtnKind::DryRun => {
            st.bridge
                .start_action(st.selected_body, Action::DryRunInstall);
        }
        BtnKind::ToggleLog => {
            st.log_expanded = !st.log_expanded;
            sync_log_visibility(st);
        }
        BtnKind::PrimaryAct => {
            st.bridge.start_action(st.selected_body, Action::Install);
        }
        BtnKind::SecondaryAct => {
            if matches!(mode, RailMode::Done | RailMode::Error) {
                st.bridge.clear_status();
                st.log_expanded = false;
                sync_log_visibility(st);
            } else {
                st.bridge.start_action(st.selected_body, Action::Check);
            }
        }
        BtnKind::UnloadAct => {
            st.bridge.start_action(st.selected_body, Action::Revert);
        }
        BtnKind::OpenUrl(url) => {
            updater::open_url(url);
        }
        BtnKind::CamDrive => {
            st.has_interacted = true;
            st.emu.step_drive_dial(1);
        }
        BtnKind::CamFocus => {
            st.has_interacted = true;
            st.emu.step_focus_dial(1);
        }
        BtnKind::CamMode => {
            st.has_interacted = true;
            st.emu.cycle_mode_dial();
        }
        BtnKind::CamSmq => {
            st.has_interacted = true;
            st.emu.cycle_still_movie();
        }
        BtnKind::CamTopSlot1 => {
            st.has_interacted = true;
            if spec.rec_on_rear {
                st.emu.c_btn(1)
            } else {
                st.emu.movie_rec()
            }
        }
        BtnKind::CamRearEvf => {
            st.has_interacted = true;
            if spec.rec_on_rear {
                st.emu.movie_rec()
            } else {
                st.emu.c_btn(1)
            }
        }
        BtnKind::CamC(n) => {
            st.has_interacted = true;
            st.emu.c_btn(n);
        }
        BtnKind::CamEv => {
            st.has_interacted = true;
            st.emu.step_ev_dial(1);
        }
        BtnKind::CamHalf => {
            st.has_interacted = true;
            st.emu.shutter_half();
        }
        BtnKind::CamShutter => {
            st.has_interacted = true;
            st.emu.shutter_full();
        }
        BtnKind::CamPower => {
            st.has_interacted = true;
            st.emu.power_toggle();
        }
        BtnKind::CamAfOn => {
            st.has_interacted = true;
            st.emu.af_on();
        }
        BtnKind::CamAel => {
            st.has_interacted = true;
            st.emu.ael();
        }
        BtnKind::CamPlay => {
            st.has_interacted = true;
            st.emu.playback();
        }
        BtnKind::CamC4Smart => {
            st.has_interacted = true;
            if st.emu.is_open() || st.emu.is_playback() {
                st.emu.send(HuiEvt::BtnTrash);
            } else {
                st.emu.c_btn(4);
            }
        }
        BtnKind::CamWheel(d) => {
            st.has_interacted = true;
            st.emu.wheel_dir(d);
        }
        BtnKind::Emu(e) => {
            st.has_interacted = true;
            st.emu.send(e);
        }
    }

    if let Some(m) = st.emu.poll_log() {
        st.emu_hint = m;
    }
    sync_log_visibility(st);
    unsafe {
        let _ = InvalidateRect(hwnd, None, false);
    }
}

fn map_lcd_coords(x: i32, y: i32) -> (i32, i32) {
    let lx = (((x - LCD_X) as f64 / LCD_W as f64) * EMU_WIDTH as f64).round() as i32;
    let ly = (((y - LCD_Y) as f64 / LCD_H as f64) * EMU_HEIGHT as f64).round() as i32;
    (
        lx.clamp(0, EMU_WIDTH as i32 - 1),
        ly.clamp(0, EMU_HEIGHT as i32 - 1),
    )
}

unsafe extern "system" fn wnd_proc(
    hwnd: HWND,
    msg: u32,
    wparam: WPARAM,
    lparam: LPARAM,
) -> LRESULT {
    match msg {
        WM_PAINT => {
            let mut ps = PAINTSTRUCT::default();
            let hdc = BeginPaint(hwnd, &mut ps);
            STATE.with(|cell| {
                if let Some(st) = cell.borrow_mut().as_mut() {
                    paint_window(hdc, st);
                }
            });
            let _ = EndPaint(hwnd, &ps);
            LRESULT(0)
        }
        WM_MOUSEMOVE => {
            let x = (lparam.0 & 0xFFFF) as i16 as i32;
            let y = ((lparam.0 >> 16) & 0xFFFF) as i16 as i32;
            STATE.with(|cell| {
                if let Some(st) = cell.borrow_mut().as_mut() {
                    if !st.tracking_mouse {
                        let mut tme = TRACKMOUSEEVENT {
                            cbSize: std::mem::size_of::<TRACKMOUSEEVENT>() as u32,
                            dwFlags: TME_LEAVE,
                            hwndTrack: hwnd,
                            dwHoverTime: 0,
                        };
                        let _ = TrackMouseEvent(&mut tme);
                        st.tracking_mouse = true;
                    }
                    if let Some(open) = st.open_drop {
                        let in_menu = pt_in_rect(drop_menu_rect(open), x, y);
                        let menu_hover = if in_menu {
                            hit_drop_menu_row(open, x, y)
                        } else {
                            None
                        };
                        let over_drop = if in_menu {
                            None
                        } else {
                            hit_drop_trigger(x, y)
                        };
                        let cur = LoadCursorW(
                            None,
                            if menu_hover.is_some() || over_drop.is_some() {
                                IDC_HAND
                            } else {
                                IDC_ARROW
                            },
                        )
                        .unwrap_or_default();
                        let _ = SetCursor(cur);
                        let mut dirty = false;
                        if menu_hover != st.drop_menu_hover {
                            st.drop_menu_hover = menu_hover;
                            dirty = true;
                        }
                        if over_drop != st.hovered_drop {
                            st.hovered_drop = over_drop;
                            dirty = true;
                        }
                        if st.hover_idx.take().is_some() {
                            dirty = true;
                        }
                        if dirty {
                            let _ = InvalidateRect(hwnd, None, false);
                        }
                        return;
                    }
                    if st.dragging_lcd {
                        let (lx, ly) = map_lcd_coords(x, y);
                        st.emu.touch_move(lx, ly);
                        if let Some(m) = st.emu.poll_log() {
                            st.emu_hint = m;
                        }
                        let _ = InvalidateRect(hwnd, None, false);
                        return;
                    }
                    let over_lcd =
                        x >= LCD_X && x < LCD_X + LCD_W && y >= LCD_Y && y < LCD_Y + LCD_H;
                    let over_drop = if over_lcd {
                        None
                    } else {
                        hit_drop_trigger(x, y)
                    };
                    let new_hover = if over_lcd || over_drop.is_some() {
                        None
                    } else {
                        hit_button(st, x, y)
                    };
                    if over_lcd {
                        let (lx, ly) = map_lcd_coords(x, y);
                        let kind = st.emu.hover_test(lx, ly);
                        let cur = LoadCursorW(None, if kind > 0 { IDC_HAND } else { IDC_ARROW })
                            .unwrap_or_default();
                        let _ = SetCursor(cur);
                        let _ = InvalidateRect(hwnd, None, false);
                    } else if over_drop.is_some() {
                        let cur = LoadCursorW(None, IDC_HAND).unwrap_or_default();
                        let _ = SetCursor(cur);
                    } else {
                        let cur = LoadCursorW(
                            None,
                            if new_hover.is_some() {
                                IDC_HAND
                            } else {
                                IDC_ARROW
                            },
                        )
                        .unwrap_or_default();
                        let _ = SetCursor(cur);
                    }
                    let mut dirty = false;
                    if over_drop != st.hovered_drop {
                        st.hovered_drop = over_drop;
                        dirty = true;
                    }
                    if new_hover != st.hover_idx {
                        st.hover_idx = new_hover;
                        dirty = true;
                    }
                    if dirty {
                        let _ = InvalidateRect(hwnd, None, false);
                    }
                }
            });
            LRESULT(0)
        }
        WM_MOUSELEAVE => {
            STATE.with(|cell| {
                if let Some(st) = cell.borrow_mut().as_mut() {
                    st.tracking_mouse = false;
                    let mut dirty = false;
                    if st.hover_idx.take().is_some() {
                        dirty = true;
                    }
                    if st.hovered_drop.take().is_some() {
                        dirty = true;
                    }
                    if st.drop_menu_hover.take().is_some() {
                        dirty = true;
                    }
                    if dirty {
                        let _ = InvalidateRect(hwnd, None, false);
                    }
                }
            });
            LRESULT(0)
        }
        WM_LBUTTONDOWN => {
            let x = (lparam.0 & 0xFFFF) as i16 as i32;
            let y = ((lparam.0 >> 16) & 0xFFFF) as i16 as i32;
            STATE.with(|cell| {
                if let Some(st) = cell.borrow_mut().as_mut() {
                    if let Some(open) = st.open_drop {
                        let menu_rect = drop_menu_rect(open);
                        if let Some(row) = hit_drop_menu_row(open, x, y) {
                            match open {
                                DropKind::Camera => {
                                    if let Some(spec) = CAMERA_SPECS.get(row) {
                                        if let Ok(b) = find_body(spec.id) {
                                            st.selected_body = b.id;
                                        } else {
                                            st.selected_body = spec.id;
                                        }
                                        st.emu_hint =
                                            format!("{} ({} · {})", spec.name, spec.code, spec.fw);
                                    }
                                }
                                DropKind::Layout => {
                                    st.emu.set_layout(row as i32);
                                    st.has_interacted = true;
                                    if let Some(m) = st.emu.poll_log() {
                                        st.emu_hint = m;
                                    }
                                }
                                DropKind::Theme => {
                                    st.emu.set_theme(row as i32);
                                    st.has_interacted = true;
                                    if let Some(m) = st.emu.poll_log() {
                                        st.emu_hint = m;
                                    }
                                }
                            }
                            st.open_drop = None;
                            st.drop_menu_hover = None;
                            st.hovered_drop = hit_drop_trigger(x, y);
                            let _ = InvalidateRect(hwnd, None, false);
                            return;
                        }
                        if !pt_in_rect(menu_rect, x, y) {
                            if let Some(clicked_drop) = hit_drop_trigger(x, y) {
                                st.open_drop = if clicked_drop == open {
                                    None
                                } else {
                                    Some(clicked_drop)
                                };
                                st.drop_menu_hover = None;
                                st.hovered_drop = Some(clicked_drop);
                                st.hover_idx = None;
                                let _ = InvalidateRect(hwnd, None, false);
                                return;
                            }
                        }
                        st.open_drop = None;
                        st.drop_menu_hover = None;
                        st.hovered_drop = hit_drop_trigger(x, y);
                        let _ = InvalidateRect(hwnd, None, false);
                        return;
                    }
                    if let Some(clicked_drop) = hit_drop_trigger(x, y) {
                        st.open_drop = Some(clicked_drop);
                        st.drop_menu_hover = None;
                        st.hovered_drop = Some(clicked_drop);
                        st.hover_idx = None;
                        let _ = InvalidateRect(hwnd, None, false);
                        return;
                    }
                    if x >= LCD_X && x < LCD_X + LCD_W && y >= LCD_Y && y < LCD_Y + LCD_H {
                        st.has_interacted = true;
                        st.dragging_lcd = true;
                        let _ = SetCapture(hwnd);
                        let (lx, ly) = map_lcd_coords(x, y);
                        st.emu.touch_down(lx, ly);
                        if let Some(m) = st.emu.poll_log() {
                            st.emu_hint = m;
                        }
                        let _ = InvalidateRect(hwnd, None, false);
                        return;
                    }
                    if let Some(idx) = hit_button(st, x, y) {
                        st.pressed_idx = Some(idx);
                        let _ = SetCapture(hwnd);
                        let _ = InvalidateRect(hwnd, None, false);
                    }
                }
            });
            LRESULT(0)
        }
        WM_LBUTTONUP => {
            let x = (lparam.0 & 0xFFFF) as i16 as i32;
            let y = ((lparam.0 >> 16) & 0xFFFF) as i16 as i32;
            STATE.with(|cell| {
                if let Some(st) = cell.borrow_mut().as_mut() {
                    if st.dragging_lcd {
                        st.dragging_lcd = false;
                        let _ = ReleaseCapture();
                        let (lx, ly) = map_lcd_coords(x, y);
                        st.emu.touch_up(lx, ly);
                        if let Some(m) = st.emu.poll_log() {
                            st.emu_hint = m;
                        }
                        let _ = InvalidateRect(hwnd, None, false);
                        return;
                    }
                    if let Some(pidx) = st.pressed_idx.take() {
                        let _ = ReleaseCapture();
                        if hit_button(st, x, y) == Some(pidx) {
                            let kind = st.buttons[pidx].kind;
                            activate_button(hwnd, st, kind);
                        } else {
                            let _ = InvalidateRect(hwnd, None, false);
                        }
                    }
                }
            });
            LRESULT(0)
        }
        WM_MOUSEWHEEL => {
            let delta = ((wparam.0 >> 16) & 0xFFFF) as i16;
            if delta != 0 {
                STATE.with(|cell| {
                    if let Some(st) = cell.borrow_mut().as_mut() {
                        if st.open_drop.is_some() {
                            return;
                        }
                        let shift = GetKeyState(VK_SHIFT.0 as i32) < 0;
                        let evt = match (shift, delta > 0) {
                            (false, true) => HuiEvt::DialFrontCw,
                            (false, false) => HuiEvt::DialFrontCcw,
                            (true, true) => HuiEvt::DialRearCw,
                            (true, false) => HuiEvt::DialRearCcw,
                        };
                        st.emu.send(evt);
                        if let Some(m) = st.emu.poll_log() {
                            st.emu_hint = m;
                        }
                        let _ = InvalidateRect(hwnd, None, false);
                    }
                });
            }
            LRESULT(0)
        }
        WM_KEYDOWN => {
            let vk = wparam.0 as u16;
            STATE.with(|cell| {
                if let Some(st) = cell.borrow_mut().as_mut() {
                    if st.open_drop.is_some() && vk == VK_ESCAPE.0 {
                        st.open_drop = None;
                        st.drop_menu_hover = None;
                        let _ = InvalidateRect(hwnd, None, false);
                        return;
                    }
                    if vk == VK_UP.0 {
                        st.emu.send(HuiEvt::BtnUp);
                    } else if vk == VK_DOWN.0 {
                        st.emu.send(HuiEvt::BtnDown);
                    } else if vk == VK_LEFT.0 {
                        st.emu.send(HuiEvt::BtnLeft);
                    } else if vk == VK_RIGHT.0 {
                        st.emu.send(HuiEvt::BtnRight);
                    } else if vk == VK_RETURN.0 {
                        st.emu.send(HuiEvt::BtnCenter);
                    } else if vk == VK_BACK.0 || vk == VK_ESCAPE.0 {
                        st.emu.send(HuiEvt::BtnTrash);
                    } else if vk == VK_SPACE.0 {
                        st.emu.shutter_full();
                    } else {
                        match vk as u8 {
                            b'M' => st.emu.send(HuiEvt::BtnMenu),
                            b'1' => st.emu.c_btn(1),
                            b'2' => st.emu.c_btn(2),
                            b'3' => st.emu.c_btn(3),
                            b'4' => st.emu.c_btn(4),
                            b'5' => st.emu.c_btn(5),
                            b'I' => st.emu.send(HuiEvt::BtnDisp),
                            b'F' => st.emu.send(HuiEvt::BtnFn),
                            b'V' => st.emu.playback(),
                            b'G' => st.emu.open_find(),
                            b'R' => {
                                let ctrl = GetKeyState(VK_CONTROL.0 as i32) < 0;
                                if ctrl {
                                    st.open_drop = None;
                                    st.drop_menu_hover = None;
                                    st.emu.reset();
                                    st.emu.set_theme(0);
                                    st.emu.set_layout(0);
                                    let _ = st.emu.poll_log();
                                    st.emu_hint = "Simulator reset".into();
                                } else {
                                    st.emu.open_profiles();
                                }
                            }
                            b'L' => {
                                st.has_interacted = true;
                                let shift = GetKeyState(VK_SHIFT.0 as i32) < 0;
                                st.emu.step_layout(if shift { -1 } else { 1 });
                            }
                            b'T' => {
                                st.has_interacted = true;
                                let shift = GetKeyState(VK_SHIFT.0 as i32) < 0;
                                st.emu.step_theme(if shift { -1 } else { 1 });
                            }
                            0xDB => st.emu.send(HuiEvt::DialFrontCcw),
                            0xDD => st.emu.send(HuiEvt::DialFrontCw),
                            0xBD => st.emu.send(HuiEvt::DialRearCcw),
                            0xBB => st.emu.send(HuiEvt::DialRearCw),
                            _ => return,
                        }
                    }
                    if let Some(m) = st.emu.poll_log() {
                        st.emu_hint = m;
                    }
                    let _ = InvalidateRect(hwnd, None, false);
                }
            });
            LRESULT(0)
        }
        WM_TIMER => {
            STATE.with(|cell| {
                if let Some(st) = cell.borrow_mut().as_mut() {
                    st.tick_count = st.tick_count.wrapping_add(1);
                    let mut redraw = st.emu.tick();
                    if st.tick_count % 45 == 0 {
                        let usb = st.bridge.refresh_usb();
                        if let Some(det) = usb.detected_body_id {
                            if !st.auto_selected_usb {
                                st.auto_selected_usb = true;
                                st.selected_body = det;
                            }
                        } else {
                            st.auto_selected_usb = false;
                        }
                        redraw = true;
                    }
                    let snap = st.bridge.snapshot();
                    if snap.logs.len() != st.last_log_count {
                        st.last_log_count = snap.logs.len();
                        let text = snap.logs.join("\r\n");
                        let w = wide(&text);
                        let _ = SetWindowTextW(st.log_hwnd, PCWSTR(w.as_ptr()));
                        sync_log_visibility(st);
                        redraw = true;
                    }
                    if redraw {
                        let _ = InvalidateRect(hwnd, None, false);
                    }
                }
            });
            LRESULT(0)
        }
        WM_CTLCOLORSTATIC => {
            let hdc = HDC(wparam.0 as *mut _);
            SetTextColor(hdc, c(C_INK_2));
            SetBkMode(hdc, TRANSPARENT);
            let mut br = HBRUSH::default();
            STATE.with(|cell| {
                if let Some(st) = cell.borrow().as_ref() {
                    br = st.log_brush;
                }
            });
            LRESULT(br.0 as isize)
        }
        WM_CLOSE | WM_DESTROY => {
            PostQuitMessage(0);
            LRESULT(0)
        }
        _ => DefWindowProcW(hwnd, msg, wparam, lparam),
    }
}

pub fn run_app() {
    unsafe {
        let hinst: HINSTANCE = GetModuleHandleW(None).unwrap().into();
        let cls_name = wide("VoidSonyC2Window");
        let wc = WNDCLASSW {
            lpfnWndProc: Some(wnd_proc),
            hInstance: hinst,
            hCursor: LoadCursorW(None, IDC_ARROW).unwrap_or_default(),
            lpszClassName: PCWSTR(cls_name.as_ptr()),
            ..Default::default()
        };
        RegisterClassW(&wc);

        let title = wide("VoidSony");
        let style = WS_OVERLAPPED | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE;
        let hwnd = CreateWindowExW(
            Default::default(),
            PCWSTR(cls_name.as_ptr()),
            PCWSTR(title.as_ptr()),
            style,
            CW_USEDEFAULT,
            CW_USEDEFAULT,
            WIN_W,
            WIN_H,
            None,
            None,
            hinst,
            None,
        )
        .expect("CreateWindowExW failed");

        let dark: u32 = 1;
        let _ = DwmSetWindowAttribute(
            hwnd,
            DWMWA_USE_IMMERSIVE_DARK_MODE,
            &dark as *const _ as *const _,
            std::mem::size_of::<u32>() as u32,
        );

        let segoe = wide("Segoe UI");
        let consolas = wide("Consolas");
        let q = CLEARTYPE_QUALITY.0 as u32;
        let font_brand = CreateFontW(
            -16,
            0,
            0,
            0,
            600,
            0,
            0,
            0,
            0,
            0,
            0,
            q,
            0,
            PCWSTR(segoe.as_ptr()),
        );
        let font_title = CreateFontW(
            -25,
            0,
            0,
            0,
            500,
            0,
            0,
            0,
            0,
            0,
            0,
            q,
            0,
            PCWSTR(segoe.as_ptr()),
        );
        let font_cta = CreateFontW(
            -15,
            0,
            0,
            0,
            500,
            0,
            0,
            0,
            0,
            0,
            0,
            q,
            0,
            PCWSTR(segoe.as_ptr()),
        );
        let font_ui = CreateFontW(
            -14,
            0,
            0,
            0,
            400,
            0,
            0,
            0,
            0,
            0,
            0,
            q,
            0,
            PCWSTR(segoe.as_ptr()),
        );
        let font_hw = CreateFontW(
            -11,
            0,
            0,
            0,
            600,
            0,
            0,
            0,
            0,
            0,
            0,
            q,
            0,
            PCWSTR(segoe.as_ptr()),
        );
        let font_menu_bold = CreateFontW(
            -12,
            0,
            0,
            0,
            600,
            0,
            0,
            0,
            0,
            0,
            0,
            q,
            0,
            PCWSTR(segoe.as_ptr()),
        );
        let font_small = CreateFontW(
            -12,
            0,
            0,
            0,
            400,
            0,
            0,
            0,
            0,
            0,
            0,
            q,
            0,
            PCWSTR(segoe.as_ptr()),
        );
        let font_mono = CreateFontW(
            -12,
            0,
            0,
            0,
            400,
            0,
            0,
            0,
            0,
            0,
            0,
            q,
            0,
            PCWSTR(consolas.as_ptr()),
        );

        let rx = STAGE_W + 26;
        let rw = RAIL_W - 52;
        let edit_cls = wide("EDIT");
        let log_hwnd = CreateWindowExW(
            Default::default(),
            PCWSTR(edit_cls.as_ptr()),
            PCWSTR::null(),
            WS_CHILD
                | WS_VSCROLL
                | windows::Win32::UI::WindowsAndMessaging::WINDOW_STYLE(
                    (ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL) as u32,
                ),
            rx,
            TOP_H + 354,
            rw,
            72,
            hwnd,
            None,
            hinst,
            None,
        )
        .expect("log EDIT failed");
        let _ = windows::Win32::UI::WindowsAndMessaging::SendMessageW(
            log_hwnd,
            windows::Win32::UI::WindowsAndMessaging::WM_SETFONT,
            WPARAM(font_mono.0 as usize),
            LPARAM(1),
        );

        let log_brush = CreateSolidBrush(c(C_BG));
        let bridge = InstallerBridge::new();

        let mut emu = Emulator::new();
        if let Ok(url) = std::env::var("VOIDSONY_LINK_URL") {
            if !url.trim().is_empty() {
                let _ = emu.connect_link(&url);
            }
        }
        STATE.with(|cell| {
            *cell.borrow_mut() = Some(WinState {
                emu,
                bridge,
                selected_body: DEFAULT_BODY_ID,
                has_interacted: false,
                log_expanded: false,
                dragging_lcd: false,
                open_drop: None,
                hovered_drop: None,
                drop_menu_hover: None,
                hover_idx: None,
                pressed_idx: None,
                tracking_mouse: false,
                buttons: build_buttons(),
                log_hwnd,
                log_brush,
                font_brand,
                font_title,
                font_cta,
                font_ui,
                font_hw,
                font_menu_bold,
                font_small,
                font_mono,
                last_log_count: 0,
                tick_count: 0,
                auto_selected_usb: false,
                emu_hint: "Click the camera screen or any hardware control".into(),
            });
        });

        let _ = ShowWindow(hwnd, SW_SHOW);
        let _ = SetTimer(hwnd, TIMER_ID, 33, None);

        let mut msg = MSG::default();
        while GetMessageW(&mut msg, None, 0, 0).into() {
            let _ = TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
}
