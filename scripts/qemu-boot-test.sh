#!/usr/bin/env bash
# Boots a packaged kernel.img in QEMU and passes once the serial console matches every expected pattern.
# Fails on a kernel panic or assert, if QEMU exits, or if the patterns don't all appear in time.
# BOOT_FAIL_REGEX, if set, is another pattern that fails the boot as soon as it appears. Once every pattern has
# appeared the boot is watched for SETTLE_SECONDS more, so a failure printed just after the last pass line still fails.
#
#   scripts/qemu-boot-test.sh <kernel.img> <qemu machine> <timeout seconds> <expected regex>...
#
# The raspi3b and raspi4b machines are AArch64: the image is then loaded with -kernel into qemu-system-aarch64
# (an ELF as built works, as the AArch64 kernels have no apps to package yet).
set -uo pipefail

SETTLE_SECONDS=1

if [ $# -lt 4 ]; then
    echo "usage: $0 <kernel.img> <qemu machine> <timeout seconds> <expected regex>..." >&2
    exit 2
fi
image=$1
machine=$2
timeout_secs=$3
shift 3
fail_regex="KERNEL PANIC|ASSERT FAILED${BOOT_FAIL_REGEX:+|$BOOT_FAIL_REGEX}"

case "$machine" in
    raspi3b|raspi4b) qemu_command=(qemu-system-aarch64 -kernel "$image") ;;
    *) qemu_command=(qemu-system-arm -bios "$image") ;;
esac

log=$(mktemp)
"${qemu_command[@]}" -machine "$machine" -serial stdio -display none -no-reboot \
    < /dev/null > "$log" 2>&1 &
qemu_pid=$!
trap 'kill "$qemu_pid" 2> /dev/null; rm -f "$log"' EXIT

all_found() {
    local expected
    for expected in "$@"; do
        grep -aqE -- "$expected" "$log" || return 1
    done
}

result="timed out after ${timeout_secs}s"
for ((tick = 0; tick < timeout_secs * 10; tick++)); do
    if grep -aqE "$fail_regex" "$log"; then
        result="kernel panic or failure pattern"
        break
    fi
    if all_found "$@"; then
        result=""
        sleep "$SETTLE_SECONDS"
        if grep -aqE "$fail_regex" "$log"; then
            result="kernel panic or failure pattern after the expected patterns"
        fi
        break
    fi
    if ! kill -0 "$qemu_pid" 2> /dev/null; then
        result="QEMU exited"
        break
    fi
    sleep 0.1
done

echo "---- serial console ($image on $machine) ----"
cat -v "$log"
echo "--------------------------------------------"
if [ -n "$result" ]; then
    echo "FAIL: $result; expected: $*"
    exit 1
fi
echo "PASS: found $*"
