/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "process/process_list.h"
#include "process/process_list_private.h"

#include "config.h"
#include "tgt.h"
#include "utils/util_strlen.h"
#include "objects/object_table.h"
#include "objects/obj_process.h"
#include "objects/obj_thread.h"
#include "memory/memory_manager.h"
#include "console/print_out.h"
#include "utils/util_memset.h"

#define INVALID_PROC_ID 0

proc_list_t * proc_create(
		mem_pool_info_t * const pool,
		scheduler_t * const scheduler,
		alarm_manager_t * const alarm_manager)
{
	proc_list_t * const list = mem_alloc(pool, sizeof(proc_list_t));
	if (list)
	{
		util_memset(list, 0, sizeof(proc_list_t));
		list->process_list = list_create(pool);
		list->scheduler = scheduler;
		list->alarm_manager = alarm_manager;
		list->last_pid = 1;
		list->kernel_process = NULL;
	}
	return list;
}

void proc_set_kernel_process(
		proc_list_t * const list,
		process_t * const kernel_process)
{
	if (list)
	{
		list->kernel_process = kernel_process;
	}
}

process_t * proc_get_kernel_process(proc_list_t * const list)
{
	return list == NULL ? NULL : list->kernel_process;
}

static bool_t is_proc_id_in_use(const proc_list_t * const list, const uint32_t pid)
{
	bool_t in_use = false;
	const uint32_t count = list_size(list->process_list);
	for (uint32_t index = 0 ; index < count && !in_use ; index++)
	{
		process_t * proc = NULL;
		if (list_get(list->process_list, index, &proc)
				&& process_get_pid(proc) == pid)
		{
			in_use = true;
		}
	}
	return in_use;
}

static inline uint32_t get_proc_id(proc_list_t * const list)
{
	/*
	 * get the new process id - TODO need to randomise
	 *
	 * Search upwards from the last id handed out, then wrap around
	 * to the lowest valid id, skipping ids held by live processes.
	 */
	uint32_t proc_id = INVALID_PROC_ID;
	const uint32_t first_pid = INVALID_PROC_ID + 1;
	const uint32_t range = MAX_PROCESSES - first_pid;
	for (uint32_t n = 0 ; n < range ; n++)
	{
		const uint32_t candidate =
				first_pid + (((list->last_pid - first_pid) + n) % range);
		if (!is_proc_id_in_use(list, candidate))
		{
			proc_id = candidate;
			list->last_pid = candidate;
			break;
		}
	}
	return proc_id;
}

static inline return_t create_process(
		proc_list_t * const list,
		mem_pool_info_t * const parent_pool,
		const uint32_t proc_id,
		const char * const image,
		const bool_t is_kernel,
		tinker_meminfo_t * const meminfo,
		const mem_section_t * const ksection,
		process_t ** proc)
{
	debug_print(PROCESS, "Process: Building process: %s\n", image);
	return process_create(
			list->scheduler,
			list->alarm_manager,
			parent_pool,
			proc_id,
			image,
			is_kernel,
			meminfo,
			ksection,
			proc);
}

static inline return_t create_process_object(
		const char * const image,
		proc_list_t * const list,
		process_t * const proc,
		object_t * process_obj)
{
	(void)image;
	debug_print(PROCESS, "Process: Building process object: %s\n", image);
	return_t ret = obj_create_process(
			list,
			process_get_mem_pool(proc),
			process_get_object_table(proc),
			process_get_pid(proc),
			proc,
			&process_obj);
	process_set_oid(proc, obj_get_number(process_obj));
	return ret;
}

static inline return_t create_thread_object(
		const char * const image,
		process_t * const proc,
		const char * const initial_task_name,
		thread_entry_point * const entry_point,
		const uint8_t priority,
		const uint32_t stack_size,
		const uint32_t flags,
		object_t ** thread_obj)
{
	(void)image;
	debug_print(PROCESS, "Process: Building process entry thread: %s (stack %8x)\n", image, stack_size);
	return proc_create_thread(
			proc,
			initial_task_name,
			entry_point,
			priority,
			stack_size,
			flags,
			thread_obj,
			NULL);
}

static inline bool_t add_process_to_list(
		const char * const image,
		proc_list_t * const list,
		process_t * const proc)
{
	(void)image;
	debug_print(PROCESS, "Process: Adding process to process list: %s\n", image);
	bool_t ok = (list_add(list->process_list, proc));
	debug_print(PROCESS, "Process: Add process to process list: %s = %d\n", image, ok);
	return ok;
}

