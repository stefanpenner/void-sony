#!/bin/bash
# Build all RAM-only HUI binaries (overlay, stagers, install, putback, recon, osd, state-recon)
# for one registered Sony BIONZ XR body or --all ready bodies.
#
# Usage:
#   x2d_menu/platform/sony_xr/build_body.sh a1m2_400
#   x2d_menu/platform/sony_xr/build_body.sh --all
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
X2D="$(cd "$HERE/../.." && pwd)"
CORE="$X2D/core"
PROBE="$X2D/probe"
PY="${PY:-/Users/stef/src/ArcaneLantern/a1ii-work/venv/bin/python}"

build_one() {
    local BODY="$1"
    local BDIR="$X2D/bodies/$BODY/build"
    mkdir -p "$BDIR"

    echo "=== Building HUI RAM-Only Binaries for $BODY ==="
    # 1. Generate hui_body_addrs.h, hui_body_recon_tables.h, and compact 256-byte hui_cave_bytes.h
    "$PY" "$HERE/gen_body_header.py" --body "$BODY"
    "$PY" "$HERE/gen_cave_trampoline.py" --body "$BODY"

    # 2. Build resident RAM-only HUI overlay shared library
    local LIVE_WRITES="${HUI_ENABLE_LIVE_WRITES:-1}"
    local COMMON_FLAGS=(
        -target aarch64-linux-gnu.2.25
        -std=c99 -Wall -Wextra -Werror
        -I"$BDIR"
        -I"$CORE"
        -I"$HERE"
        -DHUI_SURFACE_RGBA4444=1
        "-DHUI_ENABLE_LIVE_WRITES=${LIVE_WRITES}"
        -fPIC -fvisibility=hidden
        -ffixed-x18 -mgeneral-regs-only
        -fno-stack-protector -fno-asynchronous-unwind-tables -fno-unwind-tables
        -ffunction-sections -fdata-sections
    )
    local OBJ_DIR
    OBJ_DIR="$(mktemp -d)"
    trap 'rm -rf "$OBJ_DIR"' RETURN

    "$PY" -m ziglang cc "${COMMON_FLAGS[@]}" -Os -c "$HERE/hui_xr_overlay.c" -o "$OBJ_DIR/overlay.o" &
    "$PY" -m ziglang cc "${COMMON_FLAGS[@]}" -Os -c "$HERE/hui_link_tcb.c"   -o "$OBJ_DIR/link.o"    &
    "$PY" -m ziglang cc "${COMMON_FLAGS[@]}" -O2 -c "$CORE/hui_gfx.c"        -o "$OBJ_DIR/gfx.o"     &
    "$PY" -m ziglang cc "${COMMON_FLAGS[@]}" -Os -c "$CORE/hui_icons.c"      -o "$OBJ_DIR/icons.o"   &
    "$PY" -m ziglang cc "${COMMON_FLAGS[@]}" -Os -c "$CORE/hui_state.c"      -o "$OBJ_DIR/state.o"   &
    "$PY" -m ziglang cc "${COMMON_FLAGS[@]}" -Os -c "$CORE/hui_render.c"     -o "$OBJ_DIR/render.o"  &
    "$PY" -m ziglang cc "${COMMON_FLAGS[@]}" -Os -c "$CORE/hui_input.c"      -o "$OBJ_DIR/input.o"   &
    wait

    "$PY" -m ziglang cc \
        -target aarch64-linux-gnu.2.25 -shared \
        -Wl,-soname,libHuiOverlay.so -Wl,-Bsymbolic -Wl,-z,now -Wl,-z,max-page-size=4096 -Wl,--gc-sections -s \
        "$OBJ_DIR/overlay.o" "$OBJ_DIR/link.o" "$OBJ_DIR/gfx.o" "$OBJ_DIR/icons.o" "$OBJ_DIR/state.o" "$OBJ_DIR/render.o" "$OBJ_DIR/input.o" \
        -ldl -lpthread -o "$BDIR/libHuiOverlay.so"

    # 3. Split libHuiOverlay.so into single-packet chunks + SHA-256 metadata header
    "$PY" "$HERE/gen_stage_chunks.py" --body "$BODY"

    # 4. Build freestanding stagers, installer, putback, and 3 read-only probes (< 51,200 B each)
    local JIT_FLAGS=(
        -target aarch64-linux-gnu
        -std=gnu11 -O1 -Wall -Wextra -Werror
        -I"$BDIR"
        -fPIC -shared -nostdlib -ffreestanding
        -fno-stack-protector -fno-builtin -fno-asynchronous-unwind-tables
        -Wl,-soname,libJit.so -Wl,--no-undefined -Wl,-z,now -g0 -s -Wl,-z,max-page-size=4096
    )

    rm -f "$BDIR"/libJit_"${BODY}"_hui_stage_*.so
    local PIDS=()
    for hdr in "$BDIR"/stage_chunks/chunk_*.h; do
        local base idx
        base="$(basename "$hdr" .h)"
        idx="${base#chunk_}"
        "$PY" -m ziglang cc "${JIT_FLAGS[@]}" \
            "-DSTAGE_CHUNK_HDR=\"stage_chunks/${base}.h\"" \
            "$HERE/hui_stage.c" -o "$BDIR/libJit_${BODY}_hui_stage_${idx}.so" &
        PIDS+=($!)
    done
    "$PY" -m ziglang cc "${JIT_FLAGS[@]}" -DACTION_INSTALL=1 "$HERE/hui_jit_ctl.c" -o "$BDIR/libJit_${BODY}_hui_install.so" &
    PIDS+=($!)
    "$PY" -m ziglang cc "${JIT_FLAGS[@]}" -DACTION_PUTBACK=1 "$HERE/hui_jit_ctl.c" -o "$BDIR/libJit_${BODY}_hui_putback.so" &
    PIDS+=($!)
    "$PY" -m ziglang cc "${JIT_FLAGS[@]}" "$PROBE/hui_recon.c"       -o "$BDIR/libJit_${BODY}_hui_recon.so"       &
    PIDS+=($!)
    "$PY" -m ziglang cc "${JIT_FLAGS[@]}" "$PROBE/hui_osd.c"         -o "$BDIR/libJit_${BODY}_hui_osd.so"         &
    PIDS+=($!)
    "$PY" -m ziglang cc "${JIT_FLAGS[@]}" "$PROBE/hui_state_recon.c" -o "$BDIR/libJit_${BODY}_hui_state_recon.so" &
    PIDS+=($!)

    for pid in "${PIDS[@]}"; do
        wait "$pid"
    done

    # 5. Audit sizes, verify zero forbidden tokens, and write unified hui_pins.json
    "$PY" - "$BODY" "$BDIR" <<'PYEOF'
import hashlib, json, sys
from pathlib import Path

body, bdir = sys.argv[1], Path(sys.argv[2])
FORBIDDEN = (b"ld.so.preload", b"Backup_write", b"mkdosfs", b"uc_mkfs", b"pformat", b"/dev/nflash", b"/dev/mmcb")

stages = sorted(bdir.glob(f"libJit_{body}_hui_stage_*.so"), key=lambda p: int(p.stem.rsplit("_", 1)[1]))
entries = [
    ("overlay", bdir / "libHuiOverlay.so"),
    *[(f"stage_{p.stem.rsplit('_', 1)[1]}", p) for p in stages],
    ("install", bdir / f"libJit_{body}_hui_install.so"),
    ("putback", bdir / f"libJit_{body}_hui_putback.so"),
    ("recon", bdir / f"libJit_{body}_hui_recon.so"),
    ("osd", bdir / f"libJit_{body}_hui_osd.so"),
    ("state_recon", bdir / f"libJit_{body}_hui_state_recon.so"),
]

pins = {"body": body, "overlay": {}, "stages": [], "install": {}, "putback": {}, "recon": {}, "osd": {}, "state_recon": {}}
print(f"\n=== Built {body} RAM-Only HUI Binaries ===")
for key, p in entries:
    b = p.read_bytes()
    sha = hashlib.sha256(b).hexdigest()
    print(f"  {p.name:38s}  {len(b):7d} B  sha256={sha}")
    for bad in FORBIDDEN:
        if bad in b:
            raise SystemExit(f"SAFETY ERROR: forbidden token {bad!r} in {p.name}")
    if p.name.startswith("libJit_") and len(b) >= 51200:
        raise SystemExit(f"ERROR: {p.name} exceeds 50 KB single-packet limit ({len(b)} >= 51200)!")
    rec = {"file": p.name, "size": len(b), "sha256": sha}
    if key.startswith("stage_"):
        pins["stages"].append(rec)
    else:
        pins[key] = rec

(bdir / "hui_pins.json").write_text(json.dumps(pins, indent=2) + "\n", encoding="utf8")
print(f"Wrote {bdir / 'hui_pins.json'} ({len(pins['stages'])} stage chunks)\n")
PYEOF
}

chmod +x "$PROBE"/build_*.sh 2>/dev/null || true

if [ "${1:-}" = "--all" ]; then
    BODIES=$("$PY" -c "import sys; sys.path.insert(0, '$X2D/bodies'); import registry; print(' '.join(b.id for b in registry.list_bodies(ready_only=True)))")
    for b in $BODIES; do
        build_one "$b"
    done
else
    build_one "${1:-a1m2_400}"
fi
