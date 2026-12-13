/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "kernel_assert.h"
#include "kernel_panic.h"
#include "memory/memory_manager.h"
#include "utils/collections/unbounded_list.h"
#include "utils/collections/hashed_map.h"
#include "utils/hash/basic_hashes.h"
#include "utils/collections/stack.h"
#include "utils/collections/unbounded_queue.h"
#include "console/print_out.h"
#include "utils/util_memset.h"
#include "memory/test_exhaust.h"

#define UNIT_TESTS 1

#if defined(UNIT_TESTS)

#define TEST_POOL_SIZE 256 * 1024
#define MAP_BUCKET_SIZE 16
/* a hashed map bucket's size: refilling a freed one shows whether an iterator still reads it */
#define MAP_BUCKET_BYTES (32 * sizeof(void*))
#define ITERATED_KEYS 10

static void test_list(mem_pool_info_t * const pool)
{
	list_t * list = list_create(pool);

	// add and remove
	kernel_assert("size should be 0", list_size(list) == 0);
	kernel_assert("should return true", list_add(list, (void*)0));
	kernel_assert("size should be 1", list_size(list) == 1);
	mem_t value = 1;
	kernel_assert("should return true", list_get(list, 0, (void*)&value));
	kernel_assert("size should be 0", value == 0);
	kernel_assert("should return true", list_remove(list, 0));
	kernel_assert("size should be 0", list_size(list) == 0);

	// add and remove
	kernel_assert("should return true", list_add(list, (void*)1));
	kernel_assert("should return true", list_add(list, (void*)2));
	kernel_assert("should return true", list_add(list, (void*)3));
	kernel_assert("size should be 3", list_size(list) == 3);
	kernel_assert("should return true", list_get(list, 0, (void*)&value));
	kernel_assert("size should be 3", list_size(list) == 3);
	kernel_assert("should return true", list_remove(list, 0));
	kernel_assert("should return true", list_get(list, 0, (void*)&value));
	kernel_assert("size should be 2", list_size(list) == 2);
	kernel_assert("should return true", list_remove(list, 0));
	kernel_assert("should return true", list_get(list, 0, (void*)&value));
	kernel_assert("should return true", list_remove(list, 0));
	kernel_assert("size should be 0", list_size(list) == 0);

	kernel_assert("should return true", list_add(list, (void*)1));
	kernel_assert("size should be 0", list_size(list) == 1);
	kernel_assert("should return true", list_remove_item(list, (void*)1));
	kernel_assert("size should be 0", list_size(list) == 0);

	kernel_assert("should return true", list_insert(list, 0, (void*)1));
	kernel_assert("should return true", list_insert(list, 1, (void*)2));
	kernel_assert("should return true", list_insert(list, 2, (void*)3));
	kernel_assert("size should be 3", list_size(list) == 3);
	kernel_assert("should return false", !list_insert(list, 6, (void*)6));
	kernel_assert("size should be 3", list_size(list) == 3);

	/* head to tail rotates: 1, 2, 3 -> 2, 3, 1 */
	kernel_assert("should return true", list_head_to_tail(list));
	kernel_assert("size should be 3", list_size(list) == 3);
	kernel_assert("should return true", list_get(list, 0, (void*)&value));
	kernel_assert("value should be 2", value == 2);
	kernel_assert("should return true", list_get(list, 1, (void*)&value));
	kernel_assert("value should be 3", value == 3);
	kernel_assert("should return true", list_get(list, 2, (void*)&value));
	kernel_assert("value should be 1", value == 1);

	kernel_assert("should return true", list_remove_tail(list));
	kernel_assert("size should be 2", list_size(list) == 2);
	kernel_assert("should return true", list_get(list, 0, (void*)&value));
	kernel_assert("value should be 2", value == 2);
	kernel_assert("should return true", list_get(list, 1, (void*)&value));
	kernel_assert("value should be 3", value == 3);
	kernel_assert("should return false", !list_get(list, 2, (void*)&value));

	kernel_assert("should return true", list_get_tail(list, (void*)&value));
	kernel_assert("value should be 3", value == 3);
	kernel_assert("should return true", list_next(list, (void*)2, (void*)&value));
	kernel_assert("value should be 3", value == 3);

	kernel_assert("should return true", list_remove_tail(list));
	kernel_assert("should return true", list_remove_tail(list));
	kernel_assert("size should be 0", list_size(list) == 0);

	/* insert at the start, end and middle: 2 -> 1, 2 -> 1, 2, 4 -> 1, 2, 3, 4 */
	kernel_assert("should return true", list_insert(list, 0, (void*)2));
	kernel_assert("should return true", list_insert(list, 0, (void*)1));
	kernel_assert("should return true", list_insert(list, 2, (void*)4));
	kernel_assert("should return true", list_insert(list, 2, (void*)3));
	kernel_assert("size should be 4", list_size(list) == 4);
	for (uint32_t position = 0 ; position < 4 ; position++)
	{
		kernel_assert("should return true", list_get(list, position, (void*)&value));
		kernel_assert("value should follow the position", value == position + 1);
	}
	/* removing from the tail follows the back links */
	for (mem_t expected = 4 ; expected > 0 ; expected--)
	{
		kernel_assert("should return true", list_get_tail(list, (void*)&value));
		kernel_assert("tail should be the expected value", value == expected);
		kernel_assert("should return true", list_remove_tail(list));
	}
	kernel_assert("size should be 0", list_size(list) == 0);

	list_delete(list);
}

