/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "objects/test_semaphore.h"

#include "kernel_assert.h"
#include "objects/object_table.h"
#include "objects/obj_semaphore.h"
#include "objects/obj_thread.h"
#include "objects/registry.h"
#include "process/process_list.h"
#include "process/process_list_private.h"
#include "process/process_private.h"
#include "process/thread_private.h"
#include "scheduler/scheduler.h"
#include "scheduler/scheduler_private.h"
#include "utils/collections/unbounded_queue.h"
#include "utils/util_memset.h"

#define SIZE (1024 * 128)
#define STACK 4096
#define LOW 2
#define MID 3
#define HIGH 5

typedef struct sema_handle_t
{
	process_t * process;
	object_number_t oid;
} sema_handle_t;

static object_thread_t * thread_object(const thread_t * const thread)
{
	return obj_cast_thread(obj_get_object(
			process_get_object_table(thread_get_parent(thread)),
			thread_get_object_no(thread)));
}

static object_thread_t * main_thread(const process_t * const process)
{
	return thread_object(process_get_main_thread(process));
}

static object_sema_t * sema_object(const sema_handle_t * const handle)
{
	return obj_cast_semaphore(obj_get_object(process_get_object_table(handle->process), handle->oid));
}

static thread_state_t state_of(object_thread_t * const thread)
{
	thread_state_t state = THREAD_NOT_CREATED;
	obj_get_thread_state(thread, &state);
	return state;
}

static bool_t is_scheduled_at(
		const scheduler_t * const sch,
		object_thread_t * const thread,
		const priority_t priority)
{
	const thread_t * const target = obj_get_thread(thread);
	const thread_t * queued = ready_queue_front(&sch->ready, priority);
	const uint32_t size = ready_queue_size(&sch->ready, priority);
	for (uint32_t position = 0 ; queued && position < size ; position++)
	{
		if (queued == target)
		{
			return true;
		}
		queued = queued->ready_next;
	}
	return false;
}

static void delete_sema(const sema_handle_t * const handle)
{
	kernel_assert("semaphore should delete", object_delete_semaphore(sema_object(handle)) == NO_ERROR);
	obj_remove_object(process_get_object_table(handle->process), handle->oid);
}

static void exit_process(
		proc_list_t * const list,
		process_t * const process)
{
	process_thread_exit(process, process_get_main_thread(process));
	process_exit(process);
	proc_delete_proc(list, process);
}

static object_thread_t * new_thread(
		process_t * const process,
		const char * const name,
		const priority_t priority);

static void exit_thread(object_thread_t * const thread);

static void create_sema(
		registry_t * const reg,
		process_t * const process,
		const char * const name,
		sema_handle_t * const handle);

static void open_sema(
		registry_t * const reg,
		process_t * const process,
		const char * const name,
		sema_handle_t * const handle);

static void test_holder_exits(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process);

static void test_inherit_without_waking(
		registry_t * const reg,
		const scheduler_t * const sch,
		process_t * const owner_process,
		process_t * const user_process);

static void test_owner_deleted(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process);

static void test_holder_process_exits(
		registry_t * const reg,
		proc_list_t * const list,
		process_t * const owner_process,
		tinker_meminfo_t * const meminfo);

void test_semaphore(void)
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
	meminfo.stack_size = STACK;
	process_t * owner_process = NULL;
	process_t * user_process = NULL;
	kernel_assert("owner should be created",
			proc_create_process(list, "owner", "task", NULL, LOW, &meminfo, 0, NULL, 0, &owner_process) == NO_ERROR);
	kernel_assert("user should be created",
			proc_create_process(list, "user", "task", NULL, LOW, &meminfo, 0, NULL, 0, &user_process) == NO_ERROR);
	/* their main threads stay LOW, but the tests add threads up to HIGH */
	process_set_max_priority(owner_process, HIGH);
	process_set_max_priority(user_process, HIGH);

	test_holder_exits(reg, owner_process, user_process);
	test_inherit_without_waking(reg, sch, owner_process, user_process);
	test_owner_deleted(reg, owner_process, user_process);
	test_holder_process_exits(reg, list, owner_process, &meminfo);

	exit_process(list, user_process);
	exit_process(list, owner_process);
	kernel_assert("processes should be gone", list_size(list->process_list) == 0);
	kernel_assert("nothing should leak", allocated == mem_get_allocd_size(pool));
	mem_free(mem_get_default_pool(), pool_mem);
}

