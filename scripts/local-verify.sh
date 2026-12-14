#!/usr/bin/env bash
# Local equivalent of .github/workflows/build.yml: builds the kernels and apps, runs the host unit tests,
# packages kernel.img and boots every kernel in QEMU. Keep it in step with build.yml (same apps, same patterns).
# Run from a login shell so the cross-compilers are on PATH:  wsl -d Debian -- bash -lc 'cd ~/git/tinker-kernel-fp && scripts/local-verify.sh'
set -euo pipefail
cd "$(dirname "$0")/.."

LOADER_APP=elfLoaderTest/build/exe/elfLoaderTest/tinkerArm6/debug/elfLoaderTest
NEWLIB_SOFT_APP=elfNewlibTest/build/exe/elfNewlibTest/debug/elfNewlibTest
NEWLIB_HARD_APP=elfNewlibTest/build/exe/elfNewlibHwFpTest/debug/elfNewlibHwFpTest
NEWLIB_HARD_MAP=elfNewlibTest/build/elfNewlibHwFpTest.map
WRITE_CODE_APP=elfNxTest/build/exe/elfWriteCodeTest/debug/elfWriteCodeTest
EXEC_HEAP_APP=elfNxTest/build/exe/elfExecHeapTest/debug/elfExecHeapTest
SHARED_PAGE_APP=elfNxTest/build/exe/elfSharedPageTest/debug/elfSharedPageTest
FP_APP=elfFpTest/build/exe/elfFpTest/debug/elfFpTest
FP_NEON_APP=elfFpTest/build/exe/elfFpNeonTest/debug/elfFpNeonTest
FP_PROCESS_APP=elfFpTest/build/exe/elfFpProcessTest/debug/elfFpProcessTest
FP_PROCESS_LATE_APP=elfFpTest/build/exe/elfFpProcessLateTest/debug/elfFpProcessLateTest
FP_PROCESS_NEON_APP=elfFpTest/build/exe/elfFpProcessNeonTest/debug/elfFpProcessNeonTest
FP_PROCESS_NEON_LATE_APP=elfFpTest/build/exe/elfFpProcessNeonLateTest/debug/elfFpProcessNeonLateTest
UNDEFINED_APP=elfFpTest/build/exe/elfUndefinedTest/debug/elfUndefinedTest
FP_EXIT_APP=elfFpTest/build/exe/elfFpExitTest/debug/elfFpExitTest
FP_EXIT_NEON_APP=elfFpTest/build/exe/elfFpExitNeonTest/debug/elfFpExitNeonTest
UTIL_BUILDER=${UTIL_BUILDER:-utilBuilder/build/libs/utilBuilder-bin-1.0.0.jar}
[ -f "$UTIL_BUILDER" ] || UTIL_BUILDER=/home/sam/git/tinker-kernel/utilBuilder/build/libs/utilBuilder-bin-1.0.0.jar
export UTIL_BUILDER

echo "== Build kernels (Pi 1 and Pi 2, debug and release)"
./gradlew --console=plain \
    armRaspPiDebugExecutable armRaspPiReleaseExecutable \
    armRaspPi2DebugExecutable armRaspPi2ReleaseExecutable

echo "== Kernels are soft-float (no FPU instructions outside arm_fpu_*)"
scripts/check-kernel-soft-float.sh

echo "== Host unit tests"
./gradlew --console=plain hostTestDriverDebugExecutable
timeout 300 hostTestDriver/build/exe/hostTestDriver/debug/hostTestDriver 2>&1 | tee host-tests.log
if grep -qE "ASSERT FAILED|KERNEL PANIC" host-tests.log; then
    echo "FAIL: host unit tests"
    exit 1
fi
grep -qx done host-tests.log

echo "== Build apps"
./gradlew --console=plain installTinkerArm
./gradlew --console=plain elfLoaderTestTinkerArm6DebugExecutable elfNewlibTestDebugExecutable elfNewlibHwFpTestDebugExecutable \
    elfWriteCodeTestDebugExecutable elfExecHeapTestDebugExecutable elfSharedPageTestDebugExecutable \
    elfFpTestDebugExecutable elfFpNeonTestDebugExecutable elfUndefinedTestDebugExecutable \
    elfFpProcessTestDebugExecutable elfFpProcessLateTestDebugExecutable \
    elfFpProcessNeonTestDebugExecutable elfFpProcessNeonLateTestDebugExecutable \
    elfFpExitTestDebugExecutable elfFpExitNeonTestDebugExecutable

echo "== Build AArch64 apps (installs the AArch64 runtime first)"
scripts/build-aarch64-apps.sh

