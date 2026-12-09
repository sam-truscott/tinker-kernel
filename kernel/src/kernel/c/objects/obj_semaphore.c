/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "objects/obj_semaphore.h"

#include "config.h"
#include "kernel_assert.h"
#include "objects/object.h"
#include "objects/object_private.h"
#include "objects/obj_thread.h"
#include "objects/thread_wait_queue.h"
#include "objects/object_table.h"
#include "scheduler/scheduler.h"
#include "utils/util_strlen.h"
#include "utils/util_memset.h"
#include "utils/util_memcpy.h"
#include "utils/collections/unbounded_list.h"

typedef enum
{
	unknown_sema_type = 0,
	sema_type_owner,
	sema_type_link
} sema_type_t;

typedef struct object_sema_t
{
	object_internal_t object;
	mem_pool_info_t * pool;
	sema_type_t sema_type;
	registry_t * reg;
	const process_t * process;
	/* an owner's links, so they go when it does; NULL for a link */
	list_t * links;
	union
	{
		struct
		{
			uint32_t sem_count;
			uint32_t sem_alloc;
			thread_wait_queue_t listeners;
			/* MAX_SEMAPHORE_COUNT entries, one per count held and in the order taken, allocated with the owner */
			object_thread_t ** holders;
			uint32_t holder_count;
			priority_t highest_priority;
			char name[MAX_SHARED_OBJECT_NAME_LENGTH];
		} owner;
		struct
		{
			object_sema_t * link;
		} link;
	} data;
} object_sema_internal_t;

static return_t sema_find_owner(
		registry_t * const reg,
		const process_t * const requester,
		const char * const name,
		object_sema_t ** const owner);

static void sema_delete_owner(object_sema_t * const owner);

static void sema_inherit_priority(
		object_sema_t * const sema,
		const priority_t priority);

static void sema_hand_over(object_sema_t * const sema);

static void sema_holders_remove_at(
		object_sema_t * const sema,
		const uint32_t position);

static bool_t sema_holders_remove(
		object_sema_t * const sema,
		const object_thread_t * const thread);

static void sema_take(
		object_sema_t * const sema,
		object_thread_t * const thread);

/* a link's owner is always live: deleting the owner deletes its links */
static object_sema_t * sema_owner_of(object_sema_t * const sema)
{
	object_sema_t * owner = NULL;
	if (sema && sema->sema_type == sema_type_owner)
	{
		owner = sema;
	}
	else if (sema && sema->sema_type == sema_type_link)
	{
		owner = sema->data.link.link;
	}
	return owner;
}

/* frees what an owner holds apart from its object table and registry entries */
static void sema_release(object_sema_t * const owner)
{
	list_delete(owner->links);
	if (owner->data.owner.holders)
	{
		mem_free(owner->pool, owner->data.owner.holders);
	}
	mem_free(owner->pool, owner);
}

/* wakes a thread blocked on the semaphore and sets the result its system call returns */
static void sema_wake(
		object_thread_t * const thread,
		const return_t result)
{
	thread_set_syscall_return(obj_get_thread(thread), result);
	obj_set_thread_ready(thread);
}

/* the caller has already removed the holder from both sides */
static void sema_give(object_sema_t * const sema)
{
	sema->data.owner.sem_count++;
	sema->data.owner.sem_alloc--;
	sema_hand_over(sema);
}

/* drops a priority the thread inherited while holding a semaphore */
static void sema_restore_priority(object_thread_t * const thread)
{
	if (obj_get_thread_priority_ex(thread) != obj_get_thread_original_priority_ex(thread))
	{
		obj_reset_thread_original_priority(thread);
	}
}

object_sema_t * obj_cast_semaphore(void * o)
{
	object_sema_t * result = NULL;
	if(o)
	{
		const object_sema_t * const tmp = (const object_sema_t*)o;
		if (tmp->object.type == SEMAPHORE_OBJ)
		{
			result = (object_sema_t*)tmp;
		}
	}
	return result;
}

object_number_t obj_semaphore_get_oid
	(const object_sema_t * const o)
{
	object_number_t oid = INVALID_OBJECT_ID;
	if (o)
	{
		oid = o->object.object_number;
	}
	return oid;
}