static void test_hashmap(mem_pool_info_t * const pool)
{
	uint32_t key_zero = 0;
	mem_t values[10];
	for (uint8_t i = 0 ; i < 10 ; i++)
	{
		values[i] = i;
	}
	map_t * map = map_create(hash_basic_integer, pool, sizeof(uint32_t));
	kernel_assert("size match", map_capacity(map) == 65536);
	kernel_assert("size should be 0", map_size(map) == 0);

	kernel_assert("should return true", map_put(map, &key_zero, &values[0]));
	kernel_assert("size should be 1", map_size(map) == 1);
	// add the rest
	for (uint8_t i = 1 ; i < 10 ; i++)
	{
		uint32_t key = i;
		kernel_assert("should return false", !map_contains_key(map, &key));
		kernel_assert("should return true", map_put(map, &key, &values[i]));
	}

	values[0] = 0; /* reset it back */
	kernel_assert("size should be 10", map_size(map) == 10);
	for (uint8_t i = 0 ; i < 10 ; i++)
	{
		uint32_t key = i;
		mem_t * value = NULL;
		kernel_assert("should return true", map_get(map, &key, (void*)&value));
		kernel_assert("should match value", i == *value);
	}

	kernel_assert("should return true", map_remove(map, &key_zero));
	kernel_assert("should return false", !map_contains_key(map, &key_zero));
	kernel_assert("size should be 9", map_size(map) == 9);
	for (uint8_t i = 1 ; i < 10 ; i++)
	{
		uint32_t key = i;
		kernel_assert("should return true", map_contains_key(map, &key));
		kernel_assert("should return true", map_remove(map, &key));
		kernel_assert("should return false", !map_contains_key(map, &key));
	}
	kernel_assert("size should be 0", map_size(map) == 0);

	map_delete(map);
}

static void test_hashmap_remove_while_iterating(mem_pool_info_t * const pool)
{
	mem_t values[ITERATED_KEYS];
	void * refills[ITERATED_KEYS];
	map_t * const map = map_create(hash_basic_integer, pool, sizeof(uint32_t));
	for (uint32_t key = 0 ; key < ITERATED_KEYS ; key++)
	{
		values[key] = key;
		kernel_assert("should return true", map_put(map, &key, &values[key]));
	}

	map_it_t * const it = map_it_create(map);
	mem_t * value = NULL;
	uint32_t visited = 0;
	bool_t more = map_it_get(it, (void**)&value);
	while (more && visited < ITERATED_KEYS)
	{
		const uint32_t key = (uint32_t)*value;
		kernel_assert("should remove the current entry", map_remove(map, &key));
		refills[visited] = mem_alloc(pool, MAP_BUCKET_BYTES);
		kernel_assert("should allocate", refills[visited] != NULL);
		util_memset(refills[visited], 0xFF, MAP_BUCKET_BYTES);
		visited++;
		more = map_it_next(it, (void**)&value);
	}
	kernel_assert("every entry should be visited once", visited == ITERATED_KEYS && !more);
	kernel_assert("size should be 0", map_size(map) == 0);
	map_it_reset(it);
	kernel_assert("an empty map should have nothing to get", !map_it_get(it, (void**)&value));
	kernel_assert("an empty map should have nothing next", !map_it_next(it, (void**)&value));

	map_it_delete(it);
	for (uint32_t refill = 0 ; refill < ITERATED_KEYS ; refill++)
	{
		mem_free(pool, refills[refill]);
	}
	map_delete(map);
}

