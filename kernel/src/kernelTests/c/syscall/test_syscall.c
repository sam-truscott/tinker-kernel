/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "syscall/test_syscall.h"

#include "kernel_assert.h"
#include "tinker_api_kernel_interface.h"
#include "process/process_list.h"
#include "process/process_private.h"
#include "process/thread_private.h"
#include "scheduler/scheduler.h"
#include "scheduler/scheduler_private.h"
#include "syscall/syscall_handler.h"
#include "utils/util_memset.h"
#if defined(IS_HOST_UNIT_TEST)
#include "host_stubs.h"
#endif /* IS_HOST_UNIT_TEST */

#define SIZE (1024 * 128)
/* the host driver reads a context as the syscall number then its parameters, and returns into the first word */
#define TEST_SYSCALL_WORDS 8
#define BAD_PARAMETER 0x12345678u

typedef struct test_syscall_context_t
{
	mem_t words[TEST_SYSCALL_WORDS];
} test_syscall_context_t;

static void test_syscall_fill_test_call(test_syscall_context_t * const context)
{
	const mem_t words[TEST_SYSCALL_WORDS] = {
			SYSCALL_TEST,
			SYSCALL_TEST_1,
			SYSCALL_TEST_2,
			SYSCALL_TEST_3,
			SYSCALL_TEST_4,
			SYSCALL_TEST_5,
			SYSCALL_TEST_6,
			SYSCALL_TEST_7 };
	for (uint32_t word = 0 ; word < TEST_SYSCALL_WORDS ; word++)
	{
		context->words[word] = words[word];
	}
}

static mem_t test_syscall_call(
		syscall_handler_t * const handler,
		test_syscall_context_t * const context)
{
	syscall_handle_system_call(handler, (tgt_context_t*)context);
	return context->words[0];
}

static void test_syscall_bad_parameters(syscall_handler_t * const handler);
static void test_syscall_pointer_width(
		syscall_handler_t * const handler,
		process_t * const process);
static void test_syscall_code_written(
		syscall_handler_t * const handler,
		process_t * const process);

void test_syscall(void)
{
	char * const pool_mem = (char*)mem_alloc(mem_get_default_pool(), SIZE);
	mem_pool_info_t * pool = NULL;
	mem_init_memory_pool((mem_t)pool_mem, SIZE, &pool);

	scheduler_t * const sch = sch_create_scheduler(pool);
	process_t kproc;
	util_memset(&kproc, 0, sizeof(kproc));
	kproc.kernel_process = true;
	kproc.process_id = 1;
	kproc.parent_pool = pool;
	kproc.private_pool = pool;
	proc_list_t * const list = proc_create(pool, sch, NULL);
	proc_set_kernel_process(list, &kproc);
	thread_t idle;
	util_memset(&idle, 0, sizeof(idle));
	idle.parent = &kproc;
	sch->curr_thread = &idle;
	syscall_handler_t * const handler = create_handler(pool, list, NULL, sch, NULL, NULL, NULL);
	kernel_assert("handler should be created", handler != NULL);

	tinker_meminfo_t meminfo;
	util_memset(&meminfo, 0, sizeof(meminfo));
	meminfo.heap_size = 4096;
	meminfo.stack_size = 4096;
	process_t * user = NULL;
	kernel_assert("user process should be created",
			proc_create_process(list, "user", "task", NULL, 2, &meminfo, 0, NULL, 0, &user) == NO_ERROR);

	/* the user process's thread makes the calls */
	thread_t * const caller = process_get_main_thread(user);
	const thread_state_t caller_state = thread_get_state(caller);
	thread_set_state(caller, THREAD_RUNNING);
	sch->curr_thread = caller;

	test_syscall_bad_parameters(handler);
	test_syscall_pointer_width(handler, user);
	test_syscall_code_written(handler, user);

	sch->curr_thread = &idle;
	thread_set_state(caller, caller_state);
	process_thread_exit(user, caller);
	process_exit(user);
	proc_delete_proc(list, user);
	mem_free(mem_get_default_pool(), pool_mem);
}

