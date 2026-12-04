/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2015] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#pragma GCC diagnostic ignored "-Wunused-function"

#include "scheduler/test_scheduler.h"
#include "kernel_assert.h"
#include "scheduler/scheduler.h"
#include "scheduler/scheduler_private.h"
#include "process/thread.h"
#include "process/thread_private.h"
#include "utils/util_memset.h"
#include "utils/util_memcpy.h"

#define SIZE (1024 * 8)

static void test_scheduler_thread(thread_t * const thread, const priority_t priority)
{
	util_memset(thread, 0, sizeof(thread_t));
	thread->entry_point = (thread_entry_point*)0x123;
	thread->parent = (process_t*)0x456;
	thread->priority = priority;
	thread->state = THREAD_READY;
}

void test_scheduler(void)
{
	mem_pool_info_t * pool = NULL;
	char * pool_mem = (char*)mem_alloc(mem_get_default_pool(), SIZE);
	mem_init_memory_pool(
				(mem_t)pool_mem,
				SIZE,
				&pool);

	scheduler_t * const sch = sch_create_scheduler(pool);
	kernel_assert("scheduler should be non null", sch != NULL);
	kernel_assert("kernel idle thread should be null", sch->idle_thread == NULL);
	kernel_assert("kernel idle thread should be 0", sch->curr_priority == 0);
	kernel_assert("kernel idle thread should be null", sch->curr_thread == NULL);
	kernel_assert("kernel idle thread should be null", sch->curr_queue == sch->priority_queues[0]);

	thread_t idle_thread;
	util_memset(&idle_thread, 0, sizeof(idle_thread));
	idle_thread.context = NULL;
	idle_thread.entry_point = (thread_entry_point*)0x123;
	idle_thread.flags = 0;
	util_memcpy(idle_thread.name, "idle", 4);
	idle_thread.object_number = 56;
	idle_thread.parent = (process_t*)0x456;
	idle_thread.priority = 0;
	idle_thread.state = THREAD_SYSTEM;

	sch_set_kernel_idle_thread(sch, &idle_thread);
	sch_set_current_thread(sch, &idle_thread);
	kernel_assert("kernel idle thread should be 0x123", sch->idle_thread == &idle_thread);

	sch_notify_new_thread(sch, &idle_thread);
	kernel_assert("thread should be 1", sch->curr_priority == 0);
	kernel_assert("thread should be equal", sch->curr_queue == sch->priority_queues[0]);
	queue_t * q = NULL;
	stack_front(sch->queue_stack, (void**)&q);
	kernel_assert("thread should be equal", sch->curr_queue == q);

	sch_set_context_for_next_thread(sch, NULL, THREAD_READY);

	thread_t thread;
	util_memset(&thread, 0, sizeof(thread));
	thread.context = NULL;
	thread.entry_point = (thread_entry_point*)0x123;
	thread.flags = 0;
	util_memcpy(thread.name, "thread", 6);
	thread.object_number = 56;
	thread.parent = (process_t*)0x456;
	thread.priority = 1;
	thread.state = THREAD_READY;

	sch_notify_new_thread(sch, &thread);
	kernel_assert("thread should be 1", sch->curr_priority == 1);
	kernel_assert("thread should be equal", sch->curr_queue == sch->priority_queues[1]);
	q = NULL;
	stack_front(sch->queue_stack, (void**)&q);
	kernel_assert("thread should be equal", sch->curr_queue == q);

	sch_set_context_for_next_thread(sch, NULL, THREAD_READY);
	kernel_assert("thread should be equal", &thread == sch_get_current_thread(sch));

	thread.priority = 2;
	sch_notify_change_priority(sch, &thread, 1);
	kernel_assert("thread should be 2", sch->curr_priority == 2);
	kernel_assert("thread should be equal", sch->curr_queue == sch->priority_queues[2]);

	thread.priority = 1;
	sch_notify_change_priority(sch, &thread, 2);
	kernel_assert("thread should be 1", sch->curr_priority == 1);
	kernel_assert("thread should be equal", sch->curr_queue == sch->priority_queues[1]);

	sch_notify_exit_thread(sch, &thread);
	kernel_assert("thread should be 0", sch->curr_priority == 0);
	kernel_assert("thread should be equal", sch->curr_queue == sch->priority_queues[0]);
	q = NULL;
	stack_front(sch->queue_stack, (void**)&q);
	kernel_assert("thread should be equal", sch->curr_queue == q);

	sch_set_context_for_next_thread(sch, NULL, THREAD_READY);
	kernel_assert("thread should be equal", &idle_thread == sch_get_current_thread(sch));

	/* a lower priority thread's queue goes between the queues below and above it */
	thread_t low;
	thread_t mid;
	thread_t high;
	test_scheduler_thread(&low, 1);
	test_scheduler_thread(&mid, 3);
	test_scheduler_thread(&high, 5);
	sch_notify_new_thread(sch, &low);
	sch_notify_new_thread(sch, &high);
	sch_notify_new_thread(sch, &mid);
	kernel_assert("high should run", sch->curr_priority == 5);
	q = NULL;
	kernel_assert("should get", stack_get(sch->queue_stack, 2, (void**)&q));
	kernel_assert("mid should be below high", q == sch->priority_queues[3]);
	sch_notify_exit_thread(sch, &high);
	kernel_assert("mid should run after high", sch->curr_priority == 3);
	sch_notify_exit_thread(sch, &mid);
	kernel_assert("low should run after mid", sch->curr_priority == 1);
	sch_notify_exit_thread(sch, &low);
	kernel_assert("idle should run after low", sch->curr_priority == 0);

	/* lowering the only thread above idle must keep it on the stack */
	test_scheduler_thread(&high, 5);
	sch_notify_new_thread(sch, &high);
	high.priority = 3;
	sch_notify_change_priority(sch, &high, 5);
	kernel_assert("lowered thread should run", sch->curr_priority == 3);
	kernel_assert("lowered thread's queue", sch->curr_queue == sch->priority_queues[3]);
	sch_notify_exit_thread(sch, &high);
	kernel_assert("idle should run", sch->curr_priority == 0);

	/* raising a thread to a level still below the running one must not pre-empt it */
	test_scheduler_thread(&high, 5);
	test_scheduler_thread(&low, 1);
	sch_notify_new_thread(sch, &high);
	sch_notify_new_thread(sch, &low);
	sch_set_context_for_next_thread(sch, NULL, THREAD_READY);
	kernel_assert("high should be running", &high == sch_get_current_thread(sch));
	low.priority = 3;
	sch_notify_change_priority(sch, &low, 1);
	kernel_assert("priority should stay at the running thread's", sch->curr_priority == 5);
	kernel_assert("no re-evaluation is needed", !sch->eval_new_thread);
	sch_set_context_for_next_thread(sch, NULL, THREAD_READY);
	kernel_assert("high should still be running", &high == sch_get_current_thread(sch));
	sch_notify_exit_thread(sch, &high);
	kernel_assert("raised thread should run after high", sch->curr_priority == 3);
	sch_set_context_for_next_thread(sch, NULL, THREAD_READY);
	kernel_assert("raised thread should be running", &low == sch_get_current_thread(sch));
	sch_notify_exit_thread(sch, &low);
	kernel_assert("idle should run", sch->curr_priority == 0);

	// TODO sch_terminate_current_thread

	mem_free(mem_get_default_pool(), pool_mem);
}
