/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "unit_tests.h"
#include "collections/test_collections.h"
#include "utils/test_utils.h"
#include "memory/test_memory.h"
#include "scheduler/test_ready_queue.h"
#include "scheduler/test_scheduler.h"
#include "scheduler/test_thread_teardown.h"
#include "process/test_proc_list.h"
#include "objects/test_pipe.h"
#include "objects/test_shm.h"
#include "objects/test_semaphore.h"
#include "objects/test_object_access.h"
#include "shell/test_kshell_line.h"
#include "syscall/test_syscall.h"
#include "process/test_vmem.h"
#include "process/test_priority.h"
#include "process/test_fp_block.h"
#include "objects/test_named_limit.h"
#include "objects/test_registry_wait.h"
#include "time/test_alarm_limit.h"
#include "loader/test_loader_access.h"
#include "loader/test_loader.h"
#include "objects/test_object_table.h"

#if defined(UNIT_TESTS)
void run_unit_tests(void)
{
	test_utils();
	test_memory();
	test_collections();
	test_ready_queue();
	test_scheduler();
	test_thread_teardown();
	test_proc_list();
	test_pipe();
	test_shm();
	test_semaphore();
	test_object_access();
	test_kshell_line();
	test_syscall();
	test_vmem();
	test_priority();
	test_fp_block();
	test_named_limit();
	test_registry_wait();
	test_alarm_limit();
	test_loader_access();
	test_loader();
	test_object_table();
}
#endif
