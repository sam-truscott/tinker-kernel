/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "objects/test_named_limit.h"

#include "kernel_assert.h"
#include "objects/object_table.h"
#include "objects/obj_pipe.h"
#include "objects/obj_semaphore.h"
#include "objects/registry.h"
#include "process/process_list.h"
#include "process/process_list_private.h"
#include "process/process_private.h"
#include "process/thread_private.h"
#include "scheduler/scheduler.h"
#include "scheduler/scheduler_private.h"
#include "utils/util_memset.h"

#define SIZE (1024 * 128)
#define FAKE_OID 5
#define NAME_PREFIX_LENGTH 6
#define NAME_LENGTH 16

typedef char test_name_t[NAME_LENGTH];

/* "named-" and the index as two digits */
static void test_named_name(
		test_name_t name,
		const uint32_t index)
{
	const char prefix[NAME_PREFIX_LENGTH + 1] = "named-";
	util_memset(name, 0, sizeof(test_name_t));
	for (uint32_t position = 0 ; position < NAME_PREFIX_LENGTH ; position++)
	{
		name[position] = prefix[position];
	}
	name[NAME_PREFIX_LENGTH] = (char)('0' + ((index / 10) % 10));
	name[NAME_PREFIX_LENGTH + 1] = (char)('0' + (index % 10));
}

static void test_named_fill(
		registry_t * const reg,
		process_t * const process)
{
	test_name_t name;
	for (uint32_t index = 0 ; index < MAX_NAMED_OBJECTS_PER_PROCESS ; index++)
	{
		test_named_name(name, index);
		kernel_assert("an entry within the limit should register",
				regsitery_add(reg, name, process, FAKE_OID, OBJECT_ACCESS_PRIVATE) == NO_ERROR);
	}
}

static void test_named_empty(
		registry_t * const reg,
		process_t * const process)
{
	test_name_t name;
	for (uint32_t index = 0 ; index < MAX_NAMED_OBJECTS_PER_PROCESS ; index++)
	{
		test_named_name(name, index);
		kernel_assert("an entry should unregister", registry_remove(reg, name, process, FAKE_OID) == NO_ERROR);
	}
}

static void test_named_registry_limit(
		registry_t * const reg,
		process_t * const user,
		process_t * const kernel);

static void test_named_object_limit(
		registry_t * const reg,
		process_t * const user,
		process_t * const other);

static void test_named_exit_releases(
		registry_t * const reg,
		proc_list_t * const list,
		tinker_meminfo_t * const meminfo);

void test_named_limit(void)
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
	process_t * other = NULL;
	kernel_assert("user process should be created",
			proc_create_process(list, "user", "task", NULL, 2, &meminfo, 0, NULL, 0, &user) == NO_ERROR);
	kernel_assert("other process should be created",
			proc_create_process(list, "other", "task", NULL, 2, &meminfo, 0, NULL, 0, &other) == NO_ERROR);

	test_named_registry_limit(reg, user, &kproc);
	test_named_object_limit(reg, user, other);
	test_named_exit_releases(reg, list, &meminfo);

	process_thread_exit(other, process_get_main_thread(other));
	process_exit(other);
	proc_delete_proc(list, other);
	process_thread_exit(user, process_get_main_thread(user));
	process_exit(user);
	proc_delete_proc(list, user);
	mem_free(mem_get_default_pool(), pool_mem);
}

static void test_named_registry_limit(
		registry_t * const reg,
		process_t * const user,
		process_t * const kernel)
{
	process_t * found = NULL;
	object_number_t found_oid = FAKE_OID;
	test_named_fill(reg, user);
	kernel_assert("the count should be at the limit", process_get_named_objects(user) == MAX_NAMED_OBJECTS_PER_PROCESS);
	kernel_assert("the 65th entry should be refused",
			regsitery_add(reg, "named-over", user, FAKE_OID, OBJECT_ACCESS_PRIVATE) == OUT_OF_MEMORY);
	kernel_assert("a refused entry should not be registered",
			registry_get(reg, "named-over", user, &found, &found_oid) == OBJECT_NOT_IN_REGISTRY);
	kernel_assert("a refused entry should not count", process_get_named_objects(user) == MAX_NAMED_OBJECTS_PER_PROCESS);
	kernel_assert("a name in use should still say so",
			regsitery_add(reg, "named-00", user, FAKE_OID, OBJECT_ACCESS_PRIVATE) == OBJECT_NAME_EXISTS_IN_REGISTRY);

	kernel_assert("a removal by another process should fail",
			registry_remove(reg, "named-00", kernel, FAKE_OID) == OBJECT_NOT_IN_REGISTRY);
	kernel_assert("a failed removal should not count", process_get_named_objects(user) == MAX_NAMED_OBJECTS_PER_PROCESS);
	kernel_assert("an entry should unregister", registry_remove(reg, "named-00", user, FAKE_OID) == NO_ERROR);
	kernel_assert("a removal should free its count", process_get_named_objects(user) == MAX_NAMED_OBJECTS_PER_PROCESS - 1);
	kernel_assert("a freed count should allow another entry",
			regsitery_add(reg, "named-over", user, FAKE_OID, OBJECT_ACCESS_PRIVATE) == NO_ERROR);
	kernel_assert("the entry should unregister", registry_remove(reg, "named-over", user, FAKE_OID) == NO_ERROR);
	kernel_assert("removing twice should fail", registry_remove(reg, "named-over", user, FAKE_OID) == OBJECT_NOT_IN_REGISTRY);
	kernel_assert("named-00 should register again",
			regsitery_add(reg, "named-00", user, FAKE_OID, OBJECT_ACCESS_PRIVATE) == NO_ERROR);
	test_named_empty(reg, user);
	kernel_assert("the count should be empty", process_get_named_objects(user) == 0);

	/* kernel processes have no limit */
	test_named_fill(reg, kernel);
	kernel_assert("the kernel should go over the limit",
			regsitery_add(reg, "named-over", kernel, FAKE_OID, OBJECT_ACCESS_PRIVATE) == NO_ERROR);
	kernel_assert("the kernel entry should unregister", registry_remove(reg, "named-over", kernel, FAKE_OID) == NO_ERROR);
	test_named_empty(reg, kernel);
}

