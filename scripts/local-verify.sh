#!/usr/bin/env bash
# Local equivalent of .github/workflows/build.yml: builds the kernels and apps, runs the host unit tests,
# packages kernel.img and boots every kernel in QEMU. Keep it in step with build.yml (same apps, same patterns).
# Run from a login shell so the cross-compilers are on PATH:  wsl -d Debian -- bash -lc 'cd ~/git/tinker-kernel-fp && scripts/local-verify.sh'
set -euo pipefail
cd "$(dirname "$0")/.."

LOADER_APP=elfLoaderTest/build/exe/elfLoaderTest/tinkerArm6/debug/elfLoaderTest
NEWLIB_SOFT_APP=elfNewlibTest/build/exe/elfNewlibTest/debug/elfNewlibTest
NEWLIB_HARD_APP=elfNewlibTest/build/exe/elfNewlibHwFpTest/debug/elfNewlibHwFpTest
WRITE_CODE_APP=elfNxTest/build/exe/elfWriteCodeTest/debug/elfWriteCodeTest
EXEC_HEAP_APP=elfNxTest/build/exe/elfExecHeapTest/debug/elfExecHeapTest
SHARED_PAGE_APP=elfNxTest/build/exe/elfSharedPageTest/debug/elfSharedPageTest
FP_APP=elfFpTest/build/exe/elfFpTest/debug/elfFpTest
FP_NEON_APP=elfFpTest/build/exe/elfFpNeonTest/debug/elfFpNeonTest
UNDEFINED_APP=elfFpTest/build/exe/elfUndefinedTest/debug/elfUndefinedTest
UTIL_BUILDER=${UTIL_BUILDER:-utilBuilder/build/libs/utilBuilder-bin-1.0.0.jar}
[ -f "$UTIL_BUILDER" ] || UTIL_BUILDER=/home/sam/git/tinker-kernel/utilBuilder/build/libs/utilBuilder-bin-1.0.0.jar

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
    elfFpTestDebugExecutable elfFpNeonTestDebugExecutable elfUndefinedTestDebugExecutable

echo "== Newlib app floating point: Pi 1 software, Pi 2 hardware"
scripts/check-app-float.sh soft "$NEWLIB_SOFT_APP"
scripts/check-app-float.sh hard "$NEWLIB_HARD_APP" series_test hardware_test

boot() {
    local kernel=$1
    local machine=$2
    echo "== Boot $kernel on $machine"
    local newlib_fp_line='fp test passed \(software\)'
    local apps=("$LOADER_APP" "$NEWLIB_SOFT_APP" "$WRITE_CODE_APP" "$EXEC_HEAP_APP" "$SHARED_PAGE_APP" "$FP_APP" "$UNDEFINED_APP")
    local fail='nx-test: FAILED, wrote to code|fp-trap-test: FAILED|undef-test: FAILED|fp test FAILED'
    local fpu_line='FPU: vfp, 16 double registers'
    local machine_checks=()
    if [ "$machine" = raspi2b ]; then
        # the Pi 2 newlib app uses the FPU; the NEON build only runs where there are d16-d31
        apps[1]=$NEWLIB_HARD_APP
        newlib_fp_line='fp test passed \(hardware\)'
        apps+=("$FP_NEON_APP")
        fail='FAILED'
        fpu_line='FPU: vfp, 32 double registers'
        machine_checks=('nx-test: running code from the heap' 'Prefetch sp=.*status=\[[df]\]' 'Fatal Fault: process: elfExecHeapTest'
            'fp-trap-test: passed d0-d31')
    fi
    java -jar "$UTIL_BUILDER" kernel.img arm-eabi small "bspRaspberryPi/build/exe/$kernel" "${apps[@]}"
    BOOT_FAIL_REGEX=$fail scripts/qemu-boot-test.sh kernel.img "$machine" 60 \
        "$fpu_line" ': hello world$' 'hello world from newlib' 'malloc test passed' "$newlib_fp_line" \
        'nx-test: shared page ok' \
        'nx-test: writing to code' 'Data Abort .*status=\[80[df]\]' 'Fatal Fault: process: elfWriteCodeTest' \
        'fp-trap-test: passed d0-d15' \
        'undef-test: executing' 'Undefined sp=' 'Fatal Fault: process: elfUndefinedTest' \
        ${machine_checks[@]+"${machine_checks[@]}"}
}

boot armRaspPi2/debug/armRaspPi2 raspi2b
boot armRaspPi2/release/armRaspPi2 raspi2b
boot armRaspPi/debug/armRaspPi raspi1ap
boot armRaspPi/release/armRaspPi raspi1ap
echo "ALL PASSED"
