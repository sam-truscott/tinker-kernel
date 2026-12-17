/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef TGT_IO_H_
#define TGT_IO_H_

#include "tgt_types.h"

/* as in the 32-bit tgt_io.h: optimising these keeps the always_inline accessors inlined in debug builds */
#pragma GCC push_options
#pragma GCC optimize ("-Og")
#define out_(N,T) \
	static inline void out_##N(T * const addr, T value) __attribute__((always_inline)); \
	static inline void out_##N(T * const addr, T value) \
	{ \
		*((volatile T *)(addr)) = value; \
		__asm__ volatile ("dmb sy" : : : "memory"); \
	}

#define in_(N,T) \
	static inline T in_##N(const T * const addr) __attribute__((always_inline));\
	static inline T in_##N(const T * const addr) \
	{ \
		__asm__ volatile ("dmb sy" : : : "memory"); \
		return *((const volatile T*)(addr)); \
	}

out_(u8, uint8_t)
out_(s8, int8_t)
out_(u16, uint16_t)
out_(s16, int16_t)
out_(u32, uint32_t)
out_(s32, int32_t)
out_(u64, uint64_t)
out_(s64, int64_t)
in_(u8, uint8_t)
in_(s8, int8_t)
in_(u16, uint16_t)
in_(s16, int16_t)
in_(u32, uint32_t)
in_(s32, int32_t)
in_(u64, uint64_t)
in_(s64, int64_t)

#pragma GCC pop_options

#endif /* TGT_IO_H_ */
