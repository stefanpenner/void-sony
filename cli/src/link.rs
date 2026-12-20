use crate::crypto::sha256_hex;
use crate::vlk::{
    self, VlkClient, VlkTelemetry, VLK_OP_SET_ABSOLUTE, VLK_OP_STEP_RELATIVE, VLK_TGT_AF_AREA,
    VLK_TGT_APERTURE, VLK_TGT_CREATIVE_LOOK, VLK_TGT_EV, VLK_TGT_FOCUS_ABS, VLK_TGT_ISO,
    VLK_TGT_SHUTTER, VLK_TGT_WB_KELVIN, VLK_TGT_WB_MODE, VLK_VALID_APERTURE, VLK_VALID_BATTERY,
    VLK_VALID_FOCUS_POS, VLK_VALID_MODE, VLK_VALID_SHUTTER, VLK_VALID_WB_KELVIN,
};
use std::fs;
use std::io::{Read, Write};
use std::net::{TcpStream, ToSocketAddrs};
use std::path::{Path, PathBuf};
use std::process::Command;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::mpsc::{self, Receiver, Sender};
use std::sync::{Arc, Mutex};
use std::thread::{self, JoinHandle};
use std::time::{Duration, SystemTime};

const IO_TIMEOUT: Duration = Duration::from_secs(3);

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct LinkTarget {
    pub host: String,
    pub port: u16,
    pub token: String,
    pub is_vlk: bool,
}

impl LinkTarget {
    /// Parses `vlk://192.168.1.42:4242#<32-hex>` (camera binary TCB),
    /// `http://192.168.1.42:4242/#t=deadbeef`, `192.168.1.42:4242?t=deadbeef`,
    /// or `192.168.1.42:4242` with an optional separate token.
    pub fn parse(input: &str, token_override: Option<&str>) -> Result<Self, String> {
        let mut s = input.trim();
        let mut is_vlk = false;
        if let Some(rest) = s.strip_prefix("vlk://") {
            s = rest;
            is_vlk = true;
        } else if let Some(rest) = s.strip_prefix("http://") {
            s = rest;
        } else if let Some(rest) = s.strip_prefix("https://") {
            s = rest;
        }
        let mut parsed_tok = String::new();
        if let Some(idx) = s.find("#t=") {
            parsed_tok = s[idx + 3..].split('&').next().unwrap_or("").to_string();
            s = &s[..idx];
        } else if let Some(idx) = s.find("?t=") {
            parsed_tok = s[idx + 3..].split('&').next().unwrap_or("").to_string();
            s = &s[..idx];
        } else if is_vlk {
            if let Some(idx) = s.find('#') {
                parsed_tok = s[idx + 1..].trim().to_string();
                s = &s[..idx];
            }
        }
        let host_port = s.split('/').next().unwrap_or("").trim();
        if host_port.is_empty() {
            return Err("empty camera host/URL".into());
        }
        let (host, port) = if let Some((h, p)) = host_port.rsplit_once(':') {
            let port_num: u16 = p
                .parse()
                .map_err(|_| format!("invalid port '{p}' in '{input}'"))?;
            (h.to_string(), port_num)
        } else {
            (host_port.to_string(), 4242)
        };
        let token = token_override
            .filter(|t| !t.is_empty())
            .map(str::to_string)
            .unwrap_or(parsed_tok);
        if token.is_empty() {
            return Err(
                "missing session token (pass URL with #t=<token>, vlk://host:port#<32-hex>, or --token <token>)"
                    .into(),
            );
        }
        if is_vlk {
            vlk::decode_hex_token(&token)?;
        }
        Ok(Self {
            host,
            port,
            token,
            is_vlk,
        })
    }

    pub fn addr(&self) -> String {
        format!("{}:{}", self.host, self.port)
    }

    pub fn display_url(&self) -> String {
        if self.is_vlk {
            format!("vlk://{}:{}#{}", self.host, self.port, self.token)
        } else {
            format!("http://{}:{}/#t={}", self.host, self.port, self.token)
        }
    }
}

#[derive(Clone, Debug, Default)]
pub struct LinkState {
    pub model: String,
    pub code: String,
    pub fw: String,
    pub mode: String,
    pub open: bool,
    pub recording: bool,
    pub playback: bool,
    pub battery: i32,
    pub shots: u32,
    pub focus_pos: u32,
    pub shutter: String,
    pub aperture: String,
    pub iso: String,
    pub ev: String,
    pub wb: String,
    pub af: String,
    pub shutter_idx: i32,
    pub aperture_idx: i32,
    pub iso_idx: i32,
    pub ev_idx: i32,
    pub wb_kelvin_idx: i32,
    pub af_mode_idx: i32,
    pub layout: i32,
    pub layout_name: String,
    pub theme: i32,
    pub theme_name: String,
    pub liveview: bool,
    pub dev_reload: bool,
    pub ui_sha: String,
}

#[derive(Clone, Debug)]
pub struct MediaItem {
    pub name: String,
    pub size: u64,
}

fn json_str(json: &str, key: &str) -> String {
    let pat = format!("\"{key}\"");
    let Some(pos) = json.find(&pat) else {
        return String::new();
    };
    let rest = &json[pos + pat.len()..];
    let Some(colon) = rest.find(':') else {
        return String::new();
    };
    let after = rest[colon + 1..].trim_start();
    let Some(inner) = after.strip_prefix('"') else {
        return String::new();
    };
    let Some(end) = inner.find('"') else {
        return String::new();
    };
    inner[..end].to_string()
}

