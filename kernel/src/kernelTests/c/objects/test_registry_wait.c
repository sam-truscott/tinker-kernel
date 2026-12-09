/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "objects/test_registry_wait.h"

#include "kernel_assert.h"
#include "memory/test_exhaust.h"
#include "objects/object_table.h"
#include "objects/obj_thread.h"
#include "objects/registry.h"
#include "process/process_list.h"
#include "process/process_list_private.h"
#include "process/process_private.h"
#include "process/thread_private.h"
#include "scheduler/scheduler.h"
#include "scheduler/scheduler_private.h"
#include "utils/util_memset.h"

#define SIZE (1024 * 128)
#define STACK 0x400
#define FAKE_OID 5
#define HOLE_STEP 8
#define HOLE_LIMIT 256

typedef struct registry_wait_fixture_t
{
	mem_pool_info_t * pool;
	registry_t * reg;
	proc_list_t * list;
	process_t * user;
	process_t * adder;
	tinker_meminfo_t * meminfo;
} registry_wait_fixture_t;

static object_thread_t * test_registry_wait_thread(
		process_t * const process,
		const char * const name)
{
	thread_t * thread = NULL;
	kernel_assert("a thread should be created",
			proc_create_thread(process, name, NULL, 2, STACK, 0, NULL, &thread) == NO_ERROR);
	object_thread_t * const thread_obj = obj_cast_thread(
			obj_get_object(process_get_object_table(process), thread_get_object_no(thread)));
	kernel_assert("the thread object should exist", thread_obj != NULL);
	return thread_obj;
}

static void test_registry_wait_exit(
		process_t * const process,
		object_thread_t * const thread_obj)
{
	const object_number_t oid = obj_thread_get_oid(thread_obj);
	process_thread_exit(process, obj_get_thread(thread_obj));
	obj_exit_thread(thread_obj);
	obj_remove_object(process_get_object_table(process), oid);
}

static thread_state_t test_registry_wait_state(const object_thread_t * const thread_obj)
{
	return thread_get_state(obj_get_thread(thread_obj));
}

static void test_registry_wait_add(
		const registry_wait_fixture_t * const fixture,
		const char * const name)
{
	kernel_assert("the name should be added",
			regsitery_add(fixture->reg, name, fixture->adder, FAKE_OID, OBJECT_ACCESS_PRIVATE) == NO_ERROR);
	kernel_assert("the name should be removed",
			registry_remove(fixture->reg, name, fixture->adder, FAKE_OID) == NO_ERROR);
}

static void test_registry_wait_exit_unqueues(const registry_wait_fixture_t * const fixture);

static void test_registry_wait_survivor(const registry_wait_fixture_t * const fixture);

static void test_registry_wait_process_exit(const registry_wait_fixture_t * const fixture);

static void test_registry_wait_second_name(const registry_wait_fixture_t * const fixture);

static void test_registry_wait_wake_clears(const registry_wait_fixture_t * const fixture);

static void test_registry_wait_alloc_failure(const registry_wait_fixture_t * const fixture);

static void test_registry_wait_null_args(const registry_wait_fixture_t * const fixture);

void test_registry_wait(void)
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
	registry_t * const reg = registry_create(pool);

	tinker_meminfo_t meminfo;
	util_memset(&meminfo, 0, sizeof(meminfo));
	meminfo.heap_size = 4096;
	meminfo.stack_size = 4096;
	process_t * user = NULL;
	process_t * adder = NULL;
	kernel_assert("user process should be created",
			proc_create_process(list, "user", "task", NULL, 2, &meminfo, 0, NULL, 0, &user) == NO_ERROR);
	kernel_assert("adder process should be created",
			proc_create_process(list, "adder", "task", NULL, 2, &meminfo, 0, NULL, 0, &adder) == NO_ERROR);

	const registry_wait_fixture_t fixture = {
			.pool = pool,
			.reg = reg,
			.list = list,
			.user = user,
			.adder = adder,
			.meminfo = &meminfo };
	test_registry_wait_exit_unqueues(&fixture);
	test_registry_wait_survivor(&fixture);
	test_registry_wait_process_exit(&fixture);
	test_registry_wait_second_name(&fixture);
	test_registry_wait_wake_clears(&fixture);
	test_registry_wait_alloc_failure(&fixture);
	test_registry_wait_null_args(&fixture);

	sch->curr_thread = &idle;
	process_thread_exit(adder, process_get_main_thread(adder));
	process_exit(adder);
	proc_delete_proc(list, adder);
	process_thread_exit(user, process_get_main_thread(user));
	process_exit(user);
	proc_delete_proc(list, user);
	mem_free(mem_get_default_pool(), pool_mem);
}

