/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

/*
 * v0-v31 to and from memory: 512 bytes, v0 first, which is the order of fp_block_t's registers, and FPCR and FPSR.
 * The kernel is built -mgeneral-regs-only, so these are the only code in it that names a vector register or FPCR/FPSR
 * (aarch64_fpu_* is the prefix that scripts/check-kernel-soft-float.sh allows, which is why they are not inline asm
 * that could be inlined into other functions). The FP/SIMD access must already be enabled (tgt_fpu_enable).
 */
.text
.balign 4

.global aarch64_fpu_store_registers
.type aarch64_fpu_store_registers, %function
aarch64_fpu_store_registers:
	stp q0, q1, [x0, #0]
	stp q2, q3, [x0, #32]
	stp q4, q5, [x0, #64]
	stp q6, q7, [x0, #96]
	stp q8, q9, [x0, #128]
	stp q10, q11, [x0, #160]
	stp q12, q13, [x0, #192]
	stp q14, q15, [x0, #224]
	stp q16, q17, [x0, #256]
	stp q18, q19, [x0, #288]
	stp q20, q21, [x0, #320]
	stp q22, q23, [x0, #352]
	stp q24, q25, [x0, #384]
	stp q26, q27, [x0, #416]
	stp q28, q29, [x0, #448]
	stp q30, q31, [x0, #480]
	ret
.size aarch64_fpu_store_registers, .-aarch64_fpu_store_registers

.global aarch64_fpu_get_fpcr
.type aarch64_fpu_get_fpcr, %function
aarch64_fpu_get_fpcr:
	mrs x0, fpcr
	ret
.size aarch64_fpu_get_fpcr, .-aarch64_fpu_get_fpcr

.global aarch64_fpu_get_fpsr
.type aarch64_fpu_get_fpsr, %function
aarch64_fpu_get_fpsr:
	mrs x0, fpsr
	ret
.size aarch64_fpu_get_fpsr, .-aarch64_fpu_get_fpsr

.global aarch64_fpu_set_fpcr
.type aarch64_fpu_set_fpcr, %function
aarch64_fpu_set_fpcr:
	msr fpcr, x0
	ret
.size aarch64_fpu_set_fpcr, .-aarch64_fpu_set_fpcr

.global aarch64_fpu_set_fpsr
.type aarch64_fpu_set_fpsr, %function
aarch64_fpu_set_fpsr:
	msr fpsr, x0
	ret
.size aarch64_fpu_set_fpsr, .-aarch64_fpu_set_fpsr

.global aarch64_fpu_load_registers
.type aarch64_fpu_load_registers, %function
aarch64_fpu_load_registers:
	ldp q0, q1, [x0, #0]
	ldp q2, q3, [x0, #32]
	ldp q4, q5, [x0, #64]
	ldp q6, q7, [x0, #96]
	ldp q8, q9, [x0, #128]
	ldp q10, q11, [x0, #160]
	ldp q12, q13, [x0, #192]
	ldp q14, q15, [x0, #224]
	ldp q16, q17, [x0, #256]
	ldp q18, q19, [x0, #288]
	ldp q20, q21, [x0, #320]
	ldp q22, q23, [x0, #352]
	ldp q24, q25, [x0, #384]
	ldp q26, q27, [x0, #416]
	ldp q28, q29, [x0, #448]
	ldp q30, q31, [x0, #480]
	ret
.size aarch64_fpu_load_registers, .-aarch64_fpu_load_registers
