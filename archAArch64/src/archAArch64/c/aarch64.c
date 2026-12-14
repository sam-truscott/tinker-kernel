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
#include "console/print_out.h"
#include "memory/mem_section.h"

/* CTR_EL0: the log2 of the smallest data and instruction cache lines, in 4 byte words, in 4 bit fields */
#define AARCH64_CTR_LINE_BASE 4u
#define AARCH64_CTR_LINE_MASK 0xFu
#define AARCH64_CTR_DMINLINE_SHIFT 16u

static mem_t aarch64_get_cache_type(void)
{
	mem_t ctr;
	asm volatile("mrs %[ctr], ctr_el0" : [ctr]"=r" (ctr));
	return ctr;
}

uint8_t aarch64_get_exception_level(void)
{
	mem_t current_el;
	asm volatile("mrs %[el], CurrentEL" : [el]"=r" (current_el));
	return (uint8_t)(current_el >> 2);
}

mem_t aarch64_get_counter(void)
{
	mem_t count;
	asm volatile("isb\n\tmrs %[count], cntpct_el0" : [count]"=r" (count) : : "memory");
	return count;
}

mem_t aarch64_get_counter_frequency(void)
{
	mem_t frequency;
	asm volatile("mrs %[frequency], cntfrq_el0" : [frequency]"=r" (frequency));
	return frequency;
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

/*
 * The new instructions are in the data cache, so they are written back to the point of unification, where the
 * instruction cache fetches from, and then whatever the instruction cache has of the range is dropped.
 */
void tgt_code_loaded(
		const void * const start,
		const mem_t size)
{
	if (size == 0)
	{
		return;
	}
	const mem_t ctr = aarch64_get_cache_type();
	const mem_t data_line = AARCH64_CTR_LINE_BASE << ((ctr >> AARCH64_CTR_DMINLINE_SHIFT) & AARCH64_CTR_LINE_MASK);
	const mem_t instruction_line = AARCH64_CTR_LINE_BASE << (ctr & AARCH64_CTR_LINE_MASK);
	const mem_t first = (mem_t)start;
	const mem_t data_first = first & ~(data_line - 1u);
	const mem_t instruction_first = first & ~(instruction_line - 1u);
	for (mem_t offset = 0 ; offset < (first - data_first) + size ; offset += data_line)
	{
		asm volatile("dc cvau, %[address]" : : [address]"r" (data_first + offset) : "memory");
	}
	asm volatile("dsb ish" : : : "memory");
	for (mem_t offset = 0 ; offset < (first - instruction_first) + size ; offset += instruction_line)
	{
		asm volatile("ic ivau, %[address]" : : [address]"r" (instruction_first + offset) : "memory");
	}
	asm volatile("dsb ish\n\tisb" : : : "memory");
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

/*
 * FP/SIMD traps until a thread takes the registers (aarch64_fpu.c). CNTKCTL_EL1 has no reset value, so it is cleared to
 * keep the counters and timers from user mode.
 */
void tgt_initialise(void)
{
	tgt_fpu_disable();
	asm volatile("msr cntkctl_el1, xzr\n\tisb" : : : "memory");
}

/*
 * The boot code runs at EL1 on the boot stack, and a thread goes to EL0 when the load thread system call returns into
 * its context, so there is nothing to do here. A thread's context has the interrupts unmasked.
 */
void tgt_enter_usermode(void)
{
	debug_print(TARGET, "AArch64: EL%d, the first thread starts as the load thread system call returns\n", (int)aarch64_get_exception_level());
}

/*
 * A section that is mapped at its own address (the system call API) goes over the kernel-only identity map of RAM that
 * process_create made first, as on the 32-bit port, where mapping overwrites what is there. Others mustn't clash.
 */
return_t tgt_initialise_process(process_t * const process)
{
	if (process_is_kernel(process))
	{
		return NO_ERROR;
	}
	tgt_mem_t segment_info;
	segment_info.unused = 0;
	process_set_mem_info(process, &segment_info);
	return_t result = NO_ERROR;
	const mem_section_t * section = process_get_first_section(process);
	while (section && result == NO_ERROR)
	{
		if (mem_sec_get_virt_addr(section) == mem_sec_get_real_addr(section))
		{
			tgt_unmap_memory(process, section);
		}
		debug_print(TARGET, "AArch64: mapping %P to %P\n", mem_sec_get_virt_addr(section), mem_sec_get_real_addr(section));
		result = tgt_map_memory(process, section);
		section = mem_sec_get_next(section);
	}
	return result;
}
