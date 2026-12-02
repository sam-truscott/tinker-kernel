/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#include "objects/obj_pipe.h"

#include "config.h"
#include "tgt_types.h"
#include "tgt.h"
#include "objects/object_private.h"
#include "process/thread.h"
#include "utils/util_strlen.h"
#include "utils/util_memcpy.h"
#include "utils/util_memset.h"
#include "utils/collections/unbounded_list.h"
#include "console/print_out.h"

/* the receiver's buffers are virtual so they can be checked again when a message arrives */
typedef struct rx_blocked
{
	object_thread_t * blocked_owner;
	process_t * process;
	mem_t message;
	mem_t message_size;
	uint32_t max_size;
} rx_blocked_t;

typedef struct rx_data
{
	uint32_t free_messages;
	uint32_t total_messages;
	uint32_t read_msg_position;
	uint32_t write_msg_position;
	uint32_t message_size;
	rx_blocked_t blocked_info;
	uint8_t * read_msg_ptr;
	uint8_t * write_msg_ptr;
	list_t * senders;
} rx_data_t;

typedef struct tx_data
{
	object_thread_t * sending_thread;
	list_t * readers;
} tx_data_t;

typedef struct object_pipe_t
{
	object_internal_t object;
	tinker_pipe_direction_t direction;
	mem_pool_info_t * pool;
	mem_pages_t * pages;
	uint8_t * memory;
	rx_data_t rx_data;
	tx_data_t tx_data;
	registry_t * reg;
	const process_t * process;
	char name[MAX_SHARED_OBJECT_NAME_LENGTH];
} object_pipe_internal_t;

static return_t obj_pipe_received_message(object_pipe_t * const pipe);

static return_t pipe_alloc_buffer(
		process_t * const process,
		const uint32_t message_size,
		const uint32_t messages,
		uint8_t ** const memory);

static bool_t pipe_fits_readers(
		const object_pipe_t * const pipe,
		const uint32_t message_size);

static return_t pipe_copy_to_user(
		const object_pipe_t * const pipe,
		const process_t * const process,
		const mem_t message,
		const mem_t message_size,
		const uint32_t max_size);

static void pipe_unlink(object_pipe_t * const pipe);

object_pipe_t * obj_cast_pipe(void * const o)
{
	object_pipe_t * result = NULL;
	if (o)
	{
		const object_pipe_t * const tmp = (const object_pipe_t*)o;
		if (tmp->object.type == PIPE_OBJ)
		{
			result = (object_pipe_t*)tmp;
		}
	}
	return result;
}

object_number_t obj_pipe_get_oid
	(const object_pipe_t * const o)
{
	object_number_t oid = INVALID_OBJECT_ID;
	if (o)
	{
		oid = o->object.object_number;
	}
	return oid;
}

static bool_t pipe_can_receive(
		const object_pipe_t * const pipe,
		const uint32_t message_size)
{
	return pipe
			&& ((pipe->direction == PIPE_RECEIVE || pipe->direction == PIPE_SEND_RECEIVE)
			&& pipe->rx_data.free_messages > 0
			&& message_size <= pipe->rx_data.message_size);
}

static uint32_t align(uint32_t a, uint32_t b)
{
	uint32_t aligned_size;
	if (a % b == 0)
	{
		aligned_size = a;
	}
	else
	{
		aligned_size = a + (b - (a % b));
	}
	return aligned_size;
}

/* each slot holds the message's size then the message */
static uint32_t pipe_slot_size(const uint32_t message_size)
{
	return align(message_size, sizeof(uint32_t)) + sizeof(uint32_t);
}

/* whole pages for the ring, or 0 if it's empty or larger than a process's pipe memory */
static mem_t pipe_buffer_size(
		const uint32_t message_size,
		const uint32_t messages)
{
	if (message_size == 0 || messages == 0 || message_size > PROCESS_PIPE_MEMORY)
	{
		return 0;
	}
	const uint64_t total = (uint64_t)pipe_slot_size(message_size) * messages;
	return (total > PROCESS_PIPE_MEMORY) ? 0 : (mem_t)((total + (MMU_PAGE_SIZE - 1)) & ~(uint64_t)(MMU_PAGE_SIZE - 1));
}

