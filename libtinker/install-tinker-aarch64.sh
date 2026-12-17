#!/bin/bash
# Installs the Tinker C runtime into the LLVM toolchain's AArch64 runtime variant, beside (not inside) newlib's libc.a,
# the same way install-tinker-arm.sh does for 32-bit ARM:
#   lib/libtinker.a  the Tinker API, arch glue and newlib's system call stubs
#   lib/crt0.o       program entry point (the apps link it with -l:crt0.o)
#   include/*.h      the Tinker API headers
# newlib itself is stock, so this is all that has to be redone when the Tinker API changes. Only the aarch64 variant has
# newlib (aarch64_nofp has the builtins alone), so there is one copy of each.
#
# usage: install-tinker-aarch64.sh <repo root> <toolchain dir>
set -euo pipefail

root=$1
variant=$2/llvm/lib/clang-runtimes/aarch64-none-elf/aarch64
ar=$2/llvm/bin/llvm-ar

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

api_lib=$(ls "$root"/api/build/libs/api/static/tinkerArmAArch64/debug/*.a)
arch_lib=$(ls "$root"/archAArch64/build/libs/archAArch64/static/debug/*.a)
runtime_lib=$(ls "$root"/libtinker/build/libs/libtinkerAArch64/static/debug/*.a)

# crt0 is installed on its own; the rest of the runtime becomes libtinker.a
(
	cd "$work"
	"$ar" x "$runtime_lib" tinker_crt0.o
	printf 'create libtinker.a\naddlib %s\naddlib %s\naddlib %s\ndelete tinker_crt0.o\nsave\nend\n' \
		"$api_lib" "$arch_lib" "$runtime_lib" | "$ar" -M
)
install -D -m 644 "$work/libtinker.a" "$variant/lib/libtinker.a"
install -D -m 644 "$work/tinker_crt0.o" "$variant/lib/crt0.o"

install -m 644 "$root"/api/src/api/headers/*.h "$variant/include/"
install -m 644 "$root"/base/src/base/headers/*.h "$variant/include/"
install -m 644 "$root"/archAArch64/src/archAArch64/headers/tgt_mem.h "$variant/include/"
install -m 644 "$root"/archAArch64/src/archAArch64/headers/tgt_io.h "$variant/include/"
