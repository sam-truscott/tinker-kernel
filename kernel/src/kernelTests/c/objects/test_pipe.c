/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include "objects/test_pipe.h"

#include "kernel_assert.h"
#include "memory/mem_pages.h"
#include "objects/object_table.h"
#include "objects/obj_pipe.h"
#include "objects/obj_shared_mem.h"
#include "objects/obj_thread.h"
#include "objects/registry.h"
#include "process/process_list.h"
#include "process/process_list_private.h"
#include "process/process_private.h"
#include "process/thread_private.h"
#include "scheduler/scheduler.h"
#include "scheduler/scheduler_private.h"
#include "utils/util_memset.h"

#define SIZE (1024 * 128)
#define FILL 0xAA
#define PAYLOAD 0x5A
#define SIZE_OFFSET 64

static object_thread_t * main_thread_object(const process_t * const process)
{
	return obj_cast_thread(obj_get_object(
			process_get_object_table(process),
			thread_get_object_no(process_get_main_thread(process))));
}

static object_pipe_t * pipe_object(
		const process_t * const process,
		const object_number_t oid)
{
	return obj_cast_pipe(obj_get_object(process_get_object_table(process), oid));
}

static thread_state_t state_of(object_thread_t * const thread)
{
	thread_state_t state = THREAD_NOT_CREATED;
	obj_get_thread_state(thread, &state);
	return state;
}

static void delete_pipe(
		process_t * const process,
		const object_number_t oid)
{
	kernel_assert("pipe should delete", obj_delete_pipe(pipe_object(process, oid)) == NO_ERROR);
	obj_remove_object(process_get_object_table(process), oid);
}

static void exit_process(
		proc_list_t * const list,
		process_t * const process)
{
	process_thread_exit(process, process_get_main_thread(process));
	process_exit(process);
	proc_delete_proc(list, process);
}

