# AArch64 port plan

Status: stages 1 and 2 are merged: `archAArch64` is a skeleton whose `tgt_*` functions are stubs that panic, and the shared code is 64-bit clean with `mem_t` syscall parameters. Stage 3 is merged: `armRaspPi3` and `armRaspPi4` boot to EL1 on QEMU, print a banner and stop at `tgt_initialise`, the first stub. Stage 4 is merged: the exception vectors are installed, and a deliberate SVC, undefined instruction and data abort are each caught and reported on QEMU. Stage 5 is done on `feature/aarch64-stage5`: the MMU is on (caches off), the kernel runs from mapped memory and the vectors are at the kernel-only high page. AArch64 system calls still trap until stage 6.

## Where things stand (reviewed 2026-12-13)

`archAArch64/` is a copy of `archArm/` taken on 2026-12-02 (last touched 2026-12-04 for the platform rename). Since then `archArm` has had 8+ commits and the copy has none of them:

- Memory permissions work: exception vectors moved to a kernel-only page at `0xFFFF0000`, nothing mapped below the kernel, XN/PXN on user and data pages, and `tgt_get_vector_page`.
- Device memory attributes (`headers/mmu/arm_mmu_memory.h`), the BCM2835 timer/intc hardening and their host tests.
- Floating point / SIMD: `arm_fpu.c`, `arm_context.h` (`arm_thread_context_t` = frame + `fp_block_t`), the `tgt_fpu_*` and `tgt_get_fp_block` interface, lazy switching and the soft-float kernel check.
- FIQ is kept masked while the kernel runs.
- Allocation failures in `arm_map_memory` and friends unwind cleanly.

The kernel-facing contract (`base/.../tgt.h`) therefore has more functions than the AArch64 copy implements. `arm_syscall.c` and `arm.h` are the only files still byte-identical to `archArm`, and the rest of the copy is stale or 32-bit-only code that was never compiled.

Decision: do not patch the copy. Delete the sources in `archAArch64` and rebuild each file from the current `archArm` equivalent, rewriting it for AArch64 under `aarch64_*` names (see decision 8). Sharing code between the two arch libraries is a later question, not part of this port.

### Corrections to the earlier plan

- Build wiring is mostly done already: the platform is `tinkerArmAArch64` with `architecture "aarch64"`, its include paths point at `archAArch64` and `headers/arm8`, and there is no `-D__arm__` or `-marm` on that target (CLAUDE.md still says there is, fix it in stage 1). Still missing: the `assembler` plugin and an asm source set in `archAArch64/build.gradle`, `-mgeneral-regs-only` (and `-mstrict-align` until the MMU is on), the `gcc/build.gradle` AArch64 steps (still reference `archArm`), and `bsp_pi4.c` (all done in stages 1 and 3).
- `mem_t` is already 64-bit in `hostTestDriver` (host tests run the kernel with `uint64_t` `mem_t`), so the core is not wholly 32-bit. The audit is for the remaining `(uint32_t)` and `(mem_t)` casts (about 70 and 45 in `kernel/src`, rough count), `%x` formats and the 32-bit syscall parameter passing.
- "Reuse `driverSocBcm2835` with a different base" is too simple for the Pi 4: the BCM2711 base is `0xFE000000`, and interrupts normally go through a GIC-400 rather than the BCM2835 interrupt controller (verify against the datasheet before relying on it). The Pi 3 (BCM2837) keeps the Pi 2 peripherals at `0x3F000000`, so QEMU `raspi3b` is a cheaper first boot target (see decisions).
- The old plan's vector and context findings stand, but the vector design must now match the high, kernel-only vector page and the `arm_thread_context_t` layout (frame plus FP block).

## Decisions

Agreed 2026-12-13 unless marked open.

