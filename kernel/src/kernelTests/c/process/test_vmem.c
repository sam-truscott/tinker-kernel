/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "process/test_vmem.h"

/* the page table code is ARM only, so the host can only make tgt_map_memory fail as a whole */
#if defined(IS_HOST_UNIT_TEST)

#include "config.h"
#include "devices/kernel_device.h"
#include "host_stubs.h"
#include "kernel_assert.h"
#include "process/process_list.h"
#include "process/process_private.h"
#include "process/thread_private.h"
#include "scheduler/scheduler.h"
#include "scheduler/scheduler_private.h"
#include "utils/util_memset.h"

#define SIZE (1024 * 128)
/* far more than a test process has, only there to bound the walk */
#define TEST_MAX_SECTIONS 64
/* bigger than the memory a test process takes, so it's carved out of memory that was dirtied */
#define TEST_DIRTY_SIZE (1024 * 1024)
#define TEST_DIRTY_BYTE 0xA5

static void test_vmem_dirty_pool(void)
{
	mem_pool_info_t * const pool = mem_get_default_pool();
	void * const dirt = mem_alloc(pool, TEST_DIRTY_SIZE);
	kernel_assert("the dirt should be allocated", dirt != NULL);
	util_memset(dirt, TEST_DIRTY_BYTE, TEST_DIRTY_SIZE);
	mem_free(pool, dirt);
}

/* the pool never clears memory, so a process would see what the last user of its memory left */
static void test_vmem_region_clear(
		const process_t * const process,
		const mem_t size)
{
	const uint8_t * const region = (const uint8_t*)process->region;
	uint32_t dirty = 0;
	for (mem_t offset = 0 ; offset < size ; offset++)
	{
		dirty += (region[offset] != 0);
	}
	kernel_assert("a new process's memory should be clear", dirty == 0);
}

static uint32_t test_vmem_section_count(const process_t * const process)
{
	uint32_t count = 0;
	for (const mem_section_t * section = process_get_first_section(process) ;
			section && count < TEST_MAX_SECTIONS ;
			section = mem_sec_get_next(section))
	{
		count++;
	}
	return count;
}

static void test_vmem_map_failure(process_t * const process);
static void test_vmem_access(process_t * const process);
static void test_vmem_device_map(
		proc_list_t * const list,
		process_t * const driver_owner);

void test_vmem(void)
{
	char * const pool_mem = (char*)mem_alloc(mem_get_default_pool(), SIZE);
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
	util_memset(&idle, 0, sizeof(idle));
	idle.parent = &kproc;
	sch->curr_thread = &idle;

	tinker_meminfo_t meminfo;
	util_memset(&meminfo, 0, sizeof(meminfo));
	meminfo.heap_size = 4096;
	meminfo.stack_size = 4096;
	process_t * user = NULL;
	test_vmem_dirty_pool();
	kernel_assert("user process should be created",
			proc_create_process(list, "user", "task", NULL, 2, &meminfo, 0, NULL, 0, &user) == NO_ERROR);
	test_vmem_region_clear(user, meminfo.heap_size + meminfo.stack_size + PROCESS_EXTRA_MEMORY);

	test_vmem_map_failure(user);
	test_vmem_access(user);
	test_vmem_device_map(list, user);

	process_thread_exit(user, process_get_main_thread(user));
	process_exit(user);
	proc_delete_proc(list, user);
	mem_free(mem_get_default_pool(), pool_mem);
}

/* a mapping that fails must leave no section behind for the process to pass to syscalls */
static void test_vmem_map_failure(process_t * const process)
{
	mem_pool_info_t * const pool = process_get_mem_pool(process);
	const mem_t real = process->region;
	const mem_t pool_used = mem_get_allocd_size(pool);
	const uint32_t sections = test_vmem_section_count(process);

	mem_t virt = 0;
	kernel_assert("a mapping should work",
			process_allocate_vmem(process, real, MMU_PAGE_SIZE, MMU_RANDOM_ACCESS_MEMORY,
					MMU_USER_ACCESS, MMU_READ_WRITE, &virt, "TEST") == NO_ERROR);
	kernel_assert("the mapping should have an address", virt != 0);
	kernel_assert("the process should reach the mapping", process_user_range(process, virt, MMU_PAGE_SIZE, true) == real);
	process_free_vmem(process, virt);
	kernel_assert("the freed mapping should be gone", process_user_range(process, virt, 1, false) == 0);

	host_map_memory_result = OUT_OF_MEMORY;
	mem_t failed_virt = 0;
	const return_t result = process_allocate_vmem(process, real, MMU_PAGE_SIZE, MMU_RANDOM_ACCESS_MEMORY,
			MMU_USER_ACCESS, MMU_READ_WRITE, &failed_virt, "TEST");
	host_map_memory_result = NO_ERROR;
	kernel_assert("a failed mapping should report it", result == OUT_OF_MEMORY);
	kernel_assert("a failed mapping should have no address", failed_virt == 0);
	kernel_assert("a failed mapping should leave no section", test_vmem_section_count(process) == sections);
	kernel_assert("the process should not reach a failed mapping", process_user_range(process, virt, 1, false) == 0);
	kernel_assert("a failed mapping should free its memory", mem_get_allocd_size(pool) == pool_used);
}