/* a pipe is added to a peer's list at most once, but the bound makes sure this ends */
static void pipe_list_remove_all(
		list_t * const list,
		object_pipe_t * const pipe)
{
	const uint32_t count = list_size(list);
	bool_t removed = true;
	for (uint32_t pass = 0 ; pass < count && removed ; pass++)
	{
		removed = list_remove_item(list, pipe);
	}
}

/* wakes a blocked thread and sets the result its system call returns */
static void pipe_wake(
		object_thread_t * const thread,
		const return_t result)
{
	thread_set_syscall_return(obj_get_thread(thread), result);
	obj_set_thread_ready(thread);
}

/* lets a sender blocked on a full receiver retry; it no longer refers to its thread either way */
static void pipe_notify_sender(object_pipe_t * const sender)
{
	object_thread_t * const thread = sender->tx_data.sending_thread;
	sender->tx_data.sending_thread = NULL;
	if (obj_thread_is_waiting_on(thread, (object_t*)sender))
	{
		obj_set_thread_ready(thread);
	}
}

static void pipe_receive_message(
		object_pipe_t * const receiver,
		const void * message,
		const uint32_t message_size)
{
	if (!pipe_can_receive(receiver, message_size))
	{
		return;
	}
	if (is_debug_enabled(PIPE))
	{
		debug_print(PIPE, "PipeW: Writing size (%d) to %x and data to %x\n",
				message_size,
				receiver->rx_data.write_msg_ptr,
				receiver->rx_data.write_msg_ptr+sizeof(uint32_t));
	}
	// copy the message size over
	util_memcpy(receiver->rx_data.write_msg_ptr, &message_size, sizeof(uint32_t));
	// copy the the payload over (bytes, not 32)
	util_memcpy(receiver->rx_data.write_msg_ptr+sizeof(uint32_t), message, message_size);
	// ring buffer; if at the end, return to home
	if ((receiver->rx_data.write_msg_position + 1) == receiver->rx_data.total_messages)
	{
		receiver->rx_data.write_msg_position = 0;
		receiver->rx_data.write_msg_ptr = receiver->memory;
	}
	else
	{
		receiver->rx_data.write_msg_position++;
		receiver->rx_data.write_msg_ptr += pipe_slot_size(receiver->rx_data.message_size);
	}
#if defined (KERNEL_DEBUGGING)
	const uint32_t old_free = receiver->rx_data.free_messages;
#endif
	receiver->rx_data.free_messages--;
	if (is_debug_enabled(PIPE_TRACE))
	{
		debug_print(PIPE_TRACE, "PipeW: Receiver has %d -> %d free messages\n", old_free, receiver->rx_data.free_messages);
		debug_print(PIPE_TRACE, "PipeW: Receiver has thread %x blocking on %x\n",
			(receiver->rx_data.blocked_info.blocked_owner),
			receiver);
	}
	if (obj_thread_is_waiting_on(receiver->rx_data.blocked_info.blocked_owner, (object_t*)receiver))
	{
		debug_prints(PIPE_TRACE, "PipeW: Blocked owner - resuming them\n");
		/* the buffer was empty, so this is the oldest message */
		const rx_blocked_t blocked = receiver->rx_data.blocked_info;
		util_memset(&receiver->rx_data.blocked_info, 0, sizeof(rx_blocked_t));
		const return_t result = pipe_copy_to_user(
				receiver,
				blocked.process,
				blocked.message,
				blocked.message_size,
				blocked.max_size);
		if (result == NO_ERROR)
		{
			obj_pipe_received_message(receiver);
		}
		pipe_wake(blocked.blocked_owner, result);
	}
}

static inline bool_t pipe_is_receiver(const object_pipe_t * const pipe)
{
	return ((pipe->direction == PIPE_RECEIVE) || (pipe->direction == PIPE_SEND_RECEIVE));
}

static inline bool_t pipe_is_sender(const object_pipe_t * const pipe)
{
	return ((pipe->direction == PIPE_SEND) || (pipe->direction == PIPE_SEND_RECEIVE));
}

