/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "scheduler/test_thread_teardown.h"

#include "kernel_assert.h"
#include "objects/object_table.h"
#include "objects/obj_thread.h"
#include "objects/obj_timer.h"
#include "process/process_list.h"
#include "process/process_private.h"
#include "process/thread_private.h"
#include "scheduler/scheduler.h"
#include "scheduler/scheduler_private.h"
#include "time/alarm_manager.h"
#include "utils/util_memset.h"

#define SIZE (1024 * 128)
#define STACK 0x400
#define LEVEL 3

typedef struct teardown_fixture_t
{
	mem_pool_info_t * pool;
	scheduler_t * scheduler;
	proc_list_t * list;
	thread_t * idle;
} teardown_fixture_t;

static void test_teardown_current_thread(const teardown_fixture_t * const fixture);

static void test_teardown_paused_thread(const teardown_fixture_t * const fixture);

static void test_teardown_timer(const teardown_fixture_t * const fixture);

static void test_teardown_process_exit(const teardown_fixture_t * const fixture);

static void test_teardown_fired_timer(const teardown_fixture_t * const fixture);

static void test_teardown_terminated(const teardown_fixture_t * const fixture);

/* stands in for the hardware timer so a test can fire the next alarm */
static timer_callback * test_teardown_alarm_callback = NULL;
static void * test_teardown_alarm_param = NULL;

static void test_teardown_timer_setup(
		const timer_param_t usr_data,
		const tinker_time_t * const timeout,
		timer_callback * const call_back,
		void * const param)
{
	(void)usr_data;
	(void)timeout;
	test_teardown_alarm_callback = call_back;
	test_teardown_alarm_param = param;
}

static void test_teardown_timer_cancel(const timer_param_t usr_data)
{
	(void)usr_data;
}

static void test_teardown_timer_callback(const void * const usr_data)
{
	(void)usr_data;
}

static thread_t * test_teardown_next(scheduler_t * const sch)
{
	sch_set_context_for_next_thread(sch, NULL, THREAD_READY);
	return sch_get_current_thread(sch);
}

/* runs threads in turn until the one is running, giving up after a lap of the level */
static bool_t test_teardown_run_until(
		scheduler_t * const sch,
		const thread_t * const thread)
{
	const uint32_t threads = ready_queue_size(&sch->ready, LEVEL);
	for (uint32_t turn = 0 ; turn < threads ; turn++)
	{
		if (test_teardown_next(sch) == thread)
		{
			return true;
		}
	}
	return false;
}

static thread_t * test_teardown_thread(
		process_t * const process,
		const char * const name)
{
	thread_t * thread = NULL;
	kernel_assert("thread should be created",
			proc_create_thread(process, name, NULL, LEVEL, STACK, 0, NULL, &thread) == NO_ERROR);
	return thread;
}

static object_thread_t * test_teardown_object(
		process_t * const process,
		const thread_t * const thread)
{
	object_thread_t * const object = obj_cast_thread(
			obj_get_object(process_get_object_table(process), thread_get_object_no(thread)));
	kernel_assert("thread object should exist", object != NULL);
	return object;
}

static void test_teardown_exit(
		process_t * const process,
		thread_t * const thread)
{
	object_thread_t * const object = test_teardown_object(process, thread);
	const object_number_t oid = obj_thread_get_oid(object);
	process_thread_exit(process, thread);
	obj_exit_thread(object);
	obj_remove_object(process_get_object_table(process), oid);
}

static process_t * test_teardown_process(
		const teardown_fixture_t * const fixture,
		const char * const name)
{
	tinker_meminfo_t meminfo;
	util_memset(&meminfo, 0, sizeof(meminfo));
	meminfo.heap_size = 4096;
	meminfo.stack_size = 4096;
	process_t * process = NULL;
	sch_set_current_thread(fixture->scheduler, fixture->idle);
	kernel_assert("process should be created",
			proc_create_process(fixture->list, name, "task", NULL, LEVEL, &meminfo, 0, NULL, 0, &process) == NO_ERROR);
	return process;
}

static void test_teardown_finish(
		const teardown_fixture_t * const fixture,
		process_t * const process)
{
	test_teardown_exit(process, process_get_main_thread(process));
	process_exit(process);
	proc_delete_proc(fixture->list, process);
	kernel_assert("nothing should be left at the level", ready_queue_size(&fixture->scheduler->ready, LEVEL) == 0);
}

static thread_t * test_teardown_timer_thread(const process_t * const process)
{
	for (uint32_t index = 0 ; index < MAX_THREADS ; index++)
	{
		thread_t * const thread = process->threads[index];
		if (thread && (thread_get_flags(thread) & THREAD_FLAG_TIMER))
		{
			return thread;
		}
	}
	return NULL;
}

