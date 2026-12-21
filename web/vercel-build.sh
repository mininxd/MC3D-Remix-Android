#!/usr/bin/env bash
set -euo pipefail

# Builds web/ (Compose Multiplatform + Miuix Wasm) on Vercel or any clean Linux host.
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
TOOLS_CACHE="/tmp/mc3dr-vercel-tools"
mkdir -p "$TOOLS_CACHE"

ensure_jdk17() {
  if command -v javac >/dev/null 2>&1; then
    local ver
    ver="$(javac -version 2>&1 | sed -n 's/.* \([0-9][0-9]*\).*/\1/p' | head -n1 || true)"
    if [[ -n "$ver" && "$ver" -ge 17 ]]; then
      return 0
    fi
  fi

  local jdk_dir="$TOOLS_CACHE/jdk17"
  if [[ ! -x "$jdk_dir/bin/javac" ]]; then
    local arch
    arch="$(uname -m)"
    local api_arch="x64"
    if [[ "$arch" == "aarch64" || "$arch" == "arm64" ]]; then
      api_arch="aarch64"
    fi
    echo "Installing Temurin JDK 17 ($api_arch) for Miuix Wasm build..."
    rm -rf "$jdk_dir" && mkdir -p "$jdk_dir"
    curl -fsSL "https://api.adoptium.net/v3/binary/latest/17/ga/linux/${api_arch}/jdk/hotspot/normal/eclipse" \
      | tar -xz -C "$jdk_dir" --strip-components=1
  fi
  export JAVA_HOME="$jdk_dir"
  export PATH="$JAVA_HOME/bin:$PATH"
}

run_gradle_wasm() {
  if [[ -f "$REPO_DIR/gradlew" ]]; then
    (cd "$REPO_DIR" && chmod +x ./gradlew && ./gradlew -p "$SCRIPT_DIR" wasmJsBrowserDistribution --no-daemon)
    return 0
  fi

  # Fallback when Vercel Root Directory is set strictly to `web/` (repo root excluded).
  local gradle_bin=""
  if command -v gradle >/dev/null 2>&1; then
    gradle_bin="gradle"
  else
    local g_dir="$TOOLS_CACHE/gradle-8.9"
    if [[ ! -x "$g_dir/bin/gradle" ]]; then
      echo "Downloading Gradle 8.9 for standalone web/ build..."
      curl -fsSL "https://services.gradle.org/distributions/gradle-8.9-bin.zip" -o "$TOOLS_CACHE/gradle.zip"
      if command -v unzip >/dev/null 2>&1; then
        unzip -q "$TOOLS_CACHE/gradle.zip" -d "$TOOLS_CACHE"
      elif command -v python3 >/dev/null 2>&1; then
        python3 -m zipfile -e "$TOOLS_CACHE/gradle.zip" "$TOOLS_CACHE"
      else
        (cd "$TOOLS_CACHE" && jar xf "$TOOLS_CACHE/gradle.zip")
      fi
      chmod +x "$g_dir/bin/gradle"
      rm -f "$TOOLS_CACHE/gradle.zip"
    fi
    gradle_bin="$g_dir/bin/gradle"
  fi
  (cd "$SCRIPT_DIR" && "$gradle_bin" wasmJsBrowserDistribution --no-daemon)
}

ensure_jdk17
run_gradle_wasm
ls -lh "$SCRIPT_DIR/build/dist/wasmJs/productionExecutable/"
