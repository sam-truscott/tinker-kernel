/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "objects/test_object_access.h"

#include "kernel_assert.h"
#include "objects/object_table.h"
#include "objects/obj_pipe.h"
#include "objects/obj_semaphore.h"
#include "objects/obj_shared_mem.h"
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
#define FAKE_OID 5
/* object_number_t is 16 bits so INVALID_OBJECT_ID (-1) can not be compared with */
#define UNSET_OID ((object_number_t)0xFFFFu)
#define REQUESTERS 5

typedef struct access_family_t
{
	process_t * owner;
	process_t * child;
	process_t * grandchild;
	process_t * unrelated;
	process_t * kernel;
} access_family_t;

static object_thread_t * main_thread_object(const process_t * const process)
{
	return obj_cast_thread(obj_get_object(
			process_get_object_table(process),
			thread_get_object_no(process_get_main_thread(process))));
}

static thread_state_t state_of(object_thread_t * const thread)
{
	thread_state_t state = THREAD_NOT_CREATED;
	obj_get_thread_state(thread, &state);
	return state;
}

static void exit_process(
		proc_list_t * const list,
		process_t * const process)
{
	process_thread_exit(process, process_get_main_thread(process));
	process_exit(process);
	proc_delete_proc(list, process);
}

static void delete_pipe(
		const process_t * const process,
		const object_number_t oid)
{
	object_pipe_t * const pipe = obj_cast_pipe(obj_get_object(process_get_object_table(process), oid));
	kernel_assert("pipe should delete", obj_delete_pipe(pipe) == NO_ERROR);
	obj_remove_object(process_get_object_table(process), oid);
}

static void delete_shm(
		const process_t * const process,
		const object_number_t oid)
{
	object_shm_t * const shm = obj_cast_shm(obj_get_object(process_get_object_table(process), oid));
	kernel_assert("shm should delete", obj_delete_shm(shm) == NO_ERROR);
	obj_remove_object(process_get_object_table(process), oid);
}

static void delete_sema(
		const process_t * const process,
		const object_number_t oid)
{
	object_sema_t * const sema = obj_cast_semaphore(obj_get_object(process_get_object_table(process), oid));
	kernel_assert("semaphore should delete", object_delete_semaphore(sema) == NO_ERROR);
	obj_remove_object(process_get_object_table(process), oid);
}

static void test_access_levels(
		registry_t * const reg,
		const access_family_t * const family);

static void test_kernel_owned_private(
		registry_t * const reg,
		const access_family_t * const family);

static void test_unknown_access_rejected(
		registry_t * const reg,
		const access_family_t * const family);

static void test_creator_cycle_is_bounded(
		registry_t * const reg,
		const access_family_t * const family);

static void test_denied_pipe_open(
		registry_t * const reg,
		const access_family_t * const family);

static void test_denied_shm_open(
		registry_t * const reg,
		const access_family_t * const family);

static void test_denied_semaphore_open(
		registry_t * const reg,
		const access_family_t * const family);

static void assert_requesters(
		registry_t * const reg,
		const char * const name,
		const access_family_t * const family,
		const return_t expected[REQUESTERS]);

void test_object_access(void)
{
	char * pool_mem = (char*)mem_alloc(mem_get_default_pool(), SIZE);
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
	const mem_t allocated = mem_get_allocd_size(pool);

	tinker_meminfo_t meminfo;
	util_memset(&meminfo, 0, sizeof(meminfo));
	meminfo.heap_size = 4096;
	meminfo.stack_size = 4096;
	access_family_t family;
	family.kernel = &kproc;
	kernel_assert("owner should be created",
			proc_create_process(list, "owner", "task", NULL, 2, &meminfo, 0, NULL, 0, &family.owner) == NO_ERROR);
	kernel_assert("child should be created",
			proc_create_process(list, "child", "task", NULL, 2, &meminfo, 0, NULL, 0, &family.child) == NO_ERROR);
	kernel_assert("grandchild should be created",
			proc_create_process(list, "grandchild", "task", NULL, 2, &meminfo, 0, NULL, 0, &family.grandchild) == NO_ERROR);
	kernel_assert("unrelated should be created",
			proc_create_process(list, "unrelated", "task", NULL, 2, &meminfo, 0, NULL, 0, &family.unrelated) == NO_ERROR);
	process_set_creator(family.child, family.owner, 0, NULL);
	process_set_creator(family.grandchild, family.child, 0, NULL);

	test_access_levels(reg, &family);
	test_kernel_owned_private(reg, &family);
	test_unknown_access_rejected(reg, &family);
	test_creator_cycle_is_bounded(reg, &family);
	test_denied_pipe_open(reg, &family);
	test_denied_shm_open(reg, &family);
	test_denied_semaphore_open(reg, &family);

	exit_process(list, family.grandchild);
	exit_process(list, family.child);
	exit_process(list, family.owner);
	exit_process(list, family.unrelated);
	kernel_assert("processes should be gone", list_size(list->process_list) == 0);
	kernel_assert("nothing should leak", allocated == mem_get_allocd_size(pool));
	mem_free(mem_get_default_pool(), pool_mem);
}

