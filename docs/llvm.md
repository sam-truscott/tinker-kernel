# LLVM toolchain

Read it when working on the toolchain image, the compiler flags or the build scripts. The README ("Toolchain") has the layout and how to build the image.

## The toolchain

- `Dockerfile`, published as `tinker-kernel-toolchain:latest` (CI uses it). `llvmToolchain/build.gradle` installs the prebuilt LLVM release (`installLlvm`: clang, lld, clangd, the LLVM binutils) and builds compiler-rt's builtins (`makeInstallCompilerRt`); `newlib/build.gradle` builds newlib (`makeInstallNewlib`). Both use the `Downloader` in `gradle/downloader.gradle`.
- Upgrading LLVM: `llvmVersion` and the three SHA-512s in `llvmToolchain/build.gradle`. GitHub only publishes SHA-256 (the release asset digest and the provenance in `<tarball>.jsonl`), so check the download against those before taking its SHA-512; the source tarball is also GPG signed (`releases.llvm.org/release-keys.asc`).
- Variants: `llvmToolchain/variants.sh` (what is built, with which flags) and `llvmToolchain/multilib.yaml` (which flags select it) must agree. Every matching variant is used, the later ones first, which is how `-mgeneral-regs-only` AArch64 builds get `aarch64_nofp`'s builtins and `aarch64`'s newlib headers. With no matching variant (e.g. a bare `--target=arm-none-eabi`, which is ARMv4T) clang warns `-Wmissing-multilib` and links without a variant's `libc` or headers (an error under `-Werror`, which the link flags have). That includes hard-float flag sets other than exactly `-march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard`.
- `aarch64_nofp`'s builtins are built `-mabi=aapcs-soft` (`-mgeneral-regs-only` can't compile the floating point helpers); for the integer helpers the calls are the same, and lld links them with `-mgeneral-regs-only` code.
- clang's bare-metal driver links with `ld` unless told otherwise; `bin/arm-unknown-none-eabi.cfg`, `bin/aarch64-unknown-none-elf.cfg` and the host's `<triple>.cfg` say `-fuse-ld=lld`. A different spelling of the triple (`armv7a-none-eabi`) doesn't read them.
- Tinker runtime: `installTinkerArm`/`installTinkerAArch64` (`libtinker/install-tinker-*.sh`) put `libtinker.a`, `crt0.o` and the headers into the `armv6_soft`, `armv7a_hard_neon` and `aarch64` variants. The platforms link `-nostdlib`, so the apps name them (`-l:crt0.o -lc -ltinker -lclang_rt.builtins`).

## Builds

- `build.gradle`: one `Clang` toolchain (`tinkerClang`) with a target per platform, `tinkerLocal` (the host unit tests) included: a second Clang toolchain claims the host platform, or the ARM ones, depending on the order. `compilerProbeArgs` give each target's `--target` and flags to Gradle's probe for the system include directories, which it passes with `-nostdinc`; without them the variant's newlib headers are replaced by the host's glibc ones.
- Gradle doesn't see a change to a toolchain's `withArguments` or to a linker script as a change of a task's inputs: delete the build directories (or use `--rerun-tasks`) after one.
- clang takes the last of `-Wfoo`/`-Wno-foo`, and a component's own `binaries.all` arguments come before the root's common ones, so libelf's relaxed warnings are a `thirdPartyWarnings` property the root appends last.
- clang has no per-function optimisation (`#pragma GCC optimize` is an error, `__attribute__((optimize))` ignored): dlmalloc is compiled through `kernel/.../memory/mem_dlmalloc.c`, which silences its gcc-only pragmas without editing it (so debug builds have it at `-O0`).
- clang's vectorisers (on at `-Oz`) put compiler generated FP/SIMD code between the FP test apps' inline asm, which expects the registers it set to be left alone: `elfFpTest` builds with `-fno-vectorize -fno-slp-vectorize`.
- lld puts an orphan `.got` straight after `.text`, so the app linker scripts place `.got`/`.got.plt` in the writable data.
- Integrated assembler: the 32-bit exception stubs are `archArm/.../asm/arm_vec_stubs.S` (clang allows no C in naked functions); Gradle doesn't run the preprocessor on `.S` sources, so constants are `.equ`. `arm_fpu.c`'s cp10/cp11 accesses need `-Winline-asm` off there.
- ARMv6 is `-mno-unaligned-access` (clang's bare-metal default; gcc allowed unaligned accesses).
- Host unit tests build with `-fsanitize=address,undefined -fno-sanitize-recover=all`, linked dynamically (the sanitizer runtimes can't be static); a finding aborts the run.
- Scripts read llvm-objdump/llvm-readelf output. llvm-objdump decodes only what an ELF's attributes allow, so soft-float ARM ELFs are disassembled with `--mattr=+vfp4,+neon` and the kernel check fails on an `<unknown>` instruction. utilBuilder's tool prefix is `llvm`.
- Editors: `./gradlew <a build> compileCommands [-PcompileCommandsPlatform=tinkerArm7] [-PcompileCommandsBuildType=release]` writes `compile_commands.json` from the arguments Gradle last passed, for clangd.

## Not done

- `./gradlew <a build> staticAnalysis [-PcompileCommandsPlatform=tinkerArm7] [-PcompileCommandsBuildType=release]` runs `clang --analyze` over the files the last build compiled (each with its own arguments, so `-Werror` fails on a finding; libelf and dlmalloc are skipped). It replaces gcc's `-fanalyzer`; clang-tidy is not installed.
