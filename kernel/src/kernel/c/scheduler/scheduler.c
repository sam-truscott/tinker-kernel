/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "scheduler/scheduler.h"
#include "scheduler/scheduler_private.h"

#include "tgt.h"
#include "board_support.h"

#include "kernel_assert.h"
#include "kernel_panic.h"
#include "process/process_list.h"
#include "objects/object_table.h"
#include "objects/obj_semaphore.h"
#include "utils/util_memcpy.h"
#include "utils/util_memset.h"
#include "console/print_out.h"

static void sch_refresh_priority(scheduler_t * const scheduler)
{
	priority_t highest = 0;
	scheduler->curr_priority = ready_queue_highest(&scheduler->ready, &highest) ? highest : 0;
}

scheduler_t * sch_create_scheduler(mem_pool_info_t * const pool)
{
	scheduler_t * const sch = mem_alloc(pool, sizeof(scheduler_t));
	if (sch)
	{
		util_memset(sch, 0, sizeof(scheduler_t));
		ready_queue_initialise(&sch->ready);
		sch->eval_new_thread = false;
	}
	return sch;
}

void sch_set_kernel_idle_thread(scheduler_t * const sch, thread_t * const idle_thread)
{
	if (sch)
	{
		sch->idle_thread = idle_thread;
	}
}

void sch_notify_new_thread(scheduler_t * const scheduler, thread_t * const t)
{
	if (!scheduler || !t)
	{
		return;
	}
	const priority_t previous_priority = scheduler->curr_priority;
	if (ready_queue_add(&scheduler->ready, t))
	{
		debug_print(SCHEDULING, "Scheduler: New thread (%s) with priority (%d)\n", thread_get_name(t), thread_get_priority(t));
		sch_refresh_priority(scheduler);
		if (thread_get_priority(t) > previous_priority)
		{
			scheduler->eval_new_thread = true;
		}
	}
	debug_print(SCHEDULING, "Scheduler: New priority, now (%d)\n", scheduler->curr_priority);
}

void sch_notify_exit_thread(scheduler_t * const scheduler, thread_t * const t)
{
	if (!scheduler || !t)
	{
		return;
	}
	if (ready_queue_remove(&scheduler->ready, t))
	{
		debug_print(SCHEDULING, "Scheduler: Exit thread (%s) with priority (%d)\n", thread_get_name(t), thread_get_priority(t));
		scheduler->eval_new_thread = true;
		sch_refresh_priority(scheduler);
	}
	debug_print(SCHEDULING, "Scheduler: Exit priority, now (%d)\n", scheduler->curr_priority);
}

void sch_notify_terminated(scheduler_t * const scheduler, thread_t * const t)
{
	if (scheduler && scheduler->curr_thread == t)
	{
		scheduler->curr_thread = NULL;
	}
}

bool_t sch_has_thread(
		const scheduler_t * const scheduler,
		const thread_t * const t)
{
	return scheduler && t
			&& (ready_queue_is_queued(t) || scheduler->curr_thread == t || scheduler->idle_thread == t);
}

void sch_notify_pause_thread(scheduler_t * const scheduler, thread_t * const t)
{
	sch_notify_exit_thread(scheduler, t);
}

void sch_notify_resume_thread(scheduler_t * const scheduler, thread_t * const t)
{
	sch_notify_new_thread(scheduler, t);
}

void sch_notify_change_priority(
		scheduler_t * const scheduler,
		thread_t * const t,
		const priority_t original_priority)
{
	/* the queue remembers which priority the thread was added at */
	(void)original_priority;
	if (!scheduler || !t)
	{
		return;
	}
	/* a thread that isn't queued is placed by its new priority when it resumes */
	if (ready_queue_is_queued(t))
	{
		debug_print(SCHEDULING, "Scheduler: Change thread (%s) with priority (%d)\n", thread_get_name(t), thread_get_priority(t));
		const priority_t previous_priority = scheduler->curr_priority;
		ready_queue_remove(&scheduler->ready, t);
		ready_queue_add(&scheduler->ready, t);
		sch_refresh_priority(scheduler);
		if (scheduler->curr_priority != previous_priority)
		{
			scheduler->eval_new_thread = true;
		}
	}
	debug_print(SCHEDULING, "Scheduler: Change priority, now (%d)\n", scheduler->curr_priority);
}

