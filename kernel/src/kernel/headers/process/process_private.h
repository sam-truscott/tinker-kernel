/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#ifndef KERNEL_PROCESS_PROCESS_PRIVATE_H_
#define KERNEL_PROCESS_PROCESS_PRIVATE_H_

#include "config.h"
#include "tgt.h"
#include "process/thread.h"
#include "memory/mem_pages.h"
#include "utils/collections/hashed_map.h"

typedef struct process_t
{
	scheduler_t * 			scheduler;
	alarm_manager_t * 		alarm_manager;
	uint32_t				process_id;
	thread_t *				threads[MAX_THREADS];
	mem_pool_info_t * 		private_pool;
	mem_t					region;
	mem_pages_t *			user_pages;
	mem_pages_t *			kernel_pages;
	mem_t					heap_start;
	mem_t					heap_break;
	mem_t					heap_end;
	void *					image_memory;
	struct process_t *		parent;
	mem_t					charged;
	mem_t					budget;
	/* registry entries it owns, limited to MAX_NAMED_OBJECTS_PER_PROCESS */
	uint32_t				named_objects;
	/* alarms set for its sleeps and timers, limited to MAX_ALARMS_PER_PROCESS */
	uint32_t				alarms;
	object_table_t *		object_table;
	/* allocated up front so exiting never needs memory from a full pool */
	map_it_t *				exit_iterator;
	object_number_t			object_number;
	bool_t					kernel_process;
	/* the highest priority its threads, timers and child processes may have */
	priority_t				max_priority;
	tgt_mem_t				mem_info;
	mem_section_t *			first_section;
	char					image[MAX_PROCESS_IMAGE_LEN + 1];
	thread_t * 				initial_thread;
	mem_pool_info_t * 		parent_pool;
	tgt_pg_tbl_t *			page_table;
} process_internal_t;

#endif /* KERNEL_PROCESS_PROCESS_PRIVATE_H_ */
