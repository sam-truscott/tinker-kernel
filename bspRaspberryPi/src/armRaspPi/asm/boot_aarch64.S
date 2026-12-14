/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

/* SCTLR_EL1 with every field the kernel cares about clear (MMU, caches, alignment checks) and the reserved bits set */
.equ SCTLR_EL1_MMU_OFF, 0x30D00800
/* HCR_EL2.RW: EL1 runs AArch64 */
.equ HCR_EL2_RW, (1 << 31)
/* CPTR_EL2: nothing at EL1 traps to EL2 (only the reserved bits that are 1 are set) */
.equ CPTR_EL2_NO_TRAPS, 0x33FF
/* CNTHCTL_EL2: EL1 may use the physical counter (EL1PCTEN) and timer (EL1PCEN) */
.equ CNTHCTL_EL2_EL1_TIMERS, 0x3
/* SPSR for EL1h and EL2h with debug, SError, IRQ and FIQ masked */
.equ SPSR_EL1H_MASKED, 0x3C5
.equ SPSR_EL2H_MASKED, 0x3C9
/* SCR_EL3: the level below is non-secure (NS) and AArch64 (RW), plus the reserved bits that are 1 */
.equ SCR_EL3_NS_AARCH64, 0x431

/*
 * Optional: a board that needs CPUECTLR_EL1 bits set (SMPEN, bit 6, on the Cortex-A53 and A72, which the Pi 4's firmware
 * sets already) gives them to the assembler as the symbol BSP_CPUECTLR_EL1_SET (-Wa,--defsym,BSP_CPUECTLR_EL1_SET=<bits>
 * in the board's assembler.args in bspRaspberryPi/build.gradle; this file is not run through the preprocessor). The README ("Arch: the AArch64 data
 * cache") has the catch: CPUECTLR_EL1 is only writable below EL3 if the level above enabled it.
 */

.section .entry, "ax"

.global kernel_start
kernel_start:
	msr daifset, #0xF

	/* only core zero boots, the others stay parked */
	mrs x0, mpidr_el1
	and x0, x0, #0xFFFFFF
	cbnz x0, halt

.ifdef BSP_CPUECTLR_EL1_SET
	/* at the level the kernel starts at and before any cache maintenance, which needs SMPEN set; CPUECTLR_EL1 is S3_1_C15_C2_1 */
	ldr x1, =BSP_CPUECTLR_EL1_SET
	mrs x0, S3_1_C15_C2_1
	orr x0, x0, x1
	msr S3_1_C15_C2_1, x0
	isb
.endif

	/* the Pi firmware starts the kernel at EL2, QEMU's raspi3b at EL3 */
	mrs x0, CurrentEL
	cmp x0, #(3 << 2)
	b.eq drop_to_el2
	cmp x0, #(2 << 2)
	b.eq drop_to_el1
	cmp x0, #(1 << 2)
	b.ne halt

el1_entry:
	ldr x0, =SCTLR_EL1_MMU_OFF
	msr sctlr_el1, x0
	isb

	/* the firmware leaves the caches in an unknown state: clean them before the first store, so no dirty line lands on top of it */
	bl aarch64_cache_clean_invalidate_all

	ldr x0, =__bootse
	mov sp, x0

	/* clear out bss, a pair of words at a time */
	ldr x0, =_bss_start
	ldr x1, =_bss_end
bss_loop:
	cmp x0, x1
	b.hs bss_done
	stp xzr, xzr, [x0], #16
	b bss_loop
bss_done:

	bl kernel_boot

halt:
	wfi
	b halt

drop_to_el1:
	mov x0, #HCR_EL2_RW
	msr hcr_el2, x0
	mov x0, #CPTR_EL2_NO_TRAPS
	msr cptr_el2, x0
	/* the generic timers (the Pi 4's tick) are EL1's, and the virtual counter has no offset from the physical one */
	mov x0, #CNTHCTL_EL2_EL1_TIMERS
	msr cnthctl_el2, x0
	msr cntvoff_el2, xzr
	mov x0, #SPSR_EL1H_MASKED
	msr spsr_el2, x0
	adr x0, el1_entry
	msr elr_el2, x0
	eret

drop_to_el2:
	mov x0, #SCR_EL3_NS_AARCH64
	msr scr_el3, x0
	/* nothing traps to EL3, FP/SIMD included */
	msr cptr_el3, xzr
	mov x0, #SPSR_EL2H_MASKED
	msr spsr_el3, x0
	adr x0, drop_to_el1
	msr elr_el3, x0
	eret
