#!/usr/bin/env python3
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    root = Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory(prefix="mc3dr-audio-tests-") as directory:
        work = Path(directory)
        # Replace platform boundaries; compile the production mixer, reverb, fallback and hooks.
        for name in (
            "common/options.h", "core/log.h", "cpu/x86_context.h",
            "game/mod_radio.h", "game/mod_media.h", "game/object_logger.h",
            "game/guest_mem_safe.h", "kernel/kernel.h", "xdk/hle.h",
        ):
            header = work / name
            header.parent.mkdir(parents=True, exist_ok=True)
            header.write_text('#pragma once\n#include "audio_test_runtime.h"\n')
        binary = work / "audio-regression"
        subprocess.run([
            os.environ.get("CXX", "g++"), "-std=c++20", "-pthread", "-O1", "-g",
            "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
            "-I", str(work), "-I", str(root / "tests"), "-I", str(root / "src"),
            str(root / "tests/audio_regression.cpp"), "-o", str(binary),
        ], check=True, timeout=120)
        subprocess.run([str(binary)], check=True, timeout=30)


if __name__ == "__main__":
    main()