return_t proc_create_process(
		proc_list_t * const list,
		const char * image,
		const char * initial_task_name,
		thread_entry_point * entry_point,
		const uint8_t priority,
		tinker_meminfo_t * const meminfo,
		const uint32_t flags,
		void * const image_memory,
		const mem_t image_size,
		process_t ** process)
{
	return_t ret = NO_ERROR;
	process_t * proc = NULL;
	debug_print(PROCESS, "Process: Create process with image %s, entry %x, priority %d, meminfo %x, flags %x\n",
			image, entry_point, priority, meminfo, flags);
	debug_print(PROCESS, "Process: Create process with heap %x stack %x\n", meminfo->heap_size, meminfo->stack_size);

	if (process)
	{
		*process = NULL;
	}

	const uint32_t proc_id = get_proc_id(list);
	if (proc_id == INVALID_PROC_ID)
	{
		ret = OUT_OF_PROCESS_IDS;
	}
	const thread_t * const curr_thread = sch_get_current_thread(list->scheduler);
	process_t * const creator = curr_thread ? thread_get_parent(curr_thread) : NULL;
	/* processes started by the kernel are trusted, others pay from their creator's budget */
	process_t * const parent = (creator && !process_is_kernel(creator)) ? creator : NULL;
	if (ret == NO_ERROR && parent)
	{
		ret = process_check_priority(parent, priority);
	}
	const mem_t cost = process_memory_needed(meminfo) + image_size;
	bool_t reserved = false;
	if (ret == NO_ERROR && parent)
	{
		reserved = process_reserve_memory(parent, cost);
		ret = reserved ? NO_ERROR : OUT_OF_MEMORY;
	}
	object_t * thread_obj = NULL;
	if (ret == NO_ERROR)
	{
		ret = create_process(
				list,
				mem_get_default_pool(),
				proc_id,
				image,
				(curr_thread == NULL),
				meminfo,
				process_get_first_section(list->kernel_process),
				&proc);
		if (ret == NO_ERROR)
		{
			/* the process can't give its threads or children more than it was started with */
			process_set_max_priority(proc, priority);
			object_t * process_obj = NULL;
			ret = create_process_object(image, list, proc, process_obj);

			if (ret == NO_ERROR)
			{
				ret = create_thread_object(
						image,
						proc,
						initial_task_name,
						entry_point,
						priority,
						meminfo->stack_size,
						flags,
						&thread_obj);
				if (ret == NO_ERROR)
				{
					if (add_process_to_list(image, list, proc))
					{
						if (process)
						{
							(*process) = proc;
						}
					}
					else
					{
						ret = OUT_OF_MEMORY;
					}
				}
				else
				{
					ret = OBJECT_ADD_FAILED;
				}
			}
		}
	}

	if (ret == NO_ERROR)
	{
		process_set_creator(proc, parent, cost, image_memory);
	}
	else
	{
		// will delete any objects remaining in the table and free the process's memory
		if (proc)
		{
			process_exit(proc);
		}
		if (parent && reserved)
		{
			process_release_memory(parent, cost);
		}
	}

	return ret;
}

return_t proc_create_thread(
		process_t * process,
		const char * const name,
		thread_entry_point * entry_point,
		const uint8_t priority,
		const uint32_t stack,
		const uint32_t flags,
		object_t ** thread_object,
		thread_t ** new_thread)
{
	const return_t allowed = process_check_priority(process, priority);
	if (allowed != NO_ERROR)
	{
		return allowed;
	}
	/* allocate memory for thread from processes pool */
	debug_print(PROCESS, "Process: Creating thread %s stack %8x\n", name, stack);
	thread_t * const thread = thread_create(
			process_get_mem_pool(process),
			process_get_user_pages(process),
			(const fwd_process_t*)process,
			priority,
			entry_point,
			flags,
			stack,
			name);
	if (!thread)
	{
		error_print("Failed to allocate memory of thread %s\n", name);
		return OUT_OF_MEMORY;
	}

	debug_print(PROCESS, "Process: Created thread %s on process %s, entry %x OK\n", name, process_get_image(process), entry_point);
	object_number_t objno = INVALID_OBJECT_ID;
	if (!process_add_thread(process, thread, &objno))
	{
		thread_exit(thread);
		return OUT_OF_MEMORY;
	}
	debug_print(PROCESS, "Process: Added thread %s to process %s OK\n", name, process_get_image(process));

	if (new_thread)
	{
		*new_thread = thread;
	}
	if (thread_object)
	{
		*thread_object = obj_get_object(
				process_get_object_table(process),
				objno);
	}
	return NO_ERROR;
}

void proc_delete_proc(
		proc_list_t * const list,
		process_t * const process)
{
	if (list)
	{
		list_remove_item(list->process_list, process);
		/* no iterator: it would need an allocation, and every child must lose its parent pointer */
		const uint32_t count = list_size(list->process_list);
		for (uint32_t index = 0 ; index < count ; index++)
		{
			process_t * other = NULL;
			if (list_get(list->process_list, index, &other) && other)
			{
				process_forget_parent(other, process);
			}
		}
	}
}

list_it_t * proc_list_procs(proc_list_t * const list)
{
	list_it_t * ret = NULL;
	if (list)
	{
		ret = list_it_create(list->process_list);
	}
	return ret;
}
