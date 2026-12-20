#!/usr/bin/env python3
"""Unicorn ARM64 Emulation Test Suite for Multi-Body Sony BIONZ XR HUI.

Verifies the EXACT compiled AArch64 binaries for any registered body (or --all):
  - x2d_menu/bodies/<body_id>/build/libJit_<body_id>_hui_stage_*.so
  - x2d_menu/bodies/<body_id>/build/libJit_<body_id>_hui_install.so
  - x2d_menu/bodies/<body_id>/build/libJit_<body_id>_hui_putback.so
  - x2d_menu/bodies/<body_id>/build/libHuiOverlay.so
  - The installed 256-byte cave trampoline at appFw.so + cave_start
against the REAL extracted Sony firmware `appFw.so` and `libObj.so` bytes!

Usage:
  python3 x2d_menu/tests/test_emu_hui_hook.py                  # default body (a1m2_400)
  python3 x2d_menu/tests/test_emu_hui_hook.py --body a1_400    # specific body
  python3 x2d_menu/tests/test_emu_hui_hook.py --all            # all mapped bodies
"""
from __future__ import annotations

import argparse
import hashlib
import io
import struct
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile
import unicorn as U
import unicorn.arm64_const as A

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "x2d_menu" / "bodies"))
from registry import (  # noqa: E402
    BodySpec,
    DEFAULT_BODY_ID,
    FORBIDDEN_TOKENS,
    encode_arm64_b,
    list_bodies,
    load_body,
    parse_int,
)

CAVE_TOTAL_BYTES = 256
TRAMP_TP_OFF = 0x78
TRAMP_TM_OFF = 0x98
TRAMP_TR_OFF = 0xB8


def decode_sp_delta(insn: int) -> int:
    """Decode the stack pointer decrement (in bytes) of a prologue stock instruction."""
    # sub sp, sp, #imm12{, lsl #12}
    if (insn & 0xFF8003FF) == 0xD10003FF:
        imm12 = (insn >> 10) & 0xFFF
        shift = 12 if ((insn >> 22) & 1) else 0
        return imm12 << shift
    # stp x29, x30, [sp, #-imm]!  (pre-index 64-bit pair)
    if (insn & 0xFFC07FFF) == 0xA9807BFD:
        imm7 = (insn >> 15) & 0x7F
        signed = imm7 - 128 if imm7 >= 64 else imm7
        return -(signed * 8)
    raise ValueError(f"Unsupported prologue instruction for sp_delta decode: {insn:#010x}")


def load_elf(mu: U.Uc, so_bytes: bytes, base: int) -> int:
    e = ELFFile(io.BytesIO(so_bytes))
    max_end = 0
    for seg in e.iter_segments():
        if seg["p_type"] == "PT_LOAD":
            end = (seg["p_vaddr"] + seg["p_memsz"] + 0xFFF) & ~0xFFF
            max_end = max(max_end, end)
    mu.mem_map(base, max_end)
    for seg in e.iter_segments():
        if seg["p_type"] == "PT_LOAD":
            mu.mem_write(base + seg["p_vaddr"], seg.data())
    rela = e.get_section_by_name(".rela.dyn")
    if rela:
        for r in rela.iter_relocations():
            if r["r_info_type"] == 1027:
                mu.mem_write(base + r["r_offset"], struct.pack("<Q", base + r["r_addend"]))
    init_arr = e.get_section_by_name(".init_array")
    return struct.unpack("<Q", bytes(mu.mem_read(base + init_arr["sh_addr"], 8)))[0]


def ev_id_of(addrs: dict, name: str) -> int:
    return parse_int(addrs["events"][name]["id"])