static bool_t pipe_can_send_to_all(
		const object_pipe_t * const pipe,
		const uint32_t message_size,
		const bool_t blocking)
{
	bool_t can_send_all = true;
	const uint32_t count = list_size(pipe->tx_data.readers);
	for (uint32_t index = 0 ; index < count ; index++)
	{
		object_pipe_t * receiver = NULL;
		if (list_get(pipe->tx_data.readers, index, &receiver)
				&& receiver
				&& !pipe_can_receive(receiver, message_size))
		{
			can_send_all = false;
			/* the receiver notifies its senders when it has space */
			if (blocking && !list_contains(receiver->rx_data.senders, (object_pipe_t*)pipe))
			{
				list_add(receiver->rx_data.senders, (object_pipe_t*)pipe);
			}
		}
	}
	// if there's no one to send to then in pub/sub we're good
	return can_send_all;
}

return_t obj_create_pipe(
		registry_t * const reg,
		process_t * const process,
		object_number_t * objectno,
		const char * const name,
		const tinker_pipe_direction_t direction,
		const uint32_t message_size,
		const uint32_t messages)
{
	object_pipe_t * no = NULL;
	return_t result = NO_ERROR;

	debug_print(PIPE_TRACE, "PipeC: Creating pipe named %s direction %d\n", name, direction);

	if (process && objectno)
	{
		*objectno = INVALID_OBJECT_ID;
		object_table_t * const table = process_get_object_table(process);
		if (table)
		{
			mem_pool_info_t * const pool = process_get_mem_pool(process);
			uint8_t * memory = NULL;
			list_t * tx_queue = NULL;
			list_t * rx_queue = NULL;
			switch (direction)
			{
			default:
			case PIPE_DIRECTION_UNKNOWN:
				result = PARAMETERS_INVALID;
				break;
			case PIPE_SEND_RECEIVE:
				tx_queue = list_create(pool);
				if (!tx_queue)
				{
					result = OUT_OF_MEMORY;
				}
				// fall through
			case PIPE_RECEIVE:
				if (result == NO_ERROR && (message_size % 4) != 0)
				{
					result = PIPE_MESSAGE_SIZE_NOT_ALIGNED;
				}
				if (result == NO_ERROR)
				{
					result = pipe_alloc_buffer(process, message_size, messages, &memory);
					debug_print(PIPE_TRACE, "PipeC: Memory at %x\n", memory);
				}
				if (result == NO_ERROR)
				{
					rx_queue = list_create(pool);
					if (!rx_queue)
					{
						result = OUT_OF_MEMORY;
					}
				}
				break;
			case PIPE_SEND:
				tx_queue = list_create(pool);
				if (!tx_queue)
				{
					result = OUT_OF_MEMORY;
				}
				break;
			}
			if (result == NO_ERROR)
			{
				no = (object_pipe_t*)mem_alloc(pool, sizeof(object_pipe_t));
				debug_print(PIPE_TRACE, "PipeC: Creating pipe at %x\n", no);
				object_number_t objno;
				result = obj_add_object(table, (object_t*)no, &objno);
				if (result == NO_ERROR)
				{
					*objectno = objno;
					obj_initialise_object(&no->object, objno, PIPE_OBJ);
					no->direction = direction;
					no->pool = pool;
					no->pages = process_get_kernel_pages(process);
					no->memory = memory;
					no->reg = reg;
					no->process = process;
					no->tx_data.readers = rx_queue;
					no->rx_data.senders = tx_queue;
					util_memset(no->name, 0, MAX_SHARED_OBJECT_NAME_LENGTH);
					util_memcpy(no->name, name, util_strlen(name, MAX_SHARED_OBJECT_NAME_LENGTH));
					const rx_data_t rx_data = {
							.senders = rx_queue,
							.free_messages = messages,
							.total_messages = messages,
							.message_size = message_size,
							.read_msg_position = 0,
							.write_msg_position = 0,
							.read_msg_ptr = no->memory,
							.write_msg_ptr = no->memory};
					const tx_data_t tx_data = {
							.readers = tx_queue,
							.sending_thread = NULL};
					no->rx_data = rx_data;
					no->tx_data = tx_data;
					// register it - create
					result = regsitery_add(reg, name, process, no->object.object_number);
				}
				else
				{
					mem_free(pool, no);
				}
			}
		}
		else
		{
			result = PARAMETERS_OUT_OF_RANGE;
		}
	}
	else
	{
		result = PARAMETERS_NULL;
	}

	return result;
}

