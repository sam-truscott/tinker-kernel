/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "process/process.h"
#include "process/process_private.h"

#include "config.h"
#include "tgt.h"
#include "kernel_assert.h"
#include "board_support.h"
#include "objects/object_table.h"
#include "objects/obj_thread.h"
#include "objects/obj_semaphore.h"
#include "objects/obj_process.h"
#include "objects/obj_pipe.h"
#include "objects/obj_shared_mem.h"
#include "objects/obj_timer.h"
#include "utils/util_strlen.h"
#include "console/print_out.h"
#include "utils/util_memset.h"
#include "utils/util_memcpy.h"
#include "memory/memory_manager.h"

static mem_t page_round_up(const mem_t address)
{
	return (address + (MMU_PAGE_SIZE - 1)) & ~(MMU_PAGE_SIZE - 1);
}

static bool_t process_vmem_wraps(
		const mem_t start,
		const mem_t size)
{
	const uint64_t first = start;
	return first > MAX_VIRTUAL_ADDRESS || (uint64_t)size > MAX_VIRTUAL_ADDRESS - first;
}

static mem_t process_user_size(const tinker_meminfo_t * const meminfo)
{
	return page_round_up(meminfo->heap_size) + page_round_up(meminfo->stack_size) + PROCESS_EXTRA_MEMORY;
}

/* a section left behind unmapped would still let the process pass its addresses to syscalls */
static return_t process_map_vmem(
		process_t * const process,
		const mem_section_t * const section,
		mem_t * const virt_address)
{
	const mem_t virt = mem_sec_get_virt_addr(section);
	const return_t result = tgt_map_memory(process, section);
	if (result != NO_ERROR)
	{
		process_free_vmem(process, virt);
		return result;
	}
	*virt_address = virt;
	return NO_ERROR;
}

static void process_free_memory(
		mem_pool_info_t * const pool,
		process_t * const process,
		void * const private_memory,
		void * const region)
{
	if (region)
	{
		mem_free(pool, region);
	}
	if (private_memory)
	{
		mem_free(pool, private_memory);
	}
	if (process)
	{
		mem_free(pool, process);
	}
}

mem_t process_memory_needed(const tinker_meminfo_t * const meminfo)
{
	return PRIVATE_POOL_SIZE + process_user_size(meminfo) + PROCESS_PIPE_MEMORY;
}

bool_t process_reserve_memory(process_t * const process, const mem_t size)
{
	mem_pool_info_t * const pool = mem_get_default_pool();
	const mem_t available = mem_get_alloc_size(pool) - mem_get_allocd_size(pool);
	if (size > process->budget
			|| available < KERNEL_RESERVED_MEMORY
			|| size > available - KERNEL_RESERVED_MEMORY)
	{
		return false;
	}
	process->budget -= size;
	return true;
}

void process_release_memory(process_t * const process, const mem_t size)
{
	process->budget += size;
}

bool_t process_reserve_named_object(process_t * const process)
{
	if (!process || (!process->kernel_process && process->named_objects >= MAX_NAMED_OBJECTS_PER_PROCESS))
	{
		return false;
	}
	process->named_objects++;
	return true;
}

void process_release_named_object(process_t * const process)
{
	if (process && process->named_objects > 0)
	{
		process->named_objects--;
	}
}

uint32_t process_get_named_objects(const process_t * const process)
{
	return process ? process->named_objects : 0;
}

bool_t process_reserve_alarm(process_t * const process)
{
	if (!process || (!process->kernel_process && process->alarms >= MAX_ALARMS_PER_PROCESS))
	{
		return false;
	}
	process->alarms++;
	return true;
}

void process_release_alarm(process_t * const process)
{
	if (process && process->alarms > 0)
	{
		process->alarms--;
	}
}

uint32_t process_get_alarms(const process_t * const process)
{
	return process ? process->alarms : 0;
}

