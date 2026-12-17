/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "arm_generic_timer.h"
#include "arm_generic_timer_ticks.h"
#include "tinker_api_time.h"

#include "kernel_assert.h"
#include "kernel_panic.h"

/* CNTP_CTL_EL0 and CNTV_CTL_EL0: the timer's compare interrupt is on when enabled and not masked */
#define ARM_GENERIC_TIMER_CONTROL_ENABLE 1u
#define ARM_GENERIC_TIMER_CONTROL_OFF 0u

typedef struct
{
	timer_callback * callback;
	void * param;
	arm_generic_timer_instance_t instance;
} arm_generic_timer_usr_data_t;

static void arm_generic_write_control(
		const arm_generic_timer_instance_t instance,
		const uint64_t control);

static void arm_generic_write_compare(
		const arm_generic_timer_instance_t instance,
		const uint64_t compare);

static void arm_generic_timer_setup(
		const timer_param_t usr_data,
		const tinker_time_t * const timeout,
		timer_callback * const call_back,
		void * const param);

static return_t arm_generic_timer_isr(
		tgt_context_t * const context,
		timer_param_t param);

static uint64_t arm_generic_frequency(void)
{
	uint64_t frequency;
	__asm__ volatile("mrs %[frequency], cntfrq_el0" : [frequency]"=r" (frequency));
	kernel_assert("The generic timer has no frequency", frequency != 0 && frequency <= ARM_GENERIC_TIMER_MAX_FREQUENCY);
	return frequency;
}

/* the isb keeps the read from being done ahead of the instructions before it */
static uint64_t arm_generic_count(void)
{
	uint64_t count;
	__asm__ volatile("isb\n\tmrs %[count], cntpct_el0" : [count]"=r" (count) : : "memory");
	return count;
}

static uint64_t arm_generic_time_as_ns(const tinker_time_t * const time)
{
	return ((uint64_t)(uint32_t)time->seconds * ONE_SECOND_AS_NANOSECONDS) + (uint32_t)time->nanoseconds;
}

static uint64_t arm_generic_get_time(void * const)
{
	return arm_generic_ticks_to_ns(arm_generic_count(), arm_generic_frequency());
}

/* a disabled timer stops signalling, which is also what ends an interrupt that is being handled */
static void arm_generic_timer_cancel(const timer_param_t usr_data)
{
	if (usr_data)
	{
		arm_generic_write_control(((const arm_generic_timer_usr_data_t*)usr_data)->instance, ARM_GENERIC_TIMER_CONTROL_OFF);
	}
}

return_t arm_generic_get_timer(
		mem_pool_info_t * const pool,
		timer_t * const timer,
		const arm_generic_timer_instance_t instance)
{
	if (!pool || !timer || (instance != ARM_GENERIC_TIMER_PHYSICAL && instance != ARM_GENERIC_TIMER_VIRTUAL))
	{
		return PARAMETERS_INVALID;
	}
	arm_generic_timer_usr_data_t * const data = (arm_generic_timer_usr_data_t*)mem_alloc(pool, sizeof(arm_generic_timer_usr_data_t));
	if (!data)
	{
		timer->usr_data = NO_TIMER_PARAM;
		timer->usr_data_size = 0;
		return OUT_OF_MEMORY;
	}
	data->callback = NULL;
	data->param = NULL;
	data->instance = instance;
	timer->timer_setup = &arm_generic_timer_setup;
	timer->timer_cancel = &arm_generic_timer_cancel;
	timer->timer_isr = &arm_generic_timer_isr;
	timer->usr_data = (timer_param_t)data;
	timer->usr_data_size = sizeof(arm_generic_timer_usr_data_t);
	arm_generic_write_control(instance, ARM_GENERIC_TIMER_CONTROL_OFF);
	return NO_ERROR;
}

clock_device_t * arm_generic_get_clock(mem_pool_info_t * const pool)
{
	if (!pool)
	{
		return NULL;
	}
	clock_device_t * const clock = (clock_device_t*)mem_alloc(pool, sizeof(clock_device_t));
	if (clock)
	{
		clock->user_data = NULL;
		clock->get_time = arm_generic_get_time;
	}
	return clock;
}

static void arm_generic_write_control(
		const arm_generic_timer_instance_t instance,
		const uint64_t control)
{
	switch (instance)
	{
	case ARM_GENERIC_TIMER_PHYSICAL:
		__asm__ volatile("msr cntp_ctl_el0, %[control]\n\tisb" : : [control]"r" (control) : "memory");
		break;
	case ARM_GENERIC_TIMER_VIRTUAL:
		__asm__ volatile("msr cntv_ctl_el0, %[control]\n\tisb" : : [control]"r" (control) : "memory");
		break;
	default:
		kernel_panic();
		break;
	}
}

static void arm_generic_write_compare(
		const arm_generic_timer_instance_t instance,
		const uint64_t compare)
{
	switch (instance)
	{
	case ARM_GENERIC_TIMER_PHYSICAL:
		__asm__ volatile("msr cntp_cval_el0, %[compare]" : : [compare]"r" (compare) : "memory");
		break;
	case ARM_GENERIC_TIMER_VIRTUAL:
		__asm__ volatile("msr cntv_cval_el0, %[compare]" : : [compare]"r" (compare) : "memory");
		break;
	default:
		kernel_panic();
		break;
	}
}

/* the compare is 64 bits, so a time that has passed matches at once and one far ahead needs no help */
static void arm_generic_timer_setup(
		const timer_param_t usr_data,
		const tinker_time_t * const timeout,
		timer_callback * const call_back,
		void * const param)
{
	if (!usr_data || !timeout)
	{
		return;
	}
	arm_generic_timer_usr_data_t * const data = (arm_generic_timer_usr_data_t*)usr_data;
	data->callback = call_back;
	data->param = param;
	arm_generic_write_control(data->instance, ARM_GENERIC_TIMER_CONTROL_OFF);
	arm_generic_write_compare(data->instance, arm_generic_ns_to_ticks(arm_generic_time_as_ns(timeout), arm_generic_frequency()));
	arm_generic_write_control(data->instance, ARM_GENERIC_TIMER_CONTROL_ENABLE);
}

static return_t arm_generic_timer_isr(
		tgt_context_t * const context,
		timer_param_t param)
{
	if (!param)
	{
		return PARAMETERS_INVALID;
	}
	arm_generic_timer_cancel(param);
	const arm_generic_timer_usr_data_t * const data = (const arm_generic_timer_usr_data_t*)param;
	if (!data->callback)
	{
		return TIMER_CALLBACK_MISSING;
	}
	data->callback(context, data->param);
	return NO_ERROR;
}