/* every key in one bucket, so a new key needs only an entry */
static int32_t test_single_bucket_hash(const void * const data, const uint32_t size)
{
	(void)data;
	(void)size;
	return 0;
}

static void test_hashmap_alloc_failure(mem_pool_info_t * const pool)
{
	const mem_t start_size = mem_get_allocd_size(pool);
	test_exhaust_t exhaust;
	mem_t first = 1;
	mem_t second = 2;
	uint32_t key = 1;
	uint32_t new_key = 2;

	/* no memory for the new bucket */
	map_t * const map = map_create(hash_basic_integer, pool, sizeof(uint32_t));
	kernel_assert("should put", map_put(map, &key, &first));
	test_exhaust_pool(&exhaust, pool);
	kernel_assert("a new key should fail", !map_put(map, &new_key, &first));
	kernel_assert("size should be 1", map_size(map) == 1);
	kernel_assert("the new key should be absent", !map_contains_key(map, &new_key));
	/* replacing a value needs no memory */
	mem_t * value = NULL;
	kernel_assert("replacing should work", map_put(map, &key, &second));
	kernel_assert("size should still be 1", map_size(map) == 1);
	kernel_assert("should get", map_get(map, &key, (void**)&value));
	kernel_assert("should be the new value", value == &second);
	test_release_pool(&exhaust);

	/* a new bucket, but no memory for its entry: the bucket must be freed */
	void * const hole = mem_alloc(pool, MAP_BUCKET_BYTES);
	kernel_assert("should allocate", hole != NULL);
	test_exhaust_pool(&exhaust, pool);
	mem_free(pool, hole);
	kernel_assert("a new key should fail", !map_put(map, &new_key, &first));
	kernel_assert("size should be 1", map_size(map) == 1);
	test_release_pool(&exhaust);
	kernel_assert("should remove", map_remove(map, &key));
	map_delete(map);

	/* the bucket exists, but no memory for the entry */
	map_t * const single = map_create(test_single_bucket_hash, pool, sizeof(uint32_t));
	kernel_assert("should put", map_put(single, &key, &first));
	test_exhaust_pool(&exhaust, pool);
	kernel_assert("a new key should fail", !map_put(single, &new_key, &first));
	kernel_assert("size should be 1", map_size(single) == 1);
	kernel_assert("the old key should remain", map_contains_key(single, &key));
	test_release_pool(&exhaust);
	kernel_assert("should put once there's memory", map_put(single, &new_key, &second));
	kernel_assert("size should be 2", map_size(single) == 2);
	kernel_assert("should remove", map_remove(single, &key));
	kernel_assert("should remove", map_remove(single, &new_key));
	map_delete(single);

	kernel_assert("map memory leak", start_size == mem_get_allocd_size(pool));
}

static void test_stack(mem_pool_info_t * const pool)
{
	stack_t * const stack = stack_create(pool);
	kernel_assert("size should be 0", stack_size(stack) == 0);

	kernel_assert("should return true", stack_push(stack, (void*)1));
	kernel_assert("should return true", stack_push(stack, (void*)2));
	kernel_assert("should return true", stack_push(stack, (void*)3));
	kernel_assert("size should be 3", stack_size(stack) == 3);

	mem_t value = 0;
	kernel_assert("should return true", stack_front(stack, (void*)&value));
	kernel_assert("size should be 3", value == 3);

	kernel_assert("should return true", stack_get(stack, 1, (void*)&value));
	kernel_assert("size should be 2", value == 2);

	kernel_assert("should return true", stack_pop(stack, (void*)&value));
	kernel_assert("size should be 3", value == 3);
	kernel_assert("size should be 3", stack_size(stack) == 2);

	// insert
	kernel_assert("should return true", stack_insert(stack, 2, (void*)3));
	kernel_assert("size should be 3", value == 3);
	kernel_assert("size should be 3", stack_size(stack) == 3);
	kernel_assert("should return false", !stack_insert(stack, 5, (void*)6));
	kernel_assert("size should be 3", value == 3);
	kernel_assert("size should be 3", stack_size(stack) == 3);

	stack_delete(stack);
}

