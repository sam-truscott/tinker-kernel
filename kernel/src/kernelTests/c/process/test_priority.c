/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "process/test_priority.h"

#include "kernel_assert.h"
#include "loader/loader.h"
#include "objects/object_table.h"
#include "objects/obj_thread.h"
#include "objects/obj_timer.h"
#include "process/process_list.h"
#include "process/process_private.h"
#include "process/thread_private.h"
#include "scheduler/scheduler.h"
#include "scheduler/scheduler_private.h"
#include "time/alarm_manager.h"
#include "utils/util_memset.h"

#define SIZE (1024 * 128)
#define CEILING 10
#define STACK 0x400
#define NOT_AN_ELF_SIZE 64

typedef struct priority_fixture_t
{
	mem_pool_info_t * pool;
	scheduler_t * scheduler;
	proc_list_t * list;
	thread_t * idle;
	process_t * kernel;
	process_t * user;
} priority_fixture_t;

static void test_priority_timer_callback(const void * const usr_data)
{
	(void)usr_data;
}

static void test_priority_threads(const priority_fixture_t * const fixture);

static void test_priority_timers(const priority_fixture_t * const fixture);

static void test_priority_load_elf(const priority_fixture_t * const fixture);

static void test_priority_child_process(const priority_fixture_t * const fixture);

void test_priority(void)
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

	tinker_meminfo_t meminfo;
	util_memset(&meminfo, 0, sizeof(meminfo));
	meminfo.heap_size = 4096;
	meminfo.stack_size = 4096;
	process_t * user = NULL;
	kernel_assert("user process should be created",
			proc_create_process(list, "user", "task", NULL, CEILING, &meminfo, 0, NULL, 0, &user) == NO_ERROR);
	kernel_assert("a process's ceiling should be its start priority", process_get_max_priority(user) == CEILING);
	kernel_assert("kernel processes should have no ceiling", process_check_priority(&kproc, MAX_PRIORITY) == NO_ERROR);

	const priority_fixture_t fixture = {
			.pool = pool,
			.scheduler = sch,
			.list = list,
			.idle = &idle,
			.kernel = &kproc,
			.user = user };
	test_priority_threads(&fixture);
	test_priority_timers(&fixture);
	test_priority_load_elf(&fixture);
	test_priority_child_process(&fixture);

	sch->curr_thread = &idle;
	process_thread_exit(user, process_get_main_thread(user));
	process_exit(user);
	proc_delete_proc(list, user);
	mem_free(mem_get_default_pool(), pool_mem);
}

static void test_priority_threads(const priority_fixture_t * const fixture)
{
	process_t * const user = fixture->user;
	const uint32_t threads = process_get_thread_count(user);
	thread_t * thread = NULL;
	kernel_assert("a thread above the ceiling should be refused",
			proc_create_thread(user, "above", NULL, CEILING + 1, STACK, 0, NULL, &thread) == PARAMETERS_OUT_OF_RANGE);
	kernel_assert("a refused thread should not be added", thread == NULL && process_get_thread_count(user) == threads);
	kernel_assert("the highest priority should be refused",
			proc_create_thread(user, "highest", NULL, MAX_PRIORITY, STACK, 0, NULL, &thread) == PARAMETERS_OUT_OF_RANGE);

	kernel_assert("a thread at the ceiling should be created",
			proc_create_thread(user, "at", NULL, CEILING, STACK, 0, NULL, &thread) == NO_ERROR);
	object_thread_t * const thread_obj = obj_cast_thread(
			obj_get_object(process_get_object_table(user), thread_get_object_no(thread)));
	const object_number_t oid = obj_thread_get_oid(thread_obj);
	process_thread_exit(user, thread);
	obj_exit_thread(thread_obj);
	obj_remove_object(process_get_object_table(user), oid);
	kernel_assert("the thread should be gone", process_get_thread_count(user) == threads);
}

