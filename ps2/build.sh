#!/bin/sh
# Builds the PS2 port inside a container made from ps2/Dockerfile (ps2dev/ps2dev + make).
# Usage: ps2/build.sh [make arguments]     e.g.  ps2/build.sh DISC=2    ps2/build.sh objs -k
#        ps2/build.sh clean                removes build/ps2 (done on the host: a delete made
#                                          inside the container is not always seen right away
#                                          by the next container on Docker Desktop for macOS)
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
if [ "$1" = "clean" ]; then
    rm -rf "$ROOT/build/ps2"
    exit 0
fi
IMAGE=bio2-ps2dev
if ! docker image inspect "$IMAGE" >/dev/null 2>&1; then
    docker build -q -t "$IMAGE" "$ROOT/ps2" >/dev/null
fi
exec docker run --rm -v "$ROOT":/src -w /src "$IMAGE" sh -c "make -f ps2/Makefile -j\$(nproc) $*"
