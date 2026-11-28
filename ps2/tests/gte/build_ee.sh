#!/bin/sh
# Link the existing numerical checks to the same EE objects used by the game.
set -eu
root=$(cd "$(dirname "$0")/../../.." && pwd)
"$root/ps2/build.sh" elf
docker run --rm -v "$root":/src -w /src bio2-ps2dev sh -ec '
    mkdir -p build/ps2/tests
    cc=mips64r5900el-ps2-elf-gcc
    $cc -D_EE -DPLATFORM_PS2 -Dprintf=psx_printf -Ips2/include/psyq -std=gnu89 \
        -fpermissive -fcommon -w -O2 -G0 -c ps2/tests/gte/gte_test.c -o /tmp/test.o
    $cc -T$PS2SDK/ee/startup/linkfile -L$PS2SDK/ee/lib /tmp/test.o \
        build/ps2/DISC1/mock/gte_inline.o build/ps2/DISC1/mock/libgte.o \
        build/ps2/DISC1/native/ps2_log.o -ldebug -lc -lm -lkernel -o build/ps2/tests/geometry.elf'
