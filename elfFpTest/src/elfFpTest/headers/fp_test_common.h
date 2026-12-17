/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef FP_TEST_COMMON_H_
#define FP_TEST_COMMON_H_

/*
 * Shared by the FP test apps. The register helpers are inline asm only, so no compiler generated code can
 * disturb the registers they set or read. FP_TEST_D32 also covers d16-d31, which only a NEON FPU has. On AArch64 every
 * app covers v0-v31 whole (128 bits), and FPCR and FPSR stand in for FPSCR (the rounding mode is in the same bits).
 */

/* a release build (-Oz) leaves the larger helpers as calls, which -Winline (an error here) reports for an inline function */
#pragma GCC diagnostic ignored "-Winline"

#include <stdint.h>
#include "tinker_api_process.h"
#include "tinker_api_time.h"

#define FPSCR_ROUNDING_MASK 0x00C00000u
#define FPSCR_ROUND_TOWARDS_ZERO 0x00C00000u
#define FPSCR_ROUND_TOWARDS_PLUS 0x00400000u
#define MESSAGE_MAX 128
#define NUMBER_DIGITS_MAX 10

#define FOR_EACH_LOW_REGISTER(action) \
	action(0) action(1) action(2) action(3) action(4) action(5) action(6) action(7) \
	action(8) action(9) action(10) action(11) action(12) action(13) action(14) action(15)
#define FOR_EACH_HIGH_REGISTER(action) \
	action(16) action(17) action(18) action(19) action(20) action(21) action(22) action(23) \
	action(24) action(25) action(26) action(27) action(28) action(29) action(30) action(31)

#if defined(__aarch64__)
#define FOR_EACH_REGISTER(action) FOR_EACH_LOW_REGISTER(action) FOR_EACH_HIGH_REGISTER(action)
#define REGISTERS_NAME "v0-v31"
#elif defined(FP_TEST_D32)
#define FOR_EACH_REGISTER(action) FOR_EACH_LOW_REGISTER(action) FOR_EACH_HIGH_REGISTER(action)
#define REGISTERS_NAME "d0-d31"
#else
#define FOR_EACH_REGISTER(action) FOR_EACH_LOW_REGISTER(action)
#define REGISTERS_NAME "d0-d15"
#endif

static inline void say(const char * const text)
{
	int length = 0;
	while (length < MESSAGE_MAX && text[length] != 0)
	{
		length++;
	}
	tinker_debug(text, length);
}

/* a line of text and decimal numbers, cut off if it would not fit */
typedef struct
{
	char text[MESSAGE_MAX];
	uint32_t length;
} message_t;

/* there is no libc in these apps, so no memset or memcpy for an initialiser to use */
static inline void message_start(message_t * const message)
{
	message->length = 0;
	message->text[0] = 0;
}

static inline void message_add(
		message_t * const message,
		const char * const text)
{
	for (uint32_t index = 0 ; text[index] != 0 && message->length < MESSAGE_MAX - 1 ; index++)
	{
		message->text[message->length++] = text[index];
	}
	message->text[message->length] = 0;
}

static inline void message_add_number(
		message_t * const message,
		const uint32_t number)
{
	char digits[NUMBER_DIGITS_MAX + 1];
	uint32_t remaining = number;
	for (uint32_t index = NUMBER_DIGITS_MAX ; index > 0 ; index--)
	{
		digits[index - 1] = (char)('0' + (remaining % 10u));
		remaining /= 10u;
	}
	digits[NUMBER_DIGITS_MAX] = 0;
	uint32_t first = 0;
	while (first < NUMBER_DIGITS_MAX - 1 && digits[first] == '0')
	{
		first++;
	}
	message_add(message, &digits[first]);
}

static inline void message_say(const message_t * const message)
{
	say(message->text);
}

static inline uint32_t now_microseconds(void)
{
	tinker_time_t now = TINKER_ZERO_TIME;
	tinker_get_time(&now);
	return (uint32_t)now.seconds * ONE_SECOND_AS_US + (uint32_t)now.nanoseconds / ONE_US_AS_NANOSECONDS;
}

#if defined(__aarch64__)

/* FPCR holds what the 32-bit FPSCR does for the apps: the rounding mode, in the same bits */
static inline void write_fpscr(const uint32_t value)
{
	__asm__ volatile("msr fpcr, %[value]" : : [value]"r" ((uint64_t)value));
}

static inline uint32_t read_fpscr(void)
{
	uint64_t value;
	__asm__ volatile("mrs %[value], fpcr" : [value]"=r" (value));
	return (uint32_t)value;
}