fn json_i64(json: &str, key: &str) -> i64 {
    let pat = format!("\"{key}\"");
    let Some(pos) = json.find(&pat) else {
        return 0;
    };
    let rest = &json[pos + pat.len()..];
    let Some(colon) = rest.find(':') else {
        return 0;
    };
    let after = rest[colon + 1..].trim_start();
    let end = after
        .find(|c: char| !c.is_ascii_digit() && c != '-')
        .unwrap_or(after.len());
    after[..end].parse::<i64>().unwrap_or(0)
}

fn json_bool(json: &str, key: &str) -> bool {
    let pat = format!("\"{key}\"");
    let Some(pos) = json.find(&pat) else {
        return false;
    };
    let rest = &json[pos + pat.len()..];
    let Some(colon) = rest.find(':') else {
        return false;
    };
    rest[colon + 1..].trim_start().starts_with("true")
}

impl LinkState {
    pub fn from_vlk(t: &VlkTelemetry) -> Self {
        let tag_bytes = t.body_tag.to_le_bytes();
        let code = String::from_utf8_lossy(&tag_bytes).trim_end_matches('\0').to_string();
        let fw = format!("{}.{:02}", t.fw_ver / 100, t.fw_ver % 100);
        let mode = if (t.valid_mask & VLK_VALID_MODE) != 0 {
            match t.mode {
                0 => "M".to_string(),
                1 => "MOVIE".to_string(),
                2 => "PLAY".to_string(),
                _ => String::new(),
            }
        } else {
            String::new()
        };
        Self {
            model: format!("Sony {code} (VLK1)"),
            code,
            fw,
            mode,
            open: false,
            recording: false,
            playback: (t.valid_mask & VLK_VALID_MODE) != 0 && t.mode == 2,
            battery: if (t.valid_mask & VLK_VALID_BATTERY) != 0 {
                t.battery as i32
            } else {
                -1
            },
            shots: 0,
            focus_pos: if (t.valid_mask & VLK_VALID_FOCUS_POS) != 0 {
                t.focus_pos as u32
            } else {
                0
            },
            shutter: String::new(),
            aperture: String::new(),
            iso: String::new(),
            ev: String::new(),
            wb: if (t.valid_mask & VLK_VALID_WB_KELVIN) != 0 && t.wb_kelvin_idx >= 0 {
                format!("{}K", 2500 + (t.wb_kelvin_idx as i32) * 100)
            } else {
                String::new()
            },
            af: String::new(),
            shutter_idx: if (t.valid_mask & VLK_VALID_SHUTTER) != 0 {
                t.shutter_idx as i32
            } else {
                -1
            },
            aperture_idx: if (t.valid_mask & VLK_VALID_APERTURE) != 0 {
                t.aperture_idx as i32
            } else {
                -1
            },
            iso_idx: -1,
            ev_idx: -1,
            wb_kelvin_idx: if (t.valid_mask & VLK_VALID_WB_KELVIN) != 0 {
                t.wb_kelvin_idx as i32
            } else {
                -1
            },
            af_mode_idx: -1,
            layout: -1,
            layout_name: String::new(),
            theme: -1,
            theme_name: String::new(),
            liveview: false,
            dev_reload: false,
            ui_sha: String::new(),
        }
    }

    pub fn from_json(j: &str) -> Self {
        Self {
            model: json_str(j, "model"),
            code: json_str(j, "code"),
            fw: json_str(j, "fw"),
            mode: json_str(j, "mode"),
            open: json_bool(j, "open"),
            recording: json_bool(j, "recording"),
            playback: json_bool(j, "playback"),
            battery: json_i64(j, "battery") as i32,
            shots: json_i64(j, "shots") as u32,
            focus_pos: json_i64(j, "focus_pos") as u32,
            shutter: json_str(j, "shutter"),
            aperture: json_str(j, "aperture"),
            iso: json_str(j, "iso"),
            ev: json_str(j, "ev"),
            wb: json_str(j, "wb"),
            af: json_str(j, "af"),
            shutter_idx: json_i64(j, "shutter_idx") as i32,
            aperture_idx: json_i64(j, "aperture_idx") as i32,
            iso_idx: json_i64(j, "iso_idx") as i32,
            ev_idx: json_i64(j, "ev_idx") as i32,
            wb_kelvin_idx: json_i64(j, "wb_kelvin_idx") as i32,
            af_mode_idx: json_i64(j, "af_mode_idx") as i32,
            layout: json_i64(j, "layout") as i32,
            layout_name: json_str(j, "layout_name"),
            theme: json_i64(j, "theme") as i32,
            theme_name: json_str(j, "theme_name"),
            liveview: json_bool(j, "liveview"),
            dev_reload: json_bool(j, "dev_reload"),
            ui_sha: json_str(j, "ui_sha"),
        }
    }
}

fn connect_tcp(target: &LinkTarget) -> Result<TcpStream, String> {
    let addrs: Vec<_> = target
        .addr()
        .to_socket_addrs()
        .map_err(|e| format!("resolve {}: {e}", target.addr()))?
        .collect();
    let addr = addrs
        .first()
        .ok_or_else(|| format!("no address for {}", target.addr()))?;
    let stream = TcpStream::connect_timeout(addr, IO_TIMEOUT)
        .map_err(|e| format!("connect {}: {e}", target.addr()))?;
    let _ = stream.set_read_timeout(Some(IO_TIMEOUT));
    let _ = stream.set_write_timeout(Some(IO_TIMEOUT));
    let _ = stream.set_nodelay(true);
    Ok(stream)
}

