/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "objects/thread_wait_queue.h"

#include "kernel_assert.h"
#include "utils/util_memset.h"

thread_wait_queue_t * thread_wait_queue_create(mem_pool_info_t * const pool)
{
	thread_wait_queue_t * const queue = mem_alloc(pool, sizeof(thread_wait_queue_t));
	if (queue)
	{
		thread_wait_queue_initialise(queue);
	}
	return queue;
}

void thread_wait_queue_initialise(thread_wait_queue_t * const queue)
{
	if (queue)
	{
		util_memset(queue, 0, sizeof(thread_wait_queue_t));
	}
}

void thread_wait_link_initialise(thread_wait_link_t * const link)
{
	if (link)
	{
		util_memset(link, 0, sizeof(thread_wait_link_t));
	}
}

bool_t thread_wait_queue_push(
		thread_wait_queue_t * const queue,
		object_thread_t * const thread)
{
	if (!queue || !thread || thread_wait_queue_is_queued(thread))
	{
		return false;
	}
	thread_wait_link_t * const link = obj_thread_get_wait_link(thread);
	link->next = NULL;
	link->prev = queue->tail;
	if (queue->tail)
	{
		obj_thread_get_wait_link(queue->tail)->next = thread;
	}
	else
	{
		queue->head = thread;
	}
	queue->tail = thread;
	link->queue = queue;
	queue->size++;
	return true;
}

object_thread_t * thread_wait_queue_front(const thread_wait_queue_t * const queue)
{
	return queue ? queue->head : NULL;
}

object_thread_t * thread_wait_queue_pop_front(thread_wait_queue_t * const queue)
{
	object_thread_t * const front = queue ? queue->head : NULL;
	if (front)
	{
		thread_wait_queue_remove(queue, front);
	}
	return front;
}

bool_t thread_wait_queue_remove(
		thread_wait_queue_t * const queue,
		object_thread_t * const thread)
{
	if (!queue || !thread_wait_queue_contains(queue, thread))
	{
		return false;
	}
	kernel_assert("wait queue size is out of step with its threads\n", queue->size > 0);
	thread_wait_link_t * const link = obj_thread_get_wait_link(thread);
	if (link->prev)
	{
		obj_thread_get_wait_link(link->prev)->next = link->next;
	}
	else
	{
		queue->head = link->next;
	}
	if (link->next)
	{
		obj_thread_get_wait_link(link->next)->prev = link->prev;
	}
	else
	{
		queue->tail = link->prev;
	}
	thread_wait_link_initialise(link);
	queue->size--;
	return true;
}

bool_t thread_wait_queue_detach(object_thread_t * const thread)
{
	return thread && thread_wait_queue_remove(obj_thread_get_wait_link(thread)->queue, thread);
}

bool_t thread_wait_queue_contains(
		const thread_wait_queue_t * const queue,
		object_thread_t * const thread)
{
	return queue && thread && obj_thread_get_wait_link(thread)->queue == queue;
}

bool_t thread_wait_queue_is_queued(object_thread_t * const thread)
{
	return thread && obj_thread_get_wait_link(thread)->queue != NULL;
}

uint32_t thread_wait_queue_size(const thread_wait_queue_t * const queue)
{
	return queue ? queue->size : 0;
}