void process_set_creator(
		process_t * const process,
		process_t * const parent,
		const mem_t charged,
		void * const image_memory)
{
	process->parent = parent;
	process->charged = charged;
	process->image_memory = image_memory;
	process->budget = parent ? 0 : USER_PROCESS_BUDGET;
}

void process_forget_parent(process_t * const process, const process_t * const parent)
{
	if (process->parent == parent)
	{
		process->parent = NULL;
	}
}

const process_t * process_get_creator(const process_t * const process)
{
	return process ? process->parent : NULL;
}

static bool_t process_add_mem_sec(
		process_t * const process,
		mem_section_t * const section)
{
	if (!section)
	{
		return false;
	}
	if (process)
	{
		if (is_debug_enabled(PROCESS))
		{
			debug_print(PROCESS, "Process: Adding new section V:%8p:%8p -> R:%8p:%8p (%p) [%s]\n",
					mem_sec_get_virt_addr(section),
					mem_sec_get_virt_addr(section) + mem_sec_get_size(section),
					mem_sec_get_real_addr(section),
					mem_sec_get_real_addr(section) + mem_sec_get_size(section),
					mem_sec_get_size(section),
					mem_sec_get_name(section));
		}
		if (!process->first_section)
		{
			debug_prints(MEMORY, "Process: Section is first section\n");
			process->first_section = section;
		}
		else
		{
			debug_prints(MEMORY, "Process: Inserting at correct place\n");
			mem_section_t * s = process->first_section;
			mem_section_t * p = NULL;
			bool_t assigned = false;
			while (s && !assigned)
			{
				if (mem_sec_get_virt_addr(section) < mem_sec_get_virt_addr(s))
				{
					if (is_debug_enabled(PROCESS))
					{
						debug_print(MEMORY, "Process: Inserting before %p -> %p\n", mem_sec_get_virt_addr(s), mem_sec_get_real_addr(s));
					}
					mem_sec_set_next(section, s);
					if (p != NULL)
					{
						if (is_debug_enabled(PROCESS))
						{
							debug_print(MEMORY, "Process: Inserting after %p -> %p\n", mem_sec_get_virt_addr(p), mem_sec_get_real_addr(p));
						}
						mem_sec_set_next(p, section);
					}
					if (s == process->first_section)
					{
						process->first_section = section;
					}
					assigned = true;
					break;
				}
				p = s;
				s = mem_sec_get_next(s);
			}
			if (!assigned)
			{
				if (is_debug_enabled(PROCESS))
				{
					debug_print(MEMORY, "Process: Inserting at end %p -> %p\n", mem_sec_get_virt_addr(section), mem_sec_get_real_addr(section));
				}
				mem_sec_set_next(p, section);
			}
		}
		if (is_debug_enabled(PROCESS_TRACE))
		{
			debug_prints(PROCESS_TRACE, "-------------------------------\n");
			mem_section_t * s = process->first_section;
			while (s)
			{
#if defined (KERNEL_DEBUGGING)
				if (is_debug_enabled(PROCESS))
				{
					const mem_t sz = mem_sec_get_size(s);
					const mem_t virt = mem_sec_get_virt_addr(s);
					const mem_t real = mem_sec_get_real_addr(s);
					debug_print(PROCESS_TRACE, "%p:%p->%p:%p\n", virt, virt + sz, real, real + sz);
				}
#endif
				s = mem_sec_get_next(s);
			}
			debug_prints(PROCESS_TRACE, "-------------------------------\n");
		}
	}
	return true;
}

