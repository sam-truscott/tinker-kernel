/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "arm.h"

#include "config.h"
#include "arm_cpsr.h"
#include "arm_vec.h"
#include "arm_context.h"
#include "arm_fpu.h"
#include "arm_mmu.h"

#include "tinker_api_types.h"
#include "kernel_initialise.h"
#include "interrupts/interrupt_manager.h"
#include "utils/util_memcpy.h"
#include "console/print_out.h"

void tgt_initialise(void)
{
	if (is_debug_enabled(TARGET))
	{
		debug_prints(TARGET, "Target: Disable MMU\n");
	}
	arm_disable_mmu();
	if (is_debug_enabled(TARGET))
	{
		debug_prints(TARGET, "Target: Invalidate TLBs\n");
	}
	arm_invalidate_all_tlbs();
}

return_t tgt_initialise_process(process_t * const process)
{
    return_t ok = NO_ERROR;

    if (!process_is_kernel(process))
    {
        tgt_mem_t segment_info;
        segment_info.unused = 0;
        process_set_mem_info(process, &segment_info);

        /* setup pages for all the memory sections, i.e. code, data, rdata, sdata, bss */
        const mem_section_t * section = process_get_first_section(process);
        while (section && (ok == NO_ERROR))
        {
            /* setup virt -> real mapping for size */
			ok = tgt_map_memory(process, section);
			if (is_debug_enabled(TARGET))
			{
				debug_print(TARGET, "Mapping %8x to %8x\n", mem_sec_get_virt_addr(section), mem_sec_get_real_addr(section));
			}
            section = mem_sec_get_next(section);
        }
    }

    return ok;
}

#pragma GCC push_options
#pragma GCC optimize ("-O0")

static void __attribute__((naked)) arm_bootstrap(
		thread_entry_point * const entry,
		uint32_t exit_function,
		const uint32_t sp) TINKER_API_SUFFIX;

static void __attribute__((used)) hello_world(void) TINKER_API_SUFFIX;

static void hello_world(void)
{
	char message[] = "STARTIING APP\n";
	tinker_debug(message, 14);
}

static void __attribute__((naked)) arm_bootstrap(
		 /* R0 */ thread_entry_point * const entry,
		 /* R1 */ uint32_t exit_function,
		 /* R2 */ const uint32_t sp)
{
	__asm__ volatile("push {fp, lr}");			/* move the new stack on the stack for the first frame */
	__asm__ volatile("add fp, sp, #4");
	__asm__ volatile("sub sp, sp, #16");
	__asm__ volatile("str r0, [fp, #-8]");		/* these two wrong? */
	__asm__ volatile("str r1, [fp, #-12]");		/* and this? */
	__asm__ volatile("str r2, [fp, #-16]");

	__asm__ volatile("mrs %r7, cpsr");			/* get cpsr */
	__asm__ volatile("mov r8, #0xFFFFFF60");	/* blat out the mode and enable IRQ, keeping F (FIQ masked) */
	__asm__ volatile("and r7, r7, r8");			/* and cpsr and mode wipe */
	__asm__ volatile("orr r7, r7, #0x10");		/* set the mode */
	__asm__ volatile("msr cpsr, r7");			/* move the mode into cpsr */

	__asm__ volatile("ldr r0, [fp, #-8]");
	__asm__ volatile("ldr r1, [fp, #-12]");
	__asm__ volatile("ldr r2, [fp, #-16]");

	__asm__ volatile("ldr r3, [fp, #-8]");

	__asm__ volatile("blx r3");					/* call entry 	-> r0 (-8) -> r0 */

	__asm__ volatile("ldr r3, [fp, #-12]");
	__asm__ volatile("blx r3");					/* call exit	-> r1 (-12) -> r3 */

	__asm__ volatile("sub sp, fp, #4");
	__asm__ volatile("pop {fp, lr}");
	(void)sp;
	(void)entry;
	(void)exit_function;
}

#pragma GCC pop_options

return_t tgt_initialise_context(
        const thread_t * thread,
        tgt_context_t ** const context,
        const mem_t exit_function)
{
    if (!context)
    {
        return PARAMETERS_NULL;
    }
    process_t * const proc = thread_get_parent(thread);
    arm_thread_context_t * const thread_context = mem_alloc(process_get_mem_pool(proc), sizeof(arm_thread_context_t));
    *context = thread_context ? &thread_context->frame : NULL;
    if (!thread_context)
    {
        return OUT_OF_MEMORY;
    }
    fp_block_initialise(&thread_context->fp);
    tgt_context_t * const arm_context = &thread_context->frame;
    for (uint16_t gpr = 0; gpr < ARM_CONTEXT_GPR ; gpr++)
    {
        arm_context->gpr[gpr] = 0;
    }
    arm_context->sp = thread_get_virt_stack_base(thread);
    arm_context->gpr[0] = (uint32_t)thread_get_entry_point(thread);
    arm_context->gpr[1] = exit_function;
    arm_context->gpr[2] = arm_context->sp;
    arm_context->gpr[ARM_FP_REGISTER] = arm_context->sp;
    arm_context->pc = (uint32_t)arm_bootstrap;
    arm_context->lr = 0;
    /* FIQ stays masked in user mode until the kernel can be pre-empted */
    arm_context->cpsr = PSR_MODE_USER | PSR_FIQ_MASKED;

    if (is_debug_enabled(TARGET))
    {
        debug_print(TARGET, "ARM: %8x %8x %8x %8x %8x\n", arm_context->gpr[0], arm_context->gpr[1], arm_context->gpr[2], arm_context->gpr[3], arm_context->gpr[4]);
        debug_print(TARGET, "ARM: %8x %8x %8x %8x %8x\n", arm_context->gpr[5], arm_context->gpr[6], arm_context->gpr[7], arm_context->gpr[8], arm_context->gpr[9]);
        debug_print(TARGET, "ARM: %8x %8x %8x\n", arm_context->gpr[10], arm_context->gpr[11], arm_context->gpr[12]);
        debug_print(TARGET, "ARM: sp %8x lr %8x pc %8x\n", arm_context->sp, arm_context->lr, arm_context->pc);
    }
    return NO_ERROR;
}

