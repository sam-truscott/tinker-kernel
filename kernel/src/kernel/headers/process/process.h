/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef PROCESS_H_
#define PROCESS_H_

#include "tgt_types.h"
#include "process/thread.h"
#include "memory/mem_section.h"
#include "memory/mem_pages.h"
#include "objects/object_table.h"
#include "scheduler/scheduler.h"
#include "time/alarm_manager.h"

typedef struct process_t process_t;

/*
HASH_MAP_TYPE_ITERATOR_TYPE(thread_it_t)
HASH_MAP_TYPE_ITERATOR_SPEC(extern, thread_it_t, thread_t*)
*/

return_t process_create(
		scheduler_t * const scheduler,
		alarm_manager_t * const alarm_manager,
		mem_pool_info_t * const mempool,
		const uint32_t pid,
		const char * const name,
		const bool_t is_kernel,
		tinker_meminfo_t * const meminfo,
		const mem_section_t * ksection,
		process_t ** process);

uint32_t process_get_pid(const process_t * const process);

const char * process_get_image(const process_t * const process);

bool_t process_is_kernel(const process_t * const process);

/* the highest priority the process's threads and timers may have, and that it may start processes at */
priority_t process_get_max_priority(const process_t * const process);

void process_set_max_priority(
		process_t * const process,
		const priority_t priority);

/* PARAMETERS_OUT_OF_RANGE if priority is above the process's ceiling; kernel processes have none */
return_t process_check_priority(
		const process_t * const process,
		const priority_t priority);

object_number_t process_get_oid(const process_t * const process);

void process_set_oid(
		process_t * const process,
		const object_number_t oid);

mem_pool_info_t * process_get_mem_pool(const process_t * const process);

/* pages mapped into the process: heap, thread stacks and shared memory */
mem_pages_t * process_get_user_pages(const process_t * const process);

/* pages only the kernel can access: pipe buffers */
mem_pages_t * process_get_kernel_pages(const process_t * const process);

/* default pool memory a process with this meminfo uses, excluding its ELF image */
mem_t process_memory_needed(const tinker_meminfo_t * const meminfo);

/* takes size from the process's budget for children, if it and the kernel's reserve allow */
bool_t process_reserve_memory(process_t * const process, const mem_t size);

void process_release_memory(process_t * const process, const mem_t size);

/* false once a user process owns MAX_NAMED_OBJECTS_PER_PROCESS registry entries */
bool_t process_reserve_named_object(process_t * const process);

void process_release_named_object(process_t * const process);

uint32_t process_get_named_objects(const process_t * const process);

/* false once a user process has MAX_ALARMS_PER_PROCESS alarms set */
bool_t process_reserve_alarm(process_t * const process);

void process_release_alarm(process_t * const process);

uint32_t process_get_alarms(const process_t * const process);

/* parent (NULL if started by the kernel) is refunded charged bytes when the process exits */
void process_set_creator(
		process_t * const process,
		process_t * const parent,
		const mem_t charged,
		void * const image_memory);

void process_forget_parent(process_t * const process, const process_t * const parent);

/* NULL if started by the kernel, or once the creator has exited */
const process_t * process_get_creator(const process_t * const process);

/* moves the heap break by increment, returning the old break's virtual address */
return_t process_sbrk(
		process_t * const process,
		const int32_t increment,
		mem_t * const previous);

object_table_t * process_get_object_table(const process_t * const process);

bool_t process_add_thread(
		process_t * const process,
		thread_t * const thread,
		object_number_t * const objno);

const tgt_mem_t * process_get_mem_info(const process_t * const process);

void process_set_mem_info(
		process_t * const process,
		const tgt_mem_t * const seg);

thread_t * process_get_main_thread(const process_t * process);

uint32_t process_get_thread_count(const process_t * process);

const mem_section_t * process_get_first_section(const process_t * const process);

void process_thread_exit(process_t * const process, thread_t * const thread);

void process_exit(process_t * const process);

mem_t process_virt_to_real(
		const process_t * const process,
		const mem_t virt);

/* real address of [virt, virt + size) if the process may access it (write: read-write), else 0 */
mem_t process_user_range(
		const process_t * const process,
		const mem_t virt,
		const mem_t size,
		const bool_t write);

/* real address of a string the process may read, else 0; callers read at most max_length chars */
mem_t process_user_string(
		const process_t * const process,
		const mem_t virt,
		const uint32_t max_length);

/* returns 0 if the real address isn't within any of the process's sections */
mem_t process_real_to_virt(
		const process_t * const process,
		const mem_t real);

return_t process_allocate_vmem(
		process_t * const process,
		const mem_t real_address,
		const mem_t size,
		const mmu_memory_t type,
		const mmu_privilege_t priv,
		const mmu_access_t access,
		mem_t * const virt_address,
		const char * const name);

void process_free_vmem(
		process_t * const process,
		const mem_t virt_address);

thread_t * thread_by_index(const process_t * const process, uint32_t index);

tgt_pg_tbl_t * process_get_page_table(const process_t * const process);

#endif /* PROCESS_H_ */