void test_thread_teardown(void)
{
	char * const pool_mem = (char*)mem_alloc(mem_get_default_pool(), SIZE);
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
	idle.state = THREAD_SYSTEM;
	sch_set_kernel_idle_thread(sch, &idle);
	sch_set_current_thread(sch, &idle);
	sch_notify_new_thread(sch, &idle);

	const teardown_fixture_t fixture = {
			.pool = pool,
			.scheduler = sch,
			.list = list,
			.idle = &idle };
	test_teardown_current_thread(&fixture);
	test_teardown_paused_thread(&fixture);
	test_teardown_timer(&fixture);
	test_teardown_process_exit(&fixture);
	test_teardown_fired_timer(&fixture);
	test_teardown_terminated(&fixture);

	mem_free(mem_get_default_pool(), pool_mem);
}

static void test_teardown_current_thread(const teardown_fixture_t * const fixture)
{
	scheduler_t * const sch = fixture->scheduler;
	process_t * const process = test_teardown_process(fixture, "current");
	thread_t * const thread = test_teardown_thread(process, "current");
	const uint32_t queued = ready_queue_size(&sch->ready, LEVEL);
	kernel_assert("the thread should be queued", ready_queue_is_queued(thread));
	kernel_assert("the thread should be running", test_teardown_run_until(sch, thread));

	test_teardown_exit(process, thread);
	kernel_assert("the exited thread should not be the current thread", sch_get_current_thread(sch) == NULL);
	kernel_assert("the exited thread should have left the queue", ready_queue_size(&sch->ready, LEVEL) == queued - 1);
	sch_set_context_for_next_thread(sch, NULL, THREAD_DEAD);
	kernel_assert("another thread should run", sch_get_current_thread(sch) != NULL);

	sch_set_current_thread(sch, fixture->idle);
	test_teardown_finish(fixture, process);
}

static void test_teardown_paused_thread(const teardown_fixture_t * const fixture)
{
	scheduler_t * const sch = fixture->scheduler;
	process_t * const process = test_teardown_process(fixture, "paused");
	thread_t * const thread = test_teardown_thread(process, "paused");
	const uint32_t queued = ready_queue_size(&sch->ready, LEVEL);

	thread_set_state(thread, THREAD_WAITING);
	sch_notify_pause_thread(sch, thread);
	kernel_assert("the paused thread should leave the queue", !ready_queue_is_queued(thread));
	kernel_assert("one thread should have left", ready_queue_size(&sch->ready, LEVEL) == queued - 1);

	test_teardown_exit(process, thread);
	kernel_assert("exiting a paused thread should change nothing", ready_queue_size(&sch->ready, LEVEL) == queued - 1);

	test_teardown_finish(fixture, process);
}

/*
 * A timer tells the scheduler its thread has left, then the thread's exit does too. A woken
 * timer's thread is queued here by hand: a timer that has really fired has no callback left,
 * so it deletes nothing, and its thread exits itself.
 */
static void test_teardown_timer(const teardown_fixture_t * const fixture)
{
	scheduler_t * const sch = fixture->scheduler;
	process_t * const process = test_teardown_process(fixture, "timer");
	alarm_manager_t * const alarms = alarm_initialse(fixture->pool, NULL);
	const uint32_t queued = ready_queue_size(&sch->ready, LEVEL);
	object_number_t oid = INVALID_OBJECT_ID;
	kernel_assert("the timer should be created",
			obj_create_timer(sch, alarms, process, &oid, LEVEL, 1, 0, test_teardown_timer_callback, NULL) == NO_ERROR);
	thread_t * const thread = test_teardown_timer_thread(process);
	kernel_assert("the timer should have a thread", thread != NULL);
	kernel_assert("the timer's thread should wait", !ready_queue_is_queued(thread));
	kernel_assert("the waiting thread should not be queued", ready_queue_size(&sch->ready, LEVEL) == queued);

	thread_set_state(thread, THREAD_READY);
	sch_notify_resume_thread(sch, thread);
	kernel_assert("the woken thread should be queued", ready_queue_size(&sch->ready, LEVEL) == queued + 1);

	object_timer_t * const timer = obj_cast_timer(obj_get_object(process_get_object_table(process), oid));
	kernel_assert("the timer should exist", timer != NULL);
	kernel_assert("the timer should delete", obj_delete_timer(timer) == NO_ERROR);
	obj_remove_object(process_get_object_table(process), oid);
	kernel_assert("the timer's thread should have left the queue", ready_queue_size(&sch->ready, LEVEL) == queued);

	test_teardown_finish(fixture, process);
}

