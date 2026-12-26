#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/../.."
sdk=${SDK:-../XboxXBE-Recomp}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
# Link only the host portions of mod_world. The draw test supplies guest memory and matrix submissions.
"${CXX:-c++}" -std=c++20 -O1 -DMC3DR_MOD_HOST_TEST -ffunction-sections -fdata-sections \
    -Inative/compat -I"$sdk/harness/compat" -Inative -Isrc -I"$sdk/runtime" -Igenerated/game \
    -include native/compat/crt.h $(pkg-config --cflags lua5.4) modsdk/tests/sdk_preview.cpp \
    src/game/mod_{log,scale,sdk,world,lua,lua_car,lua_ui,lua_memory}.cpp \
    -Wl,--gc-sections -pthread $(pkg-config --libs lua5.4) -o "$out/sdk_preview"
timeout 20 "$out/sdk_preview" "$@"
