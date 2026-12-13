/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "aarch64.h"

#include "tgt.h"
#include "kernel_panic.h"
#include "console/print_out.h"

void aarch64_not_implemented(const char * const function)
{
	error_print("AArch64: %s is not implemented\n", function);
	kernel_panic();
	/* kernel_panic doesn't return, but isn't declared that way */
	__builtin_trap();
}

/* real, not stubs: kernel_panic needs the interrupt mask and wfi, the stack pointer reads are plain register moves and the exception registers are plain reads and writes */

uint8_t aarch64_get_exception_level(void)
{
	mem_t current_el;
	asm volatile("mrs %[el], CurrentEL" : [el]"=r" (current_el));
	return (uint8_t)(current_el >> 2);
}

uint32_t aarch64_get_daif(void)
{
	mem_t daif;
	asm volatile("mrs %[daif], daif" : [daif]"=r" (daif));
	return (uint32_t)daif;
}

uint32_t aarch64_get_esr(void)
{
	mem_t esr;
	asm volatile("mrs %[esr], esr_el1" : [esr]"=r" (esr));
	return (uint32_t)esr;
}

mem_t aarch64_get_far(void)
{
	mem_t far;
	asm volatile("mrs %[far], far_el1" : [far]"=r" (far));
	return far;
}

/* the isb makes sure the next exception uses the new table */
void aarch64_set_vector_base(const mem_t vector_base)
{
	asm volatile("msr vbar_el1, %[base]\n\tisb" : : [base]"r" (vector_base) : "memory");
}

void tgt_disable_external_interrupts(void)
{
	asm volatile("msr daifset, #0xf" : : : "memory");
}

void tgt_wait_for_interrupt(void)
{
	asm volatile("wfi");
}

mem_t tgt_get_frame_pointer(void)
{
	mem_t frame_pointer;
	asm volatile("mov %[fp], x29" : [fp]"=r" (frame_pointer));
	return frame_pointer;
}

mem_t tgt_get_stack_pointer(void)
{
	mem_t stack_pointer;
	asm volatile("mov %[sp], sp" : [sp]"=r" (stack_pointer));
	return stack_pointer;
}

void tgt_initialise(void)
{
	aarch64_not_implemented(__func__);
}

void tgt_enter_usermode(void)
{
	aarch64_not_implemented(__func__);
}

return_t tgt_initialise_process(process_t * const)
{
	aarch64_not_implemented(__func__);
}

return_t tgt_initialise_context(
		const thread_t * const,
		tgt_context_t ** const,
		const mem_t)
{
	aarch64_not_implemented(__func__);
}

void tgt_destroy_context(
		mem_pool_info_t * const,
		tgt_context_t * const)
{
	aarch64_not_implemented(__func__);
}

void tgt_prepare_context(
		tgt_context_t * const,
		const thread_t * const,
		const process_t * const)
{
	aarch64_not_implemented(__func__);
}

mem_t tgt_get_context_stack_pointer(const tgt_context_t * const)
{
	aarch64_not_implemented(__func__);
}

mem_t tgt_get_pc(const tgt_context_t * const)
{
	aarch64_not_implemented(__func__);
}

void tgt_load_context(
		const tgt_context_t * const,
		tgt_context_t * const)
{
	aarch64_not_implemented(__func__);
}

void tgt_save_context(
		tgt_context_t * const,
		const tgt_context_t * const)
{
	aarch64_not_implemented(__func__);
}

mem_t tgt_get_syscall_param(
		tgt_context_t * const,
		const uint8_t)
{
	aarch64_not_implemented(__func__);
}

void tgt_set_context_param(
		tgt_context_t * const,
		const uint8_t,
		const mem_t)
{
	aarch64_not_implemented(__func__);
}

void tgt_set_syscall_return(
		tgt_context_t * const,
		const mem_t)
{
	aarch64_not_implemented(__func__);
}
