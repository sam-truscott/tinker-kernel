/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

/*
 * The exception stubs that arm_vec_install puts in the vector page. Each saves the context (tgt_context_t, arm_vec.h)
 * on its mode's stack, calls arm_vec_dispatch(vector, context), which can change it, and returns to what it then holds.
 * http://infocenter.arm.com/help/index.jsp?topic=/com.arm.doc.dui0203j/Cacdfeci.html
 */

/* arm_vec_t */
	.equ VECTOR_RESET, 0
	.equ VECTOR_UNDEFINED, 1
	.equ VECTOR_SYSTEM_CALL, 2
	.equ VECTOR_PRETECH_ABORT, 3
	.equ VECTOR_DATA_ABORT, 4
	.equ VECTOR_RESERVED, 5
	.equ VECTOR_IRQ, 6
	.equ VECTOR_FIQ, 7

	.text
	.arm

/* system mode (IRQ and FIQ masked) shares sp and lr with user mode; the cpsr to go back to is left in r2 */
.macro switch_to_system_mode
	mrs r0, cpsr
	mov r2, r0
	mvn r1, #0x7F
	and r0, r0, r1
	mov r1, #0xDF
	orr r0, r0, r1
	msr cpsr, r0
.endm

.macro switch_back
	msr cpsr, r2
.endm

/* saves r0-r12 and lr, the spsr, then the interrupted sp and lr; the context is left in r1 */
.macro exception_start_common
	stmfd sp!, {r0-r12, lr}
	mrs r0, spsr
	push {r0}
	switch_to_system_mode
	mov r3, sp
	mov r4, lr
	switch_back
	push {r3, r4}
	mov r1, sp
.endm

/* the kernel is not pre-emptible: FIQ is masked by the first instruction of every stub */
.macro exception_start_vector
	cpsid f
	sub lr, lr, #4
	exception_start_common
.endm

.macro exception_end
	nop
	pop {r3, r4}
	switch_to_system_mode
	mov sp, r3
	mov lr, r4
	switch_back
	pop {r0}
	msr SPSR_cxsf, r0
	ldm sp!, {r0-r12, pc}^
.endm

.macro vector_stub name, vector
	.global \name
	.type \name, %function
\name:
	exception_start_vector
	mov r0, #\vector
	bl arm_vec_dispatch
	exception_end
	.size \name, . - \name
.endm

vector_stub arm_vector_reset, VECTOR_RESET
vector_stub arm_vector_undefined, VECTOR_UNDEFINED
vector_stub arm_vector_prefetch_abort, VECTOR_PRETECH_ABORT
vector_stub arm_vector_data_abort, VECTOR_DATA_ABORT
vector_stub arm_vector_reserved, VECTOR_RESERVED
vector_stub arm_vector_irq, VECTOR_IRQ
vector_stub arm_vector_fiq, VECTOR_FIQ

/* a system call is not an interrupted instruction: lr is already the return address */
	.global arm_vector_system_call
	.type arm_vector_system_call, %function
arm_vector_system_call:
	cpsid f
	exception_start_common
	mov r0, #VECTOR_SYSTEM_CALL
	bl arm_vec_dispatch
	exception_end
	.size arm_vector_system_call, . - arm_vector_system_call