static void test_access_levels(
		registry_t * const reg,
		const access_family_t * const family)
{
	/* requesters in order: owner, child, grandchild, unrelated, kernel */
	const return_t private_expected[REQUESTERS] =
			{ NO_ERROR, PERMISSION_DENIED, PERMISSION_DENIED, PERMISSION_DENIED, NO_ERROR };
	const return_t family_expected[REQUESTERS] =
			{ NO_ERROR, NO_ERROR, NO_ERROR, PERMISSION_DENIED, NO_ERROR };
	const return_t public_expected[REQUESTERS] =
			{ NO_ERROR, NO_ERROR, NO_ERROR, NO_ERROR, NO_ERROR };

	kernel_assert("private should register",
			regsitery_add(reg, "acc-private", family->owner, FAKE_OID, OBJECT_ACCESS_PRIVATE) == NO_ERROR);
	kernel_assert("family should register",
			regsitery_add(reg, "acc-family", family->owner, FAKE_OID, OBJECT_ACCESS_FAMILY) == NO_ERROR);
	kernel_assert("public should register",
			regsitery_add(reg, "acc-public", family->owner, FAKE_OID, OBJECT_ACCESS_PUBLIC) == NO_ERROR);

	assert_requesters(reg, "acc-private", family, private_expected);
	assert_requesters(reg, "acc-family", family, family_expected);
	assert_requesters(reg, "acc-public", family, public_expected);

	kernel_assert("private should unregister",
			registry_remove(reg, "acc-private", family->owner, FAKE_OID) == NO_ERROR);
	kernel_assert("family should unregister",
			registry_remove(reg, "acc-family", family->owner, FAKE_OID) == NO_ERROR);
	kernel_assert("public should unregister",
			registry_remove(reg, "acc-public", family->owner, FAKE_OID) == NO_ERROR);
}

/* a private kernel object, like the console input pipe, is only for kernel processes */
static void test_kernel_owned_private(
		registry_t * const reg,
		const access_family_t * const family)
{
	process_t * found = NULL;
	object_number_t found_oid = UNSET_OID;
	kernel_assert("kernel entry should register",
			regsitery_add(reg, "acc-kernel", family->kernel, FAKE_OID, OBJECT_ACCESS_PRIVATE) == NO_ERROR);
	kernel_assert("kernel should open its own",
			registry_get(reg, "acc-kernel", family->kernel, &found, &found_oid) == NO_ERROR);
	kernel_assert("owner should be denied",
			registry_get(reg, "acc-kernel", family->owner, &found, &found_oid) == PERMISSION_DENIED);
	kernel_assert("child should be denied",
			registry_get(reg, "acc-kernel", family->child, &found, &found_oid) == PERMISSION_DENIED);
	kernel_assert("unrelated should be denied",
			registry_get(reg, "acc-kernel", family->unrelated, &found, &found_oid) == PERMISSION_DENIED);
	kernel_assert("kernel entry should unregister",
			registry_remove(reg, "acc-kernel", family->kernel, FAKE_OID) == NO_ERROR);
}

static void test_unknown_access_rejected(
		registry_t * const reg,
		const access_family_t * const family)
{
	process_t * const owner = family->owner;
	object_number_t oid = UNSET_OID;
	void * address = NULL;
	process_t * found = NULL;
	kernel_assert("unknown should not register",
			regsitery_add(reg, "acc-unknown", owner, FAKE_OID, OBJECT_ACCESS_UNKNOWN) == PARAMETERS_INVALID);
	kernel_assert("out of range should not register",
			regsitery_add(reg, "acc-unknown", owner, FAKE_OID, (tinker_object_access_t)99) == PARAMETERS_INVALID);
	kernel_assert("unknown pipe should be rejected",
			obj_create_pipe(reg, owner, &oid, "acc-unknown", PIPE_SEND, 4, 1, OBJECT_ACCESS_UNKNOWN)
				== PARAMETERS_INVALID);
	kernel_assert("out of range pipe should be rejected",
			obj_create_pipe(reg, owner, &oid, "acc-unknown", PIPE_SEND, 4, 1, (tinker_object_access_t)99)
				== PARAMETERS_INVALID);
	kernel_assert("unknown shm should be rejected",
			obj_create_shm(reg, owner, &oid, "acc-unknown", MMU_PAGE_SIZE, &address, OBJECT_ACCESS_UNKNOWN)
				== PARAMETERS_INVALID);
	kernel_assert("unknown semaphore should be rejected",
			obj_create_semaphore(reg, owner, &oid, "acc-unknown", 1, OBJECT_ACCESS_UNKNOWN)
				== PARAMETERS_INVALID);
	kernel_assert("nothing should be registered",
			registry_get(reg, "acc-unknown", family->kernel, &found, &oid) == OBJECT_NOT_IN_REGISTRY);
}

