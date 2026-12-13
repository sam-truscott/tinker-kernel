/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2014] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef BCM2835_TIMER_H_
#define BCM2835_TIMER_H_

#include "process/process.h"
#include "time/alarm_manager.h"

#define BCM2835_TIMER_MAX_INSTANCE 3

/* the registers are the already mapped (virtual) base of the system timer, shared by the timers and the clock */
return_t bcm2835_get_timer(
		mem_pool_info_t * const pool,
		timer_t * const timer,
		void * const registers,
		const uint8_t instance);

clock_device_t * bcm2835_get_clock(
		void * const registers,
		mem_pool_info_t * const pool);

#endif /* BCM2835_TIMER_H_ */
