# Tinker Kernel

Small single-core hybrid/RTOS microkernel in C (gnu23) and assembly. Targets: Raspberry Pi 1 (ARMv6, `armRaspPi`) and Pi 2 (ARMv7, `armRaspPi2`, in development). AArch64 (`archAArch64`, `armRaspPi3` for the Pi 3 and QEMU `raspi3b`, `armRaspPi4`) is complete as far as QEMU can check it (a Pi 4 has run the debug and release kernels with every app but the thread-exit one on real hardware, caches on; the Pi 3 has not run on a board, see "AArch64 real hardware status" below): the libraries and the `armRaspPi3`/`armRaspPi4` kernels build and boot to EL1 on QEMU (`raspi3b`/`raspi4b`), turn the MMU and the caches on, install the exception vectors, create the kernel process and run threads at EL0 with `svc #0` system calls (debug builds also run the exception and EL0 self-tests, release builds with `-PexceptionSelfTest`). The Pi 3 kernel takes timer and UART interrupts through the BCM2835 controller (stage 8: tick, alarms and the shell work on QEMU, and the debug self-tests include a tick and alarm test); the Pi 4 does the same through a GIC-400 and the ARM generic timers (stage 8b, `driverIntcGic400` and `driverTimerArmGeneric`: QEMU's `raspi4b` never raises the BCM2835 system timer's interrupts). User threads can use FP/SIMD (lazy per-thread switching, as on 32-bit). The userland apps (`elfLoaderTest`, `elfNewlibTest`, `elfNxTest`, `elfFpTest`) also build for AArch64 (stage 9, `elf…AArch64Test` components; `installTinkerAArch64` first) and run on QEMU, and CI builds and boots them. PowerPC and x86 support has been removed. See `README.md` for concepts, packaging and QEMU/GDB instructions.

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
./gradlew installTinkerAArch64 elfNewlibAArch64TestDebugExecutable # AArch64 userland (the other apps: see "AArch64 userland" below); scripts/build-aarch64-apps.sh builds them all, boot-aarch64-kernels.sh boots them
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
- `hostTestDriver/` – runs the unit tests on the host: the ARM and AArch64 MMU attribute helpers (`test_aarch64_mmu_memory.c`), the BCM2835 and GIC-400 drivers against blocks of memory standing in for their registers, and the generic timer's tick conversions.
- `binutils/`, `gcc/`, `newlib/`, `gdb/` – tasks that download/build the cross toolchains.
- `utilBinToH/`, `utilBuilder/` – helper tools.
- `Dockerfile`, `docker/`, `.devcontainer/`, `.vscode/` – toolchain + QEMU image (installed to `/opt/tinker` via the `toolchainDir` Gradle property, published to GHCR by `.github/workflows/toolchain-image.yml`) and the VS Code dev container using it. `.github/workflows/build.yml` builds, unit-tests and boots every PR in QEMU (via `scripts/qemu-boot-test.sh`; `scripts/build-aarch64-apps.sh` and `scripts/boot-aarch64-kernels.sh` for the AArch64 apps and kernels) and is a required check on master. `scripts/local-verify.sh` runs the same steps locally.

Source convention per subproject: `src/<name>/{c,headers,asm,resources}`.

## AArch64 notes

Moved here from the README when it was trimmed. The full text is in git: `git show dcd0c1b:README.md`.

### AArch64 real hardware status

- Pi 4 (`armRaspPi4`): debug and release kernels boot to the shell on a real board with caches on (`enable_uart=1`, `dtoverlay=disable-bt`, 115200 8N1). The exception, EL0 and timer self-tests passed there, and every AArch64 app except `elfFpExitAArch64Test` ran with its expected output. Debug reaches the shell in about 0.9 s, release in about 0.15 s.
- Pi 4 untested: the GIC-400's security extensions, interrupt groups and priority mask; `CNTFRQ_EL0` as the firmware sets it (54 MHz on a Pi 4, 62.5 MHz on QEMU); FPCR/FPSR bits QEMU doesn't implement; trapped FP exceptions (class 0x2C); the FIQ, SError and AArch32 vectors (never taken, even on QEMU).
- Pi 3 (`armRaspPi3`): never run on a board. Untested: boot (including a start at EL1), the UART (its PL011 is wired to Bluetooth unless `disable-bt` is set), caches, and the GPU interrupt routing, where the ARM local peripheral routing to core 0 is left at its reset value.
- The open items are the `Arch:` entries under README "Issues / TODO".

### Boot

