/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "time/test_alarm_limit.h"

#include "console/print_out.h"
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
#include "time/time_manager.h"
#include "utils/util_memset.h"

#define SIZE (1024 * 128)
#define LONG_WAIT 100
#define STACK 0x400
#define PRIORITY 2

/* stands in for the hardware timer so the tests can fire the next alarm */
typedef struct test_alarm_timer_t
{
	timer_callback * call_back;
	void * param;
	uint32_t fired;
	uint32_t armed;
	uint32_t owner_alarms_in_callback;
	alarm_user_data_t last_fired;
} test_alarm_timer_t;

static test_alarm_timer_t test_timer;

static void test_alarm_timer_setup(
		const timer_param_t usr_data,
		const tinker_time_t * const timeout,
		timer_callback * const call_back,
		void * const param)
{
	(void)usr_data;
	(void)timeout;
	test_timer.call_back = call_back;
	test_timer.param = param;
	test_timer.armed++;
}

static void test_alarm_timer_cancel(const timer_param_t usr_data)
{
	(void)usr_data;
}

/* what the timer's interrupt does when the next alarm is due */
static void test_alarm_fire(void)
{
	if (test_timer.call_back)
	{
		test_timer.call_back(NULL, test_timer.param);
	}
}

static void test_alarm_callback(
		alarm_manager_t * const am,
		const uint32_t alarm_id,
		alarm_user_data_t const usr_data)
{
	(void)am;
	(void)alarm_id;
	test_timer.fired++;
	test_timer.last_fired = usr_data;
}

static void test_alarm_count_callback(
		alarm_manager_t * const am,
		const uint32_t alarm_id,
		alarm_user_data_t const usr_data)
{
	(void)am;
	(void)alarm_id;
	test_timer.owner_alarms_in_callback = process_get_alarms((const process_t*)usr_data);
}

static uint64_t test_alarm_clock_ns = 0;

static uint64_t test_alarm_clock(void * const user_data)
{
	(void)user_data;
	return test_alarm_clock_ns;
}

static void test_alarm_timer_callback(const void * const usr_data)
{
	(void)usr_data;
}

static return_t test_alarm_set(
		alarm_manager_t * const am,
		process_t * const owner,
		const uint32_t seconds,
		alarm_user_data_t const usr_data,
		uint32_t * const alarm_id)
{
	const tinker_time_t timeout = { .seconds = seconds, .nanoseconds = 0 };
	return alarm_set_alarm(am, owner, &timeout, test_alarm_callback, usr_data, alarm_id);
}

static object_thread_t * test_alarm_thread_object(const thread_t * const thread)
{
	return obj_cast_thread(obj_get_object(
			process_get_object_table(thread_get_parent(thread)),
			thread_get_object_no(thread)));
}

static void test_alarm_limit_direct(
		alarm_manager_t * const am,
		process_t * const user,
		process_t * const kernel);

static void test_alarm_order(
		alarm_manager_t * const am,
		process_t * const user);

static void test_alarm_sleep(
		alarm_manager_t * const am,
		process_t * const user);

static void test_alarm_timers(
		scheduler_t * const sch,
		alarm_manager_t * const am,
		process_t * const user);

static void test_alarm_process_exit(
		alarm_manager_t * const am,
		proc_list_t * const list,
		tinker_meminfo_t * const meminfo);

static void test_alarm_not_due(
		mem_pool_info_t * const pool,
		process_t * const user);

static void test_alarm_kernel_reserve(
		mem_pool_info_t * const pool,
		process_t * const kernel);

static void test_alarm_exit_timer_threads(process_t * const process);

static void test_alarm_rearm(
		mem_pool_info_t * const pool,
		process_t * const kernel);