echo "== Newlib app floating point: Pi 1 software, Pi 2 hardware (hard-float ABI, hard-float multilib libc)"
scripts/check-app-float.sh soft "$NEWLIB_SOFT_APP"
scripts/check-app-float.sh hardabi "$NEWLIB_HARD_APP" "$NEWLIB_HARD_MAP" series_test hardware_test within

boot() {
    local kernel=$1
    local machine=$2
    echo "== Boot $kernel on $machine"
    local newlib_fp_line='fp test passed \(software\)'
    # each FP test app: the threads one (sleep and timer tick switches) and the early/late process pair
    local apps=("$LOADER_APP" "$NEWLIB_SOFT_APP" "$WRITE_CODE_APP" "$EXEC_HEAP_APP" "$SHARED_PAGE_APP" "$FP_APP" "$UNDEFINED_APP"
        "$FP_PROCESS_APP" "$FP_PROCESS_LATE_APP")
    local fail='nx-test: FAILED, wrote to code|fp-trap-test: FAILED|undef-test: FAILED|fp test FAILED'
    local machine_checks=('fp-trap-test: process early passed d0-d15' 'fp-trap-test: process late passed d0-d15')
    if [ "$machine" = raspi2b ]; then
        # the Pi 2 newlib app uses the FPU; the NEON builds only run where there are d16-d31
        apps[1]=$NEWLIB_HARD_APP
        newlib_fp_line='fp test passed \(hardware\)'
        apps[7]=$FP_PROCESS_NEON_APP
        apps[8]=$FP_PROCESS_NEON_LATE_APP
        apps+=("$FP_NEON_APP")
        fail='FAILED'
        machine_checks=('nx-test: running code from the heap' 'Prefetch sp=.*status=\[[df]\]' 'Fatal Fault: process: elfExecHeapTest'
            'fp-trap-test: passed d0-d31' 'fp-trap-test: timer preemption passed d0-d31' 
            'fp-trap-test: process early passed d0-d31' 'fp-trap-test: process late passed d0-d31')
    fi
    java -jar "$UTIL_BUILDER" kernel.img arm-eabi small "bspRaspberryPi/build/exe/$kernel" "${apps[@]}"
    BOOT_FAIL_REGEX=$fail scripts/qemu-boot-test.sh kernel.img "$machine" 60 \
        ': hello world$' 'hello world from newlib' 'malloc test passed' "$newlib_fp_line" \
        'nx-test: shared page ok' \
        'nx-test: writing to code' 'Data Abort .*status=\[80[df]\]' 'Fatal Fault: process: elfWriteCodeTest' \
        'fp-trap-test: passed d0-d15' 'fp-trap-test: timer preemption passed d0-d15' \
        'undef-test: executing' 'Undefined sp=' 'Fatal Fault: process: elfUndefinedTest' \
        ${machine_checks[@]+"${machine_checks[@]}"}
}

# A thread that ends while it owns the FPU is only seen to leave a stale owner behind if nothing else uses the FPU before
# the next thread does (another user takes the ownership over and hides it), so the app that checks it is booted alone.
boot_exit_test() {
    local kernel=$1
    local machine=$2
    echo "== Boot $kernel on $machine, threads ending as the FPU owner (alone)"
    local app=$FP_EXIT_APP
    local registers=d0-d15
    if [ "$machine" = raspi2b ]; then
        app=$FP_EXIT_NEON_APP
        registers=d0-d31
    fi
    java -jar "$UTIL_BUILDER" kernel.img arm-eabi small "bspRaspberryPi/build/exe/$kernel" "$app"
    BOOT_FAIL_REGEX='FAILED' scripts/qemu-boot-test.sh kernel.img "$machine" 60 \
        "fp-trap-test: thread exit while owner passed $registers"
}

# ---- boots (the functions above are what scripts that repeat a boot reuse)
boot armRaspPi2/debug/armRaspPi2 raspi2b
boot armRaspPi2/release/armRaspPi2 raspi2b
boot armRaspPi/debug/armRaspPi raspi1ap
boot armRaspPi/release/armRaspPi raspi1ap
boot_exit_test armRaspPi2/debug/armRaspPi2 raspi2b
boot_exit_test armRaspPi2/release/armRaspPi2 raspi2b
boot_exit_test armRaspPi/debug/armRaspPi raspi1ap
boot_exit_test armRaspPi/release/armRaspPi raspi1ap
echo "== AArch64 kernels (Pi 3 and Pi 4): build, soft-float check and boot, alone and with the apps, debug and release"
scripts/boot-aarch64-kernels.sh
echo "ALL PASSED"
