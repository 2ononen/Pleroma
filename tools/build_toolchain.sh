#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# PLEROMA: build the nds32 v3f toolchain (GCC 4.9.4, ABI2 FP+, hardware single float) from Andes's public sources,
# the AndeSight v3.2.5 release branches on github.com/andestech. newlib stands in for Andes's (closed) mculib.
#
#   tools/build_toolchain.sh [prefix]          default prefix: ./toolchain   (~10 min on 4 cores)
#   then: PATH=<prefix>/bin:$PATH make -C device SDK=/path/to/MVsB1_Base_SDK
#
# Needs: gcc g++ make git, libgmp-dev libmpfr-dev libmpc-dev, texinfo flex bison.
# Notes, learned the hard way:
#  - a modern host GCC miscompiles GCC 4.9 unless -fno-lifetime-dse (cc1 then crashes at random);
#  - GCC 15 defaults to C23, where GCC 4.9's old-style declarations fail to compile: -std=gnu11 (CC above);
#  - this public GCC has an internal error with -mext-dsp on some integer code (Molecular's effects): PLEROMA's core
#    compiles cleanly with it, as the device Makefile uses.
set -e
# GCC 4.9's own sources are old C and C++: newer host compilers default to C23 / C++17, which reject them
export CC="${CC:-gcc} -std=gnu11" CXX="${CXX:-g++} -std=gnu++98"
PREFIX=$(mkdir -p "${1:-toolchain}" && cd "${1:-toolchain}" && pwd)
BR=ast-v3_2_5-release-v3
J=$(nproc 2>/dev/null || echo 2)
WORK=$(mktemp -d)
cd "$WORK"
echo "building in $WORK, installing to $PREFIX, $J jobs"
for r in binutils gcc newlib; do git clone -q --depth 1 -b $BR https://github.com/andestech/$r nds-$r; done
echo "sources: cloned"
ln -s ../nds-newlib/newlib nds-gcc/newlib
ln -s ../nds-newlib/libgloss nds-gcc/libgloss

mkdir b-binutils && cd b-binutils
CFLAGS="-O2 -fcommon -w" ../nds-binutils/configure --target=nds32le-elf --prefix="$PREFIX" --with-arch=v3f \
    --disable-werror --disable-nls --disable-gdb --disable-sim --disable-gprof > cfg.log
make -j"$J" MAKEINFO=true > make.log
make install MAKEINFO=true > inst.log
test -x "$PREFIX/bin/nds32le-elf-as"
echo "binutils: installed"
cd ..

export PATH="$PREFIX/bin:$PATH"
mkdir b-gcc && cd b-gcc
CFLAGS="-O2 -fcommon -fno-strict-aliasing -w" \
CXXFLAGS="-O2 -std=gnu++98 -fpermissive -fno-lifetime-dse -fno-strict-aliasing -fno-delete-null-pointer-checks -w" \
../nds-gcc/configure --target=nds32le-elf --prefix="$PREFIX" --with-arch=v3f --with-cpu=n10 --with-float=hard \
    --with-nds32-lib=newlib --with-newlib --enable-languages=c --disable-nls --disable-shared --disable-threads \
    --disable-libssp --disable-libquadmath --disable-libgomp --disable-libatomic --disable-libsanitizer \
    --disable-multilib --disable-werror --enable-default-relax=no --enable-Os-default-ifc=no \
    --enable-Os-default-ex9=no CFLAGS_FOR_TARGET="-O2 -g" > cfg.log
make -j"$J" MAKEINFO=true > make.log
make install MAKEINFO=true > inst.log
cd /
rm -rf "$WORK"
"$PREFIX/bin/nds32le-elf-gcc" --version > /dev/null    # (fails the script if the compiler is not there)
echo "gcc: installed"
echo "toolchain in $PREFIX"