void test_alarm_limit(void)
{
	char * const pool_mem = (char*)mem_alloc(mem_get_default_pool(), SIZE);
	mem_pool_info_t * pool = NULL;
	mem_init_memory_pool((mem_t)pool_mem, SIZE, &pool);
	util_memset(&test_timer, 0, sizeof(test_timer));

	timer_t timer;
	util_memset(&timer, 0, sizeof(timer));
	timer.timer_setup = test_alarm_timer_setup;
	timer.timer_cancel = test_alarm_timer_cancel;
	alarm_manager_t * const am = alarm_initialse(pool, NULL);
	alarm_set_timer(am, &timer);

	scheduler_t * const sch = sch_create_scheduler(pool);
	process_t kproc;
	util_memset(&kproc, 0, sizeof(kproc));
	kproc.kernel_process = true;
	kproc.process_id = 1;
	kproc.parent_pool = pool;
	kproc.private_pool = pool;
	proc_list_t * const list = proc_create(pool, sch, am);
	proc_set_kernel_process(list, &kproc);
	thread_t idle;
	util_memset(&idle, 0, sizeof(idle));
	idle.parent = &kproc;
	sch->curr_thread = &idle;

	tinker_meminfo_t meminfo;
	util_memset(&meminfo, 0, sizeof(meminfo));
	meminfo.heap_size = 4096;
	meminfo.stack_size = 4096;
	process_t * user = NULL;
	kernel_assert("user process should be created",
			proc_create_process(list, "user", "task", NULL, PRIORITY, &meminfo, 0, NULL, 0, &user) == NO_ERROR);

	test_alarm_limit_direct(am, user, &kproc);
	test_alarm_order(am, user);
	test_alarm_sleep(am, user);
	test_alarm_timers(sch, am, user);
	test_alarm_process_exit(am, list, &meminfo);
	test_alarm_not_due(pool, user);
	test_alarm_kernel_reserve(pool, &kproc);
	test_alarm_rearm(pool, &kproc);

	process_thread_exit(user, process_get_main_thread(user));
	process_exit(user);
	proc_delete_proc(list, user);
	mem_free(mem_get_default_pool(), pool_mem);
}

static void test_alarm_limit_direct(
		alarm_manager_t * const am,
		process_t * const user,
		process_t * const kernel)
{
	uint32_t ids[MAX_ALARMS_PER_PROCESS];
	for (uint32_t alarm = 0 ; alarm < MAX_ALARMS_PER_PROCESS ; alarm++)
	{
		kernel_assert("an alarm within the limit should be set",
				test_alarm_set(am, user, LONG_WAIT + alarm, user, &ids[alarm]) == NO_ERROR);
	}
	kernel_assert("the count should be at the limit", process_get_alarms(user) == MAX_ALARMS_PER_PROCESS);
	uint32_t refused_id = 0;
	kernel_assert("the 17th alarm should be refused", test_alarm_set(am, user, 1, user, &refused_id) == OUT_OF_MEMORY);
	kernel_assert("a refused alarm should not count", process_get_alarms(user) == MAX_ALARMS_PER_PROCESS);

	kernel_assert("an alarm should cancel", alarm_unset_alarm(am, ids[0]) == NO_ERROR);
	kernel_assert("a cancel should free its count", process_get_alarms(user) == MAX_ALARMS_PER_PROCESS - 1);
	kernel_assert("cancelling twice should fail", alarm_unset_alarm(am, ids[0]) == ALARM_ID_UNKNOWN);
	kernel_assert("a second cancel should not free a count", process_get_alarms(user) == MAX_ALARMS_PER_PROCESS - 1);
	kernel_assert("a freed count should allow another alarm", test_alarm_set(am, user, 1, user, &ids[0]) == NO_ERROR);

	/* the new alarm is the earliest, so it fires next */
	const uint32_t fired = test_timer.fired;
	test_alarm_fire();
	kernel_assert("the alarm should fire", test_timer.fired == fired + 1);
	kernel_assert("a fired alarm should free its count", process_get_alarms(user) == MAX_ALARMS_PER_PROCESS - 1);
	kernel_assert("a fired alarm should be gone", alarm_unset_alarm(am, ids[0]) == ALARM_ID_UNKNOWN);

	const tinker_time_t soon = { .seconds = 1, .nanoseconds = 0 };
	kernel_assert("an alarm should be set", alarm_set_alarm(am, user, &soon, test_alarm_count_callback, user, NULL) == NO_ERROR);
	test_timer.owner_alarms_in_callback = MAX_ALARMS_PER_PROCESS;
	test_alarm_fire();
	kernel_assert("a firing alarm should not count against its owner", test_timer.owner_alarms_in_callback == MAX_ALARMS_PER_PROCESS - 1);

	/* kernel processes have no limit */
	for (uint32_t alarm = 0 ; alarm <= MAX_ALARMS_PER_PROCESS ; alarm++)
	{
		kernel_assert("the kernel should go over the limit",
				test_alarm_set(am, kernel, LONG_WAIT, kernel, NULL) == NO_ERROR);
	}
	alarm_unset_owner_alarms(am, kernel);
	kernel_assert("the kernel's alarms should be gone", process_get_alarms(kernel) == 0);
	alarm_unset_owner_alarms(am, user);
	kernel_assert("the user's alarms should be gone", process_get_alarms(user) == 0);
	kernel_assert("nothing should be left to fire", alarm_unset_alarm(am, ids[1]) == ALARM_ID_UNKNOWN);
}

