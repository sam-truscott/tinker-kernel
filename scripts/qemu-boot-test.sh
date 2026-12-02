#!/usr/bin/env bash
# Boots a packaged kernel.img in QEMU and passes once the serial console matches every expected pattern.
# Fails on a kernel panic or assert, if QEMU exits, or if the patterns don't all appear in time.
#
#   scripts/qemu-boot-test.sh <kernel.img> <qemu machine> <timeout seconds> <expected regex>...
set -uo pipefail

if [ $# -lt 4 ]; then
    echo "usage: $0 <kernel.img> <qemu machine> <timeout seconds> <expected regex>..." >&2
    exit 2
fi
image=$1
machine=$2
timeout_secs=$3
shift 3

log=$(mktemp)
qemu-system-arm -bios "$image" -machine "$machine" -serial stdio -display none -no-reboot \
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
    if grep -aqE "KERNEL PANIC|ASSERT FAILED" "$log"; then
        result="kernel panic"
        break
    fi
    if all_found "$@"; then
        result=""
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