return_t obj_open_pipe(
		registry_t * const reg,
		process_t * const process,
		object_thread_t * const thread,
		object_number_t * objectno,
		const char * const name,
		const tinker_pipe_direction_t direction,
		const uint32_t message_size,
		const uint32_t messages)
{
	object_pipe_t * no = NULL;
	return_t result;

	debug_print(PIPE_TRACE, "PipeO: Opening pipe %s direction %d\n", name, direction);

	process_t * other_proc = NULL;
	object_pipe_t * other_pipe = NULL;
	object_number_t other_pipe_no = INVALID_OBJECT_ID;
	result = registry_get(reg, name, &other_proc, &other_pipe_no);
	// check that the pipe is in the registry
	if (result == NO_ERROR)
	{
		const object_table_t * const table = process_get_object_table(other_proc);
		object_t * const other_obj = obj_get_object(table, other_pipe_no);
		other_pipe = obj_cast_pipe(other_obj);

		if (other_obj)
		{
			// check that the named object actually is a pipe
			if (other_pipe)
			{
				debug_print(PIPE_TRACE, "PipeO: Opening pipe %s other pipe at %x direction is %d\n", name, other_pipe, other_pipe->direction);
				// we have a pipe! check that the direction is correct
				switch (direction)
				{
				default:
				case PIPE_DIRECTION_UNKNOWN:
					result = PARAMETERS_INVALID;
					break;
				case PIPE_SEND:
					if (!pipe_is_receiver(other_pipe))
					{
						result = PIPE_POLARITY_WRONG;
					}
					break;
				case PIPE_RECEIVE:
					if (!pipe_is_sender(other_pipe))
					{
						result = PIPE_POLARITY_WRONG;
					}
					break;
				case PIPE_SEND_RECEIVE:
					if (!(pipe_is_receiver(other_pipe) || pipe_is_sender(other_pipe)))
					{
						result = PIPE_POLARITY_WRONG;
					}
					break;
				}
			}
			else
			{
				result = WRONG_OBJ_TYPE;
			}
		}
		else
		{
			result = INVALID_OBJECT;
		}
	}
	else
	{
		registry_wait_for(reg, thread, name);
		result = BLOCKED_RETRY;
	}
	debug_print(PIPE_TRACE, "PipeO: Open direction check result %d\n", result);
	if (result == NO_ERROR)
	{
		if (process && objectno)
		{
			object_table_t * const table = process_get_object_table(process);
			if (table)
			{
				mem_pool_info_t * const pool = process_get_mem_pool(process);
				uint8_t * memory = NULL;
				list_t * tx_queue = NULL;
				list_t * rx_queue = NULL;
				switch (direction)
				{
				default:
				case PIPE_DIRECTION_UNKNOWN:
					result = PARAMETERS_INVALID;
					break;
				case PIPE_SEND_RECEIVE:
					tx_queue = list_create(pool);
					if (!tx_queue)
					{
						result = OUT_OF_MEMORY;
					}
					// fall through
				case PIPE_RECEIVE:
					if (result == NO_ERROR)
					{
						result = pipe_alloc_buffer(process, message_size, messages, &memory);
						debug_print(PIPE_TRACE, "PipeO: Memory at %x\n", memory);
					}
					if (result == NO_ERROR)
					{
						rx_queue = list_create(pool);
						if (!rx_queue)
						{
							result = OUT_OF_MEMORY;
						}
					}
					break;
				case PIPE_SEND:
					tx_queue = list_create(pool);
					if (!tx_queue)
					{
						result = OUT_OF_MEMORY;
					}
					break;
				}
				debug_print(PIPE_TRACE, "PipeO: Open setup result %d\n", result);
				if (result == NO_ERROR)
				{
					no = (object_pipe_t*)mem_alloc(pool, sizeof(object_pipe_t));
					object_number_t objno;
					result = obj_add_object(table, (object_t*)no, &objno);
					if (result == NO_ERROR)
					{
						*objectno = objno;
						obj_initialise_object(&no->object, objno, PIPE_OBJ);
						no->direction = direction;
						no->pool = pool;
						no->pages = process_get_kernel_pages(process);
						no->memory = memory;
						util_memset(no->name, 0, MAX_SHARED_OBJECT_NAME_LENGTH);
						util_memcpy(no->name, name, util_strlen(name, MAX_SHARED_OBJECT_NAME_LENGTH));
						const rx_data_t rx_data = {
								.senders = rx_queue,
								.free_messages = messages,
								.total_messages = messages,
								.message_size = message_size,
								.read_msg_position = 0,
								.write_msg_position = 0,
								.read_msg_ptr = no->memory,
								.write_msg_ptr = no->memory};
						const tx_data_t tx_data = {
								.readers = tx_queue,
								.sending_thread = NULL};
						no->rx_data = rx_data;
						no->tx_data = tx_data;
						no->reg = reg;
						no->process = process;
						switch(direction)
						{
						case PIPE_SEND:
							list_add(other_pipe->rx_data.senders, no);
							list_add(no->tx_data.readers, other_pipe);
							break;
						case PIPE_SEND_RECEIVE:
							list_add(other_pipe->tx_data.readers, no);
							list_add(other_pipe->rx_data.senders, no);
							list_add(no->tx_data.readers, other_pipe);
							list_add(no->rx_data.senders, other_pipe);
							break;
						case PIPE_RECEIVE:
							list_add(other_pipe->tx_data.readers, no);
							list_add(no->rx_data.senders, other_pipe);
							break;
						case PIPE_DIRECTION_UNKNOWN:
						default:
							break;
						}
					}
					else
					{
						debug_prints(PIPE_TRACE, "PipeO: Failed to add the pipe to the object table\n");
						mem_free(pool, no);
					}
				}
			}
			else
			{
				result = PARAMETERS_OUT_OF_RANGE;
			}
		}
		else
		{
			result = PARAMETERS_NULL;
		}
	}

	return result;
}

