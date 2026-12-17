#!/bin/bash
# Builds newlib with the installed clang for each variant in llvmToolchain/variants.sh that wants it, and
# installs its headers and libraries as <llvm>/lib/clang-runtimes/<variant>/{include,lib}. Each
# variant is its own build (clang has no gcc-style multilib build), configured like the gcc one.
#
# usage: install-newlib-llvm.sh <newlib source> <build dir> <llvm install dir> <make jobs, e.g. j8>
set -euo pipefail

src=$(realpath "$1")
build=$2
llvm=$3
jobs=$4
# shellcheck source=../llvmToolchain/variants.sh
source "$(dirname "$0")/../llvmToolchain/variants.sh"

for variant in "${tinker_variants[@]}"; do
	IFS='|' read -r dir triple flags parts _ <<< "$variant"
	[[ " $parts " == *" newlib "* ]] || continue
	out=$(realpath -m "$build/${dir//\//_}")
	rm -rf "$out" "$llvm/lib/clang-runtimes/$dir/include"
	mkdir -p "$out/build"
	cc="$llvm/bin/clang --target=$triple $flags"
	(
		cd "$out/build"
		# the top-level configure wants a host compiler too
		CC="$llvm/bin/clang" \
		CC_FOR_TARGET=$cc \
		AS_FOR_TARGET="$cc -c" \
		LD_FOR_TARGET="$llvm/bin/ld.lld" \
		AR_FOR_TARGET="$llvm/bin/llvm-ar" \
		NM_FOR_TARGET="$llvm/bin/llvm-nm" \
		RANLIB_FOR_TARGET="$llvm/bin/llvm-ranlib" \
		OBJCOPY_FOR_TARGET="$llvm/bin/llvm-objcopy" \
		OBJDUMP_FOR_TARGET="$llvm/bin/llvm-objdump" \
		READELF_FOR_TARGET="$llvm/bin/llvm-readelf" \
		STRIP_FOR_TARGET="$llvm/bin/llvm-strip" \
		CFLAGS_FOR_TARGET='-Os' \
		"$src/configure" --prefix="$out/install" --target="$triple" --disable-multilib \
			--disable-newlib-atexit-dynamic-alloc --disable-werror --disable-newlib-supplied-syscalls --disable-libgloss
		make -"$jobs"
		make install
	)
	mkdir -p "$llvm/lib/clang-runtimes/$dir"
	cp -a "$out/install/$triple/include" "$out/install/$triple/lib" "$llvm/lib/clang-runtimes/$dir/"
done