/* a waiter that exits must leave no queue or map entry behind for a later add to wake */
static void test_registry_wait_exit_unqueues(const registry_wait_fixture_t * const fixture)
{
	const mem_t pool_used = mem_get_allocd_size(fixture->pool);
	object_thread_t * const waiter = test_registry_wait_thread(fixture->user, "exits");
	kernel_assert("the wait should be accepted",
			registry_wait_for(fixture->reg, waiter, "wait-exit") == NO_ERROR);
	kernel_assert("the thread should be waiting", test_registry_wait_state(waiter) == THREAD_WAITING);
	kernel_assert("the registration should be recorded", obj_thread_get_registry_wait(waiter) == fixture->reg);

	test_registry_wait_exit(fixture->user, waiter);
	kernel_assert("the exit should free the thread, queue and map entry",
			mem_get_allocd_size(fixture->pool) == pool_used);

	test_registry_wait_add(fixture, "wait-exit");
	kernel_assert("adding should leave nothing behind", mem_get_allocd_size(fixture->pool) == pool_used);
}

/* only the waiter still alive is woken */
static void test_registry_wait_survivor(const registry_wait_fixture_t * const fixture)
{
	const mem_t pool_used = mem_get_allocd_size(fixture->pool);
	object_thread_t * const leaver = test_registry_wait_thread(fixture->user, "leaver");
	object_thread_t * const survivor = test_registry_wait_thread(fixture->user, "survivor");
	kernel_assert("the first wait should be accepted",
			registry_wait_for(fixture->reg, leaver, "wait-two") == NO_ERROR);
	kernel_assert("the second wait should be accepted",
			registry_wait_for(fixture->reg, survivor, "wait-two") == NO_ERROR);

	test_registry_wait_exit(fixture->user, leaver);
	kernel_assert("the survivor should still be waiting", test_registry_wait_state(survivor) == THREAD_WAITING);
	kernel_assert("the survivor should still be registered", obj_thread_get_registry_wait(survivor) == fixture->reg);

	test_registry_wait_add(fixture, "wait-two");
	kernel_assert("the survivor should be woken", test_registry_wait_state(survivor) == THREAD_READY);
	kernel_assert("the survivor's registration should be cleared", obj_thread_get_registry_wait(survivor) == NULL);

	test_registry_wait_exit(fixture->user, survivor);
	kernel_assert("everything should be freed", mem_get_allocd_size(fixture->pool) == pool_used);
}

/* the real process exit path takes a blocked thread out of the queue */
static void test_registry_wait_process_exit(const registry_wait_fixture_t * const fixture)
{
	const mem_t pool_used = mem_get_allocd_size(fixture->pool);
	process_t * exiting = NULL;
	kernel_assert("the exiting process should be created",
			proc_create_process(fixture->list, "exiting", "task", NULL, 2, fixture->meminfo, 0, NULL, 0, &exiting) == NO_ERROR);
	object_thread_t * const blocked = test_registry_wait_thread(exiting, "blocked");
	kernel_assert("the wait should be accepted",
			registry_wait_for(fixture->reg, blocked, "wait-process") == NO_ERROR);

	process_thread_exit(exiting, process_get_main_thread(exiting));
	process_exit(exiting);
	proc_delete_proc(fixture->list, exiting);
	kernel_assert("the process should leave nothing behind", mem_get_allocd_size(fixture->pool) == pool_used);

	test_registry_wait_add(fixture, "wait-process");
	kernel_assert("adding should leave nothing behind", mem_get_allocd_size(fixture->pool) == pool_used);
}

/* a thread is only queued on the name it waited for last */
static void test_registry_wait_second_name(const registry_wait_fixture_t * const fixture)
{
	const mem_t pool_used = mem_get_allocd_size(fixture->pool);
	object_thread_t * const waiter = test_registry_wait_thread(fixture->user, "twice");
	kernel_assert("the first wait should be accepted",
			registry_wait_for(fixture->reg, waiter, "wait-first") == NO_ERROR);
	kernel_assert("the second wait should be accepted",
			registry_wait_for(fixture->reg, waiter, "wait-second") == NO_ERROR);

	test_registry_wait_add(fixture, "wait-first");
	kernel_assert("the first name should not wake it", test_registry_wait_state(waiter) == THREAD_WAITING);
	kernel_assert("it should still be registered", obj_thread_get_registry_wait(waiter) == fixture->reg);

	test_registry_wait_add(fixture, "wait-second");
	kernel_assert("the second name should wake it", test_registry_wait_state(waiter) == THREAD_READY);

	test_registry_wait_exit(fixture->user, waiter);
	kernel_assert("everything should be freed", mem_get_allocd_size(fixture->pool) == pool_used);
}

