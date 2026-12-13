/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "driver_tests.h"

#include "bcm2835_timer.h"
#include "kernel_assert.h"
#include "memory/mem_pool.h"
#include "tinker_api_time.h"

#define REGISTER_WORDS 8
#define CONTROL_OFFSET 0x00
#define CLOCK_LOW_OFFSET 0x04
#define CLOCK_HIGH_OFFSET 0x08
#define COMPARE_1_OFFSET 0x10
#define COMPARE_3_OFFSET 0x18
#define SCHEDULER_INSTANCE 1
#define SYSTEM_INSTANCE 3
/* the least the driver puts between the counter and the compare, in microseconds */
#define MINIMUM_LEAD_US 10u
/* the furthest ahead the 32 bit compare can tell apart */
#define MAXIMUM_AHEAD_US 0x80000000u

static uint32_t registers[REGISTER_WORDS];
static uint32_t callback_count;
static void * callback_param;

static uint32_t * test_bcm2835_timer_register(const uint32_t offset)
{
	return &registers[offset / sizeof(uint32_t)];
}

static void test_bcm2835_timer_callback(
		tgt_context_t * const context,
		void * const param)
{
	(void)context;
	callback_param = param;
	callback_count++;
}

static void test_bcm2835_timer_reset(
		const uint32_t high,
		const uint32_t low)
{
	for (uint32_t word = 0 ; word < REGISTER_WORDS ; word++)
	{
		registers[word] = 0;
	}
	*test_bcm2835_timer_register(CLOCK_HIGH_OFFSET) = high;
	*test_bcm2835_timer_register(CLOCK_LOW_OFFSET) = low;
	callback_count = 0;
	callback_param = NULL;
}

static void test_bcm2835_timer_new(
		timer_t * const timer,
		const uint8_t instance)
{
	kernel_assert("the timer should be created",
			bcm2835_get_timer(mem_get_default_pool(), timer, registers, instance) == NO_ERROR);
}

static void test_bcm2835_timer_set_microseconds(
		timer_t * const timer,
		const uint32_t seconds,
		const uint32_t microseconds)
{
	tinker_time_t timeout;
	timeout.seconds = seconds;
	timeout.nanoseconds = microseconds * ONE_US_AS_NANOSECONDS;
	timer->timer_setup(timer->usr_data, &timeout, &test_bcm2835_timer_callback, &callback_count);
}

static void test_bcm2835_timer_guards(void)
{
	timer_t timer;
	mem_pool_info_t * const pool = mem_get_default_pool();
	kernel_assert("no registers should be refused", bcm2835_get_timer(pool, &timer, NULL, 1) == PARAMETERS_INVALID);
	kernel_assert("no timer should be refused", bcm2835_get_timer(pool, NULL, registers, 1) == PARAMETERS_INVALID);
	kernel_assert("no pool should be refused", bcm2835_get_timer(NULL, &timer, registers, 1) == PARAMETERS_INVALID);
	kernel_assert("the timer after the last should be refused",
			bcm2835_get_timer(pool, &timer, registers, BCM2835_TIMER_MAX_INSTANCE + 1) == PARAMETERS_INVALID);
	kernel_assert("no clock without registers", bcm2835_get_clock(NULL, pool) == NULL);
	kernel_assert("no clock without a pool", bcm2835_get_clock(registers, NULL) == NULL);
}

static void test_bcm2835_timer_create(void)
{
	test_bcm2835_timer_reset(0, 0);
	timer_t timer;
	test_bcm2835_timer_new(&timer, SCHEDULER_INSTANCE);
	kernel_assert("the timer should have its data", timer.usr_data != NO_TIMER_PARAM && timer.usr_data_size > 0);
	kernel_assert("the timer should have its calls", timer.timer_setup && timer.timer_cancel && timer.timer_isr);
	kernel_assert("a clear status should be left alone", *test_bcm2835_timer_register(CONTROL_OFFSET) == 0);
}

/* a match left over from before the kernel started is cleared by writing its bit */
static void test_bcm2835_timer_clears_stale_status(void)
{
	test_bcm2835_timer_reset(0, 0);
	*test_bcm2835_timer_register(CONTROL_OFFSET) = (1u << SCHEDULER_INSTANCE);
	timer_t timer;
	test_bcm2835_timer_new(&timer, SCHEDULER_INSTANCE);
	kernel_assert("only the timer's own bit should be written",
			*test_bcm2835_timer_register(CONTROL_OFFSET) == (1u << SCHEDULER_INSTANCE));
}

static void test_bcm2835_timer_future(void)
{
	test_bcm2835_timer_reset(0, 1000);
	timer_t timer;
	test_bcm2835_timer_new(&timer, SCHEDULER_INSTANCE);
	test_bcm2835_timer_set_microseconds(&timer, 0, 5000);
	kernel_assert("a future time is the compare", *test_bcm2835_timer_register(COMPARE_1_OFFSET) == 5000);
	kernel_assert("the other compare is left alone", *test_bcm2835_timer_register(COMPARE_3_OFFSET) == 0);
}

