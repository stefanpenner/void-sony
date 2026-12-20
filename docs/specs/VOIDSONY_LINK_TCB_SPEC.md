# VoidSony Link Camera TCB — Locked Spec v2 (Post-Astra Break)

> Revised after Codex Astra (`gpt-6.3-astra`) formal review (26 concrete counterexamples).
> Every mechanism below is proven necessary by a counterexample; all non-essential mechanisms were cut.

## 1. Physics Floor (Verified Hardware, OS & Firmware Facts)
- **RAM-Only Execution (`AGENTS.md` + `senser.rs` + `hui_jit_ctl.c`):** Staged in `/tmp_wbshd`, SHA-256 verified before `dlopen()`, 4-word old-value guards. Battery pull (~10 s) or `putback` restores stock. Zero flash/NVRAM/card writes.
- **Sony α1 II (`a1m2_400`, Linux 4.19 AArch64, `glibc 2.25`):**
  - `im.elf` / `appFw.so` links `libc-2.25.so`, `libpthread-2.25.so`, `libdl-2.25.so`, `libqrencode.so`, and Wi-Fi / USB-C tether (`wlan.ko`, `ipheth.ko`).
  - Disassembly of `API_SET_SHUT_DRIVE`, `API_ISO_NEXT`, `API_SET_NORM_ABS_FOCUS` confirms internal serialization via Sony's `MODEL_DATA_LOCK` (`0x2bc06b4` / `0x2bc02c0`).
  - Read-only `model_data` accessors are 5-instruction static BSS reads; `ISO`, `EV`, `AF mode` have no verified readback accessor and MUST be marked invalid (never synthesized as `0`).
  - **`libObj.so` GRM (`xr_render_and_blit`) is NOT thread-safe against Sony's `UIThread`** and is completely unreachable from the network TCB.
  - **Open hardware verification caveat (L08):** Whether Sony ever enters `process_input_event` holding `MODEL_DATA_LOCK` is not proven statically; the TCB network worker NEVER acquires `xr_lock()`, eliminating any new `xr_lock -> MODEL_DATA_LOCK` inversion.
- **Transport Boundary:** Plaintext 128-bit bearer token over TCP assumes a trusted local network (camera Wi-Fi / USB-C tether); it provides authentication against casual LAN probes, not TLS confidentiality.

## 2. Isolated Camera TCB Architecture (`hui_link_tcb.h` + `hui_link_tcb.c`)
- **Zero application heap allocation:** `0` calls to `malloc`/`calloc`/`realloc`/`free`, `0` VLAs, `0` filesystem writes, `0` `dlopen`. (OS thread stack and optional UI-side `libqrencode` allocation live outside the TCB.)
- **Serialized lifecycle state machine** (mutex + condvar, no try-lock-and-return):
  `OFF -> STARTING -> RUNNING -> STOPPING -> OFF`, plus terminal `SHUTDOWN`.
  - Transactional startup: acquire 16 B entropy from `/dev/urandom` (fail closed on short/error read, close fd before loop) → bind/listen nonblocking socket → spawn single joinable worker → publish `RUNNING` only if `SHUTDOWN` has not raced in.
  - Shutdown sets terminal `SHUTDOWN`, wakes worker, waits for any in-progress startup/teardown to complete, joins the single worker, closes all fds, zeroes token.
