#!/bin/bash
# Builds compiler-rt's builtins (what -lgcc was: integer division, 64-bit shifts, soft-float, ...)
# with the installed clang for each variant in variants.sh, and installs each as
# <llvm>/lib/clang-runtimes/<variant>/lib/libclang_rt.builtins.a
#
# usage: install-compiler-rt.sh <llvm-project source> <build dir> <llvm install dir>
set -euo pipefail

src=$1
build=$2
llvm=$3
# shellcheck source=variants.sh
source "$(dirname "$0")/variants.sh"

for variant in "${tinker_variants[@]}"; do
	IFS='|' read -r dir triple flags parts options <<< "$variant"
	[[ " $parts " == *" builtins "* ]] || continue
	out=$build/${dir//\//_}
	rm -rf "$out"
	# word splitting is wanted: options is a list of CMake options
	# shellcheck disable=SC2086
	cmake -G Ninja -S "$src/compiler-rt/lib/builtins" -B "$out" $options \
		-DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_SYSTEM_NAME=Generic \
		-DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
		-DCMAKE_C_COMPILER="$llvm/bin/clang" \
		-DCMAKE_CXX_COMPILER="$llvm/bin/clang++" \
		-DCMAKE_ASM_COMPILER="$llvm/bin/clang" \
		-DCMAKE_AR="$llvm/bin/llvm-ar" \
		-DCMAKE_NM="$llvm/bin/llvm-nm" \
		-DCMAKE_RANLIB="$llvm/bin/llvm-ranlib" \
		-DCMAKE_C_COMPILER_TARGET="$triple" \
		-DCMAKE_CXX_COMPILER_TARGET="$triple" \
		-DCMAKE_ASM_COMPILER_TARGET="$triple" \
		-DCMAKE_C_FLAGS="$flags" \
		-DCMAKE_CXX_FLAGS="$flags" \
		-DCMAKE_ASM_FLAGS="$flags" \
		-DCOMPILER_RT_BAREMETAL_BUILD=ON \
		-DCOMPILER_RT_DEFAULT_TARGET_ONLY=ON \
		-DCOMPILER_RT_BUILTINS_ENABLE_PIC=OFF \
		-DLLVM_ENABLE_PER_TARGET_RUNTIME_DIR=ON
	ninja -C "$out"
	install -D -m 644 "$(find "$out/lib" -name 'libclang_rt.builtins*.a')" \
		"$llvm/lib/clang-runtimes/$dir/lib/libclang_rt.builtins.a"
done

# how clang picks a variant from a program's flags
install -m 644 "$(dirname "$0")/multilib.yaml" "$llvm/lib/clang-runtimes/multilib.yaml"