return_t process_create(
		scheduler_t * const scheduler,
		alarm_manager_t * const alarm_manager,
		mem_pool_info_t * const mempool,
		const uint32_t pid,
		const char * const name,
		const bool_t is_kernel,
		tinker_meminfo_t * const meminfo,
		const mem_section_t * ksection,
		process_t ** process)
{
	const mem_t heap_size = page_round_up(meminfo->heap_size);
	const mem_t user_size = process_user_size(meminfo);
	process_t * const new_proc = (process_t*)mem_alloc(mempool, sizeof(process_t));
	void * const private_memory = mem_alloc_aligned(mempool, PRIVATE_POOL_SIZE, MMU_PAGE_SIZE);
	void * const region = mem_alloc_aligned(mempool, user_size + PROCESS_PIPE_MEMORY, MMU_PAGE_SIZE);
	if (!new_proc || !private_memory || !region)
	{
		process_free_memory(mempool, new_proc, private_memory, region);
		return OUT_OF_MEMORY;
	}
	util_memset(new_proc, 0, sizeof(process_t));
	/* the pool doesn't clear freed memory: the user part could hold another process's data or kernel pointers */
	util_memset(region, 0, user_size);
	new_proc->process_id = pid;
	new_proc->kernel_process = is_kernel;
	new_proc->parent_pool = mempool;
	new_proc->scheduler = scheduler;
	new_proc->alarm_manager = alarm_manager;
	new_proc->region = (mem_t)region;
	const uint32_t length = util_strlen(name, MAX_PROCESS_IMAGE_LEN);
	util_memcpy(new_proc->image, name, length);
	new_proc->image[length] = '\0';

	/*
	 * a private (kernel) pool for page tables, objects and page bookkeeping:
	 * everything below comes from it, so freeing the three allocations above undoes it all
	 */
	bool_t ok = mem_init_memory_pool((mem_t)private_memory, PRIVATE_POOL_SIZE, &new_proc->private_pool);
	if (ok)
	{
		new_proc->user_pages = mem_pages_create(new_proc->private_pool, new_proc->region, user_size);
		new_proc->kernel_pages = mem_pages_create(new_proc->private_pool, new_proc->region + user_size, PROCESS_PIPE_MEMORY);
		new_proc->heap_start = mem_pages_alloc(new_proc->user_pages, heap_size);
		new_proc->heap_break = new_proc->heap_start;
		new_proc->heap_end = new_proc->heap_start ? new_proc->heap_start + heap_size : 0;
		if (is_debug_enabled(PROCESS))
		{
			debug_print(PROCESS, "Private pool allocated space is %p before page table\n", mem_get_allocd_size(new_proc->private_pool));
		}
		new_proc->page_table = tgt_initialise_page_table(new_proc->private_pool);
		if (is_debug_enabled(PROCESS))
		{
			debug_print(PROCESS, "Private pool allocated space is %p after page table\n", mem_get_allocd_size(new_proc->private_pool));
		}
		new_proc->object_table = obj_table_create(new_proc->private_pool);
		new_proc->exit_iterator = new_proc->object_table ? obj_iterator(new_proc->object_table) : NULL;
		ok = new_proc->user_pages
				&& new_proc->kernel_pages
				&& (new_proc->heap_start || !heap_size)
				&& new_proc->page_table
				&& new_proc->exit_iterator;
	}

	const mem_t end_of_ram = bsp_get_usable_memory_end();
	const mem_t ram_start = bsp_get_kernel_image_start();
	/* identity map of RAM so the kernel can use real addresses under this page table */
	mem_section_t * const kernel_ram_sec = ok ? mem_sec_create(
			new_proc->private_pool,
			ram_start,
			ram_start,
			(end_of_ram + 1) - ram_start,
			MMU_RANDOM_ACCESS_MEMORY,
			MMU_KERNEL_ACCESS,
			MMU_READ_WRITE_EXECUTE,
			"RAM") : NULL;
	/* kernel access for the process - mapped but not as a section, freed with the private pool */
	ok = ok && kernel_ram_sec && (tgt_map_memory(new_proc, kernel_ram_sec) == NO_ERROR);
	/* kernel only and read only; a section too, so nothing else gets mapped over it */
	const mem_t vector_page = tgt_get_vector_page();
	if (ok && vector_page)
	{
		mem_section_t * const vector_sec = mem_sec_create(
				new_proc->private_pool,
				vector_page,
				TGT_VECTOR_PAGE_ADDRESS,
				MMU_PAGE_SIZE,
				MMU_RANDOM_ACCESS_MEMORY,
				MMU_KERNEL_ACCESS,
				MMU_READ_EXECUTE,
				"VECTORS");
		ok = process_add_mem_sec(new_proc, vector_sec)
				&& (tgt_map_memory(new_proc, vector_sec) == NO_ERROR);
	}
	while (ksection && ok)
	{
		mem_t real = mem_sec_get_real_addr(ksection);
		// FIXME doesn't take into account app space so will map
		// other apps
		if (real > end_of_ram)
		{
			ok = process_add_mem_sec(
					new_proc,
					mem_sec_create(
							new_proc->private_pool,
							real,
							mem_sec_get_virt_addr(ksection),
							mem_sec_get_size(ksection),
							mem_sec_get_mem_type(ksection),
							MMU_KERNEL_ACCESS,
							mem_sec_get_access(ksection),
							mem_sec_get_name(ksection)));
		}
		ksection = mem_sec_get_next(ksection);
	}

	/* create a section for the private memory pool */
	ok = ok && process_add_mem_sec(
			new_proc,
			mem_sec_create(
				new_proc->private_pool,
				mem_get_start_addr(new_proc->private_pool),
				VIRTUAL_ADDRESS_SPACE(is_kernel),
				mem_get_alloc_size(new_proc->private_pool),
				MMU_RANDOM_ACCESS_MEMORY,
				MMU_KERNEL_ACCESS,
				MMU_READ_WRITE,
				"POOL (PRIVATE)"));

	/* the user part of the region: heap, stacks and shared memory (pipe buffers aren't mapped) */
	ok = ok && process_add_mem_sec(
			new_proc,
			mem_sec_create(
				new_proc->private_pool,
				new_proc->region,
				VIRTUAL_ADDRESS_SPACE(is_kernel) + PRIVATE_POOL_SIZE,
				user_size,
				MMU_RANDOM_ACCESS_MEMORY,
				MMU_ALL_ACCESS,
				MMU_READ_WRITE,
				"POOL (PUBLIC)"));

	const tinker_mempart_t * part = meminfo->first_part;
	while (part && ok)
	{
		ok = process_add_mem_sec(
				new_proc,
				mem_sec_create(
					new_proc->private_pool,
					part->real,
					part->virt,
					part->size,
					(mmu_memory_t)(part->mem_type),
					(mmu_privilege_t)(part->priv),
					(mmu_access_t)(part->access),
					part->name));
		part = part->next;
	}

	extern char * __api;
	extern char * __api_end;
	char * api = (char*)&__api;
	char * eapi = (char*)&__api_end;

	/* create a memory for the SYSCALL code - allocated from the private pool */
	ok = ok && process_add_mem_sec(
			new_proc,
			mem_sec_create(
				new_proc->private_pool,
				(const mem_t)api,
				(const mem_t)api,
				(const uint32_t)(eapi - api),
				MMU_RANDOM_ACCESS_MEMORY,
				MMU_ALL_ACCESS,
				MMU_READ_EXECUTE,
				"SYSCALL API"));

	debug_print(PROCESS, "Process: Calling target initialisation for process: %s\n", name);
	const return_t ret = ok ? tgt_initialise_process(new_proc) : OUT_OF_MEMORY;
	if (ret != NO_ERROR)
	{
		process_free_memory(mempool, new_proc, private_memory, region);
		return ret;
	}
	if (process)
	{
		*process = new_proc;
	}
	return NO_ERROR;
}

