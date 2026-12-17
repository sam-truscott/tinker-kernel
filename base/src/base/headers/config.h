/*
 *
 * TINKER Source Code
 * 
 *
 *  [2009] - [2013] Samuel Steven Truscott
 *  All Rights Reserved.
 */
#ifndef CONFIG_H_
#define CONFIG_H_

/**
 * Linker section to use for boot code.
 *
 * Placed prior to standard code at the start of the binary file
 */
#define BOOT_CODE __attribute__((section(".boot")))

/**
 * Deprecated - can probably be removed.
 *
 * Defines the maximum number of system call arguments supported
 */
#define MAX_SYSCALL_ARGS 7

/**
 * Base memory address of a virtual process
 */
#define USER_ADDRESS_SPACE 0xC0000000u
#define KERNEL_ADDRESS_SPACE 0x80000000u
#define VIRTUAL_ADDRESS_SPACE(K) \
	(K ? KERNEL_ADDRESS_SPACE : USER_ADDRESS_SPACE)

/**
 * The highest virtual address a process can map. On AArch64 processes keep to the same lower 4GB of their 512GB
 * address space, and the kernel-only window at the top of the address space holds the vector page.
 */
#define MAX_VIRTUAL_ADDRESS 0xFFFFFFFFu

/**
 * Maximum number of stack frames to print on a fatal thread exception
 */
#define ISR_PRINT_STACKTRACE_LIMIT 6

/**
 * Hertz of the scheduler
 */
#define SCHEDULER_HERTZ 10

/**
 * The size of the heap for the kernel
 */
#define KERNEL_HEAP 0x100000

/**
 * The size of the stack for the Kernels idle thread
 */
#define KERNEL_IDLE_STACK 0x400

/**
 * The priority of the idle process - should remain as zero
 */
#define KERNEL_IDLE_PRIORITY 0

/**
 * The size of the private (internal) memory pool.
 *
 * This is used to store things such as data structures and the mmu page table
 * which shouldn't be mapped/visible to the user process
 */
#define PRIVATE_POOL_SIZE (256 * 1024)

/**
 * Memory each process gets, on top of its heap and initial stack, for
 * extra thread stacks and shared memory. Mapped into the process.
 */
#define PROCESS_EXTRA_MEMORY (256 * 1024)

/**
 * Memory each process gets for the buffers of the pipes it receives on.
 * Not mapped into the process.
 */
#define PROCESS_PIPE_MEMORY (64 * 1024)

/**
 * Memory a process started by the kernel may give to the processes it
 * creates (they can't create any themselves). Returned when they exit.
 */
#define USER_PROCESS_BUDGET (2 * 1024 * 1024)

/**
 * Memory in the kernel's pool that processes created by user processes
 * can never use.
 */
#define KERNEL_RESERVED_MEMORY (1024 * 1024)

/**
 * The maximum number of processes allowed in the system
 */
#define MAX_PROCESSES 1024
/**
 * The maximum number of threads allowed per process
 */
#define MAX_THREADS 1024
/**
 * The maximum thread priority of the scheduler
 */
#define MAX_PRIORITY 255

/**
 * The priority of the apps loaded at boot, and so the highest
 * priority they (and the processes they start) may use
 */
#define BOOT_APP_PRIORITY 128

/**
 * The name of the thread that's the entry point of the process
 */
#define MAIN_THREAD_NAME "main"

/**
 * The maximum length of the name of a thread
 */
#define MAX_THREAD_NAME_LEN 255
/**
 * The maximum length of the name of a process
 */
#define MAX_PROCESS_IMAGE_LEN 255

/**
 * The maximum number of objects allowed in an object table
 */
#define MAX_OBJECT_TABLE_SIZE 1024

/**
 * The maximum number of shared (named) objects in the registry
 */
#define MAX_SHARED_OBJECTS (MAX_OBJECT_TABLE_SIZE * MAX_PROCESSES)

/**
 * The maximum length of the name of a shared object
 */
#define MAX_SHARED_OBJECT_NAME_LENGTH 64

/**
 * The room for a shared object's name: its characters and the terminator
 */
#define MAX_SHARED_OBJECT_NAME_SIZE (MAX_SHARED_OBJECT_NAME_LENGTH + 1)

/**
 * The maximum number of pipes a pipe may send to, and the same for the
 * number it may receive from
 */
#define MAX_PIPE_PEERS 16

/**
 * The maximum initial count of a semaphore, and so the most counts of it
 * that can be held at once
 */
#define MAX_SEMAPHORE_COUNT 32

/**
 * The maximum number of semaphore counts a thread may hold at once
 */
#define MAX_HELD_SEMAPHORES 16

/**
 * The maximum number of shared (named) objects a user process may own
 */
#define MAX_NAMED_OBJECTS_PER_PROCESS 64

/**
 * The maximum number of PT_LOAD segments the loader accepts in an ELF
 */
#define LOADER_MAX_SEGMENTS 16

/**
 * The stack size for timers TODO replace with argument?
 */
#define TIMER_STACK_SIZE 1024

/**
 * The maximum number of external interrupt vectors handled
 * by the master/slave interrupt controllers
 */
#define MAX_ISRS 256

/**
 * The maximum number of alarms the system can support
 */
#define MAX_ALARMS 256

/**
 * The number of the system's alarms only kernel processes may use, so user processes can't starve them
 */
#define MAX_KERNEL_RESERVED_ALARMS 32

/**
 * The maximum number of alarms (sleeps and timers) a user process may have set
 */
#define MAX_ALARMS_PER_PROCESS 16

/**
 * The maximum amount of padding to allow in printf-based (printp_out, debug_print)
 */
#define MAX_PADDING 256

#endif /* CONFIG_H_ */
