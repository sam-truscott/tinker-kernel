/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

/*
 * Two threads use the FPU at the same time and are switched by sleeping and by the scheduler's timer.
 * Each one checks that:
 *  - the FPU registers it first sees are zero, so nothing of the previous owner leaks into it
 *  - registers it filled with its own pattern still hold it after the other thread has used the FPU
 *  - compiler generated arithmetic, whose values live in FPU registers across the switches, is exact
 * FP_TEST_D32 also covers d16-d31, which only a NEON FPU has.
 */

#include <stdint.h>
#include "tinker_api_process.h"
#include "tinker_api_time.h"

#define FPSCR_ROUNDING_MASK 0x00C00000u
#define FPSCR_ROUND_TOWARDS_ZERO 0x00C00000u
#define FPSCR_ROUND_TOWARDS_PLUS 0x00400000u
/* a thread's registers hold pattern + register number in the low word and its complement in the high word */
#define PATTERN_FIRST 0x10000000u
#define PATTERN_SECOND 0x20000000u
#define HOLD_ROUNDS 40
#define ACCUMULATE_ROUNDS 20
#define ACCUMULATE_STEPS 20000u
#define SLEEP_MILLISECONDS 1
#define WAIT_ROUNDS 2000
#define THREAD_STACK 4096
#define MESSAGE_MAX 96

#define FOR_EACH_LOW_REGISTER(action) \
	action(0) action(1) action(2) action(3) action(4) action(5) action(6) action(7) \
	action(8) action(9) action(10) action(11) action(12) action(13) action(14) action(15)
#define FOR_EACH_HIGH_REGISTER(action) \
	action(16) action(17) action(18) action(19) action(20) action(21) action(22) action(23) \
	action(24) action(25) action(26) action(27) action(28) action(29) action(30) action(31)

#if defined(FP_TEST_D32)
#define FOR_EACH_REGISTER(action) FOR_EACH_LOW_REGISTER(action) FOR_EACH_HIGH_REGISTER(action)
#define REGISTERS_NAME "d0-d31"
#else
#define FOR_EACH_REGISTER(action) FOR_EACH_LOW_REGISTER(action)
#define REGISTERS_NAME "d0-d15"
#endif

static const tinker_time_t pause_time = { 0, SLEEP_MILLISECONDS * ONE_MS_AS_NANOSECONDS };
static volatile uint32_t second_thread_failures = 0;
static volatile uint32_t second_thread_done = 0;
static uint8_t priority = 0;

static void say(const char * const text)
{
	int length = 0;
	while (length < MESSAGE_MAX && text[length] != 0)
	{
		length++;
	}
	tinker_debug(text, length);
}

static void pause_thread(void)
{
	tinker_sleep(&pause_time);
}

static inline void write_fpscr(const uint32_t value)
{
	asm volatile("vmsr fpscr, %[value]" : : [value]"r" (value));
}

static inline uint32_t read_fpscr(void)
{
	uint32_t value;
	asm volatile("vmrs %[value], fpscr" : [value]"=r" (value));
	return value;
}

