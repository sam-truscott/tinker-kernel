/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef UTIL_I_TO_A_H_
#define UTIL_I_TO_A_H_

#include "tinker_api.h"

void util_i_to_a(const int32_t i, char buffer[], const uint32_t buffer_length);

void util_i_to_h(
		const mem_t value,
		char buffer[],
		const uint32_t buffer_length);

#endif /* UTIL_I_TO_A_H_ */
