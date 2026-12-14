/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "utils/util_memset.h"

#if defined(MEMSET)
#include <string.h>
#else
/* the word stores are aliased to the bytes they cover */
typedef mem_t __attribute__((__may_alias__)) memset_word_t;

/*
 * Words where it can (the target may fault on, or be slow at, unaligned and byte accesses, as the AArch64 kernel is with
 * its caches off: a byte store there takes a microsecond), then the bytes left at either end
 */
void* memset(void * address, uint32_t value, mem_t size)
{
	const uint8_t fill = (uint8_t)value;
	const mem_t pattern = (mem_t)fill * (((mem_t)-1) / 0xFFu);
	uint8_t * bytes = (uint8_t*) address;
	mem_t remaining = size;
	while (remaining != 0 && ((mem_t)bytes % sizeof(memset_word_t)) != 0)
	{
		*bytes++ = fill;
		remaining--;
	}
	memset_word_t * words = (memset_word_t*)(mem_t)bytes;
	while (remaining >= sizeof(memset_word_t))
	{
		*words++ = pattern;
		remaining -= sizeof(memset_word_t);
	}
	bytes = (uint8_t*)(mem_t)words;
	while (remaining-- != 0)
	{
		*bytes++ = fill;
	}
	return address;
}
#endif

void* util_memset(
		void * address,
		uint32_t value,
		mem_t size)
{
	return memset(address, value, size);
}
