# The life of a thread

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/developer-guide/threads.md)

Suppose root creates a sampling server at priority 100 and a client at
priority 10 on the same CPU. Both creations succeed. Root calls
`ulmk_thread_yield()` in a loop, but neither thread starts. Why?

Creating a thread makes it eligible to run. Yielding lets peers at the
same priority go first. Root still has priority 0, the highest, so it can
win every selection. Have root block on a real event or finish bootstrap
with `ulmk_thread_exit()`. The distinction between **ready** and **running**
explains both the apparent stall and the mechanics of a context switch.

![A thread moves from creation to the ready queue, runs, blocks, wakes and eventually exits with deferred cleanup.](../../assets/diagrams/threads.en.png)

[Draw.io source](../../assets/diagrams/threads.en.drawio)

## Before the first instruction

After early startup, `ulmk_kern_main`
installs `ulmk_bitmap_rt_class`, prepares one idle thread per CPU at
priority 255 and creates root on CPU0. Root is the initial userspace
thread, with driver privilege and all capability flags. The kernel starts
the first context with `ulmk_sched_start`; root supplies system policy
through `ulmk_root_thread(info)`.

Root initializes the driver's endpoint and starts the server with
`ulmk_thread_create`. Follow
`ULMK_SYS_THREAD_SPAWN` from the router
to `ulmk_kern_thread_spawn`:

1. The router requires driver privilege and `ULMK_CAP_SPAWN`. Failure
   returns `ULMK_EPERM` encoded in the TID word. Check for that value as
   well as `ULMK_TID_INVALID` before using the handle.
2. Spawn copies the attributes once. It validates the entry, stack size,
   privilege, resource selection and, on SMP, CPU index. A bad selection or
   an allocation failure returns `ULMK_TID_INVALID`.
3. The kernel allocates the TCB separately from the aligned stack so the
   stack's protection window does not expose kernel metadata.
   `ulmk_thread_init` prepares the context and registers the TCB.
   Some ports finish context creation on the affinity CPU with
   `ulmk_thread_ensure_ctx`.
4. Spawn derives [rights and areas](memory.md) before enqueueing. A remote
   spawn waits for the target CPU to enqueue the thread. It may run there
   before root uses the returned handle: publish inputs first.

## Who runs after root blocks?

With no other work, the client at 10 runs first. It calls the server and
blocks. The server at 100 can now run, receive the request and wait for
the device. If nobody else is ready, idle runs. It waits for interrupts;
it never selects the next thread.

Read `bitmap_rt.c` as a set of FIFO
queues. Priority 100 is in group 3, offset 4, because `100 = 3 × 32 + 4`.
One summary bit says group 3 is nonempty. A second bitmap identifies the
active priorities in that group. `bitmap_rt_peek_next` inspects the best
head; `bitmap_rt_pick_next` removes it. Removing one of two peers at 100
must not clear the priority bit. Only the last empty priority clears the
group bit. A tick alone does not promise round-robin service.

## A wake is not a switch

When the sample arrives, `ulmk_sched_enqueue` in
`sched.c` makes work available to the
affinity CPU. Local enqueue can set `needs_resched`; remote enqueue posts
a wake and sends an interprocessor interrupt (IPI). Neither operation
transfers control directly to driver code.

At syscall or ISR exit, `ulmk_kern_sched_dispatch` calls
`ulmk_sched_trap_dispatch`. A blocked or dead current thread cannot
continue. A running thread can continue if there is no pending request
and no higher-priority candidate. On a switch, the scheduler prepares
the next context, changes the active protection view and updates `current`.
If the same thread wins, no context changes hands. Otherwise the scheduler
passes both contexts and the reason to `ulmk_arch_sched_switch`. Only the
port knows whether to complete preemption in the interrupt epilogue.
The saved context is what lets the server resume inside its
[original syscall](syscall.md).

## Suspension and death have different obligations

Suspend a server already waiting on the device. `thread_suspend_local`
sets `suspend_on_wake` without withdrawing the wait. If resume comes first,
it just clears the flag; no sample has arrived. If the sample comes first,
enqueue parks the server in `SUSPENDED` until resume. This preserves the
real result in either order.

Kill must instead detach wait nodes and cancel the timer before freeing
the TCB. On SMP it also accounts for an outstanding remote wake. A thread
calling `ulmk_thread_exit()` still uses its own context, so `ulmk_kern_exit`
marks it `DEAD` and schedules cleanup for later. Look for `sched_reap_dead`
and `ulmk_thread_free` to see why an exit and a free are separate events.

Compare the SDK's lifecycle
and scheduling order
cases. To see why the server at 100 may actually run at 10, follow the call.

## Reference

- Kernel: [kernel_main.c](../../../kernel/kernel_main.c) · [syscall_router.c](../../../kernel/syscall/syscall_router.c) · [thread.c](../../../kernel/thread/thread.c) · [bitmap_rt.c](../../../kernel/sched/bitmap_rt.c) · [sched.c](../../../kernel/sched/sched.c)
- API: [microkernel.h](../../../include/ulmk/microkernel.h)
- SDK: [thread_lifecycle](../../../tests/sdk_suite/thread_lifecycle/root_thread.c) · [sched_order](../../../tests/sdk_suite/sched_order/root_thread.c)

[Guide](index.md) · Next: [A message and a borrowed priority](ipc.md)
