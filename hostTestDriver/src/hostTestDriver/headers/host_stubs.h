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
#include "tgt_types.h"

/* what the host's tgt_map_memory returns, so tests can make a mapping fail */
extern return_t host_map_memory_result;
/* how many calls to tgt_map_memory succeed before host_map_memory_result applies */
extern uint32_t host_map_memory_successes;

/* the end of usable memory the host reports, 0 for the real end of its memory */
extern mem_t host_usable_memory_end;

#define HOST_FPU_CALLS_MAX 31
/* the FPU hooks the host stubs were called with since host_fpu_reset, in order: E enable, D disable, S save, Z zero, L load */
extern char host_fpu_calls[];
extern uint32_t host_fpu_call_count;
/* what tgt_fpu_is_access_trap returns */
extern bool_t host_fpu_access_trap;
/* the blocks the last save and load were given */
extern const fp_block_t * host_fpu_saved;
extern const fp_block_t * host_fpu_loaded;
void host_fpu_reset(void);

/* what tgt_code_loaded was last given, and how many times it was called */
extern const void * host_code_loaded_start;
extern mem_t host_code_loaded_size;
extern uint32_t host_code_loaded_count;

#endif /* TESTS_DRIVER_HOST_STUBS_H_ */
