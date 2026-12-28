#!/bin/sh
# Cross-build the A30 game in the shared a30-toolchain image.
# Usage: sh a30/build.sh [extra make args]
set -e
HERE=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$HERE/.." && pwd)
IMAGE=${A30_IMAGE:-a30-toolchain:latest}
mkdir -p "$ROOT/build-a30-miyoo"
docker run --rm --user "$(id -u):$(id -g)" -v "$ROOT:/src" -w /src "$IMAGE" \
  bash -lc "make -f Makefile.a30 -j\$(nproc) MIYOO=1 BUILD=build-a30-miyoo TARGET=mkds-a30 $*"
ls -l "$ROOT/mkds-a30"
