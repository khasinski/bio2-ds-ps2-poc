#!/bin/sh
# Compile the game's TIM parser with the PS2's 32-bit data layout.
set -eu
root=$(cd "$(dirname "$0")/../../.." && pwd)
exec docker run --rm --platform linux/386 -v "$root":/src:ro -w /src i386/alpine:3.20 sh -ec '
    apk add --no-cache gcc musl-dev >/dev/null
    gcc -m32 -std=gnu89 -O2 -ffunction-sections -fdata-sections -Wl,--gc-sections \
        -DPLATFORM_PS2 -Ips2/include/psyq -Ips2/include/bridge \
        ps2/tests/gpu/test_tim.c ps2/src/mock/libgpu.c -o /tmp/test_tim
    /tmp/test_tim'
