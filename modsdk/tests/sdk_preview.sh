#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/../.."
sdk=${SDK:-../XboxXBE-Recomp}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
# Exercise the same record and profile assignments used by the game.
python3 - "$out/guest.cpp" <<'PYTHON'
from pathlib import Path
import re
import sys

source = Path('generated/game/x86_recomp.36.cpp').read_text()
pending = {'00271E20', '0026BD10', '00272010'}
seen = set()
with open(sys.argv[1], 'w') as out:
    print('#include "x86_recomp_shared.h"', file=out)
    # Include the garage's end-of-frame choice and selection snapshot.
    for unit, addr in [(41, '002C4230'), (17, '00138750'), (41, '002C84D0'), (41, '002BD910'),
                       (16, '00128BE0'), (16, '00128C20'), (18, '00144AD0'), (39, '002A2B30'),
                       (7, '0008B910'), (7, '0008B970'), (7, '0008C750'), (29, '00200650')]:
        camera = Path(f'generated/game/x86_recomp.{unit}.cpp').read_text()
        start = camera.index('X86_FUNC(__imp__sub_' + addr + ')')
        end = camera.index('X86_WEAK_FUNC(sub_' + addr, start)
        print(camera[start:camera.index('\n', end)], file=out)
    while pending:
        addr = pending.pop()
        seen.add(addr)
        start = source.index('X86_FUNC(__imp__sub_' + addr + ')')
        end = source.index('X86_WEAK_FUNC(sub_' + addr, start)
        body = source[start:source.index('\n', end)]
        print(body, file=out)
        pending.update(set(re.findall(r'\bsub_(\w+)\(ctx, base\)', body)) - seen)
    # Run the production placement path: a matrix-only mock missed a write
    # that erased phCollider's sleep pointer while CJ was on foot.
    helpers = Path('src/game/cheats_hook.cpp').read_text()
    print('#include "game/guest_mem_safe.h"\n#include <cmath>\nnamespace game::cheats {', file=out)
    for signature in ['void WriteRawMat34(', 'bool ReadColliderCgOffset(',
                      'void ComputeIcsMatFromInstMat(', 'void WriteGuestFloat(uint32_t va, float v) {',
                      'void SyncColliderNoSweepAfterPlace(']:
        start = helpers.index(signature)
        end = helpers.index('\n}\n', start) + 3
        print(helpers[start:end].replace('const float ics_mat34[12] = nullptr', 'const float ics_mat34[12]'), file=out)
    print('}', file=out)
PYTHON
# Link only the host portions of mod_world. The draw test supplies guest memory and matrix submissions.
"${CXX:-c++}" -std=c++20 -O1 -DMC3DR_MOD_HOST_TEST -ffunction-sections -fdata-sections \
    -Inative/compat -I"$sdk/harness/compat" -Inative -Isrc -I"$sdk/runtime" -Igenerated/game \
    -include native/compat/crt.h $(pkg-config --cflags lua5.4) modsdk/tests/sdk_preview.cpp "$out/guest.cpp" \
    src/game/race_orbit_cam.cpp src/game/mod_{log,cars,scale,sdk,world,radio,media,player,vehicle,controls,lua,lua_car,lua_ui,lua_memory,lua_radio}.cpp \
    -Wl,--gc-sections -pthread $(pkg-config --libs lua5.4) -o "$out/sdk_preview"
timeout 120 "$out/sdk_preview" "$@"
