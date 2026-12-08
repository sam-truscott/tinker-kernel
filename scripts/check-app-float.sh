#!/usr/bin/env bash
# Checks that a user app is built the way it claims: "soft" = software floating point, so the ELF (the app, newlib and
# libgcc) contains no VFP/NEON instruction at all; "hard" = the app's own code uses the FPU. For "hard" the named
# functions (if any) must each contain a VFP/NEON instruction, otherwise any one will do. ARM and Thumb-2 code are
# both checked. An empty disassembly, or a missing objdump, is a failure.
#
#   scripts/check-app-float.sh soft <elf>
#   scripts/check-app-float.sh hard <elf> [function]...
set -uo pipefail
scripts=$(cd "$(dirname "$0")" && pwd)

if [ $# -lt 2 ] || { [ "$1" != soft ] && [ "$1" != hard ]; }; then
    echo "usage: $0 soft|hard <elf> [function]..." >&2
    exit 2
fi
mode=$1
elf=$2
shift 2

objdump=${OBJDUMP:-arm-eabi-objdump}
if ! command -v "$objdump" > /dev/null; then
    echo "FAIL: $objdump not found, nothing was checked"
    exit 1
fi
if [ ! -f "$elf" ]; then
    echo "FAIL: $elf not found"
    exit 1
fi

# one "FPU symbol: instruction" line for every VFP/NEON instruction or coprocessor 10/11 access, then the totals
if ! analysis=$("$objdump" -d "$elf" | awk -f "$scripts/fpu-instructions.awk"); then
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
    echo "OK: $elf has no VFP/NEON instructions ($instructions instructions checked)"
    exit 0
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
