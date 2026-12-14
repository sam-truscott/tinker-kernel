# Tinker Kernel

Small single-core hybrid/RTOS microkernel in C (gnu23) and assembly. Targets: Raspberry Pi 1 (ARMv6, `armRaspPi`) and Pi 2 (ARMv7, `armRaspPi2`, in development). AArch64 (`archAArch64`, `armRaspPi3` for the Pi 3 and QEMU `raspi3b`, `armRaspPi4`) is complete as far as QEMU can check it (a Pi 4 has run the debug and release kernels with every app on real hardware, caches on; the Pi 3 has not run on a board, see the README's "Real hardware checklist"): the libraries and the `armRaspPi3`/`armRaspPi4` kernels build and boot to EL1 on QEMU (`raspi3b`/`raspi4b`), turn the MMU and the caches on, install the exception vectors, create the kernel process and run threads at EL0 with `svc #0` system calls (debug builds also run the exception and EL0 self-tests, release builds with `-PexceptionSelfTest`). The Pi 3 kernel takes timer and UART interrupts through the BCM2835 controller (stage 8: tick, alarms and the shell work on QEMU, and the debug self-tests include a tick and alarm test); the Pi 4 does the same through a GIC-400 and the ARM generic timers (stage 8b, `driverIntcGic400` and `driverTimerArmGeneric`: QEMU's `raspi4b` never raises the BCM2835 system timer's interrupts). User threads can use FP/SIMD (lazy per-thread switching, as on 32-bit). The userland apps (`elfLoaderTest`, `elfNewlibTest`, `elfNxTest`, `elfFpTest`) also build for AArch64 (stage 9, `elf…AArch64Test` components; `installTinkerAArch64` first) and run on QEMU, and CI builds and boots them. PowerPC and x86 support has been removed. See `README.md` for concepts, packaging and QEMU/GDB instructions.

## Instruction
- You are here to review code (i.e. security, correctness) first, and recommend changes (via edits/commits on a branch). This is my hobby.
- You will never push to master/main - all work must be on a branch and merged via PR
- Whilst this is my hobby and I want to review the code, I'm happy for you to write code and I'll review it - especially on parts that don't interest me

## Build

Gradle (multi-project, native `c` + `assembler` plugins, wrapper at the repo root). Cross-compilers must be on `PATH`: `arm-eabi-gcc` for 32-bit ARM, `aarch64-elf-gcc` for AArch64. Both can be built into `arm-eabi/` and `aarch64-elf/` via the `binutils`/`gcc`/`newlib`/`gdb` projects (see README; these dirs are gitignored). Development happens in WSL (Debian, `~/git/tinker-kernel`); the toolchain `bin` dirs are added to `PATH` in `~/.profile`, so run builds from a login shell (`wsl -d Debian -- bash -lc './gradlew ...'`). The same toolchains are in the `ghcr.io/sam-truscott/tinker-kernel-toolchain` image (`/opt/tinker`, the dev container), which is where to build if they aren't on `PATH`. `armRaspPi2DebugExecutable` builds there.

```bash
./gradlew armRaspPi2DebugExecutable armRaspPi2ReleaseExecutable   # Pi 2 kernel
./gradlew armRaspPiDebugExecutable                                # Pi 1 kernel
./gradlew armRaspPi3DebugExecutable armRaspPi3ReleaseExecutable   # AArch64 kernel (boots on QEMU raspi3b to the shell); armRaspPi4 likewise. Debug builds run the self-tests, release ones with -PexceptionSelfTest. scripts/boot-aarch64-kernels.sh builds and boots all four on QEMU
./gradlew hostTestDriverDebugExecutable                           # unit tests on host gcc
./gradlew elfLoaderTestTinkerArm6DebugExecutable              # userland hello world (no libc)
./gradlew elfNewlibTestDebugExecutable                            # userland hello world (newlib)
./gradlew installTinkerAArch64 elfNewlibAArch64TestDebugExecutable # AArch64 userland (the other apps: README "AArch64 userland"); scripts/build-aarch64-apps.sh builds them all, boot-aarch64-kernels.sh boots them
```

Output lands in `<project>/build/exe/...`. `utilBuilder` is a separate Gradle build that packages the kernel + ELFs into `kernel.img` (`kernel8.img` for AArch64; see README, whose Quickstart does it for the Pi 4).

## Layout

- `build.gradle` – shared compiler flags, build types (debug/release), toolchains and platforms: `tinkerArm6` (ARMv6, ARM1176), `tinkerArm7` (ARMv7-a, soft-float), `tinkerArmAArch64` (ARMv8-a, aarch64-elf, `-mgeneral-regs-only -mstrict-align`), and `tinkerLocal` (host gcc, for unit tests). `settings.gradle` lists subprojects.
- `kernel/` – arch/board-independent core: `process`, `scheduler`, `memory` (dlmalloc mspaces), `objects` (pipes, semaphores, shm, timers, registry), `interrupts`, `syscall`, `loader` (ELF), `shell`, `console`, `time`, `utils`. Also builds the `kernelTests` library (the unit tests, run by `hostTestDriver`; `UNIT_TESTS` is not defined for the target kernels).
- `api/`, `base/` – userland-facing syscall API and shared base types/headers.
- `archArm/` – 32-bit ARM support. `archAArch64/` – the AArch64 port: the exception vectors (`aarch64_vectors.S`, `aarch64_vec.c`, `aarch64_esr.h`), the MMU (`aarch64_mmu.c`: long-descriptor tables behind `tgt_map_memory`, with the pure descriptor and attribute helpers in `headers/mmu/aarch64_mmu_memory.h`, and `aarch64_ram.c` for the kernel process's RAM), thread contexts and the syscall path (`aarch64_context.c`, `aarch64_thread.S`, `aarch64_syscall.c`, `headers/aarch64_abi.h`) and a 64-bit `mem_t`, sharing nothing with `archArm`, and the FP/SIMD switching (`aarch64_fpu.c`, `aarch64_fpu.S`; everything that touches a vector register is named `aarch64_fpu_*`).
- `bspRaspberryPi/` – Pi boot asm (`boot.S` Pi1, `boot2.S` Pi2), `bsp_pi.c`/`bsp_pi2.c`, shared `linker.ld`. `armRaspPi3` and `armRaspPi4` (AArch64) use `boot_aarch64.S`, `linker64.ld` and the shared `bsp_aarch64.c`, with `bsp_pi3.c`/`bsp_pi4.c` giving the UART address and the board's interrupt controller, timers and clock.
- `driverSocBcm2835/` – timer, serial, intc drivers (shared by the Pi 1, Pi 2 and Pi 3 targets; the Pi 4's AArch64 BSP uses only the serial driver).
- `driverIntcGic400/` – GIC-400 interrupt controller driver (plain memory-mapped C, used by the Pi 4; builds for AArch64 and the host).
- `driverTimerArmGeneric/` – ARM generic timers and clock (the Pi 4's tick, alarms and clock; AArch64 only, as its system register accessors are AArch64's).
- `libelf/` (third-party ISC), `elfLoaderTest/`, `elfNewlibTest/`, `elfNxTest/`, `elfFpTest/` – ELF parsing and test userland programs (the AArch64 ones are separate `…AArch64Test` components).
- `hostTestDriver/` – runs the unit tests on the host.
- `binutils/`, `gcc/`, `newlib/`, `gdb/` – tasks that download/build the cross toolchains.
- `utilBinToH/`, `utilBuilder/` – helper tools.
- `Dockerfile`, `docker/`, `.devcontainer/`, `.vscode/` – toolchain + QEMU image (installed to `/opt/tinker` via the `toolchainDir` Gradle property, published to GHCR by `.github/workflows/toolchain-image.yml`) and the VS Code dev container using it. `.github/workflows/build.yml` builds, unit-tests and boots every PR in QEMU (via `scripts/qemu-boot-test.sh`; `scripts/build-aarch64-apps.sh` and `scripts/boot-aarch64-kernels.sh` for the AArch64 apps and kernels) and is a required check on master. `scripts/local-verify.sh` runs the same steps locally.

Source convention per subproject: `src/<name>/{c,headers,asm,resources}`.

## Conventions and gotchas

- Warnings are strict: `-pedantic-errors -Wall -Wextra -Werror` plus many more (see `build.gradle`). New code must compile warning-free; debug builds use `-O0 -g3`, release `-Os`. Release-only failures on the Pi have happened (optimisation-sensitive code), so test both build types.
- Freestanding, static, no libc in the kernel
- Single-core with no locking; syscalls/interrupts are not pre-emptible. Don't add locking casually.
- Debug output is gated by `DEBUG_VALUE` bit flags (list at top of `build.gradle`). In `debug_print`/`printp_out`/`error_print`, `%x`/`%X` take an `unsigned int`; use `%p`/`%P` for pointers, `mem_t` and sizes (64-bit on AArch64).
- Addresses, sizes and syscall parameters are `mem_t` (or `size_t`), never `uint32_t`/`int` (`mem_t` is 64-bit on AArch64 and `uint32_t` on the 32-bit ports).
- `-mstrict-align` stays on for the AArch64 kernel and libraries: device registers must be accessed aligned (device memory faults on an unaligned access, MMU on or off) and the flag covers the whole image. Don't drop it
- Don't edit `libelf/` or `kernel/.../memory/dlmalloc` (third-party).
- Per-library target platforms are declared in each subproject's `build.gradle`; add new platforms there when adding a target.
- Known open issues (cache on at startup breaks BSP init, Pi 2 multicore) are tracked in the README.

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