- Cores other than 0 park in `wfi`. The boot code drops EL3 to EL1 (QEMU starts there) or EL2 to EL1 (the Pi firmware's start level), with DAIF masked.
- The MMU and caches are off at entry, so all memory is device memory and an unaligned access faults. That is why `-mstrict-align` stays on.
- Before its first store, the boot code cleans and invalidates the data cache by set and way (`aarch64_cache_clean_invalidate_all`). The firmware leaves the cache contents unknown, and a dirty line written back later would land on kernel data.
- Order: `kernel_boot` → `bsp_initialise` (UART console, banner, `ivt_initialise`, MMU on) → `tgt_initialise` (traps FP/SIMD) → `kernel_initialise` (kernel process and idle thread) → `bsp_setup` (UART device, TTBR0 to the kernel process) → `kernel_main`.
- The first scheduler tick, 100 ms after the load-thread call, starts the first thread.
- `linker64.ld` puts `.text` last so the application table can follow `__text_end`. A bare ELF has no table, so kernels must be packaged.
- The boot stack (`__BOOT_STACK_SIZE`, 8 KB) has no guard. It is the kernel's only stack: every exception uses it, and nothing stays on it between exceptions.

### Memory

- 4 KB granule, 39-bit virtual addresses, three levels. TTBR0 is per process (its level 1 table). TTBR1 maps only the vector page (`0xFFFFFFFFFFFF0000`), in a static window shared by every process.
- Mappings are process specific (nG) and there are no ASIDs, so `TLBI VMALLE1` runs whenever TTBR0 changes.
- The kernel runs at physical addresses, so its RAM is mapped kernel-only at the same addresses in every process's table.
- The kernel process's threads run at EL0, so its RAM goes through `aarch64_map_user_ram`: `__api` to `__text_end` is read-execute and the rest is read-write and never executable. EL1 can't run a page EL0 can write, whatever PXN says.
- Boot maps RAM from `__kernel_start` (0x80000) to 32 MB, the UART page and the vector page. Nothing below the kernel is mapped, so a null pointer faults.
- Limits: only 32 MB of RAM is mapped, and `TCR_EL1.IPS` is 0, so physical addresses are 32-bit. A Pi 4's RAM above 4 GB can't be mapped.
- `aarch64_map_memory` refuses to replace a different mapping (`PARAMETERS_INVALID`), so `tgt_initialise_process` unmaps the identity mappings first.
- Permissions: `MMU_USER_ACCESS` is user-only (PXN), `MMU_KERNEL_ACCESS` is kernel-only (UXN), and `MMU_NO_ACCESS` clears the access flag. MAIR index 0 is device memory and index 1 is write-back normal memory.

### Exceptions

- `aarch64_vectors.S` puts the 16 vector entries (128 bytes each) in `.vector_page`. Each builds a 272-byte `tgt_context_t` frame (offsets are `_Static_assert`ed in `aarch64_context.h`) and calls `aarch64_vec_dispatch`. The frame is restored on return, so a handler can change `pc`.
- The handler reads `ESR_EL1` and `FAR_EL1` before anything else. Exceptions are taken with DAIF masked and the kernel never unmasks while handling one, so nothing nests.
- Routing: SVC goes to the syscall handler (result in the frame's `x0`). FP/SIMD trap from EL0 (class 0x07) does the lazy FPU switch and retries. Any other synchronous exception from EL0 (abort, undefined, `brk`) stops the process. IRQ goes to `int_handle_external_vector`. Anything else panics: a fault in the kernel is a bug, and FIQ and SError are never wanted.
- Thread frames return to EL0t with IRQ unmasked, so a tick pre-empts, and FIQ masked.
- Syscall ABI: `svc #0`, number in `x8`, parameters in `x0` to `x6`, result in `x0`.

### Interrupts and timers

- Pi 3 (`bsp_pi3.c`): BCM2835 interrupt controller. Timer 1 is the scheduler tick (100 ms), timer 3 is the alarm manager's, and the 1 MHz counter is the clock. The ARM generic timer isn't used on the Pi 3.
- Pi 4 (`bsp_pi4.c`): GIC-400 and the ARM generic timers. The physical timer is the tick, the virtual timer the alarms, and the clock is `CNTPCT_EL0`. The generic timers are used because QEMU's `raspi4b` never raises the BCM2835 system timer's interrupts. On a real Pi 4 those reach the GIC at 96 to 99, which is untested.
- The AArch64 tick callback (`bsp_aarch64_scheduler_timeout`) is empty on purpose. The interrupt manager runs the scheduler after every interrupt, so a switch in the callback is a second switch for the same tick. `bsp_pi.c` and `bsp_pi2.c` do switch there (`int_context_switch_interrupt`), and for two threads of equal priority the second switch sends them straight back.

### Self-tests

- Debug builds run them, and release builds do with `-PexceptionSelfTest`. They are the exception self-test (`AARCH64_EXCEPTION_SELFTEST`), the EL0 test (`bsp_aarch64_el0test.c`: six processes that must each make a call or fault as expected, and FP/SIMD switching), and the timer test (`bsp_aarch64_timertest.c`, both boards).
- They run at `BSP_AARCH64_SELFTEST_PRIORITY` (`BOOT_APP_PRIORITY + 64`) and above, so they finish before the apps. They count exits and faults by sequence, not by process.

### AArch64 userland

- The apps are the `elf…AArch64Test` components: `elfLoaderTest`, `elfNewlibAArch64Test`, `elfWriteCodeAArch64Test`, `elfExecHeapAArch64Test`, `elfSharedPageAArch64Test`, `elfFpAArch64Test`, `elfFpProcessAArch64Test`, `elfFpProcessLateAArch64Test`, `elfFpExitAArch64Test` and `elfUndefinedAArch64Test`. They need `installTinkerAArch64` first. `scripts/build-aarch64-apps.sh` builds them all.
- After a change to the Tinker API (`api`, `base`, `archArm`, `archAArch64`, `libtinker`), rerun `installTinkerArm` and `installTinkerAArch64`. The published image has the AArch64 runtime only once it is rebuilt; the AArch64 CI steps install it themselves.
- The kernel is built `-mgeneral-regs-only`; the apps aren't. The FP/SIMD apps pass `-march=armv8-a+fp+simd`, and `build.gradle` then drops `-mgeneral-regs-only` for them. Hard-float is the only AArch64 ABI.
- The apps link with `-Wl,-z,max-page-size=4096`. The default 64 KB page size pads segments past the 4 KB pages the kernel maps.
- Each app declares its libraries in the order api, base, then `archAArch64`, because binary-level `lib` dependencies link before a source set's own.
- libtinker's syscall stubs use newlib's types (`ssize_t`, `size_t`, `off_t`, `ptrdiff_t`). An `int` return would leave the top half of `x0` undefined for a 64-bit caller.
- The FP apps' inline asm has no clobber list on purpose. Naming v8 to v15 would make gcc save and restore them around the asm, which zeroes the values a test is checking.
- `scripts/check-app-float.sh` accepts an AArch64 ELF only as `hard`. `soft` would decode the strings the linker script puts in the executable segment as FP/SIMD instructions.
- The `Fatal Fault: process: <app>` lines from the permission apps are expected. `scripts/boot-aarch64-kernels.sh` has the expected lines for each app.
- `elfFpExitAArch64Test` must be the only app in its image.

## Floating point

- User threads switch the FPU lazily. `FPEXC.EN` is clear unless the thread owns the FPU, so its first FP/SIMD use traps, the previous owner is saved, the registers are zeroed, the thread's state is loaded and `fp_owner` is set (`kernel/src/kernel/c/process/fp_block.c`). A thread's first use always reads zero, and the zeroing happens on every ownership change.
- `thread_exit` calls `fp_owner_release` (`kernel/src/kernel/c/process/thread.c`), so an owner that exits is never saved into freed memory.
- The kernel must never use FP/SIMD. On AArch64 the trap doesn't guard it: `CPACR_EL1.FPEN` covers EL0 and EL1 together, so kernel FP use while an owner is in a syscall would not trap. `scripts/check-kernel-soft-float.sh` is the guard (it also checks the AArch64 kernels, where FP register code must be in `aarch64_fpu_*`).
- On the 32-bit ports, `arm_fpu_*` reads `FPEXC` (with `FPINST`/`FPINST2`) before any register store and sets `EN` only around each store or load. Keep that order: a pending VFP exception left by one thread would otherwise panic a kernel `stc`/`ldc`.
- The boot checks don't prove exit-while-owner. The deterministic gate is the host test `test_thread_exit_while_owner` (`kernel/src/kernelTests/c/process/test_proc_list.c`). `elfFpExitAArch64Test` has to boot alone for the boot check to mean anything.
- `elfFpProcessLateTest` waits a fixed 6 s (`START_DELAY_SECONDS`) before it starts, so it usually runs after the early process has ended. It doesn't assert that the early process ended; the log's first-use and end times show it.

## Conventions and gotchas

- Warnings are strict: `-pedantic-errors -Wall -Wextra -Werror` plus many more (see `build.gradle`). New code must compile warning-free; debug builds use `-O0 -g3`, release `-Os`. Release-only failures on the Pi have happened (optimisation-sensitive code), so test both build types.
- Freestanding, static, no libc in the kernel
- Single-core with no locking; syscalls/interrupts are not pre-emptible. Don't add locking casually.
- Debug output is gated by `DEBUG_VALUE` bit flags (list at top of `build.gradle`). In `debug_print`/`printp_out`/`error_print`, `%x`/`%X` take an `unsigned int`; use `%p`/`%P` for pointers, `mem_t` and sizes (64-bit on AArch64).
- Addresses, sizes and syscall parameters are `mem_t` (or `size_t`), never `uint32_t`/`int` (`mem_t` is 64-bit on AArch64 and `uint32_t` on the 32-bit ports).
- `-mstrict-align` stays on for AArch64 (device memory faults on an unaligned access, MMU on or off, and the flag covers the whole image); don't drop it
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
