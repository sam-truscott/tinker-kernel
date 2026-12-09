/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "objects/registry.h"

#include "utils/util_strlen.h"
#include "utils/util_memcpy.h"
#include "utils/util_memset.h"
#include "utils/collections/hashed_map.h"
#include "utils/collections/unbounded_queue.h"
#include "utils/hash/basic_hashes.h"
#include "console/print_out.h"
#include "kernel_assert.h"

typedef struct registry_entry
{
	process_t * process;
	object_number_t objno;
	tinker_object_access_t access;
} registry_entry_t;

typedef struct registry_t
{
	mem_pool_info_t * pool;
	map_t * registry;
	map_t * registry_waiting_map;
} registry_t;

static bool_t registry_is_ancestor(
		const process_t * const ancestor,
		const process_t * const descendant);

static bool_t registry_may_open(
		const registry_entry_t * const entry,
		const process_t * const requester);

static void registry_wake_waiters(
		registry_t * const reg,
		const char * const key);

/* a wait queue with nobody left in it must not stay behind */
static void registry_discard_empty_queue(
		registry_t * const reg,
		const char * const key,
		queue_t * const queue)
{
	if (queue_size(queue) == 0)
	{
		const bool_t removed = map_remove(reg->registry_waiting_map, key);
		kernel_assert("Registry: an empty wait queue should have been in the map", removed);
		queue_delete(queue);
	}
}

bool_t registry_access_is_valid(const tinker_object_access_t access)
{
	return access == OBJECT_ACCESS_PRIVATE
			|| access == OBJECT_ACCESS_FAMILY
			|| access == OBJECT_ACCESS_PUBLIC;
}

registry_t * registry_create(mem_pool_info_t * const pool)
{
	registry_t * reg = mem_alloc(pool, sizeof(registry_t));
	if (reg)
	{
		debug_prints(REGISTRY, "Registry: Initialising...\n");
		reg->registry = map_create(
				hash_basic_string,
				pool,
				sizeof(registry_key_t));
		reg->registry_waiting_map = map_create(
				hash_basic_string,
				pool,
				sizeof(registry_key_t));
		reg->pool = pool;
		if (!reg->registry || !reg->registry_waiting_map)
		{
			map_delete(reg->registry);
			map_delete(reg->registry_waiting_map);
			mem_free(pool, reg);
			reg = NULL;
		}
	}
	return reg;
}

return_t regsitery_add(
		registry_t * const reg,
		const char * const name,
		process_t * const process,
		const object_number_t number,
		const tinker_object_access_t access)
{
	return_t ret = NO_ERROR;
	debug_print(REGISTRY, "Registry: Adding entry %s with object %d from process %x\n", name, number, process);
	if (!process)
	{
		return PARAMETERS_NULL;
	}
	if (!registry_access_is_valid(access))
	{
		return PARAMETERS_INVALID;
	}
	if (reg)
	{
		registry_key_t key;
		util_memset(key, 0, sizeof(key));
		util_memcpy(key, name, util_strlen(name, MAX_SHARED_OBJECT_NAME_LENGTH));

		if (!map_contains_key(reg->registry, key))
		{
			/* entries come from the kernel's pool, so each process may only own so many */
			if (!process_reserve_named_object(process))
			{
				return OUT_OF_MEMORY;
			}
			registry_entry_t * const entry = mem_alloc(reg->pool, sizeof(registry_entry_t));
			if (!entry)
			{
				process_release_named_object(process);
				return OUT_OF_MEMORY;
			}
			util_memset(entry, 0, sizeof(registry_entry_t));
			entry->process = process;
			entry->objno = number;
			entry->access = access;

			const bool_t added = map_put(reg->registry, key, entry);
			if (!added)
			{
				mem_free(reg->pool, entry);
				process_release_named_object(process);
				ret = OBJECT_NOT_ADDED_TO_REGISTRY;
			}
			else
			{
				registry_wake_waiters(reg, key);
			}
		}
		else
		{
			ret = OBJECT_NAME_EXISTS_IN_REGISTRY;
		}
	}
	else
	{
		ret = PARAMETERS_NULL;
	}
	return ret;
}

return_t registry_get(
		registry_t * const reg,
		const char * const name,
		const process_t * const requester,
		process_t ** process,
		object_number_t * objno)
{
	debug_print(REGISTRY, "Registry: Getting entry %s\n", name);
	return_t ret = NO_ERROR;
	if (reg && requester)
	{
		registry_key_t key;
		util_memset(key, 0, sizeof(key));
		util_memcpy(key, name, util_strlen(name, MAX_SHARED_OBJECT_NAME_LENGTH));

		if (map_contains_key(reg->registry, key))
		{
			registry_entry_t  * entry;
			const bool_t retrieved = map_get(reg->registry, key, (void*)&entry);
			if (!retrieved)
			{
				ret = OBJECT_NOT_RETRIEVED_FROM_REGISTRY;
			}
			else if (registry_may_open(entry, requester))
			{
				*process = (process_t*)entry->process;
				*objno = entry->objno;
			}
			else
			{
				debug_print(REGISTRY, "Registry: Process %x denied access to %s\n", requester, name);
				ret = PERMISSION_DENIED;
			}
		}
		else
		{
			ret = OBJECT_NOT_IN_REGISTRY;
		}
		debug_print(REGISTRY, "Registry: Get entry %s, ret %d\n", name, ret);
	}
	else
	{
		ret = PARAMETERS_NULL;
	}
	return ret;
}

