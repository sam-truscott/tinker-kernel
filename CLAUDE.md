# Tinker Kernel

Small single-core hybrid/RTOS microkernel in C (gnu23) and assembly. Targets: Raspberry Pi 1 (ARMv6, `armRaspPi`), Pi 2 (ARMv7, `armRaspPi2`, in development) and AArch64 for the Pi 3 (`armRaspPi3`, also QEMU `raspi3b`) and Pi 4 (`armRaspPi4`). AArch64 is complete as far as QEMU can check it: a Pi 4 has run the kernels and apps on real hardware (caches on), the Pi 3 has never run on a board. User threads can use FP/SIMD (lazy switching); the kernel never does. PowerPC and x86 support has been removed. See `README.md` for concepts, packaging, QEMU/GDB instructions and the open issues ("Issues / TODO").

## Topic docs

Not loaded automatically. Read the one you need before working in that area (or grep it for specifics):

- [docs/arm32.md](docs/arm32.md) – Pi 1/Pi 2: `archArm`, boot files, 32-bit build and gotchas.
- [docs/aarch64.md](docs/aarch64.md) – AArch64 port: status and real-hardware coverage, layout, boot, memory/MMU, exceptions, interrupts and timers, self-tests, userland apps.
- [docs/floating-point.md](docs/floating-point.md) – lazy FP/SIMD switching, `fp_owner`, the kernel-never-uses-FP rule and its checks.
- [docs/llvm.md](docs/llvm.md) – the LLVM toolchain (image, runtime variants, upgrading) and the clang/Gradle build gotchas.

## Instruction
- You are here to review code (i.e. security, correctness) first, and recommend changes (via edits/commits on a branch). This is my hobby.
- You will never push to master/main - all work must be on a branch and merged via PR
- Whilst this is my hobby and I want to review the code, I'm happy for you to write code and I'll review it - especially on parts that don't interest me

## Build

Gradle (multi-project, native `c` + `assembler` plugins, wrapper at the repo root). The toolchain is LLVM (clang `--target=arm-none-eabi`/`aarch64-none-elf`, lld, `llvm-*` binutils, compiler-rt builtins and newlib per runtime variant) in `<toolchainDir>/llvm`, on `PATH`. It is in the `ghcr.io/sam-truscott/tinker-kernel-toolchain` image (`/opt/tinker`, the dev container), which is where to build; `llvmToolchain`/`newlib` can install it elsewhere (README "Toolchain"). Development happens in WSL (Debian, `~/git/tinker-kernel`), building in that image (`docker run ... ghcr.io/sam-truscott/tinker-kernel-toolchain:latest`).

```bash
./gradlew armRaspPi2DebugExecutable armRaspPi2ReleaseExecutable   # Pi 2 kernel
./gradlew armRaspPiDebugExecutable                                # Pi 1 kernel
./gradlew armRaspPi3DebugExecutable armRaspPi3ReleaseExecutable   # AArch64 kernel; armRaspPi4 likewise (docs/aarch64.md)
./gradlew hostTestDriverDebugExecutable                           # unit tests on host clang, ASan + UBSan
./gradlew elfNewlibTestDebugExecutable                            # userland hello world (newlib); AArch64 apps: docs/aarch64.md
```

Output lands in `<project>/build/exe/...`. `utilBuilder` is a separate Gradle build that packages the kernel + ELFs into `kernel.img` (`kernel8.img` for AArch64; see README, whose Quickstart does it for the Pi 4). `scripts/local-verify.sh` runs the CI steps locally. After a change to the Tinker API (`api`, `base`, `archArm`, `archAArch64`, `libtinker`), rerun `installTinkerArm` and `installTinkerAArch64`.

## Layout

- `build.gradle` – shared compiler flags, build types (debug/release), toolchains and platforms: `tinkerArm6` (ARMv6, ARM1176), `tinkerArm7` (ARMv7-a, soft-float), `tinkerArmAArch64` (ARMv8-a, aarch64-none-elf, `-mgeneral-regs-only -mstrict-align`), and `tinkerLocal` (host clang with the sanitizers, for unit tests), all targets of the one `Clang` toolchain. `./gradlew compileCommands` writes `compile_commands.json` (clangd). `settings.gradle` lists subprojects.
- `kernel/` – arch/board-independent core: `process`, `scheduler`, `memory` (dlmalloc mspaces), `objects` (pipes, semaphores, shm, timers, registry), `interrupts`, `syscall`, `loader` (ELF), `shell`, `console`, `time`, `utils`. Also builds the `kernelTests` library (the unit tests, run by `hostTestDriver`; `UNIT_TESTS` is not defined for the target kernels).
- `api/`, `base/` – userland-facing syscall API and shared base types/headers.
- `archArm/` – 32-bit ARM support. `archAArch64/` – the AArch64 port; it shares nothing with `archArm`.
- `bspRaspberryPi/` – board support: Pi 1/Pi 2 boot asm and `bsp_pi.c`/`bsp_pi2.c`; AArch64 `boot_aarch64.S`, `linker64.ld`, `bsp_aarch64.c`, `bsp_pi3.c`/`bsp_pi4.c`.
- `driverSocBcm2835/` – timer, serial, intc drivers (Pi 1, Pi 2, Pi 3; the Pi 4 uses only the serial driver). `driverIntcGic400/` – GIC-400 (Pi 4). `driverTimerArmGeneric/` – ARM generic timers and clock (Pi 4, AArch64 only).
- `libelf/` (third-party ISC), `elfLoaderTest/`, `elfNewlibTest/`, `elfNxTest/`, `elfFpTest/` – ELF parsing and test userland programs (the AArch64 ones are separate `…AArch64Test` components).
- `hostTestDriver/` – runs the unit tests on the host (kernel tests, MMU attribute helpers, the drivers against fake registers).
- `llvmToolchain/`, `newlib/` – tasks that install LLVM and build compiler-rt's builtins and newlib for each runtime variant. `utilBinToH/`, `utilBuilder/` – helper tools.
- `Dockerfile`, `docker/`, `.devcontainer/`, `.vscode/` – toolchain + QEMU image (installed to `/opt/tinker` via the `toolchainDir` Gradle property, published to GHCR by `.github/workflows/toolchain-image.yml`) and the VS Code dev container using it. `.github/workflows/build.yml` builds, unit-tests and boots every PR in QEMU (via `scripts/qemu-boot-test.sh`, `scripts/build-aarch64-apps.sh` and `scripts/boot-aarch64-kernels.sh`) and is a required check on master.

