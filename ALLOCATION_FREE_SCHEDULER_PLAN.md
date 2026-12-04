# Plan: allocation-free scheduler and alarms

Self-contained brief for a fresh context. Read `CLAUDE.md` first (style rules are strict: `-Werror`, no goto/recursion/VLAs/unions/bitfields/function-pointer tables, no do/while without sign-off, switches need defaults, `const` everywhere, `(void)` for no-arg functions, sparse comments, no single-char variable names).

**Rules of engagement:** all work on a branch and merged by PR, never push to master. The owner reviews the code, so keep commits small and separable. Stop and ask rather than guess if the step 4 audit finds a problem.

## Background

README TODO (~line 269): "Heap allocation on scheduler/IPC hot paths (`list_it_create` in `insert_lower_priority_queue_to_stack`, queue nodes, alarms) - unbounded latency and OOM inside the scheduler (unchecked)". Findings from reading the code (all under `kernel/src/kernel/c/`):

- Not only iterators. The allocation sources are:
  - `list_it_create` in `scheduler/scheduler.c` (`insert_lower_priority_queue_to_stack`),
  - every `list_t` node, which is heap-allocated, so `queue_push`, `stack_push` and `stack_insert` allocate (queues and stacks wrap a `list_t`),
  - `alarm_t` plus a list node per alarm in `time/alarm_manager.c`.
- Interrupts: `intc_handle` does not allocate; the `mem_alloc`s in `interrupts/intc.c` are init-time `intc_add_*`. The `PIPE_INTC` case calls `obj_pipe_send_message`, which may allocate. Unconfirmed, out of scope.
- Several pushes in the scheduler ignore their return value (a thread can silently stop being scheduled on OOM).
- `sch_create_scheduler` ignores its `pool` argument and uses `mem_get_default_pool()` for queues and stack.
- Existing scheduler bugs found: the queue stack is not bounded by `MAX_PRIORITY+1` (empty lower-priority queues stay on it and can be inserted twice; exit only pops when `curr_queue` is empty, scheduler.c ~158). `sch_notify_change_priority` pushes the new queue on top whenever priority rises, even below `curr_priority` (~230-236), lowering `curr_priority` while a higher thread is ready.
- `thread_t` is allocated from the owning process's private pool (`thread.c`, `process_get_mem_pool`), mapped `MMU_KERNEL_ACCESS` only, and freed with the process. `thread_exit` frees the thread without touching the scheduler.
- Collections (`utils/collections`: list, queue, stack, hashed_map) are opaque types, all heap-only. Decision: leave them heap-only; do not add pre-allocation to them in this work.

## Decisions (agreed with the owner)