/* the pointers a process passes to syscalls follow the permissions of the section they are in */
static void test_vmem_access(process_t * const process)
{
	const mem_t real = process->region;
	mem_t virt = 0;
	kernel_assert("a read execute mapping should work",
			process_allocate_vmem(process, real, MMU_PAGE_SIZE, MMU_RANDOM_ACCESS_MEMORY,
					MMU_USER_ACCESS, MMU_READ_EXECUTE, &virt, "TEST") == NO_ERROR);
	kernel_assert("read execute should be readable", process_user_range(process, virt, 1, false) == real);
	kernel_assert("read execute should not be writable", process_user_range(process, virt, 1, true) == 0);
	process_free_vmem(process, virt);

	kernel_assert("a read write execute mapping should work",
			process_allocate_vmem(process, real, MMU_PAGE_SIZE, MMU_RANDOM_ACCESS_MEMORY,
					MMU_USER_ACCESS, MMU_READ_WRITE_EXECUTE, &virt, "TEST") == NO_ERROR);
	kernel_assert("read write execute should be readable", process_user_range(process, virt, 1, false) == real);
	kernel_assert("read write execute should be writable", process_user_range(process, virt, 1, true) == real);
	process_free_vmem(process, virt);

	kernel_assert("a no access mapping should work",
			process_allocate_vmem(process, real, MMU_PAGE_SIZE, MMU_RANDOM_ACCESS_MEMORY,
					MMU_USER_ACCESS, MMU_NO_ACCESS, &virt, "TEST") == NO_ERROR);
	kernel_assert("no access should not be readable", process_user_range(process, virt, 1, false) == 0);
	kernel_assert("no access should not be writable", process_user_range(process, virt, 1, true) == 0);
	process_free_vmem(process, virt);

	virt = 0;
	mem_t huge = 0;
	kernel_assert("a mapping that wraps the address space should be refused",
			process_allocate_vmem(process, real, (mem_t)0 - MMU_PAGE_SIZE, MMU_RANDOM_ACCESS_MEMORY,
					MMU_USER_ACCESS, MMU_READ_ONLY, &huge, "TEST") == OUT_OF_MEMORY);
	kernel_assert("a refused mapping should not return an address", huge == 0);
}

/* process 'other' failing to map a device must not change the address the driver's process got */
static void test_vmem_device_map(
		proc_list_t * const list,
		process_t * const driver_owner)
{
	tinker_meminfo_t meminfo;
	util_memset(&meminfo, 0, sizeof(meminfo));
	meminfo.heap_size = 4096;
	meminfo.stack_size = 4096;
	process_t * other = NULL;
	kernel_assert("another process should be created",
			proc_create_process(list, "other", "task", NULL, 3, &meminfo, 0, NULL, 0, &other) == NO_ERROR);
	kernel_device_init(driver_owner, NULL, list);
	host_map_memory_result = OUT_OF_MEMORY;
	host_map_memory_successes = 1;
	mem_t virt = 0;
	const return_t result = kernel_device_map_memory(driver_owner->region, MMU_PAGE_SIZE, MMU_RANDOM_ACCESS_MEMORY, &virt);
	host_map_memory_result = NO_ERROR;
	host_map_memory_successes = 0;
	kernel_device_init(NULL, NULL, NULL);
	kernel_assert("the device should be mapped for the driver", result == NO_ERROR);
	kernel_assert("another process failing to map must not clear the driver's address", virt != 0);
	process_free_vmem(driver_owner, virt);
	process_thread_exit(other, process_get_main_thread(other));
	process_exit(other);
	proc_delete_proc(list, other);
}

#else

void test_vmem(void)
{
}

#endif /* IS_HOST_UNIT_TEST */
