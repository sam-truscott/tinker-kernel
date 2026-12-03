#!/bin/bash
# Installs the Tinker C runtime into the arm-eabi toolchain, beside (not inside) newlib's libc.a:
#   lib/libtinker.a  the Tinker API, arch glue and newlib's system call stubs
#   lib/crt0.o       program entry point (gcc links crt0.o by default)
#   include/*.h      the Tinker API headers
#   <gcc install dir>/specs  appends -ltinker to the default link so programs need no extra flags
# newlib itself is stock, so this is all that has to be redone when the Tinker API changes.
#
# usage: install-tinker-arm.sh <repo root> <toolchain dir>
set -euo pipefail

root=$1
toolchain=$2/arm-eabi
sysroot=$toolchain/arm-eabi
ar=$toolchain/bin/arm-eabi-ar
gcc=$toolchain/bin/arm-eabi-gcc

api_lib=$(ls "$root"/api/build/libs/api/static/tinkerArm4Soft/debug/*.a)
arch_lib=$(ls "$root"/archArm/build/libs/archArm/static/tinkerArm4Soft/debug/*.a)
runtime_lib=$(ls "$root"/libtinker/build/libs/libtinker/static/debug/*.a)

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"

# crt0 is installed on its own; the rest of the runtime becomes libtinker.a
"$ar" x "$runtime_lib" tinker_crt0.o
printf 'create libtinker.a\naddlib %s\naddlib %s\naddlib %s\ndelete tinker_crt0.o\nsave\nend\n' \
	"$api_lib" "$arch_lib" "$runtime_lib" | "$ar" -M

install -D -m 644 libtinker.a "$sysroot/lib/libtinker.a"
install -D -m 644 tinker_crt0.o "$sysroot/lib/crt0.o"

install -m 644 "$root"/api/src/api/headers/*.h "$sysroot/include/"
install -m 644 "$root"/base/src/base/headers/*.h "$sysroot/include/"
install -m 644 "$root"/archArm/src/archArm/headers/tgt_mem.h "$sysroot/include/"
install -m 644 "$root"/archArm/src/archArm/headers/arm5/tgt_io.h "$sysroot/include/"

# gcc reads a file called specs from its install directory; + appends to the default libraries,
# and -nostdlib (the kernel and its tests) skips them
gcc_dir=$("$gcc" -print-search-dirs | sed -n 's/^install: //p')
printf '*lib:\n+ -ltinker -lc\n' > "$gcc_dir/specs"
