# AArch64

Moved out of `CLAUDE.md`; read the section you need when working on `archAArch64`, the Pi 3/Pi 4 BSPs, the GIC-400 or generic timer drivers, or the AArch64 userland. Earlier history of these notes: `git show dcd0c1b:README.md`.

## Status

AArch64 (`archAArch64`, `armRaspPi3` for the Pi 3 and QEMU `raspi3b`, `armRaspPi4`) is complete as far as QEMU can check it. The libraries and the `armRaspPi3`/`armRaspPi4` kernels build and boot to EL1 on QEMU (`raspi3b`/`raspi4b`), turn the MMU and the caches on, install the exception vectors, create the kernel process and run threads at EL0 with `svc #0` system calls. Debug builds also run the exception and EL0 self-tests; release builds do with `-PexceptionSelfTest`.

The Pi 3 kernel takes timer and UART interrupts through the BCM2835 controller (stage 8: tick, alarms and the shell work on QEMU, and the debug self-tests include a tick and alarm test). The Pi 4 does the same through a GIC-400 and the ARM generic timers (stage 8b, `driverIntcGic400` and `driverTimerArmGeneric`: QEMU's `raspi4b` never raises the BCM2835 system timer's interrupts). User threads can use FP/SIMD (lazy per-thread switching, as on 32-bit; see `floating-point.md`). The userland apps (`elfLoaderTest`, `elfNewlibTest`, `elfNxTest`, `elfFpTest`) also build for AArch64 (stage 9, `elf…AArch64Test` components; `installTinkerAArch64` first) and run on QEMU, and CI builds and boots them.

## Build

```bash
./gradlew armRaspPi3DebugExecutable armRaspPi3ReleaseExecutable    # boots on QEMU raspi3b to the shell; armRaspPi4 likewise
./gradlew installTinkerAArch64 elfNewlibAArch64TestDebugExecutable # AArch64 userland (the other apps: see "AArch64 userland")
```

Built by clang for `aarch64-none-elf` (the toolchain image, `docs/llvm.md`). Debug builds run the self-tests, release ones with `-PexceptionSelfTest`. `scripts/boot-aarch64-kernels.sh` builds and boots all four kernels on QEMU, and `scripts/build-aarch64-apps.sh` builds all the apps. The kernel is packaged with `utilBuilder` into `kernel8.img` (see the README Quickstart for the Pi 4).

## Layout

