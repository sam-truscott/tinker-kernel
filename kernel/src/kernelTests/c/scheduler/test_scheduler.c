/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "scheduler/test_scheduler.h"
#include "kernel_assert.h"
#include "scheduler/scheduler.h"
#include "scheduler/scheduler_private.h"
#include "process/thread.h"
#include "process/thread_private.h"
#include "utils/util_memset.h"
#include "utils/util_memcpy.h"

#define SIZE (sizeof(scheduler_t) + (1024 * 8))

static void test_scheduler_priority_order(scheduler_t * const sch);

static void test_scheduler_round_robin(scheduler_t * const sch);

static void test_scheduler_unlink(scheduler_t * const sch);

static void test_scheduler_repeated_notifications(scheduler_t * const sch);

static void test_scheduler_change_priority(scheduler_t * const sch);

static void test_scheduler_rise_below_running(scheduler_t * const sch);

static void test_scheduler_paused_thread(scheduler_t * const sch);

static void test_scheduler_references(scheduler_t * const sch);

static void test_scheduler_thread(thread_t * const thread, const priority_t priority)
{
	util_memset(thread, 0, sizeof(thread_t));
	thread->entry_point = (thread_entry_point*)0x123;
	thread->parent = (process_t*)0x456;
	thread->priority = priority;
	thread->state = THREAD_READY;
}

static thread_t * test_scheduler_next(scheduler_t * const sch)
{
	sch_set_context_for_next_thread(sch, NULL, THREAD_READY);
	return sch_get_current_thread(sch);
}

static void test_scheduler_only_idle(scheduler_t * const sch)
{
	kernel_assert("only idle should be left", sch->curr_priority == 0);
	kernel_assert("idle should be the only thread", ready_queue_size(&sch->ready, 0) == 1);
	kernel_assert("idle should run", test_scheduler_next(sch) == sch->idle_thread);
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
	kernel_assert("priority should be 0", sch->curr_priority == 0);
	kernel_assert("current thread should be null", sch->curr_thread == NULL);
	kernel_assert("nothing should be ready", ready_queue_size(&sch->ready, 0) == 0);
	const mem_t allocated = mem_get_allocd_size(pool);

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
	kernel_assert("kernel idle thread should be set", sch->idle_thread == &idle_thread);

	sch_notify_new_thread(sch, &idle_thread);
	test_scheduler_only_idle(sch);

	test_scheduler_priority_order(sch);
	test_scheduler_round_robin(sch);
	test_scheduler_unlink(sch);
	test_scheduler_repeated_notifications(sch);
	test_scheduler_change_priority(sch);
	test_scheduler_rise_below_running(sch);
	test_scheduler_paused_thread(sch);
	test_scheduler_references(sch);
	kernel_assert("scheduling should never allocate", mem_get_allocd_size(pool) == allocated);

	// TODO sch_terminate_current_thread

	mem_free(mem_get_default_pool(), pool_mem);
}

static void test_scheduler_priority_order(scheduler_t * const sch)
{
	thread_t low;
	thread_t mid;
	thread_t high;
	test_scheduler_thread(&low, 1);
	test_scheduler_thread(&mid, 3);
	test_scheduler_thread(&high, 5);
	sch_notify_new_thread(sch, &low);
	sch_notify_new_thread(sch, &high);
	sch_notify_new_thread(sch, &mid);
	kernel_assert("high should be the priority", sch->curr_priority == 5);
	kernel_assert("high should run", test_scheduler_next(sch) == &high);
	sch_notify_exit_thread(sch, &high);
	kernel_assert("mid should be the priority after high", sch->curr_priority == 3);
	kernel_assert("mid should run", test_scheduler_next(sch) == &mid);
	sch_notify_exit_thread(sch, &mid);
	kernel_assert("low should be the priority after mid", sch->curr_priority == 1);
	kernel_assert("low should run", test_scheduler_next(sch) == &low);
	sch_notify_exit_thread(sch, &low);
	test_scheduler_only_idle(sch);
}

