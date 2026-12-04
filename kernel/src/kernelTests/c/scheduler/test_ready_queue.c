/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "scheduler/test_ready_queue.h"

#include "kernel_assert.h"
#include "memory/mem_pool.h"
#include "process/thread_private.h"
#include "scheduler/ready_queue.h"
#include "utils/util_memset.h"

#define POOL_SIZE (sizeof(ready_queue_t) + (1024 * 8))
#define THREAD_COUNT 5

static void test_ready_order(ready_queue_t * const queue);

static void test_ready_unlink(ready_queue_t * const queue);

static void test_ready_bitmap(ready_queue_t * const queue);

static void test_ready_priority_change(ready_queue_t * const queue);

static void test_ready_guards(ready_queue_t * const queue);

static void test_ready_thread(
		thread_t * const thread,
		const priority_t priority)
{
	util_memset(thread, 0, sizeof(thread_t));
	thread->priority = priority;
	thread->state = THREAD_READY;
}

static bool_t test_ready_highest_is(
		const ready_queue_t * const queue,
		const priority_t expected)
{
	priority_t highest = 0;
	return ready_queue_highest(queue, &highest) && highest == expected;
}

static void test_ready_empty(const ready_queue_t * const queue)
{
	priority_t highest = 7;
	kernel_assert("an empty queue has no highest", !ready_queue_highest(queue, &highest));
	kernel_assert("a failed lookup leaves the priority alone", highest == 7);
	for (uint32_t word = 0 ; word < READY_QUEUE_BITMAP_WORDS ; word++)
	{
		kernel_assert("an empty queue has no bits set", queue->bitmap[word] == 0);
	}
}

void test_ready_queue(void)
{
	mem_pool_info_t * pool = NULL;
	char * const pool_mem = (char*)mem_alloc(mem_get_default_pool(), POOL_SIZE);
	mem_init_memory_pool(
			(mem_t)pool_mem,
			POOL_SIZE,
			&pool);

	ready_queue_t * const queue = ready_queue_create(pool);
	kernel_assert("ready queue should be created", queue != NULL);
	test_ready_empty(queue);

	const mem_t allocated = mem_get_allocd_size(pool);
	test_ready_order(queue);
	test_ready_unlink(queue);
	test_ready_bitmap(queue);
	test_ready_priority_change(queue);
	test_ready_guards(queue);
	kernel_assert("the ready queue should never allocate", mem_get_allocd_size(pool) == allocated);

	mem_free(mem_get_default_pool(), pool_mem);
}

static void test_ready_order(ready_queue_t * const queue)
{
	thread_t low;
	thread_t high_first;
	thread_t high_second;
	test_ready_thread(&low, 1);
	test_ready_thread(&high_first, 9);
	test_ready_thread(&high_second, 9);

	kernel_assert("add low", ready_queue_add(queue, &low));
	kernel_assert("add first high", ready_queue_add(queue, &high_first));
	kernel_assert("add second high", ready_queue_add(queue, &high_second));
	kernel_assert("highest is 9", test_ready_highest_is(queue, 9));
	kernel_assert("two at 9", ready_queue_size(queue, 9) == 2);
	kernel_assert("one at 1", ready_queue_size(queue, 1) == 1);
	kernel_assert("first in is the front", ready_queue_front(queue, 9) == &high_first);
	kernel_assert("queued flag set", ready_queue_is_queued(&low));

	kernel_assert("add twice is a no-op", !ready_queue_add(queue, &high_first));
	kernel_assert("still two at 9", ready_queue_size(queue, 9) == 2);

	kernel_assert("rotate", ready_queue_rotate(queue, 9));
	kernel_assert("second is now the front", ready_queue_front(queue, 9) == &high_second);
	kernel_assert("rotate back", ready_queue_rotate(queue, 9));
	kernel_assert("first is the front again", ready_queue_front(queue, 9) == &high_first);
	kernel_assert("a single thread rotates onto itself", ready_queue_rotate(queue, 1));
	kernel_assert("single thread stays the front", ready_queue_front(queue, 1) == &low);
	kernel_assert("nothing to rotate", !ready_queue_rotate(queue, 2));

	kernel_assert("remove first high", ready_queue_remove(queue, &high_first));
	kernel_assert("remove second high", ready_queue_remove(queue, &high_second));
	kernel_assert("bit cleared when the level empties", test_ready_highest_is(queue, 1));
	kernel_assert("remove low", ready_queue_remove(queue, &low));
	test_ready_empty(queue);
}

