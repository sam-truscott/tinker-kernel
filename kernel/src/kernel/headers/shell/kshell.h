/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef KSHELL_H_
#define KSHELL_H_

#include "process/process_list.h"
#include "objects/registry.h"

void kshell_setup(
		mem_pool_info_t * const pool,
		proc_list_t * const proc_list);

void kshell_set_input_device(const char * const dev);

/* opens the input pipe before the shell thread runs, so keys typed while apps run are kept */
return_t kshell_open_input(
		registry_t * const registry,
		process_t * const kernel_process);

void kshell_start(void);

#endif /* KSHELL_H_ */