static object_thread_t * new_thread(
		process_t * const process,
		const char * const name,
		const priority_t priority)
{
	thread_t * thread = NULL;
	kernel_assert("thread should be created",
			proc_create_thread(process, name, NULL, priority, STACK, 0, NULL, &thread) == NO_ERROR);
	object_thread_t * const object = thread_object(thread);
	kernel_assert("thread object should exist", object != NULL);
	return object;
}

/* what obj_process_thread_exit does, without exiting the process after its last thread */
static void exit_thread(object_thread_t * const thread)
{
	thread_t * const t = obj_get_thread(thread);
	process_t * const process = thread_get_parent(t);
	const object_number_t oid = obj_thread_get_oid(thread);
	process_thread_exit(process, t);
	obj_remove_object(process_get_object_table(process), oid);
	obj_exit_thread(thread);
}

static void create_sema(
		registry_t * const reg,
		process_t * const process,
		const char * const name,
		sema_handle_t * const handle)
{
	handle->process = process;
	handle->oid = INVALID_OBJECT_ID;
	kernel_assert("semaphore should be created",
			obj_create_semaphore(reg, process, &handle->oid, name, 1, OBJECT_ACCESS_PUBLIC) == NO_ERROR);
	kernel_assert("semaphore should be in the table", sema_object(handle) != NULL);
}

static void open_sema(
		registry_t * const reg,
		process_t * const process,
		const char * const name,
		sema_handle_t * const handle)
{
	handle->process = process;
	handle->oid = INVALID_OBJECT_ID;
	kernel_assert("semaphore should open", obj_open_semaphore(reg, process, &handle->oid, name) == NO_ERROR);
	kernel_assert("link should be in the table", sema_object(handle) != NULL);
}

/* the old queues kept exited threads, and only a thread that was never given the count could release it */
static void test_holder_exits(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process)
{
	sema_handle_t owner;
	sema_handle_t link;
	create_sema(reg, owner_process, "sema-holder", &owner);
	open_sema(reg, user_process, "sema-holder", &link);
	object_thread_t * const owner_main = main_thread(owner_process);
	object_thread_t * const holder = new_thread(user_process, "holder", LOW);
	object_thread_t * const waiter = new_thread(user_process, "waiter", LOW);

	kernel_assert("holder should get it", obj_get_semaphore(holder, sema_object(&link)) == NO_ERROR);
	kernel_assert("waiter should block", obj_get_semaphore(waiter, sema_object(&link)) == NO_ERROR);
	kernel_assert("waiter should wait", state_of(waiter) == THREAD_WAITING);
	kernel_assert("only the holder should be counted",
			obj_get_sema_alloc(sema_object(&owner)) == 1 && obj_get_sema_count(sema_object(&owner)) == 0);
	kernel_assert("a thread that doesn't hold it can't release it",
			obj_release_semaphore(owner_main, sema_object(&owner)) == OBJECT_IN_INVALID_STATE);
	kernel_assert("nothing should be released", obj_get_sema_count(sema_object(&owner)) == 0);
	kernel_assert("waiter should still wait", state_of(waiter) == THREAD_WAITING);

	exit_thread(holder);
	kernel_assert("waiter should be handed it", state_of(waiter) == THREAD_READY);
	kernel_assert("waiter should hold it",
			obj_get_sema_alloc(sema_object(&owner)) == 1 && obj_get_sema_count(sema_object(&owner)) == 0);

	/* the first holder is now the waiter, not the exited thread */
	kernel_assert("owner should block", obj_get_semaphore(owner_main, sema_object(&owner)) == NO_ERROR);
	kernel_assert("owner should wait", state_of(owner_main) == THREAD_WAITING);
	exit_thread(waiter);
	kernel_assert("owner should be handed it", state_of(owner_main) == THREAD_READY);
	kernel_assert("owner should release it", obj_release_semaphore(owner_main, sema_object(&owner)) == NO_ERROR);
	kernel_assert("it should be free",
			obj_get_sema_alloc(sema_object(&owner)) == 0 && obj_get_sema_count(sema_object(&owner)) == 1);

	/* a waiter that exits is never handed it */
	object_thread_t * const quitter = new_thread(user_process, "quitter", LOW);
	kernel_assert("owner should get it", obj_get_semaphore(owner_main, sema_object(&owner)) == NO_ERROR);
	kernel_assert("quitter should block", obj_get_semaphore(quitter, sema_object(&link)) == NO_ERROR);
	exit_thread(quitter);
	kernel_assert("owner should release it", obj_release_semaphore(owner_main, sema_object(&owner)) == NO_ERROR);
	kernel_assert("it should be free again",
			obj_get_sema_alloc(sema_object(&owner)) == 0 && obj_get_sema_count(sema_object(&owner)) == 1);

	delete_sema(&link);
	delete_sema(&owner);
}

