/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2015] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef TESTS_DRIVER_TGT_IO_H_
#define TESTS_DRIVER_TGT_IO_H_

#include "tgt_types.h"

/* plain memory stands in for the registers, so the drivers can run against a block of memory in a test */
static inline uint32_t in_u32(const uint32_t * const addr)
{
	return *((const volatile uint32_t*)addr);
}

static inline uint8_t in_u8(const uint8_t * const addr)
{
	return *((const volatile uint8_t*)addr);
}

static inline void out_u8(
		uint8_t * const addr,
		const uint8_t value)
{
	*((volatile uint8_t*)addr) = value;
}

static inline void out_u32(
		uint32_t * const addr,
		const uint32_t value)
{
	*((volatile uint32_t*)addr) = value;
}

#endif /* TESTS_DRIVER_TGT_IO_H_ */
