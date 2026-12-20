use std::collections::HashMap;
use std::ffi::{CStr, CString};
use std::os::raw::c_char;
use std::sync::{Mutex, OnceLock};
use std::time::{Duration, Instant};
use zune_jpeg::zune_core::colorspace::ColorSpace;
use zune_jpeg::zune_core::options::DecoderOptions;
use zune_jpeg::JpegDecoder;

pub mod crypto {
    use sha2::{Digest, Sha256};

    pub fn sha256_hex(data: &[u8]) -> String {
        let mut h = Sha256::new();
        h.update(data);
        let d = h.finalize();
        let mut out = String::with_capacity(64);
        for b in d {
            use std::fmt::Write;
            let _ = write!(&mut out, "{b:02x}");
        }
        out
    }
}

#[allow(dead_code)]
#[path = "../../../cli/src/vlk.rs"]
pub mod vlk;

#[allow(dead_code)]
#[path = "../../../cli/src/link.rs"]
pub mod link;

use link::{LinkState, LinkTarget, LiveLinkSession};

pub const VS_EMU_WIDTH: usize = 640;
pub const VS_EMU_HEIGHT: usize = 480;
pub const VS_EMU_RGBA_BYTES: usize = VS_EMU_WIDTH * VS_EMU_HEIGHT * 4;

// Core hui_setting_id_t indices (must match x2d_menu/core/hui_types.h)
const SET_SHUTTER: i32 = 0;
const SET_APERTURE: i32 = 1;
const SET_ISO: i32 = 2;
const SET_EV_COMP: i32 = 3;
const SET_AF_MODE: i32 = 5;
const SET_WB_KELVIN: i32 = 29;
const SET_THEME: i32 = 82;
const SET_FOCUS_PULL: i32 = 90;

const RECONCILE_TIMEOUT: Duration = Duration::from_millis(550);

extern "C" {
    fn hui_web_init();
    fn hui_web_fb_ptr() -> *const u8;
    fn hui_web_cam_fb_ptr() -> *mut u8;
    fn hui_web_set_live_cam(enabled: i32);
    fn hui_web_mark_cam_frame();
    fn hui_web_last_log_ptr() -> *const c_char;
    fn hui_web_is_open() -> i32;
    fn hui_web_is_recording() -> i32;
    fn hui_web_is_ael() -> i32;
    fn hui_web_is_playback() -> i32;
    fn hui_web_shoot_mode() -> i32;
    fn hui_web_shot_count() -> u32;
    fn hui_web_render() -> i32;
    fn hui_web_tick() -> i32;
    fn hui_web_touch(kind: i32, x: i32, y: i32);
    fn hui_web_event(evt_type: i32);
    fn hui_web_shutter_half();
    fn hui_web_shutter_full();
    fn hui_web_movie_rec();
    fn hui_web_af_on();
    fn hui_web_ael();
    fn hui_web_c_btn(c_num: i32);
    fn hui_web_playback();
    fn hui_web_get_theme() -> i32;
    fn hui_web_set_theme(idx: i32);
    fn hui_web_get_layout() -> i32;
    fn hui_web_set_layout(idx: i32);
    fn hui_web_set_apply_cb(cb: Option<extern "C" fn(i32, i32)>);
    fn hui_web_sync_remote_setting(setting_id: i32, value: i32);
    fn hui_web_set_remote_status(
        active: i32,
        connected: i32,
        rtt_ms: i32,
        pending_lo: u64,
        pending_hi: u64,
        ack_flash: i32,
    );
    fn hui_web_sync_remote_telemetry(
        battery_pct: i32,
        shoot_mode: i32,
        focus_pos: u32,
        recording: i32,
        playback: i32,
        shots: u32,
    );
}

