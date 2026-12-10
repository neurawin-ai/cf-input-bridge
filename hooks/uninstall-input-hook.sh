#!/usr/bin/env bash
# Copyright 2026 NeuraWin Tech AB
# Licensed under the Apache License, Version 2.0
#
# Restores the original cf_vhost_user_input binary and removes the wrapper hook.

set -euo pipefail

TARGET_BIN="${1:-/usr/lib/cuttlefish-common/bin/cf_vhost_user_input}"
if [ -L "$TARGET_BIN" ]; then
    TARGET_BIN="$(readlink -f "$TARGET_BIN")"
fi
REAL_BIN="${TARGET_BIN}.real"

if [ ! -e "$REAL_BIN" ]; then
    echo "Nothing to restore: $REAL_BIN does not exist." >&2
    exit 0
fi

echo "Restoring $REAL_BIN -> $TARGET_BIN"
sudo mv "$REAL_BIN" "$TARGET_BIN"
echo "Restored original cf_vhost_user_input."
