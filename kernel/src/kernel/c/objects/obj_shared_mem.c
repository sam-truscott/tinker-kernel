/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "objects/obj_shared_mem.h"
#include "config.h"
#include "tgt_types.h"
#include "objects/object_private.h"
#include "console/print_out.h"
#include "utils/collections/unbounded_list.h"
#include "utils/util_strlen.h"
#include "utils/util_memset.h"
#include "utils/util_memcpy.h"

typedef struct object_shm_t
{
	object_internal_t object;
	mem_pool_info_t * pool;
	registry_t * reg;
	process_t * process;
	mem_t real_addr;
	mem_t virt_addr;
	uint32_t size;
	list_t * client_list;
	struct object_shm_t * parent_shm;
	char name[MAX_SHARED_OBJECT_NAME_LENGTH];
} object_shm_internal_t;

static return_t obj_shm_find_owner(
		registry_t * const reg,
		const char * const name,
		object_shm_t ** const owner);

static void obj_shm_delete_owner(object_shm_t * const owner);

static void obj_shm_delete_client(object_shm_t * const client)
{
	process_free_vmem(client->process, client->virt_addr);
	list_remove_item(client->parent_shm->client_list, client);
	mem_free(client->pool, client);
}

/* the owner is going: the client must vanish from its process too, or its oid would dangle */
static void obj_shm_detach_client(object_shm_t * const client)
{
	process_free_vmem(client->process, client->virt_addr);
	obj_remove_object(process_get_object_table(client->process), client->object.object_number);
	mem_free(client->pool, client);
}

object_shm_t * obj_cast_shm(void * const o)
{
	object_shm_t * shm = NULL;
	if (o)
	{
		const object_shm_t * const tmp = (object_shm_t*)o;
		if (tmp->object.type == SHARED_MEMORY_OBJ)
		{
			shm = (object_shm_t*)tmp;
		}
	}
	return shm;
}

object_number_t obj_shm_get_oid
	(const object_shm_t * const o)
{
	object_number_t oid = INVALID_OBJECT_ID;
	if (o)
	{
		oid = o->object.object_number;
	}
	return oid;
}

return_t obj_create_shm(
		registry_t * const reg,
		process_t * const process,
		object_number_t * objectno,
		const char * name,
		const uint32_t size,
		void ** address)
{
	return_t result = NO_ERROR;
	if (process && objectno && address && size && name)
	{
		object_shm_t * no = NULL;
		object_table_t * const table = process_get_object_table(process);
		mem_pool_info_t * const pool = process_get_mem_pool(process);
		no = (object_shm_t*)mem_alloc(pool, sizeof(object_shm_t));
		if (no)
		{
			util_memset(no, 0, sizeof(object_shm_t));
			const void * const memory = (const void*)mem_pages_alloc(process_get_user_pages(process), size);
			if (memory)
			{
				util_memset((void*)memory, 0, size);
				object_number_t objno;
				result = obj_add_object(table, (object_t*)no, &objno);
				if (result == NO_ERROR)
				{
					mem_t virt_addr;
					result =
							process_allocate_vmem(
									process,
									(mem_t)memory,
									size,
									MMU_RANDOM_ACCESS_MEMORY,
									MMU_USER_ACCESS,
									MMU_READ_WRITE,
									&virt_addr,
									"OBJ_SHM");
					if (result == NO_ERROR)
					{
						obj_initialise_object(&no->object, objno, SHARED_MEMORY_OBJ);
						no->size = size;
						no->pool = pool;
						no->reg = reg;
						no->process = process;
						no->real_addr = (mem_t)memory;
						no->virt_addr = virt_addr;
						no->client_list = list_create(pool);
						no->parent_shm = NULL;
						util_memset(no->name, 0, MAX_SHARED_OBJECT_NAME_LENGTH);
						util_memcpy(no->name, name, util_strlen(name, MAX_SHARED_OBJECT_NAME_LENGTH));
						regsitery_add(reg, name, process, no->object.object_number);
						*objectno = no->object.object_number;
						*address = (void*)virt_addr;
					}
					else
					{
						result = OUT_OF_MEMORY;
					}
				}
			}
			else
			{
				mem_free(pool, no);
				result = OUT_OF_MEMORY;
			}
		}
		else
		{
			result = OUT_OF_MEMORY;
		}
	}
	else
	{
		result = PARAMETERS_NULL;
	}
	return result;
}

