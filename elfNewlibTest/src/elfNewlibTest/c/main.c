/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2016] Samuel Steven Truscott
 *  All Rights Reserved.
 */

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static void fill(unsigned char * const p, const size_t from, const size_t to, const unsigned char seed)
{
	for (size_t i = from; i < to; i++)
	{
		p[i] = (unsigned char)(seed + i);
	}
}

static bool intact(const unsigned char * const p, const size_t size, const unsigned char seed)
{
	for (size_t i = 0; i < size; i++)
	{
		if (p[i] != (unsigned char)(seed + i))
		{
			return false;
		}
	}
	return true;
}

/* realloc *p from old to size bytes, check what's kept survived and fill any new space */
static bool resize(unsigned char ** const p, const size_t old, const size_t size, const unsigned char seed)
{
	unsigned char * const q = realloc(*p, size);
	if (!q)
	{
		return false;
	}
	*p = q;
	const bool ok = intact(q, (size < old) ? size : old, seed);
	fill(q, old, size, seed);
	return ok;
}

static bool malloc_test(void)
{
	char * const first_break = sbrk(0);
	unsigned char * a = malloc(100);
	unsigned char * b = malloc(6000); /* more than is left from the first sbrk */
	char * const second_break = sbrk(0);
	printf("heap break %p -> %p\n", (void*)first_break, (void*)second_break);

	bool ok = a && b && second_break > first_break;
	if (ok)
	{
		fill(a, 0, 100, 1);
		fill(b, 0, 6000, 128);
		ok = resize(&a, 100, 1000, 1)
			&& resize(&b, 6000, 2000, 128)
			&& intact(a, 1000, 1);
	}
	free(b);
	b = ok ? malloc(3000) : NULL; /* reuses the space freed by b */
	if (b)
	{
		fill(b, 0, 3000, 7);
	}
	ok = ok && b && intact(a, 1000, 1) && intact(b, 3000, 7);
	free(b);
	free(a);

	/* the kernel bounds the heap, so this must fail rather than overrun it */
	void * const huge = malloc(64 * 1024);
	ok = ok && !huge;
	free(huge);
	return ok;
}

int main(void)
{
	printf("hello world from newlib\n");
	printf("malloc test %s\n", malloc_test() ? "passed" : "FAILED");
	return 0;
}
