/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "objects/test_object_table.h"

#include "kernel_assert.h"
#include "memory/memory_manager.h"
#include "objects/object_table.h"

#define OBJECT_TABLE_POOL_SIZE (1024 * 128)
#define FIRST_OBJECT_ID 1u
#define LAST_OBJECT_ID 0xFFFEu

/*
 * keep id 1 live, then add and remove objects until every other id has been
 * used once: the next id must wrap round and skip the live one
 */
static void test_object_ids_wrap(mem_pool_info_t * const pool)
{
	object_table_t * const table = obj_table_create(pool);
	kernel_assert("object table should be created", table != NULL);
	uint32_t live_object = 0;
	uint32_t passing_object = 0;

	object_number_t live_id = 0;
	kernel_assert("first add should work", obj_add_object(table, &live_object, &live_id) == NO_ERROR);
	kernel_assert("first id should be 1", live_id == FIRST_OBJECT_ID);

	for (uint32_t expected = FIRST_OBJECT_ID + 1u ; expected <= LAST_OBJECT_ID ; expected++)
	{
		object_number_t passing_id = 0;
		kernel_assert("add should work", obj_add_object(table, &passing_object, &passing_id) == NO_ERROR);
		kernel_assert("ids should be handed out in order", passing_id == expected);
		kernel_assert("remove should work", obj_remove_object(table, passing_id) == NO_ERROR);
	}

	object_number_t wrapped_id = 0;
	kernel_assert("add after the last id should wrap", obj_add_object(table, &passing_object, &wrapped_id) == NO_ERROR);
	kernel_assert("wrapped id should skip the live id", wrapped_id == FIRST_OBJECT_ID + 1u);
	kernel_assert("live object should be untouched", obj_get_object(table, live_id) == &live_object);
	kernel_assert("wrapped object should be removed", obj_remove_object(table, wrapped_id) == NO_ERROR);
	kernel_assert("live object should be removed", obj_remove_object(table, live_id) == NO_ERROR);
	obj_table_delete(table);
}

void test_object_table(void)
{
	char * const pool_memory = (char*)mem_alloc(mem_get_default_pool(), OBJECT_TABLE_POOL_SIZE);
	kernel_assert("test pool memory should be allocated", pool_memory != NULL);
	mem_pool_info_t * pool = NULL;
	mem_init_memory_pool((mem_t)pool_memory, OBJECT_TABLE_POOL_SIZE, &pool);
	test_object_ids_wrap(pool);
	mem_free(mem_get_default_pool(), pool_memory);
}
