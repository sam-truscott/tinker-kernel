#!/bin/bash
# Installs the Tinker C runtime into the aarch64-elf toolchain, beside (not inside) newlib's libc.a,
# the same way install-tinker-arm.sh does for arm-eabi:
#   lib/libtinker.a  the Tinker API, arch glue and newlib's system call stubs
#   lib/crt0.o       program entry point (gcc links crt0.o by default)
#   include/*.h      the Tinker API headers
#   <gcc install dir>/specs  appends -ltinker to the default link so programs need no extra flags
# newlib itself is stock, so this is all that has to be redone when the Tinker API changes.
# aarch64-elf has a single multilib, so there is only one copy of each.
#
# usage: install-tinker-aarch64.sh <repo root> <toolchain dir>
set -euo pipefail

root=$1
toolchain=$2/aarch64-elf
sysroot=$toolchain/aarch64-elf
ar=$toolchain/bin/aarch64-elf-ar
gcc=$toolchain/bin/aarch64-elf-gcc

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
install -D -m 644 "$work/libtinker.a" "$sysroot/lib/libtinker.a"
install -D -m 644 "$work/tinker_crt0.o" "$sysroot/lib/crt0.o"

install -m 644 "$root"/api/src/api/headers/*.h "$sysroot/include/"
install -m 644 "$root"/base/src/base/headers/*.h "$sysroot/include/"
install -m 644 "$root"/archAArch64/src/archAArch64/headers/tgt_mem.h "$sysroot/include/"
install -m 644 "$root"/archAArch64/src/archAArch64/headers/arm8/tgt_io.h "$sysroot/include/"

# gcc reads a file called specs from its install directory; + appends to the default libraries,
# and -nostdlib (the kernel and its tests) skips them
gcc_dir=$("$gcc" -print-search-dirs | sed -n 's/^install: //p')
printf '*lib:\n+ -ltinker -lc\n' > "$gcc_dir/specs"
