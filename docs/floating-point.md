# Floating point

Moved out of `CLAUDE.md`; read it when touching FP/SIMD switching, `fp_block.c`, `arm_fpu_*`/`aarch64_fpu_*` or the `elfFp*` apps.

- User threads switch the FPU lazily. `FPEXC.EN` is clear unless the thread owns the FPU, so its first FP/SIMD use traps, the previous owner is saved, the registers are zeroed, the thread's state is loaded and `fp_owner` is set (`kernel/src/kernel/c/process/fp_block.c`). A thread's first use always reads zero, and the zeroing happens on every ownership change.
- `thread_exit` calls `fp_owner_release` (`kernel/src/kernel/c/process/thread.c`), so an owner that exits is never saved into freed memory.
- The kernel must never use FP/SIMD. On AArch64 the trap doesn't guard it: `CPACR_EL1.FPEN` covers EL0 and EL1 together, so kernel FP use while an owner is in a syscall would not trap. `scripts/check-kernel-soft-float.sh` is the guard (it also checks the AArch64 kernels, where FP register code must be in `aarch64_fpu_*`).
- On the 32-bit ports, `arm_fpu_*` reads `FPEXC` (with `FPINST`/`FPINST2`) before any register store and sets `EN` only around each store or load. Keep that order: a pending VFP exception left by one thread would otherwise panic a kernel `stc`/`ldc`.
- The boot checks don't prove exit-while-owner. The deterministic gate is the host test `test_thread_exit_while_owner` (`kernel/src/kernelTests/c/process/test_proc_list.c`). `elfFpExitAArch64Test` has to boot alone for the boot check to mean anything.
- `elfFpProcessLateTest` waits a fixed 6 s (`START_DELAY_SECONDS`) before it starts, so it usually runs after the early process has ended. It doesn't assert that the early process ended; the log's first-use and end times show it.

AArch64 specifics for the FP apps (`-march=armv8-a+fp+simd`, no clobber lists, `scripts/check-app-float.sh` accepting only `hard`) are in `aarch64.md`, "AArch64 userland".