uint32_t process_get_pid(const process_t * const process)
{
	uint32_t pid = 0;
	if (process)
	{
		pid = process->process_id;
	}
	return pid;
}

const char * process_get_image(const process_t * const process)
{
	const char * image = NULL;
	if (process)
	{
		image = process->image;
	}
	return image;
}

object_number_t process_get_oid(const process_t * const process)
{
	return process->object_number;
}

void process_set_oid(
		process_t * const process,
		const object_number_t oid)
{
	kernel_assert("process is null", process != NULL);
	process->object_number = oid;
}

bool_t process_is_kernel(const process_t * const process)
{
	bool_t is_kernel = false;
	if (process)
	{
		is_kernel = process->kernel_process;
	}
	return is_kernel;
}

priority_t process_get_max_priority(const process_t * const process)
{
	return process ? process->max_priority : 0;
}

void process_set_max_priority(
		process_t * const process,
		const priority_t priority)
{
	kernel_assert("process is null", process != NULL);
	process->max_priority = priority;
}

return_t process_check_priority(
		const process_t * const process,
		const priority_t priority)
{
	if (!process)
	{
		return PARAMETERS_NULL;
	}
	if (process->kernel_process || priority <= process->max_priority)
	{
		return NO_ERROR;
	}
	return PARAMETERS_OUT_OF_RANGE;
}