1. First boot target: QEMU `raspi3b` (AArch64, Pi 2 peripherals) before the Pi 4 proper, because it can be tested in place. Check `raspi4b` in QEMU 10.0 too, since its peripheral coverage is thinner.
2. Exception levels: kernel at EL1, every process at EL0 with its own `TTBR0` and a kernel-only `TTBR1`; the boot stub drops from EL2 to EL1. On 32-bit ARM the kernel process runs at user level with privilege decided by the kernel, so keep that model rather than running kernel threads at EL1.
3. Word size: `mem_t` is set per arch, so it is `uint64_t` for AArch64 and unchanged for the 32-bit ports. Code that casts to or uses `uint32_t`/`int32_t` for addresses or sizes is fixed (to `mem_t` or `size_t`), not worked around.
4. MMU geometry: 4 KB granule, 39-bit VA (3 levels), 2 MB blocks plus 4 KB pages, `MAIR_EL1` with one device and one normal attribute.
5. Syscall ABI: `svc #0`, number in `x8`, arguments `x0`-`x5`, result in `x0` (libtinker, `api` and the kernel agree on it). `SYSCALL_TEST` and `TINKER_API_CALL_7` have seven parameters, so this needs `x0`-`x6` or fewer parameters; decide in stage 6.
6. FP/SIMD: same policy as 32-bit. Kernel built `-mgeneral-regs-only`; user FP/SIMD trapped through `CPACR_EL1.FPEN` and switched lazily with `fp_owner`.
7. Timer: keep the BCM2835 system timer for now. The driver and its host tests already exist and are shared with Pi 1/2, it is memory mapped (no new system register code), and it is emulated by QEMU `raspi3b`. The ARM generic timer (`CNTP_*_EL0`) is per core and its interrupts route through the Pi 3's ARM local peripherals, so it adds a second interrupt path for no gain until multicore. Revisit the generic timer with multicore or if the Pi 4 needs it.
8. Naming: the AArch64 implementation uses `aarch64_*` for files, functions, types and macros, and `AARCH64_*` for include guards and defines (for example `aarch64_mmu.c`, `aarch64_vec.h`, `aarch64_thread_context_t`). The kernel-facing `tgt_*` interface is unchanged. The BSP includes the `aarch64_*` headers directly.

## Stages

Each stage is one small PR and builds on master; the 32-bit targets and host tests must stay green in every stage.

### Stage 0 - Agree the decisions
- Settle the list above and record the answers in this file.
- Done: all eight decisions are agreed. No code.

### Stage 1 - Reset `archAArch64` and finish the build wiring
- Delete the stale sources, then create the `aarch64_*` files from the current `archArm` ones as a skeleton that is allowed to be incomplete (renamed files, types, macros and guards); stub the `tgt_*` contract so the library links.
- Finish the wiring: `assembler` plugin and asm source set (asm files renamed to `.S` for the preprocessor), kernel compile flags (`-mgeneral-regs-only`, `-mstrict-align`), `gcc/build.gradle` AArch64 steps pointing at `archAArch64`, `bspRaspberryPi` `armRaspPi4`/`armRaspPi3` component declared.
- Fix the CLAUDE.md and README statements about the wiring that are out of date.
- As shipped: `gcc/build.gradle` already had no `archArm` references for AArch64 (nothing to change), and there are no asm files yet (the skeleton needs none), so the `assembler` plugin is applied but no `.S` exists until stage 3.
- Done when `archAArch64` and the kernel compile for `tinkerArmAArch64` warning-free in debug and release, Pi 1, Pi 2 and host builds are unchanged, and nothing runs yet.
- Known and accepted (fixed in stage 2): the syscall parameters (`TINKER_API_CALL_7`, `tgt_get_syscall_param`) were still `uint32_t`, so the `(mem_t)` pointer casts that stage 1 added to `api` and `kernel` compiled on AArch64 but truncated pointers to 32 bits. The AArch64 `TINKER_API_CALL_7` still traps, so AArch64 system calls do not work until stage 6.
- Also deferred: the BCM2835 serial driver isn't built for AArch64 until it is 64-bit clean (stage 3); `armRaspPi3` links with `-Wl,--undefined=kernel_boot` until there is a boot stub (stage 3); `scripts/check-kernel-soft-float.sh` is extended for AArch64 in stage 7.