void test_pipe(void)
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
	util_memset(&idle, 0, sizeof(idle));
	idle.parent = &kproc;
	sch->curr_thread = &idle;
	registry_t * const reg = registry_create(pool);

	tinker_meminfo_t meminfo;
	util_memset(&meminfo, 0, sizeof(meminfo));
	meminfo.heap_size = 4096;
	meminfo.stack_size = 4096;
	process_t * receiver = NULL;
	process_t * sender = NULL;
	kernel_assert("receiver should be created",
			proc_create_process(list, "receiver", "task", NULL, 2, &meminfo, 0, NULL, 0, &receiver) == NO_ERROR);
	kernel_assert("sender should be created",
			proc_create_process(list, "sender", "task", NULL, 2, &meminfo, 0, NULL, 0, &sender) == NO_ERROR);
	object_thread_t * const rx_thread = main_thread_object(receiver);
	mem_pages_t * const rx_pages = process_get_kernel_pages(receiver);
	kernel_assert("receiver thread should exist", rx_thread != NULL);

	/* ring buffers: sizes that overflow, are empty or don't fit are rejected */
	object_number_t oid = INVALID_OBJECT_ID;
	kernel_assert("overflowing ring should be rejected",
			obj_create_pipe(reg, receiver, &oid, "huge", PIPE_RECEIVE, 0x40000000u, 4, OBJECT_ACCESS_PUBLIC) == PARAMETERS_OUT_OF_RANGE);
	kernel_assert("empty ring should be rejected",
			obj_create_pipe(reg, receiver, &oid, "none", PIPE_RECEIVE, 8, 0, OBJECT_ACCESS_PUBLIC) == PARAMETERS_OUT_OF_RANGE);
	kernel_assert("ring larger than pipe memory should be rejected",
			obj_create_pipe(reg, receiver, &oid, "large", PIPE_RECEIVE, 4096, 16, OBJECT_ACCESS_PUBLIC) == PARAMETERS_OUT_OF_RANGE);

	/* opening counts each slot's size word: 1024 4-byte messages need two pages, not one */
	object_number_t tx_oid = INVALID_OBJECT_ID;
	object_number_t big_oid = INVALID_OBJECT_ID;
	kernel_assert("sender pipe should be created",
			obj_create_pipe(reg, sender, &tx_oid, "tx", PIPE_SEND, 4, 1, OBJECT_ACCESS_PUBLIC) == NO_ERROR);
	const uint32_t pages_before = mem_pages_used(rx_pages);
	kernel_assert("receiver should open",
			obj_open_pipe(reg, receiver, rx_thread, &big_oid, "tx", PIPE_RECEIVE, 4, 1024) == NO_ERROR);
	kernel_assert("ring should include the size words", mem_pages_used(rx_pages) == pages_before + 2);
	delete_pipe(receiver, big_oid);
	kernel_assert("ring pages should be freed", mem_pages_used(rx_pages) == pages_before);

	/* a sender can't send more than a receiver's slot holds */
	object_number_t rx_oid = INVALID_OBJECT_ID;
	object_number_t send_oid = INVALID_OBJECT_ID;
	kernel_assert("receiver pipe should be created",
			obj_create_pipe(reg, receiver, &rx_oid, "rx", PIPE_RECEIVE, 8, 2, OBJECT_ACCESS_PUBLIC) == NO_ERROR);
	kernel_assert("sender should open",
			obj_open_pipe(reg, sender, main_thread_object(sender), &send_oid, "rx", PIPE_SEND, 8, 2) == NO_ERROR);
	object_pipe_t * const rx = pipe_object(receiver, rx_oid);
	object_pipe_t * const send = pipe_object(sender, send_oid);
	uint8_t message[16];
	util_memset(message, PAYLOAD, sizeof(message));
	kernel_assert("oversized message should be rejected",
			obj_pipe_send_message(send, NULL, PIPE_TX_SEND_ALL, message, 16, false) == PIPE_MESSAGE_TOO_LARGE);
	kernel_assert("nothing should be queued", obj_pipe_get_free_messages(rx) == 2);
	kernel_assert("message should send",
			obj_pipe_send_message(send, NULL, PIPE_TX_SEND_ALL, message, 8, false) == NO_ERROR);
	kernel_assert("one message should be queued", obj_pipe_get_free_messages(rx) == 1);

	/* receiving into a buffer smaller than the message reports its size and copies nothing */
	const mem_t real = mem_pages_alloc(process_get_user_pages(receiver), MMU_PAGE_SIZE);
	const mem_t virt = process_real_to_virt(receiver, real);
	uint8_t * const bytes = (uint8_t*)real;
	const uint32_t * const size = (const uint32_t*)(real + SIZE_OFFSET);
	kernel_assert("receive buffer should be user memory", real != 0 && virt != 0);
	util_memset(bytes, FILL, SIZE_OFFSET);
	kernel_assert("small buffer should be rejected",
			obj_pipe_receive_message(rx, rx_thread, virt, virt + SIZE_OFFSET, 4, false) == PARAMETERS_OUT_OF_RANGE);
	kernel_assert("size should be reported", *size == 8);
	kernel_assert("nothing should be copied", bytes[0] == FILL);
	kernel_assert("message should stay queued", obj_pipe_get_free_messages(rx) == 1);
	kernel_assert("message should be received",
			obj_pipe_receive_message(rx, rx_thread, virt, virt + SIZE_OFFSET, 8, false) == NO_ERROR);
	kernel_assert("message should be copied", bytes[0] == PAYLOAD && bytes[7] == PAYLOAD);
	kernel_assert("only the message should be copied", bytes[8] == FILL);
	kernel_assert("pipe should be empty", obj_pipe_get_free_messages(rx) == 2);

	/* a blocked receiver's buffer size is checked when the message arrives */
	util_memset(bytes, FILL, SIZE_OFFSET);
	kernel_assert("receive should block",
			obj_pipe_receive_message(rx, rx_thread, virt, virt + SIZE_OFFSET, 4, true) == NO_ERROR);
	kernel_assert("receiver should wait", state_of(rx_thread) == THREAD_WAITING);
	kernel_assert("message should send",
			obj_pipe_send_message(send, NULL, PIPE_TX_SEND_ALL, message, 8, false) == NO_ERROR);
	kernel_assert("receiver should be woken", state_of(rx_thread) == THREAD_READY);
	kernel_assert("small blocked buffer should not be overrun", bytes[0] == FILL && bytes[4] == FILL);
	kernel_assert("message should stay queued", obj_pipe_get_free_messages(rx) == 1);
	kernel_assert("message should be received",
			obj_pipe_receive_message(rx, rx_thread, virt, virt + SIZE_OFFSET, 8, false) == NO_ERROR);

	/* a blocked receiver's buffer is checked again: here it's unmapped before the message arrives */
	void * shm_virt = NULL;
	object_number_t shm_oid = INVALID_OBJECT_ID;
	kernel_assert("shm should be created",
			obj_create_shm(reg, receiver, &shm_oid, "shm", MMU_PAGE_SIZE, &shm_virt, OBJECT_ACCESS_PUBLIC) == NO_ERROR);
	uint8_t * const shm_real = (uint8_t*)process_user_range(receiver, (mem_t)shm_virt, MMU_PAGE_SIZE, true);
	kernel_assert("shm should be user memory", shm_real != NULL);
	util_memset(shm_real, FILL, SIZE_OFFSET + sizeof(uint32_t));
	kernel_assert("receive should block",
			obj_pipe_receive_message(rx, rx_thread, (mem_t)shm_virt, (mem_t)shm_virt + SIZE_OFFSET, 8, true) == NO_ERROR);
	kernel_assert("shm should delete",
			obj_delete_shm(obj_cast_shm(obj_get_object(process_get_object_table(receiver), shm_oid))) == NO_ERROR);
	obj_remove_object(process_get_object_table(receiver), shm_oid);
	kernel_assert("message should send",
			obj_pipe_send_message(send, NULL, PIPE_TX_SEND_ALL, message, 8, false) == NO_ERROR);
	kernel_assert("receiver should be woken", state_of(rx_thread) == THREAD_READY);
	kernel_assert("unmapped buffer should not be written", shm_real[0] == FILL && shm_real[SIZE_OFFSET] == FILL);
	kernel_assert("message should stay queued", obj_pipe_get_free_messages(rx) == 1);

	/* deleting a pipe wakes its blocked receiver and its peers forget it */
	kernel_assert("message should be received",
			obj_pipe_receive_message(rx, rx_thread, virt, virt + SIZE_OFFSET, 8, false) == NO_ERROR);
	/* a receiver that exits while blocked must not be woken by a later message */
	kernel_assert("receive should block",
			obj_pipe_receive_message(rx, rx_thread, virt, virt + SIZE_OFFSET, 8, true) == NO_ERROR);
	obj_pipe_thread_exit(rx_thread);
	kernel_assert("message should send",
			obj_pipe_send_message(send, NULL, PIPE_TX_SEND_ALL, message, 8, false) == NO_ERROR);
	kernel_assert("a thread that left the pipe should not be woken", state_of(rx_thread) == THREAD_WAITING);
	obj_set_thread_ready(rx_thread);
	kernel_assert("message should be received",
			obj_pipe_receive_message(rx, rx_thread, virt, virt + SIZE_OFFSET, 8, false) == NO_ERROR);

	/* one send reaches every receiver, and a full receiver is skipped while the others still get it */
	object_number_t first_oid = INVALID_OBJECT_ID;
	object_number_t second_oid = INVALID_OBJECT_ID;
	kernel_assert("first receiver should open",
			obj_open_pipe(reg, receiver, rx_thread, &first_oid, "tx", PIPE_RECEIVE, 4, 1) == NO_ERROR);
	kernel_assert("second receiver should open",
			obj_open_pipe(reg, receiver, rx_thread, &second_oid, "tx", PIPE_RECEIVE, 4, 1) == NO_ERROR);
	object_number_t third_oid = INVALID_OBJECT_ID;
	kernel_assert("third receiver should open",
			obj_open_pipe(reg, receiver, rx_thread, &third_oid, "tx", PIPE_RECEIVE, 4, 1) == NO_ERROR);
	object_pipe_t * const first = pipe_object(receiver, first_oid);
	object_pipe_t * const second = pipe_object(receiver, second_oid);
	object_pipe_t * const third = pipe_object(receiver, third_oid);
	object_pipe_t * const multi_send = pipe_object(sender, tx_oid);
	kernel_assert("message should send to all three",
			obj_pipe_send_message(multi_send, NULL, PIPE_TX_SEND_ALL, message, 4, false) == NO_ERROR);
	kernel_assert("first should have the message", obj_pipe_get_free_messages(first) == 0);
	kernel_assert("second should have the message", obj_pipe_get_free_messages(second) == 0);
	kernel_assert("third should have the message", obj_pipe_get_free_messages(third) == 0);
	kernel_assert("first should drain",
			obj_pipe_receive_message(first, rx_thread, virt, virt + SIZE_OFFSET, 4, false) == NO_ERROR);
	kernel_assert("third should drain",
			obj_pipe_receive_message(third, rx_thread, virt, virt + SIZE_OFFSET, 4, false) == NO_ERROR);
	util_memset(message, PAYLOAD + 1, sizeof(message));
	kernel_assert("a full receiver should block a send to all",
			obj_pipe_send_message(multi_send, NULL, PIPE_TX_SEND_ALL, message, 4, false) == PIPE_RECEIVERS_FULL);
	kernel_assert("a refused send should not reach first", obj_pipe_get_free_messages(first) == 1);
	kernel_assert("a refused send should not reach second", obj_pipe_get_free_messages(second) == 0);
	kernel_assert("a refused send should not reach third", obj_pipe_get_free_messages(third) == 1);
	kernel_assert("send to available should succeed",
			obj_pipe_send_message(multi_send, NULL, PIPE_TX_SEND_AVAILABLE, message, 4, false) == NO_ERROR);
	kernel_assert("first should have the new message", obj_pipe_get_free_messages(first) == 0);
	kernel_assert("second should still be full", obj_pipe_get_free_messages(second) == 0);
	kernel_assert("third should have the new message past the full receiver", obj_pipe_get_free_messages(third) == 0);
	util_memset(bytes, FILL, SIZE_OFFSET);
	kernel_assert("second should be received",
			obj_pipe_receive_message(second, rx_thread, virt, virt + SIZE_OFFSET, 4, false) == NO_ERROR);
	kernel_assert("second should keep its old message", bytes[0] == PAYLOAD);
	kernel_assert("first new message should be received",
			obj_pipe_receive_message(first, rx_thread, virt, virt + SIZE_OFFSET, 4, false) == NO_ERROR);
	kernel_assert("first should hold the new message", bytes[0] == PAYLOAD + 1);
	util_memset(bytes, FILL, SIZE_OFFSET);
	kernel_assert("third new message should be received",
			obj_pipe_receive_message(third, rx_thread, virt, virt + SIZE_OFFSET, 4, false) == NO_ERROR);
	kernel_assert("third should hold the new message", bytes[0] == PAYLOAD + 1);
	delete_pipe(receiver, first_oid);
	delete_pipe(receiver, second_oid);
	delete_pipe(receiver, third_oid);

	kernel_assert("receive should block",
			obj_pipe_receive_message(rx, rx_thread, virt, virt + SIZE_OFFSET, 8, true) == NO_ERROR);
	delete_pipe(receiver, rx_oid);
	kernel_assert("receiver should be woken", state_of(rx_thread) == THREAD_READY);
	kernel_assert("sender should have no receivers left",
			obj_pipe_send_message(send, NULL, PIPE_TX_SEND_ALL, message, 16, false) == NO_ERROR);
	delete_pipe(sender, send_oid);
	delete_pipe(sender, tx_oid);

	mem_pages_free(process_get_user_pages(receiver), real);
	exit_process(list, receiver);
	exit_process(list, sender);
	kernel_assert("processes should be gone", list_size(list->process_list) == 0);
	mem_free(mem_get_default_pool(), pool_mem);
}
