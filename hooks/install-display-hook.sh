#!/usr/bin/env bash
# Copyright 2026 NeuraWin Tech AB
# Licensed under the Apache License, Version 2.0
#
# Idempotently installs the unified crosvm wrapper (audio + native Wayland/X11 display
# redirect) and the zero-copy Wayland pixel-format shim (libcf_wl_format_shim.so).
# Preserves any existing crosvm.real backup (compatible with cf-audio-reroute).

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
TARGET_BIN="${1:-/usr/lib/cuttlefish-common/bin/crosvm}"
SHIM_SRC="${2:-$REPO_DIR/build/libcf_wl_format_shim.so}"
SHIM_DST="/usr/local/lib/libcf_wl_format_shim.so"

if [ ! -e "$TARGET_BIN" ]; then
    echo "Error: $TARGET_BIN not found." >&2
    exit 1
fi

if [ -L "$TARGET_BIN" ]; then
    TARGET_BIN="$(readlink -f "$TARGET_BIN")"
fi
REAL_BIN="${TARGET_BIN}.real"

if [ -f "$SHIM_SRC" ]; then
    echo "Installing Wayland color shim -> $SHIM_DST"
    sudo install -m 0755 "$SHIM_SRC" "$SHIM_DST"
else
    echo "Warning: $SHIM_SRC not built (install libwayland-dev and rebuild to fix R/B color swap)." >&2
fi

if [ ! -e "$REAL_BIN" ]; then
    echo "Backing up original binary: $TARGET_BIN -> $REAL_BIN"
    sudo mv "$TARGET_BIN" "$REAL_BIN"
elif head -n 1 "$TARGET_BIN" 2>/dev/null | grep -q '^#!'; then
    echo "Wrapper already present; updating wrapper in place (keeping $REAL_BIN)"
else
    echo "Detected upgraded crosvm binary; refreshing $REAL_BIN"
    sudo mv "$TARGET_BIN" "$REAL_BIN"
fi

bash -n "$SCRIPT_DIR/crosvm.wrapper"
echo "Installing wrapper -> $TARGET_BIN"
sudo install -m 0755 "$SCRIPT_DIR/crosvm.wrapper" "$TARGET_BIN"
echo "Done! Write 'wayland:/run/user/\$(id -u)/wayland-0' to /run/user/\$(id -u)/cf-display.target to enable native Wayland."