/* once woken a thread has nothing registered, so exiting later does nothing */
static void test_registry_wait_wake_clears(const registry_wait_fixture_t * const fixture)
{
	const mem_t pool_used = mem_get_allocd_size(fixture->pool);
	object_thread_t * const waiter = test_registry_wait_thread(fixture->user, "woken");
	object_thread_t * const bystander = test_registry_wait_thread(fixture->user, "bystander");
	kernel_assert("the wait should be accepted",
			registry_wait_for(fixture->reg, waiter, "wait-wake") == NO_ERROR);
	kernel_assert("the bystander's wait should be accepted",
			registry_wait_for(fixture->reg, bystander, "wait-other") == NO_ERROR);

	test_registry_wait_add(fixture, "wait-wake");
	kernel_assert("the thread should be woken", test_registry_wait_state(waiter) == THREAD_READY);
	kernel_assert("the record should be cleared", obj_thread_get_registry_wait(waiter) == NULL);

	registry_thread_exit(waiter);
	test_registry_wait_exit(fixture->user, waiter);
	kernel_assert("the other waiter should be untouched", test_registry_wait_state(bystander) == THREAD_WAITING);
	kernel_assert("the other registration should be untouched", obj_thread_get_registry_wait(bystander) == fixture->reg);

	test_registry_wait_exit(fixture->user, bystander);
	kernel_assert("everything should be freed", mem_get_allocd_size(fixture->pool) == pool_used);
}

/* each size of hole lets a different one of the wait's allocations fail */
static void test_registry_wait_alloc_failure(const registry_wait_fixture_t * const fixture)
{
	object_thread_t * const waiter = test_registry_wait_thread(fixture->user, "starved");
	const mem_t pool_used = mem_get_allocd_size(fixture->pool);
	bool_t failed = false;
	for (mem_t hole_size = HOLE_STEP ; hole_size <= HOLE_LIMIT ; hole_size += HOLE_STEP)
	{
		test_exhaust_t exhaust;
		void * const hole = mem_alloc(fixture->pool, hole_size);
		kernel_assert("the hole should be allocated", hole != NULL);
		test_exhaust_pool(&exhaust, fixture->pool);
		mem_free(fixture->pool, hole);
		const return_t result = registry_wait_for(fixture->reg, waiter, "wait-starved");
		test_release_pool(&exhaust);
		if (result == NO_ERROR)
		{
			registry_thread_exit(waiter);
			obj_set_thread_ready(waiter);
		}
		else
		{
			failed = true;
			kernel_assert("a failed wait should say why", result == OUT_OF_MEMORY);
			kernel_assert("a failed wait should not block the thread", test_registry_wait_state(waiter) == THREAD_READY);
			kernel_assert("a failed wait should not register", obj_thread_get_registry_wait(waiter) == NULL);
		}
		kernel_assert("the wait should leak nothing", mem_get_allocd_size(fixture->pool) == pool_used);
	}
	kernel_assert("some allocation should have failed", failed);

	kernel_assert("the wait should work once there is room",
			registry_wait_for(fixture->reg, waiter, "wait-starved") == NO_ERROR);
	test_registry_wait_add(fixture, "wait-starved");
	kernel_assert("the thread should be woken", test_registry_wait_state(waiter) == THREAD_READY);
	test_registry_wait_exit(fixture->user, waiter);
}

static void test_registry_wait_null_args(const registry_wait_fixture_t * const fixture)
{
	const mem_t pool_used = mem_get_allocd_size(fixture->pool);
	object_thread_t * const waiter = test_registry_wait_thread(fixture->user, "nulls");
	const mem_t thread_used = mem_get_allocd_size(fixture->pool);
	kernel_assert("a null registry should be refused",
			registry_wait_for(NULL, waiter, "wait-null") == PARAMETERS_NULL);
	kernel_assert("a null thread should be refused",
			registry_wait_for(fixture->reg, NULL, "wait-null") == PARAMETERS_NULL);
	kernel_assert("a null name should be refused",
			registry_wait_for(fixture->reg, waiter, NULL) == PARAMETERS_NULL);
	kernel_assert("a refused wait should not block the thread", test_registry_wait_state(waiter) == THREAD_READY);
	kernel_assert("a refused wait should not register", obj_thread_get_registry_wait(waiter) == NULL);
	kernel_assert("a refused wait should allocate nothing", mem_get_allocd_size(fixture->pool) == thread_used);

	test_registry_wait_exit(fixture->user, waiter);
	kernel_assert("everything should be freed", mem_get_allocd_size(fixture->pool) == pool_used);
}
