# LLVM toolchain

Read it when working on the toolchain image or moving the builds from gcc to clang. The README ("LLVM toolchain") has the layout and how to build the image.

## The toolchain

- `Dockerfile.llvm`, published as `tinker-kernel-toolchain:llvm` (the gcc image stays `:latest` until the builds move). `llvmToolchain/build.gradle` installs the prebuilt LLVM release (`installLlvm`) and builds compiler-rt's builtins (`makeInstallCompilerRt`); `newlib/build.gradle` builds newlib (`makeInstallNewlibLlvm`).
- Upgrading LLVM: `llvmVersion` and the three SHA-512s in `llvmToolchain/build.gradle`. GitHub only publishes SHA-256 (the release asset digest and the provenance in `<tarball>.jsonl`), so check the download against those before taking its SHA-512; the source tarball is also GPG signed (`releases.llvm.org/release-keys.asc`).
- Variants: `llvmToolchain/variants.sh` (what is built, with which flags) and `llvmToolchain/multilib.yaml` (which flags select it) must agree. Every matching variant is used, the later ones first, which is how `-mgeneral-regs-only` AArch64 builds get `aarch64_nofp`'s builtins and `aarch64`'s newlib headers. With no matching variant (e.g. a bare `--target=arm-none-eabi`, which is ARMv4T) clang warns `-Wmissing-multilib` and links without a variant's `libc` or headers (an error under `-Werror`). That includes hard-float flag sets other than exactly `-march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard`.
- `aarch64_nofp`'s builtins are built `-mabi=aapcs-soft` (`-mgeneral-regs-only` can't compile the floating point helpers); for the integer helpers the calls are the same, and lld links them with `-mgeneral-regs-only` code.
- clang's bare-metal driver links with `ld` unless told otherwise; `bin/arm-unknown-none-eabi.cfg`, `bin/aarch64-unknown-none-elf.cfg` and the host's `<triple>.cfg` say `-fuse-ld=lld`. A different spelling of the triple (`armv7a-none-eabi`) doesn't read them.

## Moving the builds to clang

What the second step (replacing gcc) has to change, as far as is known:

- `build.gradle`: the toolchains use `clang --target=arm-none-eabi`/`--target=aarch64-none-elf` with the existing `-mcpu`/`-march`/`-mfloat-abi` flags (they select the variant) and `llvm-ar`. `-lgcc` becomes `-lclang_rt.builtins`, found in the variant's `lib` even with `-nostdlib`. gcc-only options need a clang equivalent or dropping: `-fanalyzer` (`clang --analyze`/clang-tidy), `-Wshadow=global`, `-Warray-bounds=2`, `-Wstrict-overflow=3`, `-fverbose-asm`.
- Sources: clang rejects C statements in naked functions (`archArm` `arm.c` `arm_bootstrap`, the `arm_vec.c` handlers); every `.S` file and inline asm has to get through clang's integrated assembler. The userland side (api, libtinker, elfNewlibTest) already compiles, but `archArm` warns about its coprocessor 10/11 inline asm on ARMv7 (`-Winline-asm`) and about the gcc-only `-Wanalyzer-*` pragma (`-Wunknown-warning-option`), both errors under `-Werror`.
- Tinker runtime: `install-tinker-*.sh` install `libtinker.a`, `crt0.o` and the headers into the variants (`armv6_soft`, `armv7a_hard_neon`, `aarch64`, and `armv7a_soft` if soft Pi 2 apps link newlib). gcc's `specs` file has no clang equivalent: keep the apps' explicit `-ltinker`, or put it in the `.cfg` files. clang's bare-metal driver links `crt0.o`, `-lc` and the builtins by default.
- Scripts: `check-kernel-soft-float.sh` and `check-app-float.sh` read GNU objdump/readelf output. llvm-objdump writes `addr: encoding <spaces><tab>mnemonic` (`docker/llvm-smoke-test.sh` rewrites it for `fpu-instructions*.awk`), `llvm-readelf -A` prints the attributes over several lines, and the hard-float link map check looks for `/hard/`, which is now `armv7a_hard_neon`.
- Defaults that differ from gcc: bare-metal ARMv6 is strict alignment; lld's page size for the AArch64 apps (keep `-z max-page-size=4096`).
- Host unit tests (`tinkerLocal`): clang links with lld (the host `.cfg`) and has the sanitizer runtimes.
- CI and editors: `build.yml`'s container, `.devcontainer`, `.vscode` (clang paths, `gdb-multiarch`), CLAUDE.md's build notes.
- Then delete the gcc toolchain: the `Dockerfile` gcc stages (`Dockerfile.llvm` becomes `Dockerfile`), `binutils/`, `gcc/`, `gdb/`, newlib's gcc tasks, `docker/toolchain-settings.gradle`, `docker/README`, `docker/profile.sh`, and the gcc half of `toolchain-image.yml` (`:latest` becomes the LLVM image).
