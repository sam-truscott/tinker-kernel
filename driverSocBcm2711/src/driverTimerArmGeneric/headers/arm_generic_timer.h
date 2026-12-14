/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef ARM_GENERIC_TIMER_H_
#define ARM_GENERIC_TIMER_H_

#include "process/process.h"
#include "time/alarm_manager.h"

/* the two timers of the core that EL1 can use, each with a compare against the shared counter and an interrupt of its own */
typedef enum
{
	ARM_GENERIC_TIMER_PHYSICAL = 0,
	ARM_GENERIC_TIMER_VIRTUAL
} arm_generic_timer_instance_t;

/*
 * The timers and the clock count at the frequency the firmware set in CNTFRQ_EL0, and the physical timer and the clock
 * need the boot code to have given EL1 the physical counter and timer (CNTHCTL_EL2) and a zero virtual offset.
 */
return_t arm_generic_get_timer(
		mem_pool_info_t * const pool,
		timer_t * const timer,
		const arm_generic_timer_instance_t instance);

clock_device_t * arm_generic_get_clock(mem_pool_info_t * const pool);

#endif /* ARM_GENERIC_TIMER_H_ */