void tgt_prepare_context(
        tgt_context_t * const context,
        const thread_t * const thread,
        const process_t * const current_process)
{
    if (context && thread)
    {
        process_t * const proc = thread_get_parent(thread);
        thread_load_context(thread, context);
        fp_owner_switch_to(thread_get_fp_block(thread));
        if (current_process != proc)
        {
        	tgt_pg_tbl_t * const pg_table = process_get_page_table(proc);
        	if (is_debug_enabled(TARGET))
        	{
        		debug_print(TARGET, "Page table for %s\n", process_get_image(proc));
        	}
        	arm_print_page_table(pg_table);
        	arm_set_translation_table_base(pg_table);
        	arm_invalidate_all_tlbs();
        }
    }
}

void tgt_leave_page_table(
        const process_t * const process,
        const process_t * const fallback)
{
    if (process && fallback
            && arm_get_translation_table_base() == process_get_page_table(process))
    {
        arm_set_translation_table_base(process_get_page_table(fallback));
        arm_invalidate_all_tlbs();
    }
}

void tgt_destroy_context(
        mem_pool_info_t * const pool,
        tgt_context_t * const context)
{
    if (context)
    {
        /* the frame is the first member, so this frees the whole arm_thread_context_t */
        mem_free(pool, context);
    }
}

fp_block_t * tgt_get_fp_block(tgt_context_t * const context)
{
    if (!context)
    {
        return NULL;
    }
    /* every tgt_context_t that tgt_initialise_context hands out is the frame of an arm_thread_context_t */
    void * const frame = context;
    arm_thread_context_t * const thread_context = frame;
    return &thread_context->fp;
}

bool_t tgt_fpu_is_access_trap(const tgt_context_t * const context)
{
    return context != NULL
            && !arm_is_privileged_psr(context->cpsr)
            && arm_fpu_is_present()
            && !arm_fpu_is_enabled();
}

void tgt_fpu_enable(void)
{
    arm_fpu_enable();
}

void tgt_fpu_disable(void)
{
    arm_fpu_disable();
}

void tgt_fpu_save(fp_block_t * const block)
{
    arm_fpu_save(block);
}

void tgt_fpu_zero(void)
{
    arm_fpu_zero();
}

void tgt_fpu_load(const fp_block_t * const block)
{
    arm_fpu_load(block);
}

mem_t tgt_get_syscall_param(
        tgt_context_t * const context,
        const uint8_t param)
{
	return context->gpr[param];
}

void tgt_set_syscall_return(
        tgt_context_t * const context,
        const mem_t value)
{
    context->gpr[0] = value;
}

void tgt_set_context_param(
        tgt_context_t * const context,
        const uint8_t index,
        const mem_t parameter)
{
    switch (index)
    {
    case 0:
        context->gpr[5] = parameter;
        break;
    case 1:
        context->gpr[6] = parameter;
        break;
    default:
    	/* no-op */
    }
}

return_t tgt_map_memory(
        const process_t * const process,
        const mem_section_t * const section)
{
    return_t result = PARAMETERS_INVALID;
    if (process && section)
    {
		result = arm_map_memory(
				process_get_mem_pool(process),
				process_get_page_table(process),
				section);
    }
    return result;
}

void tgt_unmap_memory(
        const process_t * const process,
        const mem_section_t * const section)
{
    if (process && section)
    {
		arm_unmap_memory(
				process_get_mem_pool(process),
				process_get_page_table(process),
				section);
    }
}

void tgt_disable_external_interrupts(void)
{
	arm_disable_irq();
	arm_disable_fiq();
}

void tgt_enter_usermode(void)
{
	if (is_debug_enabled(TARGET))
	{
		debug_prints(TARGET, "Kernel: Entering user mode\n");
		debug_print(TARGET, "Kernel: CPSR %x\n", arm_get_cpsr());
	}
	arm_enable_irq();
	if (is_debug_enabled(TARGET))
	{
		debug_print(TARGET, "Kernel: CPSR %x\n", arm_get_cpsr());
		debug_prints(TARGET, "Kernel: User mode entered\n");
	}
}

mem_t tgt_get_context_stack_pointer(const tgt_context_t * const context)
{
    uint32_t sp = 0;
    if (context)
    {
        sp = context->gpr[ARM_FP_REGISTER];
    }
    return sp;
}

mem_t tgt_get_pc(const tgt_context_t * const context)
{
	uint32_t pc = 0;
	if (context)
	{
		pc = context->pc;
	}
	return pc;
}

mem_t tgt_get_frame_pointer(void)
{
	uint32_t sp;
	__asm__ volatile("mov %[ps], fp" : [ps]"=r" (sp));
	return sp;
}

mem_t tgt_get_stack_pointer(void)
{
	uint32_t sp;
	__asm__ volatile("mov %[ps], sp" : [ps]"=r" (sp));
	return sp;
}

void tgt_load_context(
        const tgt_context_t * const thread,
        tgt_context_t * const context)
{
    util_memcpy(context, thread, sizeof(tgt_context_t));
}

void tgt_save_context(
        tgt_context_t * const thread,
        const tgt_context_t * const context)
{
	if (thread)
	{
		util_memcpy(thread, context, sizeof(tgt_context_t));
	}
}