/* a corrupt creator loop must end the search rather than hang the kernel */
static void test_creator_cycle_is_bounded(
		registry_t * const reg,
		const access_family_t * const family)
{
	process_t first;
	process_t second;
	util_memset(&first, 0, sizeof(first));
	util_memset(&second, 0, sizeof(second));
	first.parent = &second;
	second.parent = &first;
	process_t * found = NULL;
	object_number_t found_oid = UNSET_OID;
	kernel_assert("family should register",
			regsitery_add(reg, "acc-cycle", family->owner, FAKE_OID, OBJECT_ACCESS_FAMILY) == NO_ERROR);
	kernel_assert("a creator loop without the owner should be denied",
			registry_get(reg, "acc-cycle", &first, &found, &found_oid) == PERMISSION_DENIED);
	kernel_assert("family should unregister",
			registry_remove(reg, "acc-cycle", family->owner, FAKE_OID) == NO_ERROR);
}

static void test_denied_pipe_open(
		registry_t * const reg,
		const access_family_t * const family)
{
	object_thread_t * const unrelated_thread = main_thread_object(family->unrelated);
	object_number_t owner_oid = UNSET_OID;
	object_number_t opened_oid = UNSET_OID;
	kernel_assert("private pipe should be created",
			obj_create_pipe(reg, family->owner, &owner_oid, "acc-pipe", PIPE_SEND, 4, 1, OBJECT_ACCESS_PRIVATE)
				== NO_ERROR);

	kernel_assert("unrelated should be denied",
			obj_open_pipe(reg, family->unrelated, unrelated_thread, &opened_oid, "acc-pipe", PIPE_RECEIVE, 4, 1)
				== PERMISSION_DENIED);
	kernel_assert("a denied open should not wait", state_of(unrelated_thread) != THREAD_WAITING);
	kernel_assert("a denied open should not create a pipe", opened_oid == UNSET_OID);
	kernel_assert("child should be denied a private pipe",
			obj_open_pipe(reg, family->child, main_thread_object(family->child), &opened_oid, "acc-pipe", PIPE_RECEIVE, 4, 1)
				== PERMISSION_DENIED);
	kernel_assert("a denied open should not wait", state_of(main_thread_object(family->child)) != THREAD_WAITING);

	/* a missing name still waits for its creator */
	kernel_assert("a missing pipe should block",
			obj_open_pipe(reg, family->unrelated, unrelated_thread, &opened_oid, "acc-pipe-late", PIPE_RECEIVE, 4, 1)
				== BLOCKED_RETRY);
	kernel_assert("a missing pipe should wait", state_of(unrelated_thread) == THREAD_WAITING);
	object_number_t late_oid = UNSET_OID;
	kernel_assert("late pipe should be created",
			obj_create_pipe(reg, family->owner, &late_oid, "acc-pipe-late", PIPE_SEND, 4, 1, OBJECT_ACCESS_PUBLIC)
				== NO_ERROR);
	kernel_assert("creating the name should wake the waiter", state_of(unrelated_thread) == THREAD_READY);

	/* a family pipe opens for a descendant but not for an unrelated process */
	object_number_t family_oid = UNSET_OID;
	kernel_assert("family pipe should be created",
			obj_create_pipe(reg, family->owner, &family_oid, "acc-pipe-family", PIPE_SEND, 4, 1, OBJECT_ACCESS_FAMILY)
				== NO_ERROR);
	kernel_assert("grandchild should open",
			obj_open_pipe(reg, family->grandchild, main_thread_object(family->grandchild), &opened_oid, "acc-pipe-family", PIPE_RECEIVE, 4, 1)
				== NO_ERROR);
	delete_pipe(family->grandchild, opened_oid);
	kernel_assert("unrelated should be denied a family pipe",
			obj_open_pipe(reg, family->unrelated, unrelated_thread, &opened_oid, "acc-pipe-family", PIPE_RECEIVE, 4, 1)
				== PERMISSION_DENIED);
	kernel_assert("a denied open should not wait", state_of(unrelated_thread) != THREAD_WAITING);

	delete_pipe(family->owner, family_oid);
	delete_pipe(family->owner, late_oid);
	delete_pipe(family->owner, owner_oid);
}

