#!/bin/sh
# Build the 32-bit x86 host version (Mesa GLES) for fast iteration on the renderer.
# Usage: sh a30/build_host.sh [extra make args]
set -e
HERE=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$HERE/.." && pwd)
IMAGE=${A30_HOST_IMAGE:-jgr-host-i386:build}
docker run --rm --user "$(id -u):$(id -g)" -v "$ROOT:/src" -w /src "$IMAGE" \
  bash -lc "make -f Makefile.host -j\$(nproc) BUILD=build-host TARGET=mkds-host $* && make -f Makefile.host -j\$(nproc) BUILD=build-host-es2 TARGET=mkds-host-es2 GLES2=1 $*"
ls -l "$ROOT/mkds-host" "$ROOT/mkds-host-es2"
