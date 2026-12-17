#!/bin/bash
# Checks the LLVM toolchain image (Dockerfile.llvm) works before it's published: for each runtime variant,
# with the flags the Tinker builds use, clang selects the variant, links compiler-rt's builtins into a
# freestanding program and newlib into a hosted one, and the soft-float variants contain no FP/SIMD
# instruction while the hard-float one uses VFP registers for arguments. Then host clang with the
# sanitizers, gdb-multiarch and QEMU.
#
# usage: llvm-smoke-test.sh <directory with scripts/fpu-instructions.awk and fpu-instructions-aarch64.awk>
set -euo pipefail

rules=$1
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
runtimes=/opt/tinker/llvm/lib/clang-runtimes

# <variant>|<flags>|<builtin a 64-bit (128-bit on AArch64) division needs>|<floating point: soft, hard or any>
cases=(
	'arm-none-eabi/armv6_soft|--target=arm-none-eabi -marm -mcpu=arm1176jzf-s -mfloat-abi=soft|__aeabi_uldivmod|soft'
	'arm-none-eabi/armv6_soft|--target=arm-none-eabi -marm -mcpu=arm1176jzf-s -mfpu=vfp -mfloat-abi=softfp|__aeabi_uldivmod|any'
	'arm-none-eabi/armv7a_soft|--target=arm-none-eabi -marm -march=armv7-a -mfloat-abi=soft|__aeabi_uldivmod|soft'
	'arm-none-eabi/armv7a_soft|--target=arm-none-eabi -marm -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=softfp|__aeabi_uldivmod|any'
	'arm-none-eabi/armv7a_hard_neon|--target=arm-none-eabi -marm -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard|__aeabi_uldivmod|hard'
	'aarch64-none-elf/aarch64|--target=aarch64-none-elf -march=armv8-a+fp+simd|__udivti3|hard'
	'aarch64-none-elf/aarch64_nofp|--target=aarch64-none-elf -march=armv8-a -mgeneral-regs-only -mstrict-align|__udivti3|soft'
)

cat > "$work/divide.c" << 'EOF'
#ifdef __aarch64__
typedef unsigned __int128 wide_t;
#else
typedef unsigned long long wide_t;
#endif
volatile wide_t numerator = 1000;
volatile wide_t denominator = 7;
volatile wide_t quotient;
void entry(void) { quotient = numerator / denominator; for (;;) { } }
EOF
cat > "$work/newlib.c" << 'EOF'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void)
{
    char *const buffer = malloc(64);
    snprintf(buffer, 64, "%s %lld", "newlib", 1234567890123LL);
#ifndef NO_FLOAT
    printf("%s %f\n", buffer, strtod("2.5", NULL) * 3.0);
#endif
    free(buffer);
    return (int)strlen(buffer);
}
EOF
# what newlib built with --disable-newlib-supplied-syscalls needs from libtinker
cat > "$work/stubs.c" << 'EOF'
#include <sys/stat.h>
#include <sys/types.h>
static char heap[4096];
static char *heap_end = heap;
void *_sbrk(ptrdiff_t increment) { char *const previous = heap_end; heap_end += increment; return previous; }
int _write(int file, const char *buffer, int length) { (void)file; (void)buffer; return length; }
int _read(int file, char *buffer, int length) { (void)file; (void)buffer; (void)length; return 0; }
int _close(int file) { (void)file; return -1; }
int _lseek(int file, int offset, int whence) { (void)file; (void)offset; (void)whence; return 0; }
int _fstat(int file, struct stat *status) { (void)file; status->st_mode = S_IFCHR; return 0; }
int _isatty(int file) { (void)file; return 1; }
int _getpid(void) { return 1; }
int _kill(int pid, int signal) { (void)pid; (void)signal; return -1; }
void _exit(int status) { (void)status; for (;;) { } }
EOF

