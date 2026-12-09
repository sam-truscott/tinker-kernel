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
#define MESSAGE_SIZE 4
#define ORDER_PEERS 4
#define OBJECT_PROBES 1024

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

static object_pipe_t * open_peer(
		registry_t * const reg,
		process_t * const process,
		const char * const name,
		const tinker_pipe_direction_t direction,
		object_number_t * const oid)
{
	kernel_assert("peer should open",
			obj_open_pipe(reg, process, main_thread_object(process), oid, name, direction, 4, 1) == NO_ERROR);
	return pipe_object(process, *oid);
}

static process_t * split_owner(
		process_t * const receiver,
		process_t * const sender,
		const uint32_t index)
{
	return (index < (MAX_PIPE_PEERS / 2)) ? receiver : sender;
}

/* a ring takes a page of the receiving process's pipe memory, so the readers are split between two processes */
static void open_split_readers(
		registry_t * const reg,
		process_t * const receiver,
		process_t * const sender,
		const char * const name,
		object_number_t * const oids,
		object_pipe_t ** const readers)
{
	for (uint32_t index = 0 ; index < MAX_PIPE_PEERS ; index++)
	{
		readers[index] = open_peer(reg, split_owner(receiver, sender, index), name, PIPE_RECEIVE, &oids[index]);
	}
}

static void delete_split_readers(
		process_t * const receiver,
		process_t * const sender,
		const object_number_t * const oids)
{
	for (uint32_t index = 0 ; index < MAX_PIPE_PEERS ; index++)
	{
		delete_pipe(split_owner(receiver, sender, index), oids[index]);
	}
}

static uint32_t object_count(const process_t * const process)
{
	const object_table_t * const table = process_get_object_table(process);
	uint32_t count = 0;
	for (uint32_t oid = 0 ; oid < OBJECT_PROBES ; oid++)
	{
		count += (obj_get_object(table, (object_number_t)oid) != NULL) ? 1 : 0;
	}
	return count;
}

static void test_peer_limit(
		registry_t * const reg,
		process_t * const receiver,
		process_t * const sender);

static void test_peer_order(
		registry_t * const reg,
		process_t * const receiver,
		process_t * const sender,
		object_thread_t * const rx_thread,
		const mem_t virt,
		const uint8_t * const bytes);

static void test_send_receive_peers(
		registry_t * const reg,
		process_t * const receiver,
		process_t * const sender);

static void test_blocked_sender(
		registry_t * const reg,
		process_t * const receiver,
		process_t * const sender,
		object_thread_t * const rx_thread,
		const mem_t virt,
		const uint8_t * const bytes);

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

	test_peer_limit(reg, receiver, sender);
	test_peer_order(reg, receiver, sender, rx_thread, virt, bytes);
	test_send_receive_peers(reg, receiver, sender);
	test_blocked_sender(reg, receiver, sender, rx_thread, virt, bytes);

	mem_pages_free(process_get_user_pages(receiver), real);
	exit_process(list, receiver);
	exit_process(list, sender);
	kernel_assert("processes should be gone", list_size(list->process_list) == 0);
	mem_free(mem_get_default_pool(), pool_mem);
}

