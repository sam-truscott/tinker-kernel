# 32-bit ARM (Pi 1 and Pi 2)

Moved out of `CLAUDE.md`; read it when working on `archArm`, the Pi 1/Pi 2 BSPs or the 32-bit userland.

## Targets

- Pi 1: ARMv6 (ARM1176), `armRaspPi`, platform `tinkerArm6`. Boot asm `bspRaspberryPi/.../boot.S`, BSP `bsp_pi.c`.
- Pi 2: ARMv7-a, soft-float, `armRaspPi2`, platform `tinkerArm7`, in development. Boot asm `boot2.S`, BSP `bsp_pi2.c`. Multicore isn't supported, which is why it works on the Pi 1 but not fully on the Pi 2.
- Both use the shared `linker.ld` and `driverSocBcm2835/` (timer, serial and interrupt controller; the Pi 3 shares it too).
- `archArm/` is the 32-bit ARM support; `archAArch64/` shares nothing with it.

## Build

```bash
./gradlew armRaspPi2DebugExecutable armRaspPi2ReleaseExecutable   # Pi 2 kernel
./gradlew armRaspPiDebugExecutable                                # Pi 1 kernel
./gradlew elfLoaderTestTinkerArm6DebugExecutable                  # userland hello world (no libc)
./gradlew elfNewlibTestDebugExecutable                            # userland hello world (newlib)
```

Built by clang for `arm-none-eabi` (the toolchain image, `docs/llvm.md`). After a change to the Tinker API (`api`, `base`, `archArm`, `libtinker`), rerun `installTinkerArm`, which installs the runtime into the `armv6_soft` and `armv7a_hard_neon` variants. CI and `scripts/local-verify.sh` build the 32-bit apps in debug only.

## Gotchas

- The exception stubs are in `archArm/.../asm/arm_vec_stubs.S` (they save the context and call `arm_vec_dispatch`); the handlers stay in `arm_vec.c`.
- The Pi 1 (ARMv6) builds are `-mno-unaligned-access`; gcc's were not, so a misaligned access that used to work is now split into byte accesses by the compiler, or faults if it is hidden from it.
- `mem_t` is `uint32_t` here (64-bit on AArch64), so it's still the type for addresses, sizes and syscall parameters.
- Device memory is shared device memory (TEX 0, C 0, B 1) in `archArm/.../mmu/arm_mmu_memory.h`. QEMU ignores memory types, and the 32-bit caches are still off at startup.
- The Pi 1 has no PXN and QEMU's ARM1176 ignores XN, so execute-never is untested there.
- `bsp_pi.c` and `bsp_pi2.c` switch threads in their tick callback (`bsp_scheduler_timeout`, via `int_context_switch_interrupt`) while the interrupt manager also runs the scheduler after every interrupt, so a tick can switch twice (unchecked on these ports; the AArch64 callback is empty for this reason).
- Every exception mode shares one stack (`__ivtse` in `boot.S`/`boot2.S`). FIQ is masked at boot and the BSPs assert it stays so; the kernel isn't re-entrant from FIQ.
- Floating point: lazy switching with `arm_fpu_*`; see `floating-point.md`. The Pi 2 newlib example is the only hard-float user; the `elfFp*Test` apps stay `softfp`.
- The open items are the `Arch:`, `BSP:` and `Driver:` entries under README "Issues / TODO".
