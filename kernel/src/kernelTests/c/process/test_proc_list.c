/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2015] Samuel Steven Truscott
 *  All Rights Reserved.
 */


#include "process/test_proc_list.h"

#pragma GCC diagnostic ignored "-Wunused-function"

#include "kernel_assert.h"
#include "interrupts/interrupt_manager.h"
#include "process/process_list.h"
#include "process/process_list_private.h"
#include "scheduler/scheduler.h"
#include "scheduler/scheduler_private.h"
#include "process/process_private.h"
#include "process/thread_private.h"
#include "objects/object_table.h"
#include "objects/obj_process.h"
#include "utils/util_memset.h"
#include "objects/obj_thread.h"
#include "memory/test_exhaust.h"
#include "process/fp_block.h"
#if defined(IS_HOST_UNIT_TEST)
#include "host_stubs.h"
#endif /* IS_HOST_UNIT_TEST */

#define SIZE (1024 * 128)
#define TEST_THREAD_STACK 0x400

/* each thread has its own zeroed FP block and exiting a thread takes it back (the owner being released is test_thread_exit_while_owner) */
static void test_thread_fp_block(process_t * const proc);

/* a thread (or process) ending while it owns the FPU releases it */
static void test_thread_exit_while_owner(process_t * const proc);

#if defined(IS_HOST_UNIT_TEST)
/* the undefined instruction trap gives the FPU to the current thread only when it is the FPU access trap and the thread has an FP block */
static void test_fpu_trap_interrupt(process_t * const proc);
#endif /* IS_HOST_UNIT_TEST */

/* what a thread and its context take from the pool on this target */
static mem_t test_thread_alloc_size(process_t * const proc);

static thread_t * test_fp_thread(
		process_t * const proc,
		const char * const name)
{
	thread_t * const thread = thread_create(
			process_get_mem_pool(proc),
			process_get_user_pages(proc),
			(const fwd_process_t*)proc,
			2,
			NULL,
			0,
			TEST_THREAD_STACK,
			name);
	kernel_assert("thread creation should work", thread != NULL);
	return thread;
}

static bool_t test_fp_block_clear(const fp_block_t * const block)
{
	bool_t clear = block->fpscr == FP_BLOCK_FPSCR_DEFAULT
			&& block->fpexc == 0 && block->fpinst == 0 && block->fpinst2 == 0;
	for (uint32_t word = 0 ; word < FP_BLOCK_REGISTER_WORDS ; word++)
	{
		clear = clear && block->registers[word] == 0;
	}
	return clear;
}

/* the thread creation must fail and leave the process as it was */
static void test_thread_create_fails(process_t * const proc, const uint32_t stack)
{
	mem_pool_info_t * const pool = process_get_mem_pool(proc);
	const mem_t pool_used = mem_get_allocd_size(pool);
	const uint32_t pages_used = mem_pages_used(process_get_user_pages(proc));
	const uint32_t threads = process_get_thread_count(proc);
	object_t * thread_obj = NULL;
	thread_t * thread = NULL;
	kernel_assert("thread creation should fail",
			proc_create_thread(proc, "fails", NULL, 2, stack, 0, &thread_obj, &thread) == OUT_OF_MEMORY);
	kernel_assert("no thread object", thread_obj == NULL && thread == NULL);
	kernel_assert("no thread added", process_get_thread_count(proc) == threads);
	kernel_assert("stack freed", mem_pages_used(process_get_user_pages(proc)) == pages_used);
	kernel_assert("memory freed", mem_get_allocd_size(pool) == pool_used);
}