return_t obj_create_semaphore(
		registry_t * const reg,
		process_t * const process,
		object_number_t * objectno,
		const char * name,
		const uint32_t initial_count,
		const tinker_object_access_t access)
{
	if (!objectno || !process || !name)
	{
		return PARAMETERS_NULL;
	}
	if (!registry_access_is_valid(access))
	{
		return PARAMETERS_INVALID;
	}
	if (initial_count > MAX_SEMAPHORE_COUNT)
	{
		return PARAMETERS_OUT_OF_RANGE;
	}
	object_table_t * const table = process_get_object_table(process);
	if (!table)
	{
		return PARAMETERS_OUT_OF_RANGE;
	}
	mem_pool_info_t * const pool = process_get_mem_pool(process);
	object_sema_t * const no = (object_sema_t*)mem_alloc(pool, sizeof(object_sema_t));
	if (!no)
	{
		return OUT_OF_MEMORY;
	}
	util_memset(no, 0, sizeof(object_sema_t));
	no->sema_type = sema_type_owner;
	no->pool = pool;
	no->reg = reg;
	no->process = process;
	no->links = list_create(pool);
	no->data.owner.sem_count = initial_count;
	thread_wait_queue_initialise(&no->data.owner.listeners);
	no->data.owner.holders = mem_alloc(pool, MAX_SEMAPHORE_COUNT * sizeof(object_thread_t *));
	if (no->data.owner.holders)
	{
		util_memset(no->data.owner.holders, 0, MAX_SEMAPHORE_COUNT * sizeof(object_thread_t *));
	}
	util_memcpy(no->data.owner.name, name, util_strlen(name, MAX_SHARED_OBJECT_NAME_LENGTH));
	object_number_t objno = INVALID_OBJECT_ID;
	const return_t result = (no->links && no->data.owner.holders)
			? obj_add_object(table, (object_t*)no, &objno) : OUT_OF_MEMORY;
	if (result != NO_ERROR)
	{
		sema_release(no);
		return result;
	}
	obj_initialise_object(&no->object, objno, SEMAPHORE_OBJ);
	const return_t reg_result = regsitery_add(reg, name, process, objno, access);
	if (reg_result != NO_ERROR)
	{
		obj_remove_object(table, objno);
		sema_release(no);
		return reg_result;
	}
	*objectno = objno;
	return NO_ERROR;
}

return_t obj_open_semaphore(
		registry_t * const reg,
		process_t * const process,
		object_number_t * objectno,
		const char * name)
{
	if (!objectno || !process || !name)
	{
		return PARAMETERS_NULL;
	}
	object_table_t * const table = process_get_object_table(process);
	if (!table)
	{
		return PARAMETERS_OUT_OF_RANGE;
	}
	object_sema_t * owner = NULL;
	const return_t found = sema_find_owner(reg, process, name, &owner);
	if (found != NO_ERROR)
	{
		return found;
	}
	mem_pool_info_t * const pool = process_get_mem_pool(process);
	object_sema_t * const no = (object_sema_t*)mem_alloc(pool, sizeof(object_sema_t));
	if (!no)
	{
		return OUT_OF_MEMORY;
	}
	util_memset(no, 0, sizeof(object_sema_t));
	object_number_t objno = INVALID_OBJECT_ID;
	return_t result = obj_add_object(table, (object_t*)no, &objno);
	/* an untracked link would outlive its owner */
	if (result == NO_ERROR && !list_add(owner->links, no))
	{
		obj_remove_object(table, objno);
		result = OUT_OF_MEMORY;
	}
	if (result != NO_ERROR)
	{
		mem_free(pool, no);
		return result;
	}
	obj_initialise_object(&no->object, objno, SEMAPHORE_OBJ);
	no->sema_type = sema_type_link;
	no->data.link.link = owner;
	no->pool = pool;
	no->reg = reg;
	no->process = process;
	*objectno = objno;
	return NO_ERROR;
}

return_t object_delete_semaphore(
		object_sema_t * const semaphore)
{
	return_t result = NO_ERROR;
	if (semaphore)
	{
		switch (semaphore->sema_type)
		{
		case sema_type_owner:
			sema_delete_owner(semaphore);
			break;
		case sema_type_link:
			list_remove_item(semaphore->data.link.link->links, semaphore);
			mem_free(semaphore->pool, semaphore);
			break;
		case unknown_sema_type:
		default:
			result = INVALID_OBJECT;
			break;
		}
	}
	else
	{
		result = INVALID_OBJECT;
	}
	return result;
}

