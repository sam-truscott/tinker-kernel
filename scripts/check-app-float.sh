#!/usr/bin/env bash
# Checks that a user app is built the way it claims: "soft" = software floating point, so the ELF (the app, newlib and
# libgcc) contains no VFP/NEON instruction at all; "hard" = the app's own code uses the FPU. For "hard" the named
# functions (if any) must each contain a VFP/NEON instruction, otherwise any one will do.
#
#   scripts/check-app-float.sh soft <elf>
#   scripts/check-app-float.sh hard <elf> [function]...
set -uo pipefail

if [ $# -lt 2 ] || { [ "$1" != soft ] && [ "$1" != hard ]; }; then
    echo "usage: $0 soft|hard <elf> [function]..." >&2
    exit 2
fi
mode=$1
elf=$2
shift 2

objdump=${OBJDUMP:-arm-eabi-objdump}
if [ ! -f "$elf" ]; then
    echo "FAIL: $elf not found"
    exit 1
fi

# one "symbol: instruction" line for every VFP/NEON instruction or coprocessor 10/11 access
fpu_instructions=$("$objdump" -d "$elf" | awk '
    /^[0-9a-f]+ <.*>:$/ {
        symbol = $2
        gsub(/[<>:]/, "", symbol)
        next
    }
    /^ *[0-9a-f]+:\t[0-9a-f]+ +\t/ {
        mnemonic = $3
        coprocessor_access = mnemonic ~ /^(mrc|mcr|mrrc|mcrr|ldc|stc|cdp)/ && $4 ~ /^p?1[01],?$/
        if (mnemonic ~ /^v[a-z]/ || coprocessor_access) {
            print symbol ": " mnemonic
        }
    }')
count=0
[ -n "$fpu_instructions" ] && count=$(echo "$fpu_instructions" | wc -l)

if [ "$mode" = soft ]; then
    if [ "$count" -ne 0 ]; then
        echo "FAIL: $elf is meant to be software floating point but has $count VFP/NEON instructions:"
        echo "$fpu_instructions" | head -20
        exit 1
    fi
    echo "OK: $elf has no VFP/NEON instructions"
    exit 0
fi

if [ "$count" -eq 0 ]; then
    echo "FAIL: $elf is meant to use the FPU but has no VFP/NEON instructions"
    exit 1
fi
for function in "$@"; do
    if ! echo "$fpu_instructions" | grep -q "^$function: "; then
        echo "FAIL: $elf has no VFP/NEON instruction in $function"
        exit 1
    fi
done
echo "OK: $elf has $count VFP/NEON instructions${*:+ (including in $*)}"