/* refused creates unwind, and only the owner's delete frees a count */
static void test_named_object_limit(
		registry_t * const reg,
		process_t * const user,
		process_t * const other)
{
	object_table_t * const table = process_get_object_table(user);
	mem_pool_info_t * const pool = process_get_mem_pool(user);
	test_named_fill(reg, user);
	const mem_t pool_used = mem_get_allocd_size(pool);
	object_number_t oid = INVALID_OBJECT_ID;
	kernel_assert("a semaphore over the limit should be refused",
			obj_create_semaphore(reg, user, &oid, "named-sema", 1, OBJECT_ACCESS_PUBLIC) == OUT_OF_MEMORY);
	kernel_assert("a pipe over the limit should be refused",
			obj_create_pipe(reg, user, &oid, "named-pipe", PIPE_SEND, 4, 1, OBJECT_ACCESS_PUBLIC) == OUT_OF_MEMORY);
	kernel_assert("refused objects should free their memory", mem_get_allocd_size(pool) == pool_used);
	test_named_empty(reg, user);

	object_number_t pipe_oid = INVALID_OBJECT_ID;
	kernel_assert("a pipe should be created",
			obj_create_pipe(reg, user, &pipe_oid, "named-pipe", PIPE_SEND, 4, 1, OBJECT_ACCESS_PUBLIC) == NO_ERROR);
	kernel_assert("a duplicate pipe should be refused",
			obj_create_pipe(reg, user, &oid, "named-pipe", PIPE_SEND, 4, 1, OBJECT_ACCESS_PUBLIC)
				== OBJECT_NAME_EXISTS_IN_REGISTRY);
	kernel_assert("a refused duplicate should not count", process_get_named_objects(user) == 1);

	object_number_t opened_oid = INVALID_OBJECT_ID;
	object_thread_t * const other_thread = obj_cast_thread(obj_get_object(
			process_get_object_table(other),
			thread_get_object_no(process_get_main_thread(other))));
	kernel_assert("another process should open the pipe",
			obj_open_pipe(reg, other, other_thread, &opened_oid, "named-pipe", PIPE_RECEIVE, 4, 1) == NO_ERROR);
	kernel_assert("opening should not count", process_get_named_objects(other) == 0);
	kernel_assert("the opened pipe should delete",
			obj_delete_pipe(obj_cast_pipe(obj_get_object(process_get_object_table(other), opened_oid))) == NO_ERROR);
	obj_remove_object(process_get_object_table(other), opened_oid);
	kernel_assert("closing an opened pipe should not free the owner's count", process_get_named_objects(user) == 1);

	kernel_assert("the pipe should delete",
			obj_delete_pipe(obj_cast_pipe(obj_get_object(table, pipe_oid))) == NO_ERROR);
	obj_remove_object(table, pipe_oid);
	kernel_assert("deleting the pipe should free its count", process_get_named_objects(user) == 0);
}

/* exiting removes every entry the process owned, so its names can be used again */
static void test_named_exit_releases(
		registry_t * const reg,
		proc_list_t * const list,
		tinker_meminfo_t * const meminfo)
{
	process_t * exiting = NULL;
	kernel_assert("the exiting process should be created",
			proc_create_process(list, "exiting", "task", NULL, 2, meminfo, 0, NULL, 0, &exiting) == NO_ERROR);
	object_number_t oid = INVALID_OBJECT_ID;
	kernel_assert("a semaphore should be created",
			obj_create_semaphore(reg, exiting, &oid, "named-exit-sema", 1, OBJECT_ACCESS_PUBLIC) == NO_ERROR);
	kernel_assert("a pipe should be created",
			obj_create_pipe(reg, exiting, &oid, "named-exit-pipe", PIPE_SEND, 4, 1, OBJECT_ACCESS_PUBLIC) == NO_ERROR);
	kernel_assert("both should count", process_get_named_objects(exiting) == 2);

	process_thread_exit(exiting, process_get_main_thread(exiting));
	process_exit(exiting);
	proc_delete_proc(list, exiting);

	process_t kernel;
	util_memset(&kernel, 0, sizeof(kernel));
	kernel.kernel_process = true;
	process_t * found = NULL;
	kernel_assert("the semaphore's name should be gone",
			registry_get(reg, "named-exit-sema", &kernel, &found, &oid) == OBJECT_NOT_IN_REGISTRY);
	kernel_assert("the pipe's name should be gone",
			registry_get(reg, "named-exit-pipe", &kernel, &found, &oid) == OBJECT_NOT_IN_REGISTRY);
}
