#!/usr/bin/env bash
# Builds the AArch64 kernels (Pi 3 and Pi 4, debug and release) and boots each in QEMU, run by the CI workflow and
# scripts/local-verify.sh. Debug builds run the self-tests, and so do release builds given -PexceptionSelfTest;
# a release build without them must still boot (to the shell on the Pi 3, which has a timer; the Pi 4 has no
# interrupt controller yet and idles). The self-test release builds come last, so they are what is left built.
#   GRADLE_ARGS="--no-daemon" scripts/boot-aarch64-kernels.sh
set -euo pipefail
cd "$(dirname "$0")/.."

# word splitting is wanted: GRADLE_ARGS is a list of options
# shellcheck disable=SC2206
gradle_args=(--console=plain ${GRADLE_ARGS:-})
exception_test='Exception self-test passed'
el0_test='EL0 self-test passed'
timer_test='Timer self-test passed'
shell_ready='Tinker Shell: Ready'

UTIL_BUILDER=${UTIL_BUILDER:-utilBuilder/build/libs/utilBuilder-bin-1.0.0.jar}

# the kernel reads the application table that follows its text, so the ELF is packaged (with no apps until stage 9)
boot() {
    local kernel=$1
    local machine=$2
    shift 2
    echo "== Boot $kernel on $machine"
    java -jar "$UTIL_BUILDER" kernel8.img aarch64-elf small "bspRaspberryPi/build/exe/$kernel"
    BOOT_FAIL_REGEX='FAILED|failed' scripts/qemu-boot-test.sh kernel8.img "$machine" 60 "$@"
}

echo "== Build the AArch64 kernels without the self-tests in the release builds"
./gradlew "${gradle_args[@]}" armRaspPi3DebugExecutable armRaspPi4DebugExecutable armRaspPi3ReleaseExecutable armRaspPi4ReleaseExecutable
boot armRaspPi3/debug/armRaspPi3 raspi3b "$exception_test" "$el0_test" "$timer_test" "$shell_ready"
boot armRaspPi4/debug/armRaspPi4 raspi4b "$exception_test" "$el0_test" "$shell_ready"
boot armRaspPi3/release/armRaspPi3 raspi3b "$shell_ready"
boot armRaspPi4/release/armRaspPi4 raspi4b 'MMU on, vectors at'

echo "== Build the AArch64 release kernels with the self-tests"
./gradlew "${gradle_args[@]}" -PexceptionSelfTest armRaspPi3ReleaseExecutable armRaspPi4ReleaseExecutable
boot armRaspPi3/release/armRaspPi3 raspi3b "$exception_test" "$el0_test" "$timer_test" "$shell_ready"
boot armRaspPi4/release/armRaspPi4 raspi4b "$exception_test" "$el0_test" "$shell_ready"

echo "== The built AArch64 kernels are soft-float"
scripts/check-kernel-soft-float.sh
