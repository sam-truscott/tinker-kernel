/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "aarch64_abi.h"
#include "aarch64_context.h"
#include "aarch64_mmu.h"

#include "tgt.h"
#include "console/print_out.h"
#include "memory/mem_pool.h"
#include "process/fp_block.h"
#include "utils/util_memcpy.h"
#include "utils/util_memset.h"

/* in aarch64_thread.S: calls the entry point in x19 and then the exit function in x20 */
extern void aarch64_thread_bootstrap(void);

return_t tgt_initialise_context(
		const thread_t * const thread,
		tgt_context_t ** const context,
		const mem_t exit_function)
{
	if (!context || !thread)
	{
		return PARAMETERS_NULL;
	}
	aarch64_thread_context_t * const thread_context = mem_alloc(
			process_get_mem_pool(thread_get_parent(thread)),
			sizeof(aarch64_thread_context_t));
	if (!thread_context)
	{
		*context = NULL;
		return OUT_OF_MEMORY;
	}
	fp_block_initialise(&thread_context->fp);
	tgt_context_t * const frame = &thread_context->frame;
	*context = frame;
	util_memset(frame, 0, sizeof(tgt_context_t));
	frame->sp = thread_get_virt_stack_base(thread) & ~(mem_t)(AARCH64_STACK_ALIGNMENT - 1u);
	frame->gpr[AARCH64_CONTEXT_ENTRY_REGISTER] = (mem_t)thread_get_entry_point(thread);
	frame->gpr[AARCH64_CONTEXT_EXIT_REGISTER] = exit_function;
	frame->pc = (mem_t)aarch64_thread_bootstrap;
	frame->pstate = aarch64_pstate_for_user(0);
	debug_print(TARGET, "AArch64: new thread pc %P sp %P entry %P\n", frame->pc, frame->sp, frame->gpr[AARCH64_CONTEXT_ENTRY_REGISTER]);
	return NO_ERROR;
}

void tgt_prepare_context(
		tgt_context_t * const context,
		const thread_t * const thread,
		const process_t * const current_process)
{
	if (!context || !thread)
	{
		return;
	}
	process_t * const process = thread_get_parent(thread);
	thread_load_context(thread, context);
	fp_owner_switch_to(thread_get_fp_block(thread));
	if (current_process != process)
	{
		debug_print(TARGET, "AArch64: page table for %s\n", process_get_image(process));
		aarch64_set_translation_table_base(process_get_page_table(process));
	}
}

void tgt_destroy_context(
		mem_pool_info_t * const pool,
		tgt_context_t * const context)
{
	if (!context)
	{
		return;
	}
	/* the frame is the first member, so this frees the whole aarch64_thread_context_t */
	mem_free(pool, context);
}

/* the frame pointer (x29), as on 32-bit ARM, not the thread's SP: it is a thread's own value, so don't walk it as trusted */
mem_t tgt_get_context_stack_pointer(const tgt_context_t * const context)
{
	return context ? context->gpr[AARCH64_CONTEXT_FRAME_POINTER_REGISTER] : 0;
}

mem_t tgt_get_pc(const tgt_context_t * const context)
{
	return context ? context->pc : 0;
}

/* whatever the saved SPSR says, a thread is loaded to run at EL0 */
void tgt_load_context(
		const tgt_context_t * const thread,
		tgt_context_t * const context)
{
	if (!context || !thread)
	{
		return;
	}
	util_memcpy(context, thread, sizeof(tgt_context_t));
	context->pstate = aarch64_pstate_for_user(context->pstate);
}

void tgt_save_context(
		tgt_context_t * const thread,
		const tgt_context_t * const context)
{
	if (!thread || !context)
	{
		return;
	}
	util_memcpy(thread, context, sizeof(tgt_context_t));
}

mem_t tgt_get_syscall_param(
		tgt_context_t * const context,
		const uint8_t param)
{
	const uint32_t index = aarch64_syscall_param_register(param);
	return context && index < AARCH64_CONTEXT_GPR ? context->gpr[index] : 0;
}

void tgt_set_syscall_return(
		tgt_context_t * const context,
		const mem_t value)
{
	if (!context)
	{
		return;
	}
	context->gpr[AARCH64_SYSCALL_RESULT_REGISTER] = value;
}

/* the first two registers are the entry point's parameters, as the timer thread takes them */
void tgt_set_context_param(
		tgt_context_t * const context,
		const uint8_t index,
		const mem_t parameter)
{
	if (!context)
	{
		return;
	}
	switch (index)
	{
	case 0:
		context->gpr[0] = parameter;
		break;
	case 1:
		context->gpr[1] = parameter;
		break;
	default:
		break;
	}
}