void sch_terminate_current_thread(
		scheduler_t * const scheduler,
		const tgt_context_t * const context)
{
	thread_t * const thread = sch_get_current_thread(scheduler);
	kernel_assert("Attempted to terminate idle thread\n", thread!=scheduler->idle_thread);
	if (thread)
	{
		thread_set_state(thread, THREAD_TERMINATED);
		thread_save_context(thread, context);
		sch_notify_exit_thread(scheduler, thread);
	}
}

thread_t * sch_get_current_thread(scheduler_t * const scheduler)
{
	return scheduler->curr_thread;
}

void sch_set_current_thread(scheduler_t * const scheduler, thread_t * const thread)
{
	if (thread)
	{
		scheduler->curr_thread = thread;
	}
}

void sch_set_context_for_next_thread(
		scheduler_t * const scheduler,
		tgt_context_t * const context,
		const thread_state_t thread_state)
{
	thread_t * const current_thread = scheduler->curr_thread;

	/* the head of the highest priority queue runs next, then goes to the back (round-robin) */
	sch_refresh_priority(scheduler);
	scheduler->curr_thread = ready_queue_front(&scheduler->ready, scheduler->curr_priority);
	if (scheduler->curr_thread)
	{
		const bool_t reorder_ok = ready_queue_rotate(&scheduler->ready, scheduler->curr_priority);
		kernel_assert("re-ordering of priority queue failed", reorder_ok);
		const thread_state_t state = thread_get_state(scheduler->curr_thread);
		kernel_assert(
				"a thread on the ready queue isn't runnable",
				state == THREAD_READY || state == THREAD_SYSTEM || state == THREAD_RUNNING);
		// FIXME setting it to THREAD_RUNNING if it's already RUNNING?
		thread_set_state(scheduler->curr_thread, THREAD_RUNNING);
	}

	// if there's no current, default to idle
	if (scheduler->curr_thread == NULL)
	{
		scheduler->curr_thread = scheduler->idle_thread;
	}

	// the thread changed so save the state of the previous thread
	if ((current_thread != scheduler->curr_thread) || scheduler->eval_new_thread)
	{
		scheduler->eval_new_thread = false;
		if (thread_state == THREAD_RUNNING)
		{
			thread_set_state(current_thread, THREAD_READY);
		}
		if (thread_state != THREAD_DEAD)
		{
			thread_save_context(current_thread, context);
		}
		// load in the state of the new thread
		tgt_prepare_context(
				context,
				scheduler->curr_thread,
				/* FIXME if thread has been deleted the process will be gone
				 * and potenatially the process is dead too if all threads have gone */
				thread_get_parent(current_thread));
	}
	if (is_debug_enabled(SCHEDULING))
	{
		debug_print(SCHEDULING, "Scheduler: Current Thread is %s, new Thread is %s\n",
				current_thread == NULL ? "NULL" : thread_get_name(current_thread),
				scheduler->curr_thread == NULL ? "NULL" : thread_get_name(scheduler->curr_thread));
		debug_print(SCHEDULING, "Scheduler: Switching to %s\n", scheduler->curr_thread == NULL ? "NULL" : thread_get_name(scheduler->curr_thread));
		debug_print(SCHEDULING_TRACE, "Scheduler: Current queue size is %d\n", ready_queue_size(&scheduler->ready, scheduler->curr_priority));
	}
	if (ready_queue_size(&scheduler->ready, scheduler->curr_priority) > 1)
	{
		bsp_enable_schedule_timer();
	}
	kernel_assert("Scheduler couldn't get next thread", scheduler->curr_thread != NULL);
}