return_t obj_delete_pipe(object_pipe_t * const pipe)
{
	return_t result = NO_ERROR;

	if (pipe)
	{
		pipe_unlink(pipe);
		registry_remove(pipe->reg, pipe->name, pipe->process, pipe->object.object_number);
		list_delete(pipe->tx_data.readers);
		list_delete(pipe->rx_data.senders);
		mem_pages_free(pipe->pages, (mem_t)pipe->memory);
		mem_free(pipe->pool, pipe);
	}
	else
	{
		result = INVALID_OBJECT;
	}

	return result;
}

return_t obj_pipe_send_message(
		object_pipe_t * const pipe,
		object_thread_t * const thread,
		const tinker_pipe_send_kind_t send_kind,
		void * const message,
		const uint32_t message_size,
		const bool_t block)
{
	return_t result = NO_ERROR;

	debug_print(PIPE_TRACE, "PipeW: Sending %d bytes to pipe %x\n", message_size, pipe);
	if (pipe)
	{
		debug_print(PIPE_TRACE, "PipeW: Direction %d\n", pipe->direction);
		if (pipe->direction == PIPE_SEND || pipe->direction == PIPE_SEND_RECEIVE)
		{
			if (!pipe_fits_readers(pipe, message_size))
			{
				result = PIPE_MESSAGE_TOO_LARGE;
			}
			else if (send_kind == PIPE_TX_SEND_ALL && !pipe_can_send_to_all(pipe, message_size, block))
			{
				debug_prints(PIPE_TRACE, "PipeW: Can't send to all receivers\n");
				// we can't send to everyone
				if (block)
				{
					pipe->tx_data.sending_thread = thread;
					debug_print(PIPE_TRACE, "PipeW: Thread %x blocking on pipe %x\n", thread, pipe);
					obj_set_thread_waiting(thread, (object_t*)pipe);
					result = BLOCKED_RETRY;
					// TODO need to block in kernel mode
				}
				else
				{
					result = PIPE_RECEIVERS_FULL;
				}
			}
		}
		else
		{
			result = PIPE_POLARITY_WRONG;
		}
	}
	else
	{
		result = INVALID_OBJECT;
	}

	if (result == NO_ERROR)
	{
		list_it_t * it = list_it_create(pipe->tx_data.readers);
		object_pipe_t * receiver = NULL;

		const bool_t has_any_receivers = list_it_get(it, &receiver);
		if (has_any_receivers)
		{
			debug_prints(PIPE_TRACE, "PipeW: There are receivers waiting\n");
			while (receiver)
			{
				/* skips receivers that are full */
				pipe_receive_message(receiver, message, message_size);
				list_it_next(it, &receiver);
			}
		}

		list_it_delete(it);
	}

	return result;
}