fn http_request(
    target: &LinkTarget,
    method: &str,
    path: &str,
    extra_headers: &[(&str, &str)],
    body: Option<&[u8]>,
) -> Result<(u16, Vec<u8>), String> {
    let mut stream = connect_tcp(target)?;
    let mut req = format!(
        "{method} {path} HTTP/1.1\r\nHost: {}\r\nX-Void-Token: {}\r\nConnection: close\r\n",
        target.addr(),
        target.token
    );
    for (k, v) in extra_headers {
        req.push_str(&format!("{k}: {v}\r\n"));
    }
    if let Some(b) = body {
        req.push_str(&format!("Content-Length: {}\r\n", b.len()));
    }
    req.push_str("\r\n");
    stream
        .write_all(req.as_bytes())
        .map_err(|e| format!("write headers: {e}"))?;
    if let Some(b) = body {
        stream
            .write_all(b)
            .map_err(|e| format!("write body: {e}"))?;
    }
    let mut raw = Vec::new();
    stream
        .read_to_end(&mut raw)
        .map_err(|e| format!("read response: {e}"))?;
    let split = raw
        .windows(4)
        .position(|w| w == b"\r\n\r\n")
        .ok_or("malformed HTTP response")?;
    let hdr = String::from_utf8_lossy(&raw[..split]);
    let status: u16 = hdr
        .lines()
        .next()
        .and_then(|l| l.split_whitespace().nth(1))
        .and_then(|s| s.parse().ok())
        .ok_or("missing HTTP status code")?;
    Ok((status, raw[split + 4..].to_vec()))
}

pub fn fetch_state(target: &LinkTarget) -> Result<LinkState, String> {
    let (status, body) = http_request(target, "GET", "/api/state", &[], None)?;
    if status != 200 {
        return Err(format!("HTTP {status}: {}", String::from_utf8_lossy(&body)));
    }
    Ok(LinkState::from_json(&String::from_utf8_lossy(&body)))
}

pub fn send_cmd_json(target: &LinkTarget, json: &str) -> Result<(), String> {
    let (status, body) = http_request(
        target,
        "POST",
        "/api/cmd",
        &[("Content-Type", "application/json")],
        Some(json.as_bytes()),
    )?;
    if status != 200 {
        return Err(format!("HTTP {status}: {}", String::from_utf8_lossy(&body)));
    }
    Ok(())
}

pub fn list_media(target: &LinkTarget) -> Result<Vec<MediaItem>, String> {
    let (status, body) = http_request(target, "GET", "/api/media", &[], None)?;
    if status != 200 {
        return Err(format!("HTTP {status}"));
    }
    let text = String::from_utf8_lossy(&body);
    let mut out = Vec::new();
    let mut rest = text.as_ref();
    while let Some(o0) = rest.find('{') {
        let Some(o1) = rest[o0..].find('}') else {
            break;
        };
        let blk = &rest[o0..=o0 + o1];
        let name = json_str(blk, "name");
        if !name.is_empty() {
            out.push(MediaItem {
                name,
                size: json_i64(blk, "size").max(0) as u64,
            });
        }
        rest = &rest[o0 + o1 + 1..];
    }
    Ok(out)
}

pub fn download_media(target: &LinkTarget, filename: &str) -> Result<Vec<u8>, String> {
    let path = format!("/api/media/{filename}");
    let (status, body) = http_request(target, "GET", &path, &[], None)?;
    if status != 200 {
        return Err(format!("HTTP {status} downloading {filename}"));
    }
    Ok(body)
}

pub fn push_dev_reload(target: &LinkTarget, so_bytes: &[u8]) -> Result<String, String> {
    let sha = sha256_hex(so_bytes);
    let (status, body) = http_request(
        target,
        "POST",
        "/api/dev/reload",
        &[
            ("Content-Type", "application/octet-stream"),
            ("X-Void-Sha256", &sha),
        ],
        Some(so_bytes),
    )?;
    if status != 200 {
        return Err(format!(
            "reload rejected (HTTP {status}): {}",
            String::from_utf8_lossy(&body)
        ));
    }
    Ok(sha)
}

fn ws_write_masked(stream: &mut TcpStream, opcode: u8, payload: &[u8]) -> Result<(), String> {
    let mut hdr = Vec::with_capacity(14 + payload.len());
    hdr.push(0x80 | (opcode & 0x0F));
    let len = payload.len();
    if len < 126 {
        hdr.push(0x80 | (len as u8));
    } else if len <= 0xFFFF {
        hdr.push(0x80 | 126);
        hdr.extend_from_slice(&(len as u16).to_be_bytes());
    } else {
        hdr.push(0x80 | 127);
        hdr.extend_from_slice(&(len as u64).to_be_bytes());
    }
    let mask = [0x37u8, 0xFA, 0x21, 0x3D];
    hdr.extend_from_slice(&mask);
    for (i, &b) in payload.iter().enumerate() {
        hdr.push(b ^ mask[i & 3]);
    }
    stream
        .write_all(&hdr)
        .map_err(|e| format!("ws write failed: {e}"))
}

enum WsFrame {
    Text(String),
    Binary(Vec<u8>),
    Ping(Vec<u8>),
    Close,
    WouldBlock,
}