- **Single-thread nonblocking `poll()` worker:**
  - Max **1 active** authenticated socket + **1 candidate** pre-auth socket + **1 listening** socket (all `O_NONBLOCK`, `TCP_NODELAY`, `MSG_NOSIGNAL` / `SO_NOSIGPIPE`).
  - Listener `POLLIN` disabled while candidate slot is occupied (zero busy-loop).
  - Exact 24-byte `rx[24]` accumulator per socket (`recv <= 24 - rx_used`).
  - Immutable 48-byte `tx[48]` buffer (`POLLOUT` only while `tx_sent < 48`).
  - **Stop-and-wait backpressure:** Active `POLLIN` disabled while `tx_sent < 48` (at most 1 command/response outstanding; zero silent drops or coalescing).
  - **Absolute monotonic deadlines (never extended):** candidate auth `3000 ms` from `accept()`; active partial frame `3000 ms` from byte 0; active TX stall `3000 ms` from `tx` start.
  - **Authenticated takeover:** Valid `HELLO` on candidate atomically bumps `conn_gen`, closes prior active socket and discards its TX, promotes candidate, invalidates current `poll()` readiness snapshot, and queues fresh `STATE(ack_seq = 0)`. Invalid candidate never affects active client.
  - **Token lifetime:** Stable across one `OFF -> ON` interval (survives Wi-Fi reconnects without re-scanning QR); rotated fresh on every `OFF -> ON`; zeroed on `OFF`/`SHUTDOWN`.

## 3. Exact Binary Wire Protocol (`VLK1`, Little-Endian, Explicit Byte Packing)
- **`HELLO` (24 B, Client → Camera):**
  `[0..3]="VLK1" | [4..5]=ver(1) | [6..7]=kind(1) | [8..23]=token[16]`
- **`CMD` (24 B, Client → Camera):**
  `[0..3]="VLK1" | [4..5]=ver(1) | [6..7]=kind(2) | [8..11]=seq(u32!=0) | [12..13]=op(u16) | [14..15]=reserved(0) | [16..19]=arg0(i32) | [20..23]=arg1(i32)`
  - `op = 0` (`VLK_OP_PING`): read-only telemetry refresh (`arg0 == 0, arg1 == 0`).
  - `op = 1` (`VLK_OP_STEP_RELATIVE`): native relative hardware steppers only (`SHUTTER`, `APERTURE` with fresh ordered `lens_f_min..lens_f_max`, `ISO`, `EV`, `WB_MODE`, `AF_AREA`, `CREATIVE_LOOK`), `arg1` ∈ `[-12..+12] \ {0}`.
  - `op = 2` (`VLK_OP_SET_ABSOLUTE`): native absolute hardware setters only (`WB_KELVIN` `[0..74]`, `FOCUS_ABS` `[0..65535]`).
  - Any unknown `magic`/`ver`/`kind`/`op`, `seq == 0`, or nonzero `reserved` is rejected cleanly (`VLK_RES_INVALID` / `VLK_RES_UNSUPPORTED`).
- **`STATE` (48 B exact, Camera → Client):**
  `[0..3]="VLK1" | [4..5]=ver(1) | [6..7]=kind(3) | [8..11]=ack_seq(u32) | [12..15]=body_tag(u32) | [16..19]=fw_ver(u32) | [20]=result(u8) | [21]=battery(u8) | [22]=mode(u8) | [23]=0 | [24..25]=valid_mask(u16) | [26..27]=shutter_idx(i16) | [28..29]=aperture_idx(i16) | [30..31]=lens_f_min(i16) | [32..33]=lens_f_max(i16) | [34..35]=wb_kelvin_idx(i16) | [36..37]=focus_pos(u16) | [38..39]=lcd_bright(i16) | [40..47]=reserved(0)`
  - `result`: `0=OK, 1=BUSY, 2=UNSUPPORTED, 3=INVALID, 4=UNAVAILABLE`.
  - `OK` means dispatch decision completed (not guaranteed physical lens convergence).
  - Local drag priority: if `dragging_scale || g_drag_hw_pending`, remote writes return `VLK_RES_BUSY` with zero hardware calls.
  - Client never auto-replays commands across connection generations.

## 4. Cut Mechanisms (Not Inside Camera TCB)
Removed from camera TCB: HTTP/1.1, SSE, MJPEG, WebSocket/SHA-1/Base64, JSON, embedded HTML/JS/WASM, `/api/media` filesystem walker, `/api/dev/reload` `dlopen`/SHA-256, multi-client pthread pool, `xr_lock()` from network thread, `xr_render_and_blit()` from network thread, `g_hui` UI mutation from network thread, unsolicited periodic telemetry, histogram in v1, theme/layout over wire, generic `xr_apply_setting()` reuse, QR encoding inside TCB.