static void test_peer_limit(
		registry_t * const reg,
		process_t * const receiver,
		process_t * const sender)
{
	object_number_t hub_oid = INVALID_OBJECT_ID;
	kernel_assert("hub should be created",
			obj_create_pipe(reg, sender, &hub_oid, "limit-hub", PIPE_SEND, 4, 1, OBJECT_ACCESS_PUBLIC) == NO_ERROR);
	object_pipe_t * const hub = pipe_object(sender, hub_oid);
	object_number_t oids[MAX_PIPE_PEERS];
	object_pipe_t * peers[MAX_PIPE_PEERS];
	open_split_readers(reg, receiver, sender, "limit-hub", oids, peers);
	kernel_assert("every reader should be linked", obj_pipe_get_reader_count(hub) == MAX_PIPE_PEERS);

	mem_pool_info_t * const pool = process_get_mem_pool(receiver);
	mem_pages_t * const pages = process_get_kernel_pages(receiver);
	const mem_t pool_before = mem_get_allocd_size(pool);
	const uint32_t pages_before = mem_pages_used(pages);
	const object_number_t invalid_oid = INVALID_OBJECT_ID;
	object_number_t extra_oid = invalid_oid;
	kernel_assert("one reader too many should be refused",
			obj_open_pipe(reg, receiver, main_thread_object(receiver), &extra_oid, "limit-hub", PIPE_RECEIVE, 4, 1) == PIPE_TOO_MANY_PEERS);
	kernel_assert("a refused open should not return a pipe", extra_oid == invalid_oid);
	kernel_assert("a refused open should leave no pool memory", mem_get_allocd_size(pool) == pool_before);
	kernel_assert("a refused open should leave no ring", mem_pages_used(pages) == pages_before);
	kernel_assert("the hub should keep its readers", obj_pipe_get_reader_count(hub) == MAX_PIPE_PEERS);
	for (uint32_t index = 0 ; index < MAX_PIPE_PEERS ; index++)
	{
		kernel_assert("a reader should still have only the hub", obj_pipe_get_sender_count(peers[index]) == 1);
		kernel_assert("the hub should still be at the same place", obj_pipe_get_reader(hub, index) == peers[index]);
	}

	uint8_t message[4];
	util_memset(message, PAYLOAD, sizeof(message));
	kernel_assert("the hub should still send to all",
			obj_pipe_send_message(hub, NULL, PIPE_TX_SEND_ALL, message, 4, false) == NO_ERROR);
	for (uint32_t index = 0 ; index < MAX_PIPE_PEERS ; index++)
	{
		kernel_assert("every reader should have the message", obj_pipe_get_free_messages(peers[index]) == 0);
	}

	/* a freed place can be used */
	delete_pipe(receiver, oids[0]);
	kernel_assert("a deleted reader should leave the hub", obj_pipe_get_reader_count(hub) == MAX_PIPE_PEERS - 1);
	kernel_assert("an open should fit again",
			obj_open_pipe(reg, receiver, main_thread_object(receiver), &oids[0], "limit-hub", PIPE_RECEIVE, 4, 1) == NO_ERROR);
	kernel_assert("the hub should be full again", obj_pipe_get_reader_count(hub) == MAX_PIPE_PEERS);

	delete_split_readers(receiver, sender, oids);
	kernel_assert("the hub should have no readers left", obj_pipe_get_reader_count(hub) == 0);

	/* the sender side is limited too: it's the receiver whose senders are full here */
	object_number_t sink_oid = INVALID_OBJECT_ID;
	kernel_assert("sink should be created",
			obj_create_pipe(reg, receiver, &sink_oid, "limit-sink", PIPE_RECEIVE, 4, 1, OBJECT_ACCESS_PUBLIC) == NO_ERROR);
	object_pipe_t * const sink = pipe_object(receiver, sink_oid);
	for (uint32_t index = 0 ; index < MAX_PIPE_PEERS ; index++)
	{
		peers[index] = open_peer(reg, sender, "limit-sink", PIPE_SEND, &oids[index]);
	}
	kernel_assert("every sender should be linked", obj_pipe_get_sender_count(sink) == MAX_PIPE_PEERS);
	kernel_assert("one sender too many should be refused",
			obj_open_pipe(reg, sender, main_thread_object(sender), &extra_oid, "limit-sink", PIPE_SEND, 4, 1) == PIPE_TOO_MANY_PEERS);
	kernel_assert("the sink should keep its senders", obj_pipe_get_sender_count(sink) == MAX_PIPE_PEERS);
	for (uint32_t index = 0 ; index < MAX_PIPE_PEERS ; index++)
	{
		kernel_assert("a sender should still have only the sink", obj_pipe_get_reader_count(peers[index]) == 1);
		delete_pipe(sender, oids[index]);
	}
	kernel_assert("the sink should have no senders left", obj_pipe_get_sender_count(sink) == 0);
	delete_pipe(receiver, sink_oid);
	delete_pipe(sender, hub_oid);
}

