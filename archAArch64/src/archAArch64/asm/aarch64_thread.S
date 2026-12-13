/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

/*
 * Where a new thread starts, at EL0 (so it is in the .api section, the code every process may execute). The thread's
 * context has the entry point in x19 and the exit function in x20 (aarch64_context.h), both callee-saved, and x0 and
 * x1 as the entry point's parameters. A thread that ends by returning from its entry point exits through x20, which
 * never returns, so reaching the brk is a bug.
 */
.section .api, "ax"
.balign 4

.global aarch64_thread_bootstrap
aarch64_thread_bootstrap:
	blr x19
	blr x20
	brk #0
