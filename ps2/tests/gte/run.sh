#!/bin/sh
# Runs the GTE host unit tests in a 32-bit (ILP32: 32-bit long, as on the EE) container.
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
exec docker run --rm --platform linux/386 -v "$ROOT":/src -w /src i386/alpine:3.20 sh -c '
  apk add --no-cache gcc musl-dev >/dev/null &&
  gcc -m32 -std=gnu89 -O1 -fwrapv -fno-strict-aliasing -fno-builtin-catan -fno-builtin-csin -fno-builtin-ccos -w \
      -DPLATFORM_PS2 -Ips2/include/psyq -o /tmp/gte_test \
      ps2/tests/gte/gte_test.c ps2/src/mock/gte_inline.c ps2/src/mock/libgte.c -lm &&
  /tmp/gte_test'
