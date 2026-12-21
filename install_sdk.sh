#!/usr/bin/env bash
set -euo pipefail

# Installs the `mc3dr` Modding SDK CLI wrapper onto PATH so you can run `mc3dr` from anywhere.
REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CLI_ENTRY="$REPO_DIR/modsdk/tools/mc3dr_cli.py"

if [[ ! -f "$CLI_ENTRY" ]]; then
  echo "ERROR: Could not find $CLI_ENTRY" >&2
  exit 1
fi

chmod +x "$REPO_DIR/modsdk/bin/mc3dr" "$REPO_DIR/modsdk/tools/"*.py

UNINSTALL=0
TARGET_DIR=""

while [[ $# -gt 0 ]]; do
  case "$1" in
    --uninstall|-u)
      UNINSTALL=1
      shift
      ;;
    --dir|--prefix)
      TARGET_DIR="${2:-}"
      shift 2
      ;;
    --help|-h)
      cat <<EOF
Usage: ./install_sdk.sh [--dir <bin_dir>] [--uninstall]

Installs the \`mc3dr\` CLI launcher into your PATH so \`mc3dr\` can be run
from any directory without specifying ./modsdk/bin/mc3dr.

Options:
  --dir, --prefix <dir>  Install directory (auto-detects \$PREFIX/bin, /usr/local/bin, or ~/.local/bin)
  --uninstall, -u        Remove installed mc3dr launcher
EOF
      exit 0
      ;;
    *)
      echo "ERROR: Unknown argument: $1" >&2
      exit 1
      ;;
  esac
done

detect_bin_dir() {
  if [[ -n "$TARGET_DIR" ]]; then
    echo "$TARGET_DIR"
    return
  fi
  if [[ -n "${PREFIX:-}" && -d "${PREFIX}/bin" && -w "${PREFIX}/bin" ]]; then
    echo "${PREFIX}/bin"
    return
  fi
  if [[ -d "/usr/local/bin" && -w "/usr/local/bin" ]]; then
    echo "/usr/local/bin"
    return
  fi
  echo "${HOME}/.local/bin"
}

BIN_DIR="$(detect_bin_dir)"
LAUNCHER="$BIN_DIR/mc3dr"

if [[ "$UNINSTALL" -eq 1 ]]; then
  if [[ -e "$LAUNCHER" ]]; then
    rm -f "$LAUNCHER"
    echo "Removed: $LAUNCHER"
  else
    echo "Not installed at: $LAUNCHER"
  fi
  exit 0
fi

mkdir -p "$BIN_DIR"
cat > "$LAUNCHER" <<EOF
#!/usr/bin/env bash
set -euo pipefail
exec python3 "$CLI_ENTRY" "\$@"
EOF
chmod 0755 "$LAUNCHER"

echo "Installed mc3dr CLI -> $LAUNCHER"
echo "Target script: $CLI_ENTRY"

case ":$PATH:" in
  *":$BIN_DIR:"*)
    echo "Ready! Test with: mc3dr --help"
    ;;
  *)
    echo ""
    echo "NOTE: $BIN_DIR is not currently in your PATH."
    echo "Run this command (and add it to ~/.bashrc or ~/.zshrc):"
    echo "  export PATH=\"$BIN_DIR:\$PATH\""
    ;;
esac