return_t obj_get_semaphore(
		object_thread_t * const thread,
		object_sema_t * const semaphore)
{
	object_sema_t * const sema = sema_owner_of(semaphore);
	if (!thread || !sema)
	{
		return PARAMETERS_NULL;
	}
	thread_state_t state = THREAD_NOT_CREATED;
	obj_get_thread_state(thread, &state);
	if (state == THREAD_NOT_CREATED || state == THREAD_TERMINATED)
	{
		return OBJECT_IN_INVALID_STATE;
	}
	/* a blocked thread can't take anything else, so room made now is still there when it's handed a count */
	if (obj_thread_held_count(thread) >= MAX_HELD_SEMAPHORES)
	{
		return SEMAPHORE_TOO_MANY_HELD;
	}
	const priority_t priority = obj_get_thread_priority_ex(thread);
	if (sema->data.owner.sem_count > 0)
	{
		sema_take(sema, thread);
		sema->data.owner.highest_priority = priority;
		return NO_ERROR;
	}
	/* a waiter only becomes a holder when it's handed a count */
	if (!thread_wait_queue_push(&sema->data.owner.listeners, thread))
	{
		return OBJECT_IN_INVALID_STATE;
	}
	const return_t blocked = obj_set_thread_waiting(thread, (object_t*)sema);
	if (blocked != NO_ERROR)
	{
		thread_wait_queue_detach(thread);
		return blocked;
	}
	sema_inherit_priority(sema, priority);
	return NO_ERROR;
}

return_t obj_release_semaphore(
		object_thread_t * const thread,
		object_sema_t * const semaphore)
{
	object_sema_t * const sema = sema_owner_of(semaphore);
	if (!thread || !sema)
	{
		return PARAMETERS_NULL;
	}
	/* only a holder can give a count back */
	if (!sema_holders_remove(sema, thread))
	{
		return OBJECT_IN_INVALID_STATE;
	}
	obj_thread_remove_held(thread, (object_t*)sema);
	sema_restore_priority(thread);
	sema_give(sema);
	return NO_ERROR;
}

/* bounded by the starting count: each pass takes one of the thread's holds whatever it is */
void obj_semaphore_thread_exit(object_thread_t * const thread)
{
	if (!thread)
	{
		return;
	}
	/* it was blocked on at most one semaphore, which must not keep a pointer to it */
	thread_wait_queue_detach(thread);
	const uint32_t held = obj_thread_held_count(thread);
	for (uint32_t released = 0 ; released < held ; released++)
	{
		object_sema_t * const sema = obj_cast_semaphore(obj_thread_take_held(thread));
		if (sema && sema_holders_remove(sema, thread))
		{
			sema_give(sema);
		}
	}
}

uint32_t obj_get_sema_count(const object_sema_t * const sema)
{
	uint32_t count = 0;
	if (sema)
	{
		switch (sema->sema_type)
		{
		case sema_type_owner:
			count = sema->data.owner.sem_count;
			break;
		case sema_type_link:
			count = sema->data.link.link->data.owner.sem_count;
			break;
		case unknown_sema_type:
		default:
			count = 0;
			break;
		}
	}
	return count;
}

uint32_t obj_get_sema_alloc(const object_sema_t * const sema)
{
	uint32_t alloc = 0;
	if (sema)
	{
		switch (sema->sema_type)
		{
		case sema_type_owner:
			alloc = sema->data.owner.sem_alloc;
			break;
		case sema_type_link:
			alloc = sema->data.link.link->data.owner.sem_alloc;
			break;
		case unknown_sema_type:
		default:
			alloc = 0;
			break;
		}
	}
	return alloc;
}

uint32_t obj_get_sema_holder_count(const object_sema_t * const sema)
{
	uint32_t holders = 0;
	if (sema)
	{
		switch (sema->sema_type)
		{
		case sema_type_owner:
			holders = sema->data.owner.holder_count;
			break;
		case sema_type_link:
			holders = sema->data.link.link->data.owner.holder_count;
			break;
		case unknown_sema_type:
		default:
			holders = 0;
			break;
		}
	}
	return holders;
}

priority_t obj_get_sema_highest_priority(const object_sema_t * const sema)
{
	priority_t pri = 0;
	if (sema)
	{
		switch (sema->sema_type)
		{
		case sema_type_owner:
			pri = sema->data.owner.highest_priority;
			break;
		case sema_type_link:
			pri = sema->data.link.link->data.owner.highest_priority;
			break;
		case unknown_sema_type:
		default:
			pri = 0;
			break;
		}
	}
	return pri;
}

static return_t sema_find_owner(
		registry_t * const reg,
		const process_t * const requester,
		const char * const name,
		object_sema_t ** const owner)
{
	process_t * owner_process = NULL;
	object_number_t owner_oid = INVALID_OBJECT_ID;
	const return_t found = registry_get(reg, name, requester, &owner_process, &owner_oid);
	if (found != NO_ERROR)
	{
		return found;
	}
	object_t * const object = obj_get_object(process_get_object_table(owner_process), owner_oid);
	if (!object)
	{
		return OBJECT_NOT_IN_REGISTRY;
	}
	object_sema_t * const sema = obj_cast_semaphore(object);
	if (!sema || sema->sema_type != sema_type_owner)
	{
		return WRONG_OBJ_TYPE;
	}
	*owner = sema;
	return NO_ERROR;
}

