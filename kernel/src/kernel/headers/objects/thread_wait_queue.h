/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef KERNEL_OBJECTS_THREAD_WAIT_QUEUE_H_
#define KERNEL_OBJECTS_THREAD_WAIT_QUEUE_H_

#include "memory/mem_pool.h"
#include "objects/obj_thread.h"

typedef struct thread_wait_queue_t thread_wait_queue_t;

/**
 * Where a thread sits in the wait queue it is blocked on. A thread waits on at
 * most one thing at a time, so it has one link, and the queue pointer says which
 * queue (if any) the other two belong to.
 */
typedef struct thread_wait_link_t
{
	object_thread_t * next;
	object_thread_t * prev;
	thread_wait_queue_t * queue;
} thread_wait_link_t;

/**
 * A FIFO of blocked threads, linked through the threads themselves like the
 * scheduler's ready queues. Nothing here allocates and every operation takes
 * constant time.
 */
typedef struct thread_wait_queue_t
{
	object_thread_t * head;
	object_thread_t * tail;
	uint32_t size;
} thread_wait_queue_t;

thread_wait_queue_t * thread_wait_queue_create(mem_pool_info_t * const pool);

void thread_wait_queue_initialise(thread_wait_queue_t * const queue);

void thread_wait_link_initialise(thread_wait_link_t * const link);

/**
 * Appends the thread to the back of the queue
 * @return false if the thread is already on a wait queue
 */
bool_t thread_wait_queue_push(
		thread_wait_queue_t * const queue,
		object_thread_t * const thread);

/**
 * @return the thread that has waited longest, or NULL if the queue is empty
 */
object_thread_t * thread_wait_queue_front(const thread_wait_queue_t * const queue);

/**
 * Unlinks and returns the front thread, or NULL if the queue is empty
 */
object_thread_t * thread_wait_queue_pop_front(thread_wait_queue_t * const queue);

/**
 * Unlinks the thread from this queue
 * @return false if the thread isn't on this queue
 */
bool_t thread_wait_queue_remove(
		thread_wait_queue_t * const queue,
		object_thread_t * const thread);

/**
 * Unlinks the thread from whichever wait queue it is on
 * @return false if the thread isn't on one
 */
bool_t thread_wait_queue_detach(object_thread_t * const thread);

bool_t thread_wait_queue_contains(
		const thread_wait_queue_t * const queue,
		object_thread_t * const thread);

bool_t thread_wait_queue_is_queued(object_thread_t * const thread);

uint32_t thread_wait_queue_size(const thread_wait_queue_t * const queue);

#endif /* KERNEL_OBJECTS_THREAD_WAIT_QUEUE_H_ */