return_t obj_pipe_receive_message(
		object_pipe_t * const pipe,
		object_thread_t * const thread,
		const mem_t message,
		const mem_t message_size,
		const uint32_t max_size,
		const bool_t block)
{
	process_t * const process = thread_get_parent(obj_get_thread(thread));
	if (!pipe)
	{
		return INVALID_OBJECT;
	}
	if (!process)
	{
		return PARAMETERS_INVALID;
	}
	if (!pipe_is_receiver(pipe))
	{
		return PIPE_POLARITY_WRONG;
	}
	debug_print(PIPE_TRACE, "PipeR: %d free, %d total\n", pipe->rx_data.free_messages, pipe->rx_data.total_messages);
	if (pipe->rx_data.free_messages < pipe->rx_data.total_messages)
	{
		const return_t result = pipe_copy_to_user(pipe, process, message, message_size, max_size);
		if (result == NO_ERROR)
		{
			obj_pipe_received_message(pipe);
		}
		return result;
	}
	if (!block)
	{
		return PIPE_EMPTY;
	}
	debug_print(PIPE_TRACE, "PipeR: Thread %x blocking on pipe %x\n", thread, pipe);
	obj_set_thread_waiting(thread, (object_t*)pipe);
	const rx_blocked_t blocked = {
			.blocked_owner = thread,
			.process = process,
			.message = message,
			.message_size = message_size,
			.max_size = max_size};
	pipe->rx_data.blocked_info = blocked;
	return NO_ERROR;
}

static return_t obj_pipe_received_message(object_pipe_t * const pipe)
{
	return_t result = NO_ERROR;

	debug_prints(PIPE, "PipeA: Acknowledging message received\n");

	if (pipe)
	{
		pipe->rx_data.free_messages++;

		if ((pipe->rx_data.read_msg_position + 1) == pipe->rx_data.total_messages)
		{
			debug_prints(PIPE_TRACE, "PipeA: Resettng to start\n");
			pipe->rx_data.read_msg_position = 0;
			pipe->rx_data.read_msg_ptr = pipe->memory;
		}
		else
		{
			pipe->rx_data.read_msg_position++;
			pipe->rx_data.read_msg_ptr += pipe_slot_size(pipe->rx_data.message_size);
			debug_print(PIPE, "PipeA: Pipe read position moved to %d\n", pipe->rx_data.read_msg_position);
		}

		const uint32_t count = list_size(pipe->rx_data.senders);
		for (uint32_t index = 0 ; index < count ; index++)
		{
			object_pipe_t * sender = NULL;
			if (list_get(pipe->rx_data.senders, index, &sender) && sender)
			{
				pipe_notify_sender(sender);
			}
		}
	}
	else
	{
		result = INVALID_OBJECT;
	}
	debug_print(PIPE_TRACE, "PipeA: Results %d\n", result);
	return result;
}

const char * obj_pipe_get_name(const object_pipe_t * const pipe)
{
	const char * name = 0;
	if (pipe)
	{
		name = pipe->name;
	}
	return name;
}

tinker_pipe_direction_t obj_pipe_get_direction(const object_pipe_t * const pipe)
{
	tinker_pipe_direction_t dir = PIPE_DIRECTION_UNKNOWN;
	if (pipe)
	{
		dir = pipe->direction;
	}
	return dir;
}

uint32_t obj_pipe_get_total_messages(const object_pipe_t * const pipe)
{
	uint32_t v = 0;
	if (pipe)
	{
		v = pipe->rx_data.total_messages;
	}
	return v;
}

uint32_t obj_pipe_get_free_messages(const object_pipe_t * const pipe)
{
	uint32_t v = 0;
	if (pipe)
	{
		v = pipe->rx_data.free_messages;
	}
	return v;
}

