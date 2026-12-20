//! Minimal Rust client & exact binary codec for the VoidSony Link Camera TCB (`VLK1`).
//!
//! Wire layout matches `x2d_menu/platform/sony_xr/hui_link_tcb.{h,c}` byte-for-byte:
//! - `HELLO` (24 B, Client -> Camera)
//! - `CMD`   (24 B, Client -> Camera)
//! - `STATE` (48 B, Camera -> Client)
//!
//! Enforces stop-and-wait sequencing and never auto-replays commands across
//! connection generations (Invariant W11 in `docs/specs/VOIDSONY_LINK_TCB_SPEC.md`).

use std::io::{Read, Write};
use std::net::{TcpStream, ToSocketAddrs};
use std::time::Duration;

pub const VLK_MAGIC: [u8; 4] = *b"VLK1";
pub const VLK_PROTO_VER: u16 = 1;
pub const VLK_DEFAULT_PORT: u16 = 4242;
pub const VLK_HELLO_BYTES: usize = 24;
pub const VLK_CMD_BYTES: usize = 24;
pub const VLK_STATE_BYTES: usize = 48;
pub const VLK_TOKEN_BYTES: usize = 16;

pub const VLK_KIND_HELLO: u16 = 1;
pub const VLK_KIND_CMD: u16 = 2;
pub const VLK_KIND_STATE: u16 = 3;

pub const VLK_OP_PING: u16 = 0;
pub const VLK_OP_STEP_RELATIVE: u16 = 1;
pub const VLK_OP_SET_ABSOLUTE: u16 = 2;

pub const VLK_TGT_SHUTTER: i32 = 0;
pub const VLK_TGT_APERTURE: i32 = 1;
pub const VLK_TGT_ISO: i32 = 2;
pub const VLK_TGT_EV: i32 = 3;
pub const VLK_TGT_WB_MODE: i32 = 4;
pub const VLK_TGT_AF_AREA: i32 = 5;
pub const VLK_TGT_CREATIVE_LOOK: i32 = 6;
pub const VLK_TGT_WB_KELVIN: i32 = 16;
pub const VLK_TGT_FOCUS_ABS: i32 = 17;

pub const VLK_VALID_BATTERY: u16 = 1 << 0;
pub const VLK_VALID_MODE: u16 = 1 << 1;
pub const VLK_VALID_SHUTTER: u16 = 1 << 2;
pub const VLK_VALID_APERTURE: u16 = 1 << 3;
pub const VLK_VALID_LENS_BOUNDS: u16 = 1 << 4;
pub const VLK_VALID_WB_KELVIN: u16 = 1 << 5;
pub const VLK_VALID_FOCUS_POS: u16 = 1 << 6;
pub const VLK_VALID_LCD_BRIGHT: u16 = 1 << 7;

const IO_TIMEOUT: Duration = Duration::from_secs(3);

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u8)]
pub enum VlkResult {
    Ok = 0,
    Busy = 1,
    Unsupported = 2,
    Invalid = 3,
    Unavailable = 4,
}