/* cancelling or firing one alarm must not take another */
static void test_alarm_order(
		alarm_manager_t * const am,
		process_t * const user)
{
	uint8_t later_data = 0;
	uint8_t sooner_data = 0;
	uint8_t soonest_data = 0;
	uint32_t later = 0;
	uint32_t sooner = 0;
	uint32_t soonest = 0;
	kernel_assert("later should be set", test_alarm_set(am, user, LONG_WAIT, &later_data, &later) == NO_ERROR);
	kernel_assert("sooner should be set", test_alarm_set(am, user, 2, &sooner_data, &sooner) == NO_ERROR);
	kernel_assert("soonest should be set", test_alarm_set(am, user, 1, &soonest_data, &soonest) == NO_ERROR);
	kernel_assert("ids should be unique", later != sooner && sooner != soonest && later != soonest);

	kernel_assert("later should cancel", alarm_unset_alarm(am, later) == NO_ERROR);
	test_alarm_fire();
	kernel_assert("soonest should fire first", test_timer.last_fired == &soonest_data);
	test_alarm_fire();
	kernel_assert("sooner should fire next", test_timer.last_fired == &sooner_data);
	kernel_assert("all of them should be done", process_get_alarms(user) == 0);
	const uint32_t fired = test_timer.fired;
	test_alarm_fire();
	kernel_assert("a cancelled alarm should not fire", test_timer.fired == fired);
}