class AppFwEmu:
    APP_BASE = 0x50000000
    SO_BASE = 0x40000000
    STUB_BASE = 0x60000000
    STACK_TOP = 0x70080000
    SENTINEL_LR = 0x7FFFF000

    def __init__(self, body: BodySpec, appfw_bytes: bytes):
        self.body = body
        self.addrs = body.require_addrs()
        self.appfw_bytes = appfw_bytes

        self.dlsym_va = body.dlsym_plt()
        self.cave_va = body.cave_start()
        self.cave_end = body.cave_end()
        self.hook_va = parse_int(self.addrs["hooks"]["process_input_event"]["va"])
        self.hook_stock = parse_int(self.addrs["hooks"]["process_input_event"]["stock_insn"])
        self.hook_branch = encode_arm64_b(self.hook_va, self.cave_va)
        self.hook_sp_delta = decode_sp_delta(self.hook_stock)

        self.tp_va = parse_int(self.addrs["hooks"]["touch_press"]["va"])
        self.tp_stock = parse_int(self.addrs["hooks"]["touch_press"]["stock_insn"])
        self.tp_sp_delta = decode_sp_delta(self.tp_stock)

        self.tm_va = parse_int(self.addrs["hooks"]["touch_move"]["va"])
        self.tm_stock = parse_int(self.addrs["hooks"]["touch_move"]["stock_insn"])
        self.tm_sp_delta = decode_sp_delta(self.tm_stock)

        self.tr_va = parse_int(self.addrs["hooks"]["touch_release"]["va"])
        self.tr_stock = parse_int(self.addrs["hooks"]["touch_release"]["stock_insn"])
        self.tr_sp_delta = decode_sp_delta(self.tr_stock)

        iso = self.addrs["anchors"].get("get_iso_sensitivity")
        self.iso_va = parse_int(iso["va"]) if isinstance(iso, dict) and iso.get("va") else None

        self.pages: dict[int, bytearray] = {}
        page_vas = [self.dlsym_va, self.hook_va, self.tp_va, self.tm_va, self.tr_va, self.cave_va]
        if self.iso_va is not None:
            page_vas.append(self.iso_va)
        for va in page_vas:
            pg = va & ~0xFFF
            if pg not in self.pages:
                self.pages[pg] = bytearray(appfw_bytes[pg:pg + 0x1000])

        self.dlopen_va = self.STUB_BASE + 0x100
        self.init_va = self.STUB_BASE + 0x140
        self.shutdown_va = self.STUB_BASE + 0x180
        self.get_ctx_va = self.STUB_BASE + 0x1C0
        self.handler_va = self.STUB_BASE + 0x200
        self.touch_handler_va = self.STUB_BASE + 0x240
        self.tramp_ctx_va = self.STUB_BASE + 0x800

        self.overlay_loaded = False
        self.init_called_with = None
        self.shutdown_called = False
        self.ramdisk: dict[str, bytearray] = {}
        self.last_out_cat = 0

    def _pack_tramp_ctx(self, open_flag: bool) -> bytes:
        # struct { u8 open_flag; u8 _pad[7]; u64 input_fn; u64 touch_fn; u64 shutdown_fn; }
        return struct.pack(
            "<B7xQQQ",
            1 if open_flag else 0,
            self.handler_va,
            self.touch_handler_va,
            self.shutdown_va,
        )

    def run_ctl(self, so_bytes: bytes, fail_pwrite_va: int | None = None):
        mu = U.Uc(U.UC_ARCH_ARM64, U.UC_MODE_ARM)
        ctor = load_elf(mu, so_bytes, self.SO_BASE)
        mu.mem_map(0x70000000, 0x100000)
        mu.mem_map(self.SENTINEL_LR, 0x1000)
        mu.mem_map(self.STUB_BASE, 0x10000)
        for off in range(0, 0x400, 4):
            mu.mem_write(self.STUB_BASE + off, struct.pack("<I", 0xD65F03C0))
        mu.mem_write(self.tramp_ctx_va, self._pack_tramp_ctx(False))

        for pg, data in self.pages.items():
            mu.mem_map(self.APP_BASE + pg, 0x1000)
            mu.mem_write(self.APP_BASE + pg, bytes(data))

        map_end = (self.cave_end + 0xFFF) & ~0xFFF
        maps_text = (
            f"{self.APP_BASE:x}-{self.APP_BASE + map_end:x} r-xp 00000000 08:01 100 /usr/lib/appFw.so\n"
        ).encode()

        open_fds = {}
        next_fd = [10]
        pwrite_log = []
        result_text = [b""]

        def read_cstr(addr):
            b = bytes(mu.mem_read(addr, 128))
            return b[:b.index(0)].decode("utf8", "replace")

        def ret(val=None):
            if val is not None:
                mu.reg_write(A.UC_ARM64_REG_X0, val & 0xFFFFFFFFFFFFFFFF)
            mu.reg_write(A.UC_ARM64_REG_PC, mu.reg_read(A.UC_ARM64_REG_X30))

        def on_svc(mu_, intno, _):
            nr = mu_.reg_read(A.UC_ARM64_REG_X8)
            x0, x1, x2, x3 = (mu_.reg_read(getattr(A, f"UC_ARM64_REG_X{k}")) for k in range(4))
            if nr == 38:  # renameat
                oldp, newp = read_cstr(x1), read_cstr(x3)
                assert oldp == "/tmp_wbshd/libHuiOverlay.so.staging" and newp.startswith("/tmp_wbshd/libHuiOverlay_") and newp.endswith(".so"), (oldp, newp)
                if oldp not in self.ramdisk:
                    mu_.reg_write(A.UC_ARM64_REG_X0, (-2) & 0xFFFFFFFFFFFFFFFF)
                else:
                    self.ramdisk[newp] = self.ramdisk.pop(oldp)
                    mu_.reg_write(A.UC_ARM64_REG_X0, 0)
            elif nr == 56:  # openat
                path = read_cstr(x1)
                flags = x2
                fd = next_fd[0]
                next_fd[0] += 1
                if path == "/tmp_wbshd/readcheck_result.txt":
                    open_fds[fd] = ["res", bytearray()]
                elif path == "/proc/self/maps":
                    open_fds[fd] = ["maps", maps_text, 0]
                elif path == "/proc/self/mem":
                    open_fds[fd] = ["mem"]
                elif path.startswith("/tmp_wbshd/libHuiOverlay"):
                    if flags & 0x40:  # O_CREAT
                        if (flags & 0x200) or path not in self.ramdisk:
                            self.ramdisk[path] = bytearray()
                        open_fds[fd] = ["ram", path, 0]
                    elif path in self.ramdisk:
                        open_fds[fd] = ["ram", path, 0]
                    else:
                        mu_.reg_write(A.UC_ARM64_REG_X0, (-2) & 0xFFFFFFFFFFFFFFFF)
                        return
                else:
                    raise AssertionError(f"Unexpected openat({path!r})")
                mu_.reg_write(A.UC_ARM64_REG_X0, fd)
            elif nr == 63:  # read
                ent = open_fds[x0]
                if ent[0] == "maps":
                    chunk = ent[1][ent[2]:ent[2] + x2]
                    mu_.mem_write(x1, chunk)
                    ent[2] += len(chunk)
                    mu_.reg_write(A.UC_ARM64_REG_X0, len(chunk))
                elif ent[0] == "ram":
                    data = self.ramdisk[ent[1]]
                    chunk = bytes(data[ent[2]:ent[2] + x2])
                    if chunk:
                        mu_.mem_write(x1, chunk)
                    ent[2] += len(chunk)
                    mu_.reg_write(A.UC_ARM64_REG_X0, len(chunk))
                else:
                    raise AssertionError(f"Unexpected read on {ent[0]}")
            elif nr == 64:  # write
                ent = open_fds[x0]
                assert ent[0] == "res"
                ent[1].extend(bytes(mu_.mem_read(x1, x2)))
                mu_.reg_write(A.UC_ARM64_REG_X0, x2)
            elif nr == 67:  # pread64
                ent = open_fds[x0]
                assert ent[0] == "ram"
                data = self.ramdisk[ent[1]]
                chunk = bytes(data[x3:x3 + x2])
                if chunk:
                    mu_.mem_write(x1, chunk)
                mu_.reg_write(A.UC_ARM64_REG_X0, len(chunk))
            elif nr == 68:  # pwrite64
                ent = open_fds[x0]
                payload = bytes(mu_.mem_read(x1, x2))
                if ent[0] == "ram":
                    buf = self.ramdisk[ent[1]]
                    end = x3 + len(payload)
                    if end > len(buf):
                        buf.extend(b"\x00" * (end - len(buf)))
                    buf[x3:end] = payload
                    mu_.reg_write(A.UC_ARM64_REG_X0, len(payload))
                elif ent[0] == "mem":
                    rel_va = x3 - self.APP_BASE
                    pwrite_log.append((rel_va, len(payload), payload))
                    if fail_pwrite_va is not None and rel_va == fail_pwrite_va:
                        mu_.reg_write(A.UC_ARM64_REG_X0, (-5) & 0xFFFFFFFFFFFFFFFF)
                        return
                    mu_.mem_write(x3, payload)
                    mu_.reg_write(A.UC_ARM64_REG_X0, x2)
                else:
                    raise AssertionError(f"Unexpected pwrite64 on {ent[0]}")
            elif nr == 57:  # close
                ent = open_fds.pop(x0)
                if ent[0] == "res":
                    result_text[0] = bytes(ent[1])
                mu_.reg_write(A.UC_ARM64_REG_X0, 0)
            else:
                raise AssertionError(f"Unexpected syscall {nr}")

        def on_code(mu_, addr, size, _):
            if addr == self.APP_BASE + self.dlsym_va:
                sym = read_cstr(mu_.reg_read(A.UC_ARM64_REG_X1))
                if sym == "dlopen":
                    ret(self.dlopen_va)
                elif sym == "hui_xr_init":
                    ret(self.init_va if self.overlay_loaded else 0)
                elif sym == "hui_xr_get_tramp_ctx":
                    ret(self.get_ctx_va if self.overlay_loaded else 0)
                elif sym == "hui_xr_shutdown":
                    ret(self.shutdown_va if self.overlay_loaded else 0)
                else:
                    ret(0)
            elif addr == self.dlopen_va:
                path = read_cstr(mu_.reg_read(A.UC_ARM64_REG_X0))
                assert path.startswith("/tmp_wbshd/libHuiOverlay_") and path.endswith(".so"), path
                self.overlay_loaded = True
                ret(0x61000000)
            elif addr == self.init_va:
                self.init_called_with = mu_.reg_read(A.UC_ARM64_REG_X0)
                ret(0)
            elif addr == self.get_ctx_va:
                ret(self.tramp_ctx_va)
            elif addr == self.shutdown_va:
                self.shutdown_called = True
                ret(0)

        mu.hook_add(U.UC_HOOK_INTR, on_svc)
        mu.hook_add(U.UC_HOOK_CODE, on_code)
        mu.reg_write(A.UC_ARM64_REG_SP, self.STACK_TOP)
        mu.reg_write(A.UC_ARM64_REG_X30, self.SENTINEL_LR)
        mu.emu_start(ctor, self.SENTINEL_LR, count=20_000_000)
        assert mu.reg_read(A.UC_ARM64_REG_PC) == self.SENTINEL_LR
        assert not open_fds

        for pg in self.pages:
            self.pages[pg][:] = bytes(mu.mem_read(self.APP_BASE + pg, 0x1000))
        return result_text[0].decode("utf8", "replace"), pwrite_log

    def exec_touch_hook(self, entry_va: int, back_va: int, sp_delta: int, finger: int, x: int, y: int, open_flag: bool):
        mu = U.Uc(U.UC_ARCH_ARM64, U.UC_MODE_ARM)
        for pg, data in self.pages.items():
            mu.mem_map(self.APP_BASE + pg, 0x1000)
            mu.mem_write(self.APP_BASE + pg, bytes(data))
        mu.mem_map(self.STUB_BASE, 0x1000)
        mu.mem_write(self.touch_handler_va, struct.pack("<I", 0xD65F03C0))
        mu.mem_write(self.tramp_ctx_va, self._pack_tramp_ctx(open_flag))
        mu.mem_map(0x70000000, 0x100000)
        mu.mem_map(self.SENTINEL_LR, 0x1000)

        calls = []

        def on_code(mu_, addr, size, _):
            if addr == self.touch_handler_va:
                calls.append((
                    mu_.reg_read(A.UC_ARM64_REG_W0),
                    mu_.reg_read(A.UC_ARM64_REG_W1),
                    mu_.reg_read(A.UC_ARM64_REG_W2),
                    mu_.reg_read(A.UC_ARM64_REG_W3),
                ))
                mu_.reg_write(A.UC_ARM64_REG_X0, 0)
                mu_.reg_write(A.UC_ARM64_REG_PC, mu_.reg_read(A.UC_ARM64_REG_X30))

        mu.hook_add(U.UC_HOOK_CODE, on_code)
        sp0 = 0x70080000
        mu.reg_write(A.UC_ARM64_REG_SP, sp0)
        mu.reg_write(A.UC_ARM64_REG_X30, self.SENTINEL_LR)
        mu.reg_write(A.UC_ARM64_REG_W0, finger)
        mu.reg_write(A.UC_ARM64_REG_W1, x)
        mu.reg_write(A.UC_ARM64_REG_W2, y)
        end_va = self.SENTINEL_LR if open_flag else (self.APP_BASE + back_va)
        mu.emu_start(self.APP_BASE + entry_va, end_va, count=5000)
        assert mu.reg_read(A.UC_ARM64_REG_PC) == end_va
        if open_flag:
            assert mu.reg_read(A.UC_ARM64_REG_W0) == 0, "Open touch hook must return 0 to skip WidgetSystem"
            assert mu.reg_read(A.UC_ARM64_REG_SP) == sp0
        else:
            assert calls == [], f"Closed touch must not call HUI: {calls}"
            assert mu.reg_read(A.UC_ARM64_REG_SP) == sp0 - sp_delta
        return calls

    def exec_hook(self, ev_id: int, tx: int = 0, ty: int = 0, py_handler=None, open_flag: bool = False):
        mu = U.Uc(U.UC_ARCH_ARM64, U.UC_MODE_ARM)
        for pg, data in self.pages.items():
            mu.mem_map(self.APP_BASE + pg, 0x1000)
            mu.mem_write(self.APP_BASE + pg, bytes(data))
        mu.mem_map(self.STUB_BASE, 0x1000)
        mu.mem_write(self.handler_va, struct.pack("<I", 0xD65F03C0))
        mu.mem_write(self.tramp_ctx_va, self._pack_tramp_ctx(open_flag))
        mu.mem_map(0x70000000, 0x100000)

        ev_addr = 0x70010000
        ev_buf = bytearray(0x178)
        struct.pack_into("<I", ev_buf, 0x00, 5 if (ev_id >> 16) == 0x301 else 0)
        struct.pack_into("<I", ev_buf, 0x08, ev_id)
        struct.pack_into("<ii", ev_buf, 0x20, tx, ty)
        mu.mem_write(ev_addr, bytes(ev_buf))

        received = []

        def on_code(mu_, addr, size, _):
            if addr == self.handler_va:
                ev_ptr = mu_.reg_read(A.UC_ARM64_REG_X0)
                raw = bytes(mu_.mem_read(ev_ptr, 0x40))
                cid = struct.unpack_from("<I", raw, 0x08)[0]
                cx, cy = struct.unpack_from("<ii", raw, 0x20)
                received.append((cid, cx, cy))
                consumed = py_handler(cid, cx, cy) if py_handler else 0
                mu_.reg_write(A.UC_ARM64_REG_X0, consumed)
                mu_.reg_write(A.UC_ARM64_REG_PC, mu_.reg_read(A.UC_ARM64_REG_X30))

        mu.hook_add(U.UC_HOOK_CODE, on_code)

        sp0 = 0x70080000
        init_regs = {
            0: 0x11110000, 1: ev_addr, 2: 1, 3: 0, 4: 0x4444, 5: 0x5555, 6: 0x6666, 7: 0x7777,
            19: 0x1919, 20: 0x2020, 21: 0x2121, 22: 0x2222, 23: 0x2323, 24: 0x2424,
            25: 0x2525, 26: 0x2626, 27: 0x2727, 28: 0x2828, 29: 0x2929, 30: 0x3030,
        }
        for k, v in init_regs.items():
            mu.reg_write(getattr(A, f"UC_ARM64_REG_X{k}"), v)
        mu.reg_write(A.UC_ARM64_REG_SP, sp0)

        back_va = self.hook_va + 4
        mu.emu_start(self.APP_BASE + self.hook_va, self.APP_BASE + back_va, count=5000)
        assert mu.reg_read(A.UC_ARM64_REG_PC) == self.APP_BASE + back_va
        assert mu.reg_read(A.UC_ARM64_REG_SP) == sp0 - self.hook_sp_delta
        for k, v in init_regs.items():
            got = mu.reg_read(getattr(A, f"UC_ARM64_REG_X{k}"))
            assert got == v, f"Register X{k} clobbered: got {got:#x} want {v:#x}"
        self.last_out_cat, _, out_ev_id = struct.unpack("<III", bytes(mu.mem_read(ev_addr, 12)))
        return out_ev_id, received


