/*
 * C runtime entry point for newlib programs; installed in the toolchain as crt0.o.
 * Like the stub it replaces it does no setup: the stack comes from the kernel.
 */

#include <stdlib.h>

extern int main(int argc, char ** argv);

void _start(void)
{
	exit(main(0, NULL));
}