/* each allocation thread creation makes fails in turn */
static void test_thread_alloc_failures(process_t * const proc)
{
	mem_pool_info_t * const pool = process_get_mem_pool(proc);
	const mem_t pool_used = mem_get_allocd_size(pool);
	test_exhaust_t exhaust;

	/* the stack */
	test_thread_create_fails(proc, 0x10000000u);

	/* the thread */
	test_exhaust_pool(&exhaust, pool);
	test_thread_create_fails(proc, TEST_THREAD_STACK);
	test_release_pool(&exhaust);

	/* the context, once the thread and its stack are allocated */
	void * hole = mem_alloc(pool, sizeof(thread_t));
	test_exhaust_pool(&exhaust, pool);
	mem_free(pool, hole);
	test_thread_create_fails(proc, TEST_THREAD_STACK);
	test_release_pool(&exhaust);

	/* the thread object, once the thread is complete */
	hole = mem_alloc(pool, test_thread_alloc_size(proc));
	test_exhaust_pool(&exhaust, pool);
	mem_free(pool, hole);
	test_thread_create_fails(proc, TEST_THREAD_STACK);
	test_release_pool(&exhaust);

	kernel_assert("thread failures leaked memory", mem_get_allocd_size(pool) == pool_used);

	/* and creation still works afterwards */
	thread_t * thread = NULL;
	kernel_assert("thread creation should work",
			proc_create_thread(proc, "works", NULL, 2, TEST_THREAD_STACK, 0, NULL, &thread) == NO_ERROR);
	kernel_assert("thread should be ready", thread_get_state(thread) == THREAD_READY);
	object_thread_t * const thread_obj = obj_cast_thread(
			obj_get_object(process_get_object_table(proc), thread_get_object_no(thread)));
	kernel_assert("thread object should exist", thread_obj != NULL);
	const object_number_t oid = obj_thread_get_oid(thread_obj);
	process_thread_exit(proc, thread);
	obj_exit_thread(thread_obj);
	obj_remove_object(process_get_object_table(proc), oid);
	kernel_assert("thread leaked memory", mem_get_allocd_size(pool) == pool_used);
}

