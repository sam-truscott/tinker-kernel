/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2015] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "utils/util_strcpy.h"

#include "utils/util_strlen.h"
#include "utils/util_memcpy.h"

char * util_strcpy (char * destination, const char * source, const uint32_t max)
{
	const uint32_t length = util_strlen(source, max);
	util_memcpy(destination, source, length);
	destination[length] = '\0';
	return destination;
}