/*
 * Boosting a holder blocked on something else used to make it runnable.
 * Each thread is created just before it runs, so like a real caller it's the highest priority one.
 */
static void test_inherit_without_waking(
		registry_t * const reg,
		const scheduler_t * const sch,
		process_t * const owner_process,
		process_t * const user_process)
{
	sema_handle_t owner;
	sema_handle_t link;
	create_sema(reg, owner_process, "sema-inherit", &owner);
	open_sema(reg, user_process, "sema-inherit", &link);
	object_thread_t * const low = new_thread(owner_process, "low", LOW);
	kernel_assert("low should get it", obj_get_semaphore(low, sema_object(&owner)) == NO_ERROR);
	/* as if it were sleeping or receiving from a pipe */
	obj_set_thread_waiting(low, NULL);
	object_thread_t * const mid = new_thread(user_process, "mid", MID);
	kernel_assert("mid should block", obj_get_semaphore(mid, sema_object(&link)) == NO_ERROR);
	object_thread_t * const high = new_thread(user_process, "high", HIGH);
	kernel_assert("high should block", obj_get_semaphore(high, sema_object(&link)) == NO_ERROR);
	kernel_assert("low should inherit high's priority", obj_get_thread_priority_ex(low) == HIGH);
	kernel_assert("low should still wait", state_of(low) == THREAD_WAITING);
	kernel_assert("low shouldn't be runnable",
			!is_scheduled_at(sch, low, HIGH) && !is_scheduled_at(sch, low, MID) && !is_scheduled_at(sch, low, LOW));

	/* its sleep ends */
	obj_set_thread_ready(low);
	kernel_assert("low should run at high's priority", is_scheduled_at(sch, low, HIGH));
	kernel_assert("low should release it", obj_release_semaphore(low, sema_object(&owner)) == NO_ERROR);
	kernel_assert("low should get its own priority back, not mid's", obj_get_thread_priority_ex(low) == LOW);
	kernel_assert("low should be back in its own queue", is_scheduled_at(sch, low, LOW) && !is_scheduled_at(sch, low, HIGH));
	kernel_assert("mid should be handed it", state_of(mid) == THREAD_READY && state_of(high) == THREAD_WAITING);
	kernel_assert("mid should inherit high's priority", obj_get_thread_priority_ex(mid) == HIGH);
	kernel_assert("mid should release it", obj_release_semaphore(mid, sema_object(&link)) == NO_ERROR);
	kernel_assert("mid should get its own priority back", obj_get_thread_priority_ex(mid) == MID);
	kernel_assert("high should be handed it", state_of(high) == THREAD_READY);
	kernel_assert("high should release it", obj_release_semaphore(high, sema_object(&link)) == NO_ERROR);

	exit_thread(high);
	exit_thread(mid);
	exit_thread(low);
	delete_sema(&owner);
	kernel_assert("link should go with its owner", sema_object(&link) == NULL);
}

