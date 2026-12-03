/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2014] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "bcm2835_timer.h"
#include "tinker_api_time.h"

#include "kernel_assert.h"
#include "console/print_out.h"
#include "devices/kernel_device.h"
#include "kernel_panic.h"

#pragma GCC diagnostic ignored "-Wcast-align"

#define CONTROL_OFFSET 0
#define CLOCK_OFFSET 4
#define CLOCK_TIMER_COMPARE_0 0x0c
#define CLOCK_TIMER_COMPARE_1 0x10
#define CLOCK_TIMER_COMPARE_2 0x14
#define CLOCK_TIMER_COMPARE_3 0x18
#define CLOCK_UPPER_OFFSET 8
#define CLOCK_READ_ATTEMPTS 3
#define COMPARE_MIN_LEAD_US 10
#define COMPARE_ATTEMPTS 8
/* the 32 bit compare is only unambiguous for times less than half its range ahead */
#define COMPARE_MAX_AHEAD_US 0x80000000u

typedef struct
{
	timer_callback * callback;
	uint8_t instance;
	void * base;
	void * param;
} bcm2835_timer_usr_data_t;

static void bcm2835_timer_set_compare(
		const bcm2835_timer_usr_data_t * const data,
		const uint8_t offset,
		const uint64_t target_us);

static uint64_t bcm2835_read_counter(void * const base);

static uint64_t bcm2835_time_as_us(const tinker_time_t * const time)
{
	return ((uint64_t)(uint32_t)time->seconds * ONE_SECOND_AS_US)
			+ ((uint32_t)time->nanoseconds / ONE_NS_AS_US);
}

static void bcm2835_timer_setup(
		const timer_param_t usr_data,
		const tinker_time_t * const timeout,
		timer_callback * const call_back,
		void * const param)
{
	if (is_debug_enabled(TIMER))
	{
		debug_print(TIMER, "BCM2835: Setting up timer with user data %x, timeout s %d.%d, callback %x\n",
				usr_data, timeout->seconds, timeout->nanoseconds, call_back);
	}
	if (usr_data)
	{
		bcm2835_timer_usr_data_t * const data = (bcm2835_timer_usr_data_t*)usr_data;
		uint8_t offset;
		data->callback = call_back;
		data->param = param;
		switch (data->instance)
		{
			case 0: offset = CLOCK_TIMER_COMPARE_0; break;
			case 1: offset = CLOCK_TIMER_COMPARE_1; break;
			case 2: offset = CLOCK_TIMER_COMPARE_2; break;
			case 3: offset = CLOCK_TIMER_COMPARE_3; break;
			default: offset = 0; break;
		}
		kernel_assert("BCM2835 timer has an invalid offset", offset != 0);
		if (offset != 0)
		{
			const uint32_t old_control = in_u32((uint32_t*)(((uint8_t*)data->base) + CONTROL_OFFSET));
			if (old_control & (1 << data->instance))
			{
				const uint32_t new_control = (1 << data->instance);
				out_u32((uint32_t*)(((uint8_t*)data->base + CONTROL_OFFSET)), new_control);
				if (is_debug_enabled(TIMER))
				{
					debug_print(TIMER, "BCM2835: Clearing status for instance %d, base %x, offset %x, control %x -> %x\n",
							data->instance, data->base, CONTROL_OFFSET, old_control, new_control);
				}
			}
			const uint64_t target_us = bcm2835_time_as_us(timeout);
#if defined (KERNEL_DEBUGGING)
			if (is_debug_enabled(TIMER))
			{
				const uint32_t current = in_u32((uint32_t *)(((uint8_t*)data->base + CLOCK_OFFSET)));
				debug_print(TIMER, "BCM2835: Setting up timer for instance %d, base %x, offset %x, value %d, current %d\n",
						data->instance,
						data->base,
						offset,
						(uint32_t)target_us,
						current);
			}
#endif
			bcm2835_timer_set_compare(data, offset, target_us);
		}
	}
}

static void bcm2835_timer_cancel(const timer_param_t usr_data)
{
	if (usr_data)
	{
		bcm2835_timer_usr_data_t * const data = (bcm2835_timer_usr_data_t*)usr_data;
		if (data)
		{
			uint8_t offset;
			switch (data->instance)
			{
			case 0: offset = CLOCK_TIMER_COMPARE_0; break;
			case 1: offset = CLOCK_TIMER_COMPARE_1; break;
			case 2: offset = CLOCK_TIMER_COMPARE_2; break;
			case 3: offset = CLOCK_TIMER_COMPARE_3; break;
			default: offset = 0; break;
			}
			kernel_assert("BCM2835 timer cancel offset is invalid", offset != 0);
			if (offset != 0)
			{
				// read the control
				uint32_t control = in_u32((uint32_t*)(((uint8_t*)data->base + CONTROL_OFFSET)));
				if (control & (1 << data->instance))
				{
					// clear the bit in control
					out_u32((uint32_t*)(((uint8_t*)data->base + CONTROL_OFFSET)), (1 << data->instance));
					if (is_debug_enabled(TIMER))
					{
						debug_print(TIMER, "BCM2835: Cancelling status for instance %d, base %x, offset %x, control %x -> %x\n",
								data->instance, data->base, CONTROL_OFFSET, control, (1 << data->instance));
					}
				}
			}
			else
			{
				kernel_panic();
			}
		}
	}
}

