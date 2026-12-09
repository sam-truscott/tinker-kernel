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
#include "objects/thread_wait_queue.h"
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
#define MANY_HOLDERS 4
#define MANY_EACH (MAX_SEMAPHORE_COUNT / MANY_HOLDERS)
#define MANY_LINKS 8
#define FIXTURE_WAITERS 3

static_assert(MAX_SEMAPHORE_COUNT % MANY_HOLDERS == 0, "the holders must share the counts evenly");
static_assert(MAX_HELD_SEMAPHORES % 2 == 0, "the held limit is built from two halves");
static_assert(MAX_HELD_SEMAPHORES / 2 <= MAX_SEMAPHORE_COUNT, "half the held limit must fit in one semaphore");
static_assert(MAX_HELD_SEMAPHORES >= 2, "the held limit tests need room for two");

typedef struct sema_handle_t
{
	process_t * process;
	object_number_t oid;
} sema_handle_t;

/* an owner and a link to it, a holder in the owner's process and up to FIXTURE_WAITERS threads in the link's process */
typedef struct sema_fixture_t
{
	sema_handle_t owner;
	sema_handle_t link;
	object_thread_t * holder;
	object_thread_t * waiters[FIXTURE_WAITERS];
} sema_fixture_t;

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

static void fixture_setup(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process,
		const char * const name,
		const uint32_t waiters,
		sema_fixture_t * const fixture);

static void fixture_teardown(const sema_fixture_t * const fixture);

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

static void test_wait_queue(process_t * const process);

static void test_waiters_in_order(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process);

static void test_waiter_exits_in_queue(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process);

static void test_owner_deleted_wakes_all(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process);

static void test_double_wait_refused(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process);

static void test_wake_unlinks_waiter(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process);

static void create_counted_sema(
		registry_t * const reg,
		process_t * const process,
		const char * const name,
		const uint32_t count,
		sema_handle_t * const handle);

static void take_counts(
		object_thread_t * const thread,
		const sema_handle_t * const handle,
		const uint32_t counts);

static void test_semaphore_count_limit(
		registry_t * const reg,
		process_t * const owner_process);

static void test_holders_keep_order(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process);

static void test_many_holders(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process);

static void test_held_limit(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process);

static void test_waiter_reaches_held_limit(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process);

static void test_hold_paths_do_not_allocate(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process);

static void test_exit_releases_every_hold(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process);

static void test_held_array(
		registry_t * const reg,
		process_t * const owner_process);

static void test_owner_deleted_double_hold(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process);

static void test_many_links(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process);

static void test_queued_waiter_exits_holding(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process);

static void test_owner_process_exits(
		registry_t * const reg,
		proc_list_t * const list,
		process_t * const owner_process,
		process_t * const user_process,
		tinker_meminfo_t * const meminfo);

static void test_release_by_non_holder(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process);

static void test_second_holder_releases(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process);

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
	test_wait_queue(user_process);
	test_waiters_in_order(reg, owner_process, user_process);
	test_waiter_exits_in_queue(reg, owner_process, user_process);
	test_owner_deleted_wakes_all(reg, owner_process, user_process);
	test_double_wait_refused(reg, owner_process, user_process);
	test_wake_unlinks_waiter(reg, owner_process, user_process);
	test_semaphore_count_limit(reg, owner_process);
	test_holders_keep_order(reg, owner_process, user_process);
	test_many_holders(reg, owner_process, user_process);
	test_held_limit(reg, owner_process, user_process);
	test_waiter_reaches_held_limit(reg, owner_process, user_process);
	test_hold_paths_do_not_allocate(reg, owner_process, user_process);
	test_exit_releases_every_hold(reg, owner_process, user_process);
	test_held_array(reg, owner_process);
	test_owner_deleted_double_hold(reg, owner_process, user_process);
	test_many_links(reg, owner_process, user_process);
	test_queued_waiter_exits_holding(reg, owner_process, user_process);
	test_owner_process_exits(reg, list, owner_process, user_process, &meminfo);
	test_release_by_non_holder(reg, owner_process, user_process);
	test_second_holder_releases(reg, owner_process, user_process);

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
	thread_t * const exiting = obj_get_thread(thread);
	process_t * const process = thread_get_parent(exiting);
	const object_number_t oid = obj_thread_get_oid(thread);
	process_thread_exit(process, exiting);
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

static void fixture_setup(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process,
		const char * const name,
		const uint32_t waiters,
		sema_fixture_t * const fixture)
{
	static const char * const waiter_names[FIXTURE_WAITERS] = { "fixture-first", "fixture-second", "fixture-third" };
	kernel_assert("a fixture has room for its waiters", waiters <= FIXTURE_WAITERS);
	create_sema(reg, owner_process, name, &fixture->owner);
	open_sema(reg, user_process, name, &fixture->link);
	fixture->holder = new_thread(owner_process, "fixture-holder", LOW);
	for (uint32_t index = 0 ; index < FIXTURE_WAITERS ; index++)
	{
		fixture->waiters[index] = (index < waiters) ? new_thread(user_process, waiter_names[index], LOW) : NULL;
	}
}

