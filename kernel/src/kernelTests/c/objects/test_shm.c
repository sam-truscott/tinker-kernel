/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "objects/test_shm.h"

#include "kernel_assert.h"
#include "memory/mem_pages.h"
#include "objects/object_table.h"
#include "objects/obj_shared_mem.h"
#include "objects/registry.h"
#include "process/process_list.h"
#include "process/process_list_private.h"
#include "process/process_private.h"
#include "process/thread_private.h"
#include "scheduler/scheduler.h"
#include "scheduler/scheduler_private.h"
#include "utils/util_memset.h"

#define SIZE (1024 * 128)
#define CLIENTS 3
#define PATTERN 0x5A

typedef struct shm_handle_t
{
	process_t * process;
	object_number_t oid;
	void * virt;
} shm_handle_t;

static object_shm_t * shm_object(const shm_handle_t * const handle)
{
	return obj_cast_shm(obj_get_object(process_get_object_table(handle->process), handle->oid));
}

static uint8_t * shm_bytes(const shm_handle_t * const handle)
{
	return (uint8_t*)process_user_range(handle->process, (mem_t)handle->virt, MMU_PAGE_SIZE, true);
}

static void delete_shm(const shm_handle_t * const handle)
{
	kernel_assert("shm should delete", obj_delete_shm(shm_object(handle)) == NO_ERROR);
	obj_remove_object(process_get_object_table(handle->process), handle->oid);
}

static void assert_detached(const shm_handle_t * const handle)
{
	kernel_assert("client should be unmapped", shm_bytes(handle) == NULL);
	kernel_assert("client should be out of its object table", shm_object(handle) == NULL);
	kernel_assert("deleting the client again should fail", obj_delete_shm(shm_object(handle)) == INVALID_OBJECT);
}

static void exit_process(
		proc_list_t * const list,
		process_t * const process)
{
	process_thread_exit(process, process_get_main_thread(process));
	process_exit(process);
	proc_delete_proc(list, process);
}

static void create_shm(
		registry_t * const reg,
		process_t * const process,
		const char * const name,
		shm_handle_t * const handle);

static void open_shm(
		registry_t * const reg,
		process_t * const process,
		const char * const name,
		shm_handle_t * const handle);

static void test_owner_deletes(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const client_process);

static void test_client_deletes_first(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const client_process);

static void test_owner_exits(
		registry_t * const reg,
		proc_list_t * const list,
		process_t * const owner_process,
		process_t * const client_process);

void test_shm(void)
{
	char * pool_mem = (char*)mem_alloc(mem_get_default_pool(), SIZE);
	mem_pool_info_t * pool = NULL;
	mem_init_memory_pool((mem_t)pool_mem, SIZE, &pool);

	scheduler_t * const sch = sch_create_scheduler(pool);
	process_t kproc;
	util_memset(&kproc, 0, sizeof(kproc));
	kproc.kernel_process = true;
	kproc.process_id = 1;
	kproc.parent_pool = pool;
	kproc.private_pool = pool;
	proc_list_t * const list = proc_create(pool, sch, NULL);
	proc_set_kernel_process(list, &kproc);
	thread_t idle;
	idle.parent = &kproc;
	sch->curr_thread = &idle;
	registry_t * const reg = registry_create(pool);
	const mem_t allocated = mem_get_allocd_size(pool);

	tinker_meminfo_t meminfo;
	util_memset(&meminfo, 0, sizeof(meminfo));
	meminfo.heap_size = 4096;
	meminfo.stack_size = 4096;
	process_t * owner_process = NULL;
	process_t * client_process = NULL;
	kernel_assert("owner should be created",
			proc_create_process(list, "owner", "task", NULL, 2, &meminfo, 0, NULL, 0, &owner_process) == NO_ERROR);
	kernel_assert("client should be created",
			proc_create_process(list, "client", "task", NULL, 2, &meminfo, 0, NULL, 0, &client_process) == NO_ERROR);

	test_owner_deletes(reg, owner_process, client_process);
	test_client_deletes_first(reg, owner_process, client_process);
	test_owner_exits(reg, list, owner_process, client_process);

	exit_process(list, client_process);
	kernel_assert("processes should be gone", list_size(list->process_list) == 0);
	kernel_assert("nothing should leak", allocated == mem_get_allocd_size(pool));
	mem_free(mem_get_default_pool(), pool_mem);
}