### Stage 2 - 64-bit core audit
- Make the syscall parameters (`TINKER_API_CALL_7`, `tgt_get_syscall_param`, `tgt_set_syscall_return`) 64-bit first: stage 1 left them `uint32_t`, so pointers truncate on AArch64 until then. Make `mem_t`, `tgt_mem.h` and the context types 64-bit for AArch64; walk `kernel`, `api`, `base`, loader and `libelf` use for 32-bit assumptions and fix them (`uint32_t`/`int32_t` used for addresses, sizes or syscall parameters, pointer casts, `%x`, ELF class handling for AArch64 executables). Each fix must leave the Pi 1/Pi 2 behaviour unchanged.
- Use the host test driver (already 64-bit) to cover each fix; add tests for the ones it doesn't.
- Done when the kernel and libelf build for AArch64 with no 32-bit pointer truncation, the loader accepts a 64-bit ELF, and host plus Pi 1/Pi 2 results are unchanged.
- As shipped (`feature/aarch64-stage2`):
  - Syscall parameters (`TINKER_API_CALL_7`, `tgt_get_syscall_param`, `tgt_set_syscall_return`) are `mem_t`; the syscall return stays a `uint32_t` `return_t`. `tinker_mempart_t.real/.virt/.size`, `tinker_map_mempry`'s size and `tinker_load_elf`'s length are `mem_t`. Quantities that are counts or object sizes (pipe messages, shared memory, stacks, flags) stay 32-bit in the API.
  - `memcpy`/`memset` sizes, `mem_pages` counts (`count * MMU_PAGE_SIZE` overflowed 32 bits for a region of 4GB or more) and `thread_get_virt_stack_base` are `mem_t`. The app table words are fixed 32-bit (`utilBuilder` writes 4 byte words; the kernel read them as `mem_t`).
  - `print_out` has `%p`/`%P` (a `mem_t`, as wide as `%x` on the 32-bit ports) and every address or size printed with `%x`/`%d` uses it, so Pi 1/2 debug lines that printed a size in decimal print it in hex. `-Wformat` with the `printf` attribute on `debug_print`, `printp_out` and `error_print` found them (not enabled in the build).
  - libelf needed no change: it already selects the ELF class from `__LP64__`, so an AArch64 build accepts ELF64 and refuses ELF32. The loader's 32-bit sentinel is named and a host test loads a hand-built ELF64 and checks the rejections.
  - Host tests: syscall pointers must match in full, ELF64 load and rejection, `util_i_to_h` with a 64-bit value.
  - Left for later stages: the 32-bit virtual address layout (`KERNEL_ADDRESS_SPACE`, `USER_ADDRESS_SPACE`, `MAX_VIRTUAL_ADDRESS` in `config.h`, stage 5), and the AArch64 syscall ABI: `TINKER_API_CALL_7` takes the number and 7 parameters, so decision 5 (`x0`-`x5`) needs `x0`-`x6` unless a parameter is dropped (stage 6).

### Stage 3 - Boot stub, linker script and a console
- Boot asm (park secondary cores, EL2 to EL1 drop, stacks, zero `.bss`), a linker script for 64-bit, `bsp_pi3.c`/`bsp_pi4.c` with the early UART, and `kernel.img` packaging.
- Interrupts masked, MMU and caches off, `-mstrict-align` on.
- Done when the kernel prints a banner on QEMU `raspi3b` and stops at the first missing `tgt_*` function.
- As shipped (`feature/aarch64-stage3`):
  - The boot sequence is in the README. The boot code also drops from EL3, because QEMU `raspi3b` and `raspi4b` start there (the plan only had EL2), and the boot stack is 8KB.
  - `bsp_pi3.c` and `bsp_pi4.c` only give the PL011 base; `bsp_aarch64.c` (not in the plan) holds the rest so the two boards don't duplicate the stubs. The banner is `Tinker <version>: <board>, EL<n>`, then `tgt_initialise` panics. The BCM2835 UART driver is 64-bit clean and built for AArch64, `armRaspPi4` builds, and the `--undefined=kernel_boot` link workaround is gone.
  - `bsp_get_usable_memory_start` and `bsp_get_kernel_image_start` are real (linker symbols); `bsp_get_usable_memory_end`, `bsp_setup`, `bsp_enable_schedule_timer` and `ivt_initialise` stay stubs for the stages that need them.
  - Packaging: utilBuilder needed no change (`aarch64-elf` as the architecture, `kernel8.img` as the name; QEMU loads it with `-kernel`, not `-bios`). It has no applications until stage 9.
  - Checked on QEMU `raspi3b` and `raspi4b`, debug and release, from the ELF and from the packaged image. Not checked: real hardware, starting at EL2 or EL1 directly (QEMU only starts at EL3), and a QEMU boot check in CI (the kernel panics by design, which `scripts/qemu-boot-test.sh` treats as a failure; add it once there is a pass line, stage 4 or later).