static return_t bcm2835_timer_isr(tgt_context_t * const context, timer_param_t param)
{
	return_t result;
	bcm2835_timer_cancel(param);
	if (is_debug_enabled(TIMER))
	{
		debug_prints(TIMER, "BCM2835: ISR for timer\n");
	}
	if (param)
	{
		bcm2835_timer_usr_data_t * const data = (bcm2835_timer_usr_data_t*)param;
		if (data->callback)
		{
			if (is_debug_enabled(TIMER))
			{
				debug_print(TIMER, "BCM2835: Calling back to %x\n", data->callback);
			}
			data->callback(context, data->param);
			if (is_debug_enabled(TIMER))
			{
				debug_prints(TIMER, "BCM2835: Called back\n");
			}
			result = NO_ERROR;
		}
		else
		{
			result = TIMER_CALLBACK_MISSING;
		}
	}
	else
	{
		result = PARAMETERS_INVALID;
	}
	return result;
}

void bcm2835_get_timer(mem_pool_info_t * const pool, timer_t * const timer, void * const base, const uint8_t instance)
{
	if (pool && timer)
	{
		timer->timer_setup = &bcm2835_timer_setup;
		timer->timer_cancel = &bcm2835_timer_cancel;
		timer->timer_isr = &bcm2835_timer_isr;
		timer->usr_data = (timer_param_t)mem_alloc(pool, sizeof(bcm2835_timer_usr_data_t));
		if (timer->usr_data)
		{
			timer->usr_data_size = sizeof(bcm2835_timer_usr_data_t);
			((bcm2835_timer_usr_data_t*)timer->usr_data)->instance = instance;
			uint32_t vbase = 0;
			kernel_device_map_memory((uint32_t)base, 0x1000, MMU_DEVICE_MEMORY, &vbase);
			((bcm2835_timer_usr_data_t*)timer->usr_data)->base = (void*)vbase;
			// get the control for the timer
			const uint32_t control = in_u32((uint32_t*)(((uint8_t*)vbase + CONTROL_OFFSET)));
			// if the control is set for this instance; write a 1 and wipe/reset it
			if (control & (1 << instance))
			{
				out_u32((uint32_t*)(((uint8_t*)vbase + CONTROL_OFFSET)), (1 << instance));
			}
		}
		else
		{
			timer->usr_data = NO_TIMER_PARAM;
			timer->usr_data_size = 0;
		}
	}
}

static uint64_t bcm2835_get_time(void * const user_data)
{
	// 1Mhz timer
	return bcm2835_read_counter(user_data) * ONE_US_AS_NANOSECONDS;
}

clock_device_t * bcm2835_get_clock(void * const base_address, mem_pool_info_t * const pool)
{
	clock_device_t * const clock = mem_alloc(pool, sizeof(clock_device_t));
	if (clock)
	{
		uint32_t vbase = 0;
		kernel_device_map_memory((uint32_t)base_address, 0x1000, MMU_DEVICE_MEMORY, &vbase);
		clock->user_data = (void*)vbase;
		clock->get_time = bcm2835_get_time;
	}
	return clock;
}

/* the upper half is read either side of the lower half to catch a carry between them */
static uint64_t bcm2835_read_counter(void * const base)
{
	uint32_t upper = in_u32((uint32_t*)((uint8_t*)base + CLOCK_UPPER_OFFSET));
	uint32_t lower = in_u32((uint32_t*)((uint8_t*)base + CLOCK_OFFSET));
	for (uint32_t attempt = 0 ; attempt < CLOCK_READ_ATTEMPTS ; attempt++)
	{
		const uint32_t upper_again = in_u32((uint32_t*)((uint8_t*)base + CLOCK_UPPER_OFFSET));
		if (upper_again == upper)
		{
			break;
		}
		upper = upper_again;
		lower = in_u32((uint32_t*)((uint8_t*)base + CLOCK_OFFSET));
	}
	return ((uint64_t)upper << 32) | lower;
}

/*
 * a compare only matches when the counter equals it, so a time that has
 * already passed wouldn't match until the counter wraps (~71 minutes); such
 * times are moved just ahead, and moved again if the counter overtook the write;
 * times further ahead than the compare can tell apart are brought forward and re-armed by the alarm manager
 */
static void bcm2835_timer_set_compare(
		const bcm2835_timer_usr_data_t * const data,
		const uint8_t offset,
		const uint64_t target_us)
{
	uint32_t lead_us = COMPARE_MIN_LEAD_US;
	for (uint32_t attempt = 0 ; attempt < COMPARE_ATTEMPTS ; attempt++)
	{
		const uint64_t now_us = bcm2835_read_counter(data->base);
		const uint64_t wanted_us = (target_us > now_us + lead_us) ? target_us : now_us + lead_us;
		const uint64_t compare_us = (wanted_us > now_us + COMPARE_MAX_AHEAD_US) ? now_us + COMPARE_MAX_AHEAD_US : wanted_us;
		out_u32((uint32_t*)(((uint8_t*)data->base) + offset), (uint32_t)compare_us);
		/* the counter is read before the status so a match between the two reads isn't missed */
		const bool_t passed = bcm2835_read_counter(data->base) >= compare_us;
		const uint32_t control = in_u32((uint32_t*)(((uint8_t*)data->base) + CONTROL_OFFSET));
		if (!passed || (control & (1 << data->instance)))
		{
			return;
		}
		lead_us *= 2;
	}
	/* nothing would wake a sleeper or timer again, so stopping is safer than carrying on */
	kernel_assert("BCM2835 timer could not be set ahead of the counter", false);
}
