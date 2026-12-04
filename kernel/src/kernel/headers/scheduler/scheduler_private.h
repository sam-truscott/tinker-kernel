/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef KERNEL_SCHEDULER_SCHEDULER_PRIVATE_H_
#define KERNEL_SCHEDULER_SCHEDULER_PRIVATE_H_

#include "config.h"
#include "process/thread.h"
#include "scheduler/ready_queue.h"

typedef struct scheduler_t
{
	/**
	 * The current thread being executed by the scheduler
	 */
	thread_t * curr_thread;
	/**
	 * The threads that can run, a round-robin queue for each priority
	 */
	ready_queue_t ready;
	/**
	 * The highest priority with a thread that can run
	 */
	priority_t curr_priority;
	/**
	 * The scheduler's idle thread
	 */
	thread_t * idle_thread;
	/**
	 * Has a scheduler event changed the current thread
	 */
	bool_t eval_new_thread;
} scheduler_t;

#endif /* KERNEL_SCHEDULER_SCHEDULER_PRIVATE_H_ */