def test_overlay_osd_downscale_and_touch(ov_bytes: bytes):
    """Emulate compiled AArch64 libHuiOverlay.so's hui_xr_blit_convert & hui_xr_map_touch in Unicorn."""
    e = ELFFile(io.BytesIO(ov_bytes))
    dynsym = e.get_section_by_name(".dynsym")
    syms = {s.name: s["st_value"] for s in dynsym.iter_symbols() if s["st_shndx"] != "SHN_UNDEF" and s.name}
    assert "hui_xr_blit_convert" in syms and "hui_xr_map_touch" in syms

    mu = U.Uc(U.UC_ARCH_ARM64, U.UC_MODE_ARM)
    OV_BASE = 0x40000000
    STACK_TOP = 0x70080000
    SENTINEL_LR = 0x7FFFF000
    SRC_VA = 0x71000000
    DST_VA = 0x72000000
    OUT_VA = 0x73000000

    max_end = max((s["p_vaddr"] + s["p_memsz"] + 0xFFF) & ~0xFFF for s in e.iter_segments() if s["p_type"] == "PT_LOAD")
    mu.mem_map(OV_BASE, max_end)
    for seg in e.iter_segments():
        if seg["p_type"] == "PT_LOAD":
            mu.mem_write(OV_BASE + seg["p_vaddr"], seg.data())
    mu.mem_map(0x70000000, 0x100000)
    mu.mem_map(SENTINEL_LR, 0x1000)
    mu.mem_map(SRC_VA, 0x300000)
    mu.mem_map(DST_VA, 0x200000)
    mu.mem_map(OUT_VA, 0x1000)

    def call_fn(va, args, max_steps=5_000_000):
        mu.reg_write(A.UC_ARM64_REG_SP, STACK_TOP)
        mu.reg_write(A.UC_ARM64_REG_X30, SENTINEL_LR)
        for i, v in enumerate(args):
            mu.reg_write(getattr(A, f"UC_ARM64_REG_X{i}"), v & 0xFFFFFFFFFFFFFFFF)
        mu.emu_start(va, SENTINEL_LR, count=max_steps)
        assert mu.reg_read(A.UC_ARM64_REG_PC) == SENTINEL_LR

    call_fn(OV_BASE + syms["hui_xr_map_touch"], [320, 240, 640, 480, OUT_VA, OUT_VA + 4], max_steps=5000)
    assert struct.unpack("<ii", bytes(mu.mem_read(OUT_VA, 8))) == (320, 240)

    call_fn(OV_BASE + syms["hui_xr_map_touch"], [640, 480, 640, 480, OUT_VA, OUT_VA + 4], max_steps=5000)
    assert struct.unpack("<ii", bytes(mu.mem_read(OUT_VA, 8))) == (639, 479)

    call_fn(OV_BASE + syms["hui_xr_map_touch"], [-10, -5, 640, 480, OUT_VA, OUT_VA + 4], max_steps=5000)
    assert struct.unpack("<ii", bytes(mu.mem_read(OUT_VA, 8))) == (0, 0)

    orange_argb = 0xFFF26522
    mu.mem_write(SRC_VA, (struct.pack("<I", orange_argb) * 640) * 480)

    call_fn(OV_BASE + syms["hui_xr_blit_convert"], [SRC_VA, DST_VA, 64, 48, 64, 2], max_steps=40_000_000)
    px_rgba = struct.unpack("<I", bytes(mu.mem_read(DST_VA + (24 * 64 + 32) * 4, 4)))[0]
    assert px_rgba == 0xFF2265F2, f"Expected RGBA8888 0xFF2265F2, got {px_rgba:#010x}"

    call_fn(OV_BASE + syms["hui_xr_blit_convert"], [SRC_VA, DST_VA, 64, 48, 64, 1], max_steps=40_000_000)
    px_4444 = struct.unpack("<H", bytes(mu.mem_read(DST_VA + (24 * 64 + 32) * 2, 2)))[0]
    assert px_4444 == 0xF62F, f"Expected RGBA4444 0xF62F, got {px_4444:#06x}"