- `archAArch64/` – the exception vectors (`aarch64_vectors.S`, `aarch64_vec.c`, `aarch64_esr.h`), the MMU (`aarch64_mmu.c`: long-descriptor tables behind `tgt_map_memory`, with the pure descriptor and attribute helpers in `headers/mmu/aarch64_mmu_memory.h`, and `aarch64_ram.c` for the kernel process's RAM), thread contexts and the syscall path (`aarch64_context.c`, `aarch64_thread.S`, `aarch64_syscall.c`, `headers/aarch64_abi.h`) and a 64-bit `mem_t`, sharing nothing with `archArm`, and the FP/SIMD switching (`aarch64_fpu.c`, `aarch64_fpu.S`; everything that touches a vector register is named `aarch64_fpu_*`).
- `bspRaspberryPi/` – `armRaspPi3` and `armRaspPi4` use `boot_aarch64.S`, `linker64.ld` and the shared `bsp_aarch64.c`, with `bsp_pi3.c`/`bsp_pi4.c` giving the UART address and the board's interrupt controller, timers and clock.
- `driverIntcGic400/` – GIC-400 interrupt controller driver (plain memory-mapped C, used by the Pi 4; builds for AArch64 and the host).
- `driverTimerArmGeneric/` – ARM generic timers and clock (the Pi 4's tick, alarms and clock; AArch64 only, as its system register accessors are AArch64's).
- `driverSocBcm2835/` – the Pi 3 uses its timer, serial and intc drivers; the Pi 4 uses only the serial driver.
- `hostTestDriver/` – host unit tests: the ARM and AArch64 MMU attribute helpers (`test_aarch64_mmu_memory.c`), the BCM2835 and GIC-400 drivers against blocks of memory standing in for their registers, and the generic timer's tick conversions.
- The AArch64 apps are separate `…AArch64Test` components of `elfLoaderTest/`, `elfNewlibTest/`, `elfNxTest/` and `elfFpTest/`.
- `build.gradle` platform `tinkerArmAArch64`: ARMv8-a, `aarch64-none-elf`, `-mgeneral-regs-only -mstrict-align`.

## Real hardware status

- Pi 4 (`armRaspPi4`): debug and release kernels boot to the shell on a real board with caches on (`enable_uart=1`, `dtoverlay=disable-bt`, 115200 8N1). The exception, EL0 and timer self-tests passed there, and every AArch64 app except `elfFpExitAArch64Test` ran with its expected output. Debug reaches the shell in about 0.9 s, release in about 0.15 s.
- Pi 4 untested: the GIC-400's security extensions, interrupt groups and priority mask; `CNTFRQ_EL0` as the firmware sets it (54 MHz on a Pi 4, 62.5 MHz on QEMU); FPCR/FPSR bits QEMU doesn't implement; trapped FP exceptions (class 0x2C); the FIQ, SError and AArch32 vectors (never taken, even on QEMU).
- Pi 3 (`armRaspPi3`): never run on a board. Untested: boot (including a start at EL1), the UART (its PL011 is wired to Bluetooth unless `disable-bt` is set), caches, and the GPU interrupt routing, where the ARM local peripheral routing to core 0 is left at its reset value.
- The open items are the `Arch:` entries under README "Issues / TODO".

## Boot

- Cores other than 0 park in `wfi`. The boot code drops EL3 to EL1 (QEMU starts there) or EL2 to EL1 (the Pi firmware's start level), with DAIF masked.
- The MMU and caches are off at entry, so all memory is device memory and an unaligned access faults. That is why `-mstrict-align` stays on.
- Before its first store, the boot code cleans and invalidates the data cache by set and way (`aarch64_cache_clean_invalidate_all`). The firmware leaves the cache contents unknown, and a dirty line written back later would land on kernel data.
- Order: `kernel_boot` → `bsp_initialise` (UART console, banner, `ivt_initialise`, MMU on) → `tgt_initialise` (traps FP/SIMD) → `kernel_initialise` (kernel process and idle thread) → `bsp_setup` (UART device, TTBR0 to the kernel process) → `kernel_main`.
- The first scheduler tick, 100 ms after the load-thread call, starts the first thread.
- `linker64.ld` puts `.text` last so the application table can follow `__text_end`. A bare ELF has no table, so kernels must be packaged.
- The boot stack (`__BOOT_STACK_SIZE`, 8 KB) has no guard. It is the kernel's only stack: every exception uses it, and nothing stays on it between exceptions.

## Memory

- 4 KB granule, 39-bit virtual addresses, three levels. TTBR0 is per process (its level 1 table). TTBR1 maps only the vector page (`0xFFFFFFFFFFFF0000`), in a static window shared by every process.
- Mappings are process specific (nG) and there are no ASIDs, so `TLBI VMALLE1` runs whenever TTBR0 changes.
- The kernel runs at physical addresses, so its RAM is mapped kernel-only at the same addresses in every process's table.
- The kernel process's threads run at EL0, so its RAM goes through `aarch64_map_user_ram`: `__api` to `__text_end` is read-execute and the rest is read-write and never executable. EL1 can't run a page EL0 can write, whatever PXN says.
- Boot maps RAM from `__kernel_start` (0x80000) to 32 MB, the UART page and the vector page. Nothing below the kernel is mapped, so a null pointer faults.
- Limits: only 32 MB of RAM is mapped, and `TCR_EL1.IPS` is 0, so physical addresses are 32-bit. A Pi 4's RAM above 4 GB can't be mapped.
- `aarch64_map_memory` refuses to replace a different mapping (`PARAMETERS_INVALID`), so `tgt_initialise_process` unmaps the identity mappings first.
- Permissions: `MMU_USER_ACCESS` is user-only (PXN), `MMU_KERNEL_ACCESS` is kernel-only (UXN), and `MMU_NO_ACCESS` clears the access flag. MAIR index 0 is device memory and index 1 is write-back normal memory.

## Exceptions

- `aarch64_vectors.S` puts the 16 vector entries (128 bytes each) in `.vector_page`. Each builds a 272-byte `tgt_context_t` frame (offsets are `_Static_assert`ed in `aarch64_context.h`) and calls `aarch64_vec_dispatch`. The frame is restored on return, so a handler can change `pc`.
- The handler reads `ESR_EL1` and `FAR_EL1` before anything else. Exceptions are taken with DAIF masked and the kernel never unmasks while handling one, so nothing nests.
- Routing: SVC goes to the syscall handler (result in the frame's `x0`). FP/SIMD trap from EL0 (class 0x07) does the lazy FPU switch and retries. Any other synchronous exception from EL0 (abort, undefined, `brk`) stops the process. IRQ goes to `int_handle_external_vector`. Anything else panics: a fault in the kernel is a bug, and FIQ and SError are never wanted.
- Thread frames return to EL0t with IRQ unmasked, so a tick pre-empts, and FIQ masked.
- Syscall ABI: `svc #0`, number in `x8`, parameters in `x0` to `x6`, result in `x0`.

## Interrupts and timers

- Pi 3 (`bsp_pi3.c`): BCM2835 interrupt controller. Timer 1 is the scheduler tick (100 ms), timer 3 is the alarm manager's, and the 1 MHz counter is the clock. The ARM generic timer isn't used on the Pi 3.
- Pi 4 (`bsp_pi4.c`): GIC-400 and the ARM generic timers. The physical timer is the tick, the virtual timer the alarms, and the clock is `CNTPCT_EL0`. The generic timers are used because QEMU's `raspi4b` never raises the BCM2835 system timer's interrupts. On a real Pi 4 those reach the GIC at 96 to 99, which is untested.
- The AArch64 tick callback (`bsp_aarch64_scheduler_timeout`) is empty on purpose. The interrupt manager runs the scheduler after every interrupt, so a switch in the callback is a second switch for the same tick. `bsp_pi.c` and `bsp_pi2.c` do switch there (`int_context_switch_interrupt`), and for two threads of equal priority the second switch sends them straight back.

## Self-tests

- Debug builds run them, and release builds do with `-PexceptionSelfTest`. They are the exception self-test (`AARCH64_EXCEPTION_SELFTEST`), the EL0 test (`bsp_aarch64_el0test.c`: six processes that must each make a call or fault as expected, and FP/SIMD switching), and the timer test (`bsp_aarch64_timertest.c`, both boards).
- They run at `BSP_AARCH64_SELFTEST_PRIORITY` (`BOOT_APP_PRIORITY + 64`) and above, so they finish before the apps. They count exits and faults by sequence, not by process.

## AArch64 userland

- The apps are the `elf…AArch64Test` components: `elfLoaderTest`, `elfNewlibAArch64Test`, `elfWriteCodeAArch64Test`, `elfExecHeapAArch64Test`, `elfSharedPageAArch64Test`, `elfFpAArch64Test`, `elfFpProcessAArch64Test`, `elfFpProcessLateAArch64Test`, `elfFpExitAArch64Test` and `elfUndefinedAArch64Test`. They need `installTinkerAArch64` first. `scripts/build-aarch64-apps.sh` builds them all.
- After a change to the Tinker API (`api`, `base`, `archArm`, `archAArch64`, `libtinker`), rerun `installTinkerArm` and `installTinkerAArch64`. The image has no Tinker runtime; `installTinkerAArch64` puts it in the `aarch64` variant, and the AArch64 CI steps run it.
- The kernel is built `-mgeneral-regs-only`; the apps aren't. The FP/SIMD apps pass `-march=armv8-a+fp+simd`, and `build.gradle` then drops `-mgeneral-regs-only` for them. Hard-float is the only AArch64 ABI.
- The apps link with `-Wl,-z,max-page-size=4096`. The default 64 KB page size pads segments past the 4 KB pages the kernel maps.
- Each app declares its libraries in the order api, base, then `archAArch64`, because binary-level `lib` dependencies link before a source set's own.
- libtinker's syscall stubs use newlib's types (`ssize_t`, `size_t`, `off_t`, `ptrdiff_t`). An `int` return would leave the top half of `x0` undefined for a 64-bit caller.
- The FP apps' inline asm has no clobber list on purpose. Naming v8 to v15 would make the compiler save and restore them around the asm, which zeroes the values a test is checking.
- `scripts/check-app-float.sh` accepts an AArch64 ELF only as `hard`. `soft` would decode the strings the linker script puts in the executable segment as FP/SIMD instructions.
- The `Fatal Fault: process: <app>` lines from the permission apps are expected. `scripts/boot-aarch64-kernels.sh` has the expected lines for each app.
- `elfFpExitAArch64Test` must be the only app in its image.