static void test_priority_timers(const priority_fixture_t * const fixture)
{
	process_t * const user = fixture->user;
	alarm_manager_t * const am = alarm_initialse(fixture->pool, NULL);
	const uint32_t threads = process_get_thread_count(user);
	object_number_t oid = INVALID_OBJECT_ID;
	kernel_assert("a timer above the ceiling should be refused",
			obj_create_timer(fixture->scheduler, am, user, &oid, CEILING + 1, 1, 0, test_priority_timer_callback, NULL)
				== PARAMETERS_OUT_OF_RANGE);
	kernel_assert("a refused timer should add no thread", process_get_thread_count(user) == threads);

	kernel_assert("a timer at the ceiling should be created",
			obj_create_timer(fixture->scheduler, am, user, &oid, CEILING, 1, 0, test_priority_timer_callback, NULL)
				== NO_ERROR);
	object_timer_t * const timer = obj_cast_timer(obj_get_object(process_get_object_table(user), oid));
	kernel_assert("the timer should exist", timer != NULL);
	kernel_assert("the timer should delete", obj_delete_timer(timer) == NO_ERROR);
	obj_remove_object(process_get_object_table(user), oid);
	kernel_assert("the timer thread should be gone", process_get_thread_count(user) == threads);
}

/* the ceiling is checked before the image, so a priority within it gets as far as the ELF checks */
static void test_priority_load_elf(const priority_fixture_t * const fixture)
{
	loader_t * const loader = loader_create(fixture->pool, fixture->list);
	uint8_t not_an_elf[NOT_AN_ELF_SIZE];
	util_memset(not_an_elf, 0, sizeof(not_an_elf));
	kernel_assert("loading above the ceiling should be refused",
			load_elf(loader, fixture->user, not_an_elf, sizeof(not_an_elf), "child", CEILING + 1, 0)
				== PARAMETERS_OUT_OF_RANGE);
	kernel_assert("loading at the ceiling should pass the priority check",
			load_elf(loader, fixture->user, not_an_elf, sizeof(not_an_elf), "child", CEILING, 0) == INVALID_ELF);
	kernel_assert("the kernel should load at any priority",
			load_elf(loader, fixture->kernel, not_an_elf, sizeof(not_an_elf), "child", MAX_PRIORITY, 0) == INVALID_ELF);
	kernel_assert("a load without a creator should be refused",
			load_elf(loader, NULL, not_an_elf, sizeof(not_an_elf), "child", 0, 0) == PARAMETERS_NULL);
}

/* load_elf creates the process as its caller, which proc_create_process takes from the scheduler */
static void test_priority_child_process(const priority_fixture_t * const fixture)
{
	process_t * const user = fixture->user;
	tinker_meminfo_t meminfo;
	util_memset(&meminfo, 0, sizeof(meminfo));
	meminfo.heap_size = 4096;
	meminfo.stack_size = 4096;
	fixture->scheduler->curr_thread = process_get_main_thread(user);

	process_t * child = NULL;
	const mem_t budget = user->budget;
	kernel_assert("a child above the ceiling should be refused",
			proc_create_process(fixture->list, "child", "task", NULL, CEILING + 1, &meminfo, 0, NULL, 0, &child)
				== PARAMETERS_OUT_OF_RANGE);
	kernel_assert("a refused child should not exist", child == NULL);
	kernel_assert("a refused child should not be charged or refunded", user->budget == budget);

	user->budget = 0;
	kernel_assert("a child over the budget should be refused",
			proc_create_process(fixture->list, "child", "task", NULL, CEILING - 1, &meminfo, 0, NULL, 0, &child)
				== OUT_OF_MEMORY);
	kernel_assert("a child over the budget should not refund what was never taken", user->budget == 0);
	user->budget = budget;

	kernel_assert("a child below the ceiling should be created",
			proc_create_process(fixture->list, "child", "task", NULL, CEILING - 1, &meminfo, 0, NULL, 0, &child)
				== NO_ERROR);
	kernel_assert("the child's ceiling should be its start priority", process_get_max_priority(child) == CEILING - 1);
	thread_t * thread = NULL;
	kernel_assert("the child should not use its parent's ceiling",
			proc_create_thread(child, "above", NULL, CEILING, STACK, 0, NULL, &thread) == PARAMETERS_OUT_OF_RANGE);

	fixture->scheduler->curr_thread = fixture->idle;
	process_thread_exit(child, process_get_main_thread(child));
	process_exit(child);
	proc_delete_proc(fixture->list, child);
}
