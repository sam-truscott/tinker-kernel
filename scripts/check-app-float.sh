#!/usr/bin/env bash
# Checks that a user app is built the way it claims:
#   soft     software floating point: the ELF (the app, newlib and libgcc) contains no VFP/NEON instruction at all and
#            doesn't use the VFP register argument ABI
#   hard     the app's own code uses the FPU (softfp or hard-float ABI). The named functions (if any) must each contain a
#            VFP/NEON instruction, otherwise any one will do
#   hardabi  hard, and the hard-float ABI: Tag_ABI_VFP_args is "VFP registers" and the link map shows that crt0.o, libc.a and
#            libtinker.a (and libgcc.a if it was needed) all came from a hard-float multilib directory (.../hard/), not
#            the soft-float ones in lib/ that gcc falls back to when a multilib is missing
# ARM and Thumb-2 code are both checked. An empty disassembly, or a missing objdump or readelf, is a failure.
# An AArch64 ELF (by its ELF machine) is checked with aarch64-elf-objdump and the FP/SIMD rules of
# check-kernel-soft-float.sh: only hard applies there (at least one FP/SIMD instruction, in the named functions if any).
# AArch64 has one floating point ABI, always in registers, so hardabi has no meaning, and soft is not offered: the linker
# scripts of the apps put strings in the code segment, which a release build's disassembly shows as instructions (the
# apps that must not use the FPU are built -mgeneral-regs-only, which the compiler enforces).
#
#   scripts/check-app-float.sh soft <elf>
#   scripts/check-app-float.sh hard <elf> [function]...
#   scripts/check-app-float.sh hardabi <elf> <link map> [function]...
set -uo pipefail
scripts=$(cd "$(dirname "$0")" && pwd)

if [ $# -lt 2 ] || { [ "$1" != soft ] && [ "$1" != hard ] && [ "$1" != hardabi ]; } || { [ "$1" = hardabi ] && [ $# -lt 3 ]; }; then
    echo "usage: $0 soft <elf> | hard <elf> [function]... | hardabi <elf> <link map> [function]..." >&2
    exit 2
fi
mode=$1
elf=$2
shift 2
map=
if [ "$mode" = hardabi ]; then
    map=$1
    shift
fi

objdump=${OBJDUMP:-arm-eabi-objdump}
readelf=${READELF:-arm-eabi-readelf}
rules=$scripts/fpu-instructions.awk
elf_machine_aarch64=183
# the machine is byte 18 of the ELF header (a missing file is reported below)
if [ -f "$elf" ] && [ "$(od -An -tu1 -j18 -N1 "$elf" | tr -d ' ')" -eq $elf_machine_aarch64 ]; then
    if [ "$mode" != hard ]; then
        echo "FAIL: $mode does not apply to an AArch64 ELF ($elf), only hard"
        exit 1
    fi
    objdump=${AARCH64_OBJDUMP:-aarch64-elf-objdump}
    readelf=${AARCH64_READELF:-aarch64-elf-readelf}
    rules=$scripts/fpu-instructions-aarch64.awk
fi
for tool in "$objdump" "$readelf"; do
    if ! command -v "$tool" > /dev/null; then
        echo "FAIL: $tool not found, nothing was checked"
        exit 1
    fi
done
if [ ! -f "$elf" ]; then
    echo "FAIL: $elf not found"
    exit 1
fi

# how the ELF says arguments are passed: "VFP registers" for the hard-float ABI, absent for soft and softfp
if ! attributes=$("$readelf" -A "$elf"); then
    echo "FAIL: could not read the attributes of $elf"
    exit 1
fi
vfp_args=$(sed -n 's/^ *Tag_ABI_VFP_args: //p' <<< "$attributes")

# one "FPU symbol: instruction" line for every VFP/NEON instruction or coprocessor 10/11 access, then the totals
if ! analysis=$("$objdump" -d "$elf" | awk -f "$rules"); then
    echo "FAIL: could not disassemble $elf"
    exit 1
fi
instructions=$(sed -n 's/^INSTRUCTIONS //p' <<< "$analysis")
fpu_instructions=$(grep '^FPU ' <<< "$analysis")
count=0
[ -n "$fpu_instructions" ] && count=$(wc -l <<< "$fpu_instructions")

if [ "${instructions:-0}" -eq 0 ]; then
    echo "FAIL: $elf has no instructions in its disassembly, nothing was checked"
    exit 1
fi

if [ "$mode" = soft ]; then
    if [ "$count" -ne 0 ]; then
        echo "FAIL: $elf is meant to be software floating point but has $count VFP/NEON instructions:"
        echo "$fpu_instructions" | head -20
        exit 1
    fi
    if [ "$vfp_args" = "VFP registers" ]; then
        echo "FAIL: $elf is meant to be software floating point but uses the hard-float ABI (Tag_ABI_VFP_args: $vfp_args)"
        exit 1
    fi
    echo "OK: $elf has no VFP/NEON instructions ($instructions instructions checked)"
    exit 0
fi

if [ "$mode" = hardabi ]; then
    if [ "$vfp_args" != "VFP registers" ]; then
        echo "FAIL: $elf is meant to use the hard-float ABI but Tag_ABI_VFP_args is '${vfp_args:-absent}', not 'VFP registers'"
        exit 1
    fi
    if [ ! -f "$map" ]; then
        echo "FAIL: link map $map not found"
        exit 1
    fi
    for library in crt0.o libc.a libtinker.a libgcc.a; do
        # every path the map names for the library ("path/libc.a(member.o)" for an archive member, or the object itself)
        paths=$(grep -oE "[^ ()]*/$library" "$map" | sort -u)
        if [ -z "$paths" ]; then
            [ "$library" = libgcc.a ] && continue
            echo "FAIL: $map doesn't name $library, so it can't be shown to come from a hard-float multilib"
            exit 1
        fi
        for path in $paths; do
            case "$path" in
                */hard/*) ;;
                *)
                    echo "FAIL: $elf is meant to use the hard-float ABI but links $path, which is not from a hard-float multilib"
                    exit 1
                    ;;
            esac
        done
    done
    echo "OK: $elf is hard-float ABI, linked $(grep -oE '[^ ()]*/libc\.a' "$map" | sort -u | head -1 | sed 's|.*/lib/||')"
fi

if [ "$count" -eq 0 ]; then
    echo "FAIL: $elf is meant to use the FPU but has no VFP/NEON instructions"
    exit 1
fi
for function in "$@"; do
    if ! grep -q "^FPU $function: " <<< "$fpu_instructions"; then
        echo "FAIL: $elf has no VFP/NEON instruction in $function"
        exit 1
    fi
done
echo "OK: $elf has $count VFP/NEON instructions${*:+ (including in $*)}"
