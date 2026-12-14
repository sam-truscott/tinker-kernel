/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef ARM_GENERIC_TIMER_TICKS_H_
#define ARM_GENERIC_TIMER_TICKS_H_

#include "tgt_types.h"

/* the counter's frequency is at most this, so a part of a second in ticks times a billion fits 64 bits */
#define ARM_GENERIC_TIMER_MAX_FREQUENCY 1000000000ull
#define ARM_GENERIC_TIMER_NS_PER_SECOND 1000000000ull

/* whole seconds and the rest are converted apart, as the product of ticks and a billion overflows after minutes */
static inline uint64_t arm_generic_ticks_to_ns(
		const uint64_t ticks,
		const uint64_t frequency)
{
	const uint64_t rest = ticks % frequency;
	return ((ticks / frequency) * ARM_GENERIC_TIMER_NS_PER_SECOND) + ((rest * ARM_GENERIC_TIMER_NS_PER_SECOND) / frequency);
}

static inline uint64_t arm_generic_ns_to_ticks(
		const uint64_t nanoseconds,
		const uint64_t frequency)
{
	const uint64_t rest = nanoseconds % ARM_GENERIC_TIMER_NS_PER_SECOND;
	return ((nanoseconds / ARM_GENERIC_TIMER_NS_PER_SECOND) * frequency) + ((rest * frequency) / ARM_GENERIC_TIMER_NS_PER_SECOND);
}

#endif /* ARM_GENERIC_TIMER_TICKS_H_ */