return_t obj_open_shm(
		registry_t * const reg,
		process_t * const process,
		object_number_t * objectno,
		const char * name,
		const uint32_t size,
		void ** address)
{
	if (!process || !objectno || !name || !size || !address)
	{
		return PARAMETERS_NULL;
	}
	object_shm_t * owner = NULL;
	const return_t found = obj_shm_find_owner(reg, name, &owner);
	if (found != NO_ERROR)
	{
		return found;
	}
	if (size != owner->size)
	{
		return SHM_WRONG_SIZE;
	}
	object_table_t * const table = process_get_object_table(process);
	mem_pool_info_t * const pool = process_get_mem_pool(process);
	object_shm_t * const no = (object_shm_t*)mem_alloc(pool, sizeof(object_shm_t));
	if (!no)
	{
		return OUT_OF_MEMORY;
	}
	util_memset(no, 0, sizeof(object_shm_t));
	mem_t virt_addr = 0;
	if (process_allocate_vmem(
			process,
			owner->real_addr,
			owner->size,
			MMU_RANDOM_ACCESS_MEMORY,
			MMU_USER_ACCESS,
			MMU_READ_WRITE,
			&virt_addr,
			"OBJ_SHM_VIEW") != NO_ERROR)
	{
		mem_free(pool, no);
		return OUT_OF_MEMORY;
	}
	object_number_t objno = INVALID_OBJECT_ID;
	return_t result = obj_add_object(table, (object_t*)no, &objno);
	/* an untracked client would outlive the owner's pages */
	if (result == NO_ERROR && !list_add(owner->client_list, no))
	{
		obj_remove_object(table, objno);
		result = OUT_OF_MEMORY;
	}
	if (result != NO_ERROR)
	{
		process_free_vmem(process, virt_addr);
		mem_free(pool, no);
		return OUT_OF_MEMORY;
	}
	obj_initialise_object(&no->object, objno, SHARED_MEMORY_OBJ);
	no->size = size;
	no->pool = pool;
	no->reg = reg;
	no->process = process;
	no->real_addr = owner->real_addr;
	no->virt_addr = virt_addr;
	no->parent_shm = owner;
	no->client_list = NULL;
	util_memcpy(no->name, name, util_strlen(name, MAX_SHARED_OBJECT_NAME_LENGTH));
	*objectno = objno;
	*address = (void*)virt_addr;
	return NO_ERROR;
}

return_t obj_delete_shm(
		object_shm_t * const shm)
{
	if (!shm)
	{
		return INVALID_OBJECT;
	}
	debug_prints(SHM, "Deleting SHM\n");
	if (shm->parent_shm)
	{
		obj_shm_delete_client(shm);
	}
	else
	{
		obj_shm_delete_owner(shm);
	}
	return NO_ERROR;
}

static return_t obj_shm_find_owner(
		registry_t * const reg,
		const char * const name,
		object_shm_t ** const owner)
{
	process_t * owner_process = NULL;
	object_number_t owner_oid = INVALID_OBJECT_ID;
	if (registry_get(reg, name, &owner_process, &owner_oid) != NO_ERROR)
	{
		return OBJECT_NOT_IN_REGISTRY;
	}
	object_t * const object = obj_get_object(process_get_object_table(owner_process), owner_oid);
	if (!object)
	{
		return INVALID_OBJECT;
	}
	object_shm_t * const shm = obj_cast_shm(object);
	if (!shm || shm->parent_shm)
	{
		return WRONG_OBJ_TYPE;
	}
	*owner = shm;
	return NO_ERROR;
}

/* bounded by the starting count: each pass removes the head whatever it holds */
static void obj_shm_delete_owner(object_shm_t * const owner)
{
	const uint32_t clients = list_size(owner->client_list);
	debug_print(SHM, "SHM has %d clients\n", clients);
	for (uint32_t detached = 0 ; detached < clients ; detached++)
	{
		object_shm_t * client = NULL;
		const bool_t got = list_get(owner->client_list, 0, &client);
		list_remove(owner->client_list, 0);
		if (got && client)
		{
			obj_shm_detach_client(client);
		}
	}
	list_delete(owner->client_list);
	process_free_vmem(owner->process, owner->virt_addr);
	mem_pages_free(process_get_user_pages(owner->process), owner->real_addr);
	debug_prints(SHM, "Removing SHM from registry\n");
	registry_remove(owner->reg, owner->name);
	mem_free(owner->pool, owner);
}