static inline uint32_t read_fpsr(void)
{
	uint64_t value;
	__asm__ volatile("mrs %[value], fpsr" : [value]"=r" (value));
	return (uint32_t)value;
}

static inline uint32_t read_all_registers_or(void)
{
	uint64_t bits = 0;
	uint64_t low;
	uint64_t high;
#define READ_REGISTER(number) \
	__asm__ volatile("fmov %[low], d" #number "\n\tmov %[high], v" #number ".d[1]" : [low]"=r" (low), [high]"=r" (high)); \
	bits |= low | high;
	FOR_EACH_REGISTER(READ_REGISTER)
#undef READ_REGISTER
	return (uint32_t)(bits | (bits >> 32));
}

/*
 * A register's low half holds pattern + its number in its low word and the complement of that in its high word, and
 * its high half the complement of the low half. There is no clobber list: v8-v15 are callee-saved, so naming them
 * would make gcc restore them when it returns from here.
 */
static inline void fill_all_registers(const uint32_t pattern)
{
	uint64_t low;
	uint64_t high;
#define FILL_REGISTER(number) \
	low = ((uint64_t)~(pattern + number) << 32) | (pattern + number); \
	high = ~low; \
	__asm__ volatile("fmov d" #number ", %[low]\n\tmov v" #number ".d[1], %[high]" : : [low]"r" (low), [high]"r" (high));
	FOR_EACH_REGISTER(FILL_REGISTER)
#undef FILL_REGISTER
}

static inline uint32_t count_wrong_registers(const uint32_t pattern)
{
	uint32_t wrong = 0;
	uint64_t low;
	uint64_t high;
	uint64_t expected;
#define CHECK_REGISTER(number) \
	__asm__ volatile("fmov %[low], d" #number "\n\tmov %[high], v" #number ".d[1]" : [low]"=r" (low), [high]"=r" (high)); \
	expected = ((uint64_t)~(pattern + number) << 32) | (pattern + number); \
	wrong += (low != expected || high != ~expected) ? 1u : 0u;
	FOR_EACH_REGISTER(CHECK_REGISTER)
#undef CHECK_REGISTER
	return wrong;
}

/* the registers, FPCR and FPSR of a thread's first use of the FPU: whatever was there before must not be visible */
static inline uint32_t check_registers_are_zero(void)
{
	return read_all_registers_or() | read_fpscr() | read_fpsr();
}

#else

static inline void write_fpscr(const uint32_t value)
{
	__asm__ volatile("vmsr fpscr, %[value]" : : [value]"r" (value));
}

static inline uint32_t read_fpscr(void)
{
	uint32_t value;
	__asm__ volatile("vmrs %[value], fpscr" : [value]"=r" (value));
	return value;
}

static inline uint32_t read_all_registers_or(void)
{
	uint32_t bits = 0;
	uint32_t low;
	uint32_t high;
#define READ_REGISTER(number) \
	__asm__ volatile("vmov %[low], %[high], d" #number : [low]"=r" (low), [high]"=r" (high)); \
	bits |= low | high;
	FOR_EACH_REGISTER(READ_REGISTER)
#undef READ_REGISTER
	return bits;
}

/* a register holds pattern + its number in the low word and the complement of that in the high word */
static inline void fill_all_registers(const uint32_t pattern)
{
	uint32_t low;
	uint32_t high;
#define FILL_REGISTER(number) \
	low = pattern + number; \
	high = ~low; \
	__asm__ volatile("vmov d" #number ", %[low], %[high]" : : [low]"r" (low), [high]"r" (high));
	FOR_EACH_REGISTER(FILL_REGISTER)
#undef FILL_REGISTER
}

static inline uint32_t count_wrong_registers(const uint32_t pattern)
{
	uint32_t wrong = 0;
	uint32_t low;
	uint32_t high;
#define CHECK_REGISTER(number) \
	__asm__ volatile("vmov %[low], %[high], d" #number : [low]"=r" (low), [high]"=r" (high)); \
	wrong += (low != (pattern + number) || high != ~(pattern + number)) ? 1u : 0u;
	FOR_EACH_REGISTER(CHECK_REGISTER)
#undef CHECK_REGISTER
	return wrong;
}

/* the registers and FPSCR of a thread's first use of the FPU: whatever was there before must not be visible */
static inline uint32_t check_registers_are_zero(void)
{
	return read_all_registers_or() | read_fpscr();
}

#endif /* __aarch64__ */

#endif /* FP_TEST_COMMON_H_ */