static void test_bcm2835_timer_instance_three(void)
{
	test_bcm2835_timer_reset(0, 1000);
	timer_t timer;
	test_bcm2835_timer_new(&timer, SYSTEM_INSTANCE);
	test_bcm2835_timer_set_microseconds(&timer, 1, 0);
	kernel_assert("timer 3 uses compare 3", *test_bcm2835_timer_register(COMPARE_3_OFFSET) == 1000000);
	kernel_assert("compare 1 is left alone", *test_bcm2835_timer_register(COMPARE_1_OFFSET) == 0);
}

/* a time that has passed would only match when the counter wrapped, about 71 minutes later */
static void test_bcm2835_timer_past(void)
{
	test_bcm2835_timer_reset(0, 1000);
	timer_t timer;
	test_bcm2835_timer_new(&timer, SCHEDULER_INSTANCE);
	test_bcm2835_timer_set_microseconds(&timer, 0, 500);
	kernel_assert("a past time is moved just ahead", *test_bcm2835_timer_register(COMPARE_1_OFFSET) == 1000 + MINIMUM_LEAD_US);
}

static void test_bcm2835_timer_now(void)
{
	test_bcm2835_timer_reset(0, 1000);
	timer_t timer;
	test_bcm2835_timer_new(&timer, SCHEDULER_INSTANCE);
	test_bcm2835_timer_set_microseconds(&timer, 0, 1000);
	kernel_assert("the current time is moved just ahead", *test_bcm2835_timer_register(COMPARE_1_OFFSET) == 1000 + MINIMUM_LEAD_US);
}

static void test_bcm2835_timer_too_close(void)
{
	test_bcm2835_timer_reset(0, 1000);
	timer_t timer;
	test_bcm2835_timer_new(&timer, SCHEDULER_INSTANCE);
	test_bcm2835_timer_set_microseconds(&timer, 0, 1003);
	kernel_assert("a time inside the lead is moved to the lead", *test_bcm2835_timer_register(COMPARE_1_OFFSET) == 1000 + MINIMUM_LEAD_US);
}

/* the compare only has 32 bits, so a time that far ahead is brought forward for the alarm manager to re-arm */
static void test_bcm2835_timer_too_far(void)
{
	test_bcm2835_timer_reset(0, 1000);
	timer_t timer;
	test_bcm2835_timer_new(&timer, SCHEDULER_INSTANCE);
	test_bcm2835_timer_set_microseconds(&timer, 4000, 0);
	kernel_assert("a time too far ahead is brought forward",
			*test_bcm2835_timer_register(COMPARE_1_OFFSET) == (uint32_t)(1000u + MAXIMUM_AHEAD_US));
}

/* the compare is the low half of a 64 bit time, so a carry into the upper half is a plain wrap of the compare */
static void test_bcm2835_timer_carry(void)
{
	test_bcm2835_timer_reset(1, 0xFFFFFF00u);
	timer_t timer;
	test_bcm2835_timer_new(&timer, SCHEDULER_INSTANCE);
	test_bcm2835_timer_set_microseconds(&timer, 0, 5000);
	kernel_assert("a past time over the carry is moved just ahead",
			*test_bcm2835_timer_register(COMPARE_1_OFFSET) == (uint32_t)(0xFFFFFF00u + MINIMUM_LEAD_US));
}

static void test_bcm2835_timer_clock(void)
{
	test_bcm2835_timer_reset(0, 1234);
	clock_device_t * const clock = bcm2835_get_clock(registers, mem_get_default_pool());
	kernel_assert("the clock should be created", clock != NULL && clock->get_time != NULL);
	kernel_assert("the clock counts microseconds as nanoseconds", clock->get_time(clock->user_data) == 1234000ull);
	*test_bcm2835_timer_register(CLOCK_HIGH_OFFSET) = 1;
	*test_bcm2835_timer_register(CLOCK_LOW_OFFSET) = 0;
	kernel_assert("the clock uses the upper half", clock->get_time(clock->user_data) == (1ull << 32) * 1000ull);
}

static void test_bcm2835_timer_isr(void)
{
	test_bcm2835_timer_reset(0, 1000);
	timer_t timer;
	test_bcm2835_timer_new(&timer, SCHEDULER_INSTANCE);
	kernel_assert("an isr with no callback should be reported",
			timer.timer_isr(NULL, timer.usr_data) == TIMER_CALLBACK_MISSING);
	test_bcm2835_timer_set_microseconds(&timer, 0, 5000);
	kernel_assert("the isr should be handled", timer.timer_isr(NULL, timer.usr_data) == NO_ERROR);
	kernel_assert("the callback should be called once with its parameter",
			callback_count == 1 && callback_param == &callback_count);
	kernel_assert("an isr with no timer should be refused", timer.timer_isr(NULL, NO_TIMER_PARAM) == PARAMETERS_INVALID);
}

void test_bcm2835_timer(void)
{
	test_bcm2835_timer_guards();
	test_bcm2835_timer_create();
	test_bcm2835_timer_clears_stale_status();
	test_bcm2835_timer_future();
	test_bcm2835_timer_instance_three();
	test_bcm2835_timer_past();
	test_bcm2835_timer_now();
	test_bcm2835_timer_too_close();
	test_bcm2835_timer_too_far();
	test_bcm2835_timer_carry();
	test_bcm2835_timer_clock();
	test_bcm2835_timer_isr();
}
