#!/bin/bash
# Installs the parts of an LLVM release tarball (LLVM-<version>-Linux-<arch>.tar.zst) that Tinker uses:
# clang (with its resource directory: headers and the host's sanitizer runtimes), lld, the binutils
# replacements and clangd (for editors). The rest of the release (flang, mlir, lldb, the static
# libraries, ...) is most of its 11GB and is never extracted. The bare-metal runtimes are built afterwards (install-compiler-rt.sh,
# newlib/install-newlib-llvm.sh).
#
# usage: install-llvm.sh <release tarball> <install dir>
set -euo pipefail

tarball=$1
prefix=$2
top=$(basename "$tarball" .tar.zst)

tools=(clang clang++ 'clang-[0-9]*' clangd lld ld.lld llvm-ar llvm-ranlib llvm-nm llvm-objcopy llvm-strip llvm-objdump
	llvm-readobj llvm-readelf llvm-size llvm-symbolizer llvm-addr2line llvm-cxxfilt llvm-strings)
members=("$top/lib/clang/")
for tool in "${tools[@]}"; do
	members+=("$top/bin/$tool")
done

# a reinstall replaces the release, not the runtimes in lib/clang-runtimes
rm -rf "$prefix/bin" "$prefix/lib/clang"
mkdir -p "$prefix"
# the release is compressed with a long window, which zstd refuses to decompress unless told
tar -x -I 'zstd -d --long=31' -f "$tarball" -C "$prefix" --strip-components=1 --wildcards "${members[@]}"
# the release keeps the symbol tables, a tenth of each executable
find "$prefix/bin" -type f -exec "$prefix/bin/llvm-strip" --strip-unneeded {} +

# clang links with "ld" (binutils) unless told otherwise, bare-metal targets included, and there is no
# binutils. clang reads <triple>.cfg from its own directory for that (normalised) --target, and the
# host's triple for host builds, so all of them link with lld.
for triple in arm-unknown-none-eabi aarch64-unknown-none-elf "$("$prefix/bin/clang" -print-target-triple)"; do
	echo '-fuse-ld=lld' > "$prefix/bin/$triple.cfg"
done

for tool in clang clangd ld.lld llvm-ar llvm-objcopy llvm-objdump llvm-readelf llvm-size; do
	"$prefix/bin/$tool" --version > /dev/null
done
