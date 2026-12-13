/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

/* the size of the context frame (tgt_context_internal_t), and where its sp and pc are (pstate follows pc): aarch64_context.h checks these */
.equ CONTEXT_SIZE, 272
.equ CONTEXT_SP, 248
.equ CONTEXT_PC, 256

/*
 * The 16 vectors are 128 bytes each, so each one only makes room for the frame, saves x0 and x1, and passes its
 * number (x1) to the common code. Everything is relative to the page, apart from the address of the C handler,
 * which the literal pool at the end of the page holds: the page can be mapped anywhere, as the kernel is too far
 * from the high vector address for a branch.
 */
.macro vector number
	.balign 0x80
	sub sp, sp, #CONTEXT_SIZE
	stp x0, x1, [sp]
	mov x1, #\number
	b aarch64_vector_common
.endm

/* its own page, so it can be mapped on its own */
.section .vector_page, "ax"
.balign 0x1000

.global aarch64_vector_page
aarch64_vector_page:
.irp number, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15
	vector \number
.endr

/* x0 and x1 are saved, x1 is the vector number. The exception masked everything (DAIF) and the handler leaves it masked. */
.balign 0x80
aarch64_vector_common:
	stp x2, x3, [sp, #16]
	stp x4, x5, [sp, #32]
	stp x6, x7, [sp, #48]
	stp x8, x9, [sp, #64]
	stp x10, x11, [sp, #80]
	stp x12, x13, [sp, #96]
	stp x14, x15, [sp, #112]
	stp x16, x17, [sp, #128]
	stp x18, x19, [sp, #144]
	stp x20, x21, [sp, #160]
	stp x22, x23, [sp, #176]
	stp x24, x25, [sp, #192]
	stp x26, x27, [sp, #208]
	stp x28, x29, [sp, #224]
	str x30, [sp, #240]
	mrs x2, sp_el0
	mrs x3, elr_el1
	mrs x4, spsr_el1
	str x2, [sp, #CONTEXT_SP]
	stp x3, x4, [sp, #CONTEXT_PC]

	mov x0, sp
	ldr x2, =aarch64_vec_dispatch
	blr x2

	ldr x2, [sp, #CONTEXT_SP]
	msr sp_el0, x2
	ldp x3, x4, [sp, #CONTEXT_PC]
	msr elr_el1, x3
	msr spsr_el1, x4
	ldp x0, x1, [sp]
	ldp x2, x3, [sp, #16]
	ldp x4, x5, [sp, #32]
	ldp x6, x7, [sp, #48]
	ldp x8, x9, [sp, #64]
	ldp x10, x11, [sp, #80]
	ldp x12, x13, [sp, #96]
	ldp x14, x15, [sp, #112]
	ldp x16, x17, [sp, #128]
	ldp x18, x19, [sp, #144]
	ldp x20, x21, [sp, #160]
	ldp x22, x23, [sp, #176]
	ldp x24, x25, [sp, #192]
	ldp x26, x27, [sp, #208]
	ldp x28, x29, [sp, #224]
	ldr x30, [sp, #240]
	add sp, sp, #CONTEXT_SIZE
	eret

.ltorg
