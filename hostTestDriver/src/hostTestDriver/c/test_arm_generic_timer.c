/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "driver_tests.h"

#include "kernel_assert.h"
/* the conversions are pure, so they are included by path: the driver itself reads system registers */
#include "../../../../driverTimerArmGeneric/src/driverTimerArmGeneric/headers/arm_generic_timer_ticks.h"

#define PI_4_FREQUENCY 54000000ull
#define QEMU_FREQUENCY 62500000ull
#define ONE_DAY_SECONDS 86400ull

static void test_arm_generic_timer_whole_seconds(void)
{
	kernel_assert("one second of ticks should be one second", arm_generic_ticks_to_ns(PI_4_FREQUENCY, PI_4_FREQUENCY) == ONE_SECOND_AS_NANOSECONDS);
	kernel_assert("one second should be a frequency of ticks", arm_generic_ns_to_ticks(ONE_SECOND_AS_NANOSECONDS, PI_4_FREQUENCY) == PI_4_FREQUENCY);
	kernel_assert("zero ticks should be zero", arm_generic_ticks_to_ns(0, PI_4_FREQUENCY) == 0);
	kernel_assert("zero time should be zero ticks", arm_generic_ns_to_ticks(0, PI_4_FREQUENCY) == 0);
}

static void test_arm_generic_timer_part_seconds(void)
{
	kernel_assert("half a second of ticks", arm_generic_ticks_to_ns(PI_4_FREQUENCY / 2, PI_4_FREQUENCY) == ONE_SECOND_AS_NANOSECONDS / 2ull);
	kernel_assert("a millisecond in ticks", arm_generic_ns_to_ticks(1000000ull, PI_4_FREQUENCY) == 54000ull);
	kernel_assert("a tick at 62.5MHz is 16ns", arm_generic_ticks_to_ns(1, QEMU_FREQUENCY) == 16ull);
	kernel_assert("a part tick rounds down", arm_generic_ns_to_ticks(15ull, QEMU_FREQUENCY) == 0);
}

/* a day of ticks times a billion doesn't fit 64 bits, which is why the seconds are converted apart */
static void test_arm_generic_timer_long_times(void)
{
	const uint64_t ticks = ONE_DAY_SECONDS * PI_4_FREQUENCY + 27000000ull;
	const uint64_t nanoseconds = (ONE_DAY_SECONDS * ONE_SECOND_AS_NANOSECONDS) + (ONE_SECOND_AS_NANOSECONDS / 2ull);
	kernel_assert("a day and half a second of ticks", arm_generic_ticks_to_ns(ticks, PI_4_FREQUENCY) == nanoseconds);
	kernel_assert("a day and half a second as ticks", arm_generic_ns_to_ticks(nanoseconds, PI_4_FREQUENCY) == ticks);
	kernel_assert("the fastest counter keeps a day", arm_generic_ticks_to_ns(ONE_DAY_SECONDS * ARM_GENERIC_TIMER_MAX_FREQUENCY, ARM_GENERIC_TIMER_MAX_FREQUENCY) == ONE_DAY_SECONDS * ONE_SECOND_AS_NANOSECONDS);
}

void test_arm_generic_timer(void)
{
	test_arm_generic_timer_whole_seconds();
	test_arm_generic_timer_part_seconds();
	test_arm_generic_timer_long_times();
}