impl VlkResult {
    pub fn from_u8(v: u8) -> Option<Self> {
        match v {
            0 => Some(Self::Ok),
            1 => Some(Self::Busy),
            2 => Some(Self::Unsupported),
            3 => Some(Self::Invalid),
            4 => Some(Self::Unavailable),
            _ => None,
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct VlkCmd {
    pub seq: u32,
    pub op: u16,
    pub arg0: i32,
    pub arg1: i32,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct VlkTelemetry {
    pub body_tag: u32,
    pub fw_ver: u32,
    pub battery: u8,
    pub mode: u8,
    pub valid_mask: u16,
    pub shutter_idx: i16,
    pub aperture_idx: i16,
    pub lens_f_min: i16,
    pub lens_f_max: i16,
    pub wb_kelvin_idx: i16,
    pub focus_pos: u16,
    pub lcd_bright: i16,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct VlkStateFrame {
    pub ack_seq: u32,
    pub result: VlkResult,
    pub telemetry: VlkTelemetry,
}

pub fn decode_hex_token(hex: &str) -> Result<[u8; VLK_TOKEN_BYTES], String> {
    let s = hex.trim();
    if s.len() != VLK_TOKEN_BYTES * 2 {
        return Err(format!(
            "VLK1 token must be 32 hex chars (128-bit), got {}",
            s.len()
        ));
    }
    let bytes = s.as_bytes();
    let mut out = [0u8; VLK_TOKEN_BYTES];
    for i in 0..VLK_TOKEN_BYTES {
        let hi = hex_nibble(bytes[i * 2])?;
        let lo = hex_nibble(bytes[i * 2 + 1])?;
        out[i] = (hi << 4) | lo;
    }
    Ok(out)
}

fn hex_nibble(b: u8) -> Result<u8, String> {
    match b {
        b'0'..=b'9' => Ok(b - b'0'),
        b'a'..=b'f' => Ok(b - b'a' + 10),
        b'A'..=b'F' => Ok(b - b'A' + 10),
        _ => Err(format!("invalid hex byte 0x{b:02x} in VLK1 token")),
    }
}

pub fn encode_hello(token: &[u8; VLK_TOKEN_BYTES]) -> [u8; VLK_HELLO_BYTES] {
    let mut out = [0u8; VLK_HELLO_BYTES];
    out[0..4].copy_from_slice(&VLK_MAGIC);
    out[4..6].copy_from_slice(&VLK_PROTO_VER.to_le_bytes());
    out[6..8].copy_from_slice(&VLK_KIND_HELLO.to_le_bytes());
    out[8..24].copy_from_slice(token);
    out
}

pub fn decode_hello(buf: &[u8; VLK_HELLO_BYTES]) -> Option<[u8; VLK_TOKEN_BYTES]> {
    if buf[0..4] != VLK_MAGIC {
        return None;
    }
    if u16::from_le_bytes([buf[4], buf[5]]) != VLK_PROTO_VER {
        return None;
    }
    if u16::from_le_bytes([buf[6], buf[7]]) != VLK_KIND_HELLO {
        return None;
    }
    let mut tok = [0u8; VLK_TOKEN_BYTES];
    tok.copy_from_slice(&buf[8..24]);
    Some(tok)
}

pub fn encode_cmd(cmd: &VlkCmd) -> [u8; VLK_CMD_BYTES] {
    let mut out = [0u8; VLK_CMD_BYTES];
    out[0..4].copy_from_slice(&VLK_MAGIC);
    out[4..6].copy_from_slice(&VLK_PROTO_VER.to_le_bytes());
    out[6..8].copy_from_slice(&VLK_KIND_CMD.to_le_bytes());
    out[8..12].copy_from_slice(&cmd.seq.to_le_bytes());
    out[12..14].copy_from_slice(&cmd.op.to_le_bytes());
    out[14..16].copy_from_slice(&0u16.to_le_bytes());
    out[16..20].copy_from_slice(&cmd.arg0.to_le_bytes());
    out[20..24].copy_from_slice(&cmd.arg1.to_le_bytes());
    out
}

pub fn decode_cmd(buf: &[u8; VLK_CMD_BYTES]) -> Option<VlkCmd> {
    if buf[0..4] != VLK_MAGIC {
        return None;
    }
    if u16::from_le_bytes([buf[4], buf[5]]) != VLK_PROTO_VER {
        return None;
    }
    if u16::from_le_bytes([buf[6], buf[7]]) != VLK_KIND_CMD {
        return None;
    }
    let seq = u32::from_le_bytes([buf[8], buf[9], buf[10], buf[11]]);
    if seq == 0 {
        return None;
    }
    if u16::from_le_bytes([buf[14], buf[15]]) != 0 {
        return None;
    }
    Some(VlkCmd {
        seq,
        op: u16::from_le_bytes([buf[12], buf[13]]),
        arg0: i32::from_le_bytes([buf[16], buf[17], buf[18], buf[19]]),
        arg1: i32::from_le_bytes([buf[20], buf[21], buf[22], buf[23]]),
    })
}

pub fn encode_state(frame: &VlkStateFrame) -> [u8; VLK_STATE_BYTES] {
    let mut out = [0u8; VLK_STATE_BYTES];
    let t = &frame.telemetry;
    out[0..4].copy_from_slice(&VLK_MAGIC);
    out[4..6].copy_from_slice(&VLK_PROTO_VER.to_le_bytes());
    out[6..8].copy_from_slice(&VLK_KIND_STATE.to_le_bytes());
    out[8..12].copy_from_slice(&frame.ack_seq.to_le_bytes());
    out[12..16].copy_from_slice(&t.body_tag.to_le_bytes());
    out[16..20].copy_from_slice(&t.fw_ver.to_le_bytes());
    out[20] = frame.result as u8;
    out[21] = t.battery;
    out[22] = t.mode;
    out[23] = 0;
    out[24..26].copy_from_slice(&t.valid_mask.to_le_bytes());
    out[26..28].copy_from_slice(&t.shutter_idx.to_le_bytes());
    out[28..30].copy_from_slice(&t.aperture_idx.to_le_bytes());
    out[30..32].copy_from_slice(&t.lens_f_min.to_le_bytes());
    out[32..34].copy_from_slice(&t.lens_f_max.to_le_bytes());
    out[34..36].copy_from_slice(&t.wb_kelvin_idx.to_le_bytes());
    out[36..38].copy_from_slice(&t.focus_pos.to_le_bytes());
    out[38..40].copy_from_slice(&t.lcd_bright.to_le_bytes());
    out
}

pub fn decode_state(buf: &[u8; VLK_STATE_BYTES]) -> Option<VlkStateFrame> {
    if buf[0..4] != VLK_MAGIC {
        return None;
    }
    if u16::from_le_bytes([buf[4], buf[5]]) != VLK_PROTO_VER {
        return None;
    }
    if u16::from_le_bytes([buf[6], buf[7]]) != VLK_KIND_STATE {
        return None;
    }
    let result = VlkResult::from_u8(buf[20])?;
    if buf[23] != 0 || buf[40..48].iter().any(|&b| b != 0) {
        return None;
    }
    Some(VlkStateFrame {
        ack_seq: u32::from_le_bytes([buf[8], buf[9], buf[10], buf[11]]),
        result,
        telemetry: VlkTelemetry {
            body_tag: u32::from_le_bytes([buf[12], buf[13], buf[14], buf[15]]),
            fw_ver: u32::from_le_bytes([buf[16], buf[17], buf[18], buf[19]]),
            battery: buf[21],
            mode: buf[22],
            valid_mask: u16::from_le_bytes([buf[24], buf[25]]),
            shutter_idx: i16::from_le_bytes([buf[26], buf[27]]),
            aperture_idx: i16::from_le_bytes([buf[28], buf[29]]),
            lens_f_min: i16::from_le_bytes([buf[30], buf[31]]),
            lens_f_max: i16::from_le_bytes([buf[32], buf[33]]),
            wb_kelvin_idx: i16::from_le_bytes([buf[34], buf[35]]),
            focus_pos: u16::from_le_bytes([buf[36], buf[37]]),
            lcd_bright: i16::from_le_bytes([buf[38], buf[39]]),
        },
    })
}

/// Stop-and-wait single-generation `VLK1` TCP client.
pub struct VlkClient {
    stream: TcpStream,
    next_seq: u32,
}

impl VlkClient {
    pub fn connect(
        host: &str,
        port: u16,
        token: &[u8; VLK_TOKEN_BYTES],
    ) -> Result<(Self, VlkStateFrame), String> {
        let addr_str = format!("{host}:{port}");
        let addrs: Vec<_> = addr_str
            .to_socket_addrs()
            .map_err(|e| format!("resolve {addr_str}: {e}"))?
            .collect();
        let addr = addrs
            .first()
            .ok_or_else(|| format!("no address for {addr_str}"))?;
        let mut stream = TcpStream::connect_timeout(addr, IO_TIMEOUT)
            .map_err(|e| format!("connect {addr_str}: {e}"))?;
        let _ = stream.set_nodelay(true);
        let _ = stream.set_read_timeout(Some(IO_TIMEOUT));
        let _ = stream.set_write_timeout(Some(IO_TIMEOUT));

        let hello = encode_hello(token);
        stream
            .write_all(&hello)
            .map_err(|e| format!("VLK1 HELLO write: {e}"))?;

        let mut sbuf = [0u8; VLK_STATE_BYTES];
        stream
            .read_exact(&mut sbuf)
            .map_err(|e| format!("VLK1 initial STATE read: {e}"))?;
        let state =
            decode_state(&sbuf).ok_or_else(|| "invalid VLK1 initial STATE frame".to_string())?;
        if state.ack_seq != 0 {
            return Err(format!(
                "unexpected initial STATE ack_seq {} (expected 0)",
                state.ack_seq
            ));
        }
        Ok((
            Self {
                stream,
                next_seq: 1,
            },
            state,
        ))
    }

    /// Sends one stop-and-wait `CMD` and blocks for its exact `STATE(ack_seq == seq)` reply.
    pub fn send_cmd(&mut self, op: u16, arg0: i32, arg1: i32) -> Result<VlkStateFrame, String> {
        let seq = self.next_seq;
        self.next_seq = self.next_seq.wrapping_add(1).max(1);
        let raw = encode_cmd(&VlkCmd {
            seq,
            op,
            arg0,
            arg1,
        });
        self.stream
            .write_all(&raw)
            .map_err(|e| format!("VLK1 CMD write: {e}"))?;
        let mut sbuf = [0u8; VLK_STATE_BYTES];
        self.stream
            .read_exact(&mut sbuf)
            .map_err(|e| format!("VLK1 STATE read: {e}"))?;
        let st = decode_state(&sbuf).ok_or_else(|| "invalid VLK1 STATE frame".to_string())?;
        if st.ack_seq != seq {
            return Err(format!(
                "VLK1 seq mismatch: expected {seq}, got {}",
                st.ack_seq
            ));
        }
        Ok(st)
    }

    pub fn ping(&mut self) -> Result<VlkStateFrame, String> {
        self.send_cmd(VLK_OP_PING, 0, 0)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Exact byte-for-byte match against `verify_hui_link_tcb.c::test_golden_vectors()`.
    #[test]
    fn golden_wire_vectors_match_c99_tcb() {
        let tok: [u8; 16] = [
            0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF, 0x10, 0x32, 0x54, 0x76, 0x98, 0xBA,
            0xDC, 0xFE,
        ];
        let mut hbuf = encode_hello(&tok);
        let golden_hello: [u8; 24] = [
            b'V', b'L', b'K', b'1', 0x01, 0x00, 0x01, 0x00, 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB,
            0xCD, 0xEF, 0x10, 0x32, 0x54, 0x76, 0x98, 0xBA, 0xDC, 0xFE,
        ];
        assert_eq!(hbuf, golden_hello);
        assert_eq!(decode_hello(&hbuf), Some(tok));
        hbuf[0] = b'X';
        assert_eq!(decode_hello(&hbuf), None);

        let cmd = VlkCmd {
            seq: 42,
            op: VLK_OP_SET_ABSOLUTE,
            arg0: VLK_TGT_FOCUS_ABS,
            arg1: 40000,
        };
        let mut cbuf = encode_cmd(&cmd);
        let golden_cmd: [u8; 24] = [
            b'V', b'L', b'K', b'1', 0x01, 0x00, 0x02, 0x00, 0x2A, 0x00, 0x00, 0x00, 0x02, 0x00,
            0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x40, 0x9C, 0x00, 0x00,
        ];
        assert_eq!(cbuf, golden_cmd);
        assert_eq!(decode_cmd(&cbuf), Some(cmd));
        // Nonzero reserved rejected (W05)
        cbuf[14] = 1;
        assert_eq!(decode_cmd(&cbuf), None);
        // seq == 0 rejected (W06)
        cbuf[14] = 0;
        cbuf[8] = 0;
        assert_eq!(decode_cmd(&cbuf), None);

        let st = VlkStateFrame {
            ack_seq: 42,
            result: VlkResult::Ok,
            telemetry: VlkTelemetry {
                body_tag: 0x4131_4D32,
                fw_ver: 400,
                battery: 87,
                mode: 0,
                valid_mask: VLK_VALID_BATTERY | VLK_VALID_SHUTTER,
                shutter_idx: 45,
                aperture_idx: -1,
                lens_f_min: -1,
                lens_f_max: -1,
                wb_kelvin_idx: -1,
                focus_pos: 32768,
                lcd_bright: -1,
            },
        };
        let mut sbuf = encode_state(&st);
        assert_eq!(sbuf.len(), 48);
        assert_eq!(decode_state(&sbuf), Some(st));
        // Reserved tail must be zero
        sbuf[47] = 1;
        assert_eq!(decode_state(&sbuf), None);
    }

    #[test]
    fn hex_token_validation() {
        let tok = decode_hex_token("0123456789abcdef1032547698badcfe").unwrap();
        assert_eq!(tok[0], 0x01);
        assert_eq!(tok[15], 0xFE);
        assert!(decode_hex_token("short").is_err());
        assert!(decode_hex_token("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz").is_err());
    }
}