static void test_denied_shm_open(
		registry_t * const reg,
		const access_family_t * const family)
{
	object_number_t owner_oid = UNSET_OID;
	object_number_t opened_oid = UNSET_OID;
	void * owner_address = NULL;
	void * opened_address = NULL;
	kernel_assert("private shm should be created",
			obj_create_shm(reg, family->owner, &owner_oid, "acc-shm", MMU_PAGE_SIZE, &owner_address, OBJECT_ACCESS_PRIVATE)
				== NO_ERROR);
	kernel_assert("unrelated should be denied",
			obj_open_shm(reg, family->unrelated, &opened_oid, "acc-shm", MMU_PAGE_SIZE, &opened_address)
				== PERMISSION_DENIED);
	kernel_assert("child should be denied a private shm",
			obj_open_shm(reg, family->child, &opened_oid, "acc-shm", MMU_PAGE_SIZE, &opened_address)
				== PERMISSION_DENIED);
	kernel_assert("a denied open should map nothing", opened_address == NULL && opened_oid == UNSET_OID);
	delete_shm(family->owner, owner_oid);

	kernel_assert("family shm should be created",
			obj_create_shm(reg, family->owner, &owner_oid, "acc-shm-family", MMU_PAGE_SIZE, &owner_address, OBJECT_ACCESS_FAMILY)
				== NO_ERROR);
	kernel_assert("grandchild should open",
			obj_open_shm(reg, family->grandchild, &opened_oid, "acc-shm-family", MMU_PAGE_SIZE, &opened_address)
				== NO_ERROR);
	opened_address = NULL;
	kernel_assert("unrelated should be denied a family shm",
			obj_open_shm(reg, family->unrelated, &opened_oid, "acc-shm-family", MMU_PAGE_SIZE, &opened_address)
				== PERMISSION_DENIED);
	delete_shm(family->owner, owner_oid);
}

static void test_denied_semaphore_open(
		registry_t * const reg,
		const access_family_t * const family)
{
	object_number_t owner_oid = UNSET_OID;
	object_number_t opened_oid = UNSET_OID;
	kernel_assert("private semaphore should be created",
			obj_create_semaphore(reg, family->owner, &owner_oid, "acc-sema", 1, OBJECT_ACCESS_PRIVATE)
				== NO_ERROR);
	kernel_assert("unrelated should be denied",
			obj_open_semaphore(reg, family->unrelated, &opened_oid, "acc-sema") == PERMISSION_DENIED);
	kernel_assert("child should be denied a private semaphore",
			obj_open_semaphore(reg, family->child, &opened_oid, "acc-sema") == PERMISSION_DENIED);
	kernel_assert("a denied open should link nothing", opened_oid == UNSET_OID);
	delete_sema(family->owner, owner_oid);

	kernel_assert("family semaphore should be created",
			obj_create_semaphore(reg, family->owner, &owner_oid, "acc-sema-family", 1, OBJECT_ACCESS_FAMILY)
				== NO_ERROR);
	kernel_assert("child should open",
			obj_open_semaphore(reg, family->child, &opened_oid, "acc-sema-family") == NO_ERROR);
	kernel_assert("unrelated should be denied a family semaphore",
			obj_open_semaphore(reg, family->unrelated, &opened_oid, "acc-sema-family") == PERMISSION_DENIED);
	delete_sema(family->owner, owner_oid);
}

static void assert_requesters(
		registry_t * const reg,
		const char * const name,
		const access_family_t * const family,
		const return_t expected[REQUESTERS])
{
	const process_t * const requesters[REQUESTERS] =
			{ family->owner, family->child, family->grandchild, family->unrelated, family->kernel };
	for (uint32_t requester_index = 0 ; requester_index < REQUESTERS ; requester_index++)
	{
		process_t * found = NULL;
		object_number_t found_oid = UNSET_OID;
		const return_t result = registry_get(reg, name, requesters[requester_index], &found, &found_oid);
		kernel_assert("requester should get the expected result", result == expected[requester_index]);
		kernel_assert("a granted get should return the owner",
				result != NO_ERROR || (found == family->owner && found_oid == FAKE_OID));
		kernel_assert("a refused get should return nothing",
				result == NO_ERROR || (found == NULL && found_oid == UNSET_OID));
	}
}
