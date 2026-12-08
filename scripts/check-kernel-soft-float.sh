#!/usr/bin/env bash
# The kernel is built soft-float and relies on lazy FPU switching, so nothing in it may use the FPU except the
# arm_fpu_* functions (which set the FPU up and save/restore it). Disassembles the given kernel ELFs and fails if a
# VFP/NEON instruction, or a coprocessor 10/11 access, appears outside a symbol named arm_fpu_* (ARM and Thumb-2 alike).
# It also fails if the disassembly is empty or contains no FPU instruction in arm_fpu_*: the check would be blind.
#
#   scripts/check-kernel-soft-float.sh [kernel elf]...
# With no arguments checks every Pi kernel that has been built.
set -uo pipefail
cd "$(dirname "$0")/.."

objdump=${OBJDUMP:-arm-eabi-objdump}
if ! command -v "$objdump" > /dev/null; then
    echo "FAIL: $objdump not found, nothing was checked"
    exit 1
fi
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
    if ! analysis=$("$objdump" -d "$elf" | awk -v exempt='^arm_fpu_' -f scripts/fpu-instructions.awk); then
        echo "FAIL: could not disassemble $elf"
        status=1
        continue
    fi
    instructions=$(sed -n 's/^INSTRUCTIONS //p' <<< "$analysis")
    allowed=$(sed -n 's/^EXEMPT //p' <<< "$analysis")
    offenders=$(grep '^FPU ' <<< "$analysis")
    if [ "${instructions:-0}" -eq 0 ]; then
        echo "FAIL: $elf has no instructions in its disassembly, nothing was checked"
        status=1
    elif [ -n "$offenders" ]; then
        echo "FAIL: $elf has FPU instructions outside arm_fpu_*:"
        echo "$offenders" | head -20
        status=1
    elif [ "${allowed:-0}" -eq 0 ]; then
        echo "FAIL: $elf has no FPU instruction in arm_fpu_* ($instructions instructions seen), the check is blind"
        status=1
    else
        echo "OK: $elf has no FPU instructions outside arm_fpu_* ($allowed inside, $instructions instructions checked)"
    fi
done
exit $status
