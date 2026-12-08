#!/usr/bin/env bash
set -euo pipefail

SERVICE_NAME="mc3dr-server"
SERVICE_FILE="/etc/systemd/system/${SERVICE_NAME}.service"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

SUDO=""
if [ "${EUID:-$(id -u)}" -ne 0 ]; then
    if command -v sudo >/dev/null 2>&1; then
        SUDO="sudo"
    else
        echo "[ERR] Please run as root or install sudo." >&2
        exit 1
    fi
fi

if [ "${1:-}" = "--uninstall" ] || [ "${1:-}" = "uninstall" ]; then
    echo "[SETUP] Stopping and removing ${SERVICE_NAME}..."
    $SUDO systemctl disable --now "${SERVICE_NAME}" 2>/dev/null || true
    $SUDO rm -f "${SERVICE_FILE}"
    $SUDO systemctl daemon-reload
    echo "[OK] ${SERVICE_NAME} removed."
    exit 0
fi

RUN_USER="${SUDO_USER:-$(id -un)}"
RUN_HOME="$(eval echo "~${RUN_USER}")"
CARGO_BIN="${RUN_HOME}/.cargo/bin"
export PATH="${CARGO_BIN}:${PATH}"

if ! command -v cargo >/dev/null 2>&1; then
    echo "[ERR] cargo not found in PATH or ${CARGO_BIN}. Install Rust via https://rustup.rs first." >&2
    exit 1
fi

if ! command -v cc >/dev/null 2>&1 && ! command -v gcc >/dev/null 2>&1 && ! command -v clang >/dev/null 2>&1; then
    echo "[SETUP] C linker (cc) not found — installing build tools..."
    if command -v apt-get >/dev/null 2>&1; then
        $SUDO apt-get update -y
        $SUDO apt-get install -y build-essential
    elif command -v dnf >/dev/null 2>&1; then
        $SUDO dnf install -y gcc
    elif command -v yum >/dev/null 2>&1; then
        $SUDO yum install -y gcc
    elif command -v apk >/dev/null 2>&1; then
        $SUDO apk add --no-cache build-base
    elif command -v pacman >/dev/null 2>&1; then
        $SUDO pacman -Sy --noconfirm base-devel
    else
        echo "[ERR] Could not detect package manager. Please install gcc/cc manually and re-run ./setup.sh." >&2
        exit 1
    fi
fi

chmod +x "${SCRIPT_DIR}/server.sh"

echo "[BUILD] Building mc3dr-server (release)..."
cargo build --release --manifest-path "${SCRIPT_DIR}/Cargo.toml"

# Safely shell-quote any extra flags passed to setup.sh (e.g. --bot 5 --autobot)
EXTRA_ARGS=""
if [ "$#" -gt 0 ]; then
    for arg in "$@"; do
        printf -v quoted "%q" "$arg"
        EXTRA_ARGS+=" ${quoted}"
    done
fi

echo "[SETUP] Installing ${SERVICE_FILE} (User=${RUN_USER}, Dir=${SCRIPT_DIR})..."
$SUDO tee "${SERVICE_FILE}" > /dev/null <<EOF
[Unit]
Description=MC3D Remix Online Server
After=network-online.target
Wants=network-online.target

[Service]
Type=simple
User=${RUN_USER}
WorkingDirectory=${SCRIPT_DIR}
Environment="PATH=${CARGO_BIN}:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"
ExecStart=${SCRIPT_DIR}/server.sh${EXTRA_ARGS}
Restart=always
RestartSec=3
LimitNOFILE=65535

[Install]
WantedBy=multi-user.target
EOF

echo "[SETUP] Enabling and starting ${SERVICE_NAME}..."
$SUDO systemctl daemon-reload
$SUDO systemctl enable --now "${SERVICE_NAME}"

echo
echo "[OK] ${SERVICE_NAME} is installed and running (auto-starts on reboot)."
$SUDO systemctl --no-pager --full status "${SERVICE_NAME}" || true
echo
echo "Useful commands:"
echo "  Logs:      ${SUDO:+sudo }journalctl -u ${SERVICE_NAME} -f"
echo "  Restart:   ${SUDO:+sudo }systemctl restart ${SERVICE_NAME}"
echo "  Stop:      ${SUDO:+sudo }systemctl stop ${SERVICE_NAME}"
echo "  Uninstall: ./setup.sh --uninstall"