def test_overlay_end_to_end(body: BodySpec, ov_bytes: bytes, appfw_bytes: bytes):
    """Emulate REAL compiled libHuiOverlay.so: init -> closed pass-through -> MENU open & 640x480 RGBA4444 blit
    -> MENU close & transparent clear -> live mode sync -> Stock Sony escape hatch -> shutdown."""
    addrs = body.require_addrs()
    e = ELFFile(io.BytesIO(ov_bytes))
    dynsym = e.get_section_by_name(".dynsym")
    syms = {s.name: s["st_value"] for s in dynsym.iter_symbols() if s["st_shndx"] != "SHN_UNDEF" and s.name}

    mu = U.Uc(U.UC_ARCH_ARM64, U.UC_MODE_ARM)
    OV_BASE, APP_BASE, STUB_BASE = 0x40000000, 0x50000000, 0x60000000
    STACK_TOP, SENTINEL_LR = 0x70080000, 0x7FFFF000
    OSD_VA, EV_VA = 0x72000000, 0x73000000

    max_end = max((s["p_vaddr"] + s["p_memsz"] + 0xFFF) & ~0xFFF for s in e.iter_segments() if s["p_type"] == "PT_LOAD")
    mu.mem_map(OV_BASE, max_end)
    for seg in e.iter_segments():
        if seg["p_type"] == "PT_LOAD":
            mu.mem_write(OV_BASE + seg["p_vaddr"], seg.data())

    stub_addrs = {
        "dlsym": STUB_BASE + 0x00,
        "memset": STUB_BASE + 0x10,
        "memcpy": STUB_BASE + 0x20,
        "pthread_mutex_lock": STUB_BASE + 0x30,
        "pthread_mutex_unlock": STUB_BASE + 0x40,
        "pthread_cond_broadcast": STUB_BASE + 0x50,
        "pthread_cond_wait": STUB_BASE + 0x60,
        "GRM_screenGetOnBitmap": STUB_BASE + 0x100,
        "GRM_fbrmLockSwap": STUB_BASE + 0x110,
        "GRM_fbrmUnlockSwap": STUB_BASE + 0x120,
        "GRM_bitmapGetFormat": STUB_BASE + 0x130,
        "GRM_bitmapGetSize": STUB_BASE + 0x140,
        "GRM_bitmapGetRowPixelCount": STUB_BASE + 0x150,
        "GRM_bitmapGetRectangle": STUB_BASE + 0x160,
        "GRM_bitmapWriteLockBits": STUB_BASE + 0x170,
        "GRM_bitmapWriteUnlockBits": STUB_BASE + 0x180,
        "_ZN2ux6gfxeng14GraphicsEngine15sys_getInstanceEv": STUB_BASE + 0x190,
        "_ZNK2ux6gfxeng14GraphicsEngine19getFramebufferWidthEv": STUB_BASE + 0x1A0,
        "_ZNK2ux6gfxeng14GraphicsEngine20getFramebufferHeightEv": STUB_BASE + 0x1B0,
        "_ZN2ux6gfxeng14GraphicsEngine15drawFramebufferEv": STUB_BASE + 0x1C0,
    }
    mu.mem_map(STUB_BASE, 0x10000)
    for off in range(0, 0x400, 4):
        mu.mem_write(STUB_BASE + off, struct.pack("<I", 0xD65F03C0))

    for sec_name in (".rela.dyn", ".rela.plt"):
        sec = e.get_section_by_name(sec_name)
        if not sec:
            continue
        for r in sec.iter_relocations():
            rtype = r["r_info_type"]
            if rtype == 1027:
                mu.mem_write(OV_BASE + r["r_offset"], struct.pack("<Q", OV_BASE + r["r_addend"]))
            elif rtype in (1025, 1026):
                sname = dynsym.get_symbol(r["r_info_sym"]).name
                val = stub_addrs.get(sname, OV_BASE + syms.get(sname, 0))
                mu.mem_write(OV_BASE + r["r_offset"], struct.pack("<Q", val))

    iso = addrs["anchors"].get("get_iso_sensitivity")
    iso_va = parse_int(iso["va"]) if isinstance(iso, dict) and iso.get("va") else None
    pie_va = parse_int(addrs["hooks"]["process_input_event"]["va"])
    sys_mode_va = parse_int(addrs["accessors"]["SYSTEM_MODE"]["va"])
    pages = sorted({va & ~0xFFF for va in (iso_va, pie_va, sys_mode_va) if va is not None})
    for pg in pages:
        mu.mem_map(APP_BASE + pg, 0x1000)
        mu.mem_write(APP_BASE + pg, appfw_bytes[pg:pg + 0x1000])

    mu.mem_map(0x70000000, 0x100000)
    mu.mem_map(SENTINEL_LR, 0x1000)
    mu.mem_map(OSD_VA, 0x100000)
    mu.mem_map(EV_VA, 0x1000)

    DATA_VA = STUB_BASE + 0x8000
    BMP_VA = DATA_VA + 0x100
    mu.mem_write(DATA_VA + 0x00, struct.pack("<I", 4))
    mu.mem_write(BMP_VA + 0xD4, struct.pack("<4h", 0, 0, 640, 480))
    grm_log = []

    def cstr(addr):
        b = bytes(mu.mem_read(addr, 128))
        return b[:b.index(0)].decode("utf8", "replace")

    def ret(val=None):
        if val is not None:
            mu.reg_write(A.UC_ARM64_REG_X0, val & 0xFFFFFFFFFFFFFFFF)
        mu.reg_write(A.UC_ARM64_REG_PC, mu.reg_read(A.UC_ARM64_REG_X30))

    def on_code(m, addr, size, _):
        if addr == APP_BASE + sys_mode_va:
            ret(DATA_VA + 0x00)
        elif addr == stub_addrs["dlsym"]:
            ret(stub_addrs.get(cstr(m.reg_read(A.UC_ARM64_REG_X1)), 0))
        elif addr == stub_addrs["memset"]:
            dst, ch, n = m.reg_read(A.UC_ARM64_REG_X0), m.reg_read(A.UC_ARM64_REG_X1) & 0xFF, m.reg_read(A.UC_ARM64_REG_X2)
            if n:
                m.mem_write(dst, bytes([ch]) * n)
            ret(dst)
        elif addr == stub_addrs["memcpy"]:
            dst, src, n = m.reg_read(A.UC_ARM64_REG_X0), m.reg_read(A.UC_ARM64_REG_X1), m.reg_read(A.UC_ARM64_REG_X2)
            if n:
                m.mem_write(dst, bytes(m.mem_read(src, n)))
            ret(dst)
        elif addr in (
            stub_addrs["pthread_mutex_lock"],
            stub_addrs["pthread_mutex_unlock"],
            stub_addrs["pthread_cond_broadcast"],
            stub_addrs["pthread_cond_wait"],
        ):
            ret(0)
        elif addr == stub_addrs["GRM_screenGetOnBitmap"]:
            m.mem_write(m.reg_read(A.UC_ARM64_REG_X0), struct.pack("<Q", BMP_VA))
            ret(0)
        elif addr == stub_addrs["GRM_fbrmLockSwap"]:
            grm_log.append("lock_swap"); ret(0)
        elif addr == stub_addrs["GRM_fbrmUnlockSwap"]:
            grm_log.append("unlock_swap"); ret(0)
        elif addr == stub_addrs["GRM_bitmapGetFormat"]:
            m.mem_write(m.reg_read(A.UC_ARM64_REG_X1), struct.pack("<Q", 1 | (0xA5A5A5A5 << 32)))
            ret(0)
        elif addr == stub_addrs["GRM_bitmapGetSize"]:
            m.mem_write(m.reg_read(A.UC_ARM64_REG_X1), struct.pack("<Q", 640 * 480 * 2))
            ret(0)
        elif addr == stub_addrs["GRM_bitmapGetRowPixelCount"]:
            m.mem_write(m.reg_read(A.UC_ARM64_REG_X1), struct.pack("<h", 640))
            ret(0)
        elif addr == stub_addrs["GRM_bitmapGetRectangle"]:
            m.mem_write(m.reg_read(A.UC_ARM64_REG_X1), struct.pack("<Q", BMP_VA + 0xD4))
            ret(0)
        elif addr == stub_addrs["GRM_bitmapWriteLockBits"]:
            grm_log.append("wlock")
            m.mem_write(m.reg_read(A.UC_ARM64_REG_X2), struct.pack("<Q", OSD_VA))
            ret(0)
        elif addr == stub_addrs["GRM_bitmapWriteUnlockBits"]:
            grm_log.append("wunlock"); ret(0)
        elif addr == stub_addrs["_ZN2ux6gfxeng14GraphicsEngine15sys_getInstanceEv"]:
            ret(DATA_VA + 0x200)
        elif addr == stub_addrs["_ZNK2ux6gfxeng14GraphicsEngine19getFramebufferWidthEv"]:
            ret(640)
        elif addr == stub_addrs["_ZNK2ux6gfxeng14GraphicsEngine20getFramebufferHeightEv"]:
            ret(480)
        elif addr == stub_addrs["_ZN2ux6gfxeng14GraphicsEngine15drawFramebufferEv"]:
            grm_log.append("draw_fb"); ret(0)

    map_end = (body.cave_end() + 0xFFF) & ~0xFFF
    mu.hook_add(U.UC_HOOK_CODE, on_code, None, APP_BASE, APP_BASE + map_end)
    mu.hook_add(U.UC_HOOK_CODE, on_code, None, STUB_BASE, STUB_BASE + 0x400)

    def call(fn_name, args, max_steps=120_000_000):
        mu.reg_write(A.UC_ARM64_REG_SP, STACK_TOP)
        mu.reg_write(A.UC_ARM64_REG_X30, SENTINEL_LR)
        for i, v in enumerate(args):
            mu.reg_write(getattr(A, f"UC_ARM64_REG_X{i}"), v & 0xFFFFFFFFFFFFFFFF)
        mu.emu_start(OV_BASE + syms[fn_name], SENTINEL_LR, count=max_steps)
        assert mu.reg_read(A.UC_ARM64_REG_PC) == SENTINEL_LR, f"{fn_name} did not return"
        return mu.reg_read(A.UC_ARM64_REG_X0)

    def send_ev(ev_id, tx=0, ty=0):
        buf = bytearray(0x178)
        struct.pack_into("<I", buf, 0x08, ev_id)
        struct.pack_into("<ii", buf, 0x20, tx, ty)
        mu.mem_write(EV_VA, bytes(buf))
        return call("hui_xr_on_input_event", [EV_VA])

    EV_MENU = ev_id_of(addrs, "EV_KEY_MENU_ON")
    EV_MENU_LONG = ev_id_of(addrs, "EV_KEY_MENU_LONG") if "EV_KEY_MENU_LONG" in addrs["events"] else None
    EV_FRONT_CW = ev_id_of(addrs, "EV_FRONT_DIAL_RIGHT")

    call("hui_xr_init", [APP_BASE])
    assert send_ev(EV_FRONT_CW) == 0 and not grm_log

    assert send_ev(EV_MENU) == 1
    assert grm_log == ["lock_swap", "wlock", "wunlock", "unlock_swap", "draw_fb"], grm_log
    assert any(b != 0 for b in bytes(mu.mem_read(OSD_VA, 640 * 480 * 2)))

    grm_log.clear()
    assert send_ev(EV_MENU) == 1
    assert grm_log == ["lock_swap", "wlock", "wunlock", "unlock_swap", "draw_fb"], grm_log
    assert not any(bytes(mu.mem_read(OSD_VA, 640 * 480 * 2)))

    assert send_ev(EV_FRONT_CW) == 0

    mu.mem_write(DATA_VA + 0x00, struct.pack("<I", 3))
    grm_log.clear()
    assert send_ev(EV_MENU) == 1
    assert any(b != 0 for b in bytes(mu.mem_read(OSD_VA, 640 * 480 * 2)))

    # Stock Sony MENU escape hatch (on bodies with dedicated MENU_LONG event)
    if EV_MENU_LONG is not None:
        grm_log.clear()
        assert send_ev(EV_MENU_LONG) == 1
        assert not any(bytes(mu.mem_read(OSD_VA, 640 * 480 * 2)))
        grm_log.clear()
        assert send_ev(EV_MENU) == 0 and not grm_log
        assert send_ev(EV_MENU) == 0 and not grm_log
        assert send_ev(EV_MENU) == 1 and grm_log == ["lock_swap", "wlock", "wunlock", "unlock_swap", "draw_fb"]
        assert send_ev(EV_MENU) == 1
    else:
        assert send_ev(EV_MENU) == 1

    call("hui_xr_shutdown", [])