mem_pool_info_t * process_get_mem_pool(const process_t * const process)
{
	mem_pool_info_t * pool = NULL;
	if (process)
	{
		pool = process->private_pool;
	}
	return pool;
}

mem_pages_t * process_get_user_pages(const process_t * const process)
{
	return process == NULL ? NULL : process->user_pages;
}

mem_pages_t * process_get_kernel_pages(const process_t * const process)
{
	return process == NULL ? NULL : process->kernel_pages;
}

return_t process_sbrk(
		process_t * const process,
		const int32_t increment,
		mem_t * const previous)
{
	const mem_t current = process->heap_break;
	const mem_t change = (increment < 0) ? (0u - (mem_t)increment) : (mem_t)increment;
	if ((increment < 0 && change > current - process->heap_start)
			|| (increment > 0 && change > process->heap_end - current))
	{
		return OUT_OF_MEMORY;
	}
	*previous = process_real_to_virt(process, current);
	process->heap_break = (increment < 0) ? current - change : current + change;
	return NO_ERROR;
}

object_table_t * process_get_object_table(const process_t * const process)
{
	object_table_t * table = NULL;
	if (process)
	{
		table = process->object_table;
	}
	return table;
}

const tgt_mem_t * process_get_mem_info(const process_t * const process)
{
	const tgt_mem_t * mem_info = NULL;
	if (process)
	{
		mem_info = &process->mem_info;
	}
	return mem_info;
}

void process_set_mem_info(
		process_t * const process,
		const tgt_mem_t * const seg)
{
	kernel_assert("process is null", process != NULL);
	util_memcpy(
			&process->mem_info,
			seg,
			sizeof(tgt_mem_t));
}

static uint32_t count_threads(process_t * const process, uint32_t * const id)
{
	bool_t found = false;

	uint32_t threads = 0;
	if (process)
	{
		for (int i = 0 ; i < MAX_THREADS ; i++)
		{
			if (process->threads[i] != NULL)
			{
				threads++;
			}
			if (process->threads[i] == NULL && !found && id != NULL)
			{
				*id = i;
				found = true;
			}
		}
	}
	return threads;
}

bool_t process_add_thread(
		process_t * const process,
		thread_t * const thread,
		object_number_t * const objno)
{
	kernel_assert("process is null", process != NULL);
	bool_t ret = false;

	uint32_t thread_id = 0;
	const uint32_t thread_count = count_threads(process, &thread_id);

	if ( thread_count < MAX_THREADS )
	{
		// update the thread's id
		thread_set_tid(thread, thread_id);

		// create an object in the table
		ret = obj_create_thread(
				process->private_pool,
				process->scheduler,
				process->alarm_manager,
				process->object_table,
				thread_id,
				thread,
				objno) == NO_ERROR;

		if (ret)
		{
			thread_set_oid(thread, *objno);
			process->threads[thread_id] = thread;
			if (process->initial_thread == NULL)
			{
				process->initial_thread = thread;
			}
		}
	}
	return ret;
}

