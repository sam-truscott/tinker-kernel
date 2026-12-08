/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "process/thread.h"
#include "process/thread_private.h"
#include "process/fp_block.h"
#include "config.h"
#include "tgt.h"
#include "utils/util_strcpy.h"
#include "kernel_assert.h"
#include "tinker_api_kernel_interface.h"
#include "console/print_out.h"
#include "utils/util_memset.h"

static void thread_end(void) __attribute__((section(".api")));

static void thread_setup_stack(thread_t * const thread)
{
	/* the AAPCS needs an 8 byte aligned stack: newlib's printf reads a double argument from an 8 byte aligned address */
	const mem_t rsp = (((uint32_t)thread->stack) + (thread->stack_size - 12)) & ~(mem_t)7u;
	thread->r_stack_base = rsp;
	thread->v_stack_base = process_real_to_virt(thread->parent, rsp);
	debug_print(PROCESS, "Process: Stack: %8x, Sz: %8x = [%8x]\n", thread->stack, thread->stack_size, thread->v_stack_base);
}

thread_t * thread_create(
		mem_pool_info_t * const pool,
		mem_pages_t * const pages,
		const fwd_process_t * const parent,
		const priority_t priority,
		thread_entry_point * entry_point,
		const uint32_t flags,
		const uint32_t stack,
		const char * const name)
{
	thread_t * const thread = mem_alloc(pool, sizeof(thread_t));
	if (!thread)
	{
		return NULL;
	}
	util_memset(thread, 0, sizeof(thread_t));
	thread->stack = (void*)mem_pages_alloc(pages, stack);
	if (!thread->stack)
	{
		mem_free(pool, thread);
		return NULL;
	}
	util_memset(thread->stack, 0, stack);
	thread->parent = (process_t*)parent;
	thread->thread_id = 0;
	thread->priority = priority;
	thread->entry_point = entry_point;
	thread->flags = flags;
	thread->stack_size = stack;
	thread->state = THREAD_READY;
	thread->ready_next = NULL;
	thread->ready_prev = NULL;
	thread->ready_priority = 0;
	thread->on_ready_queue = false;
	util_strcpy(thread->name, name, MAX_THREAD_NAME_LEN);
	debug_print(PROCESS, "Process: Created thread %s with stack size %x at %x\n", name, stack, thread->stack);
	thread_setup_stack(thread);
	if (tgt_initialise_context(thread, &thread->context, (const mem_t)thread_end) != NO_ERROR)
	{
		mem_pages_free(pages, (mem_t)thread->stack);
		mem_free(pool, thread);
		return NULL;
	}
	return thread;
}

uint32_t thread_get_tid(const thread_t * const thread)
{
	uint32_t tid = 0;
	if (thread)
	{
		tid = thread->thread_id;
	}
	return tid;
}

const char * thread_get_name(const thread_t * const thread)
{
	const char * name = NULL;
	if (thread)
	{
		name = thread->name;
	}
	return name;
}

void thread_set_tid(
		thread_t * const thread,
		const uint32_t tid)
{
	kernel_assert("thread is null", thread != NULL);
	thread->thread_id = tid;
}

void thread_set_oid(
		thread_t * const thread,
		const object_number_t oid)
{
	kernel_assert("thread is null", thread != NULL);
	thread->object_number = oid;
}

priority_t thread_get_priority(
		const thread_t * const thread)
{
	priority_t p = 0;
	if (thread)
	{
		p = thread->priority;
	}
	return p;
}

void thread_set_priority(
		thread_t * const thread,
		const priority_t priority)
{
	kernel_assert("thread is null", thread != NULL);
	thread->priority = priority;
}

process_t * thread_get_parent(
		const thread_t * const thread)
{
	process_t * parent = NULL;
	if (thread)
	{
		parent = thread->parent;
	}
	return parent;
}

