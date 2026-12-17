#!/usr/bin/env bash
# The kernel is built soft-float (-mgeneral-regs-only on AArch64) and relies on lazy FPU switching, so nothing in it may
# use the FPU except the arm_fpu_* functions (32-bit ARM) or aarch64_fpu_* functions (AArch64), which set the FPU up and
# save/restore it. Disassembles the given kernel ELFs and fails if an FP/SIMD instruction appears outside them: on ARM a
# VFP/NEON instruction or a coprocessor 10/11 access (ARM and Thumb-2 alike), on AArch64 an f* instruction or any
# use of a vector/FP register or FPCR/FPSR. It also fails if the disassembly is empty or contains no FPU instruction
# in the allowed functions, or an instruction llvm-objdump could not decode: the check would be blind.
#
#   scripts/check-kernel-soft-float.sh [kernel elf]...
# With no arguments checks every Pi kernel that has been built (the Pi 1 and Pi 2 ones must be, the AArch64 ones are
# checked when present). The architecture of each ELF decides which rules are used; llvm-objdump reads both.
set -uo pipefail
cd "$(dirname "$0")/.."

objdump=${OBJDUMP:-llvm-objdump}
elf_machine_aarch64=183

if [ $# -eq 0 ]; then
    set -- bspRaspberryPi/build/exe/armRaspPi/*/armRaspPi bspRaspberryPi/build/exe/armRaspPi2/*/armRaspPi2
    for elf in bspRaspberryPi/build/exe/armRaspPi3/*/armRaspPi3 bspRaspberryPi/build/exe/armRaspPi4/*/armRaspPi4; do
        [ -f "$elf" ] && set -- "$@" "$elf"
    done
fi

status=0
for elf in "$@"; do
    if [ ! -f "$elf" ]; then
        echo "FAIL: $elf not found"
        status=1
        continue
    fi
    machine=$(od -An -tu1 -j18 -N1 "$elf" | tr -d ' ')
    if [ "$machine" -eq "$elf_machine_aarch64" ]; then
        rules=scripts/fpu-instructions-aarch64.awk
        decode=()
        allowed_symbols='^aarch64_fpu_'
        allowed_name='aarch64_fpu_*'
    else
        rules=scripts/fpu-instructions.awk
        # llvm-objdump decodes only what the ELF's attributes allow, and a soft-float ELF's say there is no FPU
        decode=(--mattr=+vfp4,+neon)
        allowed_symbols='^arm_fpu_'
        allowed_name='arm_fpu_*'
    fi
    if ! command -v "$objdump" > /dev/null; then
        echo "FAIL: $objdump not found, $elf was not checked"
        status=1
        continue
    fi
    if ! analysis=$("$objdump" -d ${decode[@]+"${decode[@]}"} "$elf" | awk -v exempt="$allowed_symbols" -f "$rules"); then
        echo "FAIL: could not disassemble $elf"
        status=1
        continue
    fi
    instructions=$(sed -n 's/^INSTRUCTIONS //p' <<< "$analysis")
    allowed=$(sed -n 's/^EXEMPT //p' <<< "$analysis")
    unknown=$(sed -n 's/^UNKNOWN //p' <<< "$analysis")
    offenders=$(grep '^FPU ' <<< "$analysis")
    if [ "${instructions:-0}" -eq 0 ]; then
        echo "FAIL: $elf has no instructions in its disassembly, nothing was checked"
        status=1
    elif [ "${unknown:-0}" -ne 0 ]; then
        echo "FAIL: $elf has $unknown instructions llvm-objdump could not decode, which could be FPU ones"
        status=1
    elif [ -n "$offenders" ]; then
        echo "FAIL: $elf has FPU instructions outside $allowed_name:"
        echo "$offenders" | head -20
        status=1
    elif [ "${allowed:-0}" -eq 0 ]; then
        echo "FAIL: $elf has no FPU instruction in $allowed_name ($instructions instructions seen), the check is blind"
        status=1
    else
        echo "OK: $elf has no FPU instructions outside $allowed_name ($allowed inside, $instructions instructions checked)"
    fi
done
exit $status