uint32_t obj_pipe_get_msg_size(const object_pipe_t * const pipe)
{
	uint32_t v = 0;
	if (pipe)
	{
		v = pipe->rx_data.message_size;
	}
	return v;
}

uint32_t obj_pipe_get_read_msg_pos(const object_pipe_t * const pipe)
{
	uint32_t v = 0;
	if (pipe)
	{
		v = pipe->rx_data.read_msg_position;
	}
	return v;
}

uint32_t obj_pipe_get_write_msg_pos(const object_pipe_t * const pipe)
{
	uint32_t v = 0;
	if (pipe)
	{
		v = pipe->rx_data.write_msg_position;
	}
	return v;
}

static return_t pipe_alloc_buffer(
		process_t * const process,
		const uint32_t message_size,
		const uint32_t messages,
		uint8_t ** const memory)
{
	const mem_t size = pipe_buffer_size(message_size, messages);
	if (size == 0)
	{
		return PARAMETERS_OUT_OF_RANGE;
	}
	*memory = (uint8_t*)mem_pages_alloc(process_get_kernel_pages(process), size);
	if (!(*memory))
	{
		return OUT_OF_MEMORY;
	}
	util_memset(*memory, 0, size);
	return NO_ERROR;
}

static bool_t pipe_fits_readers(
		const object_pipe_t * const pipe,
		const uint32_t message_size)
{
	const uint32_t count = list_size(pipe->tx_data.readers);
	for (uint32_t index = 0 ; index < count ; index++)
	{
		object_pipe_t * receiver = NULL;
		if (list_get(pipe->tx_data.readers, index, &receiver)
				&& receiver
				&& message_size > receiver->rx_data.message_size)
		{
			return false;
		}
	}
	return true;
}

/* the size is written even if the message is too large, so the receiver can see what it needs */
static return_t pipe_copy_to_user(
		const object_pipe_t * const pipe,
		const process_t * const process,
		const mem_t message,
		const mem_t message_size,
		const uint32_t max_size)
{
	uint32_t size = 0;
	util_memcpy(&size, pipe->rx_data.read_msg_ptr, sizeof(uint32_t));
	void * const size_out = (void*)process_user_range(process, message_size, sizeof(uint32_t), true);
	if (!size_out)
	{
		return PARAMETERS_INVALID;
	}
	util_memcpy(size_out, &size, sizeof(uint32_t));
	if (size > max_size)
	{
		return PARAMETERS_OUT_OF_RANGE;
	}
	void * const message_out = (void*)process_user_range(process, message, size, true);
	if (!message_out)
	{
		return PARAMETERS_INVALID;
	}
	util_memcpy(message_out, pipe->rx_data.read_msg_ptr + sizeof(uint32_t), size);
	return NO_ERROR;
}

/* removes every reference other pipes hold to this one and wakes anything blocked on it */
static void pipe_unlink(object_pipe_t * const pipe)
{
	const uint32_t readers = list_size(pipe->tx_data.readers);
	for (uint32_t index = 0 ; index < readers ; index++)
	{
		object_pipe_t * receiver = NULL;
		if (list_get(pipe->tx_data.readers, index, &receiver) && receiver)
		{
			pipe_list_remove_all(receiver->rx_data.senders, pipe);
		}
	}
	const uint32_t senders = list_size(pipe->rx_data.senders);
	for (uint32_t index = 0 ; index < senders ; index++)
	{
		object_pipe_t * sender = NULL;
		if (list_get(pipe->rx_data.senders, index, &sender) && sender)
		{
			pipe_list_remove_all(sender->tx_data.readers, pipe);
			/* it may have been waiting for this pipe to have space */
			pipe_notify_sender(sender);
		}
	}
	if (obj_thread_is_waiting_on(pipe->rx_data.blocked_info.blocked_owner, (object_t*)pipe))
	{
		pipe_wake(pipe->rx_data.blocked_info.blocked_owner, INVALID_OBJECT);
	}
	if (obj_thread_is_waiting_on(pipe->tx_data.sending_thread, (object_t*)pipe))
	{
		pipe_wake(pipe->tx_data.sending_thread, INVALID_OBJECT);
	}
}