Source convention per subproject: `src/<name>/{c,headers,asm,resources}`.

## Conventions and gotchas

- Warnings are strict: `-pedantic-errors -Wall -Wextra -Werror` plus many more (see `build.gradle`). New code must compile warning-free; debug builds use `-O0 -g3`, release `-Os`. Release-only failures on the Pi have happened (optimisation-sensitive code), so test both build types.
- Freestanding, static, no libc in the kernel
- Single-core with no locking; syscalls/interrupts are not pre-emptible. Don't add locking casually.
- Debug output is gated by `DEBUG_VALUE` bit flags (list at top of `build.gradle`). In `debug_print`/`printp_out`/`error_print`, `%x`/`%X` take an `unsigned int`; use `%p`/`%P` for pointers, `mem_t` and sizes (64-bit on AArch64).
- Addresses, sizes and syscall parameters are `mem_t` (or `size_t`), never `uint32_t`/`int` (`mem_t` is 64-bit on AArch64 and `uint32_t` on the 32-bit ports).
- `-mstrict-align` stays on for AArch64 (device memory faults on an unaligned access, MMU on or off, and the flag covers the whole image); don't drop it
- The kernel must never use FP/SIMD (`scripts/check-kernel-soft-float.sh` enforces it); see `docs/floating-point.md`.
- Don't edit `libelf/` or `kernel/.../memory/dlmalloc` (third-party).
- Per-library target platforms are declared in each subproject's `build.gradle`; add new platforms there when adding a target.
- Known open issues are tracked in the README ("Issues / TODO").

## Code style

- For sign-offs by a human, interrupt the flow (i.e. immediate) rather than document it in a PR/MR where the human may miss it
- Keep comments sparse: only add a brief comment when the code is not obvious from the function or variable names.
- Method signatures with a single argument go on a single line, if they have multiple it's one argument per line
- Method signatures with no arguments should explicitly say so (i.e. void)
- Use const aggressively, i.e. if a method only reads data use const, if the argument is a pointer, use const * const to ensure the pointer isn't changed either
- Short (10 lines or less) static methods, top of file. For longer static methods (i.e. file-local) the method signatures are at the top, implementations are at the bottom
- Restrict use of the C language. Avoid the following without human sign-off: 
  - goto, setjmp, longjmp - hard to follow flow
  - variable length arrays - kernel code should be 'sized' with constraints which can be changed at build time
  - recursion - see recursion - avoid unbounded loops that would lock the kernel / stack overflow. Even a watchdog protects this, doesn't avoid it
  - bitfields - avoid due to compiler issues, prefer masks & shifts
  - union - ambiguous, human sign-off and only when a 'type' field is present to switch on
  - function tables - avoid function pointers in an array, keep as switch for simplicity for reading. Structs of pointers are allowed (i.e. named callbacks)
  - variadic args - restricted to existing print_out, debug_print functions, not allowed elsewhere without sign-off
  - pragma statements without comments - often used near hardware/low-level code
- Avoid use of short (single) char variable names (e.g. i for loops)
- Typedefs are suffixed with _t. If the structure is for a type (below) then name the type t_internal in the c file
- Types (i.e. object-based types linked list) should have a separate header and c impl file. All types should have a create (on heap) and initialise (via a pointer for types on the stack)
- All arrays are fixed length unless you get sign-off from a human
- Guards come first, exit early
- For the syscall APIs, ensure return codes reflect any failures (such as guard failures)
- Short hand if-else (?:) statements allowed if they fit on a single line
- Prefer defined-sized loops (i.e. around a variable/size) and avoid do/while loops unless sign-off from a human
- For hardware, some loops may be open-ended (i.e. polling) should have a retry limit or timeout - if the timeout requires said hardware, exception requires human sign-off
- For hardware, remember to use volatile
- For in-line asm, short parts can use inline assembly in C files. Longer asm in separate files
- Asm is in the arch, driver, and bsp packages only - nothing in the kernel
- Try to inline short/hot paths
- Avoid passing method signatures for pointers without a type, i.e. create a type and use that. This is typically restricted to call-backs, other usage should be signed-off by human
- Switches should have defaults - even if the default is simply to kernel panic
- Kernel code should never use malloc, only the internal pools (mem_pool)
- Avoid floats and doubles entirely in the kernel - it is built soft-float and lazy FPU switching relies on it never touching the FPU (`scripts/check-kernel-soft-float.sh` enforces it). User code may use floats
