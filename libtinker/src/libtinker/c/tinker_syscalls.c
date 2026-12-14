/*
 * newlib's system call stubs, implemented over the Tinker API.
 * Only the console exists: stdin reads end-of-file, stdout and stderr go to the debug console.
 * The types are the ones newlib declares (ssize_t, size_t, off_t, ptrdiff_t), not int: on AArch64 an int result leaves
 * the top half of x0 undefined, so a -1 would not read as -1 to the caller (the types are the same size on 32-bit ARM).
 */

#include <errno.h>
#include <stddef.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/times.h>
#include <sys/types.h>

#include "tinker_api.h"

#define FD_STDIN 0
#define FD_STDOUT 1
#define FD_STDERR 2

static int fail(const int error)
{
	errno = error;
	return -1;
}

static bool is_console(const int file)
{
	return file >= FD_STDIN && file <= FD_STDERR;
}

int _isatty(const int file)
{
	return is_console(file) ? 1 : 0;
}

int _close(const int file)
{
	return fail(is_console(file) ? ENOSYS : EBADF);
}

off_t _lseek(
		const int file,
		const off_t offset,
		const int whence)
{
	(void)offset;
	(void)whence;
	return fail(is_console(file) ? ESPIPE : EBADF);
}

int _open(
		const char * const path,
		const int flags,
		const int mode)
{
	(void)path;
	(void)flags;
	(void)mode;
	return fail(ENOSYS);
}

int _fstat(
		const int file,
		struct stat * const status)
{
	if (!is_console(file) || !status)
	{
		return fail(EBADF);
	}
	*status = (struct stat){ .st_mode = S_IFCHR, .st_blksize = 1024 };
	return 0;
}

int _stat(
		const char * const path,
		struct stat * const status)
{
	(void)path;
	(void)status;
	return fail(ENOENT);
}

int _link(
		const char * const old_path,
		const char * const new_path)
{
	(void)old_path;
	(void)new_path;
	return fail(EMLINK);
}

int _unlink(const char * const path)
{
	(void)path;
	return fail(ENOENT);
}

int _rename(
		const char * const old_path,
		const char * const new_path)
{
	(void)old_path;
	(void)new_path;
	return fail(ENOSYS);
}

int _system(const char * const command)
{
	return command ? fail(ENOSYS) : 0;
}

int _getpid(void)
{
	return (int)tinker_get_pid();
}

int _kill(
		const int pid,
		const int signal)
{
	(void)signal;
	if (pid != _getpid())
	{
		return fail(ESRCH);
	}
	tinker_exit_thread();
	return fail(EINVAL);
}

void _exit(const int status)
{
	(void)status;
	tinker_exit_thread();
	/* only reached if the exit syscall failed; the kernel aborts the thread */
	__builtin_trap();
}

int _gettimeofday(
		struct timeval * const time,
		void * const zone)
{
	(void)zone;
	if (!time)
	{
		return fail(EFAULT);
	}
	tinker_time_t now = TINKER_ZERO_TIME;
	if (tinker_get_time(&now) != NO_ERROR)
	{
		return fail(EIO);
	}
	time->tv_sec = now.seconds;
	time->tv_usec = now.nanoseconds / ONE_US_AS_NANOSECONDS;
	return 0;
}

clock_t _times(struct tms * const times)
{
	(void)times;
	fail(ENOSYS);
	return (clock_t)-1;
}

/* weak so a program can supply its own console or heap */
__attribute__((weak)) ssize_t _read(
		const int file,
		void * const buffer,
		const size_t length)
{
	(void)buffer;
	(void)length;
	return (file == FD_STDIN) ? 0 : fail(EBADF);
}

__attribute__((weak)) ssize_t _write(
		const int file,
		const void * const buffer,
		const size_t length)
{
	if (file != FD_STDOUT && file != FD_STDERR)
	{
		return fail(EBADF);
	}
	tinker_debug(buffer, (int)length);
	return (ssize_t)length;
}

__attribute__((weak)) caddr_t _sbrk(const ptrdiff_t increment)
{
	return (caddr_t)tinker_sbrk((int32_t)increment);
}