#[repr(C)]
pub struct VsSnapshot {
    pub lan_active: bool,
    pub lan_connected: bool,
    pub menu_open: bool,
    pub recording: bool,
    pub playback: bool,
    pub ael: bool,
    pub theme_idx: i32,
    pub layout_idx: i32,
    pub battery_pct: i32,
    pub shots: u32,
    pub focus_pos: u32,
    pub rtt_ms: i32,
    pub pending_count: u32,
    pub ack_seq: u32,
    pub model: [c_char; 64],
    pub fw: [c_char; 24],
    pub mode: [c_char; 16],
    pub shutter: [c_char; 24],
    pub aperture: [c_char; 24],
    pub iso: [c_char; 24],
    pub ev: [c_char; 24],
    pub wb: [c_char; 24],
    pub af: [c_char; 24],
    pub status_line: [c_char; 160],
}

impl Default for VsSnapshot {
    fn default() -> Self {
        Self {
            lan_active: false,
            lan_connected: false,
            menu_open: false,
            recording: false,
            playback: false,
            ael: false,
            theme_idx: 0,
            layout_idx: 0,
            battery_pct: 84,
            shots: 0,
            focus_pos: 32768,
            rtt_ms: -1,
            pending_count: 0,
            ack_seq: 0,
            model: [0; 64],
            fw: [0; 24],
            mode: [0; 16],
            shutter: [0; 24],
            aperture: [0; 24],
            iso: [0; 24],
            ev: [0; 24],
            wb: [0; 24],
            af: [0; 24],
            status_line: [0; 160],
        }
    }
}

fn write_cstr_buf<const N: usize>(dst: &mut [c_char; N], src: &str) {
    dst.fill(0);
    let bytes = src.as_bytes();
    let max_len = bytes.len().min(N - 1);
    for (i, &b) in bytes[..max_len].iter().enumerate() {
        dst[i] = b as c_char;
    }
}

#[derive(Clone, Copy)]
struct PendingWrite {
    target: i32,
    sent_at: Instant,
}

static OUTBOUND_SETTINGS: OnceLock<Mutex<Vec<(i32, i32)>>> = OnceLock::new();

extern "C" fn on_c99_apply_setting(setting_id: i32, value: i32) {
    let q = OUTBOUND_SETTINGS.get_or_init(|| Mutex::new(Vec::new()));
    if let Ok(mut g) = q.lock() {
        g.push((setting_id, value));
    }
}

struct IosEngine {
    initialized: bool,
    link: Option<LiveLinkSession>,
    link_jpeg_seq: u64,
    link_last_state: Option<LinkState>,
    local_focus_pos: u32,
    pending: HashMap<i32, PendingWrite>,
    pending_layout: Option<PendingWrite>,
    rtt_ms: i32,
    ack_seq: u32,
    status_override: Option<String>,
}

impl IosEngine {
    fn new() -> Self {
        Self {
            initialized: false,
            link: None,
            link_jpeg_seq: 0,
            link_last_state: None,
            local_focus_pos: 32768,
            pending: HashMap::new(),
            pending_layout: None,
            rtt_ms: -1,
            ack_seq: 0,
            status_override: None,
        }
    }

    fn ensure_init(&mut self) {
        if !self.initialized {
            unsafe {
                hui_web_init();
                hui_web_set_apply_cb(Some(on_c99_apply_setting));
            }
            self.initialized = true;
        }
    }

    fn pending_masks(&self) -> (u64, u64) {
        let mut lo = 0u64;
        let mut hi = 0u64;
        for &id in self.pending.keys() {
            if (0..64).contains(&id) {
                lo |= 1u64 << (id as u32);
            } else if (64..128).contains(&id) {
                hi |= 1u64 << ((id - 64) as u32);
            }
        }
        (lo, hi)
    }

    fn push_remote_status(&self, ack_flash: bool) {
        let active = self.link.is_some();
        let connected = self.link.as_ref().is_some_and(|s| s.is_connected());
        let (lo, hi) = self.pending_masks();
        unsafe {
            hui_web_set_remote_status(
                i32::from(active),
                i32::from(connected),
                self.rtt_ms,
                lo,
                hi,
                i32::from(ack_flash),
            );
        }
    }