thread_t * process_get_main_thread(const process_t * process)
{
	thread_t * initial = NULL;
	if (process)
	{
		initial = process->initial_thread;
	}
	return initial;
}

uint32_t process_get_thread_count(const process_t * const process)
{
	kernel_assert("process is null", process != NULL);
	return count_threads((process_t *)process, NULL);
}

const mem_section_t * process_get_first_section(const process_t * const process)
{
	mem_section_t * mem_section = NULL;
	if (process)
	{
		mem_section = process->first_section;
	}
	return mem_section;
}

void process_thread_exit(process_t * const process, thread_t * const thread)
{
	kernel_assert("process_thread_exit - check process is not null", process != NULL);
	kernel_assert("process_thread_exit - check thread is not null", thread != NULL);
	uint32_t tid = thread_get_tid(thread);
	thread_t * const t = process->threads[tid];
	if (t)
	{
		process->threads[tid] = NULL;
	}
}

void process_exit(process_t * const process)
{
	kernel_assert("process_exit - check process is not null", process != NULL);
	/* threads and timers cancel their own, this catches any left so none fires for a freed process */
	alarm_unset_owner_alarms(process->alarm_manager, process);
	// thread list - process should only die when this is empty
	for (uint32_t i = 0 ; i < MAX_THREADS ; i++)
	{
		process->threads[i] = NULL;
	}
	// object table
	map_it_t * const it = process->exit_iterator;
	if (it)
	{
		map_it_reset(it);
		object_t * object = NULL;
		bool_t objects_exist = map_it_get(it, (void**)&object);
		while (objects_exist)
		{
			// delete it
			object_thread_t * const thread = obj_cast_thread(object);
			if (thread)
			{
				if (!(thread_get_flags(obj_get_thread(thread)) & THREAD_FLAG_TIMER))
				{
					const object_number_t oid = obj_thread_get_oid(thread);
					obj_exit_thread(thread);
					obj_remove_object(process->object_table, oid);
				}
				else if (!obj_cast_timer((object_t*)thread_get_waiting_on(obj_get_thread(thread))))
				{
					/* a timer deletes the thread it is still waiting to start, but not one that has fired */
					const object_number_t oid = obj_thread_get_oid(thread);
					obj_exit_thread(thread);
					obj_remove_object(process->object_table, oid);
				}
			}
			else
			{
				object_sema_t * const sema = obj_cast_semaphore(object);
				if (sema)
				{
					const object_number_t oid = obj_semaphore_get_oid(sema);
					object_delete_semaphore(sema);
					obj_remove_object(
							process->object_table,
							oid);
				}
				else
				{
					object_process_t * const process_obj = obj_cast_process(object);
					if (process_obj)
					{
						const object_number_t oid = obj_process_get_oid(process_obj);
						obj_delete_process(process_obj);
						obj_remove_object(
								process->object_table,
								oid);
					}
					else
					{
						object_pipe_t * const pipe_obj = obj_cast_pipe(object);
						if (pipe_obj)
						{
							const object_number_t oid = obj_pipe_get_oid(pipe_obj);
							obj_delete_pipe(pipe_obj);
							obj_remove_object(
									process->object_table,
									oid);
						}
						else
						{
							object_shm_t * const shm_obj = obj_cast_shm(object);
							if (shm_obj)
							{
								const object_number_t oid = obj_shm_get_oid(shm_obj);
								obj_delete_shm(shm_obj);
								obj_remove_object(
										process->object_table,
										oid);
							}
							else
							{
								object_timer_t * const timer_obj = obj_cast_timer(object);
								if (timer_obj)
								{
									const object_number_t oid = obj_timer_get_oid(timer_obj);
									obj_delete_timer(timer_obj);
									obj_remove_object(
											process->object_table,
											oid);
								}
							}
						}
					}
				}
			}
			objects_exist = map_it_next(it, (void**)&object);
		}
		map_it_reset(it);
		kernel_assert("object table isn't empty", map_it_get(it, (void**)&object) == false);
		map_it_delete(it);
	}
	obj_table_delete(process->object_table);

	// memory sections - contained iin the private_pool
	const mem_section_t * section = process->first_section;
	while (section)
	{
	    const mem_section_t * const tmp = section;
		tgt_unmap_memory(process, section);
		section = mem_sec_get_next(section);
		mem_sec_delete(tmp);
	}

	mem_free(process->private_pool, process->page_table);
	mem_free(process->parent_pool, process->private_pool);
	mem_free(process->parent_pool, (void*)process->region);
	mem_free(process->parent_pool, process->image_memory);
	if (process->parent)
	{
		process_release_memory(process->parent, process->charged);
	}
	mem_free(process->parent_pool, process);
}