void test_proc_list(void)
{
	char * pool_mem = (char*)mem_alloc(mem_get_default_pool(), SIZE);
	mem_pool_info_t * pool = NULL;
	mem_init_memory_pool(
			(mem_t)pool_mem,
			SIZE,
			&pool);

	scheduler_t * const sch = sch_create_scheduler(pool);
	// TODO mock alarm manager
	// TODO mock kernel process
	process_t kproc;
	util_memset(&kproc, 0, sizeof(kproc));
	kproc.kernel_process = true;
	kproc.process_id = 1;
	kproc.parent_pool = pool;
	kproc.private_pool = pool;

	proc_list_t * const list = proc_create(pool, sch, NULL);

	const mem_t allocated = mem_get_allocd_size(pool);

	kernel_assert("proc list should be non null", list != NULL);
	kernel_assert("last proc id should be one", list->last_pid == 1);
	kernel_assert("should be null", list->kernel_process == NULL);
	kernel_assert("should be non null", list->process_list != NULL);
	kernel_assert("should be zero", list_size(list->process_list) == 0);

	proc_set_kernel_process(list, &kproc);
	process_t * proc = proc_get_kernel_process(list);
	kernel_assert("should be equal", proc == (&kproc));

	thread_t idle;
	util_memset(&idle, 0, sizeof(idle));
	idle.parent = &kproc;
	sch->curr_thread = &idle;

	tinker_meminfo_t kp_mem_info;
	util_memset(&kp_mem_info, 0, sizeof(kp_mem_info));
	kp_mem_info.heap_size = 1024;
	kp_mem_info.stack_size = 1024;
	return_t err = proc_create_process(list, "proc", "task", NULL, 2, &kp_mem_info, 0, NULL, 0, &proc);
	kernel_assert("should be non null", err == NO_ERROR);
	kernel_assert("should be non null", proc != NULL);
	kernel_assert("should be one", list_size(list->process_list) == 1);

	test_thread_alloc_failures(proc);
	test_thread_fp_block(proc);
	test_thread_exit_while_owner(proc);
#if defined(IS_HOST_UNIT_TEST)
	test_fpu_trap_interrupt(proc);
#endif /* IS_HOST_UNIT_TEST */

	list_it_t * const it = proc_list_procs(list);
	process_t * item = NULL;
	kernel_assert("should be true", list_it_get(it, &item));
	kernel_assert("should be equal", item == proc);
	kernel_assert("should be false", !list_it_next(it, &item));
	list_it_delete(it);

	// a second process must get its own process id
	process_t * proc2 = NULL;
	err = proc_create_process(list, "proc2", "task2", NULL, 2, &kp_mem_info, 0, NULL, 0, &proc2);
	kernel_assert("should be no error", err == NO_ERROR);
	kernel_assert("should be non null", proc2 != NULL);
	kernel_assert("should be two", list_size(list->process_list) == 2);
	kernel_assert("pid should be valid", process_get_pid(proc2) != 0);
	kernel_assert("pids should be unique", process_get_pid(proc) != process_get_pid(proc2));

	// exiting via the process object must remove it from the list
	object_process_t * const proc2_obj = obj_cast_process(
			obj_get_object(process_get_object_table(proc2), process_get_oid(proc2)));
	kernel_assert("should be non null", proc2_obj != NULL);
	fp_owner_set(thread_get_fp_block(process_get_main_thread(proc2)));
	obj_process_exit(proc2_obj);
	kernel_assert("a process ending should release its thread as FPU owner", fp_owner_get() == NULL);
	kernel_assert("should be one", list_size(list->process_list) == 1);
	kernel_assert("should be removed", !list_contains(list->process_list, proc2));

	// exiting a process's last thread, as a fault does, must remove the process too
	process_t * proc3 = NULL;
	err = proc_create_process(list, "proc3", "task3", NULL, 2, &kp_mem_info, 0, NULL, 0, &proc3);
	kernel_assert("should be no error", err == NO_ERROR);
	kernel_assert("should be two", list_size(list->process_list) == 2);
	fp_owner_set(thread_get_fp_block(process_get_main_thread(proc3)));
	kernel_assert("thread should exit", obj_process_exit_thread(process_get_main_thread(proc3)) == NO_ERROR);
	kernel_assert("a fault ending the last thread should release it as FPU owner", fp_owner_get() == NULL);
	kernel_assert("should be one", list_size(list->process_list) == 1);
	kernel_assert("should be removed", !list_contains(list->process_list, proc3));
	kernel_assert("no thread", obj_process_exit_thread(NULL) == PARAMETERS_NULL);

	thread_t * const task = process_get_main_thread(proc);
	process_thread_exit(proc, task);
	process_exit(proc);
	proc_delete_proc(list, proc);

	kernel_assert("should be zero", list_size(list->process_list) == 0);

	kernel_assert("should be equal", allocated == mem_get_allocd_size(pool));
	mem_free(mem_get_default_pool(), pool_mem);
}

static mem_t test_thread_alloc_size(process_t * const proc)
{
	mem_pool_info_t * const pool = process_get_mem_pool(proc);
	const mem_t pool_used = mem_get_allocd_size(pool);
	thread_t * const thread = thread_create(
			pool,
			process_get_user_pages(proc),
			(const fwd_process_t*)proc,
			2,
			NULL,
			0,
			TEST_THREAD_STACK,
			"size");
	kernel_assert("thread creation should work", thread != NULL);
	const mem_t size = mem_get_allocd_size(pool) - pool_used;
	thread_exit(thread);
	return size;
}



/* each thread has its own zeroed FP block and exiting a thread takes it back (the owner being released is test_thread_exit_while_owner) */
static void test_thread_fp_block(process_t * const proc)
{
	mem_pool_info_t * const pool = process_get_mem_pool(proc);
	const mem_t pool_used = mem_get_allocd_size(pool);
	fp_owner_set(NULL);

	thread_t * first = test_fp_thread(proc, "fp-first");
	thread_t * const second = test_fp_thread(proc, "fp-second");
	fp_block_t * const first_block = thread_get_fp_block(first);
	fp_block_t * const second_block = thread_get_fp_block(second);
	kernel_assert("threads should have FP blocks", first_block != NULL && second_block != NULL);
	kernel_assert("threads should not share an FP block", first_block != second_block);
	kernel_assert("no thread, no FP block", thread_get_fp_block(NULL) == NULL);
	kernel_assert("new FP blocks should be clear", test_fp_block_clear(first_block) && test_fp_block_clear(second_block));

	/* the memory of a thread that has used the FPU must not reach the next thread */
	first_block->registers[0] = 0xA5A5A5A5u;
	first_block->fpscr = 0x03000000u;
	fp_owner_set(first_block);
	thread_exit(first);
	first = test_fp_thread(proc, "fp-third");
	kernel_assert("a reused FP block should be clear", test_fp_block_clear(thread_get_fp_block(first)));

	fp_owner_set(second_block);
	thread_exit(first);
	kernel_assert("another thread exiting leaves the owner", fp_owner_is(second_block));
	thread_exit(second);
	kernel_assert("FP blocks leaked memory", mem_get_allocd_size(pool) == pool_used);
}

