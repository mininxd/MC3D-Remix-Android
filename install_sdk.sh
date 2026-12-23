#!/usr/bin/env bash
set -euo pipefail

SDK_HOME="${MCDK_HOME:-${MC3DR_SDK_HOME:-${XDG_DATA_HOME:-$HOME/.local/share}/mcdk}}"
EXPLICIT_HOME=0
if [[ -n "${MCDK_HOME:-}" || -n "${MC3DR_SDK_HOME:-}" ]]; then EXPLICIT_HOME=1; fi
BIN_DIR="${PREFIX:+$PREFIX/bin}"
BIN_DIR="${BIN_DIR:-$HOME/.local/bin}"
SDK_REF="main"
REMOTE=0
UNINSTALL=0
WORK_DIR=""
PYTHON_BIN=""
SCRIPT_FILE="${BASH_SOURCE[0]:-}"
SOURCE_SDK=""
MARKER="mcdk-sdk-install-v1"

die() { printf 'ERROR: %s\n' "$*" >&2; exit 1; }

usage() {
  cat <<'HELP'
Usage: bash install_sdk.sh [options]

Installs MCDK as mcdk, with mc3dk as an equivalent command alias.
No Git clone is required.
A compatible Python is reused, or a private runtime is downloaded on
supported Linux/macOS systems. Termux can install Python through pkg.

Options:
  --dir, --prefix <directory>  Launcher directory (default: ~/.local/bin,
                              or $PREFIX/bin on Termux)
  --sdk-dir <directory>       SDK and private-runtime directory
  --ref <branch|tag|commit>   Download this GitHub revision (default: main)
  --uninstall, -u            Remove this managed SDK installation
  --help, -h                 Show this help

With no --ref, running the installer from a checkout copies its SDK.
Downloading or piping this script installs the SDK files from GitHub.
Rerun the installer to update. Custom directories must also be provided
when updating or uninstalling that installation.
HELP
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --dir|--prefix|--sdk-dir|--ref)
      [[ $# -ge 2 && -n "$2" && "$2" != --* ]] || die "$1 needs a value"
      case "$1" in
        --dir|--prefix) BIN_DIR="$2" ;;
        --sdk-dir) SDK_HOME="$2"; EXPLICIT_HOME=1 ;;
        --ref) SDK_REF="$2"; REMOTE=1 ;;
      esac
      shift 2
      ;;
    --uninstall|-u) UNINSTALL=1; shift ;;
    --help|-h) usage; exit 0 ;;
    *) die "Unknown option: $1 (use --help)" ;;
  esac
done

is_managed_install() {
  [[ -d "$1" && ! -L "$1" ]] || return 1
  if [[ -f "$1/.mcdk-managed" ]] && grep -Fxq "$MARKER" "$1/.mcdk-managed"; then return 0; fi
  [[ -f "$1/.mc3dr-sdk-managed" ]] && grep -Fxq 'mc3dr-sdk-install-v1' "$1/.mc3dr-sdk-managed"
}

# Reuse an existing managed runtime; its absolute Python path must not be moved.
LEGACY_HOME="${XDG_DATA_HOME:-$HOME/.local/share}/mc3dr-sdk"
if [[ "$EXPLICIT_HOME" -eq 0 && ! -e "$SDK_HOME" && ! -L "$SDK_HOME" ]] && is_managed_install "$LEGACY_HOME"; then
  SDK_HOME="$LEGACY_HOME"
fi