def test_overlay_live_camera_bridge(body: BodySpec, ov_bytes: bytes, appfw_bytes: bytes, libobj_bytes: bytes):
    """[13/13] Real libHuiOverlay.so with libObj.so internal grm_present active:
    verifies live model_data read-sync (real 5-insn accessors) and live 0-Backup_write*
    model_api / VDF / CP-OSD setter dispatch for this body."""
    addrs = body.require_addrs()
    e = ELFFile(io.BytesIO(ov_bytes))
    dynsym = e.get_section_by_name(".dynsym")
    syms = {s.name: s["st_value"] for s in dynsym.iter_symbols() if s["st_shndx"] != "SHN_UNDEF"}

    mu = U.Uc(U.UC_ARCH_ARM64, U.UC_MODE_ARM)
    OV_BASE, APP_BASE, OBJ_BASE, STUB_BASE = 0x40000000, 0x50000000, 0x62000000, 0x60000000
    OSD_VA, EV_VA, STACK_TOP, SENTINEL_LR = 0x68000000, 0x69000000, 0x70080000, 0x7FFFF000

    max_end = max((s["p_vaddr"] + s["p_memsz"] + 0xFFF) & ~0xFFF for s in e.iter_segments() if s["p_type"] == "PT_LOAD")
    mu.mem_map(OV_BASE, max_end)
    for s in e.iter_segments():
        if s["p_type"] == "PT_LOAD":
            mu.mem_write(OV_BASE + s["p_vaddr"], s.data())

    # Map real libObj.so pages covering GRM_screenGetOnBitmap & internal GRM functions
    libobj_info = addrs["libobj"]
    grm_get_bmp_va = parse_int(libobj_info["dynsyms"]["GRM_screenGetOnBitmap"])
    grm_sing_va = parse_int(libobj_info["internal"]["grm_singleton"]["va"])
    grm_freeze_va = parse_int(libobj_info["internal"]["grm_set_freeze"]["va"])
    grm_vis_va = parse_int(libobj_info["internal"]["grm_set_visible"]["va"])
    grm_pres_va = parse_int(libobj_info["internal"]["grm_present"]["va"])
    obj_pages = sorted({va & ~0xFFF for va in (grm_get_bmp_va, grm_sing_va, grm_freeze_va, grm_vis_va, grm_pres_va)})
    for pg in obj_pages:
        mu.mem_map(OBJ_BASE + pg, 0x1000)
        mu.mem_write(OBJ_BASE + pg, libobj_bytes[pg:pg + 0x1000])

    stub_addrs = {
        "dlsym": STUB_BASE + 0x00,
        "memset": STUB_BASE + 0x10,
        "memcpy": STUB_BASE + 0x20,
        "pthread_mutex_lock": STUB_BASE + 0x30,
        "pthread_mutex_unlock": STUB_BASE + 0x40,
        "pthread_cond_broadcast": STUB_BASE + 0x50,
        "pthread_cond_wait": STUB_BASE + 0x60,
        "GRM_screenGetOnBitmap": OBJ_BASE + grm_get_bmp_va,
        "GRM_fbrmLockSwap": STUB_BASE + 0x110,
        "GRM_fbrmUnlockSwap": STUB_BASE + 0x120,
        "GRM_bitmapGetFormat": STUB_BASE + 0x130,
        "GRM_bitmapGetSize": STUB_BASE + 0x140,
        "GRM_bitmapGetRowPixelCount": STUB_BASE + 0x150,
        "GRM_bitmapGetRectangle": STUB_BASE + 0x160,
        "GRM_bitmapWriteLockBits": STUB_BASE + 0x170,
        "GRM_bitmapWriteUnlockBits": STUB_BASE + 0x180,
        "_ZN2ux6gfxeng14GraphicsEngine15sys_getInstanceEv": STUB_BASE + 0x190,
        "_ZNK2ux6gfxeng14GraphicsEngine19getFramebufferWidthEv": STUB_BASE + 0x1A0,
        "_ZNK2ux6gfxeng14GraphicsEngine20getFramebufferHeightEv": STUB_BASE + 0x1B0,
        "_ZN2ux6gfxeng14GraphicsEngine15drawFramebufferEv": STUB_BASE + 0x1C0,
    }
    mu.mem_map(STUB_BASE, 0x10000)
    for off in range(0, 0x400, 4):
        mu.mem_write(STUB_BASE + off, struct.pack("<I", 0xD65F03C0))

    for sec_name in (".rela.dyn", ".rela.plt"):
        sec = e.get_section_by_name(sec_name)
        if not sec:
            continue
        for r in sec.iter_relocations():
            rtype = r["r_info_type"]
            if rtype == 1027:
                mu.mem_write(OV_BASE + r["r_offset"], struct.pack("<Q", OV_BASE + r["r_addend"]))
            elif rtype in (1025, 1026):
                sname = dynsym.get_symbol(r["r_info_sym"]).name
                val = stub_addrs.get(sname, OV_BASE + syms.get(sname, 0))
                mu.mem_write(OV_BASE + r["r_offset"], struct.pack("<Q", val))

    # Map all real appFw.so pages for guards, osd_sender, pure accessors, and setters
    anchors = addrs["anchors"]
    acc_map = addrs["accessors"]
    set_map = addrs["setters"]

    osd_get_va = parse_int(anchors["osd_sender_get_inst"]["va"])
    osd_hide_va = parse_int(anchors["osd_sender_hide_cp"]["va"])
    model_api_sing = parse_int(anchors["model_api_singleton"])
    model_data_base = parse_int(anchors["model_data_base"])

    app_vas = [osd_get_va, osd_hide_va, parse_int(addrs["hooks"]["process_input_event"]["va"])]
    iso = anchors.get("get_iso_sensitivity")
    if isinstance(iso, dict) and iso.get("va"):
        app_vas.append(parse_int(iso["va"]))
    for rec in acc_map.values():
        app_vas.append(parse_int(rec["va"]))
    for rec in set_map.values():
        app_vas.append(parse_int(rec["va"]))

    for pg in sorted({va & ~0xFFF for va in app_vas}):
        mu.mem_map(APP_BASE + pg, 0x1000)
        mu.mem_write(APP_BASE + pg, appfw_bytes[pg:pg + 0x1000])

    # Map BSS covering model_api_singleton + model_data_base + every accessor target_va
    target_vas = [model_api_sing, model_data_base] + [parse_int(r["target_va"]) for r in acc_map.values()]
    bss_lo = min(target_vas) & ~0xFFF
    bss_hi = ((max(target_vas) + 0x1000) + 0xFFF) & ~0xFFF
    mu.mem_map(APP_BASE + bss_lo, bss_hi - bss_lo)

    def write_acc(name: str, data: bytes):
        if name in acc_map:
            mu.mem_write(APP_BASE + parse_int(acc_map[name]["target_va"]), data)

    write_acc("SYSTEM_MODE", struct.pack("<I", 4))          # STILL
    write_acc("BATTERY", struct.pack("<I", 88))             # 88%
    write_acc("F_NUMBER", struct.pack("<H", 280))           # f/2.8
    write_acc("F_NUM_MIN", struct.pack("<H", 200))          # f/2.0
    write_acc("F_NUM_MAX", struct.pack("<H", 1600))         # f/16
    write_acc("SHUTTER_SPD", struct.pack("<2I", 1, 1000))   # 1/1000s
    write_acc("WB_TEMP_IDX", struct.pack("<I", 30))         # 5500K
    write_acc("LCD_BRIGHT", struct.pack("<I", 2))           # +2
    write_acc("NORM_FOCUS_POS", struct.pack("<H", 32768))   # 0x8000
    write_acc("HISTOGRAM_YRGB", bytes([(i % 64) + 10 for i in range(256)]))

    mu.mem_map(0x70000000, 0x100000)
    mu.mem_map(SENTINEL_LR, 0x1000)
    mu.mem_map(OSD_VA, 0x100000)
    mu.mem_map(EV_VA, 0x1000)
    DATA_VA = STUB_BASE + 0x8000
    BMP_VA = DATA_VA + 0x100
    mu.mem_write(BMP_VA + 0xD4, struct.pack("<4h", 0, 0, 640, 480))

    SETTER_NAMES = {
        "API_SET_SHUT_DRIVE": "shut_drive",
        "API_SET_IRIS_DRIVE": "iris_drive",
        "API_ISO_NEXT": "iso_next",
        "API_ISO_PREV": "iso_prev",
        "API_EV_NEXT": "ev_next",
        "API_EV_PREV": "ev_prev",
        "API_WB_NEXT": "wb_next",
        "API_WB_PREV": "wb_prev",
        "API_SET_WB_TEMP": "wb_temp",
        "API_SET_WB_AB": "wb_ab",
        "API_SET_WB_GM": "wb_gm",
        "API_AF_AREA_NEXT": "af_area_next",
        "API_AF_AREA_PREV": "af_area_prev",
        "API_CREATIVE_LOOK_NEXT": "cl_next",
        "API_CREATIVE_LOOK_PREV": "cl_prev",
        "API_TOGGLE_SILENT": "toggle_silent",
        "API_TOGGLE_STEADY_STILL": "toggle_ss_still",
        "API_TOGGLE_STEADY_MOVIE": "toggle_ss_movie",
        "API_TOGGLE_PEAKING": "toggle_peaking",
        "API_SET_NORM_ABS_FOCUS": "norm_abs_focus",
        "API_SET_PRESET_FOCUS": "set_preset_focus",
        "API_LOAD_PRESET_FOCUS": "load_preset_focus",
        "API_FOCUS_MAG_X3X6": "focus_mag_on",
        "API_FOCUS_MAG_OFF": "focus_mag_off",
        "API_SET_COMPRAW_NR_MODE": "compraw_nr_mode",
        "API_SET_COMPRAW_NR_NUM": "compraw_nr_num",
        "API_SET_COMPRAW_HDR_MODE": "compraw_hdr_mode",
        "API_SET_PX_SHIFT": "px_shift",
        "API_START_FOCUS_BRACKET": "start_focus_brk",
        "API_CANCEL_FOCUS_BRACKET": "cancel_focus_brk",
        "API_HOLD_SPOT_BOOST": "spot_boost",
    }
    setters = {
        APP_BASE + parse_int(set_map[k]["va"]): alias
        for k, alias in SETTER_NAMES.items()
        if k in set_map
    }
    lcd_step_addrs = {}
    if "INC_LCD_BRIGHT" in set_map:
        lcd_step_addrs[APP_BASE + parse_int(set_map["INC_LCD_BRIGHT"]["va"])] = "inc_lcd_bright"
    if "DEC_LCD_BRIGHT" in set_map:
        lcd_step_addrs[APP_BASE + parse_int(set_map["DEC_LCD_BRIGHT"]["va"])] = "dec_lcd_bright"

    vdf_addrs = {}
    for k, alias in (
        ("VDF_SET_OSD_ALPHA", "vdf_osd_alpha"),
        ("VDF_SET_PANEL_COLOR", "vdf_panel_color"),
        ("VDF_SET_PANEL_COLOR_TEMP", "vdf_panel_temp"),
    ):
        if k in set_map:
            vdf_addrs[APP_BASE + parse_int(set_map[k]["va"])] = alias

    api_calls = []
    vdf_calls = []
    cp_osd_calls = []
    OSD_SENDER_OBJ = DATA_VA + 0x400

    def s32(v):
        v &= 0xFFFFFFFF
        return v - 0x100000000 if v >= 0x80000000 else v

    def cstr(addr):
        b = bytes(mu.mem_read(addr, 128))
        return b[:b.index(0)].decode("utf8", "replace")

    def ret(val=None):
        if val is not None:
            mu.reg_write(A.UC_ARM64_REG_X0, val & 0xFFFFFFFFFFFFFFFF)
        mu.reg_write(A.UC_ARM64_REG_PC, mu.reg_read(A.UC_ARM64_REG_X30))

    def on_code(m, addr, size, _):
        if addr in setters:
            x0 = m.reg_read(A.UC_ARM64_REG_X0)
            singleton = struct.unpack("<Q", bytes(m.mem_read(x0, 8)))[0]
            assert singleton == APP_BASE + model_api_sing, f"Bad model_api singleton: {singleton:#x}"
            nm = setters[addr]
            w1 = s32(m.reg_read(A.UC_ARM64_REG_X1))
            if nm == "shut_drive":
                api_calls.append((nm, w1, s32(m.reg_read(A.UC_ARM64_REG_X2))))
            else:
                api_calls.append((nm, w1))
            ret(0)
        elif addr in lcd_step_addrs:
            assert m.reg_read(A.UC_ARM64_REG_X0) == 0, "inc/dec lcd_bright expects NULL x0"
            api_calls.append((lcd_step_addrs[addr],))
            ret(0)
        elif addr in vdf_addrs:
            nm = vdf_addrs[addr]
            x0, x1 = m.reg_read(A.UC_ARM64_REG_X0), m.reg_read(A.UC_ARM64_REG_X1)
            val = struct.unpack("<I", bytes(m.mem_read(x0, 4)))[0] if nm == "vdf_panel_temp" else bytes(m.mem_read(x0, 1))[0]
            m.mem_write(x1, struct.pack("<I", 0))
            vdf_calls.append((nm, val))
            ret(0)
        elif addr == APP_BASE + osd_get_va:
            ret(OSD_SENDER_OBJ)
        elif addr == APP_BASE + osd_hide_va:
            assert m.reg_read(A.UC_ARM64_REG_X0) == OSD_SENDER_OBJ, "Bad osd_transfer_sender singleton"
            cp_osd_calls.append(s32(m.reg_read(A.UC_ARM64_REG_X1)))
            ret(0)
        elif addr == OBJ_BASE + grm_get_bmp_va:
            m.mem_write(m.reg_read(A.UC_ARM64_REG_X0), struct.pack("<Q", BMP_VA)); ret(0)
        elif addr == OBJ_BASE + grm_sing_va:
            ret(DATA_VA + 0x300)
        elif addr in (OBJ_BASE + grm_freeze_va, OBJ_BASE + grm_vis_va, OBJ_BASE + grm_pres_va):
            ret(0)
        elif addr == stub_addrs["dlsym"]:
            ret(stub_addrs.get(cstr(m.reg_read(A.UC_ARM64_REG_X1)), 0))
        elif addr == stub_addrs["memset"]:
            dst, ch, n = m.reg_read(A.UC_ARM64_REG_X0), m.reg_read(A.UC_ARM64_REG_X1) & 0xFF, m.reg_read(A.UC_ARM64_REG_X2)
            if n: m.mem_write(dst, bytes([ch]) * n)
            ret(dst)
        elif addr == stub_addrs["memcpy"]:
            dst, src, n = m.reg_read(A.UC_ARM64_REG_X0), m.reg_read(A.UC_ARM64_REG_X1), m.reg_read(A.UC_ARM64_REG_X2)
            if n: m.mem_write(dst, bytes(m.mem_read(src, n)))
            ret(dst)
        elif addr in (
            stub_addrs["pthread_mutex_lock"],
            stub_addrs["pthread_mutex_unlock"],
            stub_addrs["pthread_cond_broadcast"],
            stub_addrs["pthread_cond_wait"],
        ):
            ret(0)
        elif addr in (stub_addrs["GRM_fbrmLockSwap"], stub_addrs["GRM_fbrmUnlockSwap"], stub_addrs["GRM_bitmapWriteUnlockBits"],
                      stub_addrs["_ZN2ux6gfxeng14GraphicsEngine15drawFramebufferEv"]):
            ret(0)
        elif addr == stub_addrs["GRM_bitmapGetFormat"]:
            m.mem_write(m.reg_read(A.UC_ARM64_REG_X1), struct.pack("<I", 1)); ret(0)
        elif addr == stub_addrs["GRM_bitmapGetSize"]:
            m.mem_write(m.reg_read(A.UC_ARM64_REG_X1), struct.pack("<Q", 640 * 480 * 2)); ret(0)
        elif addr == stub_addrs["GRM_bitmapGetRowPixelCount"]:
            m.mem_write(m.reg_read(A.UC_ARM64_REG_X1), struct.pack("<h", 640)); ret(0)
        elif addr == stub_addrs["GRM_bitmapGetRectangle"]:
            m.mem_write(m.reg_read(A.UC_ARM64_REG_X1), struct.pack("<Q", BMP_VA + 0xD4)); ret(0)
        elif addr == stub_addrs["GRM_bitmapWriteLockBits"]:
            m.mem_write(m.reg_read(A.UC_ARM64_REG_X2), struct.pack("<Q", OSD_VA)); ret(0)
        elif addr == stub_addrs["_ZN2ux6gfxeng14GraphicsEngine15sys_getInstanceEv"]:
            ret(DATA_VA + 0x200)
        elif addr == stub_addrs["_ZNK2ux6gfxeng14GraphicsEngine19getFramebufferWidthEv"]:
            ret(640)
        elif addr == stub_addrs["_ZNK2ux6gfxeng14GraphicsEngine20getFramebufferHeightEv"]:
            ret(480)

    def on_intr(m, intno, _):
        nr = m.reg_read(A.UC_ARM64_REG_X8)
        if nr == 113:  # clock_gettime
            m.mem_write(m.reg_read(A.UC_ARM64_REG_X1), struct.pack("<QQ", 10, 0))
            m.reg_write(A.UC_ARM64_REG_X0, 0)
        else:
            m.reg_write(A.UC_ARM64_REG_X0, (-1) & 0xFFFFFFFFFFFFFFFF)

    # Hook every intercepted address precisely (so real 5-insn accessors run natively at full speed!)
    intercept_addrs = sorted(
        list(setters.keys())
        + list(lcd_step_addrs.keys())
        + list(vdf_addrs.keys())
        + [APP_BASE + osd_get_va, APP_BASE + osd_hide_va]
    )
    for pg in sorted({a & ~0xFFF for a in intercept_addrs}):
        mu.hook_add(U.UC_HOOK_CODE, on_code, None, pg, pg + 0x1000)
    mu.hook_add(U.UC_HOOK_CODE, on_code, None, OBJ_BASE + min(obj_pages), OBJ_BASE + max(obj_pages) + 0x1000)
    mu.hook_add(U.UC_HOOK_CODE, on_code, None, STUB_BASE, STUB_BASE + 0x400)
    mu.hook_add(U.UC_HOOK_INTR, on_intr)

    def call(fn_name, args, max_steps=120_000_000):
        mu.reg_write(A.UC_ARM64_REG_SP, STACK_TOP)
        mu.reg_write(A.UC_ARM64_REG_X30, SENTINEL_LR)
        for i, v in enumerate(args):
            mu.reg_write(getattr(A, f"UC_ARM64_REG_X{i}"), v & 0xFFFFFFFFFFFFFFFF)
        mu.emu_start(OV_BASE + syms[fn_name], SENTINEL_LR, count=max_steps)
        assert mu.reg_read(A.UC_ARM64_REG_PC) == SENTINEL_LR, f"{fn_name} did not return"
        return mu.reg_read(A.UC_ARM64_REG_X0)

    def send_ev(ev_id):
        buf = bytearray(0x178)
        struct.pack_into("<I", buf, 0x08, ev_id)
        mu.mem_write(EV_VA, bytes(buf))
        return call("hui_xr_on_input_event", [EV_VA])

    def tap(x, y):
        call("hui_xr_on_touch", [0, x, y, 1])
        call("hui_xr_on_touch", [0, x, y, 0])

    EV_MENU = ev_id_of(addrs, "EV_KEY_MENU_ON")
    EV_RIGHT = ev_id_of(addrs, "EV_KEY_RIGHT_ON")
    EV_LEFT = ev_id_of(addrs, "EV_KEY_LEFT_ON")
    EV_DOWN = ev_id_of(addrs, "EV_KEY_DOWN_ON")
    EV_ENTER = ev_id_of(addrs, "EV_KEY_ENTER_ON")
    EV_DELETE = ev_id_of(addrs, "EV_KEY_DELETE_ON")
    EV_FRONT_CW = ev_id_of(addrs, "EV_FRONT_DIAL_RIGHT")
    EV_FRONT_CCW = ev_id_of(addrs, "EV_FRONT_DIAL_LEFT")
    EV_C1 = ev_id_of(addrs, "EV_KEY_C1_ON")
    EV_C4 = ev_id_of(addrs, "EV_KEY_C4_ON")

    call("hui_xr_init", [APP_BASE])
    assert send_ev(EV_MENU) == 1
    assert not api_calls, f"Opening HUI must not invoke setters: {api_calls}"
    assert cp_osd_calls == [1], f"Opening HUI must hide CP widgets: {cp_osd_calls}"

    # Tile 0 (Shutter)
    assert send_ev(EV_FRONT_CW) == 1
    assert api_calls == [("shut_drive", 1, 0)], f"Unexpected Shutter calls: {api_calls}"

    # Tile 1 (Aperture) + L2 coalesced touch drag
    api_calls.clear()
    assert send_ev(EV_RIGHT) == 1
    assert send_ev(EV_FRONT_CW) == 1
    assert api_calls == [("iris_drive", 1)], f"Unexpected Aperture calls: {api_calls}"
    api_calls.clear()
    assert send_ev(EV_ENTER) == 1
    call("hui_xr_on_touch", [0, 320, 260, 1])
    call("hui_xr_on_touch", [0, 280, 260, 2])
    call("hui_xr_on_touch", [0, 220, 260, 2])
    call("hui_xr_on_touch", [0, 140, 260, 2])
    assert not api_calls, f"Aperture drag must NOT hammer iris_drive mid-drag: {api_calls}"
    call("hui_xr_on_touch", [0, 140, 260, 0])
    assert api_calls == [("iris_drive", 5)], f"Expected single coalesced iris_drive(+5), got: {api_calls}"
    assert send_ev(EV_DELETE) == 1

    # Tile 2 (ISO)
    api_calls.clear()
    assert send_ev(EV_RIGHT) == 1
    assert send_ev(EV_ENTER) == 1
    assert send_ev(EV_FRONT_CW) == 1
    assert send_ev(EV_FRONT_CCW) == 1
    assert api_calls == [("iso_next", 1), ("iso_prev", -1)], f"Unexpected ISO calls: {api_calls}"

    # Tile 3 (EV)
    api_calls.clear()
    assert send_ev(EV_DELETE) == 1
    assert send_ev(EV_DOWN) == 1
    assert send_ev(EV_LEFT) == 1
    assert send_ev(EV_LEFT) == 1
    assert send_ev(EV_ENTER) == 1
    assert send_ev(EV_FRONT_CW) == 1
    assert send_ev(EV_FRONT_CCW) == 1
    assert api_calls == [("ev_next", 1), ("ev_prev", -1)], f"Unexpected EV calls: {api_calls}"

    # Tile 4 (WB)
    api_calls.clear()
    assert send_ev(EV_DELETE) == 1
    assert send_ev(EV_RIGHT) == 1
    assert send_ev(EV_FRONT_CW) == 1
    assert send_ev(EV_FRONT_CCW) == 1
    assert api_calls == [("wb_temp", 5600), ("wb_temp", 5500)], f"Unexpected WB calls: {api_calls}"

    # SYSTEM tab -> Brightness + L3 Display Pro (VDF OSD alpha)
    api_calls.clear()
    assert send_ev(EV_C4) == 1
    assert send_ev(EV_ENTER) == 1
    assert send_ev(EV_FRONT_CW) == 1
    assert api_calls == [("inc_lcd_bright",)], f"Unexpected LCD brightness calls: {api_calls}"
    tap(512, 28)
    vdf_calls.clear()
    # Row 0 is UI Style (HUI_SET_THEME); Row 1 is Live-View Overlay (HUI_SET_OSD_ALPHA)
    assert send_ev(EV_DOWN) == 1
    assert send_ev(EV_ENTER) == 1
    assert vdf_calls == [("vdf_osd_alpha", 80)], f"OSD alpha VDF not called: {vdf_calls}"

    vdf_calls.clear()
    cp_osd_calls.clear()
    assert send_ev(EV_MENU) == 1
    assert cp_osd_calls == [0], f"Closing HUI must restore CP widgets: {cp_osd_calls}"
    assert vdf_calls == [("vdf_osd_alpha", 100)], f"Close did not restore stock OSD alpha: {vdf_calls}"

    vdf_calls.clear()
    cp_osd_calls.clear()
    assert send_ev(EV_MENU) == 1
    assert cp_osd_calls == [1], f"Re-opening HUI must re-hide CP widgets: {cp_osd_calls}"
    assert vdf_calls == [("vdf_osd_alpha", 80)], f"Re-open did not re-apply OSD alpha: {vdf_calls}"

    # FOCUS tab -> Peaking -> L3 MF Assists (Cine Focus Pull)
    assert send_ev(EV_C1) == 1
    assert send_ev(EV_DOWN) == 1
    assert send_ev(EV_RIGHT) == 1
    assert send_ev(EV_ENTER) == 1
    tap(512, 28)
    api_calls.clear()
    assert send_ev(EV_ENTER) == 1
    assert send_ev(EV_ENTER) == 1
    assert send_ev(EV_ENTER) == 1
    assert send_ev(EV_ENTER) == 1
    expected_fp = []
    if "API_SET_PRESET_FOCUS" in set_map:
        expected_fp.append(("set_preset_focus", 0))
    if "API_LOAD_PRESET_FOCUS" in set_map:
        expected_fp.append(("load_preset_focus", 0))
    if "API_SET_NORM_ABS_FOCUS" in set_map:
        expected_fp.append(("norm_abs_focus", 0xFFFF))
    if "API_START_FOCUS_BRACKET" in set_map:
        expected_fp.append(("start_focus_brk", 1))
    assert api_calls == expected_fp, f"Unexpected Cine Focus Pull calls: {api_calls} != {expected_fp}"

    vdf_calls.clear()
    cp_osd_calls.clear()
    call("hui_xr_shutdown", [])
    assert cp_osd_calls == [0], f"Shutdown must restore CP widgets: {cp_osd_calls}"
    assert vdf_calls == [("vdf_osd_alpha", 100)], f"Shutdown did not restore stock OSD alpha: {vdf_calls}"