static void test_alarm_sleep(
		alarm_manager_t * const am,
		process_t * const user)
{
	const tinker_time_t nap = { .seconds = 1, .nanoseconds = 0 };
	thread_t * thread = NULL;
	kernel_assert("a sleeper should be created",
			proc_create_thread(user, "sleeper", NULL, PRIORITY, STACK, 0, NULL, &thread) == NO_ERROR);
	object_thread_t * const sleeper = test_alarm_thread_object(thread);

	for (uint32_t alarm = 0 ; alarm < MAX_ALARMS_PER_PROCESS ; alarm++)
	{
		kernel_assert("an alarm should be set", test_alarm_set(am, user, LONG_WAIT, user, NULL) == NO_ERROR);
	}
	kernel_assert("a sleep over the limit should be refused", obj_thread_sleep(sleeper, &nap) == OUT_OF_MEMORY);
	kernel_assert("a refused sleep should not wait", thread_get_state(thread) == THREAD_READY);
	alarm_unset_owner_alarms(am, user);

	kernel_assert("a sleep should start", obj_thread_sleep(sleeper, &nap) == NO_ERROR);
	kernel_assert("the sleeper should wait", thread_get_state(thread) == THREAD_WAITING);
	kernel_assert("the sleep should count", process_get_alarms(user) == 1);
	test_alarm_fire();
	kernel_assert("the sleep should end", thread_get_state(thread) == THREAD_READY);
	kernel_assert("the ended sleep should free its count", process_get_alarms(user) == 0);

	kernel_assert("a sleep should start again", obj_thread_sleep(sleeper, &nap) == NO_ERROR);
	thread_set_state(thread, THREAD_READY);
	kernel_assert("a sleep while one is pending should start", obj_thread_sleep(sleeper, &nap) == NO_ERROR);
	kernel_assert("only the latest sleep should count", process_get_alarms(user) == 1);
	test_alarm_fire();
	kernel_assert("the latest sleep should end", thread_get_state(thread) == THREAD_READY);
	kernel_assert("the replaced sleep should be gone", process_get_alarms(user) == 0);

	kernel_assert("another sleep should start", obj_thread_sleep(sleeper, &nap) == NO_ERROR);
	const object_number_t oid = obj_thread_get_oid(sleeper);
	process_thread_exit(user, thread);
	obj_exit_thread(sleeper);
	obj_remove_object(process_get_object_table(user), oid);
	kernel_assert("exiting while asleep should free the count", process_get_alarms(user) == 0);
	const uint32_t fired = test_timer.fired;
	test_alarm_fire();
	kernel_assert("an exited sleeper's alarm should not fire", test_timer.fired == fired);
}

static void test_alarm_timers(
		scheduler_t * const sch,
		alarm_manager_t * const am,
		process_t * const user)
{
	object_table_t * const table = process_get_object_table(user);
	const uint32_t threads = process_get_thread_count(user);
	for (uint32_t alarm = 0 ; alarm < MAX_ALARMS_PER_PROCESS ; alarm++)
	{
		kernel_assert("an alarm should be set", test_alarm_set(am, user, LONG_WAIT, user, NULL) == NO_ERROR);
	}
	object_number_t oid = INVALID_OBJECT_ID;
	kernel_assert("a timer over the limit should be refused",
			obj_create_timer(sch, am, user, &oid, PRIORITY, 1, 0, test_alarm_timer_callback, NULL) == OUT_OF_MEMORY);
	kernel_assert("a refused timer should leave no thread", process_get_thread_count(user) == threads);
	alarm_unset_owner_alarms(am, user);

	kernel_assert("a timer should be created",
			obj_create_timer(sch, am, user, &oid, PRIORITY, 1, 0, test_alarm_timer_callback, NULL) == NO_ERROR);
	kernel_assert("the timer should count", process_get_alarms(user) == 1);
	object_timer_t * timer = obj_cast_timer(obj_get_object(table, oid));
	kernel_assert("the timer should cancel", obj_cancel_timer(timer) == NO_ERROR);
	kernel_assert("a cancelled timer should free its count", process_get_alarms(user) == 0);
	kernel_assert("the cancelled timer should delete", obj_delete_timer(timer) == NO_ERROR);
	obj_remove_object(table, oid);

	kernel_assert("a timer should be created",
			obj_create_timer(sch, am, user, &oid, PRIORITY, 1, 0, test_alarm_timer_callback, NULL) == NO_ERROR);
	timer = obj_cast_timer(obj_get_object(table, oid));
	test_alarm_fire();
	kernel_assert("a fired timer should free its count", process_get_alarms(user) == 0);
	kernel_assert("a fired timer can not be cancelled", obj_cancel_timer(timer) == ALARM_ALREADY_CANCELLED);

	object_number_t pending_oid = INVALID_OBJECT_ID;
	kernel_assert("a second timer should be created",
			obj_create_timer(sch, am, user, &pending_oid, PRIORITY, 1, 0, test_alarm_timer_callback, NULL) == NO_ERROR);
	kernel_assert("the pending timer should delete",
			obj_delete_timer(obj_cast_timer(obj_get_object(table, pending_oid))) == NO_ERROR);
	obj_remove_object(table, pending_oid);
	kernel_assert("a deleted timer should free its count", process_get_alarms(user) == 0);

	kernel_assert("the fired timer should delete", obj_delete_timer(timer) == NO_ERROR);
	obj_remove_object(table, oid);
	test_alarm_exit_timer_threads(user);
	kernel_assert("the timer threads should be gone", process_get_thread_count(user) == threads);
}

