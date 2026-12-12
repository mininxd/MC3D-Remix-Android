#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export PATH="$HOME/.cargo/bin:$PATH"

if ! command -v cargo >/dev/null 2>&1; then
    echo "[ERR] cargo not found. Install Rust via https://rustup.rs first." >&2
    exit 1
fi

BIN="$SCRIPT_DIR/target/release/mc3dr-server"

if [ ! -x "$BIN" ] || [ "$SCRIPT_DIR/Cargo.toml" -nt "$BIN" ] \
    || [ -n "$(find "$SCRIPT_DIR/src" -name '*.rs' -newer "$BIN" -print -quit)" ]; then
    echo "[BUILD] Building mc3dr-server (release)..."
    cargo build --release --manifest-path "$SCRIPT_DIR/Cargo.toml"
fi

exec "$BIN" "$@"