fn ws_read_frame(stream: &mut TcpStream) -> Result<WsFrame, String> {
    let mut b0 = [0u8; 1];
    match stream.read(&mut b0) {
        Ok(0) => return Ok(WsFrame::Close),
        Ok(_) => {}
        Err(e)
            if e.kind() == std::io::ErrorKind::WouldBlock
                || e.kind() == std::io::ErrorKind::TimedOut =>
        {
            return Ok(WsFrame::WouldBlock);
        }
        Err(e) => return Err(format!("ws read hdr0: {e}")),
    }
    // Once byte 0 arrives, switch to full IO_TIMEOUT so the rest of the frame completes cleanly
    let _ = stream.set_read_timeout(Some(IO_TIMEOUT));
    let mut b1 = [0u8; 1];
    stream
        .read_exact(&mut b1)
        .map_err(|e| format!("ws read hdr1: {e}"))?;
    let op = b0[0] & 0x0F;
    let masked = (b1[0] & 0x80) != 0;
    let mut plen = (b1[0] & 0x7F) as usize;
    if plen == 126 {
        let mut ex = [0u8; 2];
        stream
            .read_exact(&mut ex)
            .map_err(|e| format!("ws read len16: {e}"))?;
        plen = u16::from_be_bytes(ex) as usize;
    } else if plen == 127 {
        let mut ex = [0u8; 8];
        stream
            .read_exact(&mut ex)
            .map_err(|e| format!("ws read len64: {e}"))?;
        plen = u64::from_be_bytes(ex) as usize;
    }
    if plen > 512 * 1024 {
        return Err(format!("ws frame too large: {plen}"));
    }
    let mut mask = [0u8; 4];
    if masked {
        stream
            .read_exact(&mut mask)
            .map_err(|e| format!("ws read mask: {e}"))?;
    }
    let mut buf = vec![0u8; plen];
    if plen > 0 {
        stream
            .read_exact(&mut buf)
            .map_err(|e| format!("ws read body: {e}"))?;
        if masked {
            for (i, b) in buf.iter_mut().enumerate() {
                *b ^= mask[i & 3];
            }
        }
    }
    match op {
        0x1 => Ok(WsFrame::Text(String::from_utf8_lossy(&buf).into_owned())),
        0x2 => Ok(WsFrame::Binary(buf)),
        0x8 => Ok(WsFrame::Close),
        0x9 => Ok(WsFrame::Ping(buf)),
        _ => Ok(WsFrame::WouldBlock),
    }
}

fn ws_handshake(target: &LinkTarget) -> Result<TcpStream, String> {
    let mut s = connect_tcp(target)?;
    let _ = s.set_nodelay(true);
    let req = format!(
        "GET /api/ws?t={} HTTP/1.1\r\n\
         Host: {}\r\n\
         Upgrade: websocket\r\n\
         Connection: Upgrade\r\n\
         Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\
         Sec-WebSocket-Version: 13\r\n\r\n",
        target.token,
        target.addr()
    );
    s.write_all(req.as_bytes())
        .map_err(|e| format!("ws handshake write: {e}"))?;
    // Read HTTP 101 response byte-by-byte up to \r\n\r\n so we never over-read into frame 0
    let mut hdr = Vec::with_capacity(256);
    let mut b = [0u8; 1];
    while hdr.len() < 2048 {
        let n = s
            .read(&mut b)
            .map_err(|e| format!("ws handshake read: {e}"))?;
        if n == 0 {
            return Err("ws handshake closed before headers completed".to_string());
        }
        hdr.push(b[0]);
        if hdr.ends_with(b"\r\n\r\n") {
            break;
        }
    }
    let hdr_str = String::from_utf8_lossy(&hdr);
    let first_line = hdr_str.lines().next().unwrap_or("");
    if !first_line.contains("101") {
        return Err(format!("ws upgrade rejected: {}", first_line.trim()));
    }
    if !hdr_str.contains("s3pPLMBiTxaQ9kYGzzhZRbK+xOo=") {
        return Err("ws handshake invalid Sec-WebSocket-Accept".to_string());
    }
    Ok(s)
}

/// Live single-socket RFC 6455 WebSocket session for desktop apps:
/// multiplexes 60 Hz commands, live JSON telemetry, and backpressured binary JPEG frames
/// over ONE persistent TCP connection on /api/ws.
pub struct LiveLinkSession {
    target: LinkTarget,
    stop: Arc<AtomicBool>,
    connected: Arc<AtomicBool>,
    state: Arc<Mutex<LinkState>>,
    state_seq: Arc<Mutex<u64>>,
    latest_jpeg: Arc<Mutex<Option<(u64, Vec<u8>)>>>,
    cmd_tx: Sender<String>,
    ws_thread: Option<JoinHandle<()>>,
}

fn translate_json_cmd_to_vlk(json: &str, last_tel: &VlkTelemetry) -> Option<(u16, i32, i32)> {
    let op = json_str(json, "op");
    let a0 = json_i64(json, "arg0") as i32;
    let a1 = json_i64(json, "arg1") as i32;
    match op.as_str() {
        "step" => {
            let tgt = match a0 {
                0 => VLK_TGT_SHUTTER,
                1 => VLK_TGT_APERTURE,
                2 => VLK_TGT_ISO,
                3 => VLK_TGT_EV,
                4 => VLK_TGT_WB_MODE,
                6 => VLK_TGT_AF_AREA,
                14 => VLK_TGT_CREATIVE_LOOK,
                _ => return None,
            };
            let delta = a1.clamp(-12, 12);
            if delta == 0 {
                return None;
            }
            Some((VLK_OP_STEP_RELATIVE, tgt, delta))
        }
        "focus_abs" => Some((VLK_OP_SET_ABSOLUTE, VLK_TGT_FOCUS_ABS, a0.clamp(0, 65535))),
        "set" => match a0 {
            29 => Some((VLK_OP_SET_ABSOLUTE, VLK_TGT_WB_KELVIN, a1.clamp(0, 74))),
            0 if (last_tel.valid_mask & VLK_VALID_SHUTTER) != 0 => {
                let d = (a1 - last_tel.shutter_idx as i32).clamp(-12, 12);
                (d != 0).then_some((VLK_OP_STEP_RELATIVE, VLK_TGT_SHUTTER, d))
            }
            1 if (last_tel.valid_mask & VLK_VALID_APERTURE) != 0 => {
                let d = (a1 - last_tel.aperture_idx as i32).clamp(-12, 12);
                (d != 0).then_some((VLK_OP_STEP_RELATIVE, VLK_TGT_APERTURE, d))
            }
            _ => None,
        },
        _ => None,
    }
}