/* peers stay in the order they linked when one in the middle goes, and the ones left each still get a message */
static void test_peer_order(
		registry_t * const reg,
		process_t * const receiver,
		process_t * const sender,
		object_thread_t * const rx_thread,
		const mem_t virt,
		const uint8_t * const bytes)
{
	object_number_t hub_oid = INVALID_OBJECT_ID;
	kernel_assert("order hub should be created",
			obj_create_pipe(reg, sender, &hub_oid, "order-hub", PIPE_SEND, MESSAGE_SIZE, 1, OBJECT_ACCESS_PUBLIC) == NO_ERROR);
	object_pipe_t * const hub = pipe_object(sender, hub_oid);
	object_number_t oids[ORDER_PEERS];
	object_pipe_t * readers[ORDER_PEERS];
	for (uint32_t index = 0 ; index < ORDER_PEERS ; index++)
	{
		readers[index] = open_peer(reg, receiver, "order-hub", PIPE_RECEIVE, &oids[index]);
		kernel_assert("a reader should be added at the end", obj_pipe_get_reader(hub, index) == readers[index]);
	}
	delete_pipe(receiver, oids[1]);
	kernel_assert("a reader should leave the hub", obj_pipe_get_reader_count(hub) == 3);
	kernel_assert("the first reader should keep its place", obj_pipe_get_reader(hub, 0) == readers[0]);
	kernel_assert("the third reader should move up", obj_pipe_get_reader(hub, 1) == readers[2]);
	kernel_assert("the fourth reader should move up", obj_pipe_get_reader(hub, 2) == readers[3]);

	/* the survivors still all get a message */
	uint8_t message[MESSAGE_SIZE];
	util_memset(message, PAYLOAD + 2, sizeof(message));
	kernel_assert("a send should reach the survivors",
			obj_pipe_send_message(hub, NULL, PIPE_TX_SEND_ALL, message, MESSAGE_SIZE, false) == NO_ERROR);
	kernel_assert("the first survivor should have it", obj_pipe_get_free_messages(readers[0]) == 0);
	kernel_assert("the third should have it", obj_pipe_get_free_messages(readers[2]) == 0);
	kernel_assert("the fourth should have it", obj_pipe_get_free_messages(readers[3]) == 0);
	object_pipe_t * const survivors[ORDER_PEERS - 1] = { readers[0], readers[2], readers[3] };
	for (uint32_t index = 0 ; index < ORDER_PEERS - 1 ; index++)
	{
		kernel_assert("a survivor should read its message",
				obj_pipe_receive_message(survivors[index], rx_thread, virt, virt + SIZE_OFFSET, MESSAGE_SIZE, false) == NO_ERROR);
		kernel_assert("a survivor should read what was sent", bytes[0] == PAYLOAD + 2);
	}
	delete_pipe(receiver, oids[0]);
	delete_pipe(receiver, oids[2]);
	delete_pipe(receiver, oids[3]);
	kernel_assert("the hub should have no readers left", obj_pipe_get_reader_count(hub) == 0);

	/* the same for the senders a receiver has, and a deleted sender goes from its receiver */
	object_number_t sink_oid = INVALID_OBJECT_ID;
	kernel_assert("order sink should be created",
			obj_create_pipe(reg, receiver, &sink_oid, "order-sink", PIPE_RECEIVE, MESSAGE_SIZE, 1, OBJECT_ACCESS_PUBLIC) == NO_ERROR);
	object_pipe_t * const sink = pipe_object(receiver, sink_oid);
	object_pipe_t * senders[ORDER_PEERS];
	for (uint32_t index = 0 ; index < ORDER_PEERS ; index++)
	{
		senders[index] = open_peer(reg, sender, "order-sink", PIPE_SEND, &oids[index]);
		kernel_assert("a sender should be added at the end", obj_pipe_get_sender(sink, index) == senders[index]);
	}
	delete_pipe(sender, oids[1]);
	kernel_assert("a sender should leave the sink", obj_pipe_get_sender_count(sink) == 3);
	kernel_assert("the first sender should keep its place", obj_pipe_get_sender(sink, 0) == senders[0]);
	kernel_assert("the third sender should move up", obj_pipe_get_sender(sink, 1) == senders[2]);
	kernel_assert("the fourth sender should move up", obj_pipe_get_sender(sink, 2) == senders[3]);
	delete_pipe(receiver, sink_oid);
	kernel_assert("a deleted sink should leave the first sender", obj_pipe_get_reader_count(senders[0]) == 0);
	kernel_assert("a deleted sink should leave the third sender", obj_pipe_get_reader_count(senders[2]) == 0);
	kernel_assert("a deleted sink should leave the fourth sender", obj_pipe_get_reader_count(senders[3]) == 0);
	delete_pipe(sender, oids[0]);
	delete_pipe(sender, oids[2]);
	delete_pipe(sender, oids[3]);
	delete_pipe(sender, hub_oid);
}

