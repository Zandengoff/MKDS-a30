#!/bin/sh
# Build the A30 award-cutscene test build: boots straight into the cup-award cutscene and loops it.
# Usage: sh a30/build_award_test.sh
set -e
HERE=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$HERE/.." && pwd)
IMAGE=${A30_IMAGE:-a30-toolchain:latest}
docker run --rm --user "$(id -u):$(id -g)" -v "$ROOT:/src" -w /src "$IMAGE" \
  bash -lc "make -f Makefile.a30 -j\$(nproc) MIYOO=1 BUILD=build-a30-award-test TARGET=mkds-a30-award-test EXTRA_DEFS=-DMKDS_AWARD_TEST"
ls -l "$ROOT/mkds-a30-award-test"