### Stage 4 - Exceptions and vectors
- 16-entry vector table (sync, IRQ, FIQ, SError for each of current EL SP0/SPx, lower EL A64/A32), `VBAR_EL1`, exception class decode from `ESR_EL1` (SVC, instruction and data abort, FP trap), `FAR_EL1`.
- Context frame: `x0`-`x30`, `SP_EL0`, `ELR_EL1`, `SPSR_EL1`, wrapped in an `aarch64_thread_context_t` (the equivalent of `arm_thread_context_t`) that carries the `fp_block_t`; context pointer passed in `x0` from the asm stub.
- FIQ masked and asserted, SError handling decided, and unhandled kernel exceptions panic rather than being treated as user faults.
- Done when a deliberate SVC, undefined instruction and data abort are each caught and reported on QEMU.
- As shipped (`feature/aarch64-stage4`):
  - The vector table is `aarch64_vectors.S` in a `.vector_page` section of its own (`linker64.ld`), 2KB aligned in a 4KB page. Each 128 byte entry makes room for the frame, saves `x0` and `x1` and branches to common code in the same page; the only absolute reference is a literal (the C dispatcher's address) in the page, so stage 5 can map the page anywhere. `VBAR_EL1` holds the page's physical address until then (stage 5 rewrites it); the page is code only, so nothing about its layout needs the MMU.
  - The frame is `tgt_context_internal_t` (`x0`-`x30`, `SP_EL0`, `ELR_EL1`, `SPSR_EL1`, 272 bytes, checked by `_Static_assert`), the first member of `aarch64_thread_context_t` beside the `fp_block_t`. The handler gets the frame and the vector number (`aarch64_vec_dispatch` takes them in `x0` and `x1`, and calls the one handler `aarch64_vec_install` was given); a handler can change `pc` and the stub restores the frame and does `eret`.
  - `aarch64_esr.h` decodes `ESR_EL1` (the class and is-abort; the ISS decode is for the stages that need it) and `aarch64_vec.h` the vector number (source and type); both are pure, with host tests (`test_aarch64_exceptions.c`). The class names are in `aarch64_esr.c`. `aarch64_get_esr`/`_far`/`_daif` and `aarch64_set_vector_base` are in `aarch64.c`.
  - Policy (in `bsp_aarch64.c`): every exception is reported on the console in one line and then panics, whatever its source: kernel faults are bugs, and there are no user processes (stage 6), IRQ sources (stage 8) or wanted FIQs. FIQ is masked by the exception entry and the handler asserts it. SError is fatal and `PSTATE.A` stays masked, so it is never taken while the kernel runs. `ivt_initialise` is called from `bsp_aarch64_initialise` before `tgt_initialise`, so a fault in early C code is reported (resolving the 'VBAR_EL1 is unset' known issue).
  - Test hook, agreed with the user: `bsp_aarch64.c` has an exception self-test behind `AARCH64_EXCEPTION_SELFTEST` that runs before `tgt_initialise`. It is on in debug builds and off in release ones, which can have it with `-PexceptionSelfTest` (a Gradle property read in `build.gradle`; AArch64 only, so the Pi 1, Pi 2 and host builds are unchanged). It raises an SVC, `udf #0` and an unaligned load (which faults because the MMU is off, so memory is device memory; ESR class 0x25, fault status 0x21) and the handler skips each. The boot doesn't halt after the pass line (as first proposed): it carries on into `tgt_initialise`'s panic as before, so a boot has one way to end, and the CI boot check (stage 10) can match the pass line.
  - Checked on QEMU `raspi3b` and `raspi4b`, debug and release (release with `-PexceptionSelfTest`). A throwaway build (not kept) also took an SVC from EL0 (the lower level AArch64 sync vector) and on SP0 (the current level SP0 vector), checked that an unexpected exception reports and panics, and that `x1`-`x28` and `x30` all come back from a handler. Not checked: the IRQ, FIQ and SError vectors, AArch32 sources, real hardware.
  - Left for later stages: stage 5 maps the page at `TGT_VECTOR_PAGE_ADDRESS` and rewrites `VBAR_EL1`, and has to change the self-test's data abort, as an unaligned load only faults while memory is device memory; stage 6 routes user exceptions (SVC, aborts, undefined instructions) to the kernel's `int_*` handlers instead of the panic (the handler must not ship with user mode as it is), decides how the syscall return value is written back into the frame, and forces `SPSR` to EL0t with DAIF clear and AArch64 when it builds or restores a user frame (the stub restores `SPSR` from the frame as it finds it); stages 6 and 8 should have the stub or `aarch64_vec_dispatch` capture `ESR_EL1` and `FAR_EL1` before any handler can run unmasked, as a nested fault overwrites them (the BSP reads them first thing, which is safe while everything is masked); stage 7 resizes `fp_block_t` (it is too small for `v0`-`v31`) and handles the FP trap (class 0x07, which is decoded and named only); stage 8 handles IRQs. `scripts/qemu-boot-test.sh` still only knows `qemu-system-arm` (stage 10).

### Stage 5 - MMU rewrite
- Long-descriptor tables with the existing `mem_section`/`tgt_map_memory` interface: attribute mapping modelled on `arm_mmu_memory.h` as `aarch64_mmu_memory.h` (device and normal), AP/UXN/PXN permissions matching the 32-bit permission model, `TTBR0` per process, `TTBR1` for the kernel and vector page, `TCR_EL1`, `MAIR_EL1`, TLB invalidation (`TLBI`, `DSB`, `ISB`).
- Table allocation from the kernel pools with the same unwind-on-failure behaviour as `arm_map_memory` (`aarch64_map_memory`); no 4 GB wraparound check equivalent needed, but check the range against the VA size.
- Pure helpers (attribute and descriptor building) get host tests like `test_arm_mmu_memory.c` (`test_aarch64_mmu_memory.c`).
- Done when the kernel runs from mapped memory with the MMU on, caches still off, vectors at the kernel-only high page and low memory unmapped, on QEMU.
- As shipped (`feature/aarch64-stage5`):
  - Geometry as decided: 4KB granule, 39 bit addresses (`T0SZ` = `T1SZ` = 25), 2MB blocks and 4KB pages, `MAIR_EL1` with Device-nGnRE (index 0, for devices and any unknown type) and write-back normal (index 1). `TCR_EL1.IPS` is 0 (32 bit physical addresses, which `aarch64_map_memory` enforces), and the table walks are non-cacheable while the caches are off. `tgt_pg_tbl_t` is a 512 entry table of any level; a process's page table is its level 1 table.
  - Deviation: `TTBR1` is not the kernel's. The kernel is linked and runs at its physical addresses and uses real addresses as pointers (`process_create` maps RAM identity, kernel-only, into every process's table, as on 32-bit), so it stays in `TTBR0`, and `TTBR1` has only a 2MB window at the top of the address space (`0xFFFFFFFFFFE00000`) for the vector page. Moving the kernel to the high half would need a linear map and every real address used as a pointer to change. The window's three tables are static and shared: mapping a section there is idempotent, never allocates, is all or nothing, and `tgt_unmap_memory` of it does nothing.
  - `aarch64_mmu_memory.h` is pure (attributes, AP/UXN/PXN, descriptors, indexes, range checks, the `MAIR`/`TCR` values) with host tests. The permission model is the 32-bit port's; PXN and UXN are per entry, so the PXN-per-megabyte bookkeeping isn't needed. `MMU_NO_ACCESS` and `MMU_NO_PRIVILEGE` clear the access flag, as AArch64 has no 'no access'. Every mapping is `nG` with no ASIDs and the TLBs are invalidated (`TLBI VMALLE1`) when `TTBR0` changes.
  - `aarch64_map_memory` differs from `arm_map_memory` in one way: it refuses to map over a different mapping (the 32-bit port overwrites a page), a block goes over an empty table left by unmapped pages (which is freed), and mapping the same thing again is fine (a failure then leaves the whole range, as the old entries can't be told from the new). Failure otherwise unwinds as on 32-bit, and `tgt_unmap_memory` unmaps whatever is in the range, so the cleanup after a refused map (`process_map_vmem`) unmaps the mapping in the way; `aarch64_unmap_memory` splits a block that is only partly in the section. `tgt_initialise_page_table`, `tgt_map_memory`, `tgt_unmap_memory` and `tgt_leave_page_table` are real; `aarch64_print_page_table` (not needed yet) and the thread's `TTBR0` switch (`tgt_prepare_context`) are stage 6.
  - The BSP maps RAM from `__kernel_start` to 32MB (the same as the 32-bit ports: `bsp_get_usable_memory_end` is 32MB - 1), the UART page and the vector page, in a boot table whose tables come from a 64KB pool in bss, then `aarch64_enable_mmu` and `aarch64_vec_use_high_vectors`. The banner gets a line, `MMU on, vectors at FFFFFFFFFFFF0000`.
  - The self-test's data abort is a load from address 0 and must be a translation fault (`aarch64_esr_is_translation_fault`, host-tested); the SVC and undefined instruction cases are unchanged and now run through the high vector page. `-mstrict-align` is unchanged (the decision is the user's), and `config.h`'s 32-bit layout is unchanged: only the comment on `MAX_VIRTUAL_ADDRESS` says what AArch64 does.
  - Checked on QEMU `raspi3b` and `raspi4b`, debug and release (release with and without `-PexceptionSelfTest`), and with `-d int`, which shows the exceptions taken at `0xFFFFFFFFFFFF0200`. A throwaway build (not kept) ran the mapping code through blocks, pages, splitting, a conflict, idempotent remapping, unaligned ranges, VA and PA limits, the window and an out of memory unwind (checked that nothing was left mapped) and walked the tables. Not checked: user mappings (nothing runs at EL0 until stage 6), the permission bits on hardware or in QEMU (host-tested as bits only), caches on, real hardware, break-before-make when splitting a block.
  - Left for later stages: stage 6 switches `TTBR0` for threads (`aarch64_set_translation_table_base`) and runs user code, which is the first test of AP/UXN/PXN; stage 8 maps the other peripherals (`kernel_device_map_memory`; the Pi 4's `0xFE000000` is in the range `process_allocate_vmem` hands out) and `kernel_initialise` hard-codes 32MB of RAM; the caches (walks to write-back, cache maintenance for the page tables) and RAM past 32MB or 4GB are later.

### Stage 6 - Threads, syscalls and user mode
- The remaining `tgt_*` functions: context init/prepare/load/save/destroy, `tgt_enter_usermode` (`eret` to EL0), syscall parameter and return handling, stack pointer/PC/frame pointer helpers, `tgt_wait_for_interrupt`, `tgt_get_vector_page`.
- Done when the kernel schedules its own threads and takes timer interrupts on QEMU with the unit tests that run at init passing.

### Stage 7 - FP/SIMD
- `CPACR_EL1.FPEN` trap and enable, lazy per-thread switching with `fp_owner`, `fp_block_t` for `v0`-`v31` plus `FPCR`/`FPSR`, zeroing on ownership change as on 32-bit.
- Extend `scripts/check-kernel-soft-float.sh` to AArch64 (no vector registers in the kernel).
- Done when an FP test app switches correctly between two threads on QEMU and the kernel check passes. Until this stage, FP use in user code aborts the process rather than being silently wrong.

### Stage 8 - Interrupt controller and timer
- Wire the BCM2835 timer, UART and interrupt controller (Pi 3 / QEMU first); for the Pi 4 decide GIC-400 versus the legacy controller and add a driver (new `driverSoc...` project or a `bcm2711` variant), plus the `0xFE000000` base.
- Peripherals mapped as device memory through stage 5; mapping failures are asserts.
- Done when scheduling with timer alarms works on QEMU `raspi3b`, and `raspi4b` boots if QEMU supports it.

### Stage 9 - Userland for AArch64
- `crt0`/libtinker for AArch64, get `installTinkerAArch64` to run (and add it to the Dockerfile's aarch64-elf stage), build `elfLoaderTest` and the newlib hello world for `tinkerArmAArch64`.
- Done when the userland hello world runs on QEMU from `kernel.img`.

### Stage 10 - CI, docs and real hardware
- `scripts/qemu-boot-test.sh` and `.github/workflows/build.yml`: add `qemu-system-aarch64` boot and exit tests (debug and release), and build the AArch64 kernel as a required check.
- README: AArch64 section and the tracked issues (device memory attributes, vectors at 0, `-mgeneral-regs-only`, `Pi 4` status); remove the "does not build" notes; update CLAUDE.md.
- Real Pi 3/4 tests are the user's; list what is untested (caches, EL2 drop on real firmware, GIC) rather than claiming it.

## Order and dependencies

- 1 and 2 are the gate for everything else; stage 0 comes first.
- 3 needs 1; 4 needs 3; 5 needs 4; 6 needs 5; 7 and 8 need 6; 9 needs 6 and 8; 10 trails each stage (add the CI boot check once the boot has a pass line: stage 3 stops at a deliberate panic).
- Stage 2 (audit) can run alongside stage 3 if kept to separate files.
- Release builds get checked in every stage; optimisation-sensitive failures have happened on the Pi before.

## Environment notes
- Work in WSL (Debian, `~/git/tinker-kernel`); toolchain `bin` dirs are on `PATH` via `~/.profile`; use `wsl -d Debian -- bash -lc './gradlew ...'`.
- QEMU in the Debian environment is 10.0.13 and `qemu-system-aarch64` is installed.
