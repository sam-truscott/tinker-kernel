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

/* the words stored per pass of the main loop: fewer loop instructions per byte, which the big boot-time clear and the unoptimised debug build notice */
#define MEMSET_BLOCK_WORDS 4u
#define MEMSET_BLOCK_SIZE (MEMSET_BLOCK_WORDS * sizeof(memset_word_t))

/*
 * Words where it can (the target may fault on, or be slow at, unaligned and byte accesses, device memory especially),
 * four at a time while there are that many, then the bytes left at either end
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
	while (remaining >= MEMSET_BLOCK_SIZE)
	{
		words[0] = pattern;
		words[1] = pattern;
		words[2] = pattern;
		words[3] = pattern;
		words += MEMSET_BLOCK_WORDS;
		remaining -= MEMSET_BLOCK_SIZE;
	}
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
