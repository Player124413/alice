#!/bin/sh
# Host-side tests for the Android port's pure logic: the touch layout model
# and the frame-budget governor. Neither file touches SDL or GL, so they run on
# the build machine and keep the device build honest without an emulator.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
cc=${CC:-cc}
out=${OUT:-$(mktemp -d)}
trap 'rm -rf "$out"' EXIT

"$cc" -std=gnu11 -O2 -Wall -Wextra -Werror -o "$out/touch_layout_test" \
    "$root/native/android/touch_layout.c" "$root/native/android/touch_layout_test.c" -lm
"$out/touch_layout_test"
echo "touch layout: PASS"

"$cc" -std=gnu11 -O2 -Wall -Wextra -Werror -o "$out/quality_test" \
    "$root/native/android/quality.c" "$root/native/android/quality_test.c" -lm
"$out/quality_test"
echo "frame governor: PASS"