/* a send-receive pipe is linked both ways at once: if one way is full nothing at all is linked */
static void test_send_receive_peers(
		registry_t * const reg,
		process_t * const receiver,
		process_t * const sender)
{
	object_number_t hub_oid = INVALID_OBJECT_ID;
	kernel_assert("send-receive hub should be created",
			obj_create_pipe(reg, sender, &hub_oid, "sr-hub", PIPE_SEND_RECEIVE, MESSAGE_SIZE, 1, OBJECT_ACCESS_PUBLIC) == NO_ERROR);
	object_pipe_t * const hub = pipe_object(sender, hub_oid);
	object_number_t oids[MAX_PIPE_PEERS];
	object_pipe_t * peers[MAX_PIPE_PEERS];
	open_split_readers(reg, receiver, sender, "sr-hub", oids, peers);
	kernel_assert("the hub should send to every peer", obj_pipe_get_reader_count(hub) == MAX_PIPE_PEERS);
	kernel_assert("the hub should have no senders", obj_pipe_get_sender_count(hub) == 0);

	mem_pool_info_t * const pool = process_get_mem_pool(receiver);
	mem_pages_t * const pages = process_get_kernel_pages(receiver);
	const mem_t pool_before = mem_get_allocd_size(pool);
	const uint32_t pages_before = mem_pages_used(pages);
	const uint32_t objects_before = object_count(receiver);
	object_number_t extra_oid = INVALID_OBJECT_ID;
	kernel_assert("a send-receive open should be refused when it can't send both ways",
			obj_open_pipe(reg, receiver, main_thread_object(receiver), &extra_oid, "sr-hub", PIPE_SEND_RECEIVE, MESSAGE_SIZE, 1)
			== PIPE_TOO_MANY_PEERS);
	kernel_assert("the hub should still have all its readers", obj_pipe_get_reader_count(hub) == MAX_PIPE_PEERS);
	kernel_assert("the hub should still have no senders", obj_pipe_get_sender_count(hub) == 0);
	kernel_assert("a refused open should leave no pool memory", mem_get_allocd_size(pool) == pool_before);
	kernel_assert("a refused open should leave no ring", mem_pages_used(pages) == pages_before);
	kernel_assert("a refused open should leave no object", object_count(receiver) == objects_before);
	for (uint32_t index = 0 ; index < MAX_PIPE_PEERS ; index++)
	{
		kernel_assert("a peer should still have only the hub", obj_pipe_get_sender_count(peers[index]) == 1);
	}
	delete_split_readers(receiver, sender, oids);
	delete_pipe(sender, hub_oid);

	/* the other way: the hub has room to send but no room for another sender */
	object_number_t full_oid = INVALID_OBJECT_ID;
	kernel_assert("send-receive full hub should be created",
			obj_create_pipe(reg, sender, &full_oid, "sr-full", PIPE_SEND_RECEIVE, MESSAGE_SIZE, 1, OBJECT_ACCESS_PUBLIC) == NO_ERROR);
	object_pipe_t * const full_hub = pipe_object(sender, full_oid);
	for (uint32_t index = 0 ; index < MAX_PIPE_PEERS ; index++)
	{
		peers[index] = open_peer(reg, receiver, "sr-full", PIPE_SEND, &oids[index]);
	}
	kernel_assert("the full hub should receive from every peer", obj_pipe_get_sender_count(full_hub) == MAX_PIPE_PEERS);
	kernel_assert("the full hub should have no readers", obj_pipe_get_reader_count(full_hub) == 0);
	const mem_t full_pool_before = mem_get_allocd_size(pool);
	const uint32_t full_pages_before = mem_pages_used(pages);
	const uint32_t full_objects_before = object_count(receiver);
	extra_oid = INVALID_OBJECT_ID;
	kernel_assert("a send-receive open should be refused when the hub's senders are full",
			obj_open_pipe(reg, receiver, main_thread_object(receiver), &extra_oid, "sr-full", PIPE_SEND_RECEIVE, MESSAGE_SIZE, 1)
			== PIPE_TOO_MANY_PEERS);
	kernel_assert("the full hub should still have all its senders", obj_pipe_get_sender_count(full_hub) == MAX_PIPE_PEERS);
	kernel_assert("the full hub should still have no readers", obj_pipe_get_reader_count(full_hub) == 0);
	kernel_assert("a refused full open should leave no pool memory", mem_get_allocd_size(pool) == full_pool_before);
	kernel_assert("a refused full open should leave no ring", mem_pages_used(pages) == full_pages_before);
	kernel_assert("a refused full open should leave no object", object_count(receiver) == full_objects_before);
	for (uint32_t index = 0 ; index < MAX_PIPE_PEERS ; index++)
	{
		kernel_assert("a sending peer should still have only the hub", obj_pipe_get_reader_count(peers[index]) == 1);
		kernel_assert("a sending peer should have no senders", obj_pipe_get_sender_count(peers[index]) == 0);
		delete_pipe(receiver, oids[index]);
	}
	delete_pipe(sender, full_oid);

	/* deleting either end of a pair clears both of its arrays on the other */
	object_number_t first_oid = INVALID_OBJECT_ID;
	object_number_t second_oid = INVALID_OBJECT_ID;
	kernel_assert("first pipe should be created",
			obj_create_pipe(reg, sender, &first_oid, "sr-first", PIPE_SEND_RECEIVE, MESSAGE_SIZE, 1, OBJECT_ACCESS_PUBLIC) == NO_ERROR);
	object_pipe_t * const first = pipe_object(sender, first_oid);
	object_pipe_t * const second = open_peer(reg, receiver, "sr-first", PIPE_SEND_RECEIVE, &second_oid);
	kernel_assert("the first should send to the second", obj_pipe_get_reader(first, 0) == second);
	kernel_assert("the first should receive from the second", obj_pipe_get_sender(first, 0) == second);
	kernel_assert("the first should have one reader", obj_pipe_get_reader_count(first) == 1);
	kernel_assert("the first should have one sender", obj_pipe_get_sender_count(first) == 1);
	kernel_assert("the second should send to the first", obj_pipe_get_reader(second, 0) == first);
	kernel_assert("the second should receive from the first", obj_pipe_get_sender(second, 0) == first);
	kernel_assert("the second should have one reader", obj_pipe_get_reader_count(second) == 1);
	kernel_assert("the second should have one sender", obj_pipe_get_sender_count(second) == 1);
	delete_pipe(receiver, second_oid);
	kernel_assert("the first should have no readers left", obj_pipe_get_reader_count(first) == 0);
	kernel_assert("the first should have no senders left", obj_pipe_get_sender_count(first) == 0);
	object_number_t third_oid = INVALID_OBJECT_ID;
	object_pipe_t * const third = open_peer(reg, receiver, "sr-first", PIPE_SEND_RECEIVE, &third_oid);
	delete_pipe(sender, first_oid);
	kernel_assert("the third should have no readers left", obj_pipe_get_reader_count(third) == 0);
	kernel_assert("the third should have no senders left", obj_pipe_get_sender_count(third) == 0);
	delete_pipe(receiver, third_oid);
}