static void create_shm(
		registry_t * const reg,
		process_t * const process,
		const char * const name,
		shm_handle_t * const handle)
{
	handle->process = process;
	handle->oid = INVALID_OBJECT_ID;
	handle->virt = NULL;
	kernel_assert("shm should be created",
			obj_create_shm(reg, process, &handle->oid, name, MMU_PAGE_SIZE, &handle->virt) == NO_ERROR);
	kernel_assert("shm should be mapped", shm_bytes(handle) != NULL);
}

static void open_shm(
		registry_t * const reg,
		process_t * const process,
		const char * const name,
		shm_handle_t * const handle)
{
	handle->process = process;
	handle->oid = INVALID_OBJECT_ID;
	handle->virt = NULL;
	kernel_assert("shm should open",
			obj_open_shm(reg, process, &handle->oid, name, MMU_PAGE_SIZE, &handle->virt) == NO_ERROR);
	kernel_assert("shm should be mapped", shm_bytes(handle) != NULL);
}

/* the attack: one process opens the same shm twice, so the old delete loop skipped every second client */
static void test_owner_deletes(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const client_process)
{
	const char * const name = "shm-owner-deletes";
	mem_pages_t * const pages = process_get_user_pages(owner_process);
	const uint32_t pages_before = mem_pages_used(pages);
	shm_handle_t owner;
	shm_handle_t clients[CLIENTS];
	create_shm(reg, owner_process, name, &owner);
	open_shm(reg, client_process, name, &clients[0]);
	open_shm(reg, client_process, name, &clients[1]);
	open_shm(reg, owner_process, name, &clients[2]);

	shm_bytes(&owner)[0] = PATTERN;
	for (uint32_t client = 0 ; client < CLIENTS ; client++)
	{
		kernel_assert("client should share the owner's memory", shm_bytes(&clients[client])[0] == PATTERN);
	}

	delete_shm(&owner);
	kernel_assert("owner should be unmapped", shm_bytes(&owner) == NULL);
	for (uint32_t client = 0 ; client < CLIENTS ; client++)
	{
		assert_detached(&clients[client]);
	}
	kernel_assert("owner's pages should be freed", mem_pages_used(pages) == pages_before);
	shm_handle_t late;
	kernel_assert("deleted shm should be out of the registry",
			obj_open_shm(reg, client_process, &late.oid, name, MMU_PAGE_SIZE, &late.virt) == OBJECT_NOT_IN_REGISTRY);
}

static void test_client_deletes_first(
		registry_t * const reg,
		process_t * const owner_process,
		process_t * const client_process)
{
	const char * const name = "shm-client-deletes-first";
	shm_handle_t owner;
	shm_handle_t first;
	shm_handle_t second;
	create_shm(reg, owner_process, name, &owner);
	open_shm(reg, client_process, name, &first);
	open_shm(reg, client_process, name, &second);

	delete_shm(&first);
	assert_detached(&first);
	kernel_assert("other client should stay mapped", shm_bytes(&second) != NULL);
	kernel_assert("other client should stay in its table", shm_object(&second) != NULL);

	delete_shm(&owner);
	assert_detached(&second);
}

static void test_owner_exits(
		registry_t * const reg,
		proc_list_t * const list,
		process_t * const owner_process,
		process_t * const client_process)
{
	const char * const name = "shm-owner-exits";
	shm_handle_t owner;
	shm_handle_t own_client;
	shm_handle_t clients[CLIENTS - 1];
	create_shm(reg, owner_process, name, &owner);
	open_shm(reg, owner_process, name, &own_client);
	open_shm(reg, client_process, name, &clients[0]);
	open_shm(reg, client_process, name, &clients[1]);

	exit_process(list, owner_process);
	assert_detached(&clients[0]);
	assert_detached(&clients[1]);
	shm_handle_t late;
	kernel_assert("exited owner's shm should be out of the registry",
			obj_open_shm(reg, client_process, &late.oid, name, MMU_PAGE_SIZE, &late.virt) == OBJECT_NOT_IN_REGISTRY);
}
