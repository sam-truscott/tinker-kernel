/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef KERNEL_SCHEDULER_READY_QUEUE_H_
#define KERNEL_SCHEDULER_READY_QUEUE_H_

#include "config.h"
#include "memory/mem_pool.h"
#include "process/thread.h"

#define READY_QUEUE_BITMAP_BITS 32
#define READY_QUEUE_BITMAP_WORDS ((MAX_PRIORITY / READY_QUEUE_BITMAP_BITS) + 1)

/**
 * The threads of one priority, linked through the threads themselves
 */
typedef struct ready_level_t
{
	thread_t * head;
	thread_t * tail;
	uint32_t size;
} ready_level_t;

/**
 * A round-robin queue for every priority and a bitmap of those that aren't
 * empty. Nothing here allocates, adds and removals take constant time and a
 * thread can only be on one ready queue at a time.
 */
typedef struct ready_queue_t
{
	ready_level_t levels[MAX_PRIORITY + 1];
	uint32_t bitmap[READY_QUEUE_BITMAP_WORDS];
} ready_queue_t;

ready_queue_t * ready_queue_create(mem_pool_info_t * const pool);

void ready_queue_initialise(ready_queue_t * const queue);

/**
 * Appends the thread to the queue of its current priority
 * @return false if the thread is already queued
 */
bool_t ready_queue_add(
		ready_queue_t * const queue,
		thread_t * const thread);

/**
 * Unlinks the thread from the queue it was added to, even if its priority
 * has changed since
 * @return false if the thread isn't queued
 */
bool_t ready_queue_remove(
		ready_queue_t * const queue,
		thread_t * const thread);

bool_t ready_queue_is_queued(const thread_t * const thread);

/**
 * @return false if every queue is empty
 */
bool_t ready_queue_highest(
		const ready_queue_t * const queue,
		priority_t * const priority);

thread_t * ready_queue_front(
		const ready_queue_t * const queue,
		const priority_t priority);

uint32_t ready_queue_size(
		const ready_queue_t * const queue,
		const priority_t priority);

/**
 * Moves the first thread of the priority to the end of its queue
 * @return false if the queue is empty
 */
bool_t ready_queue_rotate(
		ready_queue_t * const queue,
		const priority_t priority);

#endif /* KERNEL_SCHEDULER_READY_QUEUE_H_ */