/* only inline asm touches the FPU in the next three, so no compiler generated code can disturb the registers */
static uint32_t read_all_registers_or(void)
{
	uint32_t bits = 0;
	uint32_t low;
	uint32_t high;
#define READ_REGISTER(number) \
	asm volatile("vmov %[low], %[high], d" #number : [low]"=r" (low), [high]"=r" (high)); \
	bits |= low | high;
	FOR_EACH_REGISTER(READ_REGISTER)
#undef READ_REGISTER
	return bits;
}

static void fill_all_registers(const uint32_t pattern)
{
	uint32_t low;
	uint32_t high;
#define FILL_REGISTER(number) \
	low = pattern + number; \
	high = ~low; \
	asm volatile("vmov d" #number ", %[low], %[high]" : : [low]"r" (low), [high]"r" (high));
	FOR_EACH_REGISTER(FILL_REGISTER)
#undef FILL_REGISTER
}

static uint32_t count_wrong_registers(const uint32_t pattern)
{
	uint32_t wrong = 0;
	uint32_t low;
	uint32_t high;
#define CHECK_REGISTER(number) \
	asm volatile("vmov %[low], %[high], d" #number : [low]"=r" (low), [high]"=r" (high)); \
	wrong += (low != (pattern + number) || high != ~(pattern + number)) ? 1u : 0u;
	FOR_EACH_REGISTER(CHECK_REGISTER)
#undef CHECK_REGISTER
	return wrong;
}

/* the thread's first use of the FPU: whatever the previous owner left must not be visible */
static uint32_t check_registers_are_zero(void)
{
	return read_all_registers_or() | read_fpscr();
}

/* fills the registers and FPSCR, lets the other thread use the FPU, then checks nothing changed */
static uint32_t hold_registers(
		const uint32_t pattern,
		const uint32_t rounding)
{
	uint32_t wrong = 0;
	fill_all_registers(pattern);
	write_fpscr(rounding);
	for (int round = 0 ; round < HOLD_ROUNDS ; round++)
	{
		pause_thread();
		wrong += count_wrong_registers(pattern);
		wrong += ((read_fpscr() & FPSCR_ROUNDING_MASK) != rounding) ? 1u : 0u;
	}
	return wrong;
}

/*
 * Optimised so the accumulators stay in (callee saved) FPU registers across the pauses, which is what must be
 * preserved. All the values are small whole numbers, so the sums are exact.
 */
static uint32_t __attribute__((noinline, optimize("O2"))) accumulate(const uint32_t id)
{
	const double step_a = (double)(id + 1u);
	const double step_b = (double)(id + 3u);
	const double step_c = (double)(id + 5u);
	const float step_f = (float)(id + 2u);
	double sum_a = 0.0;
	double sum_b = 0.0;
	double sum_c = 0.0;
	float sum_f = 0.0f;
	for (int round = 0 ; round < ACCUMULATE_ROUNDS ; round++)
	{
		for (uint32_t step = 0 ; step < ACCUMULATE_STEPS ; step++)
		{
			sum_a += step_a;
			sum_b += step_b;
			sum_c += step_c;
			sum_f += step_f;
		}
		pause_thread();
	}
	const double total = (double)(ACCUMULATE_ROUNDS * ACCUMULATE_STEPS);
	const double expected_a = step_a * total;
	const double expected_b = step_b * total;
	const double expected_c = step_c * total;
	const float expected_f = step_f * (float)(ACCUMULATE_ROUNDS * ACCUMULATE_STEPS);
	uint32_t wrong = 0;
	wrong += (sum_a < expected_a || sum_a > expected_a) ? 1u : 0u;
	wrong += (sum_b < expected_b || sum_b > expected_b) ? 1u : 0u;
	wrong += (sum_c < expected_c || sum_c > expected_c) ? 1u : 0u;
	wrong += (sum_f < expected_f || sum_f > expected_f) ? 1u : 0u;
	return wrong;
}

static uint32_t exercise_fpu(
		const uint32_t id,
		const uint32_t pattern,
		const uint32_t rounding)
{
	uint32_t failures = 0;
	if (hold_registers(pattern, rounding) != 0)
	{
		say("fp-trap-test: FAILED, registers changed while another thread ran\n");
		failures++;
	}
	if (accumulate(id) != 0)
	{
		say("fp-trap-test: FAILED, arithmetic result is wrong\n");
		failures++;
	}
	return failures;
}

static void second_thread(void)
{
	uint32_t failures = 0;
	if (check_registers_are_zero() != 0)
	{
		say("fp-trap-test: FAILED, second thread saw the first thread's FPU state\n");
		failures++;
	}
	failures += exercise_fpu(1, PATTERN_SECOND, FPSCR_ROUND_TOWARDS_PLUS);
	second_thread_failures = failures;
	second_thread_done = 1;
}

static uint32_t start_second_thread(void)
{
	tinker_thread_t self = 0;
	tinker_thread_t other = 0;
	if (tinker_get_thread_object(&self) != NO_ERROR || tinker_get_thread_priority(self, &priority) != NO_ERROR)
	{
		say("fp-trap-test: FAILED, could not get this thread's priority\n");
		return 1;
	}
	if (tinker_create_thread("fp second", &second_thread, priority, THREAD_STACK, 0, &other) != NO_ERROR)
	{
		say("fp-trap-test: FAILED, could not create a thread\n");
		return 1;
	}
	return 0;
}

static uint32_t wait_for_second_thread(void)
{
	for (int round = 0 ; round < WAIT_ROUNDS && !second_thread_done ; round++)
	{
		pause_thread();
	}
	if (!second_thread_done)
	{
		say("fp-trap-test: FAILED, second thread did not finish\n");
		return 1;
	}
	return second_thread_failures;
}

void main(void)
{
	say("fp-trap-test: start " REGISTERS_NAME "\n");
	uint32_t failures = 0;
	if (check_registers_are_zero() != 0)
	{
		say("fp-trap-test: FAILED, first thread saw FPU state from before it\n");
		failures++;
	}
	/* the registers hold this thread's pattern before the second thread starts, so it can only see them as a leak */
	fill_all_registers(PATTERN_FIRST);
	write_fpscr(FPSCR_ROUND_TOWARDS_ZERO);
	failures += start_second_thread();
	failures += exercise_fpu(0, PATTERN_FIRST, FPSCR_ROUND_TOWARDS_ZERO);
	failures += wait_for_second_thread();
	say(failures == 0 ? "fp-trap-test: passed " REGISTERS_NAME "\n" : "fp-trap-test: FAILED\n");
}
