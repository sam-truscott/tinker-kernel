/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "time/alarm_manager.h"

#include "config.h"
#include "process/process.h"
#include "memory/memory_manager.h"
#include "time/time.h"
#include "time/time_manager.h"
#include "utils/util_memset.h"
#include "console/print_out.h"

typedef struct alarm_t
{
	uint32_t 			id;
	alarm_call_back *	call_back;
	void * 				usr_data;
	tinker_time_t			alarm_time;
	process_t *			owner;
	bool_t				in_use;
} alarm_internal_t;

typedef struct alarm_manager_t
{
	alarm_t alarms[MAX_ALARMS];
	uint32_t alarm_count;
	alarm_t * next_alarm;
	timer_t * alarm_timer;
	time_manager_t * time_manager;
	uint32_t last_id;
} alarm_manager_t;

static alarm_t * alarm_find(
		alarm_manager_t * const am,
		const uint32_t alarm_id);

static uint32_t alarm_new_id(alarm_manager_t * const am);

static void alarm_remove(
		alarm_manager_t * const am,
		alarm_t * const alarm);

static void alarm_calculate_next_alarm(alarm_manager_t * const am, alarm_t * const new_alarm);

static void alarm_enable_timer(alarm_manager_t * const am);

static void alarm_disable_timer(alarm_manager_t * const am);

static void alarm_handle_timer_timeout(tgt_context_t * const context, void * const param);

static void alarm_fire_callback(alarm_manager_t * const am);

/* gives the alarm's place back to the process that set it, and to the manager */
static void alarm_free(
		alarm_manager_t * const am,
		alarm_t * const alarm)
{
	process_release_alarm(alarm->owner);
	alarm->owner = NULL;
	alarm->in_use = false;
	am->alarm_count--;
}

static alarm_t * alarm_free_slot(alarm_manager_t * const am)
{
	for (uint32_t index = 0 ; index < MAX_ALARMS ; index++)
	{
		if (!am->alarms[index].in_use)
		{
			return &am->alarms[index];
		}
	}
	return NULL;
}

/* an unknown time (no clock yet) counts as due, so alarms still fire */
static bool_t alarm_is_due(const alarm_manager_t * const am)
{
	tinker_time_t now = TINKER_ZERO_TIME;
	time_get_system_time(am->time_manager, &now);
	return !am->time_manager
			|| tinker_time_eq(&now, &TINKER_ZERO_TIME)
			|| !tinker_time_lt(&now, alarm_get_time(am->next_alarm));
}

alarm_manager_t * alarm_initialse(mem_pool_info_t * const pool, time_manager_t * const tm)
{
	alarm_manager_t * const am = mem_alloc(pool, sizeof(alarm_manager_t));
	if (am)
	{
		util_memset(am, 0, sizeof(alarm_manager_t));
		am->time_manager = tm;
	}
	return am;
}

void alarm_set_timer(alarm_manager_t * const am, timer_t * const timer)
{
	if (am)
	{
		am->alarm_timer = timer;
	}
}

return_t alarm_set_alarm(
		alarm_manager_t * const am,
		process_t * const owner,
		const tinker_time_t * const timeout,
		alarm_call_back * const call_back,
		const alarm_user_data_t usr_data,
		uint32_t * const alarm_id)
{
	if (is_debug_enabled(ALARM))
	{
		if (timeout)
		{
			debug_print(ALARM, "Alarms: Setting up a new alarm for %d.%d\n", timeout->seconds, timeout->nanoseconds);
		}
		else
		{
			debug_prints(ALARM, "Alarms: Setting up a new alarm for NULL\n");
		}
	}
	if (!am || !owner || !timeout || !call_back)
	{
		return PARAMETERS_INVALID;
	}
	/* there are only so many alarms, so each process may only have so many */
	const uint32_t limit = process_is_kernel(owner) ? MAX_ALARMS : (MAX_ALARMS - MAX_KERNEL_RESERVED_ALARMS);
	alarm_t * const new_alarm = alarm_free_slot(am);
	if (am->alarm_count >= limit || !new_alarm || !process_reserve_alarm(owner))
	{
		return OUT_OF_MEMORY;
	}
	tinker_time_t now = TINKER_ZERO_TIME;
	time_get_system_time(am->time_manager, &now);
	new_alarm->id = alarm_new_id(am);
	tinker_time_add(&now, timeout, &new_alarm->alarm_time);
	new_alarm->call_back = call_back;
	new_alarm->usr_data = usr_data;
	new_alarm->owner = owner;
	new_alarm->in_use = true;
	am->alarm_count++;
	alarm_calculate_next_alarm(am, new_alarm);
	if (alarm_id)
	{
		debug_print(ALARM, "Alarms: New alarm id is %d\n", new_alarm->id);
		*alarm_id = new_alarm->id;
	}
	if (am->next_alarm)
	{
		alarm_enable_timer(am);
	}
	return NO_ERROR;
}

