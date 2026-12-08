#!/usr/bin/env bash
# The kernel is built soft-float and relies on lazy FPU switching, so nothing in it may use the FPU except the
# arm_fpu_* functions (which set the FPU up and, later, save/restore it). Disassembles the given kernel ELFs and
# fails if a VFP/NEON instruction, or a coprocessor 10/11 access, appears outside a symbol named arm_fpu_*.
#
#   scripts/check-kernel-soft-float.sh [kernel elf]...
# With no arguments checks every Pi kernel that has been built.
set -uo pipefail
cd "$(dirname "$0")/.."

objdump=${OBJDUMP:-arm-eabi-objdump}
if [ $# -eq 0 ]; then
    set -- bspRaspberryPi/build/exe/armRaspPi/*/armRaspPi bspRaspberryPi/build/exe/armRaspPi2/*/armRaspPi2
fi

status=0
for elf in "$@"; do
    if [ ! -f "$elf" ]; then
        echo "FAIL: $elf not found"
        status=1
        continue
    fi
    offenders=$("$objdump" -d "$elf" | awk '
        /^[0-9a-f]+ <.*>:$/ {
            symbol = $2
            gsub(/[<>:]/, "", symbol)
            next
        }
        # "  8000:<tab>ee1a0a10 <tab>vmrs ..." - mnemonic is the 3rd field, operands follow
        /^ +[0-9a-f]+:\t[0-9a-f]+ +\t/ {
            if (symbol ~ /^arm_fpu_/) next
            mnemonic = $3
            coprocessor_access = mnemonic ~ /^(mrc|mcr|mrrc|mcrr|ldc|stc|cdp)/ && $4 ~ /^p?1[01],?$/
            if (mnemonic ~ /^v[a-z]/ || coprocessor_access) {
                print symbol ": " $0
            }
        }')
    if [ -n "$offenders" ]; then
        echo "FAIL: $elf has FPU instructions outside arm_fpu_*:"
        echo "$offenders" | head -20
        status=1
    else
        echo "OK: $elf has no FPU instructions outside arm_fpu_*"
    fi
done
exit $status