/* the threads of other processes either side of a killed process's must keep their links */
static void test_teardown_process_exit(const teardown_fixture_t * const fixture)
{
	scheduler_t * const sch = fixture->scheduler;
	process_t * const killed = test_teardown_process(fixture, "killed");
	process_t * const survivor = test_teardown_process(fixture, "survivor");
	thread_t * const killed_second = test_teardown_thread(killed, "killed2");
	thread_t * const survivor_second = test_teardown_thread(survivor, "survivor2");
	test_teardown_thread(killed, "killed3");
	thread_t * const survivor_main = process_get_main_thread(survivor);
	kernel_assert("all five should be queued", ready_queue_size(&sch->ready, LEVEL) == 5);
	kernel_assert("a thread of the process should be running", test_teardown_run_until(sch, killed_second));

	process_exit(killed);
	proc_delete_proc(fixture->list, killed);
	kernel_assert("the killed process's threads should have left", ready_queue_size(&sch->ready, LEVEL) == 2);
	kernel_assert("the current thread should be cleared", sch_get_current_thread(sch) == NULL);
	kernel_assert("the survivors should keep their order", ready_queue_front(&sch->ready, LEVEL) == survivor_second);
	kernel_assert("the first survivor should link to the second", survivor_second->ready_next == survivor_main);
	kernel_assert("the second survivor should link back", survivor_main->ready_prev == survivor_second);
	kernel_assert("the first survivor should be the head", survivor_second->ready_prev == NULL);
	kernel_assert("the second survivor should be the tail", survivor_main->ready_next == NULL);

	kernel_assert("a survivor should run", test_teardown_next(sch) == survivor_second);
	kernel_assert("the other survivor should run", test_teardown_next(sch) == survivor_main);
	process_exit(survivor);
	proc_delete_proc(fixture->list, survivor);
	kernel_assert("nothing should be left at the level", ready_queue_size(&sch->ready, LEVEL) == 0);
	kernel_assert("idle should run", test_teardown_next(sch) == fixture->idle);
}

/* a fired timer's thread is queued and no timer deletes it, so the process's exit must take it off the scheduler */
static void test_teardown_fired_timer(const teardown_fixture_t * const fixture)
{
	scheduler_t * const sch = fixture->scheduler;
	process_t * const killed = test_teardown_process(fixture, "fired");
	process_t * const survivor = test_teardown_process(fixture, "survivor");
	thread_t * const survivor_main = process_get_main_thread(survivor);
	alarm_manager_t * const alarms = alarm_initialse(fixture->pool, NULL);
	timer_t hardware;
	util_memset(&hardware, 0, sizeof(hardware));
	hardware.timer_setup = test_teardown_timer_setup;
	hardware.timer_cancel = test_teardown_timer_cancel;
	alarm_set_timer(alarms, &hardware);

	object_number_t oid = INVALID_OBJECT_ID;
	kernel_assert("the timer should be created",
			obj_create_timer(sch, alarms, killed, &oid, LEVEL, 1, 0, test_teardown_timer_callback, NULL) == NO_ERROR);
	thread_t * const thread = test_teardown_timer_thread(killed);
	kernel_assert("the timer should have a thread", thread != NULL);
	kernel_assert("the timer should be armed", test_teardown_alarm_callback != NULL);
	test_teardown_alarm_callback(NULL, test_teardown_alarm_param);
	kernel_assert("the fired timer's thread should be queued", ready_queue_is_queued(thread));

	process_exit(killed);
	proc_delete_proc(fixture->list, killed);
	kernel_assert("only the survivor should be left", ready_queue_size(&sch->ready, LEVEL) == 1);
	kernel_assert("the survivor should be alone", ready_queue_front(&sch->ready, LEVEL) == survivor_main
			&& survivor_main->ready_next == NULL && survivor_main->ready_prev == NULL);

	test_teardown_finish(fixture, survivor);
}

/* a thread terminated by a fault is already off the scheduler, but exiting it must still free it */
static void test_teardown_terminated(const teardown_fixture_t * const fixture)
{
	scheduler_t * const sch = fixture->scheduler;
	process_t * const process = test_teardown_process(fixture, "terminated");
	mem_pool_info_t * const pool = process_get_mem_pool(process);
	const mem_t allocated = mem_get_allocd_size(pool);
	thread_t * const thread = test_teardown_thread(process, "terminated");
	object_thread_t * const object = test_teardown_object(process, thread);
	const object_number_t oid = obj_thread_get_oid(object);
	kernel_assert("the thread should be running", test_teardown_run_until(sch, thread));

	sch_terminate_current_thread(sch, NULL);
	kernel_assert("the thread should be terminated", thread_get_state(thread) == THREAD_TERMINATED);
	kernel_assert("the thread should be off the queue", !ready_queue_is_queued(thread));
	process_thread_exit(process, thread);
	kernel_assert("a terminated thread should be reported", obj_exit_thread(object) == OBJECT_IN_INVALID_STATE);
	obj_remove_object(process_get_object_table(process), oid);
	kernel_assert("the terminated thread should not be the current thread", sch_get_current_thread(sch) == NULL);
	kernel_assert("the terminated thread should be freed", mem_get_allocd_size(pool) == allocated);

	test_teardown_finish(fixture, process);
}
