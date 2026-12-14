/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "utils/util_memcpy.h"

#define SIZE_OF_64 sizeof(uint64_t)
#define SIZE_OF_32 sizeof(uint32_t)
#define SIZE_OF_16 sizeof(uint16_t)
#define SIZE_OF_8 sizeof(uint8_t)

#if defined(MEMCPY)
#include <string.h>
#else
/* the word accesses are aliased to the bytes they cover */
typedef uint64_t __attribute__((__may_alias__)) memcpy_word64_t;
typedef uint32_t __attribute__((__may_alias__)) memcpy_word32_t;

static mem_t memcpy_word_size(
		const mem_t dst,
		const mem_t src)
{
	const mem_t mismatch = dst ^ src;
	return (mismatch % SIZE_OF_64) == 0 ? SIZE_OF_64 : ((mismatch % SIZE_OF_32) == 0 ? SIZE_OF_32 : SIZE_OF_8);
}

/*
 * Words where the source and destination are misaligned by the same amount (the target may fault on, or be slow at,
 * unaligned and byte accesses, as the AArch64 kernel is with its caches off: a byte store there takes a microsecond),
 * then the bytes left at either end. Forwards, as the bytes were, so a destination below an overlapping source is fine.
 */
void memcpy(void * dst, const void * src, mem_t size)
{
	const mem_t word_size = memcpy_word_size((mem_t)dst, (mem_t)src);
	const uint8_t * real_src = (const uint8_t*)src;
	uint8_t * real_dst = (uint8_t*)dst;
	mem_t remaining = size;
	while (remaining != 0 && word_size != SIZE_OF_8 && ((mem_t)real_dst % word_size) != 0)
	{
		*real_dst++ = *real_src++;
		remaining--;
	}
	while (word_size == SIZE_OF_64 && remaining >= SIZE_OF_64)
	{
		*(memcpy_word64_t*)(mem_t)real_dst = *(const memcpy_word64_t*)(mem_t)real_src;
		real_dst += SIZE_OF_64;
		real_src += SIZE_OF_64;
		remaining -= SIZE_OF_64;
	}
	while (word_size == SIZE_OF_32 && remaining >= SIZE_OF_32)
	{
		*(memcpy_word32_t*)(mem_t)real_dst = *(const memcpy_word32_t*)(mem_t)real_src;
		real_dst += SIZE_OF_32;
		real_src += SIZE_OF_32;
		remaining -= SIZE_OF_32;
	}
	while (remaining-- != 0)
	{
		*real_dst++ = *real_src++;
	}
}
#endif

void util_memcpy(
		void * dst,
		const void * src,
		mem_t size)
{
	memcpy(dst, src, size);
}