return_t registry_wait_for(
		registry_t * const reg,
		object_thread_t * const thread,
		const char * const name)
{
	if (!reg || !thread || !name)
	{
		return PARAMETERS_NULL;
	}
	debug_print(REGISTRY, "Registry: Thread %s is waiting for %s\n", thread_get_name(obj_get_thread(thread)), name);
	/* a thread is only ever queued on one name */
	registry_thread_exit(thread);
	registry_key_t key;
	util_memset(key, 0, sizeof(key));
	util_memcpy(key, name, util_strlen(name, MAX_SHARED_OBJECT_NAME_LENGTH));

	queue_t * queue = NULL;
	if (!map_get(reg->registry_waiting_map, key, (void*)(&queue)) || !queue)
	{
		queue = queue_create(reg->pool);
		if (queue && !map_put(reg->registry_waiting_map, key, queue))
		{
			queue_delete(queue);
			queue = NULL;
		}
	}
	/* only wait once someone will wake the thread */
	if (!queue)
	{
		return OUT_OF_MEMORY;
	}
	if (!queue_push(queue, thread))
	{
		registry_discard_empty_queue(reg, key, queue);
		return OUT_OF_MEMORY;
	}
	/* a registry waiter is marked as waiting on itself so it never looks like it waits on nothing */
	const return_t blocked = obj_set_thread_waiting(thread, (const object_t*)thread);
	if (blocked != NO_ERROR)
	{
		queue_remove(queue, thread);
		registry_discard_empty_queue(reg, key, queue);
		return blocked;
	}
	obj_thread_set_registry_wait(thread, reg, &key);
	return NO_ERROR;
}

void registry_thread_exit(object_thread_t * const thread)
{
	registry_t * const reg = obj_thread_get_registry_wait(thread);
	if (!reg)
	{
		return;
	}
	const registry_key_t * const recorded = obj_thread_get_registry_wait_key(thread);
	if (!recorded)
	{
		obj_thread_clear_registry_wait(thread);
		return;
	}
	registry_key_t key;
	util_memcpy(key, *recorded, sizeof(key));
	queue_t * queue = NULL;
	if (map_get(reg->registry_waiting_map, key, (void*)(&queue)) && queue)
	{
		queue_remove(queue, thread);
		registry_discard_empty_queue(reg, key, queue);
	}
	obj_thread_clear_registry_wait(thread);
}

return_t registry_remove(
		registry_t * const reg,
		const char * const name,
		const process_t * const process,
		const object_number_t number)
{
	debug_print(REGISTRY, "Registry: Removing entry %s\n", name);
	return_t ret = NO_ERROR;

	if (reg)
	{
		registry_key_t key;
		util_memset(key, 0, sizeof(key));
		util_memcpy(key, name, util_strlen(name, MAX_SHARED_OBJECT_NAME_LENGTH));

		registry_entry_t * entry = NULL;
		/* only the object that registered the name may remove it */
		if (map_get(reg->registry, key, (void*)&entry)
				&& entry
				&& entry->process == process
				&& entry->objno == number)
		{
			if (map_remove(reg->registry, key))
			{
				process_release_named_object(entry->process);
				mem_free(reg->pool, entry);
			}
			else
			{
				ret = OBJECT_NOT_REMOVED_FROM_REGISTRY;
			}
		}
		else
		{
			ret = OBJECT_NOT_IN_REGISTRY;
		}
	}
	else
	{
		ret = PARAMETERS_NULL;
	}
	return ret;
}

/* bounded by the process count so a corrupt creator chain can't hang the kernel */
static bool_t registry_is_ancestor(
		const process_t * const ancestor,
		const process_t * const descendant)
{
	const process_t * creator = process_get_creator(descendant);
	for (uint32_t depth = 0 ; creator && depth < MAX_PROCESSES ; depth++)
	{
		if (creator == ancestor)
		{
			return true;
		}
		creator = process_get_creator(creator);
	}
	return false;
}

static bool_t registry_may_open(
		const registry_entry_t * const entry,
		const process_t * const requester)
{
	if (process_is_kernel(requester))
	{
		return true;
	}
	switch (entry->access)
	{
	case OBJECT_ACCESS_PUBLIC:
		return true;
	case OBJECT_ACCESS_PRIVATE:
		return entry->process == requester;
	case OBJECT_ACCESS_FAMILY:
		return entry->process == requester || registry_is_ancestor(entry->process, requester);
	case OBJECT_ACCESS_UNKNOWN:
	default:
		return false;
	}
}

static void registry_wake_waiters(
		registry_t * const reg,
		const char * const key)
{
	queue_t * queue = NULL;
	if (!map_get(reg->registry_waiting_map, key, (void*)(&queue)) || !queue)
	{
		return;
	}
	/* detach the queue first so nothing woken can queue itself on it */
	const bool_t removed = map_remove(reg->registry_waiting_map, key);
	kernel_assert("Registry: the wait queue should have been in the map", removed);
	const uint32_t waiters = queue_size(queue);
	for (uint32_t waiter = 0 ; waiter < waiters ; waiter++)
	{
		object_thread_t * thread = NULL;
		if (queue_front(queue, &thread) && thread)
		{
			obj_thread_clear_registry_wait(thread);
			obj_set_thread_ready(thread);
		}
		queue_pop(queue);
	}
	queue_delete(queue);
}
