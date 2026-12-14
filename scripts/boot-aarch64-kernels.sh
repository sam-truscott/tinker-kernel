#!/usr/bin/env bash
# Builds the AArch64 kernels (Pi 3 and Pi 4, debug and release) and the AArch64 apps, and boots each kernel in QEMU alone
# and then with the apps, run by the CI workflow and scripts/local-verify.sh. Debug builds run the self-tests, and so do
# release builds given -PexceptionSelfTest; a release build without them must still boot to the shell. The app boots use the
# apps of the kernel's build type (debug apps with the debug kernels, release apps with the release ones). The self-test
# release builds come last, so they are what is left built.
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

# the kernel reads the application table that follows its text, so the ELF is packaged, with the apps that follow
boot() {
    local kernel=$1
    local machine=$2
    shift 2
    echo "== Boot $kernel on $machine"
    java -jar "$UTIL_BUILDER" kernel8.img aarch64-elf small "bspRaspberryPi/build/exe/$kernel"
    BOOT_FAIL_REGEX='FAILED|failed' scripts/qemu-boot-test.sh kernel8.img "$machine" 60 "$@"
}

# the AArch64 apps of a build type, in the order they are packaged
apps_of() {
    local type=$1
    echo "elfLoaderTest/build/exe/elfLoaderTest/tinkerArmAArch64/$type/elfLoaderTest"
    local app
    for app in elfNewlibAArch64Test elfWriteCodeAArch64Test elfExecHeapAArch64Test elfSharedPageAArch64Test \
            elfFpAArch64Test elfFpProcessAArch64Test elfFpProcessLateAArch64Test elfUndefinedAArch64Test; do
        case "$app" in
            elfNewlib*) echo "elfNewlibTest/build/exe/$app/$type/$app" ;;
            elfWriteCode* | elfExecHeap* | elfSharedPage*) echo "elfNxTest/build/exe/$app/$type/$app" ;;
            *) echo "elfFpTest/build/exe/$app/$type/$app" ;;
        esac
    done
}

# Every app, in one boot. The faults are the apps' own (the pc is in the app, not in a self-test's code in the kernel) and
# are the ones the apps expect: a write to code is a permission fault on a write, running the heap a permission fault on
# an instruction fetch (as the 32-bit boots check them).
boot_apps() {
    local kernel=$1
    local machine=$2
    local type=$3
    shift 3
    echo "== Boot $kernel on $machine with the $type apps"
    mapfile -t apps < <(apps_of "$type")
    java -jar "$UTIL_BUILDER" kernel8.img aarch64-elf small "bspRaspberryPi/build/exe/$kernel" "${apps[@]}"
    BOOT_FAIL_REGEX='FAILED|failed' scripts/qemu-boot-test.sh kernel8.img "$machine" 90 "$@" \
        ': hello world$' 'hello world from newlib' 'malloc test passed' 'fp test passed \(hardware\)' \
        'nx-test: shared page ok' \
        'nx-test: writing to code' 'data abort from a lower level.*esr 9200004f, far 10[0-9A-F]{6}, pc 10[0-9A-F]{6}' \
        'Fatal Fault: process: elfWriteCodeAArch64Test' \
        'nx-test: running code from the heap' 'instruction abort from a lower level.*esr 8200000f, far C[0-9A-F]{7}, pc C[0-9A-F]{7}, lr 10[0-9A-F]{6}' \
        'Fatal Fault: process: elfExecHeapAArch64Test' \
        'fp-trap-test: passed v0-v31' 'fp-trap-test: timer preemption passed v0-v31' \
        'fp-trap-test: process early passed v0-v31' 'fp-trap-test: process late passed v0-v31' \
        'undef-test: executing' 'undefined instruction, lower level AArch64 sync \(esr 2000000, far 0, pc 10[0-9A-F]{6}' \
        'Fatal Fault: process: elfUndefinedAArch64Test'
}

# A thread that ends while it owns the FP/SIMD registers only shows a stale owner if nothing else uses them before the next
# thread does, so the app that checks it is booted alone (as the 32-bit boots do).
boot_exit_app() {
    local kernel=$1
    local machine=$2
    local type=$3
    echo "== Boot $kernel on $machine with the $type FP exit app (alone)"
    java -jar "$UTIL_BUILDER" kernel8.img aarch64-elf small "bspRaspberryPi/build/exe/$kernel" \
        "elfFpTest/build/exe/elfFpExitAArch64Test/$type/elfFpExitAArch64Test"
    BOOT_FAIL_REGEX='FAILED|failed' scripts/qemu-boot-test.sh kernel8.img "$machine" 60 \
        'fp-trap-test: thread exit while owner passed v0-v31'
}

# both machines, one kernel build: the kernel on its own, then with the apps and with the exit app
boot_both() {
    local type=$1
    shift
    boot armRaspPi3/$type/armRaspPi3 raspi3b "$@" "$shell_ready"
    boot armRaspPi4/$type/armRaspPi4 raspi4b "$@" "$shell_ready"
    boot_apps armRaspPi3/$type/armRaspPi3 raspi3b "$type" "$@"
    boot_apps armRaspPi4/$type/armRaspPi4 raspi4b "$type" "$@"
    boot_exit_app armRaspPi3/$type/armRaspPi3 raspi3b "$type"
    boot_exit_app armRaspPi4/$type/armRaspPi4 raspi4b "$type"
}

echo "== Install the AArch64 runtime (libtinker, crt0) and build the AArch64 apps, debug and release"
./gradlew "${gradle_args[@]}" installTinkerAArch64
for type in Debug Release; do
    ./gradlew "${gradle_args[@]}" "elfLoaderTestTinkerArmAArch64${type}Executable" "elfNewlibAArch64Test${type}Executable" \
        "elfWriteCodeAArch64Test${type}Executable" "elfExecHeapAArch64Test${type}Executable" "elfSharedPageAArch64Test${type}Executable" \
        "elfFpAArch64Test${type}Executable" "elfFpProcessAArch64Test${type}Executable" "elfFpProcessLateAArch64Test${type}Executable" \
        "elfFpExitAArch64Test${type}Executable" "elfUndefinedAArch64Test${type}Executable"
done

echo "== The apps that use floating point do, in the AArch64 apps' own functions in debug builds"
for type in debug release; do
    scripts/check-app-float.sh hard "elfFpTest/build/exe/elfFpAArch64Test/$type/elfFpAArch64Test"
done
scripts/check-app-float.sh hard elfNewlibTest/build/exe/elfNewlibAArch64Test/debug/elfNewlibAArch64Test series_test hardware_test within
scripts/check-app-float.sh hard elfNewlibTest/build/exe/elfNewlibAArch64Test/release/elfNewlibAArch64Test

echo "== Build the AArch64 kernels without the self-tests in the release builds"
./gradlew "${gradle_args[@]}" armRaspPi3DebugExecutable armRaspPi4DebugExecutable armRaspPi3ReleaseExecutable armRaspPi4ReleaseExecutable
boot_both debug "$exception_test" "$el0_test" "$timer_test"
boot_both release

echo "== Build the AArch64 release kernels with the self-tests"
./gradlew "${gradle_args[@]}" -PexceptionSelfTest armRaspPi3ReleaseExecutable armRaspPi4ReleaseExecutable
boot_both release "$exception_test" "$el0_test" "$timer_test"

echo "== The built AArch64 kernels are soft-float"
scripts/check-kernel-soft-float.sh