thread_state_t thread_get_state(
		const thread_t * const thread)
{
	thread_state_t state = THREAD_NOT_CREATED;
	if (thread)
	{
		state = thread->state;
	}
	return state;
}

void thread_set_state(
		thread_t * const thread,
		const thread_state_t new_state)
{
	kernel_assert("thread is null", thread != NULL);
	thread->state = new_state;
}

void thread_load_context(
		const thread_t * const thread,
		tgt_context_t * const context)
{
	kernel_assert("thread is null", thread != NULL);
	tgt_load_context(thread->context, context);
}

void thread_save_context(
		thread_t * const thread,
		const tgt_context_t * const context)
{
	if (thread && context)
	{
		debug_print(PROCESS, "Process: Saving context %8x for %s\n", context, thread->name);
		tgt_save_context(thread->context, context);
	}
}

void thread_set_context_param(
		thread_t * const thread,
		const uint8_t index,
		const uint32_t parameter)
{
	kernel_assert("thread is null", thread != NULL);
	tgt_set_context_param(thread->context, index, parameter);
}

void thread_set_syscall_return(
		thread_t * const thread,
		const return_t result)
{
	if (thread && thread->context)
	{
		tgt_set_syscall_return(thread->context, result);
	}
}

object_number_t thread_get_object_no(
		const thread_t * const thread)
{
	object_number_t object_number = INVALID_OBJECT_ID;
	if (thread)
	{
		object_number = thread->object_number;
	}
	return object_number;
}

// FIXME should be mem_t
uint32_t thread_get_virt_stack_base(
		const thread_t * const thread)
{
	uint32_t vsb = 0;
	if (thread)
	{
		vsb = thread->v_stack_base;
	}
	return vsb;
}

const tgt_context_t * thread_get_context(
		const thread_t * const thread)
{
	return thread == NULL ? NULL : thread->context;
}

fp_block_t * thread_get_fp_block(const thread_t * const thread)
{
	return thread == NULL ? NULL : tgt_get_fp_block(thread->context);
}

thread_entry_point * thread_get_entry_point(
		const thread_t * const thread)
{
	thread_entry_point * p = NULL;
	if (thread)
	{
		p = thread->entry_point;
	}
	return p;
}

uint32_t thread_get_flags(
		const thread_t * const thread)
{
	uint32_t flags = 0;
	if (thread)
	{
		flags = thread->flags;
	}
	return flags;
}


const object_t * thread_get_waiting_on(
		const thread_t * const thread)
{
	const object_t * waiting_on = NULL;
	if (thread)
	{
		debug_print(PROCESS, "Process: Thread %s Waiting on %x\n", thread->name, thread->waiting_on);
		waiting_on = thread->waiting_on;
	}
	return waiting_on;
}

void thread_set_waiting_on(
		thread_t * const thread,
		const object_t * const object)
{
	kernel_assert("thread is null", thread != NULL);
	debug_print(PROCESS, "Process: Thread %s Waiting on %x\n", thread->name, object);
	thread->waiting_on = object;
}

uint32_t thread_get_stack_size(const thread_t * const thread)
{
	uint32_t stack_size = 0;
	if (thread)
	{
		stack_size = thread->stack_size;
	}
	return stack_size;
}

void thread_exit(thread_t * const thread)
{
	if (thread)
	{
		kernel_assert("thread freed while on the ready queue", !thread->on_ready_queue);
		mem_pool_info_t * const pool = process_get_mem_pool(thread->parent);
		// stack
		mem_pages_free(process_get_user_pages(thread->parent), (mem_t)thread->stack);
		thread->stack = NULL;
		// the FPU registers must never be saved into the freed context
		fp_owner_release(tgt_get_fp_block(thread->context));
		// contact
		tgt_destroy_context(pool, thread->context);
		thread->context = NULL;
		// thread itself
		mem_free(pool, thread);
	}
}

static void thread_end(void)
{
	TINKER_API_CALL_0(SYSCALL_EXIT_THREAD);
}