impl LiveLinkSession {
    pub fn connect(target: LinkTarget) -> Result<Self, String> {
        if target.is_vlk {
            return Self::connect_vlk(target);
        }
        let initial = fetch_state(&target)?;
        let stop = Arc::new(AtomicBool::new(false));
        let connected = Arc::new(AtomicBool::new(true));
        let state = Arc::new(Mutex::new(initial));
        let state_seq = Arc::new(Mutex::new(1u64));
        let latest_jpeg: Arc<Mutex<Option<(u64, Vec<u8>)>>> = Arc::new(Mutex::new(None));
        let (cmd_tx, cmd_rx): (Sender<String>, Receiver<String>) = mpsc::channel();

        let ws_thread = {
            let t = target.clone();
            let stop = Arc::clone(&stop);
            let connected = Arc::clone(&connected);
            let state = Arc::clone(&state);
            let seq = Arc::clone(&state_seq);
            let latest_jpeg = Arc::clone(&latest_jpeg);
            thread::spawn(move || {
                let mut frame_seq = 0u64;
                while !stop.load(Ordering::Relaxed) {
                    match ws_handshake(&t) {
                        Ok(mut s) => {
                            connected.store(true, Ordering::Relaxed);
                            let _ = ws_write_masked(&mut s, 0x1, br#"{"op":"ack"}"#);
                            while !stop.load(Ordering::Relaxed) {
                                // Drain outbound commands immediately (~1-2ms latency, zero reconnects)
                                let mut send_err = false;
                                while let Ok(cmd_json) = cmd_rx.try_recv() {
                                    if ws_write_masked(&mut s, 0x1, cmd_json.as_bytes()).is_err() {
                                        send_err = true;
                                        break;
                                    }
                                }
                                if send_err {
                                    break;
                                }
                                let _ = s.set_read_timeout(Some(Duration::from_millis(4)));
                                match ws_read_frame(&mut s) {
                                    Ok(WsFrame::Text(txt)) => {
                                        let parsed = LinkState::from_json(txt.trim());
                                        if let Ok(mut g) = state.lock() {
                                            *g = parsed;
                                        }
                                        if let Ok(mut q) = seq.lock() {
                                            *q = q.wrapping_add(1);
                                        }
                                    }
                                    Ok(WsFrame::Binary(jpeg)) => {
                                        frame_seq = frame_seq.wrapping_add(1);
                                        if let Ok(mut g) = latest_jpeg.lock() {
                                            *g = Some((frame_seq, jpeg));
                                        }
                                        if ws_write_masked(&mut s, 0x1, br#"{"op":"ack"}"#).is_err()
                                        {
                                            break;
                                        }
                                    }
                                    Ok(WsFrame::Ping(p)) => {
                                        if ws_write_masked(&mut s, 0xA, &p).is_err() {
                                            break;
                                        }
                                    }
                                    Ok(WsFrame::Close) => break,
                                    Ok(WsFrame::WouldBlock) => {}
                                    Err(_) => break,
                                }
                            }
                            let _ = ws_write_masked(&mut s, 0x8, &[]);
                        }
                        Err(_) => {}
                    }
                    connected.store(false, Ordering::Relaxed);
                    for _ in 0..18 {
                        if stop.load(Ordering::Relaxed) {
                            break;
                        }
                        thread::sleep(Duration::from_millis(25));
                    }
                }
            })
        };

        Ok(Self {
            target,
            stop,
            connected,
            state,
            state_seq,
            latest_jpeg,
            cmd_tx,
            ws_thread: Some(ws_thread),
        })
    }

    fn connect_vlk(target: LinkTarget) -> Result<Self, String> {
        let tok = vlk::decode_hex_token(&target.token)?;
        let (first_cli, first_frame) = VlkClient::connect(&target.host, target.port, &tok)?;
        let stop = Arc::new(AtomicBool::new(false));
        let connected = Arc::new(AtomicBool::new(true));
        let state = Arc::new(Mutex::new(LinkState::from_vlk(&first_frame.telemetry)));
        let state_seq = Arc::new(Mutex::new(1u64));
        let latest_jpeg: Arc<Mutex<Option<(u64, Vec<u8>)>>> = Arc::new(Mutex::new(None));
        let (cmd_tx, cmd_rx): (Sender<String>, Receiver<String>) = mpsc::channel();

        let ws_thread = {
            let t = target.clone();
            let stop = Arc::clone(&stop);
            let connected = Arc::clone(&connected);
            let state = Arc::clone(&state);
            let seq = Arc::clone(&state_seq);
            thread::spawn(move || {
                let mut client_opt = Some((first_cli, first_frame.telemetry));
                while !stop.load(Ordering::Relaxed) {
                    if client_opt.is_none() {
                        // Invariant W11: discard stale commands across connection generations!
                        while cmd_rx.try_recv().is_ok() {}
                        match VlkClient::connect(&t.host, t.port, &tok) {
                            Ok((cli, fr)) => {
                                if let Ok(mut g) = state.lock() {
                                    *g = LinkState::from_vlk(&fr.telemetry);
                                }
                                if let Ok(mut q) = seq.lock() {
                                    *q = q.wrapping_add(1);
                                }
                                connected.store(true, Ordering::Relaxed);
                                client_opt = Some((cli, fr.telemetry));
                            }
                            Err(_) => {
                                connected.store(false, Ordering::Relaxed);
                                for _ in 0..16 {
                                    if stop.load(Ordering::Relaxed) {
                                        break;
                                    }
                                    thread::sleep(Duration::from_millis(25));
                                }
                                continue;
                            }
                        }
                    }

                    let (mut cli, mut last_tel) = client_opt.take().unwrap();
                    let mut ticks = 0u32;
                    let mut alive = true;
                    while !stop.load(Ordering::Relaxed) && alive {
                        match cmd_rx.recv_timeout(Duration::from_millis(50)) {
                            Ok(cmd_json) => {
                                if let Some((op, a0, a1)) =
                                    translate_json_cmd_to_vlk(&cmd_json, &last_tel)
                                {
                                    match cli.send_cmd(op, a0, a1) {
                                        Ok(fr) => {
                                            last_tel = fr.telemetry;
                                            if let Ok(mut g) = state.lock() {
                                                *g = LinkState::from_vlk(&last_tel);
                                            }
                                            if let Ok(mut q) = seq.lock() {
                                                *q = q.wrapping_add(1);
                                            }
                                        }
                                        Err(_) => alive = false,
                                    }
                                }
                            }
                            Err(mpsc::RecvTimeoutError::Timeout) => {
                                ticks = ticks.wrapping_add(1);
                                if ticks % 5 == 0 {
                                    match cli.ping() {
                                        Ok(fr) => {
                                            last_tel = fr.telemetry;
                                            if let Ok(mut g) = state.lock() {
                                                *g = LinkState::from_vlk(&last_tel);
                                            }
                                            if let Ok(mut q) = seq.lock() {
                                                *q = q.wrapping_add(1);
                                            }
                                        }
                                        Err(_) => alive = false,
                                    }
                                }
                            }
                            Err(mpsc::RecvTimeoutError::Disconnected) => break,
                        }
                    }
                    connected.store(false, Ordering::Relaxed);
                }
            })
        };

        Ok(Self {
            target,
            stop,
            connected,
            state,
            state_seq,
            latest_jpeg,
            cmd_tx,
            ws_thread: Some(ws_thread),
        })
    }

    pub fn target(&self) -> &LinkTarget {
        &self.target
    }

    pub fn is_connected(&self) -> bool {
        self.connected.load(Ordering::Relaxed)
    }

    pub fn state(&self) -> (u64, LinkState) {
        let q = self.state_seq.lock().map(|g| *g).unwrap_or(0);
        let s = self.state.lock().map(|g| g.clone()).unwrap_or_default();
        (q, s)
    }

    pub fn take_jpeg_if_newer(&self, last_seq: &mut u64) -> Option<Vec<u8>> {
        let guard = self.latest_jpeg.lock().ok()?;
        let (seq, ref bytes) = guard.as_ref()?;
        if *seq != *last_seq {
            *last_seq = *seq;
            Some(bytes.clone())
        } else {
            None
        }
    }

    pub fn send_cmd_async(&self, json: String) {
        let _ = self.cmd_tx.send(json);
    }

    pub fn list_media(&self) -> Result<Vec<MediaItem>, String> {
        list_media(&self.target)
    }

    pub fn download_media(&self, name: &str) -> Result<Vec<u8>, String> {
        download_media(&self.target, name)
    }
}

impl Drop for LiveLinkSession {
    fn drop(&mut self) {
        self.stop.store(true, Ordering::Relaxed);
        if let Some(h) = self.ws_thread.take() {
            let _ = h.join();
        }
    }
}

fn core_dir_mtime(core_dir: &Path) -> SystemTime {
    let mut latest = SystemTime::UNIX_EPOCH;
    if let Ok(rd) = fs::read_dir(core_dir) {
        for ent in rd.flatten() {
            let p = ent.path();
            if matches!(p.extension().and_then(|s| s.to_str()), Some("c" | "h")) {
                if let Ok(m) = p.metadata().and_then(|md| md.modified()) {
                    if m > latest {
                        latest = m;
                    }
                }
            }
        }
    }
    latest
}

fn build_reloadable_ui(repo_root: &Path, native: bool) -> Result<Vec<u8>, String> {
    let core = repo_root.join("x2d_menu/core");
    let out_so = std::env::temp_dir().join(if native {
        "voidsony_dev_ui_native.so"
    } else {
        "voidsony_dev_ui_aarch64.so"
    });
    let sources = [
        core.join("hui_gfx.c"),
        core.join("hui_icons.c"),
        core.join("hui_state.c"),
        core.join("hui_render.c"),
        core.join("hui_input.c"),
    ];
    let mut cmd = if native {
        let mut c = Command::new("clang");
        c.args(["-std=c99", "-O2", "-shared", "-fPIC"]);
        c
    } else {
        let zig = PathBuf::from("/Users/stef/.local/bin/zig");
        let bin = if zig.is_file() {
            zig.to_string_lossy().into_owned()
        } else {
            "zig".to_string()
        };
        let mut c = Command::new(bin);
        c.args([
            "cc",
            "-target",
            "aarch64-linux-gnu.2.25",
            "-std=c99",
            "-Os",
            "-shared",
            "-fPIC",
        ]);
        c
    };
    cmd.arg("-I").arg(&core);
    for s in &sources {
        cmd.arg(s);
    }
    cmd.arg("-o").arg(&out_so);
    let out = cmd
        .output()
        .map_err(|e| format!("failed to launch compiler: {e}"))?;
    if !out.status.success() {
        return Err(format!(
            "compile failed:\n{}",
            String::from_utf8_lossy(&out.stderr)
        ));
    }
    fs::read(&out_so).map_err(|e| format!("read compiled UI module: {e}"))
}

/// Watches `x2d_menu/core/` and hot-reloads the compiled UI `.so` to a VoidSony Link target.
pub fn run_watch_loop(target: &LinkTarget, repo_root: &Path, native: bool) -> Result<(), String> {
    let core = repo_root.join("x2d_menu/core");
    if !core.is_dir() {
        return Err(format!("core directory not found: {}", core.display()));
    }
    println!(
        "VoidSony Hot-Reload watching {} -> {} ({})",
        core.display(),
        target.addr(),
        if native {
            "native host"
        } else {
            "Sony AArch64"
        }
    );
    let mut last_mtime = SystemTime::UNIX_EPOCH;
    loop {
        let cur = core_dir_mtime(&core);
        if cur > last_mtime {
            last_mtime = cur;
            print!("Building UI module... ");
            let _ = std::io::stdout().flush();
            match build_reloadable_ui(repo_root, native) {
                Ok(bytes) => match push_dev_reload(target, &bytes) {
                    Ok(sha) => println!("RELOADED ({} B, sha256={})", bytes.len(), &sha[..12]),
                    Err(e) => println!("PUSH FAILED: {e}"),
                },
                Err(e) => println!("BUILD ERROR:\n{e}"),
            }
        }
        thread::sleep(Duration::from_millis(350));
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_link_urls_and_tokens() {
        let t = LinkTarget::parse("http://192.168.1.42:4242/#t=abc12345", None).unwrap();
        assert_eq!(t.host, "192.168.1.42");
        assert_eq!(t.port, 4242);
        assert_eq!(t.token, "abc12345");

        let t2 = LinkTarget::parse("127.0.0.1:8080?t=ff00aa", None).unwrap();
        assert_eq!(t2.addr(), "127.0.0.1:8080");
        assert_eq!(t2.token, "ff00aa");

        let t3 = LinkTarget::parse("10.0.0.5", Some("tok99")).unwrap();
        assert_eq!(t3.port, 4242);
        assert_eq!(t3.token, "tok99");
        assert!(!t3.is_vlk);

        let t4 = LinkTarget::parse(
            "vlk://192.168.1.42:4242#0123456789abcdef1032547698badcfe",
            None,
        )
        .unwrap();
        assert!(t4.is_vlk);
        assert_eq!(t4.host, "192.168.1.42");
        assert_eq!(t4.port, 4242);
        assert_eq!(t4.token, "0123456789abcdef1032547698badcfe");
    }

    #[test]
    fn parses_link_state_json() {
        let j = r#"{"model":"Sony a1 II","code":"ILCE-1M2","fw":"4.00","mode":"M","open":true,"recording":false,"playback":false,"battery":84,"shots":12,"focus_pos":32768,"shutter":"1/1000","aperture":"f/1.4","iso":"800","ev":"+0.3 EV","wb":"5600K","af":"AF-C","shutter_idx":45,"aperture_idx":1,"iso_idx":13,"ev_idx":16,"wb_kelvin_idx":31,"af_mode_idx":0,"layout":2,"layout_name":"Direct Rings","theme":0,"theme_name":"Blue Void","liveview":true,"dev_reload":true,"ui_sha":"abcdef12"}"#;
        let st = LinkState::from_json(j);
        assert_eq!(st.code, "ILCE-1M2");
        assert_eq!(st.battery, 84);
        assert_eq!(st.shots, 12);
        assert_eq!(st.layout, 2);
        assert!(st.liveview);
        assert!(st.dev_reload);
        assert_eq!(st.ui_sha, "abcdef12");
    }

    #[test]
    fn websocket_frame_mask_and_read_roundtrip() {
        use std::net::TcpListener;
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let server = thread::spawn(move || {
            let (mut s, _) = listener.accept().unwrap();
            let f1 = ws_read_frame(&mut s).unwrap();
            match f1 {
                WsFrame::Text(t) => assert_eq!(t, r#"{"op":"step","arg0":0,"arg1":1}"#),
                _ => panic!("expected text frame"),
            }
            // Echo back unmasked binary frame (server -> client)
            let jpg = [0xFFu8, 0xD8, 0xFF, 0xE0, 0x01, 0x02, 0xFF, 0xD9];
            let mut resp = vec![0x82u8, jpg.len() as u8];
            resp.extend_from_slice(&jpg);
            s.write_all(&resp).unwrap();
        });
        let mut client = TcpStream::connect(addr).unwrap();
        ws_write_masked(&mut client, 0x1, br#"{"op":"step","arg0":0,"arg1":1}"#).unwrap();
        match ws_read_frame(&mut client).unwrap() {
            WsFrame::Binary(b) => {
                assert_eq!(b.len(), 8);
                assert_eq!(&b[..2], &[0xFF, 0xD8]);
            }
            _ => panic!("expected binary frame"),
        }
        server.join().unwrap();
    }

    #[test]
    fn live_websocket_session_e2e_when_env_set() {
        let Ok(url) = std::env::var("VOIDSONY_E2E_WS_URL") else {
            return;
        };
        let target = LinkTarget::parse(&url, None).expect("parse e2e url");
        let sess = LiveLinkSession::connect(target).expect("connect LiveLinkSession");
        let (_, init_st) = sess.state();
        let init_shots = init_st.shots;
        let init_ss = init_st.shutter_idx;

        // Wait for at least 3 backpressured live JPEG frames over /api/ws
        let mut last_jseq = 0u64;
        let mut got_frames = 0usize;
        let mut last_jlen = 0usize;
        for _ in 0..80 {
            if let Some(jpg) = sess.take_jpeg_if_newer(&mut last_jseq) {
                assert!(
                    jpg.len() > 2000,
                    "expected real JPEG frame, got {} B",
                    jpg.len()
                );
                assert_eq!(&jpg[..2], &[0xFF, 0xD8], "valid JPEG SOI");
                last_jlen = jpg.len();
                got_frames += 1;
                if got_frames >= 3 {
                    break;
                }
            }
            thread::sleep(Duration::from_millis(25));
        }
        assert!(
            got_frames >= 3,
            "expected >=3 live WS JPEG frames, got {got_frames}"
        );

        // Send 60 Hz commands over the SAME persistent WebSocket
        sess.send_cmd_async(r#"{"op":"step","arg0":0,"arg1":1}"#.to_string());
        sess.send_cmd_async(r#"{"op":"focus_abs","arg0":42000}"#.to_string());
        sess.send_cmd_async(r#"{"op":"capture"}"#.to_string());

        let mut updated = false;
        for _ in 0..80 {
            let (_, st) = sess.state();
            if st.shots >= init_shots + 1 && st.shutter_idx == init_ss + 1 && st.focus_pos == 42000
            {
                updated = true;
                break;
            }
            thread::sleep(Duration::from_millis(25));
        }
        assert!(
            updated,
            "LiveLinkSession did not observe pushed WS state update"
        );
        eprintln!(
            "E2E WS PASS: received {got_frames} live JPEG frames (last={last_jlen} B), shutter {init_ss}->{} focus=42000 shots={init_shots}->{}",
            init_ss + 1,
            init_shots + 1
        );

        // Sustained 1.0s Live View FPS + 50 WebSocket focus_abs RTT benchmark via LiveLinkSession
        let mut rtts_us = Vec::with_capacity(50);
        for i in 0..50u32 {
            let target_f = 1000 + i * 1100;
            let t0 = std::time::Instant::now();
            sess.send_cmd_async(format!(r#"{{"op":"focus_abs","arg0":{target_f}}}"#));
            let mut ok = false;
            for _ in 0..200 {
                let (_, st) = sess.state();
                if st.focus_pos == target_f {
                    rtts_us.push(t0.elapsed().as_micros() as u64);
                    ok = true;
                    break;
                }
                thread::sleep(Duration::from_millis(1));
            }
            assert!(ok, "focus_abs {target_f} timed out");
        }
        rtts_us.sort_unstable();
        let fps_t0 = std::time::Instant::now();
        let mut fps_frames = 0usize;
        let mut fps_bytes = 0usize;
        while fps_t0.elapsed() < Duration::from_secs(1) {
            if let Some(jpg) = sess.take_jpeg_if_newer(&mut last_jseq) {
                fps_frames += 1;
                fps_bytes += jpg.len();
            } else {
                thread::sleep(Duration::from_millis(2));
            }
        }
        let fps = fps_frames as f64 / fps_t0.elapsed().as_secs_f64();
        let mbps = (fps_bytes as f64 / (1024.0 * 1024.0)) / fps_t0.elapsed().as_secs_f64();
        eprintln!(
            "RUST LiveLinkSession BENCH (vs ImageIO sim): cmd RTT p50={:.2} ms p95={:.2} ms | liveview={:.1} fps ({:.2} MB/s)",
            rtts_us[25] as f64 / 1000.0,
            rtts_us[47] as f64 / 1000.0,
            fps,
            mbps
        );
        assert!(
            fps >= 12.0,
            "expected >=12 fps from ImageIO sim, got {fps:.1}"
        );
        drop(sess);

        // 10 rapid connect/drop lifecycle stress cycles (verifies clean thread & socket teardown)
        let cyc_t0 = std::time::Instant::now();
        for _ in 0..10 {
            let t = LinkTarget::parse(&url, None).unwrap();
            let s = LiveLinkSession::connect(t).expect("reconnect cycle");
            s.send_cmd_async(r#"{"op":"step","arg0":0,"arg1":0}"#.to_string());
            thread::sleep(Duration::from_millis(15));
            drop(s);
        }
        eprintln!(
            "RUST LiveLinkSession RECONNECT STRESS: 10 connect/drop cycles clean in {:.1} ms",
            cyc_t0.elapsed().as_secs_f64() * 1000.0
        );
    }

    #[test]
    fn fuzz_rust_parsers_10k_inputs() {
        let mut rng: u64 = 0xD1B54A32D192ED03;
        let mut next = || {
            rng ^= rng >> 12;
            rng ^= rng << 25;
            rng ^= rng >> 27;
            rng.wrapping_mul(2685821657736338717)
        };
        let alphabet = b"abcdefghijklmnopqrstuvwxyz0123456789:/.?#&=_-[]{}\",\\ -+%\0\r\n";
        let mut s = String::with_capacity(128);
        for _ in 0..10_000 {
            s.clear();
            let len = (next() % 96) as usize;
            for _ in 0..len {
                let ch = alphabet[(next() as usize) % alphabet.len()] as char;
                s.push(ch);
            }
            let _ = LinkTarget::parse(&s, None);
            let _ = LinkState::from_json(&s);
        }
    }
}
