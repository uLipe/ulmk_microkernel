# SMP ownership and interprocessor requests

[![Leia esta documentação em Português (Brasil)](assets/icons/pt-BR.svg)](smp_spec.pt-BR.md)

<!-- doc:reference -->

Move the sampling server in the [developer guide](en/developer-guide/index.md)
to CPU1 and leave the client on CPU0. The client still calls an endpoint;
the server still replies to a TID. What changes is who may edit each
queue. CPU0 can finish a delivery without being allowed to choose the
next thread on CPU1. This specification follows that boundary and records
the cost measured on TC275 Lite.

This is an incremental design inspired by [DragonFly's IPI queues](https://leaf.dragonflybsd.org/mailarchive/kernel/2005-02/msg00009.html).
An interprocessor interrupt (IPI) alerts a CPU to queued work. The queue
(IPIQ) is internal, not an application endpoint. User code cannot submit
an IPIQ function pointer through a syscall. Thread affinity is immutable.

## Ownership in the current implementation

| State | Writer | Remote operation |
|---|---|---|
| Ready queues, `current`, preemption decision | Affinity CPU after offline idle setup | Post a wake or request synchronous control |
| TCB lifetime and scheduling | Affinity CPU; registry protected separately | Validate TID and generation before applying control |
| TCB wait state, IPC buffers, inherited priority | CPU0 during the IPC transaction | Borrow the caller TCB, never replace `current` |
| Endpoints and notification waits | CPU0 | Forward the syscall, IRQ signal or detach |
| Sleep, cancellation, timed IPC | CPU0, one wheel in kernel BSS | Forward to the same owner as the wait queues |
| Live MPU windows | CPU running the thread | Flush and acknowledge before reuse |
| Area records, claims, TLSF and IRQ bindings | Shared | Keep short critical sections; no waiting for IPIs under a lock |

The single IPC owner keeps both arms of `recv_or_notif`, destruction,
timeout and delivery in one ordering domain. This is **not** per-endpoint
sharding. Even two threads on CPU1 visit CPU0 for IPC. Only CPU0 advances
the wheel; other local tick interrupts can still trigger scheduling.
The registry, IRQ, area and allocator locks remain, in that nesting order.

For a forwarded call, [`ulmk_ipc_forward`](../kernel/syscall/syscall_router.c)
packages a pointer to the caller's thread control block (TCB), the syscall
number and four arguments.
`ipc_execute` saves and restores the previous `ipc_caller` around routing.
The wait implementation must use `ulmk_ipc_caller()` for that transaction:
`ulmk_sched_current()` would identify the thread interrupted on CPU0.
The distinction matters even during nested request service.

### Ready queue lookup

In [bitmap_rt.c](../kernel/sched/bitmap_rt.c), each CPU keeps eight 32-bit
priority masks and a 32-bit summary. A summary bit is set if and only if
the corresponding mask is nonzero; a priority bit stays
set until the last FIFO peer leaves. Priority zero is the most significant
bit of the first mask. For any nonempty queue `peek_next` and `pick_next`
count leading zeros (CLZ) twice
instead of testing up to eight words to reach idle. There is no CLZ on zero.
This trades four bytes per CPU and summary maintenance on updates for a
fixed lookup path. Both versions were O(1) for 256 priorities. The unit
suite walks all priorities and checks both removal paths and group reuse.

### Request lifetime and progress

Each ordered pair has a [four-pointer ring](../kernel/include/ulmk_ipiq.h)
in coherent shared kernel memory, with one producer and one consumer
(SPSC). Aligned 32-bit atomics must be lock-free. Unsigned `head - tail`
distinguishes full from empty across counter wrap without losing a slot.
Publish the slot before the head (release), observe the head before the
slot (acquire). The reverse handshake on the tail allows reuse of a slot,
not of the request. Every successful push sends a hardware IPI. Each
service pass visits all other CPUs, drains at most four requests per
source, and re-pulses the local IPI if work remains. FIFO order applies
to removal on one route, not to completion across sources.

An asynchronous wake lives in the TCB. Kill first detaches the waiter on
CPU0, then drains a pending wake before freeing that storage. A suspended
waiter keeps its registration; completion parks it until resume. A remote
spawn waits for enqueue. Suspend, resume, priority change and kill use
synchronous requests with a 32-bit generation checked against the live
registry. This protects in-flight requests, not stale user handles or
generation wrap. Both registry lookups are linear in live thread count.

In [xcall.c](../kernel/sched/xcall.c), synchronous requests and their
replies live on the sender's stack. A release/acquire handshake publishes
the result after the last access.
While waiting for a free slot or an ACK, the sender services incoming
requests with local IRQs still off. No slot is reserved for replies: they
are direct stores. Posting and waiting for completion each have a `2^20`
poll budget. Exhausting either budget panics instead of
abandoning a live pointer. This is not a wall-clock bound: callbacks can
themselves service requests. Re-entry depth and worst-case progress under
sustained saturation have not been established. Idle never polls; context
switches occur at syscall or ISR exit.

### Representative paths

**Local call, waiting server on CPU0.** The client traps on CPU0.
The [endpoint](../kernel/ipc/ep.c) pairs it with the receiver, donates
priority and makes the server ready. Trap exit can select the server.
Its reply trap restores priority and makes the client ready. No IPI is
needed. See [message delivery](en/developer-guide/ipc.md).

**Remote call, waiting server on CPU1.** CPU0 blocks the client and
posts a wake. CPU1 handles the IPI, enqueues the server and can select
it on exit. The server's reply trap forwards a request to CPU0, which
fills the caller's buffer and enqueues the caller. CPU0 publishes the ACK
so CPU1 can finish its trap; CPU0 dispatches on its own exit. Compare
[`wake_local`](../kernel/sched/sched.c) and
[`ulmk_kern_ipi_from_isr`](../kernel/kernel_main.c).

**Revocation or last unmap.** Under the area lock, detach aliases and
record the CPUs affected. Release the lock. [`mem_settle`](../kernel/mem/mem.c)
invalidates remote windows and waits for ACKs before the last backing
block is scrubbed and its bits are freed. See
[delegation and isolation](en/developer-guide/memory.md).

The ACK of a forwarded blocking syscall means registration has finished,
not that the userspace operation has returned. A grant can outlive the
original thread. A final release also checks pending flushes from other
CPUs, so an already detached alias cannot be overlooked during reuse.

At 32 bits each ring costs 24 bytes: `24 × N × (N−1)` bytes (144 on
TC275, 288 on SMP4, zero on UP), excluding TCB and per-CPU fields. Push
and pop are O(1); a drain scans N−1 sources plus callback work. Neither
an IPC round trip nor a revoke is guaranteed O(1).

## Reference and budget

Here UP means a uniprocessor build and SMP a multiprocessor build.
In the mesh tables, local and remote describe the server relative to the
caller. The p99 column is the observed 99th percentile of round-trip time.
Background calls are counts over a foreground batch, not calls per second.

Reference: TC275 Lite, three CPUs, CPU clock 200 MHz, STM0 100 MHz.
Before changing scheduling, `silicon_smp_ipc` checked all six directed
edges (16 rounds, including the ring), then took 128 round trips per pair
after eight warmups. CPU0 was the caller; CPU2 supplied background calls.

| Server | Load | Background calls | Median µs | p99 µs | Max µs |
|---|---|---:|---:|---:|---:|
| CPU0 | idle | 0 | 104.13 | 120.93 | 123.64 |
| CPU1 | idle | 0 | 109.95 | 112.40 | 112.67 |
| CPU0 | competing | 1294 | 522.28 | 1709.51 | 2207.59 |
| CPU1 | competing | 128 | 97.78 | 114.59 | 114.72 |

Target: improve local median without increasing idle remote p99 by more
than 10%. Report missed targets, including background throughput. The
observed maximum is not a worst-case execution time guarantee.

Before migration, `bitmap_rt` took the same spinlock on all CPUs, including
for an uncontended peek on syscall exit. The IPC lock covered both queues
of a dual waiter. Every synchronous cross-call contended on a single slot
per target. The measured user cost includes entry, dispatch and exit;
the CCNT router profile is a different ELF. Do not subtract those builds
to estimate contention.

## TC275 results

With the same mesh harness, six edges and the ring passed. The first
candidate had a 129.52 µs idle remote p99. Inlining the small ring and
publication primitives in the otherwise `-fno-inline` kernel gave:

| Server | Load | Background calls | Median µs | p99 µs | Max µs |
|---|---|---:|---:|---:|---:|
| CPU0 | idle | 0 | 78.05 | 89.33 | 89.39 |
| CPU1 | idle | 0 | 104.40 | 115.83 | 115.95 |
| CPU0 | competing | 256 | 167.68 | 179.60 | 179.70 |
| CPU1 | competing | 128 | 122.24 | 148.75 | 148.75 |

The idle local median fell 25.0%; idle remote p99 rose 3.1%, within the
10% budget. Remote p99 under competition rose 29.8% with 128 background
calls in both runs. Local competition completed fewer background calls
(1294 → 256); do not interpret the foreground speedup as a throughput
gain. CPU0 is a shared service point. These runs do not isolate trap,
dispatch, lock wait or IPI cost individually.

### Separate syscall benchmark

TC275 Lite, GCC 13.4.1, 200 MHz CPU, 100 MHz STM0. The three captures
are `tc275-before-heap`, `tc275-heap-ready` and `tc275-ipiq-inline`.
UP `MMAP/anon256` median went from 19.04 to 18.47 to 16.68 µs. The
second capture is the reference before the SMP redesign. Between the second and
third captures zeroing moved to boot and final release. The map/unmap
deltas therefore include that change. The user profiles include waiting
and scheduling; these are not the mesh workload above.

| STM0 scenario (128 samples) | Median µs, before → after | p99 µs | Max µs |
|---|---:|---:|---:|
| UP local EP_CALL | 67.56 → 59.01 | 77.75 → 67.17 | 77.75 → 67.17 |
| UP MUNMAP 256 | 28.95 → 30.02 | 39.25 → 38.31 | 39.34 → 38.31 |
| SMP THREAD_SELF | 12.46 → 9.53 | 12.67 → 9.64 | 12.67 → 9.64 |
| SMP local EP_CALL | 112.35 → 82.75 | 130.45 → 96.00 | 132.59 → 96.17 |
| SMP remote EP_CALL | 127.245 → 105.62 | 145.98 → 117.33 | 146.55 → 117.47 |
| SMP MMAP 256 | 29.22 → 24.855 | 29.71 → 37.11 | 32.17 → 37.21 |
| SMP MUNMAP 256 | 45.88 → 44.40 | 64.06 → 55.76 | 64.21 → 57.00 |
| SMP MEM_REVOKE 256 | 27.015 → 23.28 | 27.55 → 34.92 | 27.62 → 35.51 |

Not all tails improved. Also, in the instrumented SMP router build the
median `THREAD_SELF` rose from 556 to 585 cycles despite a faster user
round trip. Local/remote `EP_CALL` fell from 3224/3743 to 1983/2197
cycles. SMP `MUNMAP` for 64/256/1024 bytes took 43.52/44.40/48.11 µs
in userspace; scrubbing remains proportional to bytes released.

| User-profile ELF section | UP bytes, before → after | SMP bytes, before → after |
|---|---:|---:|
| Kernel text | 25920 → 25216 | 27968 → 28480 |
| Kernel data + BSS | 9064 → 11656 | 22048 → 24856 |

These are section sizes, not peak RAM or whole-image flash. The single
wheel now occupies kernel BSS instead of user BSS. The SMP linker pool
grew by 4992 bytes; it is distinct from the 64 KiB `USER_HEAP` bank.

### Follow-up: contention and scheduler cost

The same `silicon_smp_ipc` workload on TC275, after the two-level bitmap,
inline per-CPU lookup and TriCore CPU ID/CLZ, and direct access to the
IPC owner's context:

| Server | Load | Background calls | Median µs | p99 µs | Max µs |
|---|---|---:|---:|---:|---:|
| CPU0 | idle | 0 | 67.17 | 77.14 | 77.16 |
| CPU1 | idle | 0 | 87.38 | 97.14 | 97.18 |
| CPU0 | competing | 135 | 101.58 | 145.16 | 145.20 |
| CPU1 | competing | 128 | 97.80 | 118.19 | 118.19 |

With 128 competing calls in each remote run, p99 fell 20.5% from 148.75 µs.
It remains 3.1% above the original 114.59 µs lock-based result. Local
competition completed 135 rather than 256 background calls over a shorter
foreground batch. The counts are not rates; this does not establish a local
throughput or fairness improvement. CPU0 still serializes IPC and timers.

An experiment doing eight ACK probes per inbox scan raised remote loaded
p99 to 172.96 µs (143 background calls); it was discarded. Keeping the
original service policy but optimizing per-CPU and owner access gave
123.63 µs (142 calls) before the bitmap/CLZ change. The combined result
is not attributable to the bitmap alone. The SMP user ELF disassembly
shows two `clz` instructions in `bitmap_rt_peek_next` and no out-of-line
calls to `ulmk_percpu` or `ulmk_arch_cpu_id`.

Separate syscall captures, `tc275-ipiq-inline` → `tc275-rq-two-level`:

| STM0 scenario | Median µs | p99 µs | Max µs |
|---|---:|---:|---:|
| UP local EP_CALL | 59.01 → 49.17 | 67.17 → 55.46 | 67.17 → 55.51 |
| SMP THREAD_SELF | 9.53 → 7.01 | 9.64 → 7.11 | 9.64 → 7.11 |
| SMP local EP_CALL | 82.75 → 71.82 | 96.00 → 82.45 | 96.17 → 82.60 |
| SMP remote EP_CALL | 105.62 → 91.895 | 117.33 → 92.28 | 117.47 → 92.33 |
| SMP MMAP 256 | 24.855 → 22.01 | 37.11 → 31.44 | 37.21 → 31.68 |
| SMP MEM_REVOKE 256 | 23.28 → 20.75 | 34.92 → 29.58 | 35.51 → 30.27 |

Kernel text / data+BSS grew by 64 / 8 bytes UP and 448 / 16 bytes SMP
in the user-profile ELFs, including alignment. Instrumented SMP router
medians for suspend, resume and set-priority rose 17.0%, 16.2% and 12.4%;
their separate user-profile medians fell 11.3%, 12.6% and 13.2%. Keep
those builds distinct when assessing the registry lookup cost.

## Reproduction

Build `silicon_smp_ipc` alone with `--enable-smp` and the TC275 Lite BSP.
Capture `ipc_mesh`, all four `ipc_ticks` rows and `SILICON_SMP_IPC: PASS`.
For the separate [syscall benchmark](../tools/hil/syscall_bench.py), set
`ULMK_HIL_SERIAL` to the kit's UART and use a new directory per run:

```sh
python3 tools/hil/syscall_bench.py ../build/candidate --capture \
    --baseline ../build/tc275-ipiq-inline/benchmark.json
```

Use `tc275-heap-ready/benchmark.json` instead for the pre-IPIQ comparison.

[tests/ipiq_unit](../tests/ipiq_unit/) covers full queues, wrap and coalescing.
It does not establish hardware saturation.
[smp_ipc_mesh](../tests/sdk_suite/smp_ipc_mesh/root_thread.c) exercises
the routes on RISC-V SMP2 and SMP4;
[smp_mem_shootdown](../tests/sdk_suite/smp_mem_shootdown/root_thread.c) covers revocation
and remote control on CPU1. `silicon_smp_smoke` exercises revocation,
suspended and killed waiters on both secondaries. Use QEMU for functional coverage,
never as a timing reference.