/**
 * Cancel a running alarm
 * @param alarm_id The alarm ID to cancel
 * @return Errors
 */
return_t alarm_unset_alarm(
		alarm_manager_t * const am,
		const uint32_t alarm_id)
{
	debug_print(ALARM, "Alarms: Unset alarm id %d\n", alarm_id);
	alarm_t * const alarm = am ? alarm_find(am, alarm_id) : NULL;
	if (!alarm)
	{
		return ALARM_ID_UNKNOWN;
	}
	alarm_remove(am, alarm);
	return NO_ERROR;
}

void alarm_unset_owner_alarms(
		alarm_manager_t * const am,
		const process_t * const owner)
{
	if (!am)
	{
		return;
	}
	for (uint32_t index = 0 ; index < MAX_ALARMS ; index++)
	{
		alarm_t * const alarm = &am->alarms[index];
		if (alarm->in_use && alarm->owner == owner)
		{
			alarm_remove(am, alarm);
		}
	}
}

static void alarm_calculate_next_alarm(
		alarm_manager_t * const am,
		alarm_t * const new_alarm)
{
	if (new_alarm)
	{
		if (am->next_alarm == NULL
				|| tinker_time_lt(alarm_get_time(new_alarm), alarm_get_time(am->next_alarm)))
		{
			am->next_alarm = new_alarm;
		}
		return;
	}
	am->next_alarm = NULL;
	for (uint32_t index = 0 ; index < MAX_ALARMS ; index++)
	{
		alarm_t * const alarm = &am->alarms[index];
		if (alarm->in_use
				&& (!am->next_alarm || tinker_time_lt(alarm_get_time(alarm), alarm_get_time(am->next_alarm))))
		{
			am->next_alarm = alarm;
		}
	}
	if (am->next_alarm)
	{
		alarm_enable_timer(am);
	}
}

static void alarm_handle_timer_timeout(tgt_context_t * const context, void * const param)
{
	(void)context; // UNUSED
	alarm_manager_t * const am = (alarm_manager_t*)param;
	if (am && am->next_alarm && !alarm_is_due(am))
	{
		/* the timer can match early when it can't count that far ahead */
		alarm_enable_timer(am);
	}
	else if (am && am->next_alarm)
	{
		debug_prints(ALARM, "Alarms: An alarm needs to fire\n");
		alarm_fire_callback(am);
		alarm_calculate_next_alarm(am, NULL);
	}
}

static void alarm_enable_timer(alarm_manager_t * const am)
{
	if (am->alarm_timer && am->next_alarm)
	{
		am->alarm_timer->timer_setup(
				am->alarm_timer->usr_data,	// user data for timer, not this alarm
				alarm_get_time(am->next_alarm),
				alarm_handle_timer_timeout,
				am);
	}
}

static void alarm_disable_timer(alarm_manager_t * const am)
{
	if (am->alarm_timer)
	{
		am->alarm_timer->timer_cancel(am->alarm_timer->usr_data);
	}
}

const tinker_time_t* alarm_get_time(const alarm_t * const alarm)
{
	const tinker_time_t * t = NULL;
	if (alarm)
	{
		t = &alarm->alarm_time;
	}
	return t;
}

static alarm_t * alarm_find(
		alarm_manager_t * const am,
		const uint32_t alarm_id)
{
	for (uint32_t index = 0 ; index < MAX_ALARMS ; index++)
	{
		alarm_t * const alarm = &am->alarms[index];
		if (alarm->in_use && alarm->id == alarm_id)
		{
			return alarm;
		}
	}
	return NULL;
}

/* ids aren't slot positions, which are reused as alarms come and go; one in use is skipped, and 0 means no alarm */
static uint32_t alarm_new_id(alarm_manager_t * const am)
{
	for (uint32_t attempt = 0 ; attempt <= MAX_ALARMS ; attempt++)
	{
		am->last_id++;
		if (am->last_id != 0 && !alarm_find(am, am->last_id))
		{
			break;
		}
	}
	return am->last_id;
}

/* takes the alarm out without calling it back */
static void alarm_remove(
		alarm_manager_t * const am,
		alarm_t * const alarm)
{
	debug_print(ALARM, "Alarms: Removing %d\n", alarm->id);
	const bool_t was_next = alarm == am->next_alarm;
	alarm_free(am, alarm);
	if (was_next)
	{
		alarm_disable_timer(am);
		alarm_calculate_next_alarm(am, NULL);
	}
}

/* the alarm is gone and no longer counted before its callback runs, so a callback mustn't unset it */
static void alarm_fire_callback(alarm_manager_t * const am)
{
	alarm_t * const alarm = am->next_alarm;
	const uint32_t id = alarm->id;
	alarm_call_back * const call_back = alarm->call_back;
	void * const usr_data = alarm->usr_data;
	debug_print(ALARM, "Alarms: Alarm Id %d calling %x\n", id, call_back);
	am->next_alarm = NULL;
	alarm_free(am, alarm);
	call_back(am, id, usr_data);
}