/* a fired timer's thread runs the callback and then exits itself, as done here */
static void test_alarm_exit_timer_threads(process_t * const process)
{
	for (uint32_t index = 0 ; index < MAX_THREADS ; index++)
	{
		thread_t * const thread = thread_by_index(process, index);
		if (thread && (thread_get_flags(thread) & THREAD_FLAG_TIMER))
		{
			object_thread_t * const thread_obj = test_alarm_thread_object(thread);
			const object_number_t oid = obj_thread_get_oid(thread_obj);
			process_thread_exit(process, thread);
			obj_exit_thread(thread_obj);
			obj_remove_object(process_get_object_table(process), oid);
		}
	}
}

/* nothing a process set may fire once it has gone */
static void test_alarm_process_exit(
		alarm_manager_t * const am,
		proc_list_t * const list,
		tinker_meminfo_t * const meminfo)
{
	process_t * exiting = NULL;
	kernel_assert("the exiting process should be created",
			proc_create_process(list, "exiting", "task", NULL, PRIORITY, meminfo, 0, NULL, 0, &exiting) == NO_ERROR);
	object_thread_t * const sleeper = test_alarm_thread_object(process_get_main_thread(exiting));
	const tinker_time_t nap = { .seconds = 1, .nanoseconds = 0 };
	kernel_assert("the main thread should sleep", obj_thread_sleep(sleeper, &nap) == NO_ERROR);
	kernel_assert("an alarm should be set", test_alarm_set(am, exiting, 2, exiting, NULL) == NO_ERROR);
	kernel_assert("both should count", process_get_alarms(exiting) == 2);

	process_thread_exit(exiting, process_get_main_thread(exiting));
	process_exit(exiting);
	proc_delete_proc(list, exiting);

	const uint32_t fired = test_timer.fired;
	test_alarm_fire();
	test_alarm_fire();
	kernel_assert("no alarm of an exited process should fire", test_timer.fired == fired);
}

/* an alarm whose time hasn't come, such as when the timer matched early, is set again not fired */
static void test_alarm_not_due(
		mem_pool_info_t * const pool,
		process_t * const user)
{
	time_manager_t * const previous = print_get_time_manager();
	time_manager_t * const tm = time_initialise(pool);
	clock_device_t clock = { .get_time = test_alarm_clock, .user_data = NULL };
	time_set_system_clock(tm, &clock);
	timer_t timer;
	util_memset(&timer, 0, sizeof(timer));
	timer.timer_setup = test_alarm_timer_setup;
	timer.timer_cancel = test_alarm_timer_cancel;
	alarm_manager_t * const am = alarm_initialse(pool, tm);
	alarm_set_timer(am, &timer);

	test_alarm_clock_ns = 100ull * ONE_SECOND_AS_NANOSECONDS;
	kernel_assert("an alarm should be set", test_alarm_set(am, user, 10, user, NULL) == NO_ERROR);
	const uint32_t fired = test_timer.fired;
	const uint32_t armed = test_timer.armed;
	test_alarm_fire();
	kernel_assert("an alarm that isn't due should not fire", test_timer.fired == fired);
	kernel_assert("an alarm that isn't due should keep its count", process_get_alarms(user) == 1);
	kernel_assert("an alarm that isn't due should set the timer again", test_timer.armed == armed + 1);

	test_alarm_clock_ns = 110ull * ONE_SECOND_AS_NANOSECONDS;
	test_alarm_fire();
	kernel_assert("an alarm that is due should fire", test_timer.fired == fired + 1);
	kernel_assert("a fired alarm should free its count", process_get_alarms(user) == 0);
	print_set_time_manager(previous);
}

