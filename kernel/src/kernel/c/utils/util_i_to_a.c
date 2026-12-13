/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "utils/util_i_to_a.h"

#include "utils/util_strlen.h"
#include "utils/util_reverse_string.h"
#include "utils/util_trim.h"
#include "utils/util_memset.h"

static int get_n(int * const number)
{
       const int r = (*number) % 10;
       (*number) /= 10;
       return r;
}

void util_i_to_a(const int32_t i, char buffer[], const uint32_t buffer_length)
{
	if (buffer)
	{
		if (i == 0)
		{
			/* short cut */
			buffer[0] = '0';
			buffer[1] = '\0';
		}
		else
		{
			int p = 0;

			char rev_buffer[buffer_length];
			util_memset(rev_buffer, 0, buffer_length);

			const bool_t is_neg = i < 0;
			int n = i;
			if (is_neg)
			{
			   n = i * -1;
			}
			while (n > 0)
			{
				  const int tmp = get_n(&n);
				  rev_buffer[p++] = (char)(tmp + '0');
			}
			if(is_neg)
			{
				rev_buffer[p++] = '-';
			}

			{
				const uint32_t number_length = util_strlen(rev_buffer, buffer_length);
				const uint32_t new_length = util_trim(rev_buffer, number_length);
				util_reverse_string(rev_buffer, new_length, buffer);
			}
		}
	}
}

void util_i_to_h(
		const mem_t value,
		char buffer[],
		const uint32_t buffer_length)
{
	if (!buffer)
	{
		return;
	}
	uint32_t digits = 0;
	for (mem_t rest = value ; rest != 0 ; rest >>= 4)
	{
		digits++;
	}
	if (digits == 0)
	{
		buffer[0] = '0';
		buffer[1] = '\0';
		return;
	}
	if (digits > buffer_length)
	{
		buffer[0] = '\0';
		return;
	}
	buffer[digits] = '\0';
	mem_t rest = value;
	for (uint32_t position = digits ; position > 0 ; position--)
	{
		const uint32_t nibble = (uint32_t)(rest & 0xF);
		buffer[position - 1] = (char)((nibble < 10) ? ('0' + nibble) : ('A' + (nibble - 10)));
		rest >>= 4;
	}
}
