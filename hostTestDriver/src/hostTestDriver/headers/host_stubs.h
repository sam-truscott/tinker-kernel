/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef TESTS_DRIVER_HOST_STUBS_H_
#define TESTS_DRIVER_HOST_STUBS_H_

#include <stdint.h>

#include "tinker_api_errors.h"

/* what the host's tgt_map_memory returns, so tests can make a mapping fail */
extern return_t host_map_memory_result;
/* how many calls to tgt_map_memory succeed before host_map_memory_result applies */
extern uint32_t host_map_memory_successes;

#endif /* TESTS_DRIVER_HOST_STUBS_H_ */