mem_t process_virt_to_real(
		const process_t * const process,
		const mem_t virt)
{
	mem_t real = virt;
	if (process)
	{
		bool_t found = false;
		mem_section_t * current = process->first_section;
		debug_print(PROCESS, "Process: First section at %p\n", current);
		while (current && !found)
		{
			const mem_t vstart = mem_sec_get_virt_addr(current);
			const mem_t vsize = mem_sec_get_size(current);
			const mem_t vend = vstart + vsize;
			debug_print(PROCESS, "Process: Checking for %p between %p and %p\n", virt, vstart, vend);
			if (virt >= vstart && virt < vend)
			{
				const mem_t offset = virt - vstart;
				const mem_t vreal = mem_sec_get_real_addr(current);
				real = vreal + offset;
				debug_print(PROCESS, "Process: Found %p in v=%p -> r=%p with offset %p (%p)\n", virt, vstart, vreal, offset, real);
				found = true;
			}
			current = mem_sec_get_next(current);
		}
	}
	return real;
}

/* bytes from virt to the end of the section containing it, if the process may access them */
static mem_t process_user_bytes(
		const process_t * const process,
		const mem_t virt,
		const bool_t write,
		mem_t * const real)
{
	/* the kernel process has RAM identity mapped, everything else goes through its sections */
	const mem_t ram_end = bsp_get_usable_memory_end();
	if (process->kernel_process
			&& virt >= bsp_get_kernel_image_start()
			&& virt <= ram_end)
	{
		*real = virt;
		return (ram_end - virt) + 1;
	}
	const mem_section_t * section = process->first_section;
	while (section)
	{
		const mem_t start = mem_sec_get_virt_addr(section);
		if (virt >= start && (virt - start) < mem_sec_get_size(section))
		{
			const mmu_privilege_t priv = mem_sec_get_priv(section);
			const mmu_access_t access = mem_sec_get_access(section);
			if ((priv != MMU_USER_ACCESS && priv != MMU_ALL_ACCESS)
					|| access == MMU_NO_ACCESS
					|| (write && access != MMU_READ_WRITE && access != MMU_READ_WRITE_EXECUTE))
			{
				return 0;
			}
			*real = mem_sec_get_real_addr(section) + (virt - start);
			return mem_sec_get_size(section) - (virt - start);
		}
		section = mem_sec_get_next(section);
	}
	return 0;
}

mem_t process_user_range(
		const process_t * const process,
		const mem_t virt,
		const mem_t size,
		const bool_t write)
{
	mem_t real = 0;
	const mem_t available = process ? process_user_bytes(process, virt, write, &real) : 0;
	return (available && size <= available) ? real : 0;
}

mem_t process_user_string(
		const process_t * const process,
		const mem_t virt,
		const uint32_t max_length)
{
	mem_t real = 0;
	const mem_t available = process ? process_user_bytes(process, virt, false, &real) : 0;
	/* callers never read more than max_length, otherwise the string must end in the section */
	if (available == 0
			|| (max_length > available && util_strlen((const char*)real, (uint32_t)available) == available))
	{
		real = 0;
	}
	return real;
}