static void test_scheduler_round_robin(scheduler_t * const sch)
{
	thread_t first;
	thread_t second;
	thread_t third;
	test_scheduler_thread(&first, 2);
	test_scheduler_thread(&second, 2);
	test_scheduler_thread(&third, 2);
	sch_notify_new_thread(sch, &first);
	sch_notify_new_thread(sch, &second);
	sch_notify_new_thread(sch, &third);
	for (uint32_t lap = 0 ; lap < 2 ; lap++)
	{
		kernel_assert("first should run", test_scheduler_next(sch) == &first);
		kernel_assert("second should run", test_scheduler_next(sch) == &second);
		kernel_assert("third should run", test_scheduler_next(sch) == &third);
	}
	sch_notify_exit_thread(sch, &first);
	sch_notify_exit_thread(sch, &second);
	sch_notify_exit_thread(sch, &third);
	test_scheduler_only_idle(sch);
}

static void test_scheduler_unlink(scheduler_t * const sch)
{
	thread_t first;
	thread_t second;
	thread_t third;
	test_scheduler_thread(&first, 4);
	test_scheduler_thread(&second, 4);
	test_scheduler_thread(&third, 4);
	sch_notify_new_thread(sch, &first);
	sch_notify_new_thread(sch, &second);
	sch_notify_new_thread(sch, &third);

	sch_notify_exit_thread(sch, &second);
	kernel_assert("first should run after the middle leaves", test_scheduler_next(sch) == &first);
	kernel_assert("third should run after the middle leaves", test_scheduler_next(sch) == &third);
	sch_notify_exit_thread(sch, &first);
	kernel_assert("only third should be left", ready_queue_size(&sch->ready, 4) == 1);
	kernel_assert("third should run", test_scheduler_next(sch) == &third);
	sch_notify_new_thread(sch, &first);
	sch_notify_exit_thread(sch, &first);
	sch_notify_exit_thread(sch, &third);
	kernel_assert("the priority drops when its queue empties", sch->curr_priority == 0);
	test_scheduler_only_idle(sch);
}

static void test_scheduler_repeated_notifications(scheduler_t * const sch)
{
	thread_t thread;
	test_scheduler_thread(&thread, 3);
	sch_notify_new_thread(sch, &thread);
	kernel_assert("thread should run", test_scheduler_next(sch) == &thread);
	kernel_assert("evaluation should be done", !sch->eval_new_thread);

	sch_notify_new_thread(sch, &thread);
	kernel_assert("adding it again should change nothing", ready_queue_size(&sch->ready, 3) == 1);
	kernel_assert("adding it again should not evaluate", !sch->eval_new_thread);

	sch_notify_exit_thread(sch, &thread);
	kernel_assert("idle should be next", test_scheduler_next(sch) == sch->idle_thread);
	sch_notify_exit_thread(sch, &thread);
	kernel_assert("the second exit should change nothing", !sch->eval_new_thread);
	kernel_assert("the second exit should keep idle", sch->curr_priority == 0);

	thread_t never_added;
	test_scheduler_thread(&never_added, 3);
	sch_notify_exit_thread(sch, &never_added);
	kernel_assert("exit of a thread that isn't queued should change nothing", !sch->eval_new_thread);
	test_scheduler_only_idle(sch);
}

static void test_scheduler_change_priority(scheduler_t * const sch)
{
	thread_t thread;
	test_scheduler_thread(&thread, 1);
	sch_notify_new_thread(sch, &thread);
	kernel_assert("thread should run", test_scheduler_next(sch) == &thread);

	thread.priority = 2;
	sch_notify_change_priority(sch, &thread, 1);
	kernel_assert("priority should rise", sch->curr_priority == 2);
	kernel_assert("rise should evaluate", sch->eval_new_thread);
	kernel_assert("old level should be empty", ready_queue_size(&sch->ready, 1) == 0);

	thread.priority = 1;
	sch_notify_change_priority(sch, &thread, 2);
	kernel_assert("priority should fall", sch->curr_priority == 1);
	kernel_assert("thread should still run", test_scheduler_next(sch) == &thread);

	sch_notify_exit_thread(sch, &thread);
	test_scheduler_only_idle(sch);

	/* lowering the only thread above idle must keep it scheduled */
	thread_t high;
	test_scheduler_thread(&high, 5);
	sch_notify_new_thread(sch, &high);
	high.priority = 3;
	sch_notify_change_priority(sch, &high, 5);
	kernel_assert("lowered thread should run", sch->curr_priority == 3);
	kernel_assert("lowered thread should be next", test_scheduler_next(sch) == &high);
	sch_notify_exit_thread(sch, &high);
	test_scheduler_only_idle(sch);

	/* dropping the running thread below a peer that stays at its old level must switch to the peer */
	thread_t running;
	thread_t peer;
	test_scheduler_thread(&running, 4);
	test_scheduler_thread(&peer, 4);
	sch_notify_new_thread(sch, &running);
	sch_notify_new_thread(sch, &peer);
	kernel_assert("running should run", test_scheduler_next(sch) == &running);
	running.priority = 2;
	sch_notify_change_priority(sch, &running, 4);
	kernel_assert("the peer should run next", test_scheduler_next(sch) == &peer);
	kernel_assert("the peer should keep the priority", sch->curr_priority == 4);
	sch_notify_exit_thread(sch, &peer);
	kernel_assert("the dropped thread should run after the peer", test_scheduler_next(sch) == &running);
	sch_notify_exit_thread(sch, &running);
	test_scheduler_only_idle(sch);
}