static void test_ready_unlink(ready_queue_t * const queue)
{
	thread_t first;
	thread_t middle;
	thread_t last;
	test_ready_thread(&first, 4);
	test_ready_thread(&middle, 4);
	test_ready_thread(&last, 4);
	kernel_assert("add first", ready_queue_add(queue, &first));
	kernel_assert("add middle", ready_queue_add(queue, &middle));
	kernel_assert("add last", ready_queue_add(queue, &last));

	kernel_assert("remove the middle", ready_queue_remove(queue, &middle));
	kernel_assert("middle is clear", !ready_queue_is_queued(&middle) && !middle.ready_next && !middle.ready_prev);
	kernel_assert("first links to last", first.ready_next == &last && last.ready_prev == &first);
	kernel_assert("two left", ready_queue_size(queue, 4) == 2);
	kernel_assert("remove it again is a no-op", !ready_queue_remove(queue, &middle));
	kernel_assert("still two left", ready_queue_size(queue, 4) == 2);

	kernel_assert("add the middle at the end", ready_queue_add(queue, &middle));
	kernel_assert("remove the head", ready_queue_remove(queue, &first));
	kernel_assert("last is the new head", ready_queue_front(queue, 4) == &last && !last.ready_prev);
	kernel_assert("remove the tail", ready_queue_remove(queue, &middle));
	kernel_assert("last is the only thread", last.ready_next == NULL && ready_queue_size(queue, 4) == 1);
	kernel_assert("remove the only thread", ready_queue_remove(queue, &last));
	kernel_assert("queue is empty", ready_queue_front(queue, 4) == NULL);
	test_ready_empty(queue);
}

static void test_ready_bitmap(ready_queue_t * const queue)
{
	thread_t threads[THREAD_COUNT];
	const priority_t priorities[THREAD_COUNT] = { 0, 31, 32, 128, 255 };
	for (uint32_t index = 0 ; index < THREAD_COUNT ; index++)
	{
		test_ready_thread(&threads[index], priorities[index]);
		kernel_assert("add", ready_queue_add(queue, &threads[index]));
	}
	for (uint32_t index = THREAD_COUNT ; index > 0 ; index--)
	{
		kernel_assert("highest crosses the bitmap words", test_ready_highest_is(queue, priorities[index - 1]));
		kernel_assert("remove", ready_queue_remove(queue, &threads[index - 1]));
	}
	test_ready_empty(queue);
}

static void test_ready_priority_change(ready_queue_t * const queue)
{
	thread_t thread;
	test_ready_thread(&thread, 3);
	kernel_assert("add", ready_queue_add(queue, &thread));

	/* the scheduler is told after the thread's priority has already changed */
	thread.priority = 7;
	kernel_assert("remove from the level it was added to", ready_queue_remove(queue, &thread));
	kernel_assert("old level is empty", ready_queue_size(queue, 3) == 0);
	test_ready_empty(queue);

	kernel_assert("add at the new priority", ready_queue_add(queue, &thread));
	kernel_assert("new level", test_ready_highest_is(queue, 7) && ready_queue_size(queue, 7) == 1);
	kernel_assert("remove", ready_queue_remove(queue, &thread));
	test_ready_empty(queue);
}

static void test_ready_guards(ready_queue_t * const queue)
{
	thread_t thread;
	test_ready_thread(&thread, 2);
	kernel_assert("null queue add", !ready_queue_add(NULL, &thread));
	kernel_assert("null thread add", !ready_queue_add(queue, NULL));
	kernel_assert("null queue remove", !ready_queue_remove(NULL, &thread));
	kernel_assert("null thread remove", !ready_queue_remove(queue, NULL));
	kernel_assert("removing a thread that was never added", !ready_queue_remove(queue, &thread));
	kernel_assert("null thread isn't queued", !ready_queue_is_queued(NULL));
	kernel_assert("null queue has no front", ready_queue_front(NULL, 2) == NULL);
	kernel_assert("null queue has no size", ready_queue_size(NULL, 2) == 0);
	kernel_assert("null queue can't rotate", !ready_queue_rotate(NULL, 2));
	priority_t highest = 0;
	kernel_assert("null queue has no highest", !ready_queue_highest(NULL, &highest));
	kernel_assert("null priority", !ready_queue_highest(queue, NULL));
	test_ready_empty(queue);
}