/* the last waiter goes first, and a waiter the test already exited (or an owner it already deleted) is left alone */
static void fixture_teardown(const sema_fixture_t * const fixture)
{
	for (uint32_t index = FIXTURE_WAITERS ; index > 0 ; index--)
	{
		if (fixture->waiters[index - 1])
		{
			exit_thread(fixture->waiters[index - 1]);
		}
	}
	exit_thread(fixture->holder);
	if (sema_object(&fixture->link))
	{
		delete_sema(&fixture->link);
	}
	if (sema_object(&fixture->owner))
	{
		delete_sema(&fixture->owner);
	}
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
	object_thread_t * const holder = new_thread(user_process, "exits-holder", LOW);
	object_thread_t * const waiter = new_thread(user_process, "exits-waiter", LOW);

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
	object_thread_t * const quitter = new_thread(user_process, "exits-quitter", LOW);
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
	object_thread_t * const low = new_thread(owner_process, "inherit-low", LOW);
	kernel_assert("low should get it", obj_get_semaphore(low, sema_object(&owner)) == NO_ERROR);
	/* as if it were sleeping or receiving from a pipe */
	obj_set_thread_waiting(low, NULL);
	object_thread_t * const mid = new_thread(user_process, "inherit-mid", MID);
	kernel_assert("mid should block", obj_get_semaphore(mid, sema_object(&link)) == NO_ERROR);
	object_thread_t * const high = new_thread(user_process, "inherit-high", HIGH);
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
	object_thread_t * const holder = new_thread(user_process, "deleted-holder", LOW);
	object_thread_t * const waiter = new_thread(user_process, "deleted-waiter", LOW);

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
	object_thread_t * const waiter = new_thread(exiting, "process-exit-waiter", LOW);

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

static void test_wait_queue(process_t * const process)
{
	thread_wait_queue_t queue;
	thread_wait_queue_t other;
	thread_wait_queue_initialise(&queue);
	thread_wait_queue_initialise(&other);
	object_thread_t * const first = new_thread(process, "queue-first", LOW);
	object_thread_t * const second = new_thread(process, "queue-second", LOW);
	object_thread_t * const third = new_thread(process, "queue-third", LOW);

	kernel_assert("an empty queue has no front", thread_wait_queue_front(&queue) == NULL);
	kernel_assert("an empty queue pops nothing", thread_wait_queue_pop_front(&queue) == NULL);
	kernel_assert("push first", thread_wait_queue_push(&queue, first));
	kernel_assert("push second", thread_wait_queue_push(&queue, second));
	kernel_assert("push third", thread_wait_queue_push(&queue, third));
	kernel_assert("three are queued", thread_wait_queue_size(&queue) == 3);
	kernel_assert("first in is the front", thread_wait_queue_front(&queue) == first);
	kernel_assert("a queued thread can not be pushed again", !thread_wait_queue_push(&queue, first));
	kernel_assert("a queued thread can not join another queue", !thread_wait_queue_push(&other, second));
	kernel_assert("refused pushes should leave the queue as it was", thread_wait_queue_size(&queue) == 3);
	kernel_assert("refused pushes should leave the other queue empty", thread_wait_queue_size(&other) == 0);
	kernel_assert("queue contains second", thread_wait_queue_contains(&queue, second));
	kernel_assert("other does not contain second", !thread_wait_queue_contains(&other, second));
	kernel_assert("second can not be removed from another queue", !thread_wait_queue_remove(&other, second));
	kernel_assert("second is still queued", thread_wait_queue_is_queued(second));
	kernel_assert("a refused remove should leave the queue as it was", thread_wait_queue_size(&queue) == 3);

	kernel_assert("remove from the middle", thread_wait_queue_remove(&queue, second));
	kernel_assert("a removed thread is not queued", !thread_wait_queue_is_queued(second));
	kernel_assert("a removed thread is not in the queue", !thread_wait_queue_contains(&queue, second));
	kernel_assert("a removed thread can not be removed again", !thread_wait_queue_remove(&queue, second));
	kernel_assert("two are left", thread_wait_queue_size(&queue) == 2);
	kernel_assert("first is popped first", thread_wait_queue_pop_front(&queue) == first);
	kernel_assert("third is now the front", thread_wait_queue_front(&queue) == third);
	kernel_assert("a popped thread is not queued", !thread_wait_queue_is_queued(first));
	kernel_assert("third is popped last", thread_wait_queue_pop_front(&queue) == third);
	kernel_assert("the queue has no size", thread_wait_queue_size(&queue) == 0);
	kernel_assert("the queue has no front", thread_wait_queue_front(&queue) == NULL);

	kernel_assert("a thread can be pushed again after leaving", thread_wait_queue_push(&other, first));
	kernel_assert("a thread can be detached from its queue", thread_wait_queue_detach(first));
	kernel_assert("a thread that is not queued can not be detached", !thread_wait_queue_detach(first));
	kernel_assert("detaching empties the queue", thread_wait_queue_size(&other) == 0);
	kernel_assert("detaching leaves no front", thread_wait_queue_front(&other) == NULL);
	kernel_assert("push after detach", thread_wait_queue_push(&other, third));
	kernel_assert("push last", thread_wait_queue_push(&other, first));
	kernel_assert("remove the tail", thread_wait_queue_remove(&other, first));
	kernel_assert("the head is the tail now", thread_wait_queue_front(&other) == third);
	kernel_assert("one is left after removing the tail", thread_wait_queue_size(&other) == 1);
	kernel_assert("remove the head", thread_wait_queue_remove(&other, third));
	kernel_assert("push rejects a NULL queue", !thread_wait_queue_push(NULL, first));
	kernel_assert("push rejects a NULL thread", !thread_wait_queue_push(&other, NULL));
	kernel_assert("detach rejects a NULL thread", !thread_wait_queue_detach(NULL));
	kernel_assert("a NULL thread is not queued", !thread_wait_queue_is_queued(NULL));

	exit_thread(third);
	exit_thread(second);
	exit_thread(first);
}

static void test_waiters_in_order(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process)
{
	sema_fixture_t fixture;
	fixture_setup(reg, owner_process, user_process, "sema-fifo", 3, &fixture);
	object_thread_t * const first = fixture.waiters[0];
	object_thread_t * const second = fixture.waiters[1];
	object_thread_t * const third = fixture.waiters[2];

	take_counts(fixture.holder, &fixture.owner, 1);
	kernel_assert("fifo first should block", obj_get_semaphore(first, sema_object(&fixture.link)) == NO_ERROR);
	kernel_assert("fifo second should block", obj_get_semaphore(second, sema_object(&fixture.owner)) == NO_ERROR);
	kernel_assert("fifo third should block", obj_get_semaphore(third, sema_object(&fixture.link)) == NO_ERROR);
	kernel_assert("fifo first should wait", state_of(first) == THREAD_WAITING);
	kernel_assert("fifo second should wait", state_of(second) == THREAD_WAITING);
	kernel_assert("fifo third should wait", state_of(third) == THREAD_WAITING);

	kernel_assert("fifo holder should release it", obj_release_semaphore(fixture.holder, sema_object(&fixture.owner)) == NO_ERROR);
	kernel_assert("first should be handed it first", state_of(first) == THREAD_READY);
	kernel_assert("second should still wait for the first", state_of(second) == THREAD_WAITING);
	kernel_assert("third should still wait for the first", state_of(third) == THREAD_WAITING);
	kernel_assert("fifo first should release it", obj_release_semaphore(first, sema_object(&fixture.link)) == NO_ERROR);
	kernel_assert("second should be handed it second", state_of(second) == THREAD_READY);
	kernel_assert("third should still wait for the second", state_of(third) == THREAD_WAITING);
	kernel_assert("fifo second should release it", obj_release_semaphore(second, sema_object(&fixture.owner)) == NO_ERROR);
	kernel_assert("third should be handed it last", state_of(third) == THREAD_READY);
	kernel_assert("third should hold it", obj_get_sema_alloc(sema_object(&fixture.owner)) == 1);
	kernel_assert("third should hold the only count", obj_get_sema_count(sema_object(&fixture.owner)) == 0);
	kernel_assert("fifo third should release it", obj_release_semaphore(third, sema_object(&fixture.link)) == NO_ERROR);
	kernel_assert("fifo semaphore should have none held", obj_get_sema_alloc(sema_object(&fixture.owner)) == 0);
	kernel_assert("fifo semaphore should be free", obj_get_sema_count(sema_object(&fixture.owner)) == 1);

	fixture_teardown(&fixture);
}

/* the exiting thread is taken off the queue before it is freed, so the next hand over can not reach it */
static void test_waiter_exits_in_queue(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process)
{
	sema_fixture_t fixture;
	fixture_setup(reg, owner_process, user_process, "sema-queue-exit", 3, &fixture);
	object_thread_t * const first = fixture.waiters[0];
	object_thread_t * const middle = fixture.waiters[1];
	object_thread_t * const last = fixture.waiters[2];

	take_counts(fixture.holder, &fixture.owner, 1);
	kernel_assert("exit first should block", obj_get_semaphore(first, sema_object(&fixture.link)) == NO_ERROR);
	kernel_assert("exit middle should block", obj_get_semaphore(middle, sema_object(&fixture.link)) == NO_ERROR);
	kernel_assert("exit last should block", obj_get_semaphore(last, sema_object(&fixture.link)) == NO_ERROR);
	obj_semaphore_thread_exit(middle);
	kernel_assert("a thread that exits should be off the queue", !thread_wait_queue_is_queued(middle));
	exit_thread(middle);
	fixture.waiters[1] = NULL;

	kernel_assert("exit holder should release it", obj_release_semaphore(fixture.holder, sema_object(&fixture.owner)) == NO_ERROR);
	kernel_assert("exit first should be handed it", state_of(first) == THREAD_READY);
	kernel_assert("exit last should still wait for the first", state_of(last) == THREAD_WAITING);
	kernel_assert("exit first should release it", obj_release_semaphore(first, sema_object(&fixture.link)) == NO_ERROR);
	kernel_assert("the next release should skip the thread that exited", state_of(last) == THREAD_READY);
	kernel_assert("exit last should hold it", obj_get_sema_alloc(sema_object(&fixture.owner)) == 1);
	kernel_assert("exit last should hold the only count", obj_get_sema_count(sema_object(&fixture.owner)) == 0);
	kernel_assert("exit last should release it", obj_release_semaphore(last, sema_object(&fixture.link)) == NO_ERROR);
	kernel_assert("exit semaphore should have none held", obj_get_sema_alloc(sema_object(&fixture.owner)) == 0);
	kernel_assert("exit semaphore should be free", obj_get_sema_count(sema_object(&fixture.owner)) == 1);

	fixture_teardown(&fixture);
}

static void test_owner_deleted_wakes_all(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process)
{
	sema_fixture_t fixture;
	fixture_setup(reg, owner_process, user_process, "sema-wake-all", 3, &fixture);
	object_thread_t * const first = fixture.waiters[0];
	object_thread_t * const second = fixture.waiters[1];
	object_thread_t * const third = fixture.waiters[2];

	take_counts(fixture.holder, &fixture.owner, 1);
	kernel_assert("wake first should block", obj_get_semaphore(first, sema_object(&fixture.link)) == NO_ERROR);
	kernel_assert("wake second should block", obj_get_semaphore(second, sema_object(&fixture.owner)) == NO_ERROR);
	kernel_assert("wake third should block", obj_get_semaphore(third, sema_object(&fixture.link)) == NO_ERROR);
	delete_sema(&fixture.owner);

	kernel_assert("deleting should wake the first", state_of(first) == THREAD_READY);
	kernel_assert("deleting should wake the second", state_of(second) == THREAD_READY);
	kernel_assert("deleting should wake the third", state_of(third) == THREAD_READY);
	kernel_assert("the woken first should be off the queue", !thread_wait_queue_is_queued(first));
	kernel_assert("the woken second should be off the queue", !thread_wait_queue_is_queued(second));
	kernel_assert("the woken third should be off the queue", !thread_wait_queue_is_queued(third));
	kernel_assert("the woken first should hold nothing", obj_thread_held_count(first) == 0);
	kernel_assert("the woken second should hold nothing", obj_thread_held_count(second) == 0);
	kernel_assert("the woken third should hold nothing", obj_thread_held_count(third) == 0);
	kernel_assert("wake holder should hold nothing", obj_thread_held_count(fixture.holder) == 0);

	fixture_teardown(&fixture);
}

static void test_double_wait_refused(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process)
{
	sema_handle_t owner;
	sema_handle_t other;
	create_sema(reg, owner_process, "sema-double", &owner);
	create_sema(reg, owner_process, "sema-double-other", &other);
	object_thread_t * const holder = new_thread(owner_process, "double-holder", LOW);
	object_thread_t * const waiter = new_thread(user_process, "double-waiter", LOW);

	kernel_assert("double holder should get the first", obj_get_semaphore(holder, sema_object(&owner)) == NO_ERROR);
	kernel_assert("double holder should get the other", obj_get_semaphore(holder, sema_object(&other)) == NO_ERROR);
	kernel_assert("double waiter should block", obj_get_semaphore(waiter, sema_object(&owner)) == NO_ERROR);
	kernel_assert("a waiting thread can not queue on the same semaphore again",
			obj_get_semaphore(waiter, sema_object(&owner)) == OBJECT_IN_INVALID_STATE);
	kernel_assert("a waiting thread can not queue on another semaphore",
			obj_get_semaphore(waiter, sema_object(&other)) == OBJECT_IN_INVALID_STATE);
	kernel_assert("the waiter should still wait", state_of(waiter) == THREAD_WAITING);

	kernel_assert("double holder should release it", obj_release_semaphore(holder, sema_object(&owner)) == NO_ERROR);
	kernel_assert("the waiter should be handed it once",
			state_of(waiter) == THREAD_READY && obj_get_sema_alloc(sema_object(&owner)) == 1);
	kernel_assert("the other should not have been handed over", obj_get_sema_alloc(sema_object(&other)) == 1);

	exit_thread(waiter);
	exit_thread(holder);
	delete_sema(&other);
	delete_sema(&owner);
}

/* a waiter woken some other way must not stay queued: it could block again, and must not be handed the old count */
static void test_wake_unlinks_waiter(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process)
{
	sema_handle_t first;
	sema_handle_t second;
	create_sema(reg, owner_process, "sema-unlink-first", &first);
	create_sema(reg, owner_process, "sema-unlink-second", &second);
	object_thread_t * const holder = new_thread(owner_process, "unlink-holder", LOW);
	object_thread_t * const waiter = new_thread(user_process, "unlink-waiter", LOW);
	kernel_assert("unlink holder should get the first", obj_get_semaphore(holder, sema_object(&first)) == NO_ERROR);
	kernel_assert("unlink holder should get the second", obj_get_semaphore(holder, sema_object(&second)) == NO_ERROR);
	kernel_assert("unlink waiter should block on the first", obj_get_semaphore(waiter, sema_object(&first)) == NO_ERROR);
	kernel_assert("unlink waiter should be queued", thread_wait_queue_is_queued(waiter));

	obj_set_thread_ready(waiter);
	kernel_assert("a woken waiter should be ready", state_of(waiter) == THREAD_READY);
	kernel_assert("a woken waiter should be off the queue", !thread_wait_queue_is_queued(waiter));

	kernel_assert("a woken waiter should be able to block again", obj_get_semaphore(waiter, sema_object(&second)) == NO_ERROR);
	kernel_assert("unlink waiter should wait", state_of(waiter) == THREAD_WAITING);
	kernel_assert("unlink holder should release the first", obj_release_semaphore(holder, sema_object(&first)) == NO_ERROR);
	kernel_assert("the stale waiter should not be handed the first",
			obj_get_sema_alloc(sema_object(&first)) == 0 && obj_get_sema_count(sema_object(&first)) == 1);
	kernel_assert("the stale waiter should still wait on the second", state_of(waiter) == THREAD_WAITING);
	kernel_assert("unlink holder should release the second", obj_release_semaphore(holder, sema_object(&second)) == NO_ERROR);
	kernel_assert("the waiter should be handed the second", state_of(waiter) == THREAD_READY && obj_get_sema_alloc(sema_object(&second)) == 1);

	exit_thread(waiter);
	exit_thread(holder);
	delete_sema(&second);
	delete_sema(&first);
}

static void create_counted_sema(
		registry_t * const reg,
		process_t * const process,
		const char * const name,
		const uint32_t count,
		sema_handle_t * const handle)
{
	handle->process = process;
	handle->oid = INVALID_OBJECT_ID;
	kernel_assert("counted semaphore should be created",
			obj_create_semaphore(reg, process, &handle->oid, name, count, OBJECT_ACCESS_PUBLIC) == NO_ERROR);
}

static void take_counts(
		object_thread_t * const thread,
		const sema_handle_t * const handle,
		const uint32_t counts)
{
	for (uint32_t taken = 0 ; taken < counts ; taken++)
	{
		kernel_assert("a count should be taken", obj_get_semaphore(thread, sema_object(handle)) == NO_ERROR);
	}
}

/* the limit is on the initial count, as that's the most holders there can be */
static void test_semaphore_count_limit(
		registry_t * const reg,
		process_t * const owner_process)
{
	const mem_pool_info_t * const pool = process_get_mem_pool(owner_process);
	const mem_t allocated = mem_get_allocd_size(pool);
	sema_handle_t full;
	create_counted_sema(reg, owner_process, "sema-count-max", MAX_SEMAPHORE_COUNT, &full);
	kernel_assert("every count should be free", obj_get_sema_count(sema_object(&full)) == MAX_SEMAPHORE_COUNT);
	kernel_assert("nobody should hold it yet", obj_get_sema_holder_count(sema_object(&full)) == 0);
	delete_sema(&full);
	kernel_assert("deleting should free the holders too", mem_get_allocd_size(pool) == allocated);

	object_number_t oid = INVALID_OBJECT_ID;
	kernel_assert("one count too many should be refused",
			obj_create_semaphore(reg, owner_process, &oid, "sema-count-over", MAX_SEMAPHORE_COUNT + 1, OBJECT_ACCESS_PUBLIC)
			== PARAMETERS_OUT_OF_RANGE);
	kernel_assert("a refused create should not allocate", mem_get_allocd_size(pool) == allocated);
	kernel_assert("a refused create should not register the name",
			obj_open_semaphore(reg, owner_process, &oid, "sema-count-over") == OBJECT_NOT_IN_REGISTRY);
}

/* priority inheritance boosts the first holder, so holders must stay in the order they took the semaphore */
static void test_holders_keep_order(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process)
{
	sema_handle_t first_sema;
	sema_handle_t second_sema;
	create_counted_sema(reg, owner_process, "sema-order-first", 3, &first_sema);
	create_counted_sema(reg, owner_process, "sema-order-second", 3, &second_sema);
	object_thread_t * const first = new_thread(owner_process, "order-first", LOW);
	object_thread_t * const second = new_thread(owner_process, "order-second", LOW);
	object_thread_t * const third = new_thread(owner_process, "order-third", LOW);
	take_counts(first, &first_sema, 1);
	take_counts(second, &first_sema, 1);
	take_counts(third, &first_sema, 1);
	object_thread_t * const high = new_thread(user_process, "order-high", HIGH);
	kernel_assert("order high should block", obj_get_semaphore(high, sema_object(&first_sema)) == NO_ERROR);
	kernel_assert("the first holder should be boosted", obj_get_thread_priority_ex(first) == HIGH);
	kernel_assert("the others should not be boosted",
			obj_get_thread_priority_ex(second) == LOW && obj_get_thread_priority_ex(third) == LOW);

	/* the first to take it gives it back, so the second is now the first holder */
	take_counts(first, &second_sema, 1);
	take_counts(second, &second_sema, 1);
	take_counts(third, &second_sema, 1);
	kernel_assert("the first should give it back", obj_release_semaphore(first, sema_object(&second_sema)) == NO_ERROR);
	object_thread_t * const another = new_thread(user_process, "order-another", HIGH);
	kernel_assert("order another should get it", obj_get_semaphore(another, sema_object(&second_sema)) == NO_ERROR);
	object_thread_t * const waiter = new_thread(user_process, "order-waiter", HIGH);
	kernel_assert("order waiter should block", obj_get_semaphore(waiter, sema_object(&second_sema)) == NO_ERROR);
	kernel_assert("the second should be the first holder now", obj_get_thread_priority_ex(second) == HIGH);
	kernel_assert("the third should not be boosted", obj_get_thread_priority_ex(third) == LOW);

	exit_thread(waiter);
	exit_thread(another);
	exit_thread(high);
	exit_thread(third);
	exit_thread(second);
	exit_thread(first);
	delete_sema(&second_sema);
	delete_sema(&first_sema);
}

static void test_many_holders(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process)
{
	sema_handle_t owner;
	create_counted_sema(reg, owner_process, "sema-many", MAX_SEMAPHORE_COUNT, &owner);
	object_thread_t * holders[MANY_HOLDERS];
	holders[0] = new_thread(owner_process, "many-0", LOW);
	holders[1] = new_thread(owner_process, "many-1", LOW);
	holders[2] = new_thread(owner_process, "many-2", LOW);
	holders[3] = new_thread(owner_process, "many-3", LOW);
	for (uint32_t index = 0 ; index < MANY_HOLDERS ; index++)
	{
		take_counts(holders[index], &owner, MANY_EACH);
	}
	kernel_assert("every count should be held",
			obj_get_sema_alloc(sema_object(&owner)) == MAX_SEMAPHORE_COUNT && obj_get_sema_count(sema_object(&owner)) == 0);
	kernel_assert("every count should have a holder", obj_get_sema_holder_count(sema_object(&owner)) == MAX_SEMAPHORE_COUNT);
	object_thread_t * const waiter = new_thread(user_process, "many-waiter", LOW);
	kernel_assert("many waiter should block", obj_get_semaphore(waiter, sema_object(&owner)) == NO_ERROR);

	/* in any order: the third holder first */
	kernel_assert("a count should be given back", obj_release_semaphore(holders[2], sema_object(&owner)) == NO_ERROR);
	kernel_assert("the waiter should take it",
			state_of(waiter) == THREAD_READY && obj_get_sema_alloc(sema_object(&owner)) == MAX_SEMAPHORE_COUNT);
	for (uint32_t given = 1 ; given < MANY_EACH ; given++)
	{
		kernel_assert("the rest of the third holder's counts should go",
				obj_release_semaphore(holders[2], sema_object(&owner)) == NO_ERROR);
	}
	kernel_assert("the third holder should hold none", obj_thread_held_count(holders[2]) == 0);
	kernel_assert("the third holder can't give any more",
			obj_release_semaphore(holders[2], sema_object(&owner)) == OBJECT_IN_INVALID_STATE);
	const uint32_t others[MANY_HOLDERS - 1] = { 3, 0, 1 };
	for (uint32_t position = 0 ; position < MANY_HOLDERS - 1 ; position++)
	{
		for (uint32_t given = 0 ; given < MANY_EACH ; given++)
		{
			kernel_assert("a held count should go",
					obj_release_semaphore(holders[others[position]], sema_object(&owner)) == NO_ERROR);
		}
	}
	kernel_assert("only the waiter's count should be left",
			obj_get_sema_alloc(sema_object(&owner)) == 1 && obj_get_sema_count(sema_object(&owner)) == MAX_SEMAPHORE_COUNT - 1);
	kernel_assert("only the waiter should be a holder", obj_get_sema_holder_count(sema_object(&owner)) == 1);

	exit_thread(waiter);
	for (uint32_t index = 0 ; index < MANY_HOLDERS ; index++)
	{
		exit_thread(holders[index]);
	}
	delete_sema(&owner);
}

static void test_held_limit(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process)
{
	sema_handle_t many;
	sema_handle_t some;
	sema_handle_t single;
	create_counted_sema(reg, owner_process, "sema-held-many", MAX_SEMAPHORE_COUNT, &many);
	create_counted_sema(reg, owner_process, "sema-held-some", MAX_HELD_SEMAPHORES / 2, &some);
	create_counted_sema(reg, owner_process, "sema-held-single", 1, &single);
	object_thread_t * const full = new_thread(user_process, "held-full", MID);
	object_thread_t * const other = new_thread(owner_process, "held-other", LOW);
	take_counts(full, &many, MAX_HELD_SEMAPHORES / 2);
	take_counts(full, &some, MAX_HELD_SEMAPHORES / 2);
	take_counts(other, &single, 1);
	kernel_assert("full should hold the most it can", obj_thread_held_count(full) == MAX_HELD_SEMAPHORES);
	const thread_state_t state = state_of(full);
	const priority_t priority = obj_get_thread_priority_ex(full);

	kernel_assert("a free count should be refused",
			obj_get_semaphore(full, sema_object(&many)) == SEMAPHORE_TOO_MANY_HELD);
	kernel_assert("a refused free count should change nothing",
			obj_get_sema_alloc(sema_object(&many)) == MAX_HELD_SEMAPHORES / 2
			&& obj_get_sema_holder_count(sema_object(&many)) == MAX_HELD_SEMAPHORES / 2
			&& obj_get_sema_count(sema_object(&many)) == MAX_SEMAPHORE_COUNT - (MAX_HELD_SEMAPHORES / 2)
			&& obj_thread_held_count(full) == MAX_HELD_SEMAPHORES
			&& state_of(full) == state && obj_get_thread_priority_ex(full) == priority);

	kernel_assert("a block should be refused",
			obj_get_semaphore(full, sema_object(&single)) == SEMAPHORE_TOO_MANY_HELD);
	kernel_assert("a refused block should change nothing",
			obj_get_sema_alloc(sema_object(&single)) == 1 && obj_get_sema_count(sema_object(&single)) == 0
			&& !thread_wait_queue_is_queued(full) && state_of(full) == state
			&& obj_get_thread_priority_ex(full) == priority && obj_get_thread_priority_ex(other) == LOW
			&& obj_thread_held_count(full) == MAX_HELD_SEMAPHORES);

	kernel_assert("a count given back should make room",
			obj_release_semaphore(full, sema_object(&some)) == NO_ERROR);
	kernel_assert("full should take one again", obj_get_semaphore(full, sema_object(&many)) == NO_ERROR);
	kernel_assert("full should be at the limit again", obj_thread_held_count(full) == MAX_HELD_SEMAPHORES);

	exit_thread(other);
	exit_thread(full);
	delete_sema(&single);
	delete_sema(&some);
	delete_sema(&many);
}

/* the room is made when the thread blocks, so being handed the count can't need more */
static void test_waiter_reaches_held_limit(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process)
{
	sema_handle_t many;
	sema_handle_t single;
	create_counted_sema(reg, owner_process, "sema-reach-many", MAX_SEMAPHORE_COUNT, &many);
	create_counted_sema(reg, owner_process, "sema-reach-single", 1, &single);
	object_thread_t * const waiter = new_thread(user_process, "reach-waiter", LOW);
	object_thread_t * const holder = new_thread(owner_process, "reach-holder", LOW);
	take_counts(waiter, &many, MAX_HELD_SEMAPHORES - 1);
	take_counts(holder, &single, 1);
	kernel_assert("reach waiter should block", obj_get_semaphore(waiter, sema_object(&single)) == NO_ERROR);
	kernel_assert("reach waiter should wait with room to spare",
			state_of(waiter) == THREAD_WAITING && obj_thread_held_count(waiter) == MAX_HELD_SEMAPHORES - 1);

	kernel_assert("reach holder should give it back", obj_release_semaphore(holder, sema_object(&single)) == NO_ERROR);
	kernel_assert("reach waiter should be handed it", state_of(waiter) == THREAD_READY);
	kernel_assert("reach waiter should hold the most it can", obj_thread_held_count(waiter) == MAX_HELD_SEMAPHORES);
	kernel_assert("reach waiter should hold the count",
			obj_get_sema_alloc(sema_object(&single)) == 1 && obj_get_sema_count(sema_object(&single)) == 0);
	kernel_assert("reach waiter can't take another",
			obj_get_semaphore(waiter, sema_object(&many)) == SEMAPHORE_TOO_MANY_HELD);

	exit_thread(holder);
	exit_thread(waiter);
	delete_sema(&single);
	delete_sema(&many);
}

/* take, block (through the owner and a link), give back, hand over and exit use only what was set up: both pools stay as they were */
static void test_hold_paths_do_not_allocate(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process)
{
	sema_fixture_t fixture;
	fixture_setup(reg, owner_process, user_process, "sema-hold-alloc", 2, &fixture);
	object_thread_t * const first = fixture.waiters[0];
	object_thread_t * const second = fixture.waiters[1];
	const mem_pool_info_t * const owner_pool = process_get_mem_pool(owner_process);
	const mem_pool_info_t * const user_pool = process_get_mem_pool(user_process);
	const mem_t owner_allocated = mem_get_allocd_size(owner_pool);
	const mem_t user_allocated = mem_get_allocd_size(user_pool);

	take_counts(fixture.holder, &fixture.owner, 1);
	kernel_assert("alloc first should block", obj_get_semaphore(first, sema_object(&fixture.link)) == NO_ERROR);
	kernel_assert("alloc second should block", obj_get_semaphore(second, sema_object(&fixture.owner)) == NO_ERROR);
	kernel_assert("holder should give it back", obj_release_semaphore(fixture.holder, sema_object(&fixture.owner)) == NO_ERROR);
	kernel_assert("alloc first should be handed it", state_of(first) == THREAD_READY);
	kernel_assert("alloc first should give it back", obj_release_semaphore(first, sema_object(&fixture.link)) == NO_ERROR);
	kernel_assert("alloc second should be handed it", state_of(second) == THREAD_READY);
	kernel_assert("alloc second should give it back", obj_release_semaphore(second, sema_object(&fixture.owner)) == NO_ERROR);
	take_counts(fixture.holder, &fixture.owner, 1);
	kernel_assert("alloc first should block again", obj_get_semaphore(first, sema_object(&fixture.owner)) == NO_ERROR);
	obj_semaphore_thread_exit(fixture.holder);
	kernel_assert("alloc first should be handed it when the holder exits", state_of(first) == THREAD_READY);
	kernel_assert("alloc first should hold it", obj_thread_held_count(first) == 1);
	kernel_assert("the owner's pool should not have changed", mem_get_allocd_size(owner_pool) == owner_allocated);
	kernel_assert("the waiters' pool should not have changed", mem_get_allocd_size(user_pool) == user_allocated);

	fixture_teardown(&fixture);
}

static void test_exit_releases_every_hold(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process)
{
	sema_handle_t twice;
	sema_handle_t once;
	create_counted_sema(reg, owner_process, "sema-exit-twice", 2, &twice);
	create_counted_sema(reg, owner_process, "sema-exit-once", 1, &once);
	object_thread_t * const leaver = new_thread(owner_process, "exit-leaver", LOW);
	object_thread_t * const first_waiter = new_thread(user_process, "exit-first-waiter", LOW);
	object_thread_t * const second_waiter = new_thread(user_process, "exit-second-waiter", LOW);
	take_counts(leaver, &twice, 2);
	take_counts(leaver, &once, 1);
	kernel_assert("first waiter should block", obj_get_semaphore(first_waiter, sema_object(&twice)) == NO_ERROR);
	kernel_assert("second waiter should block", obj_get_semaphore(second_waiter, sema_object(&once)) == NO_ERROR);

	obj_semaphore_thread_exit(leaver);
	kernel_assert("the leaver should hold nothing", obj_thread_held_count(leaver) == 0);
	kernel_assert("the first waiter should be handed one",
			state_of(first_waiter) == THREAD_READY && obj_thread_held_count(first_waiter) == 1);
	kernel_assert("the second waiter should be handed it",
			state_of(second_waiter) == THREAD_READY && obj_thread_held_count(second_waiter) == 1);
	kernel_assert("the other count of the first should be free",
			obj_get_sema_alloc(sema_object(&twice)) == 1 && obj_get_sema_count(sema_object(&twice)) == 1);
	kernel_assert("the second should be held again",
			obj_get_sema_alloc(sema_object(&once)) == 1 && obj_get_sema_count(sema_object(&once)) == 0);

	exit_thread(second_waiter);
	exit_thread(first_waiter);
	exit_thread(leaver);
	delete_sema(&once);
	delete_sema(&twice);
}

/* the held list is order-preserving, takes one entry per count and stops at its limit */
static void test_held_array(
		registry_t * const reg,
		process_t * const owner_process)
{
	sema_handle_t handles[3];
	create_counted_sema(reg, owner_process, "sema-array-a", 1, &handles[0]);
	create_counted_sema(reg, owner_process, "sema-array-b", 1, &handles[1]);
	create_counted_sema(reg, owner_process, "sema-array-c", 1, &handles[2]);
	object_t * const first = (object_t*)sema_object(&handles[0]);
	object_t * const second = (object_t*)sema_object(&handles[1]);
	object_t * const third = (object_t*)sema_object(&handles[2]);
	object_thread_t * const thread = new_thread(owner_process, "array-thread", LOW);

	kernel_assert("add should refuse no thread", !obj_thread_add_held(NULL, first));
	kernel_assert("remove should refuse no thread", !obj_thread_remove_held(NULL, first));
	kernel_assert("take should find nothing for no thread", obj_thread_take_held(NULL) == NULL);
	kernel_assert("take should find nothing when empty", obj_thread_take_held(thread) == NULL);
	kernel_assert("remove should find nothing when empty", !obj_thread_remove_held(thread, first));

	kernel_assert("first should be added", obj_thread_add_held(thread, first));
	kernel_assert("second should be added", obj_thread_add_held(thread, second));
	kernel_assert("third should be added", obj_thread_add_held(thread, third));
	kernel_assert("first should be added again", obj_thread_add_held(thread, first));
	kernel_assert("four should be held", obj_thread_held_count(thread) == 4);
	kernel_assert("a second should go from the middle", obj_thread_remove_held(thread, second));
	kernel_assert("it should only go once", !obj_thread_remove_held(thread, second));
	kernel_assert("one first should go, the earliest", obj_thread_remove_held(thread, first));
	kernel_assert("the third should now be first", obj_thread_take_held(thread) == third);
	kernel_assert("the later first should come last", obj_thread_take_held(thread) == first);
	kernel_assert("nothing should be counted", obj_thread_held_count(thread) == 0);
	kernel_assert("nothing should be left to take", obj_thread_take_held(thread) == NULL);

	kernel_assert("first should be added once more", obj_thread_add_held(thread, first));
	kernel_assert("second should be added once more", obj_thread_add_held(thread, second));
	kernel_assert("third should be added once more", obj_thread_add_held(thread, third));
	kernel_assert("the earliest should go", obj_thread_remove_held(thread, first));
	kernel_assert("the second should now be first", obj_thread_take_held(thread) == second);
	kernel_assert("the third should now be next", obj_thread_take_held(thread) == third);

	for (uint32_t added = 0 ; added < MAX_HELD_SEMAPHORES ; added++)
	{
		kernel_assert("the list should fill", obj_thread_add_held(thread, (added % 2) == 0 ? first : second));
	}
	kernel_assert("the list should refuse one more", !obj_thread_add_held(thread, third));
	kernel_assert("a refused add should change nothing", obj_thread_held_count(thread) == MAX_HELD_SEMAPHORES);
	kernel_assert("the earliest second should go", obj_thread_remove_held(thread, second));
	kernel_assert("the first should still be first", obj_thread_take_held(thread) == first);
	for (uint32_t left = 0 ; left < MAX_HELD_SEMAPHORES - 2 ; left++)
	{
		kernel_assert("the rest should alternate", obj_thread_take_held(thread) == (((left % 2) == 0) ? first : second));
	}
	kernel_assert("the list should be empty", obj_thread_held_count(thread) == 0);

	exit_thread(thread);
	delete_sema(&handles[2]);
	delete_sema(&handles[1]);
	delete_sema(&handles[0]);
}

/* one thread holds two counts of the deleted owner and another semaphore: only the other is left */
static void test_owner_deleted_double_hold(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process)
{
	sema_handle_t owner;
	sema_handle_t link;
	sema_handle_t other;
	create_counted_sema(reg, owner_process, "sema-twice-owner", 2, &owner);
	open_sema(reg, user_process, "sema-twice-owner", &link);
	create_counted_sema(reg, owner_process, "sema-twice-other", 1, &other);
	object_thread_t * const holder = new_thread(user_process, "twice-holder", LOW);
	take_counts(holder, &link, 1);
	take_counts(holder, &owner, 1);
	take_counts(holder, &other, 1);
	kernel_assert("three should be held", obj_thread_held_count(holder) == 3);
	kernel_assert("both counts should have a holder", obj_get_sema_holder_count(sema_object(&owner)) == 2);

	delete_sema(&owner);
	kernel_assert("only the other should be held", obj_thread_held_count(holder) == 1);
	kernel_assert("the other should still be held",
			obj_get_sema_alloc(sema_object(&other)) == 1 && obj_get_sema_holder_count(sema_object(&other)) == 1);
	kernel_assert("the other should be given back", obj_release_semaphore(holder, sema_object(&other)) == NO_ERROR);
	kernel_assert("nothing should be held", obj_thread_held_count(holder) == 0);

	exit_thread(holder);
	delete_sema(&other);
}

static void test_many_links(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process)
{
	object_thread_t * holders[MANY_HOLDERS];
	holders[0] = new_thread(user_process, "links-0", LOW);
	holders[1] = new_thread(user_process, "links-1", LOW);
	holders[2] = new_thread(user_process, "links-2", LOW);
	holders[3] = new_thread(user_process, "links-3", LOW);
	object_thread_t * const waiter = new_thread(user_process, "links-waiter", LOW);
	const mem_pool_info_t * const owner_pool = process_get_mem_pool(owner_process);
	const mem_pool_info_t * const user_pool = process_get_mem_pool(user_process);
	const mem_t owner_allocated = mem_get_allocd_size(owner_pool);
	const mem_t user_allocated = mem_get_allocd_size(user_pool);

	sema_handle_t owner;
	sema_handle_t links[MANY_LINKS];
	create_counted_sema(reg, owner_process, "sema-links", MANY_HOLDERS, &owner);
	for (uint32_t index = 0 ; index < MANY_LINKS ; index++)
	{
		open_sema(reg, user_process, "sema-links", &links[index]);
	}
	for (uint32_t index = 0 ; index < MANY_HOLDERS ; index++)
	{
		take_counts(holders[index], &links[index], 1);
	}
	kernel_assert("many links waiter should block", obj_get_semaphore(waiter, sema_object(&links[MANY_LINKS - 1])) == NO_ERROR);
	kernel_assert("every holder should be known through any link",
			obj_get_sema_holder_count(sema_object(&links[MANY_LINKS - 1])) == MANY_HOLDERS);

	delete_sema(&owner);
	kernel_assert("the waiter should be woken", state_of(waiter) == THREAD_READY);
	for (uint32_t index = 0 ; index < MANY_LINKS ; index++)
	{
		kernel_assert("every link should be gone", sema_object(&links[index]) == NULL);
	}
	for (uint32_t index = 0 ; index < MANY_HOLDERS ; index++)
	{
		kernel_assert("no holder should hold anything", obj_thread_held_count(holders[index]) == 0);
	}
	kernel_assert("the owner's pool should be as it was", mem_get_allocd_size(owner_pool) == owner_allocated);
	kernel_assert("the users' pool should be as it was", mem_get_allocd_size(user_pool) == user_allocated);

	exit_thread(waiter);
	for (uint32_t index = 0 ; index < MANY_HOLDERS ; index++)
	{
		exit_thread(holders[index]);
	}
}

/* it holds one semaphore and is queued on another: leaving takes it off the queue and hands on what it held */
static void test_queued_waiter_exits_holding(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process)
{
	sema_handle_t queued;
	sema_handle_t held;
	create_sema(reg, owner_process, "sema-both-queued", &queued);
	create_sema(reg, owner_process, "sema-both-held", &held);
	object_thread_t * const holder = new_thread(owner_process, "both-holder", LOW);
	object_thread_t * const leaver = new_thread(user_process, "both-leaver", LOW);
	object_thread_t * const heir = new_thread(user_process, "both-heir", LOW);
	take_counts(holder, &queued, 1);
	take_counts(leaver, &held, 1);
	kernel_assert("both leaver should block on the first", obj_get_semaphore(leaver, sema_object(&queued)) == NO_ERROR);
	kernel_assert("both heir should block on the second", obj_get_semaphore(heir, sema_object(&held)) == NO_ERROR);
	kernel_assert("both leaver should be queued", thread_wait_queue_is_queued(leaver));
	kernel_assert("both leaver should still hold the second", obj_thread_held_count(leaver) == 1);

	obj_semaphore_thread_exit(leaver);
	kernel_assert("both leaver should be off the queue", !thread_wait_queue_is_queued(leaver));
	kernel_assert("both leaver should hold nothing", obj_thread_held_count(leaver) == 0);
	kernel_assert("both heir should be handed the second", state_of(heir) == THREAD_READY);
	kernel_assert("both heir should hold the second", obj_thread_held_count(heir) == 1);
	kernel_assert("the second should be held once, by the heir",
			obj_get_sema_alloc(sema_object(&held)) == 1 && obj_get_sema_holder_count(sema_object(&held)) == 1);
	kernel_assert("the first should still be held by its holder",
			obj_get_sema_alloc(sema_object(&queued)) == 1 && obj_get_sema_count(sema_object(&queued)) == 0);

	kernel_assert("both holder should give it back", obj_release_semaphore(holder, sema_object(&queued)) == NO_ERROR);
	kernel_assert("the leaver should not be handed the first",
			obj_get_sema_alloc(sema_object(&queued)) == 0 && obj_get_sema_count(sema_object(&queued)) == 1);
	kernel_assert("both heir should give it back", obj_release_semaphore(heir, sema_object(&held)) == NO_ERROR);
	kernel_assert("the second should be free",
			obj_get_sema_alloc(sema_object(&held)) == 0 && obj_get_sema_count(sema_object(&held)) == 1);

	exit_thread(heir);
	exit_thread(leaver);
	exit_thread(holder);
	delete_sema(&held);
	delete_sema(&queued);
}

/* the exiting process owns the semaphore and holds it, with waiters in other processes and one of its own queued elsewhere */
static void test_owner_process_exits(
		registry_t * const reg,
		proc_list_t * const list,
		process_t * const owner_process,
		process_t * const user_process,
		tinker_meminfo_t * const meminfo)
{
	const mem_pool_info_t * const owner_pool = process_get_mem_pool(owner_process);
	const mem_pool_info_t * const user_pool = process_get_mem_pool(user_process);
	const mem_t owner_allocated = mem_get_allocd_size(owner_pool);
	const mem_t user_allocated = mem_get_allocd_size(user_pool);
	process_t * dying = NULL;
	kernel_assert("dying process should be created",
			proc_create_process(list, "dying", "task", NULL, LOW, meminfo, 0, NULL, 0, &dying) == NO_ERROR);
	sema_handle_t owned;
	sema_handle_t link;
	sema_handle_t foreign;
	sema_handle_t foreign_link;
	create_sema(reg, dying, "sema-dying-owned", &owned);
	open_sema(reg, user_process, "sema-dying-owned", &link);
	create_sema(reg, owner_process, "sema-dying-foreign", &foreign);
	open_sema(reg, dying, "sema-dying-foreign", &foreign_link);
	object_thread_t * const owner_main = main_thread(owner_process);
	object_thread_t * const dying_waiter = new_thread(dying, "dying-waiter", LOW);
	object_thread_t * const first = new_thread(user_process, "dying-first", LOW);
	object_thread_t * const second = new_thread(user_process, "dying-second", LOW);
	take_counts(main_thread(dying), &owned, 1);
	take_counts(owner_main, &foreign, 1);
	kernel_assert("dying first should block", obj_get_semaphore(first, sema_object(&link)) == NO_ERROR);
	kernel_assert("dying second should block", obj_get_semaphore(second, sema_object(&link)) == NO_ERROR);
	kernel_assert("dying waiter should block", obj_get_semaphore(dying_waiter, sema_object(&foreign_link)) == NO_ERROR);

	exit_process(list, dying);
	kernel_assert("dying first should be woken", state_of(first) == THREAD_READY);
	kernel_assert("dying second should be woken", state_of(second) == THREAD_READY);
	kernel_assert("dying first should be off the queue", !thread_wait_queue_is_queued(first));
	kernel_assert("dying second should be off the queue", !thread_wait_queue_is_queued(second));
	kernel_assert("dying first should hold nothing", obj_thread_held_count(first) == 0);
	kernel_assert("dying second should hold nothing", obj_thread_held_count(second) == 0);
	kernel_assert("the link should go with the process", sema_object(&link) == NULL);
	kernel_assert("the name should be gone",
			obj_open_semaphore(reg, user_process, &link.oid, "sema-dying-owned") == OBJECT_NOT_IN_REGISTRY);
	kernel_assert("the foreign semaphore should still be held by its holder",
			obj_get_sema_alloc(sema_object(&foreign)) == 1 && obj_get_sema_holder_count(sema_object(&foreign)) == 1);
	kernel_assert("the foreign holder should give it back", obj_release_semaphore(owner_main, sema_object(&foreign)) == NO_ERROR);
	kernel_assert("the foreign semaphore should not be handed to the thread that exited",
			obj_get_sema_alloc(sema_object(&foreign)) == 0 && obj_get_sema_count(sema_object(&foreign)) == 1);

	exit_thread(second);
	exit_thread(first);
	delete_sema(&foreign);
	kernel_assert("the owner's pool should be as it was", mem_get_allocd_size(owner_pool) == owner_allocated);
	kernel_assert("the users' pool should be as it was", mem_get_allocd_size(user_pool) == user_allocated);
}

/* only a holder can give a count back, and it only takes out its own entry */
static void test_release_by_non_holder(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process)
{
	sema_handle_t owner;
	sema_handle_t link;
	create_counted_sema(reg, owner_process, "sema-non-holder", 2, &owner);
	open_sema(reg, user_process, "sema-non-holder", &link);
	object_thread_t * const first = new_thread(owner_process, "non-holder-first", LOW);
	object_thread_t * const second = new_thread(owner_process, "non-holder-second", LOW);
	object_thread_t * const waiter = new_thread(user_process, "non-holder-waiter", LOW);
	object_thread_t * const outsider = new_thread(user_process, "non-holder-outsider", LOW);
	take_counts(first, &owner, 1);
	take_counts(second, &link, 1);
	kernel_assert("non holder waiter should block", obj_get_semaphore(waiter, sema_object(&link)) == NO_ERROR);

	kernel_assert("an outsider can't give it back",
			obj_release_semaphore(outsider, sema_object(&link)) == OBJECT_IN_INVALID_STATE);
	kernel_assert("a refused give back should change no count",
			obj_get_sema_alloc(sema_object(&owner)) == 2 && obj_get_sema_count(sema_object(&owner)) == 0);
	kernel_assert("a refused give back should keep both holders", obj_get_sema_holder_count(sema_object(&owner)) == 2);
	kernel_assert("a refused give back should keep the waiter queued",
			state_of(waiter) == THREAD_WAITING && thread_wait_queue_is_queued(waiter));
	kernel_assert("a refused give back should leave the holds alone",
			obj_thread_held_count(first) == 1 && obj_thread_held_count(second) == 1 && obj_thread_held_count(outsider) == 0);

	kernel_assert("non holder first should give it back", obj_release_semaphore(first, sema_object(&owner)) == NO_ERROR);
	kernel_assert("non holder waiter should be handed it", state_of(waiter) == THREAD_READY);
	kernel_assert("the second holder should still hold its own", obj_thread_held_count(second) == 1);
	kernel_assert("the second holder and the waiter should be the holders",
			obj_get_sema_holder_count(sema_object(&owner)) == 2 && obj_get_sema_alloc(sema_object(&owner)) == 2);
	kernel_assert("the first can't give it back twice",
			obj_release_semaphore(first, sema_object(&owner)) == OBJECT_IN_INVALID_STATE);
	kernel_assert("a refused second give back should keep both holders", obj_get_sema_holder_count(sema_object(&owner)) == 2);

	kernel_assert("non holder second should give it back", obj_release_semaphore(second, sema_object(&link)) == NO_ERROR);
	kernel_assert("only the waiter should be left", obj_get_sema_holder_count(sema_object(&owner)) == 1);
	kernel_assert("non holder waiter should give it back", obj_release_semaphore(waiter, sema_object(&owner)) == NO_ERROR);
	kernel_assert("non holder semaphore should be free",
			obj_get_sema_alloc(sema_object(&owner)) == 0 && obj_get_sema_count(sema_object(&owner)) == 2);

	exit_thread(outsider);
	exit_thread(waiter);
	exit_thread(second);
	exit_thread(first);
	delete_sema(&link);
	delete_sema(&owner);
}

/* the boost goes to the first holder, so the second giving its count back must leave the first boosted */
static void test_second_holder_releases(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const user_process)
{
	sema_handle_t owner;
	create_counted_sema(reg, owner_process, "sema-second-releases", 2, &owner);
	object_thread_t * const first = new_thread(owner_process, "releases-first", LOW);
	object_thread_t * const second = new_thread(owner_process, "releases-second", LOW);
	take_counts(first, &owner, 1);
	take_counts(second, &owner, 1);
	object_thread_t * const high = new_thread(user_process, "releases-high", HIGH);
	kernel_assert("releases high should block", obj_get_semaphore(high, sema_object(&owner)) == NO_ERROR);
	kernel_assert("the first holder should be boosted", obj_get_thread_priority_ex(first) == HIGH);
	kernel_assert("the second holder should not be boosted", obj_get_thread_priority_ex(second) == LOW);

	kernel_assert("the second holder should give it back", obj_release_semaphore(second, sema_object(&owner)) == NO_ERROR);
	kernel_assert("releases high should be handed it", state_of(high) == THREAD_READY);
	kernel_assert("the second holder should keep its own priority", obj_get_thread_priority_ex(second) == LOW);
	kernel_assert("the first holder should still be boosted", obj_get_thread_priority_ex(first) == HIGH);
	kernel_assert("the first holder should still hold it", obj_thread_held_count(first) == 1);

	kernel_assert("the first holder should give it back", obj_release_semaphore(first, sema_object(&owner)) == NO_ERROR);
	kernel_assert("the first holder should get its own priority back", obj_get_thread_priority_ex(first) == LOW);
	kernel_assert("releases high should keep its priority", obj_get_thread_priority_ex(high) == HIGH);
	kernel_assert("releases high should give it back", obj_release_semaphore(high, sema_object(&owner)) == NO_ERROR);
	kernel_assert("second releases semaphore should be free",
			obj_get_sema_alloc(sema_object(&owner)) == 0 && obj_get_sema_count(sema_object(&owner)) == 2);

	exit_thread(high);
	exit_thread(second);
	exit_thread(first);
	delete_sema(&owner);
}