static void test_scheduler_rise_below_running(scheduler_t * const sch)
{
	thread_t high;
	thread_t low;
	test_scheduler_thread(&high, 5);
	test_scheduler_thread(&low, 1);
	sch_notify_new_thread(sch, &high);
	sch_notify_new_thread(sch, &low);
	kernel_assert("high should be running", test_scheduler_next(sch) == &high);

	low.priority = 3;
	sch_notify_change_priority(sch, &low, 1);
	kernel_assert("priority should stay at the running thread's", sch->curr_priority == 5);
	kernel_assert("no re-evaluation is needed", !sch->eval_new_thread);
	kernel_assert("high should still be running", test_scheduler_next(sch) == &high);

	sch_notify_exit_thread(sch, &high);
	kernel_assert("raised thread should be the priority after high", sch->curr_priority == 3);
	kernel_assert("raised thread should be running", test_scheduler_next(sch) == &low);
	sch_notify_exit_thread(sch, &low);
	test_scheduler_only_idle(sch);
}

static void test_scheduler_paused_thread(scheduler_t * const sch)
{
	thread_t thread;
	test_scheduler_thread(&thread, 2);
	sch_notify_new_thread(sch, &thread);
	kernel_assert("thread should run", test_scheduler_next(sch) == &thread);

	thread.state = THREAD_WAITING;
	sch_notify_pause_thread(sch, &thread);
	kernel_assert("paused thread should leave the queue", !ready_queue_is_queued(&thread));
	kernel_assert("idle should be the priority", sch->curr_priority == 0);

	thread.priority = 6;
	sch_notify_change_priority(sch, &thread, 2);
	kernel_assert("a paused thread should not be queued by a priority change", !ready_queue_is_queued(&thread));
	kernel_assert("a paused thread should not change the priority", sch->curr_priority == 0);

	thread.state = THREAD_READY;
	sch_notify_resume_thread(sch, &thread);
	kernel_assert("resumed thread should use its new priority", sch->curr_priority == 6);
	kernel_assert("resumed thread should run", test_scheduler_next(sch) == &thread);
	sch_notify_exit_thread(sch, &thread);
	test_scheduler_only_idle(sch);
}

static void test_scheduler_references(scheduler_t * const sch)
{
	thread_t thread;
	test_scheduler_thread(&thread, 2);
	kernel_assert("a new thread should be unknown", !sch_has_thread(sch, &thread));
	kernel_assert("idle should always be known", sch_has_thread(sch, sch->idle_thread));
	kernel_assert("nothing should be unknown to nothing", !sch_has_thread(NULL, &thread) && !sch_has_thread(sch, NULL));

	sch_notify_new_thread(sch, &thread);
	kernel_assert("a queued thread should be known", sch_has_thread(sch, &thread));
	kernel_assert("the thread should run", test_scheduler_next(sch) == &thread);

	thread.state = THREAD_WAITING;
	sch_notify_pause_thread(sch, &thread);
	kernel_assert("the running thread should still be known after leaving the queue", sch_has_thread(sch, &thread));
	sch_notify_terminated(sch, &thread);
	kernel_assert("a thread that left and isn't current should be unknown", !sch_has_thread(sch, &thread));
	test_scheduler_only_idle(sch);
}
