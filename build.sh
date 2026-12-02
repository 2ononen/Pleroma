#!/bin/sh
# PLEROMA: the host tests (and, with "render", the audio and screens). Run from anywhere.
set -e
cd "$(dirname "$0")"
mkdir -p build/audio build/screens
CFLAGS="-std=gnu99 -O2 -Wall -Wextra -Wdouble-promotion -Werror=double-promotion -Wno-unused-function \
        -Wno-unused-parameter -Wno-sign-compare -Icore"
cc $CFLAGS -Wno-error=double-promotion tests/host.c -o build/host -lm
./build/host "$@"