static void test_queue(mem_pool_info_t * const pool)
{
	// remove
	queue_t * const queue = queue_create(pool);
	mem_t value = 0;
	kernel_assert("should be 0", queue_size(queue) == 0);

	kernel_assert("should return true", queue_reorder_first(queue));
	kernel_assert("should return false", !queue_front(queue, (void*)&value));
	kernel_assert("should return false", !queue_remove(queue, (void*)0));

	kernel_assert("should return true", queue_push(queue, (void*)1));
	kernel_assert("should be 1", queue_size(queue) == 1);

	kernel_assert("should return true", queue_push(queue, (void*)2));
	kernel_assert("should return true", queue_push(queue, (void*)3));
	kernel_assert("should be 3", queue_size(queue) == 3);

	kernel_assert("should return true", queue_front(queue, &value));
	kernel_assert("should be 1", value == 1);

	kernel_assert("should return true", queue_reorder_first(queue));

	kernel_assert("should return true", queue_front(queue, &value));
	kernel_assert("should be 2", value == 2);

	kernel_assert("should return true", queue_pop(queue));
	kernel_assert("should be 2", queue_size(queue) == 2);
	kernel_assert("should return true", queue_front(queue, &value));
	kernel_assert("should be 3", value == 3);

	kernel_assert("should return true", queue_remove(queue, (void*)1));
	kernel_assert("should be 1", queue_size(queue) == 1);
	kernel_assert("should return true", queue_front(queue, &value));
	kernel_assert("should be 3", value == 3);

	/* the scheduler's pattern when threads exit: remove the head, rotate what's left, remove the rest */
	kernel_assert("should return true", queue_push(queue, (void*)4));
	kernel_assert("should return true", queue_push(queue, (void*)5));
	kernel_assert("should return true", queue_remove(queue, (void*)3));
	kernel_assert("should return true", queue_reorder_first(queue));
	kernel_assert("should return true", queue_front(queue, &value));
	kernel_assert("should be 5", value == 5);
	kernel_assert("should return true", queue_reorder_first(queue));
	kernel_assert("should return true", queue_front(queue, &value));
	kernel_assert("should be 4", value == 4);
	kernel_assert("should return true", queue_remove(queue, (void*)5));
	kernel_assert("should return true", queue_front(queue, &value));
	kernel_assert("should be 4", value == 4);
	kernel_assert("should return true", queue_remove(queue, (void*)4));
	kernel_assert("should be 0", queue_size(queue) == 0);

	queue_delete(queue);
}

void test_collections(void)
{
	mem_pool_info_t * const pool = mem_get_default_pool();

	const mem_t allocated = mem_get_allocd_size(pool);

	void * const test_base = mem_alloc(pool, TEST_POOL_SIZE);
	mem_pool_info_t * test_pool = NULL;
	mem_init_memory_pool((mem_t)test_base, TEST_POOL_SIZE, &test_pool);

	const mem_t collection_start_size = mem_get_allocd_size(test_pool);
	debug_print(COLLECTIONS, "Start allocated memory %p\n", collection_start_size);
	test_list(test_pool);
	debug_print(COLLECTIONS, "Linked List allocated memory %p\n", mem_get_allocd_size(test_pool));
	test_hashmap(test_pool);
	test_hashmap_remove_while_iterating(test_pool);
	test_hashmap_alloc_failure(test_pool);
	debug_print(COLLECTIONS, "Hash Map allocated memory %p\n", mem_get_allocd_size(test_pool));
	test_stack(test_pool);
	debug_print(COLLECTIONS, "Stack allocated memory %p\n", mem_get_allocd_size(test_pool));
	test_queue(test_pool);
	debug_print(COLLECTIONS, "Queue allocated memory %p\n", mem_get_allocd_size(test_pool));

	const mem_t collection_allocated = mem_get_allocd_size(test_pool);
	mem_free(pool, test_base);
	const mem_t main_allocated = mem_get_allocd_size(pool);

	debug_print(
			COLLECTIONS,
			"Collection memory still allocated %p, Main allocated was %p now %p\n",
			collection_allocated,
			allocated,
			main_allocated);

	kernel_assert("collection memory leak", collection_start_size == collection_allocated );
	kernel_assert("collection memory leak in parent pool", allocated == main_allocated);
}
#endif
