#!/bin/bash
# Installs the Tinker C runtime into the LLVM toolchain's 32-bit ARM runtime variants, beside (not inside) newlib's libc.a:
#   lib/libtinker.a  the Tinker API, arch glue and newlib's system call stubs
#   lib/crt0.o       program entry point (the apps link it with -l:crt0.o)
#   include/*.h      the Tinker API headers
# newlib itself is stock, so this is all that has to be redone when the Tinker API changes.
#
# clang picks the variant from the program's flags (llvmToolchain/multilib.yaml), and lld rejects mixing the soft-float
# and hard-float ABIs, so each variant whose newlib an app links gets a runtime built for it: armv6_soft (the Pi 1 newlib
# app, soft-float) and armv7a_hard_neon (the Pi 2 one, hard-float ABI with VFPv4/NEON).
#
# usage: install-tinker-arm.sh <repo root> <toolchain dir>
set -euo pipefail

root=$1
runtimes=$2/llvm/lib/clang-runtimes/arm-none-eabi
ar=$2/llvm/bin/llvm-ar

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

# install_runtime <platform> <variant>
install_runtime() {
	local variant=$runtimes/$2
	install -D -m 644 "$work/$1/libtinker.a" "$variant/lib/libtinker.a"
	install -D -m 644 "$work/$1/tinker_crt0.o" "$variant/lib/crt0.o"
	install -m 644 "$root"/api/src/api/headers/*.h "$variant/include/"
	install -m 644 "$root"/base/src/base/headers/*.h "$variant/include/"
	install -m 644 "$root"/archArm/src/archArm/headers/tgt_mem.h "$variant/include/"
	install -m 644 "$root"/archArm/src/archArm/headers/arm5/tgt_io.h "$variant/include/"
	echo "installed the $1 runtime in $2"
}

package_runtime tinkerArm6
install_runtime tinkerArm6 armv6_soft

package_runtime tinkerArm7Hard
install_runtime tinkerArm7Hard armv7a_hard_neon