/* bounded by the starting counts: each pass removes the head whatever it holds */
static void sema_delete_owner(object_sema_t * const owner)
{
	registry_remove(owner->reg, owner->data.owner.name, owner->process, owner->object.object_number);
	const uint32_t links = list_size(owner->links);
	for (uint32_t detached = 0 ; detached < links ; detached++)
	{
		object_sema_t * link = NULL;
		const bool_t got = list_get(owner->links, 0, &link);
		list_remove(owner->links, 0);
		if (got && link)
		{
			obj_remove_object(process_get_object_table(link->process), link->object.object_number);
			mem_free(link->pool, link);
		}
	}
	const uint32_t holders = owner->data.owner.holder_count;
	for (uint32_t dropped = 0 ; dropped < holders ; dropped++)
	{
		object_thread_t * const holder = owner->data.owner.holders[0];
		sema_holders_remove_at(owner, 0);
		obj_thread_remove_held(holder, (object_t*)owner);
		sema_restore_priority(holder);
	}
	const uint32_t waiters = thread_wait_queue_size(&owner->data.owner.listeners);
	for (uint32_t woken = 0 ; woken < waiters ; woken++)
	{
		object_thread_t * const waiter = thread_wait_queue_pop_front(&owner->data.owner.listeners);
		if (waiter && obj_thread_is_waiting_on(waiter, (object_t*)owner))
		{
			sema_wake(waiter, INVALID_OBJECT);
		}
	}
	kernel_assert("semaphore freed with waiters\n", thread_wait_queue_size(&owner->data.owner.listeners) == 0);
	sema_release(owner);
}

/* raises the first holder to the waiter's priority, without waking it if it's blocked elsewhere */
static void sema_inherit_priority(
		object_sema_t * const sema,
		const priority_t priority)
{
	if (priority > sema->data.owner.highest_priority)
	{
		sema->data.owner.highest_priority = priority;
	}
	object_thread_t * const holder = sema->data.owner.holder_count > 0 ? sema->data.owner.holders[0] : NULL;
	if (holder && priority > obj_get_thread_priority_ex(holder))
	{
		obj_set_thread_original_priority(holder);
		obj_set_thread_priority(holder, priority);
	}
}

/* bounded by the starting count: each pass removes the head whatever happens to it */
static void sema_hand_over(object_sema_t * const sema)
{
	const uint32_t waiting = thread_wait_queue_size(&sema->data.owner.listeners);
	for (uint32_t tried = 0 ; tried < waiting && sema->data.owner.sem_count > 0 ; tried++)
	{
		object_thread_t * const next = thread_wait_queue_pop_front(&sema->data.owner.listeners);
		if (!next || !obj_thread_is_waiting_on(next, (object_t*)sema))
		{
			continue;
		}
		sema_take(sema, next);
		const priority_t priority = obj_get_thread_priority_ex(next);
		if (priority < sema->data.owner.highest_priority)
		{
			/* a higher priority thread is still waiting behind it */
			obj_set_thread_original_priority(next);
			obj_set_thread_priority(next, sema->data.owner.highest_priority);
		}
		else
		{
			sema->data.owner.highest_priority = priority;
		}
		sema_wake(next, NO_ERROR);
	}
}

/* a holder is in the list once per count it holds, in the order it took them */
static void sema_holders_remove_at(
		object_sema_t * const sema,
		const uint32_t position)
{
	for (uint32_t index = position + 1 ; index < sema->data.owner.holder_count ; index++)
	{
		sema->data.owner.holders[index - 1] = sema->data.owner.holders[index];
	}
	sema->data.owner.holder_count--;
	sema->data.owner.holders[sema->data.owner.holder_count] = NULL;
}

/* removes the first count the thread holds, keeping the order of the rest */
static bool_t sema_holders_remove(
		object_sema_t * const sema,
		const object_thread_t * const thread)
{
	for (uint32_t index = 0 ; index < sema->data.owner.holder_count ; index++)
	{
		if (sema->data.owner.holders[index] == thread)
		{
			sema_holders_remove_at(sema, index);
			return true;
		}
	}
	return false;
}

/* can't fail: there are never more holders than counts, and obj_get_semaphore made room in the thread's held list */
static void sema_take(
		object_sema_t * const sema,
		object_thread_t * const thread)
{
	kernel_assert("semaphore holders are full\n", sema->data.owner.holder_count < MAX_SEMAPHORE_COUNT);
	sema->data.owner.holders[sema->data.owner.holder_count] = thread;
	sema->data.owner.holder_count++;
	const bool_t held = obj_thread_add_held(thread, (object_t*)sema);
	kernel_assert("thread held list is full\n", held);
	sema->data.owner.sem_count--;
	sema->data.owner.sem_alloc++;
}
