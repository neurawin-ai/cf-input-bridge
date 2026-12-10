#!/usr/bin/env bash
# Copyright 2026 NeuraWin Tech AB
# Licensed under the Apache License, Version 2.0
#
# Idempotently installs the cf_vhost_user_input wrapper hook and cf-input-attach binary.
# Reversible via uninstall-input-hook.sh.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
TARGET_BIN="${1:-/usr/lib/cuttlefish-common/bin/cf_vhost_user_input}"
REAL_BIN="${TARGET_BIN}.real"
ATTACH_SRC="${2:-$REPO_DIR/build/cf-input-attach}"
ATTACH_DST="/usr/local/bin/cf-input-attach"

if [ ! -e "$TARGET_BIN" ]; then
    echo "Error: $TARGET_BIN not found." >&2
    exit 1
fi

if [ ! -x "$ATTACH_SRC" ]; then
    echo "Error: $ATTACH_SRC not built yet. Run: cmake -B build && cmake --build build -j" >&2
    exit 1
fi

if [ -L "$TARGET_BIN" ]; then
    TARGET_BIN="$(readlink -f "$TARGET_BIN")"
    REAL_BIN="${TARGET_BIN}.real"
fi

echo "Installing cf-input-attach -> $ATTACH_DST"
sudo install -m 0755 "$ATTACH_SRC" "$ATTACH_DST"

if [ ! -e "$REAL_BIN" ]; then
    echo "Backing up original binary: $TARGET_BIN -> $REAL_BIN"
    sudo mv "$TARGET_BIN" "$REAL_BIN"
elif head -n 1 "$TARGET_BIN" 2>/dev/null | grep -q '^#!'; then
    echo "Wrapper already present; updating wrapper in place (keeping $REAL_BIN)"
else
    # Package upgrade replaced the wrapper with a fresh real binary
    echo "Detected upgraded cf_vhost_user_input binary; refreshing $REAL_BIN"
    sudo mv "$TARGET_BIN" "$REAL_BIN"
fi

echo "Installing wrapper -> $TARGET_BIN"
sudo install -m 0755 "$SCRIPT_DIR/cf_vhost_user_input.wrapper" "$TARGET_BIN"
echo "Done! Stock WebRTC input remains untouched whenever cf-input-bridge is stopped."