- Intrusive scheduler: replace `queue_t`/`stack_t` with per-priority queues whose links live in `thread_t`, plus a 256-bit ready bitmap. This is the same design as Linux's RT class, FreeBSD `runq`, seL4, ThreadX and Zephyr multiq.
- Teardown is dequeue-first: every path that frees a thread dequeues it from the scheduler first, with an assert in `thread_exit`.
- Deferred reclamation (zombie list for `thread_t`) is **declined**. `thread_exit` stays synchronous. Safe because the kernel is single-core and syscalls and interrupts are not pre-emptible.
- Fallback, documented but **not built**: a kernel-owned fixed node array `sched_node_t[...]` indexed by thread slot, so no process lifetime can leave dangling scheduler links. Use it only if the step 4 audit finds an exit path that cannot dequeue synchronously (stop and ask the owner first).
- Alarms: fixed `alarm_t alarms[MAX_ALARMS]` array inside `alarm_manager_t`, no list.
- Fix the priority-rise bug as its own first commit, with a failing test. A rise that stays below `curr_priority` must not set `eval_new_thread` (the thread isn't going to run next, so there is nothing to evaluate).
- Round-robin: `sch_set_context_for_next_thread` keeps rotating the head to the tail on every call, including interrupt-driven calls. Fix the existing FIXME about whether to swap threads on an external interrupt as part of this work, and remove the FIXME.
- `sch_notify_change_priority` keeps its public signature (including `original_priority`) even though the intrusive version doesn't need it.
- Every operation that touches a queue is guarded by `on_ready_queue`, so each is idempotent (see Operations).

## Stages

Work is split into stages so each can run in a fresh context: read `CLAUDE.md`, this plan, the Status section, then only the files the stage names. Each stage is one or two small commits that leave the build and tests green. Tick the Status section and commit it with each stage. Stop for owner review after stages 2 and 4 and at each PR.

PR 1 (existing code only)
1. Regression test and fix (step 1).
2. Teardown audit (step 4, read-only first): trace every thread-free path including whole-process kill and `curr_thread` clearing; append findings to this plan; stop and ask if a path cannot dequeue synchronously; then small fix commits for paths that miss a notification.

PR 2 (intrusive queues)
3. Ready-queue module (steps 2 and 3, not wired in): new `ready_queue` header and `.c` plus the `thread_t` link fields; idempotent link/unlink/highest-priority with the bitmap; standalone unit tests. Scheduler unchanged.
4. Switch the scheduler over (step 3 wiring, scheduler half of step 5): `scheduler.c`/`scheduler_private.h` use the module, `queue_t`/`stack_t` removed, `sch_create_scheduler` allocates only the scheduler, `test_scheduler.c` rewritten. Needs Pi 1 and Pi 2 builds, debug and release.
5. Teardown asserts (rest of steps 4 and 5): `thread_exit` asserts `!on_ready_queue`; tests for double exit, paused-thread exit, process kill with neighbours, `curr_thread` cleared.

PR 3
6. Fixed alarm array (step 6): `alarm_manager.c` only; independent of the scheduler.
7. Docs and full verification (steps 7 and 8): README bullet, full build and QEMU boot matrix.

Verification per stage: host test driver and a Pi 2 debug build. Release builds and the QEMU boot run at the end of each PR.

## Steps

### 1. Branch and regression test (own commit)
Branch from master, e.g. `sched-intrusive-queues`. Add a failing test in `kernel/src/kernelTests/c/scheduler/test_scheduler.c` showing that raising a thread's priority to a level still below `curr_priority` lowers `curr_priority`. Then fix it in the existing code, as a minimal change, and commit test and fix together so the later behaviour change is visible in history. Write the test against public behaviour only (which thread is picked next, `curr_priority`), not `curr_queue`/`priority_queues`, so it survives the step 5 rewrite.

### 2. Data structures
- `thread_t` (`process/thread.h`, `thread.c`): add `next`, `prev` (`thread_t *`) and an `on_ready_queue` flag. Initialise them in `thread_create`.
- `scheduler/scheduler_private.h`: `ready_queue_t {head, tail, size}`; `scheduler_t` gets `ready_queue_t ready[MAX_PRIORITY + 1]` and `uint32_t ready_bitmap[8]`. Remove `priority_queues`, `queue_stack`, `curr_queue`. Size must fit the 8KB pool used by `test_scheduler.c`; assert on `sizeof(scheduler_t)` rather than relying on an estimate.
- `sch_create_scheduler` allocates only the `scheduler_t` from the given `pool`.

### 3. Operations (`scheduler/scheduler.c`, keep public signatures in `scheduler.h`)
- `sch_notify_new_thread` / `_resume_thread`: if `!on_ready_queue`, append at tail, bump `size`, set the bit; if priority is above `curr_priority`, set `eval_new_thread`.
- `sch_notify_exit_thread` / `_pause_thread`: **only if `on_ready_queue`**, unlink in constant time (head, middle, tail), drop `size`, clear the bit when `size` reaches 0, clear the flag, set `eval_new_thread`. Otherwise a no-op. This matters: exiting a `WAITING` thread (not queued) is normal, and `obj_timer_delete_thread` calls `sch_notify_exit_thread` and then `obj_exit_thread` calls it again (state is not yet `TERMINATED`), so a double exit notification must be harmless. Cover both in tests.
- `sch_notify_change_priority`: update `priority`; only if `on_ready_queue`, unlink from the old queue and relink on the new one. A `WAITING` thread whose priority changes must not become schedulable (the current code wrongly queues it). Set `eval_new_thread` only when the new priority is above the running thread's, or when the running thread's own queue is affected.
- `curr_priority` and the current queue are derived from the bitmap (highest set bit via `__builtin_clz` over 8 words, bounded counted loop; check it compiles on ARMv5). The idle thread lives in p0 alongside other p0 threads and is round-robined with them, so the bitmap is never empty.
- `sch_set_context_for_next_thread`: take the head of the highest queue, rotate it to the tail for round-robin, keep `bsp_enable_schedule_timer` when `size > 1`. A queued thread whose state is not `READY`/`SYSTEM`/`RUNNING` is now a state bug (paused threads are unlinked), so assert rather than silently falling back to idle. Remove the "swap thread on external interrupt" FIXME as decided above.
- Remove `sch_priority_find_next_queue` and `insert_lower_priority_queue_to_stack`.

### 4. Teardown protocol
Audit every path that frees or terminates a thread: `obj_process_exit_thread`, process kill/exit (`process_list.c`, `process.c`), fatal-fault handling in `interrupts/interrupt_manager.c`, `sch_terminate_current_thread`, and any thread deletion in `obj_thread.c`. Each must call the scheduler's exit notification before `thread_exit`. Add `kernel_assert(!thread->on_ready_queue)` in `thread_exit`. If any path cannot dequeue synchronously, **stop and ask** (see fallback above).

The scheduler holds a second reference to a thread besides the queues: `scheduler->curr_thread`. `sch_notify_terminated` clears it today, and `obj_exit_thread` calls it before `thread_exit`. For every path, also confirm `curr_thread` is cleared before the thread is freed (assert in `thread_exit` that `curr_thread != thread` if it can be done without new coupling, otherwise cover in tests). The `thread_get_parent(current_thread)` FIXME in `sch_set_context_for_next_thread` is the use-after-free to watch for if a path misses it.

Not yet verified: whether any path frees a whole process's threads at once (e.g. a process kill that frees the pool) without per-thread notifications. Trace `process_list.c` kill/exit and `process_exit` explicitly; this is real audit work, not a formality. Also check `process_list.c`'s `thread_exit` on a failed `process_add_thread` (thread never scheduled; `on_ready_queue` must be initialised false).

Paths seen so far: `obj_exit_thread` (notify exit, notify terminated, then `thread_exit`), `obj_timer_delete_thread` (notify exit, `process_thread_exit`, then `obj_exit_thread`, so double notification), the fatal-fault path in `interrupt_manager.c` (`obj_process_exit_thread` or `sch_terminate_current_thread`), and `SYSCALL_EXIT_THREAD`.

### 5. Tests (host driver and on-target `kernelTests`)
Rewrite `test_scheduler.c` (it currently asserts `curr_queue == priority_queues[0]` and memsets `thread_t`). Cover:
- priority ordering and round-robin within a priority,
- removing head, middle and tail,
- re-adding an already-queued thread is a no-op,
- the bitmap bit clears when a queue empties,
- priority change up and down, including the step 1 case,
- killing a process whose thread sits between threads of other processes leaves neighbours' links intact,
- idle thread is never removed: both `sch_terminate_current_thread` (asserts on idle) and `obj_process_exit_thread` (refuses it) are the guards,
- exit notification on a non-queued (paused) thread is a no-op, and a double exit notification is harmless,
- priority change on a paused thread updates `priority` but does not queue it,
- priority rise that stays below the running thread's priority neither lowers `curr_priority` nor sets `eval_new_thread`,
- a thread that exits has `scheduler->curr_thread` cleared.

### 6. Alarms (own commit, `time/alarm_manager.c`)
- Replace `alarm_list` with `alarm_t alarms[MAX_ALARMS]` plus an `in_use` flag; remove the `list_t` dependency.
- Keep: per-process limit `MAX_ALARMS - MAX_KERNEL_RESERVED_ALARMS` for non-kernel owners, `process_reserve_alarm`/`process_release_alarm`, id allocation (skip ids in use), "alarm is gone before the callback runs" semantics, `alarm_unset_owner_alarms`.
- Fixes the unchecked `list_create` result in `alarm_initialse`. `kernelTests/c/time/test_alarm_limit.c` (128KB pool) must still pass.

### 7. Docs
Update the README TODO bullet (heap allocation on hot paths) to reflect what was done; note that collections are still heap-only and mention the fallback design.

### 8. Verification (from WSL, login shell: `wsl -d Debian -- bash -lc '...'`)
```bash
./gradlew armRaspPiDebugExecutable armRaspPiReleaseExecutable
./gradlew armRaspPi2DebugExecutable armRaspPi2ReleaseExecutable
./gradlew hostTestDriverDebugExecutable   # then run the host test binary
scripts/qemu-boot-test.sh kernel.img raspi2b 60 ': hello world$' 'hello world from newlib' 'malloc test passed'
```
Test both build types (release-only failures have happened). The CI check "Build and boot in QEMU" is required on master.

## Out of scope
- Pre-allocation options for list/queue/stack/hashed_map.
- Semaphore owner queues (they hold the same thread once per count; not hot).
- The `PIPE_INTC` allocation in `obj_pipe_send_message` and the iterator at `obj_pipe.c:550` (check separately).
- Registry/object lifetime issues listed in the README.

## Risks
- `thread_t` grows by three fields; check tests that memset or size it.
- The bitmap changes behaviour in the priority-rise case; that is why step 1 comes first.
- The scheduler runs in interrupt context; keep it allocation-free, bounded, and without new locking.

## Status

- [x] Stage 1: regression test and fix (the change-priority fix compares against `curr_priority` instead of `original_priority`; note `obj_thread_priority_changed` in `obj_thread.c` already skips `WAITING` threads, so the scheduler guard in step 3 is defence in depth)
- [x] Stage 2: teardown audit (findings below; no code changes needed, fallback design not required)
- [x] Stage 3: ready-queue module (`scheduler/ready_queue.h/.c`; see "Stage 3 notes")
- [x] Stage 4: switch scheduler over (see "Stage 4 notes")
- [x] Stage 5: teardown asserts (see "Stage 5 notes")
- [x] Stage 6: fixed alarm array (`alarm_manager_t` holds `alarm_t alarms[MAX_ALARMS]` with `in_use`; a firing alarm frees its slot before its callback runs; new `test_alarm_rearm` covers a callback setting an alarm with every slot taken. `alarm_manager_t` is now about 16KB on the 64-bit host, about 10KB on ARM, allocated once from the kernel pool)
- [x] Stage 7: docs and full verification (README TODO updated, the done queue-stack bullet removed; host tests, Pi 1 and Pi 2 debug and release builds and the CI QEMU boot patterns on all four kernels pass locally; the CI check itself runs once a PR exists)

## Stage 2 audit findings

Result: **dequeue-first holds on every path; the fallback design is not needed.** No path frees a `thread_t` without the scheduler's exit notification first, so no fix commits were required.

`thread_exit` has two callers:
- `obj_exit_thread` (`obj_thread.c`): `thread_set_state(TERMINATED)`, `sch_notify_exit_thread`, `sch_notify_terminated`, then `thread_exit`. It skips all of that when the state is already `TERMINATED`/`NOT_CREATED`. That is safe because `TERMINATED` is only ever set by this function and by `sch_terminate_current_thread`, and both dequeue first.
- `proc_create_thread` failure (`process_list.c`): the thread was never notified. `obj_create_thread` only calls `sch_notify_new_thread` after the object is added, and `process_add_thread` returns false otherwise. Safe as long as `on_ready_queue` is initialised false in `thread_create` (stage 3).

Everything else reaches `obj_exit_thread`:
- `SYSCALL_EXIT_THREAD` -> `obj_process_exit_thread` -> `obj_process_thread_exit` -> `obj_exit_thread`. The last thread then calls `obj_process_exit` -> `process_exit`.
- Fatal fault (`interrupt_manager.c`): user threads go through `obj_process_exit_thread` (same as above). Kernel threads, or a user thread where that returns an error, go through `sch_terminate_current_thread`: state `TERMINATED`, dequeued, **never freed** (a leak, not a dangling pointer). `curr_thread` is deliberately left pointing at it because `sch_set_context_for_next_thread` needs it to save the context.
- `process_exit`: every non-timer thread object goes through `obj_exit_thread`; timer objects through `obj_delete_timer`. This is also the cleanup on a failed process creation.
- Timers: `obj_timer_delete_thread` calls `sch_notify_exit_thread` and then `obj_exit_thread`, which calls it again (the state is still not `TERMINATED`). The second call finds the thread already dequeued, so the exit notification must be idempotent (already in step 3). This path also calls it for a `WAITING` thread that was never queued.

`curr_thread` clearing: `sch_notify_terminated` clears it in `obj_exit_thread` on every freeing path. The fault path sets `TERMINATED` and leaves it, which is safe because the thread is never freed. `sch_set_context_for_next_thread` must keep handling `curr_thread == NULL` (after a `THREAD_DEAD` switch): `thread_get_parent(NULL)` is passed to `tgt_prepare_context` today.

Observations that need no change (note for later, not in scope):
- `process_exit` skips `THREAD_FLAG_TIMER` threads, and `obj_delete_timer` only deletes the thread while `timer->callback` is set. A *fired* timer's callback thread is therefore not freed by `process_exit`. It is unreachable today because `obj_process_exit` only runs when the thread count is zero and the timer thread still counts, but it would leave a queued thread behind if that ever changed.
- If the last non-timer thread exits while an unfired timer thread remains (it is `WAITING`, not queued), the process never exits. That is a leak, not a scheduler problem.
- A faulting kernel thread is never freed (leak).

Additions to stage 5: in `obj_exit_thread`, after `sch_notify_terminated`, assert `sch_get_current_thread(o->scheduler) != t`, so the `curr_thread` check lives next to the free (`thread_exit` has no scheduler access). Add `kernel_assert(!thread->on_ready_queue)` in `thread_exit` as planned.

## Stage 3 notes

Deviations from the step 2 wording, for stage 4:
- `thread_t` gained four fields, not three: `ready_next`, `ready_prev`, `ready_priority`, `on_ready_queue`. `ready_priority` records the level the thread was added to, so `ready_queue_remove` needs no priority argument and cannot be given the wrong one. The scheduler is told about a priority change after `thread->priority` has already changed, which is exactly the case this protects.
- The module is `ready_queue_t` (256 `ready_level_t {head, tail, size}` plus `uint32_t bitmap[8]`, about 3KB) in `scheduler/ready_queue.h`. `scheduler_t` will hold a `ready_queue_t` (embedded or created from the pool). API: `ready_queue_create/initialise`, `_add`, `_remove` (idempotent, return whether anything changed), `_is_queued`, `_highest`, `_front`, `_size`, `_rotate`.
- `ready_queue_highest` uses `__builtin_clz` (compiles to the native `clz` instruction on ARMv5te and ARMv7, checked in the objdump).
- Tests: `kernelTests/c/scheduler/test_ready_queue.c` (registered in `unit_tests.c`) cover ordering, round-robin rotation, add/remove no-ops, head/middle/tail unlink, bitmap word boundaries (0, 31, 32, 128, 255), priority changed after add, and NULL guards. A mutation (not clearing the bit) is caught.

## Stage 4 notes

- `scheduler_t` now holds `ready_queue_t ready` (embedded), `curr_thread`, `curr_priority` (cached highest ready priority, refreshed after every change), `idle_thread`, `eval_new_thread`. `queue_t`/`stack_t` and `sch_priority_find_next_queue`/`insert_lower_priority_queue_to_stack` are gone; the scheduler no longer allocates anything except itself.
- `eval_new_thread` rules: a new/resumed thread above `curr_priority` sets it; an exit/pause of a queued thread sets it; a priority change sets it only if `curr_priority` changed. Not queued means no-op (exit, pause, priority change), so double exit and exit of a paused thread are harmless.
- `sch_set_context_for_next_thread` takes the front of the highest level and rotates it. A queued thread that isn't `READY`/`SYSTEM`/`RUNNING` now asserts instead of silently falling back to idle. The "swap on external interrupt" FIXME is removed. The idle fallback remains for an empty queue.
- `sch_notify_change_priority` keeps `original_priority` in its signature but ignores it (the queue remembers the level).
- The test pool in `test_scheduler.c` is 16KB: `sizeof(scheduler_t)` is about 3KB on ARM but about 6KB on the 64-bit host (24-byte levels), which does not fit comfortably in 8KB. There is a `static_assert` that it is under half the pool.
- `test_semaphore.c`'s `is_scheduled_at` walks the level's `ready_next` links instead of `queue_contains`.
- Verified: host tests; Pi 1 and Pi 2 debug and release builds; the CI QEMU boot matrix (all four kernels, `scripts/qemu-boot-test.sh` with the CI patterns) passes.
- Not covered at scheduler level (stage 5 or other layers): idle can't be terminated (`sch_terminate_current_thread` asserts, which can't be unit tested because it panics), exit of a thread in the middle of other processes' threads, `curr_thread` cleared on exit.

## Stage 5 notes

- `thread_exit` asserts `!thread->on_ready_queue`; `obj_exit_thread` asserts `sch_get_current_thread() != t` after `sch_notify_terminated`.
- New `kernelTests/c/scheduler/test_thread_teardown.c` (real processes and threads, same fixture style as `test_priority.c`): exit of the current thread (current cleared, next thread runs after a `THREAD_DEAD` switch), exit of a paused thread, a timer's thread exited while queued (double exit notification), and killing a process whose threads sit between another process's threads (survivors keep their links, current cleared, idle runs after). A mutation (`sch_notify_terminated` not clearing `curr_thread`) trips the new assert.
- Idle-thread protection is not unit tested: `sch_terminate_current_thread` panics on it.
- Verified: host tests, Pi 1 and Pi 2 debug and release builds, CI QEMU boot patterns on all four kernels.
- PR 2 (stages 3 to 5) is complete; no PR has been opened.
