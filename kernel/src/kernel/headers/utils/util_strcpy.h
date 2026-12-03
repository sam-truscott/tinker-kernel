/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2015] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef KERNEL_UTILS_UTIL_STRCPY_H_
#define KERNEL_UTILS_UTIL_STRCPY_H_

#include "tgt_types.h"

/* copies at most max characters and always terminates, so destination must hold max + 1 */
char * util_strcpy (char * destination, const char * source, const uint32_t max);

#endif /* KERNEL_UTILS_UTIL_STRCPY_H_ */
