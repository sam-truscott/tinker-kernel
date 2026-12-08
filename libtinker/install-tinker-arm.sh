#!/bin/bash
# Installs the Tinker C runtime into the arm-eabi toolchain, beside (not inside) newlib's libc.a:
#   lib/libtinker.a  the Tinker API, arch glue and newlib's system call stubs
#   lib/crt0.o       program entry point (gcc links crt0.o by default)
#   include/*.h      the Tinker API headers
#   <gcc install dir>/specs  appends -ltinker to the default link so programs need no extra flags
# newlib itself is stock, so this is all that has to be redone when the Tinker API changes.
#
# newlib is built for every multilib of gcc (see newlib/build.gradle), so libc.a exists once per
# floating point ABI/architecture. The soft-float copy in lib/ is what the Pi 1 links and what every
# multilib without its own copy falls back to (gcc searches the multilib directory first, then lib/).
# ld rejects mixing the soft-float and hard-float ABIs, so the hard-float multilibs that the Pi 2
# (Cortex-A7, VFPv4/NEON) can select get a hard-float build of libtinker.a and crt0.o beside their
# libc.a. A multilib directory that doesn't exist (a toolchain built before newlib was multilib) is
# skipped, so this still succeeds against an older toolchain.
#
# usage: install-tinker-arm.sh <repo root> <toolchain dir>
set -euo pipefail

root=$1
toolchain=$2/arm-eabi
sysroot=$toolchain/arm-eabi
ar=$toolchain/bin/arm-eabi-ar
gcc=$toolchain/bin/arm-eabi-gcc

# multilib directories (see arm-eabi-gcc -print-multi-lib) that take the hard-float build
hard_float_multilibs=(thumb/v7-a+fp/hard thumb/v7-a+simd/hard thumb/v7ve+simd/hard)

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# Builds <work>/<platform>/libtinker.a and tinker_crt0.o from the libraries Gradle built for that platform
package_runtime() {
	local platform=$1
	local api_lib arch_lib runtime_lib
	api_lib=$(ls "$root"/api/build/libs/api/static/"$platform"/debug/*.a)
	arch_lib=$(ls "$root"/archArm/build/libs/archArm/static/"$platform"/debug/*.a)
	runtime_lib=$(ls "$root"/libtinker/build/libs/libtinker/static/"$platform"/debug/*.a)
	mkdir "$work/$platform"
	(
		cd "$work/$platform"
		# crt0 is installed on its own; the rest of the runtime becomes libtinker.a
		"$ar" x "$runtime_lib" tinker_crt0.o
		printf 'create libtinker.a\naddlib %s\naddlib %s\naddlib %s\ndelete tinker_crt0.o\nsave\nend\n' \
			"$api_lib" "$arch_lib" "$runtime_lib" | "$ar" -M
	)
}

# install_runtime <platform> <lib directory>
install_runtime() {
	install -D -m 644 "$work/$1/libtinker.a" "$2/libtinker.a"
	install -D -m 644 "$work/$1/tinker_crt0.o" "$2/crt0.o"
}

package_runtime tinkerArm6
install_runtime tinkerArm6 "$sysroot/lib"

package_runtime tinkerArm7Hard
for multilib in "${hard_float_multilibs[@]}"; do
	if [ -f "$sysroot/lib/$multilib/libc.a" ]; then
		install_runtime tinkerArm7Hard "$sysroot/lib/$multilib"
		echo "installed the hard-float runtime in lib/$multilib"
	else
		echo "no lib/$multilib/libc.a, skipping its runtime (toolchain without the newlib multilibs)"
	fi
done

install -m 644 "$root"/api/src/api/headers/*.h "$sysroot/include/"
install -m 644 "$root"/base/src/base/headers/*.h "$sysroot/include/"
install -m 644 "$root"/archArm/src/archArm/headers/tgt_mem.h "$sysroot/include/"
install -m 644 "$root"/archArm/src/archArm/headers/arm5/tgt_io.h "$sysroot/include/"

# gcc reads a file called specs from its install directory; + appends to the default libraries,
# and -nostdlib (the kernel and its tests) skips them
gcc_dir=$("$gcc" -print-search-dirs | sed -n 's/^install: //p')
printf '*lib:\n+ -ltinker -lc\n' > "$gcc_dir/specs"
