#!/usr/bin/env bash
# Installs the AArch64 runtime (libtinker, crt0) into the toolchain, builds the AArch64 apps in debug and release and checks
# that the apps that use floating point do. Run by the CI workflow, scripts/boot-aarch64-kernels.sh and scripts/local-verify.sh.
# The runtime is installed here rather than assumed because the published toolchain image only has it once it has been
# rebuilt from a Dockerfile that runs installTinkerAArch64; reinstalling it into an image that has it changes nothing.
#   GRADLE_ARGS="--no-daemon" scripts/build-aarch64-apps.sh
set -euo pipefail
cd "$(dirname "$0")/.."

# word splitting is wanted: GRADLE_ARGS is a list of options
# shellcheck disable=SC2206
gradle_args=(--console=plain ${GRADLE_ARGS:-})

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