#if defined(IS_HOST_UNIT_TEST)
/* the host's tgt_fpu_* stubs record what they were asked to do, see host_stubs.h */
static bool_t test_fp_calls_are(const char * const expected)
{
	uint32_t index = 0;
	while (expected[index] != 0 && index < host_fpu_call_count)
	{
		if (expected[index] != host_fpu_calls[index])
		{
			return false;
		}
		index++;
	}
	return expected[index] == 0 && index == host_fpu_call_count;
}
#endif /* IS_HOST_UNIT_TEST */

/*
 * A thread that ends while it owns the FPU: nothing may save into it afterwards, and a thread made
 * in its place (likely the same memory) must not be taken for the owner and left with the dead thread's registers.
 */
static void test_thread_exit_while_owner(process_t * const proc)
{
	mem_pool_info_t * const pool = process_get_mem_pool(proc);
	const mem_t pool_used = mem_get_allocd_size(pool);
	fp_owner_set(NULL);
#if defined(IS_HOST_UNIT_TEST)
	host_fpu_reset();
#endif /* IS_HOST_UNIT_TEST */

	thread_t * const dying = test_fp_thread(proc, "fp-dying");
	thread_t * const other = test_fp_thread(proc, "fp-other");
	fp_block_t * const other_block = thread_get_fp_block(other);
	const fp_block_t * const dying_block = thread_get_fp_block(dying);
	fp_owner_acquire(thread_get_fp_block(dying));
	kernel_assert("the thread should own the FPU", fp_owner_is(thread_get_fp_block(dying)));

	thread_exit(dying);
	kernel_assert("nothing should own the FPU once its owner has ended", fp_owner_get() == NULL);
#if defined(IS_HOST_UNIT_TEST)
	host_fpu_reset();
#endif /* IS_HOST_UNIT_TEST */

	/* another thread takes over: with no owner there is nothing to save, and the freed block must not be touched */
	fp_owner_acquire(other_block);
	kernel_assert("the other thread should own the FPU", fp_owner_is(other_block));
#if defined(IS_HOST_UNIT_TEST)
	kernel_assert("the ended owner is never saved", test_fp_calls_are("EZL") && host_fpu_saved == NULL);
	kernel_assert("the other thread is loaded", host_fpu_loaded == other_block);
	host_fpu_reset();
#endif /* IS_HOST_UNIT_TEST */

	/* a thread made after the owner ended, likely in the same memory, is not the owner: it gets zeros, not the old registers */
	thread_t * const reused = test_fp_thread(proc, "fp-reused");
	fp_block_t * const reused_block = thread_get_fp_block(reused);
	kernel_assert("the new thread should have been given the ended owner's memory", reused_block == dying_block);
	kernel_assert("a new thread should not own the FPU", !fp_owner_is(reused_block));
	fp_owner_acquire(reused_block);
	kernel_assert("the new thread should own the FPU", fp_owner_is(reused_block));
	kernel_assert("the new thread's block should be clear", test_fp_block_clear(reused_block));
#if defined(IS_HOST_UNIT_TEST)
	kernel_assert("the new thread is zeroed then loaded and the other thread saved",
			test_fp_calls_are("ESZL") && host_fpu_saved == other_block && host_fpu_loaded == reused_block);
#endif /* IS_HOST_UNIT_TEST */

	thread_exit(reused);
	kernel_assert("the new owner ending should clear the owner", fp_owner_get() == NULL);
	thread_exit(other);
	kernel_assert("threads leaked memory", mem_get_allocd_size(pool) == pool_used);
}