# fpu_count <elf or archive> <variant>: FP/SIMD instructions in it, by the rules of scripts/check-kernel-soft-float.sh. Those
# read GNU objdump's "addr:<tab>encoding <tab>mnemonic", llvm-objdump writes "addr: encoding <spaces><tab>mnemonic"
fpu_count() {
	local rule=$rules/fpu-instructions.awk analysis
	[[ $2 == aarch64* ]] && rule=$rules/fpu-instructions-aarch64.awk
	analysis=$(llvm-objdump -d "$1" | sed -E 's/^( *[0-9a-f]+:) ([0-9a-f]+( [0-9a-f]+)?) +\t/\1\t\2 \t/' | awk -f "$rule")
	# an empty disassembly would pass any check
	grep -q '^INSTRUCTIONS [1-9]' <<< "$analysis" || { echo "FAIL: no instructions seen in $1" >&2; exit 1; }
	grep -c '^FPU ' <<< "$analysis" || true
}

for test_case in "${cases[@]}"; do
	IFS='|' read -r variant flags helper float <<< "$test_case"
	read -r -a flag_list <<< "$flags"
	echo "== $flags"
	selected=$(clang "${flag_list[@]}" -print-multi-directory | tail -1)
	[ "$selected" = "$variant" ] || { echo "FAIL: selected $selected, not $variant"; exit 1; }

	clang "${flag_list[@]}" -ffreestanding -nostdlib -Wl,-e,entry "$work/divide.c" -lclang_rt.builtins -o "$work/divide.elf"
	# the builtins are hidden, so local (t) in the program
	llvm-nm "$work/divide.elf" | grep -q " [Tt] $helper$" || { echo "FAIL: $helper not linked"; exit 1; }

	checked=("$work/divide.elf" "$runtimes/$variant"/lib/*.a)
	if [ -f "$runtimes/$variant/lib/libc.a" ]; then
		clang "${flag_list[@]}" -Os -nostartfiles -Wl,-e,main "$work/newlib.c" "$work/stubs.c" -o "$work/newlib.elf"
		checked+=("$work/newlib.elf")
	else
		# the general-registers-only AArch64 builds have aarch64's newlib (FP/SIMD) on their path, as gcc's single
		# AArch64 multilib does: it links, but isn't free of FP/SIMD
		clang "${flag_list[@]}" -Os -nostartfiles -Wl,-e,main -DNO_FLOAT "$work/newlib.c" "$work/stubs.c" -o "$work/newlib.elf"
	fi
	llvm-size "$work/newlib.elf" | tail -1

	case $float in
		soft)
			for file in "${checked[@]}"; do
				[ "$(fpu_count "$file" "$variant")" -eq 0 ] || { echo "FAIL: FP/SIMD instructions in $file"; exit 1; }
			done
			echo "no FP/SIMD instructions in ${checked[*]##*/}" ;;
		hard)
			[ "$(fpu_count "$work/newlib.elf" "$variant")" -gt 0 ] || { echo "FAIL: no FP/SIMD instruction in the hard-float program"; exit 1; }
			if [[ $variant == arm-* ]]; then
				llvm-readelf -A "$work/newlib.elf" | grep -A1 'TagName: ABI_VFP_args' | grep -q 'Description: AAPCS VFP' \
					|| { echo "FAIL: not the hard-float ABI"; exit 1; }
			fi
			echo "the hard-float program uses FP/SIMD" ;;
		any) ;;
		*) echo "FAIL: unknown floating point check $float"; exit 1 ;;
	esac
done

echo "== host clang with the sanitizers"
printf '#include <stdio.h>\nint main(void) { int values[4] = {1, 2, 3, 4}; printf("host %%d\\n", values[3]); return 0; }\n' > "$work/host.c"
clang -fsanitize=address,undefined -fno-sanitize-recover=all -g "$work/host.c" -o "$work/host"
ASAN_OPTIONS=detect_leaks=0 "$work/host"

echo "== debugger and emulators"
gdb-multiarch -batch -ex 'set architecture arm' -ex 'set architecture aarch64' | tail -1
qemu-system-arm --version | head -1
qemu-system-aarch64 --version | head -1
echo "LLVM smoke test passed"
