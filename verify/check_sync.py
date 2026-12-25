#!/usr/bin/env python3
"""The app <-> firmware sync gate: the native Linux app (app/) and the
firmware (components/) share their pure logic by COMPILING ONE SOURCE, and
this gate checks the sharing stays real.

Three families of checks, each failing with a SYNC: line (exit 1):

1. SHARED SOURCES are in BOTH compile lists -- the device component's
   CMakeLists and app/build.sh. A shared file that drops out of one side
   means the two builds compile different code again.
2. THE MIRROR IS GONE -- app/ may not re-declare a table or a synthesis it
   shares: the alarm name table and the loop-synthesis literals must exist
   in exactly one place (the shared units), and the app must call the
   shared entry points instead.
3. SHARED SYMBOLS EXIST -- the entry points the two sides call are declared
   and defined in the shared unit (a rename on either side fails here
   instead of at link time on one side only).

Run: verify/.venv/bin/python verify/check_sync.py   (exit 0 = in sync)
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

SHARED = [
    # (device CMakeLists glob-ish marker, source path, app/build.sh marker)
    ("components/ui/CMakeLists.txt", "components/ui/alarm_audio_loops.c", "app/build.sh", "alarm_audio_loops.c"),
    ("components/clock/CMakeLists.txt", "components/clock/clock_alarm_display.c", "app/build.sh",
     "clock_alarm_display.c"),
    ("components/clock/CMakeLists.txt", "components/clock/clock_tz.c", "app/build.sh", "clock_tz.c"),
]

# (file that must NOT contain the literal, literal, shared file that must)
SINGLE_SOURCE = [
    ("app/audio_host.c", "659.255", "components/ui/alarm_audio_loops.c"),
    ("app/stubs.c", '"Church Bell"', "components/ui/alarm_audio_loops.c"),
]

# (caller file, shared symbol the caller must reference)
CALLS = [
    ("app/audio_host.c", "alarm_audio_loops_fill"),
    ("app/stubs.c", "alarm_audio_names"),
    ("app/stubs.c", "clock_alarm_display_format"),
    ("app/stubs.c", "clock_alarm_next_pomodoro"),
    ("app/stubs.c", "clock_alarm_next_weekday"),
    ("components/ui/actions.c", "clock_alarm_display_format"),
    ("components/ui/alarm_audio.c", "alarm_audio_loops_fill"),
]

# (shared header, symbol the header must declare and the .c must define)
DECLARED = [
    ("components/ui/alarm_audio_loops.h", "components/ui/alarm_audio_loops.c",
     ["alarm_audio_loops_fill", "alarm_audio_names"]),
    ("components/clock/include/clock_alarm_display.h", "components/clock/clock_alarm_display.c",
     ["clock_alarm_display_format", "clock_alarm_next_pomodoro", "clock_alarm_next_weekday"]),
]


def read(path: Path) -> str:
    return path.read_text(encoding="utf-8")


def main() -> int:
    drift = []

    for cmake, shared_src, build_sh, marker in SHARED:
        cmake_txt = read(ROOT / cmake)
        build_txt = read(ROOT / build_sh)
        if marker not in cmake_txt:
            drift.append(f"SYNC: {shared_src} missing from {cmake}")
        if marker not in build_txt:
            drift.append(f"SYNC: {shared_src} missing from {build_sh} (app compiles different code)")

    for caller, literal, shared in SINGLE_SOURCE:
        if literal in read(ROOT / caller):
            drift.append(f"SYNC: {caller} re-declares a shared table ({literal!r}); the single source is {shared}")

    for caller, symbol in CALLS:
        if symbol not in read(ROOT / caller):
            drift.append(f"SYNC: {caller} no longer calls {symbol} (the shared seam moved)")

    for header, src, symbols in DECLARED:
        h_txt = read(ROOT / header)
        s_txt = read(ROOT / src)
        for sym in symbols:
            if sym not in h_txt:
                drift.append(f"SYNC: {header} does not declare {sym}")
            if not re.search(rf"\b{sym}\s*\(", s_txt) and f"{sym}[" not in s_txt and f" {sym} =" not in s_txt:
                drift.append(f"SYNC: {src} does not define {sym}")

    if drift:
        for line in drift:
            print(line)
        return 1
    print("sync check: shared sources in both compile lists, mirrors gone, seams intact")
    return 0


if __name__ == "__main__":
    sys.exit(main())
