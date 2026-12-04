/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "scheduler/ready_queue.h"

#include "kernel_assert.h"
#include "process/thread_private.h"
#include "utils/util_memset.h"

static_assert(MAX_PRIORITY >= 255, "priority_t is 8 bits so every value needs a queue");

static inline uint32_t ready_queue_mask(const priority_t priority)
{
	return ((uint32_t)1) << (priority % READY_QUEUE_BITMAP_BITS);
}

static inline void ready_queue_set_bit(
		ready_queue_t * const queue,
		const priority_t priority)
{
	queue->bitmap[priority / READY_QUEUE_BITMAP_BITS] |= ready_queue_mask(priority);
}

static inline void ready_queue_clear_bit(
		ready_queue_t * const queue,
		const priority_t priority)
{
	queue->bitmap[priority / READY_QUEUE_BITMAP_BITS] &= ~ready_queue_mask(priority);
}

ready_queue_t * ready_queue_create(mem_pool_info_t * const pool)
{
	ready_queue_t * const queue = mem_alloc(pool, sizeof(ready_queue_t));
	if (queue)
	{
		ready_queue_initialise(queue);
	}
	return queue;
}

void ready_queue_initialise(ready_queue_t * const queue)
{
	if (queue)
	{
		util_memset(queue, 0, sizeof(ready_queue_t));
	}
}

bool_t ready_queue_add(
		ready_queue_t * const queue,
		thread_t * const thread)
{
	if (!queue || !thread || thread->on_ready_queue)
	{
		return false;
	}
	const priority_t priority = thread->priority;
	ready_level_t * const level = &queue->levels[priority];
	thread->ready_next = NULL;
	thread->ready_prev = level->tail;
	if (level->tail)
	{
		level->tail->ready_next = thread;
	}
	else
	{
		level->head = thread;
	}
	level->tail = thread;
	level->size++;
	thread->ready_priority = priority;
	thread->on_ready_queue = true;
	ready_queue_set_bit(queue, priority);
	return true;
}

bool_t ready_queue_remove(
		ready_queue_t * const queue,
		thread_t * const thread)
{
	if (!queue || !thread || !thread->on_ready_queue)
	{
		return false;
	}
	const priority_t priority = thread->ready_priority;
	ready_level_t * const level = &queue->levels[priority];
	kernel_assert("ready queue size is out of step with its threads", level->size > 0);
	if (thread->ready_prev)
	{
		thread->ready_prev->ready_next = thread->ready_next;
	}
	else
	{
		level->head = thread->ready_next;
	}
	if (thread->ready_next)
	{
		thread->ready_next->ready_prev = thread->ready_prev;
	}
	else
	{
		level->tail = thread->ready_prev;
	}
	thread->ready_next = NULL;
	thread->ready_prev = NULL;
	thread->on_ready_queue = false;
	level->size--;
	if (!level->size)
	{
		ready_queue_clear_bit(queue, priority);
	}
	return true;
}

bool_t ready_queue_is_queued(const thread_t * const thread)
{
	return thread && thread->on_ready_queue;
}

bool_t ready_queue_highest(
		const ready_queue_t * const queue,
		priority_t * const priority)
{
	if (!queue || !priority)
	{
		return false;
	}
	for (uint32_t word = READY_QUEUE_BITMAP_WORDS ; word > 0 ; word--)
	{
		const uint32_t bits = queue->bitmap[word - 1];
		if (bits)
		{
			const uint32_t top_bit = (READY_QUEUE_BITMAP_BITS - 1) - (uint32_t)__builtin_clz(bits);
			*priority = (priority_t)(((word - 1) * READY_QUEUE_BITMAP_BITS) + top_bit);
			return true;
		}
	}
	return false;
}

thread_t * ready_queue_front(
		const ready_queue_t * const queue,
		const priority_t priority)
{
	return queue ? queue->levels[priority].head : NULL;
}

uint32_t ready_queue_size(
		const ready_queue_t * const queue,
		const priority_t priority)
{
	return queue ? queue->levels[priority].size : 0;
}

bool_t ready_queue_rotate(
		ready_queue_t * const queue,
		const priority_t priority)
{
	if (!queue || !queue->levels[priority].head)
	{
		return false;
	}
	ready_level_t * const level = &queue->levels[priority];
	thread_t * const first = level->head;
	if (first != level->tail)
	{
		level->head = first->ready_next;
		level->head->ready_prev = NULL;
		first->ready_prev = level->tail;
		first->ready_next = NULL;
		level->tail->ready_next = first;
		level->tail = first;
	}
	return true;
}
