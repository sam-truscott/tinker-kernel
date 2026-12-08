# Floating point in user space - plan

Branch: `fp-userspace` (worktree `~/git/tinker-kernel-fp`, based on `origin/master`). One commit per stage, never push. Each stage is implemented on its own, in order, and must leave the tree green (see "Verification").

## Goal

User threads can use the FPU on the Pi 2 (Cortex-A7, VFPv4 + NEON) and the Pi 1 (ARM1176, VFPv2) without corrupting each other or leaking register contents between threads/processes. The kernel itself stays soft-float and never touches the FPU.

The newlib example (`elfNewlibTest`) is then built two ways: **Pi 1 = software floating point, Pi 2 = hardware floating point.**

## Design decisions (agreed, don't re-litigate)

1. **Kernel stays soft-float.** `tinkerArm6` / `tinkerArm7` keep `-mfloat-abi=soft`. Lazy switching is only correct while no kernel/ISR code touches VFP. Add a check for it (Stage 1).
2. **FP state is not in `tgt_context_t`.** That struct is overlaid on the exception stack frame by the push order in `archArm/.../arm_vec.c` (`EXCEPTION_START_COMMON`) and is `memcpy`'d on every switch. Adding fields would force every exception to push VFP registers. Instead, wrap it: a per-thread struct holding the `tgt_context_internal_t` as its **first member** plus an FP block, allocated from the process `mem_pool` in `tgt_initialise_context` and freed in `tgt_destroy_context`. The asm frame layout does not change.
3. **Lazy switching.** On a switch to a thread, clear `FPEXC.EN` and leave the registers alone. The first FP/NEON instruction from that thread takes the undefined-instruction trap; the handler does the ownership change. A single `fp_owner` (pointer to the owning FP block, or none) tracks whose values are live in the registers.
4. **Zero on every ownership change.** In the trap handler, when `fp_owner != current`: enable the FPU, save the old owner's registers if there is one, **zero every FP register and FPSCR**, load the current thread's saved state, set `fp_owner = current`. If `fp_owner == current`, just re-enable (no zeroing - they're its own values). A new thread's FP block starts zeroed with a default FPSCR.
5. **Save/zero/load every register the CPU has.** Pi 1 (VFPv2) has `d0-d15`. The Pi 2's Cortex-A7 has NEON, so `d0-d31`. Detect the count once at boot (`MVFR0.A_SIMD_registers`, `CPACR.D32DIS`; VFPv2 has no MVFR so treat as 16) and use that count in the save, zero and load loops. Also handle `FPSCR`, and `FPINST`/`FPINST2` when `FPEXC.EX` is set.
6. **Trap handling without decoding.** On an undefined-instruction exception from user mode with `FPEXC.EN` clear and an FPU present, do the ownership change and return to retry the instruction. A genuinely undefined instruction traps a second time with `EN` set and owner == current, and then falls through to the existing fault path. (If the implementer prefers decoding the instruction - VFP/NEON, ARM and Thumb - that is acceptable, but must cover Advanced SIMD encodings; document the choice.)
7. **Privileged undefined = panic.** An undefined instruction taken from a privileged mode (kernel executing a VFP instruction by mistake) must panic, not be treated like a user fault. (README "Smaller follow-ups" notes this isn't done for undefined today.)
8. **Thread exit clears the owner.** If the dying thread's FP block is `fp_owner`, clear it (no save). Otherwise the next trap would save into freed memory.
9. **Newlib example uses `softfp` for the Pi 2, not `hard`.** `libc.a`/`libgcc` in the toolchain are a single soft-float build (`newlib/build.gradle` has `--disable-multilib`). `-mfloat-abi=softfp -mfpu=neon-vfpv4` uses VFP/NEON instructions in the app's own code but passes arguments in integer registers, so it links against that libc. A real hard-float ABI needs a multilib newlib = rebuilding the toolchain and republishing the GHCR image; that is a follow-up, not part of this plan.
10. **QEMU can run all of this.** `raspi2b` (Cortex-A7) and `raspi1ap` (ARM1176) both implement VFP; NEON on the A7.

## Conventions to follow (from CLAUDE.md - the implementer must read it)

Strict warnings (`-Werror`, `-pedantic-errors`), build debug **and** release, asm only in `archArm` / bsp / driver packages (never `kernel/`), `const` aggressively, `void` for no-arg functions, no `goto`/VLAs/recursion/bitfields/unions/function-pointer tables, switches have defaults, guards first, no malloc (use `mem_pool`), no unbounded loops, `volatile` for hardware, types get a separate header + create/initialise functions and `_t` typedef suffix, sparse comments, `#pragma` needs a comment. Don't edit `libelf/` or `dlmalloc`. A new human sign-off item = stop and report instead of doing it.

## Stages

### Stage 1 - Enable the FPU at boot, detect the register count, guard the kernel

- Enable CP10/CP11 full access (`CPACR`, then barrier) on both Pi 1 and Pi 2 boot paths (`bspRaspberryPi/.../bsp_pi.c`, `bsp_pi2.c`, helper in `archArm`). Keep `FPEXC.EN` **clear** after boot (lazy model).
- Add `archArm` helpers: FPU present?, number of double registers (16/32). Needs assembler support for VFP system registers in a file built without `-mfpu`: use a dedicated asm file with a `.fpu` directive (add the `assembler` plugin/source set to `archArm/build.gradle` if needed), or generic coprocessor encodings (`mrc/mcr p10`). Name the VFP-touching functions with an `arm_fpu_` prefix.
- Log the result at boot (e.g. `FPU: vfp, 32 double registers`) via the existing debug/print path so it is visible in the QEMU serial log.
- Add `scripts/check-kernel-soft-float.sh`: disassemble the kernel ELFs and fail if any VFP/NEON instruction (`vmov`, `vldr`, `vstr`, `vadd`, `vmrs`, `vmsr`, `vpush`, `vpop`, `vldm`, `vstm`, `vld1`, ...) appears outside symbols named `arm_fpu_*`. Run it from `scripts/local-verify.sh` and `.github/workflows/build.yml`.
- Done when: both kernels boot in QEMU printing the FPU line, no FP instruction outside `arm_fpu_*`, local-verify passes.

### Stage 2 - Per-thread FP state: type and lifecycle

- New type (own header + c file, create/initialise per convention) for the FP block: `d0-d31` storage sized by a build-time constant, `FPSCR`, `FPEXC`, `FPINST`, `FPINST2`.
- Wrapper per thread: `tgt_context_internal_t` first member + FP block. `tgt_initialise_context` allocates it from the process pool and zeroes everything (FPSCR default: round to nearest, no trapping); `tgt_destroy_context` frees it. `tgt_load_context` / `tgt_save_context` (the `memcpy`s) must still only copy the frame-sized part.
- `fp_owner` bookkeeping and "clear owner if this FP block is owner" on destroy, with host unit tests where `tinkerLocal` can build them (ownership bookkeeping is plain C; the register save/restore is the asm part from Stage 1).
- No trap handler yet; `FPEXC.EN` stays clear so nothing uses it.
- Done when: a thread's context and FP block allocate and free cleanly (including allocation-failure unwind in `thread_create` / `process_create` paths), no behaviour change at runtime, local-verify passes.

### Stage 3 - Undefined-instruction trap: lazy switch with zeroing

- `arm_fpu_*` asm: save / zero / load the full register set and the control registers, using the Stage 1 register count.
- Handler called from the `VECTOR_UNDEFINED` case in both `bsp_pi.c` and `bsp_pi2.c` (or shared in `archArm`), following decisions 3-8: ownership change with zeroing, re-enable only if already owner, privileged-mode undefined panics, other undefined instructions fall through to the existing error path.
- The handler gets the exception-stack frame, not the thread's stored context; find the current thread's FP block through the scheduler/thread API.
- On each switch (`tgt_prepare_context`) clear `FPEXC.EN` unless the incoming thread is already `fp_owner`.
- Done when: a user thread executing a VFP instruction no longer faults (add a minimal temporary or permanent check in an app/kernel test), a genuinely undefined instruction still faults the process, local-verify passes on both machines.

### Stage 4 - Newlib example: Pi 1 software FP, Pi 2 hardware FP

- `elfNewlibTest`: keep the current component for Pi 1 (soft-float, `tinkerArm6`). Add a Pi 2 build of the same sources (new component or platform) with `-march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=softfp`; extend `elfNewlibTest/build.gradle` / `build.gradle` platform declarations as needed. Link against the existing newlib/libtinker.
- Extend `main.c` with an FP test: deterministic double and float arithmetic (series sum, Newton square root, int/double conversion, `printf("%f")`-style output compared via integers), run with `volatile` operands so the compiler can't fold it. Prints `fp test passed (software)` / `fp test passed (hardware)` (selected by a compile-time define from the build). The hardware build also proves it really ran on the FPU: e.g. divide by zero and read `FPSCR` with `vmrs` in a short inline-asm snippet, expecting the DZC flag.
- Verification that the binaries are what they claim: the Pi 1 ELF has no VFP instructions, the Pi 2 ELF does (objdump check in `scripts/local-verify.sh` and `build.yml`).
- Update `scripts/local-verify.sh` and `.github/workflows/build.yml` so the Pi 1 image packages the software app and the Pi 2 image the hardware app, and each boot expects its own `fp test passed (...)` line plus the existing newlib lines.
- Done when: all four QEMU boots pass with the right FP line each.

### Stage 5 - Preemption / leak test and docs

- New test app (Pi 2, `softfp` + NEON; also Pi 1 if QEMU's ARM1176 runs it cleanly): two threads (use whatever yield/sleep/timer mechanism the scheduler offers to force switches) that fill **every** FP register (`d0`-`d31`, count detected at runtime) and `FPSCR` with distinct patterns, switch, and then check their own patterns survived and - for a thread that has not yet written - that registers read as zero and never as the other thread's data. Prints `fp-test: passed` / `fp-test: FAILED ...`; wire into `local-verify.sh` and `build.yml` (with `FAILED` as a fail pattern).
- Cover thread exit while owner (owner thread exits, another thread then uses FP).
- Docs: README open-issue entry "Arch: No floating point / SIMD context support" is replaced by a short description of the design and its remaining gaps (AArch64 still needs `-mgeneral-regs-only` and FP/SIMD trap handling; hard-float ABI needs a multilib newlib; Pi 2 multicore); `CLAUDE.md` lines about floats in user code updated (kernel still none; user code allowed with the supported ABIs). Keep both brief.
- Done when: leak test passes in QEMU on both boot configs it runs on, local-verify passes, docs updated.

## Verification (every stage, before committing)

Run in WSL from the worktree (login shell so the cross-compilers are on `PATH`):

```bash
wsl -d Debian -- bash -lc 'cd ~/git/tinker-kernel-fp && scripts/local-verify.sh'
```

This is the local equivalent of `.github/workflows/build.yml`: builds Pi 1 and Pi 2 kernels (debug + release), builds and runs the host unit tests, builds the apps, packages `kernel.img` with `utilBuilder`, and boots every kernel/build type in QEMU (`raspi2b`, `raspi1ap`). A stage is only done when it prints `ALL PASSED`. If a stage adds apps, boot patterns or checks, update **both** `scripts/local-verify.sh` and `build.yml`.

Baseline (unmodified `origin/master`, before Stage 1) was run first to confirm the environment works.

## Out of scope

Hard-float ABI / multilib newlib and the toolchain image rebuild; AArch64 FP; Pi 2 multicore; FP in the kernel; floats in `api/`.

## Stage 1 notes

- The VFP system registers (FPSID, MVFR0, FPEXC) are reached with inline asm using the generic `mrc`/`mcr p10` encodings in `archArm/.../arm_fpu.c`, so no assembler source set or `.fpu` directive was needed. objdump still shows them as `vmrs`/`vmsr`, and `scripts/check-kernel-soft-float.sh` matches both those mnemonics and any `p10`/`p11` coprocessor access. All helpers are named `arm_fpu_*` (static ones may be inlined into `arm_fpu_initialise`, which is fine).
- `arm_fpu_initialise()` is called at the end of `bsp_initialise` (after the MMU is on), not right after `tgt_initialise`: `print_out`'s `%d` does unaligned accesses, which fault while the MMU is off (RAM is strongly ordered then), so printing the FPU line earlier crashed in a loop.
- FPU presence = the CPACR cp10/cp11 bits stick after writing them (and FPSID.SW is clear). Register count: FPSID subarchitecture < 2 (VFPv2, ARM1176) = 16; otherwise `MVFR0.A_SIMD_registers` (1 = 16, 2 = 32), 16 if `CPACR.D32DIS` is set. No FPU: CPACR is restored and `FPU: none` is printed. FPEXC is written to 0 at boot.
- QEMU reports `FPU: vfp, 32 double registers` on `raspi2b` and `FPU: vfp, 16 double registers` on `raspi1ap`; both are now expected boot lines in `local-verify.sh` and `build.yml`.
- `$?` and other `$` expansions in a `wsl -d Debian -- bash -lc '...'` string are expanded by the outer shell (always 0), so don't rely on exit codes inside that string; check for `ALL PASSED` in the output instead.

## Stage 2 notes

- The FP block (`fp_block_t`, `kernel/.../process/fp_block.{h,c}`) and the `fp_owner` bookkeeping are plain C in `kernel/`, not `archArm`, so the host unit tests (`tinkerLocal`, which doesn't build `archArm`) compile and run them, and the same tests also run on target at init. The block holds `registers[64]` (32-bit words: d0 = words 0 and 1, so it needs only word alignment), `fpscr`, `fpexc`, `fpinst`, `fpinst2`; `FP_BLOCK_DOUBLE_REGISTERS` (32) is the build-time size. `FPSCR` default is 0 (round to nearest, no trapping).
- `fp_owner` API (all in `process/fp_block.h`): `fp_owner_get()`, `fp_owner_set(block)`, `fp_owner_is(block)` (false for NULL), `fp_owner_release(block)` (clears the owner only if it is that block, never saves). `fp_block_create/initialise/destroy`; `fp_block_destroy` releases ownership then frees.
- Wrapper: `arm_thread_context_t { tgt_context_internal_t frame; fp_block_t fp; }` in `archArm/.../arm_context.h` (frame must be first, `_Static_assert`ed). `tgt_initialise_context` makes one `mem_alloc` for the wrapper (so the existing allocation-failure unwind in `thread_create`/`proc_create_thread` is unchanged) and `*context` points at the frame. `tgt_destroy_context` still just `mem_free`s that pointer. `tgt_load_context`/`tgt_save_context` still copy `sizeof(tgt_context_t)` only. `arm_vec.h` is untouched.
- Getting from a thread to its FP block: new `tgt_get_fp_block(tgt_context_t *)` (base `tgt.h`, implemented in `arm.c` and the host stub) and `thread_get_fp_block(thread_t *)` (kernel). Stage 3: `thread_get_fp_block(sch_get_current_thread(...))`.
- Adaptation: "clear the owner on destroy" is done in `thread_exit` (`fp_owner_release(tgt_get_fp_block(thread->context))` before `tgt_destroy_context`), not inside the arch `tgt_destroy_context`. `thread_exit` is the only caller of `tgt_destroy_context`, and doing it in the kernel means the host tests exercise the real code path rather than a stub.
- Host stub `tgt_initialise_context` allocates a `host_thread_context_t` (68 byte frame + `fp_block_t`) so allocation sizes and failure unwinds match the target.
- Tests: `test_fp_block` (`kernelTests/.../process/test_fp_block.c`: initialise, owner rules, create/destroy, exhausted pool) and `test_thread_fp_block` in `test_proc_list.c` (per-thread blocks, zero on reuse, exit as owner/non-owner, no leak). The existing `test_thread_alloc_failures` already makes the context allocation fail (now the bigger wrapper) and checks the unwind.

## Stage 3 notes

- Layers: `arm_fpu_*` (archArm/arm_fpu.c) does the register work (`enable`/`disable` toggle only `FPEXC.EN`; `save`, `load`, `zero`; `is_enabled`). Zero is a load of a static all-zero block. `tgt_fpu_*` in base `tgt.h` are one-line wrappers in arm.c (kernel code can't call `arm_fpu_*`, and the host driver stubs them). The policy is plain C in the kernel (`fp_owner_acquire` / `fp_owner_switch_to` in `process/fp_block.{h,c}`), so the host unit tests run the real policy against recording stubs (`test_fp_block_acquire`, host only: checks the call order `E`, `ESZL`, `EZL`, `D` etc. and that a released owner is never saved).
- Zeroing before the load is kept as decided even though the load rewrites every register the CPU has; it costs a few instructions on an ownership change.
- Trap flow: BSP `bsp_undefined` (both BSPs) -> privileged mode = `error_print` + `kernel_panic`; otherwise `int_fpu_trap_interrupt` (interrupt_manager.c) -> `tgt_fpu_is_access_trap` (user mode, FPU present, `FPEXC.EN` clear) -> `fp_owner_acquire(thread_get_fp_block(current thread))`, handler returns and the instruction is retried (the vector stub already rewinds the pc to the faulting instruction). A real undefined instruction traps again with `EN` set, is not an access trap, and goes to `int_fatal_program_error_interrupt` as before. No instruction decoding.
- `tgt_prepare_context` (every switch, and `SYSCALL_LOAD_THREAD`) calls `fp_owner_switch_to(thread_get_fp_block(thread))`: `EN` stays set only if the incoming thread's block is the owner. `thread_get_fp_block` now takes a `const thread_t *`.
- `FPEXC.EX`/`FP2V`: `FPINST`/`FPINST2` are saved and restored only when the bits are set (never on QEMU, where VFPv3+ cores have neither register); that path is untested on real hardware.
- Adaptation (build): the `tinkerArm6`/`tinkerArm7` toolchain targets appended `-mfloat-abi=soft` after every component's own flags, so a component could not ask for `softfp`. The compiler-argument closures now only add it if no `-mfloat-abi=` is present (root `build.gradle`); nothing existing sets one. Stage 4 can use the same trick (`cCompiler.args "-mfpu=...", "-mfloat-abi=softfp"` in the component) instead of adding platforms.
- Test apps (new project `elfFpTest`): `elfFpTest` (VFPv2 flags, `-mcpu=arm1176jzf-s -mfpu=vfp -mfloat-abi=softfp`, runs on both machines, uses d0-d15), `elfFpNeonTest` (same `main.c` with `-DFP_TEST_D32`, `tinkerArm7`, `-mfpu=neon-vfpv4`, Pi 2 only, d0-d31), `elfUndefinedTest` (executes `udf` and must be aborted; the lines `undef-test: executing`, `Undefined sp=`, `Fatal Fault: process: elfUndefinedTest` are expected). The FP test has two threads in one process: each checks its first-use registers and FPSCR read zero, fills every register and FPSCR with its own pattern, pauses (`tinker_sleep`) while the other thread does the same, re-checks, then runs compiler generated `-O2` arithmetic whose accumulators stay in d8-d14/s18-s19 across the pauses and compares exact results. Prints `fp-trap-test: passed d0-d15` / `d0-d31` or `fp-trap-test: FAILED, ...`. Both are packaged on every kernel; boot patterns and the `FAILED` fail pattern are in `local-verify.sh` and `build.yml`. Stage 5 can extend this app (thread exit while owner, more switch patterns) rather than starting again.
- Checked by hand and not kept: removing the save, or the zero/load, from `fp_owner_acquire` makes the FP test print `FAILED` lines on `raspi2b`; a deliberate `udf` at the end of `bsp_setup` (privileged mode) makes both kernels print `Undefined instruction in privileged mode ...` then `KERNEL PANIC`. The privileged panic has no permanent end-to-end test (it would panic the boot).

## Stage 4 notes

- Two components, one source: `elfNewlibTest` (unchanged, Pi 1, `tinkerArm6`, soft-float) and new `elfNewlibHwFpTest` (`tinkerArm7`, `-mfpu=neon-vfpv4 -mfloat-abi=softfp -DNEWLIB_FP_HARDWARE`, same `src/elfNewlibTest/c` via `srcDir`, same linker script and `-l:crt0.o -lc -ltinker -lgcc` link). Output: `elfNewlibTest/build/exe/elfNewlibHwFpTest/debug/elfNewlibHwFpTest`; Gradle task `elfNewlibHwFpTestDebugExecutable`. It links against the toolchain's single soft-float `libc.a`/`libgcc` as the plan expected. `libtinker` is untouched.
- `main.c` runs series sums, Newton square roots, int/unsigned/long long to double and truncation, infinity/NaN, comparisons and negatives, float vs double precision, `snprintf` `%f`/`%.3f`/`%g`, `strtod`/`atof`/`strtof` and `%.17g` round trips, then prints `fp test passed (software|hardware)` or `fp test FAILED: <what>`. The hardware build also runs an inline-asm `vmsr`/`vmrs` check that a divide by zero sets FPSCR.DZC (absent from the software build). Newlib's `printf("%f")` and `%g` do work (see the adaptation below).
- `scripts/check-app-float.sh soft|hard <elf> [function]...` disassembles an app: `soft` fails on any VFP/NEON instruction or cp10/11 access anywhere in the ELF (app, newlib and libgcc), `hard` requires them (and in each named function; `series_test` and `hardware_test` are used). Run from `local-verify.sh` and `build.yml` after the app build. Checked both ways: the Pi 1 ELF has none, the Pi 2 ELF has ~180.
- `local-verify.sh` / `build.yml`: `NEWLIB_APP` is now `NEWLIB_SOFT_APP` and `NEWLIB_HARD_APP`; `boot()` packages the soft app (second in the app list) and expects `fp test passed \(software\)` on the Pi 1, swaps in the hard app and expects `fp test passed \(hardware\)` on the Pi 2. `fp test FAILED` is a fail pattern (the Pi 2 already fails on any `FAILED`).
- Adaptation (kernel bug found): newlib's `printf("%f")` printed `0.000000` (and `%e` a denormal) on both machines, even the pure software Pi 1 build, while `strtod`/`ecvt`/`gcvt` were right. Cause: the kernel started user threads with `sp` = stack top - 12, which is 4 mod 8, but the AAPCS requires an 8 byte aligned `sp` at calls; newlib's `va_arg(ap, double)` rounds the argument address up to 8, so the callee and caller disagreed on where a double (and anything after it) was. Fix: `thread_setup_stack` (kernel/.../process/thread.c) now rounds the initial stack pointer down to a multiple of 8 (one line). This affects every thread's initial `sp` (never by more than 4 bytes), so Stage 5's threads get an aligned stack too.
- QEMU: the divide-by-zero FPSCR flag is modelled by `raspi2b`. Everything runs with `-O0` (apps are only built as debug), release app builds are not exercised.