#if defined(IS_HOST_UNIT_TEST)
static void test_fpu_trap_interrupt(process_t * const proc)
{
	mem_pool_info_t * const pool = process_get_mem_pool(proc);
	const mem_t pool_used = mem_get_allocd_size(pool);
	scheduler_t * const trap_scheduler = sch_create_scheduler(pool);
	interrupt_controller_t * const intc = int_create(pool, NULL, trap_scheduler);
	thread_t no_block_thread;
	util_memset(&no_block_thread, 0, sizeof(no_block_thread));
	thread_t * const first = test_fp_thread(proc, "trap-first");
	thread_t * const second = test_fp_thread(proc, "trap-second");
	fp_block_t * const first_block = thread_get_fp_block(first);
	fp_block_t * const second_block = thread_get_fp_block(second);
	tgt_context_t * const context = thread_get_context(first);
	kernel_assert("the controller should be created", intc != NULL && trap_scheduler != NULL);
	fp_owner_set(NULL);
	host_fpu_reset();

	host_fpu_access_trap = true;
	sch_set_current_thread(trap_scheduler, first);
	kernel_assert("no controller, not handled", !int_fpu_trap_interrupt(NULL, context));
	kernel_assert("no context, not handled", !int_fpu_trap_interrupt(intc, NULL));
	kernel_assert("nothing is acquired without a controller or context", test_fp_calls_are("") && fp_owner_get() == NULL);

	host_fpu_access_trap = false;
	kernel_assert("some other undefined instruction is not handled", !int_fpu_trap_interrupt(intc, context));
	kernel_assert("nothing is acquired for another undefined instruction", test_fp_calls_are("") && fp_owner_get() == NULL);

	host_fpu_access_trap = true;
	scheduler_t * const idle_scheduler = sch_create_scheduler(pool);
	interrupt_controller_t * const idle_intc = int_create(pool, NULL, idle_scheduler);
	kernel_assert("no current thread, not handled", !int_fpu_trap_interrupt(idle_intc, context));
	sch_set_current_thread(trap_scheduler, &no_block_thread);
	kernel_assert("a thread without an FP block is not handled", !int_fpu_trap_interrupt(intc, context));
	kernel_assert("nothing is acquired without an FP block", test_fp_calls_are("") && fp_owner_get() == NULL);

	sch_set_current_thread(trap_scheduler, first);
	kernel_assert("the FPU access trap is handled", int_fpu_trap_interrupt(intc, context));
	kernel_assert("first use enables, zeroes and loads", test_fp_calls_are("EZL") && host_fpu_loaded == first_block);
	kernel_assert("the current thread owns the FPU", fp_owner_is(first_block));

	host_fpu_reset();
	kernel_assert("a trap from the owner is handled", int_fpu_trap_interrupt(intc, context));
	kernel_assert("the owner only re-enables", test_fp_calls_are("E") && fp_owner_is(first_block));

	host_fpu_reset();
	sch_set_current_thread(trap_scheduler, second);
	kernel_assert("a trap from another thread is handled", int_fpu_trap_interrupt(intc, context));
	kernel_assert("the owner is saved before the new one is loaded",
			test_fp_calls_are("ESZL") && host_fpu_saved == first_block && host_fpu_loaded == second_block);
	kernel_assert("the other thread owns the FPU", fp_owner_is(second_block));

	host_fpu_access_trap = false;
	host_fpu_reset();
	fp_owner_set(NULL);
	thread_exit(first);
	thread_exit(second);
	mem_free(pool, idle_intc);
	mem_free(pool, idle_scheduler);
	mem_free(pool, intc);
	mem_free(pool, trap_scheduler);
	kernel_assert("the trap test leaked memory", mem_get_allocd_size(pool) == pool_used);
}
#endif /* IS_HOST_UNIT_TEST */