/* wrong values from a user process must return an error, not halt the kernel */
static void test_syscall_bad_parameters(syscall_handler_t * const handler)
{
	test_syscall_context_t context;
	test_syscall_fill_test_call(&context);
	kernel_assert("the test syscall should pass with the right values",
			test_syscall_call(handler, &context) == NO_ERROR);

	for (uint32_t param = 1 ; param < TEST_SYSCALL_WORDS ; param++)
	{
		test_syscall_fill_test_call(&context);
		context.words[param] = BAD_PARAMETER;
		kernel_assert("a wrong test syscall value should be refused",
				test_syscall_call(handler, &context) == PARAMETERS_INVALID);
	}

	util_memset(&context, 0, sizeof(context));
	context.words[0] = SYSCALL_TEST;
	kernel_assert("a test syscall without values should be refused",
			test_syscall_call(handler, &context) == PARAMETERS_INVALID);
}

/* a pointer is the whole parameter: one that only matches a user buffer in its low 32 bits must be refused */
static void test_syscall_pointer_width(
		syscall_handler_t * const handler,
		process_t * const process)
{
	const mem_t virt = process_real_to_virt(process, process->region);
	uint32_t * const real = (uint32_t*)process->region;
	*real = 0;

	test_syscall_context_t context;
	util_memset(&context, 0, sizeof(context));
	context.words[0] = SYSCALL_GET_PID;
	context.words[1] = virt;
	kernel_assert("a user pointer should be accepted",
			test_syscall_call(handler, &context) == NO_ERROR);
	kernel_assert("the user buffer should be written", *real == process_get_pid(process));

#if UINTPTR_MAX > 0xFFFFFFFFu
	*real = 0;
	util_memset(&context, 0, sizeof(context));
	context.words[0] = SYSCALL_GET_PID;
	context.words[1] = virt | ((mem_t)1 << 32);
	kernel_assert("a pointer with only its low half in the process should be refused",
			test_syscall_call(handler, &context) == PARAMETERS_INVALID);
	kernel_assert("a refused pointer should not be written", *real == 0);
#endif
}

static mem_t test_syscall_code_written_call(
		syscall_handler_t * const handler,
		const mem_t start,
		const mem_t size)
{
	test_syscall_context_t context;
	util_memset(&context, 0, sizeof(context));
	context.words[0] = SYSCALL_CODE_WRITTEN;
	context.words[1] = start;
	context.words[2] = size;
	return test_syscall_call(handler, &context);
}

/* only a range inside the caller's own readable memory, of a bounded size, is maintained */
static void test_syscall_code_written(
		syscall_handler_t * const handler,
		process_t * const process)
{
	const mem_t virt = process_real_to_virt(process, process->region);
#if defined(IS_HOST_UNIT_TEST)
	const uint32_t calls = host_code_loaded_count;
#endif /* IS_HOST_UNIT_TEST */
	kernel_assert("a range in the process should be accepted",
			test_syscall_code_written_call(handler, virt, sizeof(uint32_t)) == NO_ERROR);
#if defined(IS_HOST_UNIT_TEST)
	kernel_assert("the cache should be maintained once, on the real range",
			host_code_loaded_count == calls + 1 && host_code_loaded_start == (const void*)process->region
			&& host_code_loaded_size == sizeof(uint32_t));
#endif /* IS_HOST_UNIT_TEST */
	kernel_assert("an empty range should be refused",
			test_syscall_code_written_call(handler, virt, 0) == PARAMETERS_INVALID);
	kernel_assert("a range past the end of the mapping should be refused",
			test_syscall_code_written_call(handler, virt, TINKER_CODE_WRITTEN_MAX_SIZE) == PARAMETERS_INVALID);
	kernel_assert("a range over the size limit should be refused",
			test_syscall_code_written_call(handler, virt, TINKER_CODE_WRITTEN_MAX_SIZE + 1) == PARAMETERS_OUT_OF_RANGE);
	kernel_assert("a range that wraps the address space should be refused",
			test_syscall_code_written_call(handler, virt, (mem_t)-1) == PARAMETERS_OUT_OF_RANGE);
	kernel_assert("an unmapped address should be refused",
			test_syscall_code_written_call(handler, 0, sizeof(uint32_t)) == PARAMETERS_INVALID);
#if defined(IS_HOST_UNIT_TEST)
	kernel_assert("a refused range should not be maintained", host_code_loaded_count == calls + 1);
#endif /* IS_HOST_UNIT_TEST */
}