mem_t process_real_to_virt(
		const process_t * const process,
		const mem_t real)
{
	mem_t virt = 0;
	if (process)
	{
		const mem_section_t * current = process->first_section;
		while (current)
		{
			const mem_t rstart = mem_sec_get_real_addr(current);
			if (real >= rstart && (real - rstart) < mem_sec_get_size(current))
			{
				virt = mem_sec_get_virt_addr(current) + (real - rstart);
				break;
			}
			current = mem_sec_get_next(current);
		}
	}
	return virt;
}

return_t process_allocate_vmem(
		process_t * const process,
		const mem_t real_address,
		const mem_t size,
		const mmu_memory_t type,
		const mmu_privilege_t priv,
		const mmu_access_t access,
		mem_t * const virt_address,
		const char * const name)
{
	return_t result = NO_ERROR;
	// find a hole in the memory sections that's large enough
	// and then allocate a memory section there
	// note: this is just a virtual allocation to avoid
	// collisions in the memory address space of this process
	*virt_address = 0;
	if (process)
	{
		mem_t vmem_start = VIRTUAL_ADDRESS_SPACE(process->kernel_process);
		mem_section_t * current = process->first_section;
		mem_section_t * prev = NULL;
		while (current)
		{
			const mem_t svt = mem_sec_get_virt_addr(current);
			if (svt > VIRTUAL_ADDRESS_SPACE(process->kernel_process) && svt > vmem_start && (svt - vmem_start) > size)
			{
				// there's room
				mem_section_t * const new_section =
						mem_sec_create(process->private_pool, real_address, vmem_start, size, type, priv, access, name);
				if (new_section)
				{
					// insert into list
					if (prev)
					{
						mem_sec_set_next(prev, new_section);
					}
					if (!prev)
					{
						process->first_section = new_section;
					}
					mem_sec_set_next(new_section, current);
					result = process_map_vmem(process, new_section, virt_address);
				}
				else
				{
					result = OUT_OF_MEMORY;
				}
				break;
			}
			else
			{
				vmem_start = page_round_up(mem_sec_get_virt_addr(current) + mem_sec_get_size(current));
			}
			prev = current;
			current = mem_sec_get_next(current);
		}
		if (!current && prev && !(*virt_address))
		{
			if (process_vmem_wraps(vmem_start, size))
			{
				result = OUT_OF_MEMORY;
			}
			else
			{
				mem_section_t * const new_section =
						mem_sec_create(process->private_pool, real_address, vmem_start, size, type, priv, access, name);
				if (new_section)
				{
					mem_sec_set_next(prev, new_section);
					result = process_map_vmem(process, new_section, virt_address);
				}
				else
				{
					result = OUT_OF_MEMORY;
				}
			}
		}
	}
	else
	{
		result = PARAMETERS_NULL;
	}
	return result;
}

void process_free_vmem(
		process_t * const process,
		const mem_t virt_address)
{
	if (process)
	{
		mem_section_t * current = process->first_section;
		mem_section_t * prev = NULL;
		while (current)
		{
			if (mem_sec_get_virt_addr(current) == virt_address)
			{
				if (prev)
				{
					mem_sec_set_next(prev, mem_sec_get_next(current));
				}
				else
				{
					process->first_section = mem_sec_get_next(current);
				}
				tgt_unmap_memory(process, current);
				mem_sec_delete(current);
				break;
			}
			prev = current;
			current = mem_sec_get_next(current);
		}
	}
}

thread_t * thread_by_index(const process_t * const process, uint32_t index)
{
	thread_t * it = NULL;
	if (process && index < MAX_THREADS)
	{
		it = process->threads[index];
	}
	return it;
}

tgt_pg_tbl_t * process_get_page_table(const process_t * const process)
{
	tgt_pg_tbl_t * table = NULL;
	if (process)
	{
		table = process->page_table;
	}
	return table;
}