def run_for_body(body_id: str) -> None:
    body = load_body(body_id)
    addrs = body.require_addrs()
    pins = body.load_pins(verify_files=True)

    appfw_p = body.appfw_path()
    libobj_p = body.libobj_path()
    if not appfw_p.is_file() or not libobj_p.is_file():
        raise SystemExit(
            f"Missing extracted firmware for {body.id} at {appfw_p.parent}. "
            f"Set {body.meta.get('firmware_env', 'HUI_FW_ROOT')} to run Unicorn emulation."
        )

    print(f"\n=== Unicorn ARM64 Emulation: {body.id} ({body.name}, fw {body.firmware}) ===")
    appfw = appfw_p.read_bytes()
    libobj = libobj_p.read_bytes()
    ins_so = (body.build_dir / pins["install"]["file"]).read_bytes()
    pb_so = (body.build_dir / pins["putback"]["file"]).read_bytes()
    ov_so = (body.build_dir / pins["overlay"]["file"]).read_bytes()
    stage_files = [body.build_dir / s["file"] for s in pins["stages"]]
    assert stage_files, f"Missing stage binaries for {body.id}"

    # 1. Static safety & ELF checks
    checks = [("install", ins_so, 51200), ("putback", pb_so, 51200), ("overlay", ov_so, None)]
    checks += [(p.name, p.read_bytes(), 51200) for p in stage_files]
    for name, b, lim in checks:
        for tok in FORBIDDEN_TOKENS:
            assert tok not in b, f"Forbidden token {tok!r} in {name}"
        if lim:
            assert len(b) < lim, f"{name} too large: {len(b)} >= {lim}"
            e = ELFFile(io.BytesIO(b))
            dynsym = e.get_section_by_name(".dynsym")
            if dynsym:
                undefs = [s.name for s in dynsym.iter_symbols() if s["st_shndx"] == "SHN_UNDEF" and s.name]
                assert not undefs, f"{name} must have zero imports: {undefs}"
    print(f"[1/13] PASS static safety audit ({len(stage_files)} stagers + install/putback < 50 KB, 0 imports, 0 forbidden tokens)")

    # 2. Stock appFw.so check
    emu = AppFwEmu(body, appfw)
    assert struct.unpack_from("<I", appfw, emu.hook_va)[0] == emu.hook_stock
    assert not any(appfw[emu.cave_va:emu.cave_va + CAVE_TOTAL_BYTES])
    print(f"[2/13] PASS stock {body.tag} appFw.so hook & {CAVE_TOTAL_BYTES}-byte zero cave verified")

    # 3. Stage all chunks -> SHA-256 verify -> install
    for idx, sp in enumerate(stage_files):
        stxt, slog = emu.run_ctl(sp.read_bytes())
        assert f"DONE: staged chunk {idx}/{len(stage_files)}" in stxt and not slog, stxt
    assert bytes(emu.ramdisk["/tmp_wbshd/libHuiOverlay.so.staging"]) == ov_so
    txt, log = emu.run_ctl(ins_so)
    assert "DONE: HUI trampoline, input hook, and 3 raw touch hooks installed in RAM" in txt, txt
    ov_sha8 = hashlib.sha256(ov_so).hexdigest()[:8]
    assert f"/tmp_wbshd/libHuiOverlay_{body.id}_{ov_sha8}.so" in emu.ramdisk
    assert "/tmp_wbshd/libHuiOverlay.so.staging" not in emu.ramdisk
    assert len(log) == 5 and log[0][0] == emu.cave_va and log[1][0] == emu.hook_va, f"Wrong apply order: {log}"
    assert [w[0] for w in log[2:]] == [emu.tp_va, emu.tm_va, emu.tr_va], f"Wrong touch hooks: {log}"
    assert emu.init_called_with == emu.APP_BASE
    assert struct.unpack_from("<I", emu.pages[emu.hook_va & ~0xFFF], emu.hook_va & 0xFFF)[0] == emu.hook_branch
    print(f"[3/13] PASS {len(stage_files)}-chunk staging + SHA-256 verify + install (cave FIRST, 4 hooks SECOND)")

    # 4. Install idempotency
    txt2, log2 = emu.run_ctl(ins_so)
    assert "NOTHING TO DO" in txt2 and not log2
    print("[4/13] PASS re-install idempotency: NOTHING TO DO, 0 writes")

    # 5. Live 256-byte cave trampoline execution
    EV_MENU = ev_id_of(addrs, "EV_KEY_MENU_ON")
    EV_FRONT_CW = ev_id_of(addrs, "EV_FRONT_DIAL_RIGHT")
    EV_RIGHT = ev_id_of(addrs, "EV_KEY_RIGHT_ON")
    EV_TOUCH_PRESS = ev_id_of(addrs, "EV_TOUCH_PRESS")
    NOOP_EV = ev_id_of(addrs, "EV_NOOP_NOT_SET")
    hui_open = [False]

    def mock_hui(cid, cx, cy):
        if cid == EV_MENU:
            hui_open[0] = not hui_open[0]
            return 1
        return 1 if hui_open[0] else 0

    out_ev, rec = emu.exec_hook(EV_FRONT_CW, py_handler=mock_hui, open_flag=hui_open[0])
    assert out_ev == EV_FRONT_CW and rec == []
    out_ev, rec = emu.exec_hook(EV_MENU, py_handler=mock_hui, open_flag=hui_open[0])
    assert out_ev == NOOP_EV and hui_open[0] is True
    out_ev, rec = emu.exec_hook(EV_TOUCH_PRESS, tx=200, ty=180, py_handler=mock_hui, open_flag=hui_open[0])
    assert out_ev == NOOP_EV and emu.last_out_cat == 0 and rec == [(EV_TOUCH_PRESS, 200, 180)]
    out_ev, rec = emu.exec_hook(EV_FRONT_CW, py_handler=mock_hui, open_flag=hui_open[0])
    assert out_ev == NOOP_EV
    out_ev, rec = emu.exec_hook(EV_RIGHT, py_handler=mock_hui, open_flag=hui_open[0])
    assert out_ev == NOOP_EV
    out_ev, rec = emu.exec_hook(EV_MENU, py_handler=mock_hui, open_flag=hui_open[0])
    assert out_ev == NOOP_EV and hui_open[0] is False
    out_ev, rec = emu.exec_hook(EV_FRONT_CW, py_handler=mock_hui, open_flag=hui_open[0])
    assert out_ev == EV_FRONT_CW and rec == []

    assert emu.exec_touch_hook(emu.tp_va, emu.tp_va + 4, emu.tp_sp_delta, 0, 320, 240, open_flag=False) == []
    assert emu.exec_touch_hook(emu.tm_va, emu.tm_va + 4, emu.tm_sp_delta, 0, 350, 240, open_flag=False) == []
    assert emu.exec_touch_hook(emu.tr_va, emu.tr_va + 4, emu.tr_sp_delta, 0, 0,   0,   open_flag=False) == []
    assert emu.exec_touch_hook(emu.tp_va, emu.tp_va + 4, emu.tp_sp_delta, 0, 320, 240, open_flag=True) == [(0, 320, 240, 1)]
    assert emu.exec_touch_hook(emu.tm_va, emu.tm_va + 4, emu.tm_sp_delta, 0, 350, 240, open_flag=True) == [(0, 350, 240, 2)]
    assert emu.exec_touch_hook(emu.tr_va, emu.tr_va + 4, emu.tr_sp_delta, 0, 999, 999, open_flag=True) == [(0, 0,   0,   0)]
    print("[5/13] PASS live 256-byte cave trampoline: closed fast-path (0 C calls), MENU toggle, raw Touch PRESS/MOVE/RELEASE")

    # 6. Putback restores stock FIRST, zeros cave SECOND
    txt_pb, log_pb = emu.run_ctl(pb_so)
    assert "DONE: appFw.so restored to stock" in txt_pb, txt_pb
    assert emu.shutdown_called is True
    assert len(log_pb) == 5 and [w[0] for w in log_pb] == [emu.hook_va, emu.tp_va, emu.tm_va, emu.tr_va, emu.cave_va], f"Wrong putback order: {log_pb}"
    for pg, data in emu.pages.items():
        assert bytes(data) == appfw[pg:pg + 0x1000], f"Page {pg:#x} differs from stock after putback!"
    print("[6/13] PASS putback: shutdown called, all 4 hooks restored FIRST, cave zeroed SECOND, byte-for-byte stock")

    # 7. Putback idempotency
    txt_pb2, log_pb2 = emu.run_ctl(pb_so)
    assert "NOTHING TO DO" in txt_pb2 and not log_pb2
    print("[7/13] PASS putback idempotency: NOTHING TO DO, 0 writes")

    # 8. Guard refusals
    guard_cases = [
        ("tampered hook insn", emu.hook_va & ~0xFFF, emu.hook_va & 0xFFF, 0xDEADBEEF),
        ("tampered prologue guard", (emu.hook_va + 4) & ~0xFFF, (emu.hook_va + 4) & 0xFFF, 0xCAFEBABE),
        ("non-zero cave byte", emu.cave_va & ~0xFFF, (emu.cave_va + 16) & 0xFFF, 0x000000FF),
    ]
    if emu.iso_va is not None:
        guard_cases.append(("tampered ISO getter guard", emu.iso_va & ~0xFFF, emu.iso_va & 0xFFF, 0x12345678))
    for label, pg, off, val in guard_cases:
        e_bad = AppFwEmu(body, appfw)
        struct.pack_into("<I", e_bad.pages[pg], off, val)
        t_bad, l_bad = e_bad.run_ctl(ins_so)
        assert "nothing is written" in t_bad and not l_bad, f"{label}: {t_bad}"
    print(f"[8/13] PASS all {len(guard_cases)} guard-refusal cases wrote ZERO bytes")

    # 9. Rollback on simulated hook write failure
    e_rb = AppFwEmu(body, appfw)
    e_rb.ramdisk["/tmp_wbshd/libHuiOverlay.so.staging"] = bytearray(ov_so)
    t_rb, l_rb = e_rb.run_ctl(ins_so, fail_pwrite_va=emu.hook_va)
    assert "rolled back cleanly" in t_rb, t_rb
    for pg, data in e_rb.pages.items():
        assert bytes(data) == appfw[pg:pg + 0x1000], "Rollback left modified bytes!"
    print("[9/13] PASS automatic rollback on simulated hook write failure restored stock appFw.so cleanly")

    # 10. SHA-256 refusal on missing / truncated / 1-bit flipped staged overlay
    for label, blob in (("missing", None), ("truncated", ov_so[:-1]),
                        ("1-bit flip", bytes([ov_so[0] ^ 1]) + ov_so[1:])):
        e_sha = AppFwEmu(body, appfw)
        if blob is not None:
            e_sha.ramdisk["/tmp_wbshd/libHuiOverlay.so.staging"] = bytearray(blob)
        t_sha, l_sha = e_sha.run_ctl(ins_so)
        assert "SHA-256 mismatch" in t_sha and not l_sha and not e_sha.overlay_loaded, f"{label}: {t_sha}"
    print("[10/13] PASS install refuses missing / truncated / 1-bit-flipped overlay (0 appFw writes, no dlopen)")

    # 11. OSD downscale & touch mapping
    test_overlay_osd_downscale_and_touch(ov_so)
    print("[11/13] PASS libHuiOverlay.so box-filtered RGBA8888/RGBA4444 downscale & touch mapping")

    # 12. Real compiled libHuiOverlay.so end-to-end
    test_overlay_end_to_end(body, ov_so, appfw)
    print("[12/13] PASS real libHuiOverlay.so end-to-end: init, closed pass-through, MENU open/blit, live sync, escape hatch")

    # 13. Real compiled libHuiOverlay.so live camera bridge
    test_overlay_live_camera_bridge(body, ov_so, appfw, libobj)
    print("[13/13] PASS real libHuiOverlay.so live camera bridge: real 5-insn accessors + 0-Backup_write* model_api/VDF/CP-OSD dispatch")

    print(f"ALL 13 UNICORN ARM64 EMULATION SUITES PASSED FOR {body.id}.")


def main() -> int:
    ap = argparse.ArgumentParser(description="Unicorn ARM64 emulation test suite for Sony BIONZ XR HUI")
    ap.add_argument("--body", default=DEFAULT_BODY_ID, help=f"Body ID (default: {DEFAULT_BODY_ID})")
    ap.add_argument("--all", action="store_true", help="Run all 13 suites across every mapped body")
    args = ap.parse_args()

    targets = [b.id for b in list_bodies(ready_only=True)] if args.all else [args.body]
    for bid in targets:
        run_for_body(bid)
    print(f"\nALL 13 UNICORN ARM64 EMULATION SUITES PASSED ({len(targets)}/{len(targets)} bodies: {', '.join(targets)}).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
