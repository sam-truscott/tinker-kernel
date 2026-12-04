/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "objects/obj_process.h"
#include "objects/object.h"
#include "objects/object_private.h"
#include "objects/object_table.h"
#include "kernel_assert.h"
#include "console/print_out.h"
#include "process/thread.h"
#include "process/process_list.h"
#include "memory/memory_manager.h"
#include "utils/util_memset.h"
#include "tgt.h"

typedef struct object_process_t
{
	object_internal_t object;
	uint32_t pid;
	mem_pool_info_t * pool;
	process_t * process;
	proc_list_t * proc_list;
} object_process_internal_t;

object_process_t * obj_cast_process(void * o)
{
	object_process_t * result = NULL;
	if(o)
	{
		const object_process_t * const tmp = (const object_process_t*)o;
		if (tmp->object.type == PROCESS_OBJ)
		{
			result = (object_process_t*)tmp;
		}
	}
	return result;
}

return_t obj_create_process(
		proc_list_t * const proc_list,
		mem_pool_info_t * const pool,
		object_table_t * const table,
		const uint32_t process_id,
		process_t * const process,
		object_t ** object)
{
	object_process_t * no = NULL;
	return_t result = NO_ERROR;

	if (object)
	{
		if (table)
		{
			no = (object_process_t*)mem_alloc(pool, sizeof(object_process_t));
			debug_print(PROCESS, "Objects: Creating process, address is %x\n", no);
			if (no)
			{
				util_memset(no, 0, sizeof(object_process_t));
				object_number_t objno;
				result = obj_add_object(table, (object_t*)no, &objno);
				if (result == NO_ERROR)
				{
					debug_prints(PROCESS, "Objects: Process added to object table\n");
					obj_initialise_object(&no->object, objno, PROCESS_OBJ);
					no->pid = process_id;
					no->pool = pool;
					no->process = process;
					no->proc_list = proc_list;
					*object = (object_t*)no;
				}
				else
				{
					mem_free(pool, no);
				}
			}
			else
			{
				result = OUT_OF_MEMORY;
			}
		}
		else
		{
			result = PARAMETERS_OUT_OF_RANGE;
		}
	}
	else
	{
		result = PARAMETERS_NULL;
	}

	return result;
}

return_t obj_process_thread_exit(
		object_process_t * const o,
		object_thread_t * const thread)
{
	return_t ret;
	kernel_assert("obj_process_thread - check process object exists\n", o != NULL);
	kernel_assert("obj_process_thread - check thread object exists\n", thread != NULL);

	debug_print(PROCESS, "Objects: Process %d (%s) Thread %s is exiting\n", o->pid, process_get_image(o->process), thread_get_name(obj_get_thread(thread)));

	process_thread_exit(o->process, obj_get_thread(thread));
	obj_remove_object(
			process_get_object_table(o->process),
			obj_thread_get_oid(thread));

	ret = obj_exit_thread(thread);

	const uint32_t thread_count = process_get_thread_count(o->process);
	if (!thread_count)
	{
		obj_process_exit(o);
	}

	return ret;
}

return_t obj_process_exit_thread(thread_t * const thread)
{
	if (!thread)
	{
		return PARAMETERS_NULL;
	}
	process_t * const parent = thread_get_parent(thread);
	const object_table_t * const table = process_get_object_table(parent);
	object_thread_t * const thread_obj = obj_cast_thread(obj_get_object(table, thread_get_object_no(thread)));
	object_process_t * const proc_obj = obj_cast_process(obj_get_object(table, process_get_oid(parent)));
	if (!thread_obj || !proc_obj)
	{
		return INVALID_OBJECT;
	}
	return obj_process_thread_exit(proc_obj, thread_obj);
}

void obj_process_exit(object_process_t * const o)
{
	kernel_assert("obj_process_exit - check process object exists\n", o != NULL);
	obj_remove_object(
			process_get_object_table(o->process),
			o->object.object_number);
	debug_print(PROCESS, "Objects: Process %d exit\n", o->pid);
	process_t * const proc = o->process;
	proc_list_t * const proc_list = o->proc_list;
	obj_delete_process(o);
	proc_delete_proc(proc_list, proc);
	tgt_leave_page_table(proc, proc_get_kernel_process(proc_list));
	process_exit(proc);
}

void obj_delete_process(object_process_t * const o)
{
	mem_free(o->pool, o);
}

object_number_t obj_process_get_oid
	(const object_process_t * const o)
{
	object_number_t oid = INVALID_OBJECT_ID;
	if (o)
	{
		oid = o->object.object_number;
	}
	return oid;
}

uint32_t obj_process_pid(const object_process_t * const o)
{
	return o->pid;
}