/* the receiver already has the sender in its senders, so blocking a sender takes no memory */
static void test_blocked_sender(
		registry_t * const reg,
		process_t * const receiver,
		process_t * const sender,
		object_thread_t * const rx_thread,
		const mem_t virt,
		const uint8_t * const bytes)
{
	object_number_t rx_oid = INVALID_OBJECT_ID;
	object_number_t tx_oid = INVALID_OBJECT_ID;
	kernel_assert("blocking receiver should be created",
			obj_create_pipe(reg, receiver, &rx_oid, "block-rx", PIPE_RECEIVE, 4, 1, OBJECT_ACCESS_PUBLIC) == NO_ERROR);
	object_pipe_t * const rx = pipe_object(receiver, rx_oid);
	object_pipe_t * const tx = open_peer(reg, sender, "block-rx", PIPE_SEND, &tx_oid);
	object_thread_t * const tx_thread = main_thread_object(sender);
	uint8_t message[4];
	util_memset(message, PAYLOAD, sizeof(message));
	kernel_assert("the first message should send",
			obj_pipe_send_message(tx, tx_thread, PIPE_TX_SEND_ALL, message, 4, true) == NO_ERROR);
	kernel_assert("the receiver should be full", obj_pipe_get_free_messages(rx) == 0);

	const mem_t receiver_before = mem_get_allocd_size(process_get_mem_pool(receiver));
	const mem_t sender_before = mem_get_allocd_size(process_get_mem_pool(sender));
	kernel_assert("a send to a full receiver should block",
			obj_pipe_send_message(tx, tx_thread, PIPE_TX_SEND_ALL, message, 4, true) == BLOCKED_RETRY);
	kernel_assert("the sender should wait", state_of(tx_thread) == THREAD_WAITING);
	kernel_assert("blocking should not allocate from the receiver's pool",
			mem_get_allocd_size(process_get_mem_pool(receiver)) == receiver_before);
	kernel_assert("blocking should not allocate from the sender's pool",
			mem_get_allocd_size(process_get_mem_pool(sender)) == sender_before);
	kernel_assert("the sender should still be linked once", obj_pipe_get_sender_count(rx) == 1);

	kernel_assert("the receiver should read",
			obj_pipe_receive_message(rx, rx_thread, virt, virt + SIZE_OFFSET, 4, false) == NO_ERROR);
	kernel_assert("reading should wake the blocked sender", state_of(tx_thread) == THREAD_READY);
	util_memset(message, PAYLOAD + 1, sizeof(message));
	kernel_assert("the sender should be able to retry",
			obj_pipe_send_message(tx, tx_thread, PIPE_TX_SEND_ALL, message, 4, true) == NO_ERROR);
	kernel_assert("the retry should be delivered", obj_pipe_get_free_messages(rx) == 0);
	kernel_assert("the retried message should be read",
			obj_pipe_receive_message(rx, rx_thread, virt, virt + SIZE_OFFSET, 4, false) == NO_ERROR);
	kernel_assert("the retried message should be what was sent", bytes[0] == PAYLOAD + 1);
	kernel_assert("a retry should leave the receiver empty", obj_pipe_get_free_messages(rx) == 1);
	kernel_assert("the receiver should fill again",
			obj_pipe_send_message(tx, tx_thread, PIPE_TX_SEND_ALL, message, 4, true) == NO_ERROR);

	/* a blocked sender is woken if the receiver goes away instead */
	kernel_assert("the receiver is full again", obj_pipe_get_free_messages(rx) == 0);
	kernel_assert("the sender should block again",
			obj_pipe_send_message(tx, tx_thread, PIPE_TX_SEND_ALL, message, 4, true) == BLOCKED_RETRY);
	delete_pipe(receiver, rx_oid);
	kernel_assert("deleting the receiver should wake the sender", state_of(tx_thread) == THREAD_READY);
	kernel_assert("the sender should have no readers left", obj_pipe_get_reader_count(tx) == 0);
	delete_pipe(sender, tx_oid);
}