/* user processes can't take the alarms held back for the kernel */
static void test_alarm_kernel_reserve(
		mem_pool_info_t * const pool,
		process_t * const kernel)
{
	alarm_manager_t * const am = alarm_initialse(pool, NULL);
	process_t filler;
	util_memset(&filler, 0, sizeof(filler));
	uint32_t user_alarms = 0;
	for (uint32_t attempt = 0 ; attempt < MAX_ALARMS ; attempt++)
	{
		/* the count is reset so the per process limit doesn't hide the system's */
		filler.alarms = 0;
		if (test_alarm_set(am, &filler, LONG_WAIT, &filler, NULL) != NO_ERROR)
		{
			break;
		}
		user_alarms++;
	}
	kernel_assert("user alarms should stop short of the kernel's reserve",
			user_alarms == MAX_ALARMS - MAX_KERNEL_RESERVED_ALARMS);
	uint32_t kernel_alarms = 0;
	for (uint32_t attempt = 0 ; attempt < MAX_ALARMS ; attempt++)
	{
		if (test_alarm_set(am, kernel, LONG_WAIT, kernel, NULL) != NO_ERROR)
		{
			break;
		}
		kernel_alarms++;
	}
	kernel_assert("the kernel should get the reserve", kernel_alarms == MAX_KERNEL_RESERVED_ALARMS);
	alarm_unset_owner_alarms(am, &filler);
	alarm_unset_owner_alarms(am, kernel);
}

static return_t test_alarm_rearm_result = NO_ERROR;
static uint32_t test_alarm_rearm_fired_id = 0;
static uint32_t test_alarm_rearm_new_id = 0;

static void test_alarm_rearm_callback(
		alarm_manager_t * const am,
		const uint32_t alarm_id,
		alarm_user_data_t const usr_data)
{
	test_alarm_rearm_fired_id = alarm_id;
	test_alarm_rearm_result = test_alarm_set(am, (process_t*)usr_data, LONG_WAIT, usr_data, &test_alarm_rearm_new_id);
}

/* a firing alarm's place is free before its callback, so the callback can set one when every place was taken */
static void test_alarm_rearm(
		mem_pool_info_t * const pool,
		process_t * const kernel)
{
	alarm_manager_t * const am = alarm_initialse(pool, NULL);
	timer_t timer;
	util_memset(&timer, 0, sizeof(timer));
	timer.timer_setup = test_alarm_timer_setup;
	timer.timer_cancel = test_alarm_timer_cancel;
	alarm_set_timer(am, &timer);

	const tinker_time_t soon = { .seconds = 1, .nanoseconds = 0 };
	kernel_assert("the rearming alarm should be set",
			alarm_set_alarm(am, kernel, &soon, test_alarm_rearm_callback, kernel, NULL) == NO_ERROR);
	for (uint32_t alarm = 1 ; alarm < MAX_ALARMS ; alarm++)
	{
		kernel_assert("the rest should be set", test_alarm_set(am, kernel, LONG_WAIT, kernel, NULL) == NO_ERROR);
	}
	kernel_assert("every place should be taken", test_alarm_set(am, kernel, LONG_WAIT, kernel, NULL) == OUT_OF_MEMORY);

	test_alarm_fire();
	kernel_assert("the callback should set an alarm in the fired alarm's place", test_alarm_rearm_result == NO_ERROR);
	kernel_assert("the new alarm should have its own id", test_alarm_rearm_new_id != test_alarm_rearm_fired_id);
	kernel_assert("the fired alarm should be gone", alarm_unset_alarm(am, test_alarm_rearm_fired_id) == ALARM_ID_UNKNOWN);
	kernel_assert("every place should be taken again", test_alarm_set(am, kernel, LONG_WAIT, kernel, NULL) == OUT_OF_MEMORY);

	alarm_unset_owner_alarms(am, kernel);
	kernel_assert("the kernel's alarms should be gone", process_get_alarms(kernel) == 0);
}