/* links outlived their owner, and anything blocked on it waited forever */
static void test_owner_deleted(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process)
{
	sema_handle_t owner;
	sema_handle_t link;
	sema_handle_t closed;
	create_sema(reg, owner_process, "sema-deleted", &owner);
	open_sema(reg, user_process, "sema-deleted", &link);
	open_sema(reg, user_process, "sema-deleted", &closed);
	delete_sema(&closed);
	object_thread_t * const owner_main = main_thread(owner_process);
	object_thread_t * const holder = new_thread(user_process, "holder", LOW);
	object_thread_t * const waiter = new_thread(user_process, "waiter", LOW);

	kernel_assert("holder should get it", obj_get_semaphore(holder, sema_object(&link)) == NO_ERROR);
	kernel_assert("waiter should block", obj_get_semaphore(waiter, sema_object(&link)) == NO_ERROR);
	kernel_assert("owner should block", obj_get_semaphore(owner_main, sema_object(&owner)) == NO_ERROR);
	delete_sema(&owner);

	kernel_assert("waiter should be woken", state_of(waiter) == THREAD_READY);
	kernel_assert("owner should be woken", state_of(owner_main) == THREAD_READY);
	kernel_assert("link should be gone from its process", sema_object(&link) == NULL);
	kernel_assert("get on the link should fail", obj_get_semaphore(holder, sema_object(&link)) != NO_ERROR);
	kernel_assert("release on the link should fail", obj_release_semaphore(holder, sema_object(&link)) != NO_ERROR);
	kernel_assert("holder should hold nothing", obj_thread_held_count(holder) == 0);
	kernel_assert("name should be gone", obj_open_semaphore(reg, user_process, &link.oid, "sema-deleted") == OBJECT_NOT_IN_REGISTRY);
	exit_thread(holder);
	exit_thread(waiter);
}

/* the holder's process exits, taking its private pool with the thread objects in it */
static void test_holder_process_exits(
		registry_t * const reg,
		proc_list_t * const list,
		process_t * const owner_process,
		tinker_meminfo_t * const meminfo)
{
	process_t * exiting = NULL;
	kernel_assert("exiting process should be created",
			proc_create_process(list, "exiting", "task", NULL, LOW, meminfo, 0, NULL, 0, &exiting) == NO_ERROR);
	sema_handle_t owner;
	sema_handle_t link;
	create_sema(reg, owner_process, "sema-exit", &owner);
	open_sema(reg, exiting, "sema-exit", &link);
	object_thread_t * const owner_main = main_thread(owner_process);
	object_thread_t * const waiter = new_thread(exiting, "waiter", LOW);

	kernel_assert("exiting should get it", obj_get_semaphore(main_thread(exiting), sema_object(&link)) == NO_ERROR);
	kernel_assert("its waiter should block", obj_get_semaphore(waiter, sema_object(&link)) == NO_ERROR);
	kernel_assert("owner should block", obj_get_semaphore(owner_main, sema_object(&owner)) == NO_ERROR);
	exit_process(list, exiting);

	kernel_assert("owner should be handed it", state_of(owner_main) == THREAD_READY);
	kernel_assert("owner should hold it",
			obj_get_sema_alloc(sema_object(&owner)) == 1 && obj_get_sema_count(sema_object(&owner)) == 0);
	kernel_assert("owner should release it", obj_release_semaphore(owner_main, sema_object(&owner)) == NO_ERROR);
	delete_sema(&owner);
}
