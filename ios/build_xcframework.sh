#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
export PATH="$HOME/.cargo/bin:$PATH"

cd "$REPO_ROOT"
TARGET_DIR="${CARGO_TARGET_DIR:-$HOME/.cache/cargo-target}"
if [ ! -d "$TARGET_DIR" ]; then
    TARGET_DIR="$REPO_ROOT/target"
fi

echo "==> Building voidsony-ios (aarch64-apple-ios-sim)..."
cargo build -p voidsony-ios --release --target aarch64-apple-ios-sim

echo "==> Building voidsony-ios (aarch64-apple-ios)..."
cargo build -p voidsony-ios --release --target aarch64-apple-ios

SIM_LIB="$TARGET_DIR/aarch64-apple-ios-sim/release/libvoidsony_ios.a"
DEV_LIB="$TARGET_DIR/aarch64-apple-ios/release/libvoidsony_ios.a"
HDR_DIR="$SCRIPT_DIR/rust-bridge/include"
OUT_XCF="$SCRIPT_DIR/Vendor/VoidSonyCore.xcframework"

rm -rf "$OUT_XCF"
mkdir -p "$SCRIPT_DIR/Vendor"

echo "==> Packaging VoidSonyCore.xcframework..."
xcodebuild -create-xcframework \
    -library "$SIM_LIB" -headers "$HDR_DIR" \
    -library "$DEV_LIB" -headers "$HDR_DIR" \
    -output "$OUT_XCF"

echo "==> Ready: $OUT_XCF"