    /// Flushes any setting changes emitted by local C99 UI interactions (0ms local feedback!)
    /// into idempotent WebSocket SET commands with per-setting pending-ACK tracking.
    fn flush_outbound_changes(&mut self) {
        let q = OUTBOUND_SETTINGS.get_or_init(|| Mutex::new(Vec::new()));
        let items: Vec<(i32, i32)> = match q.lock() {
            Ok(mut g) => std::mem::take(&mut *g),
            Err(_) => Vec::new(),
        };
        if items.is_empty() {
            return;
        }
        let Some(ref sess) = self.link else {
            return;
        };
        let now = Instant::now();
        for (id, val) in items {
            let cmd = if id == SET_THEME {
                format!(r#"{{"op":"theme","arg0":{val}}}"#)
            } else if id == SET_FOCUS_PULL {
                format!(r#"{{"op":"focus_pull","arg0":{val}}}"#)
            } else {
                format!(r#"{{"op":"set","arg0":{id},"arg1":{val}}}"#)
            };
            sess.send_cmd_async(cmd);
            self.pending.insert(
                id,
                PendingWrite {
                    target: val,
                    sent_at: now,
                },
            );
        }
        self.push_remote_status(false);
    }

    /// Reconciles incoming camera telemetry against our optimistic local C99 UI state:
    /// - Holds local optimistic value while camera ACK is in flight (zero slider rubber-banding!).
    /// - Measures live RTT & fires confirmation flash when camera matches target.
    /// - Smoothly adopts camera's clamped value if reconcile timeout expires.
    fn reconcile_from_camera(&mut self, st: &LinkState) {
        let now = Instant::now();
        let mut acked_any = false;

        let pairs = [
            (SET_SHUTTER, st.shutter_idx),
            (SET_APERTURE, st.aperture_idx),
            (SET_ISO, st.iso_idx),
            (SET_EV_COMP, st.ev_idx),
            (SET_WB_KELVIN, st.wb_kelvin_idx),
            (SET_AF_MODE, st.af_mode_idx),
            (SET_THEME, st.theme),
        ];

        for (id, cam_val) in pairs {
            if cam_val < 0 {
                // Authoritative camera telemetry marked this field invalid/unsupported (e.g. VLK1 valid_mask=0)
                continue;
            }
            if let Some(&pw) = self.pending.get(&id) {
                if cam_val == pw.target {
                    self.rtt_ms = now.duration_since(pw.sent_at).as_millis().min(9999) as i32;
                    self.pending.remove(&id);
                    self.ack_seq = self.ack_seq.wrapping_add(1);
                    acked_any = true;
                } else if now.duration_since(pw.sent_at) >= RECONCILE_TIMEOUT {
                    self.pending.remove(&id);
                    unsafe { hui_web_sync_remote_setting(id, cam_val) };
                }
            } else {
                unsafe { hui_web_sync_remote_setting(id, cam_val) };
            }
        }

        // Expire any non-echoed secondary settings after a brief confirm window
        let stale_ids: Vec<i32> = self
            .pending
            .iter()
            .filter(|(id, pw)| {
                !pairs.iter().any(|(pid, _)| pid == *id)
                    && now.duration_since(pw.sent_at) >= Duration::from_millis(120)
            })
            .map(|(id, _)| *id)
            .collect();
        for id in stale_ids {
            if let Some(pw) = self.pending.remove(&id) {
                self.rtt_ms = now.duration_since(pw.sent_at).as_millis().min(9999) as i32;
                self.ack_seq = self.ack_seq.wrapping_add(1);
                acked_any = true;
            }
        }

        if let Some(pl) = self.pending_layout {
            if st.layout == pl.target {
                self.rtt_ms = now.duration_since(pl.sent_at).as_millis().min(9999) as i32;
                self.pending_layout = None;
                self.ack_seq = self.ack_seq.wrapping_add(1);
                acked_any = true;
            } else if now.duration_since(pl.sent_at) >= RECONCILE_TIMEOUT {
                self.pending_layout = None;
            }
        }

        let mode_id = match st.mode.as_str() {
            "M" => 0,
            "A" => 1,
            "S" => 2,
            "P" => 3,
            "MOVIE" => 4,
            _ => 0,
        };
        let batt = if st.battery >= 0 { st.battery } else { 84 };
        unsafe {
            hui_web_sync_remote_telemetry(
                batt,
                mode_id,
                st.focus_pos,
                i32::from(st.recording),
                i32::from(st.playback),
                st.shots,
            );
        }
        self.push_remote_status(acked_any);
    }
}

static ENGINE: OnceLock<Mutex<IosEngine>> = OnceLock::new();

fn with_engine<R>(f: impl FnOnce(&mut IosEngine) -> R) -> R {
    let mu = ENGINE.get_or_init(|| Mutex::new(IosEngine::new()));
    let mut guard = mu.lock().unwrap_or_else(|e| e.into_inner());
    guard.ensure_init();
    f(&mut guard)
}

fn decode_jpeg_to_rgba_640x480(jpeg: &[u8], dst: &mut [u8]) -> bool {
    let opts = DecoderOptions::default().jpeg_set_out_colorspace(ColorSpace::RGBA);
    let mut dec = JpegDecoder::new_with_options(jpeg, opts);
    let Ok(pixels) = dec.decode() else {
        return false;
    };
    let Some(info) = dec.info() else {
        return false;
    };
    let sw = info.width as usize;
    let sh = info.height as usize;
    if sw == 0 || sh == 0 || pixels.len() < sw * sh * 4 {
        return false;
    }
    if sw == VS_EMU_WIDTH && sh == VS_EMU_HEIGHT {
        dst[..VS_EMU_RGBA_BYTES].copy_from_slice(&pixels[..VS_EMU_RGBA_BYTES]);
        return true;
    }
    for y in 0..VS_EMU_HEIGHT {
        let sy = (y * sh) / VS_EMU_HEIGHT;
        for x in 0..VS_EMU_WIDTH {
            let sx = (x * sw) / VS_EMU_WIDTH;
            let si = (sy * sw + sx) * 4;
            let di = (y * VS_EMU_WIDTH + x) * 4;
            dst[di..di + 4].copy_from_slice(&pixels[si..si + 4]);
        }
    }
    true
}

#[no_mangle]
pub extern "C" fn vs_init() {
    with_engine(|eng| {
        unsafe { hui_web_render() };
        eng.status_override = Some("Local C99 Simulator".into());
    });
}

#[no_mangle]
pub extern "C" fn vs_reset() {
    with_engine(|eng| {
        eng.link = None;
        eng.link_last_state = None;
        eng.pending.clear();
        eng.pending_layout = None;
        eng.rtt_ms = -1;
        eng.local_focus_pos = 32768;
        unsafe {
            hui_web_set_live_cam(0);
            hui_web_init();
            hui_web_set_apply_cb(Some(on_c99_apply_setting));
            hui_web_render();
        }
        eng.status_override = Some("Simulator reset".into());
    });
}

#[no_mangle]
pub unsafe extern "C" fn vs_tick_and_copy_rgba(dst_rgba: *mut u8, dst_cap: usize) -> bool {
    if dst_rgba.is_null() || dst_cap < VS_EMU_RGBA_BYTES {
        return false;
    }
    let dst = std::slice::from_raw_parts_mut(dst_rgba, VS_EMU_RGBA_BYTES);
    with_engine(|eng| {
        // 1. When LAN-connected, pump live 30fps viewfinder JPEG into C99 camera backdrop
        //    and reconcile incoming camera telemetry without fighting local user drags!
        let mut got_vf_frame = false;
        let maybe_state = eng.link.as_ref().map(|sess| {
            let (_, st) = sess.state();
            let jpeg = sess.take_jpeg_if_newer(&mut eng.link_jpeg_seq);
            (st, jpeg)
        });
        if let Some((st, jpeg)) = maybe_state {
            if let Some(jbytes) = jpeg {
                let cam_ptr = hui_web_cam_fb_ptr();
                if !cam_ptr.is_null() {
                    let cam_slice = std::slice::from_raw_parts_mut(cam_ptr, VS_EMU_RGBA_BYTES);
                    if decode_jpeg_to_rgba_640x480(&jbytes, cam_slice) {
                        hui_web_set_live_cam(1);
                        hui_web_mark_cam_frame();
                        got_vf_frame = true;
                    }
                }
            }
            eng.reconcile_from_camera(&st);
            eng.link_last_state = Some(st);
        }

        // 2. ALWAYS render the native 60fps VoidSony C99 UI cleanly over the live viewfinder!
        let t = hui_web_tick();
        let r = hui_web_render();
        let ptr = hui_web_fb_ptr();
        if !ptr.is_null() {
            let src = std::slice::from_raw_parts(ptr, VS_EMU_RGBA_BYTES);
            dst.copy_from_slice(src);
        }
        t != 0 || r != 0 || got_vf_frame
    })
}

#[no_mangle]
pub unsafe extern "C" fn vs_get_snapshot(out: *mut VsSnapshot) {
    if out.is_null() {
        return;
    }
    let snap = with_engine(|eng| {
        let mut s = VsSnapshot::default();
        s.menu_open = hui_web_is_open() != 0;
        s.theme_idx = hui_web_get_theme();
        s.layout_idx = hui_web_get_layout();
        s.rtt_ms = eng.rtt_ms;
        s.pending_count = eng.pending.len() as u32 + u32::from(eng.pending_layout.is_some());
        s.ack_seq = eng.ack_seq;

        if let Some(ref sess) = eng.link {
            let (_, st) = sess.state();
            s.lan_active = true;
            s.lan_connected = sess.is_connected();
            s.recording = st.recording;
            s.playback = st.playback;
            s.ael = hui_web_is_ael() != 0;
            s.battery_pct = st.battery;
            s.shots = st.shots;
            s.focus_pos = st.focus_pos;
            write_cstr_buf(&mut s.model, &st.model);
            write_cstr_buf(&mut s.fw, &st.fw);
            write_cstr_buf(&mut s.mode, &st.mode);
            write_cstr_buf(&mut s.shutter, &st.shutter);
            write_cstr_buf(&mut s.aperture, &st.aperture);
            write_cstr_buf(&mut s.iso, &st.iso);
            write_cstr_buf(&mut s.ev, &st.ev);
            write_cstr_buf(&mut s.wb, &st.wb);
            write_cstr_buf(&mut s.af, &st.af);
            let status = if !s.lan_connected {
                format!("RECONNECTING · {}", sess.target().addr())
            } else if s.pending_count > 0 {
                format!("SYNCING ({}) · {}", s.pending_count, sess.target().addr())
            } else if s.rtt_ms >= 0 {
                format!("WS LIVE · {} ms · {}", s.rtt_ms, sess.target().addr())
            } else {
                format!("WS LIVE · {}", sess.target().addr())
            };
            write_cstr_buf(&mut s.status_line, &status);
            return s;
        }
        s.lan_active = false;
        s.lan_connected = false;
        s.recording = hui_web_is_recording() != 0;
        s.playback = hui_web_is_playback() != 0;
        s.ael = hui_web_is_ael() != 0;
        s.battery_pct = 84;
        s.shots = hui_web_shot_count();
        s.focus_pos = eng.local_focus_pos;
        let mode_str = match hui_web_shoot_mode() {
            0 => "M",
            1 => "A",
            2 => "S",
            3 => "P",
            _ => "M",
        };
        write_cstr_buf(&mut s.model, "VoidSony Simulator");
        write_cstr_buf(&mut s.fw, "4.00");
        write_cstr_buf(&mut s.mode, mode_str);
        write_cstr_buf(&mut s.shutter, "1/1000");
        write_cstr_buf(&mut s.aperture, "f/1.4");
        write_cstr_buf(&mut s.iso, "800");
        write_cstr_buf(&mut s.ev, "+0.0 EV");
        write_cstr_buf(&mut s.wb, "5600K");
        write_cstr_buf(&mut s.af, "AF-C");
        let log_ptr = hui_web_last_log_ptr();
        let log_s = if !log_ptr.is_null() {
            CStr::from_ptr(log_ptr).to_string_lossy().into_owned()
        } else {
            String::new()
        };
        if !log_s.is_empty() {
            write_cstr_buf(&mut s.status_line, &log_s);
        } else if let Some(ref ov) = eng.status_override {
            write_cstr_buf(&mut s.status_line, ov);
        } else {
            write_cstr_buf(&mut s.status_line, "Offline Simulator");
        }
        s
    });
    *out = snap;
}

#[no_mangle]
pub unsafe extern "C" fn vs_lan_connect(
    url: *const c_char,
    err_buf: *mut c_char,
    err_cap: usize,
) -> bool {
    let write_err = |msg: &str| {
        if !err_buf.is_null() && err_cap > 0 {
            let bytes = msg.as_bytes();
            let n = bytes.len().min(err_cap - 1);
            std::ptr::copy_nonoverlapping(bytes.as_ptr() as *const c_char, err_buf, n);
            *err_buf.add(n) = 0;
        }
    };
    if url.is_null() {
        write_err("empty URL");
        return false;
    }
    let Ok(url_str) = CStr::from_ptr(url).to_str() else {
        write_err("invalid UTF-8 URL");
        return false;
    };
    let target = match LinkTarget::parse(url_str, None) {
        Ok(t) => t,
        Err(e) => {
            write_err(&e);
            return false;
        }
    };
    let sess = match LiveLinkSession::connect(target.clone()) {
        Ok(s) => s,
        Err(e) => {
            write_err(&e);
            return false;
        }
    };
    with_engine(|eng| {
        let (_, st) = sess.state();
        eng.link_jpeg_seq = 0;
        eng.pending.clear();
        eng.pending_layout = None;
        eng.rtt_ms = -1;
        eng.status_override = Some(format!("Connected to {}", target.addr()));
        eng.link = Some(sess);
        // Immediately adopt camera's current state into our native C99 UI!
        eng.reconcile_from_camera(&st);
        if st.layout >= 0 {
            hui_web_set_layout(st.layout);
        }
        eng.link_last_state = Some(st);
    });
    true
}

#[no_mangle]
pub extern "C" fn vs_lan_disconnect() {
    with_engine(|eng| {
        eng.link = None;
        eng.link_last_state = None;
        eng.pending.clear();
        eng.pending_layout = None;
        eng.rtt_ms = -1;
        unsafe {
            hui_web_set_live_cam(0);
            hui_web_set_remote_status(0, 0, -1, 0, 0, 0);
        }
        eng.status_override = Some("Disconnected — Local Simulator".into());
    });
}

#[no_mangle]
pub extern "C" fn vs_send_event(hui_evt: i32) {
    with_engine(|eng| {
        // Always execute immediately on the local C99 VoidSony UI (0ms feedback!),
        // then flush any resulting setting changes over WebSocket!
        unsafe { hui_web_event(hui_evt) };
        eng.flush_outbound_changes();
    });
}

#[no_mangle]
pub extern "C" fn vs_touch(phase: i32, x: i32, y: i32) {
    let cx = x.clamp(0, VS_EMU_WIDTH as i32 - 1);
    let cy = y.clamp(0, VS_EMU_HEIGHT as i32 - 1);
    with_engine(|eng| {
        // 0ms local C99 touch response + optimistic WebSocket sync!
        unsafe { hui_web_touch(phase, cx, cy) };
        eng.flush_outbound_changes();
    });
}

#[no_mangle]
pub extern "C" fn vs_step_setting(setting_id: i32, delta: i32) {
    with_engine(|eng| {
        let evt = if delta >= 0 { 16 } else { 17 };
        unsafe { hui_web_event(evt) };
        eng.flush_outbound_changes();
        let _ = setting_id;
    });
}

#[no_mangle]
pub extern "C" fn vs_set_theme(idx: i32) {
    with_engine(|eng| {
        unsafe { hui_web_set_theme(idx) };
        if let Some(ref sess) = eng.link {
            sess.send_cmd_async(format!(r#"{{"op":"theme","arg0":{idx}}}"#));
            eng.pending.insert(
                SET_THEME,
                PendingWrite {
                    target: idx,
                    sent_at: Instant::now(),
                },
            );
            eng.push_remote_status(false);
        }
    });
}

#[no_mangle]
pub extern "C" fn vs_set_layout(idx: i32) {
    with_engine(|eng| {
        unsafe { hui_web_set_layout(idx) };
        if let Some(ref sess) = eng.link {
            sess.send_cmd_async(format!(r#"{{"op":"layout","arg0":{idx}}}"#));
            eng.pending_layout = Some(PendingWrite {
                target: idx,
                sent_at: Instant::now(),
            });
            eng.push_remote_status(false);
        }
    });
}

#[no_mangle]
pub extern "C" fn vs_shutter_half() {
    with_engine(|eng| {
        unsafe { hui_web_shutter_half() };
        if let Some(ref sess) = eng.link {
            sess.send_cmd_async(r#"{"op":"half_press"}"#.to_string());
        }
    });
}

#[no_mangle]
pub extern "C" fn vs_shutter_full() {
    with_engine(|eng| {
        unsafe { hui_web_shutter_full() };
        if let Some(ref sess) = eng.link {
            sess.send_cmd_async(r#"{"op":"capture"}"#.to_string());
        }
    });
}

#[no_mangle]
pub extern "C" fn vs_rec_toggle() {
    with_engine(|eng| {
        unsafe { hui_web_movie_rec() };
        if let Some(ref sess) = eng.link {
            sess.send_cmd_async(r#"{"op":"rec"}"#.to_string());
        }
    });
}

#[no_mangle]
pub extern "C" fn vs_af_on() {
    with_engine(|eng| {
        unsafe { hui_web_af_on() };
        if let Some(ref sess) = eng.link {
            sess.send_cmd_async(r#"{"op":"half_press"}"#.to_string());
        }
    });
}

#[no_mangle]
pub extern "C" fn vs_ael_toggle() {
    with_engine(|eng| {
        unsafe { hui_web_ael() };
        if let Some(ref sess) = eng.link {
            sess.send_cmd_async(r#"{"op":"event","arg0":12}"#.to_string());
        }
    });
}

#[no_mangle]
pub extern "C" fn vs_playback_toggle() {
    with_engine(|eng| {
        unsafe { hui_web_playback() };
        if let Some(ref sess) = eng.link {
            sess.send_cmd_async(r#"{"op":"playback"}"#.to_string());
        }
    });
}

#[no_mangle]
pub extern "C" fn vs_c_btn(c_num: i32) {
    with_engine(|eng| {
        unsafe { hui_web_c_btn(c_num) };
        eng.flush_outbound_changes();
    });
}

#[no_mangle]
pub extern "C" fn vs_focus_abs(pos: i32) {
    let clamped = pos.clamp(0, 65535);
    with_engine(|eng| {
        eng.local_focus_pos = clamped as u32;
        if let Some(ref sess) = eng.link {
            sess.send_cmd_async(format!(r#"{{"op":"focus_abs","arg0":{clamped}}}"#));
        }
    });
}

#[no_mangle]
pub extern "C" fn vs_focus_pull(action: i32) {
    with_engine(|eng| {
        if let Some(ref sess) = eng.link {
            sess.send_cmd_async(format!(r#"{{"op":"focus_pull","arg0":{action}}}"#));
        }
    });
}

#[no_mangle]
pub extern "C" fn vs_lan_list_media_json() -> *mut c_char {
    let target = with_engine(|eng| eng.link.as_ref().map(|s| s.target().clone()));
    let json = match target {
        Some(t) => match link::list_media(&t) {
            Ok(items) => {
                let mut out = String::from("[");
                for (i, it) in items.iter().enumerate() {
                    if i > 0 {
                        out.push(',');
                    }
                    let esc = it.name.replace('"', "");
                    out.push_str(&format!(r#"{{"name":"{}","size":{}}}"#, esc, it.size));
                }
                out.push(']');
                out
            }
            Err(_) => "[]".to_string(),
        },
        None => "[]".to_string(),
    };
    CString::new(json)
        .map(CString::into_raw)
        .unwrap_or(std::ptr::null_mut())
}

#[no_mangle]
pub unsafe extern "C" fn vs_lan_download_media(
    filename: *const c_char,
    out_len: *mut usize,
) -> *mut u8 {
    if !out_len.is_null() {
        *out_len = 0;
    }
    if filename.is_null() || out_len.is_null() {
        return std::ptr::null_mut();
    }
    let Ok(name) = CStr::from_ptr(filename).to_str() else {
        return std::ptr::null_mut();
    };
    let target = with_engine(|eng| eng.link.as_ref().map(|s| s.target().clone()));
    let Some(t) = target else {
        return std::ptr::null_mut();
    };
    match link::download_media(&t, name) {
        Ok(mut bytes) => {
            bytes.shrink_to_fit();
            let len = bytes.len();
            let ptr = bytes.as_mut_ptr();
            std::mem::forget(bytes);
            *out_len = len;
            ptr
        }
        Err(_) => std::ptr::null_mut(),
    }
}

#[no_mangle]
pub unsafe extern "C" fn vs_free_str(p: *mut c_char) {
    if !p.is_null() {
        drop(CString::from_raw(p));
    }
}

#[no_mangle]
pub unsafe extern "C" fn vs_free_bytes(p: *mut u8, len: usize) {
    if !p.is_null() && len > 0 {
        drop(Vec::from_raw_parts(p, len, len));
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    static TEST_LOCK: Mutex<()> = Mutex::new(());

    #[test]
    fn ios_bridge_renders_c99_frame_and_snapshot() {
        let _g = TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        vs_reset();
        vs_init();
        let mut rgba = vec![0u8; VS_EMU_RGBA_BYTES];
        let _ = unsafe { vs_tick_and_copy_rgba(rgba.as_mut_ptr(), rgba.len()) };
        assert!(rgba.iter().any(|&b| b != 0), "framebuffer should be non-black");
        let mut snap = VsSnapshot::default();
        unsafe { vs_get_snapshot(&mut snap) };
        assert!(!snap.lan_active);
        assert_eq!(snap.battery_pct, 84);
        vs_set_layout(2);
        vs_set_theme(1);
        unsafe { vs_get_snapshot(&mut snap) };
        assert_eq!(snap.layout_idx, 2);
        assert_eq!(snap.theme_idx, 1);
    }

    #[test]
    fn optimistic_pending_holds_value_until_camera_acks() {
        let _g = TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let mut eng = IosEngine::new();
        eng.ensure_init();
        // Simulate local optimistic write to shutter_idx = 50
        unsafe { hui_web_sync_remote_setting(SET_SHUTTER, 50) };
        eng.pending.insert(
            SET_SHUTTER,
            PendingWrite {
                target: 50,
                sent_at: Instant::now(),
            },
        );
        // Stale in-flight camera frame says shutter_idx = 45 -> must NOT rubber-band!
        let mut stale = LinkState::default();
        stale.shutter_idx = 45;
        eng.reconcile_from_camera(&stale);
        assert!(eng.pending.contains_key(&SET_SHUTTER));

        // Camera ACK arrives with shutter_idx = 50 -> clears pending & records RTT!
        stale.shutter_idx = 50;
        eng.reconcile_from_camera(&stale);
        assert!(!eng.pending.contains_key(&SET_SHUTTER));
        assert!(eng.rtt_ms >= 0);
        assert_eq!(eng.ack_seq, 1);
    }
}