remove_owned_launcher() {
  local launcher="$1"
  [[ "$launcher" == /* && -f "$launcher" && ! -L "$launcher" ]] || return 0
  if grep -Fxq "SDK_HOME=$(printf '%q' "$SDK_HOME")" "$launcher" && grep -Eq '^# (MCDK|MC3DR) SDK launcher$' "$launcher"; then
    rm -f -- "$launcher"
    printf 'Removed launcher: %s\n' "$launcher"
  fi
}

for path in "$SDK_HOME" "$BIN_DIR"; do
  [[ "$path" != *$'\n'* && "$path" != *$'\r'* ]] || die "Install paths cannot contain line breaks"
done
[[ ! -L "$SDK_HOME" ]] || die "The SDK directory must not be a symbolic link"

if [[ "$UNINSTALL" -eq 1 ]]; then
  [[ -d "$SDK_HOME" ]] || { printf 'No SDK installation at %s\n' "$SDK_HOME"; exit 0; }
  SDK_HOME="$(cd "$SDK_HOME" && pwd -P)"
  [[ "$SDK_HOME" != / && "$SDK_HOME" != "$(cd "$HOME" && pwd -P)" ]] || die "Unsafe SDK directory"
  is_managed_install "$SDK_HOME" || die "Refusing to remove an unmanaged directory: $SDK_HOME"
  for record in "$SDK_HOME/.mcdk-launchers" "$SDK_HOME/.mc3dr-sdk-launcher"; do
    if [[ -f "$record" ]]; then
      while IFS= read -r launcher || [[ -n "$launcher" ]]; do remove_owned_launcher "$launcher"; done < "$record"
    fi
  done
  rm -rf -- "$SDK_HOME"
  printf 'Removed managed SDK: %s\n' "$SDK_HOME"
  exit 0
fi

if [[ -e "$SDK_HOME" ]]; then
  is_managed_install "$SDK_HOME" || die "Choose an empty new SDK path; this directory is not managed by the installer: $SDK_HOME"
fi

mkdir -p -- "$BIN_DIR"
BIN_DIR="$(cd "$BIN_DIR" && pwd -P)"
for command_name in mcdk mc3dk; do
  launcher="$BIN_DIR/$command_name"
  if [[ -e "$launcher" || -L "$launcher" ]]; then
    [[ -f "$launcher" && ! -L "$launcher" ]] || die "Refusing to overwrite $launcher; choose another --dir"
    grep -Fq '# MCDK SDK launcher' "$launcher" || die "$launcher is not a recognized MCDK launcher; choose another --dir"
  fi
done

mkdir -p -- "$SDK_HOME"
SDK_HOME="$(cd "$SDK_HOME" && pwd -P)"
[[ "$SDK_HOME" != / && "$SDK_HOME" != "$(cd "$HOME" && pwd -P)" && "$SDK_HOME" != "$BIN_DIR" ]] || die "Unsafe SDK directory"
printf '%s\n' "$MARKER" > "$SDK_HOME/.mcdk-managed"
WORK_DIR="$(mktemp -d "${TMPDIR:-/tmp}/mcdk-sdk.XXXXXXXX")"
cleanup() { [[ -z "$WORK_DIR" ]] || rm -rf -- "$WORK_DIR"; }
trap cleanup EXIT

download() {
  local url="$1" destination="$2"
  if command -v curl >/dev/null 2>&1; then
    curl --fail --location --silent --show-error --retry 2 --proto '=https' --proto-redir '=https' "$url" -o "$destination"
  elif command -v wget >/dev/null 2>&1; then
    wget -q -O "$destination" "$url"
  else
    die "Install curl or wget to download the SDK"
  fi
}

usable_python() {
  "$1" -I -c 'import sys, zlib; raise SystemExit(sys.version_info < (3, 10))' >/dev/null 2>&1
}

find_python() {
  local candidate=""
  if [[ -f "$SDK_HOME/.python-path" ]]; then
    IFS= read -r candidate < "$SDK_HOME/.python-path" || true
    if [[ -x "$candidate" ]] && usable_python "$candidate"; then PYTHON_BIN="$candidate"; return; fi
  fi
  for candidate in python3 python; do
    if command -v "$candidate" >/dev/null 2>&1 && usable_python "$candidate"; then
      PYTHON_BIN="$(command -v "$candidate")"
      PYTHON_BIN="$(cd "$(dirname "$PYTHON_BIN")" && pwd -P)/$(basename "$PYTHON_BIN")"
      return
    fi
  done
  return 0
}

install_python() {
  if [[ "${PREFIX:-}" == *com.termux* ]]; then
    command -v pkg >/dev/null 2>&1 || die "Termux needs its Python package to run the SDK"
    printf 'Installing the Termux Python runtime…\n'
    pkg install -y python
    find_python
    [[ -n "$PYTHON_BIN" ]] || die "Termux Python 3.10 or newer could not be installed"
    return
  fi

  local platform architecture target expected actual uv
  platform="$(uname -s)"
  architecture="$(uname -m)"
  case "$architecture" in
    x86_64|amd64) architecture=x86_64 ;;
    aarch64|arm64) architecture=aarch64 ;;
    *) die "Automatic Python installation does not support $architecture; provide Python 3.10+ and rerun" ;;
  esac
  case "$platform" in
    Darwin) target="$architecture-apple-darwin" ;;
    Linux)
      target="$architecture-unknown-linux-gnu"
      local musl
      for musl in /lib/ld-musl-*.so.1; do
        if [[ -e "$musl" ]]; then target="$architecture-unknown-linux-musl"; break; fi
      done
      ;;
    *) die "Automatic Python installation supports Linux/macOS; on Windows use WSL" ;;
  esac

  # Pinned uv 0.14.0 release digests, checked before executing the downloaded helper.
  case "$target" in
    x86_64-unknown-linux-gnu) expected=5ef099434875a9c9178db4c6d058b829f9b0619aaf9258ee38dec848acc216b9 ;;
    aarch64-unknown-linux-gnu) expected=8c02faed8eca1fba99194a9ee56c4795ff78d894bb28559cc2898257d7a88fef ;;
    x86_64-unknown-linux-musl) expected=faea6f7a44be208b108a0356a889cad02491e558920276c8622cf8c9d2caca08 ;;
    aarch64-unknown-linux-musl) expected=b2e6fd5c9810c7a510850c23d53b673c46c38cbdf88c20c20a4e2f2fcc6c699c ;;
    x86_64-apple-darwin) expected=07fdb9ee2c47f75a690aa112499a47795d16f4d4c6003e1fb039d129a7f75f45 ;;
    aarch64-apple-darwin) expected=9f29a3f22aff771cb5695eb5e3f77e359177e6d09ea0278b0aa3928ec6b63fb1 ;;
  esac
  command -v tar >/dev/null 2>&1 || die "tar is needed to install a private Python runtime"
  printf 'Downloading a private Python runtime for the SDK…\n'
  download "https://github.com/astral-sh/uv/releases/download/0.14.0/uv-$target.tar.gz" "$WORK_DIR/uv.tar.gz"
  if command -v sha256sum >/dev/null 2>&1; then
    actual="$(sha256sum "$WORK_DIR/uv.tar.gz")"
  elif command -v shasum >/dev/null 2>&1; then
    actual="$(shasum -a 256 "$WORK_DIR/uv.tar.gz")"
  else
    die "sha256sum or shasum is required to verify the runtime download"
  fi
  [[ "${actual%% *}" == "$expected" ]] || die "Runtime helper checksum mismatch"
  tar -xzf "$WORK_DIR/uv.tar.gz" -C "$WORK_DIR"
  uv="$WORK_DIR/uv-$target/uv"
  [[ -x "$uv" ]] || die "The downloaded runtime helper is missing"
  export UV_PYTHON_INSTALL_DIR="$SDK_HOME/runtime/python"
  export UV_CACHE_DIR="$SDK_HOME/runtime/cache"
  "$uv" python install --no-config --no-bin 3.12
  PYTHON_BIN="$("$uv" python find --no-config --managed-python --no-python-downloads 3.12)"
  usable_python "$PYTHON_BIN" || die "The private Python runtime could not start"
}

find_python
if [[ -z "$PYTHON_BIN" ]]; then install_python; fi

if [[ "$REMOTE" -eq 0 && -n "$SCRIPT_FILE" && -f "$SCRIPT_FILE" ]]; then
  SCRIPT_FILE="$(cd "$(dirname "$SCRIPT_FILE")" && pwd -P)/$(basename "$SCRIPT_FILE")"
  if [[ -f "$(dirname "$SCRIPT_FILE")/modsdk/tools/mcdk_cli.py" ]]; then
    SOURCE_SDK="$(dirname "$SCRIPT_FILE")/modsdk"
  fi
fi

FILES=(
  bin/mcdk bin/mc3dk tools/mcdk_cli.py tools/build_mod.py tools/validate_mod.py tools/obj_to_mesh.py
  mc3.d.ts mc3_types.lua README.md
  examples/hello-world/main.lua examples/hello-world/metadata.json examples/hello-world/icon.png
  examples/extra-collectibles/main.lua examples/extra-collectibles/metadata.json
  examples/extra-collectibles/icon.png examples/extra-collectibles/collectibles.mesh
  examples/extra-collectibles/collectibles.obj examples/extra-collectibles/collectibles.mtl
)

if [[ -z "$SOURCE_SDK" ]]; then
  [[ "$SDK_REF" =~ ^[A-Za-z0-9._/-]+$ ]] || die "Invalid GitHub revision"
  download "https://api.github.com/repos/mininxd/MC3D-Remix-Android/commits/$SDK_REF" "$WORK_DIR/revision.json"
  SDK_REF="$("$PYTHON_BIN" -I -c 'import json, re, sys; value = json.load(open(sys.argv[1]))["sha"]; assert re.fullmatch(r"[0-9a-f]{40}", value); print(value)' "$WORK_DIR/revision.json")"
  printf 'Downloading SDK files from revision %s…\n' "$SDK_REF"
else
  printf 'Copying the SDK into its own installation directory…\n'
fi

for file in "${FILES[@]}"; do
  mkdir -p "$WORK_DIR/sdk/$(dirname "$file")"
  if [[ -n "$SOURCE_SDK" ]]; then
    [[ -f "$SOURCE_SDK/$file" ]] || die "Missing SDK source file: $file"
    cp "$SOURCE_SDK/$file" "$WORK_DIR/sdk/$file"
  else
    download "https://raw.githubusercontent.com/mininxd/MC3D-Remix-Android/$SDK_REF/modsdk/$file" "$WORK_DIR/sdk/$file"
  fi
done

if [[ -n "$SOURCE_SDK" && -n "$SCRIPT_FILE" && -f "$SCRIPT_FILE" ]]; then
  cp "$SCRIPT_FILE" "$WORK_DIR/install_sdk.sh"
else
  download "https://raw.githubusercontent.com/mininxd/MC3D-Remix-Android/$SDK_REF/install_sdk.sh" "$WORK_DIR/install_sdk.sh"
fi

cp -R "$WORK_DIR/sdk/." "$SDK_HOME/"
cp "$WORK_DIR/install_sdk.sh" "$SDK_HOME/install_sdk.sh"
chmod 0755 "$SDK_HOME/bin/mcdk" "$SDK_HOME/bin/mc3dk"
printf '%s\n' "$PYTHON_BIN" > "$SDK_HOME/.python-path"
{
  printf '#!/usr/bin/env bash\n# MCDK SDK launcher\nset -euo pipefail\nSDK_HOME=%q\nPYTHON=%q\n' "$SDK_HOME" "$PYTHON_BIN"
  cat <<'LAUNCHER'
if [[ ! -x "$PYTHON" ]]; then
  printf 'SDK runtime is missing. Rerun install_sdk.sh to repair this installation.\n' >&2
  exit 1
fi
exec "$PYTHON" -I "$SDK_HOME/tools/mcdk_cli.py" "$@"
LAUNCHER
} > "$WORK_DIR/mcdk"
for command_name in mcdk mc3dk; do
  install -m 0755 "$WORK_DIR/mcdk" "$BIN_DIR/$command_name"
done
printf '%s\n' "$BIN_DIR/mcdk" "$BIN_DIR/mc3dk" > "$SDK_HOME/.mcdk-launchers"
if [[ -f "$SDK_HOME/.mc3dr-sdk-launcher" ]]; then
  previous_launcher=""
  IFS= read -r previous_launcher < "$SDK_HOME/.mc3dr-sdk-launcher" || true
  if [[ "$(basename "$previous_launcher")" == mc3dr ]]; then remove_owned_launcher "$previous_launcher"; fi
fi

printf '\nInstalled mcdk: %s\nAlias mc3dk: %s\nSDK files: %s\n' "$BIN_DIR/mcdk" "$BIN_DIR/mc3dk" "$SDK_HOME"
printf 'No Git checkout or Python commands are needed to use the installed SDK.\n'
case ":$PATH:" in
  *":$BIN_DIR:"*) printf 'Ready: mcdk init "My Mod" --lua\n' ;;
  *) printf 'Add the command directory to your shell profile:\n  export PATH=%q:"$PATH"\n' "$BIN_DIR" ;;
esac
