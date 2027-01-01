# The contract between the kernel and an architecture port

[![Leia esta documentação em Português (Brasil)](assets/icons/pt-BR.svg)](arch_api_spec.pt-BR.md)

<!-- doc:reference -->

[Porting](en/porting/index.md) · [Porting guide](arch_porting_guide.md) · [Userspace API](api_spec.md) · [SMP](smp_spec.md)

Use this specification to decide **who owns a decision** and **what must
hold on return**. Sections 1–12 cover the common interface. Sections 13–15
show how the ports satisfy it; their registers and frame formats are not
requirements for a new ISA.

## 1. Find the boundary

The kernel decides which thread runs, which areas it may access and which
notification receives an IRQ. The port implements those decisions on the
local CPU. The board describes the actual memory and devices.

| Location | Responsibility |
|---|---|
| `arch/<isa>/include/ulmk_arch.h` | Types, hardware operations and kernel callbacks. Compare [TriCore](../arch/tricore/include/ulmk_arch.h), [RV32](../arch/riscv/include/ulmk_arch.h) and [Cortex-M](../arch/arm/include/ulmk_arch.h). |
| `include/arch_config.h` within the port | ISA constants, platform selections and protection geometry. |
| `include/ulmk_syscall_abi.h` within the port | Instruction, operands, return register and compiler clobbers. |
| `startup.S`, `vectors.S` or `trap.S`, `ctx_switch.S` | Reset, exception entry and return, suspension and resumption. |
| `arch.c` and backend files | CPU, protection, timer, interrupt and SMP mechanisms. See [source selection](../cmake/arch_sources.cmake). |

## 2. Keep dependencies one-way

Kernel code calls `ulmk_arch_*` through `<ulmk_arch.h>`; it must not name
registers or include port implementation headers. The port extracts hardware
state and calls `ulmk_kern_*` without including kernel internals. Board
hooks implement the [board interface](../include/ulmk/board.h), not scheduler
policy. The links to kernel sources below explain callers, not headers to import.

## 3. Represent state without exposing the ISA

`ulmk_arch_ctx_t ctx` is the first member of the [thread control block
(TCB)](../kernel/include/ulmk_thread_internal.h). Assembly receives a context
pointer. Keep its field offsets synchronized with the type; the rest of the
TCB is private. A saved stack pointer or a frame-chain head can suffice if
it recovers every register required to resume.

`ulmk_arch_irq_key_t` is opaque. Restore it on the same CPU.
`ulmk_spinlock_t` has the static initializer `ULMK_SPINLOCK_INIT`.
The common region descriptor is:

```c
typedef struct {
	uintptr_t base;
	size_t size;
	uint32_t perms;
	uint8_t type;
} ulmk_arch_region_t;
```

`[base, base + size)` is half-open. `perms` combines `ULMK_PERM_READ`,
`WRITE`, `EXEC` and `USER` with the same prefix as in
[microkernel.h](../include/ulmk/microkernel.h). The `ULMK_REGION_*` tags are
`CODE=0`, `DATA=1`, `STACK=2`, `HEAP=3`, `PERIPH=4`, `SHARED=5`, `GRANT=6`.
A tag describes use; it does not authorize access.

## 4. Establish the C environment once

1. On the primary CPU, `_start` masks interrupts and establishes the stack
   and any prerequisites for a C call. It enters `void ulmk_kern_start(void)`
   and never resumes.
2. [Common startup](../kernel/init/init.c) calls `void ulmk_board_init(void)`
   **before** relocating `.data` or clearing `.bss`. The hook may set flash
   wait states, clocks or external RAM. It must return without using kernel
   APIs, relying on global RAM contents or enabling interrupts.
3. Common startup copies kernel data, clears kernel BSS, copies user data
   and clears from `_ulmk_user_data_end` to `_ulmk_user_pool_start`.
   `void ulmk_arch_init(ulmk_boot_info_t *info)` can now use RAM. Install
   vectors and local CPU state. Leave the two legacy context-pool fields
   zero. `boot_info` lives in `.user_bss`, not on a private kernel stack.
4. With `ULMK_CONFIG_BOARD_RESOURCES`, startup clears `mem_count`, publishes
   `resources` and `resource_mask`, and clears the available `USER_HEAP`.
   The legacy RAM extent is not a free-memory list.
5. [ulmk_kern_main](../kernel/kernel_main.c) initializes the scheduler, timer
   wheel, IRQ table, protection and allocator. It creates one kernel idle
   thread per CPU and one userspace root on CPU0 (priority 0,
   `ULMK_PRIV_DRIVER`, `ULMK_CAP_ALL`), enables protection, releases
   secondaries and starts scheduling. It never returns.

Applications provide `void ulmk_root_thread(const ulmk_boot_info_t *info)`.
They never call either kernel entry. The board must link strong definitions
of `ulmk_board_init()` and `void ulmk_printk_char_out(char c)`. The latter
must work before scheduling and during fault dumps, without IRQs or IPC.
A build with no setup can select an explicit empty hook.

## 5. Control the local CPU

```c
ulmk_arch_irq_key_t ulmk_arch_cpu_irq_save(void);
void ulmk_arch_cpu_irq_restore(ulmk_arch_irq_key_t key);
void ulmk_arch_cpu_irq_enable(void);
void ulmk_arch_cpu_irq_disable(void);
void ulmk_arch_cpu_idle(void);
void ulmk_arch_cpu_halt(void);
uint32_t ulmk_arch_cpu_id(void);
uint32_t ulmk_arch_cpu_clz(uint32_t val);
```

- `save` masks local IRQs; restore nested keys in reverse order. An inner
  restore must not enable an already masked CPU. Unconditional operations
  are for transitions where the prior state is irrelevant.
- No local IRQ may preempt a syscall, trap or ISR. Use one effective IRQ
  level for tick, IPI and devices. Do not enable interrupts inside handlers.
- Idle enables IRQs and waits or executes a `NOP` if the platform cannot
  wake reliably. It never yields, polls an IPI mailbox or schedules. `halt`
  is terminal; enter it masked.
- `cpu_id` returns the logical CPU. The [bitmap scheduler](../kernel/sched/bitmap_rt.c)
  uses `clz` on two nonzero 32-bit values: the group summary and selected word.

## 6. Build, suspend and release a context

```c
void ulmk_arch_ctx_init(ulmk_arch_ctx_t *ctx, void (*entry)(void *),
		       void *arg, uintptr_t stack_top, ulmk_privilege_t priv);
void ulmk_arch_ctx_switch(ulmk_arch_ctx_t *from, const ulmk_arch_ctx_t *to);
void ulmk_arch_ctx_free(ulmk_arch_ctx_t *ctx);
void ulmk_arch_sched_switch(ulmk_arch_ctx_t *from, const ulmk_arch_ctx_t *to,
			    unsigned int flags);
```

`ctx_init` prepares the requested privilege and aligned stack. The initial
PC must reach [ulmk_user_thread_entry](../kernel/init/user_entry.c) under
the incoming map. It calls `entry(arg)` and `ulmk_thread_exit()` on return.
The port declares its private stack reserve (`ULMK_ARCH_KSTACK_SIZE`) and
whether context construction requires CPU-local resources
(`ULMK_ARCH_CTX_FABRICATE_ON_AFFINITY_CPU`). In the latter case, a remote
thread gets its context on first selection by its own CPU.

The [scheduler](../kernel/sched/sched.c) installs the incoming map and
passes `&pc->startup_ctx` as `from` on first launch. **Do not require a
null `from`.** A normal synchronous switch returns only when the outgoing
thread resumes. Never free live frames; `ctx_free` reclaims port resources
after the thread is off the CPU.

The scheduler calls `ulmk_arch_sched_switch` with `ULMK_SCHED_SWITCH_COOP`
for launch and cooperative suspension, or `ULMK_SCHED_SWITCH_PREEMPT_ISR`
for preemption of a running thread by an interrupt. If the outgoing thread
wins again, there is no port call. ARM and RISC-V switch synchronously;
TriCore stages ISR preemption for **this interrupt's epilogue**. No port
chooses the next thread or defers the work to idle.

## 7. Install only authorized memory

```c
void ulmk_arch_mpu_init(void);
void ulmk_arch_mpu_enable(void);
void ulmk_arch_mpu_disable(void);
void ulmk_arch_mpu_configure(uint8_t prs, const ulmk_arch_region_t *regions,
			     uint8_t count);
void ulmk_arch_mpu_switch(const ulmk_arch_region_t *regions, uint8_t count,
			 uint8_t prs);
bool ulmk_arch_mpu_load(const ulmk_arch_region_t *win);
void ulmk_arch_mpu_flush(void);
bool ulmk_arch_mpu_addr_permitted(uintptr_t addr, size_t size, uint32_t perms);
```

`init` establishes local protection state. The common main calls it even
if a port also initializes protection earlier. `enable` and `disable` depend
on the hardware; not every backend has a master switch. `prs` is logical
(0 kernel, 1 user/driver). `configure` is a compatibility hook; the scheduler
uses `switch`. Current `addr_permitted` implementations return `true` and
**do not validate syscall pointers**.

1. On a change of owner, `switch` removes the previous dynamic windows and
   installs the static layout plus the incoming pin (normally the stack).
   A shared selector is not proof of the same owner. There is no blanket
   user mapping of peripherals.
2. On a user protection fault, pass the address and `ULMK_PERM_READ`,
   `ULMK_PERM_WRITE` or `ULMK_PERM_EXEC` to
   [ulmk_kern_mem_fault](../kernel/mem/mem.c). It checks the area and asks
   [ulmk_area_window](../kernel/mem/area.c) for a window inside its bounds.
3. `load` returns true only for a newly installed window. Retry the same
   instruction. If already resident, unencodable or unauthorized, do not
   loop: follow the fault policy in §12.
4. On unmap or revoke, `flush` drops local dynamic windows. A remote owner
   needs a cross-CPU call. Returning to the same map without revocation may
   preserve resident windows.

| Port constant | Effect |
|---|---|
| `ULMK_ARCH_REGION_ALIGN` | Allocation alignment for anonymous areas and stacks. |
| `ULMK_ARCH_MPU_WIN_POW2` | Require naturally aligned powers of two when set. |
| `ULMK_ARCH_MPU_WIN_MIN` / optional `ULMK_ARCH_MPU_WIN_MAX` | Minimum granule and maximum span around the fault. |
| `ULMK_ARCH_MPU_EAGER_PHYS` | Without a reliable fault address, statically cover stacks and pin one physical area instead. Update it on map, switch and revoke. |

## 8. Deliver device IRQs

```c
void ulmk_arch_irq_vectors_init(uintptr_t trap_table, uintptr_t irq_table,
				uintptr_t isr_stack_top);
void ulmk_arch_irq_src_configure(uint8_t srpn, uint8_t priority, uint8_t cpu_id);
void ulmk_arch_irq_src_register(uint8_t srpn, uint32_t src_reg_addr);
void ulmk_arch_irq_src_enable(uint8_t srpn);
void ulmk_arch_irq_src_disable(uint8_t srpn);
void ulmk_arch_irq_src_ack(uint8_t srpn);
bool ulmk_arch_irq_src_is_pending(uint8_t srpn);
void ulmk_arch_irq_src_trigger(uint8_t srpn);
bool ulmk_arch_irq_attach_call(ulmk_irq_attach_fn_t fn, void *data,
			       const ulmk_arch_region_t *regions, uint8_t count);
```

Install applicable tables and exception stacks before accepting IRQs.
`srpn` is a logical source ID. Configure routing separately from enabling
delivery. Hardware bindings use `register` for the source address. Pending
queries and synthetic test triggers depend on controller support.
If `ULMK_CONFIG_BOARD_IRQ_CTRL` is set, the kernel connects and disconnects
board routing at bind and detach.

[IRQ dispatch](../kernel/irq/irq.c) ignores absent or disabled bindings.
Normally it masks the source and signals a notification. The server waits,
clears the peripheral condition, then calls `ulmk_irq_ack()` to reopen the
line. Completing a controller request alone cannot clear a level at the device.

With `ULMK_CONFIG_IRQ_ATTACH`, a driver with `ULMK_CAP_IRQ` can register
a short privileged callback. The kernel sets per-CPU owner, source and
`in_irq_attach`, then passes the owner's stack descriptor if present.
This is not a guarantee of an isolated owner map. Only bounded register
work belongs here: no waits, logging, ROM calls, cache maintenance or
syscalls (the router returns `ULMK_EPERM`). `true` requests kernel ACK
and notification; `false` leaves rearming to the callback without notification.
An attach fault uses the owner-fault path, not a normal `false` return.

## 9. Keep hardware ticks distinct from software time

`ulmk_tick_start()` requests `ulmk_arch_tick_init(uint32_t tick_hz)` once
on the primary path, using `ULMK_CONFIG_TICK_HZ`. Secondary startup calls
the local hook too. Do not arm a primary timer from the first context load.

`ulmk_kern_timer_tick()` calls `ulmk_arch_tick_ack()`, advances time through
`ulmk_kern_timer_pulse()` and checks for preemption if a current thread
exists. Only CPU0 advances the software wheel, even with per-CPU compares.
`ulmk_arch_timer_wheel_cpu()` is a legacy selector, not ownership policy.
For batched interrupts, a port may acknowledge first and use `pulse` alone;
it must then dispatch once after the batch.

## 10. Order shared operations and expose optional facilities

```c
uint32_t ulmk_arch_atomic_cas(volatile uint32_t *ptr,
			      uint32_t expected, uint32_t desired);
uint32_t ulmk_arch_atomic_add(volatile uint32_t *ptr, uint32_t val);
void ulmk_arch_spin_lock(ulmk_spinlock_t *lock);
void ulmk_arch_spin_unlock(ulmk_spinlock_t *lock);
ulmk_arch_irq_key_t ulmk_arch_spin_lock_irqsave(ulmk_spinlock_t *lock);
void ulmk_arch_spin_unlock_irqrestore(ulmk_spinlock_t *lock,
				      ulmk_arch_irq_key_t key);
```

Both atomics return the old value. CAS writes only on equality. Verify the
implementation's scope: local masking alone is insufficient for shared SMP
state. Use native lock-free operations for cross-CPU synchronization.
UP spin operations are no-ops; the keyed pair still saves and restores IRQs.

`ulmk_arch_cycle_enable()` and `ulmk_arch_cycle_read()` expose per-CPU
32-bit samples for syscall WCET. `ULMK_ARCH_HAS_CACHE` gates driver range
operations `ulmk_arch_dcache_clean`, `invalidate` and `clean_invalidate`
with `(void *addr, size_t len)`. Without support the [router](../kernel/syscall/syscall_router.c)
returns `ULMK_ENOTSUP` to authorized callers. The port also exposes
`ulmk_arch_cache_enable()`, D-cache `_all` variants and
`ulmk_arch_icache_invalidate_all()`; check the backend for actual support.

## 11. Bring CPUs online and deliver work

`ULMK_NR_CPUS` is one in UP, otherwise `ULMK_ARCH_NUM_CPU` (must exceed
one). `ulmk_thread_attr_t.cpu` fixes affinity for life. Each CPU owns its
runqueue. CPU0 owns IPC and timeouts. See [SMP ownership](smp_spec.md).

```c
void ulmk_arch_smp_park(void);
void ulmk_arch_smp_mark_ready(void);
void ulmk_arch_start_secondary(uint32_t cpu_id, void (*entry)(void));
void ulmk_arch_secondary_init(void);
void ulmk_arch_secondary_mark_ready(void);
void ulmk_arch_send_ipi(uint32_t cpu_id);
void ulmk_arch_ipi_clear_self(void);
void ulmk_arch_ipi_note_enter(void);
void ulmk_arch_ipi_pulse_self(void);
```

Park early arrivals. After shared initialization the primary marks ready
and starts each secondary at `ulmk_kern_secondary_main()`. Set up local
vectors, protection, IPI reception and tick. The scheduler publishes
`current` before `online` and `secondary_mark_ready()`. Preserve pending
reschedules across that transition.

Each directed pair has a [request queue](../kernel/sched/xcall.c) in
coherent RAM. Publish with release, order RAM before the hardware IPI,
clear the source before draining and consume with acquire. A pulse is not
a count. If the budget runs out, `ipi_pulse_self()` must cause a real
interrupt. `ipi_note_enter()` is a port hook, not a polling mechanism.

## 12. Return through the correct gateway

The [kernel callbacks](../kernel/kernel_main.c) separate making a thread
ready from switching to it. A wake uses `ulmk_sched_enqueue()`; blocking
changes thread state. Request rescheduling as needed. Ordinary syscall and
IRQ paths switch only at exit via `ulmk_kern_sched_dispatch(bool from_isr)`.

| Entry | Required exit behavior |
|---|---|
| Syscall | Capture the number and four words before C clobbers them. Call `ulmk_kern_trap_syscall(uint8_t tin, uint32_t args[4])`, dispatch `false`, then `ulmk_kern_syscall_ret_resolve(ret)` for the resumed caller. Store the final 32-bit value. |
| Device IRQ | Call `ulmk_kern_irq_dispatch(uint8_t srpn)`, finish controller work, dispatch `true` before restoring registers. |
| Full tick | `ulmk_kern_timer_tick()` already includes exit dispatch. |
| Dedicated IPI | Clear first. `ulmk_kern_ipi_from_isr()` services requests and dispatches when `current` exists. |
| Shared IPI vector | `ulmk_kern_ipi_resched()` services requests and asks for rescheduling. The common ISR still needs its final dispatch. |
| Unresolved thread fault | `ulmk_kern_trap_recoverable()` removes the offending thread; during attach, handle the binding owner. Do not resume the failed instruction. |
| Unisolatable fault | Preserve hardware diagnostics in the port, then `ulmk_kern_trap_panic()`; no return. |

Restore the resumed thread's protection before returning to userspace.
Ports that need to reapply it call `ulmk_kern_trap_mpu_restore()`. A
successful lazy fault returns directly with its new window intact.

## 13. TriCore implementation notes

### 13.1. Reset and first context

[startup.S](../arch/tricore/startup.S) handles the primary watchdog without
`CALL`, sets A10, clears PSW.IS, builds FCX/LCX and loads A0/A1/A8/A9 before
C. Each core needs its own 64-byte-aligned DSPR pool of 64-byte context save
areas (CSAs). [arch.c](../arch/tricore/arch.c) installs BTV, BIV and ISP.
Respect CPU EndInit around protected writes, including on standalone reset.

`ctx->pcxi` names a lower CSA (UL=0). Its word 0 links the upper CSA with
UL=1 and PIE=1 so `RFE` restores interrupts. Lower words 8/9 carry A4/A5
(entry/argument); lower word 1 and upper word 3 name `ulmk_user_thread_entry`
in `.user_runtime`. Upper words 1/2 hold PSW/A10. Set IS=0, CDC=0, inherit
CDE and GW, set IO to 0/1/2 for user/driver/kernel and PRS to 1/1/0.

### 13.2. Switch and reclamation

[ctx_switch.S](../arch/tricore/ctx_switch.S) saves the lower context after
`CALL` saved the upper. The central exchange is:

```asm
disable
svlcx
mfcr    %d0, 0xFE00
st.w    [%a4] 0, %d0
ld.w    %d0, [%a5] 0
dsync
mtcr    0xFE00, %d0
isync
```

Clear live CDC before `rslcx` and `rfe` to avoid NEST. The ISR epilogue
consumes per-CPU `g_preempt_old_ctx`/`g_preempt_new_ctx` with the lower
context already saved. Both paths cost O(1), without a C post-save call.
CPU ID and CLZ are inline to avoid extra upper CSAs.

`ctx_free` walks the dead chain in O(depth) and splices it onto FCX. Mask
every link including the head to PCXS/PCXO (`0x000fffff`). A stale UL bit
can cause class 3 TIN 6 on the next `RSLCX`. See the [early CSA case](../tests/sdk_suite/arch_whitebox/ctx_early_tricore/).

### 13.3. Interrupts and protection

[vectors.S](../arch/tricore/vectors.S) uses identical 32-byte IRQ slots:
the CPU forms `BIV | (PIPN << 5)`, so slots can alias. Read `ICR.CCPN`
for the SRPN. Enter supervisor PRS 0 before accessing CSAs. Source addresses
and SRE come from the board. A hardware bind preserves the existing TOS.

For class 1 MPR/MPW (TIN 2/3) outside attach, the lazy path checks the
saved PSW, requires nonzero DSTR, reads DEADD and clears DSTR before asking
the kernel. Unresolved class 0/1 user faults are isolatable. Class 3,
including FCD (TIN 1) and FCU (TIN 4), has no warning-and-continue path.
See [QEMU limits](../arch/tricore/quirks/qemu/README.md).

### 13.4. Class 6 syscall ABI

The vector saves D15 (TIN) and D4–D7 in 20 bytes before C, passing the frame
pointer in D4. The gateway raises CCPN to 255 and returns the result in D2.
`RFE` restores the upper context only. The [ABI macros](../arch/tricore/include/ulmk_syscall_abi.h)
mark argument registers `"+d"` and account for all other lower scratch
registers (D0–D7, A2–A7). Otherwise optimized consecutive calls such as
`ulmk_ep_reply_recv()` may reuse a destroyed D6.

### 13.5. TC275 SMP versus a second UP image

On `tc275_lite` SMP, [smp.c](../arch/tricore/smp.c) uses GPSR SETR and
SRB TRIG. TOS 0/1/2 selects CPU0/1/2; 3 selects DMA. Sharing STM0 compares
raced on silicon. Each CPU uses CMP0 on its own STM at `0xF0000000`,
`0xF0000100` or `0xF0000200` and its own `SRC_STMx_SR0`. Only CPU0 advances
timeouts. QEMU TriCore is UP.

Leave `ULMK_TRICORE_BOOT_CPU` undefined for primary and SMP images. An
independent UP image sets it to 1 or 2 in **both C and assembly**, uses
`ULMK_ARCH_NUM_CPU=1`, disables SMP and reserves `ULMK_BOARD_REMOTE_TICK_BASE`
and `ULMK_BOARD_REMOTE_TICK_SRC`. Check physical ID before touching RAM.
Keep the entire CSA pool in one global DSPR segment. Skip the primary
watchdog hook; initialize only local watchdog/EndInit, not PLL, Safety WDT,
host heap or shared peripherals. Scheduling, wheel and ISR handoff use
logical CPU0; pre-route hardware lines to the physical CPU.

The `DUAL-UP` and `DUAL-BENCH` profiles in `ulmk_assymetric/tests/tc275/`
use the CPU2 port in `ulmk_boards/tc275_lite/amp/remote/`. CPU1 stays
parked. STM0 ticks CPU0, STM1 ticks CPU2 and GPSR21/GPSR01 signal messages.
STM2 measures elapsed time only. The early case checks objects and invalid
configurations; hardware must confirm tick, preemption and IPC.

## 14. RV32 implementation notes

[RV32 in detail](arch/riscv_implementation.md) covers the M-mode kernel,
U-mode users and drivers, `ecall` (`a7`, `a0`–`a3`, result `a0`), PMP or
Sv32, CLINT/PLIC and CLIC. [trap.S](../arch/riscv/trap.S) reserves 148
bytes on the thread stack. The [64-byte switch frame](../arch/riscv/ctx_switch.S)
preserves a suspended C continuation; the trap epilogue restores all
integer registers except the syscall result and returns with `mret`.

## 15. Cortex-M implementation notes

The ARM port is UP. [Startup](../arch/arm/startup.S) reloads MSP, sets VTOR
to the [vector table](../arch/arm/vectors.S) and optionally enables CP10/11.
With `ULMK_ARCH_HAVE_FPU`, disable automatic and lazy stacking; the
[switch](../arch/arm/ctx_switch.S) saves S0–S31 and FPSCR explicitly.

Each thread has a private kernel stack (MSP) above its user stack (PSP).
The synchronous switch saves R4–R11, LR, PSP, CONTROL and PRIMASK. There
is no PendSV switch. The first launch passes `g_arm_first_launch` through
`SVC #ULMK_ARCH_SVC_LAUNCH` to [Handler mode](../arch/arm/trap.S).
The basic eight-word frame returns via `0xFFFFFFFD`. Drivers and users run
in unprivileged Thread mode. [SVC dispatch](../arch/arm/arch.c) decodes
the immediate at stacked PC minus two, reads R0–R3 and returns R0.
SysTick and [NVIC](../arch/arm/irq.c) IRQs share the SVC priority.

`ULMK_ARCH_ARMV8M` selects [PMSAv7](../arch/arm/mpu_v7m.c) (M4F/M7,
RBAR/RASR, exact subregions) or [PMSAv8](../arch/arm/mpu_v8m.c) (M33,
RBAR/RLAR and MAIR). User text and RAM are static, stacks pinned and other
windows loaded on demand. The [AN500](../boards/qemu_mps2_an500/) models
M7; `ULMK_BOARD_ENABLE_CPU_CACHE` controls [cache support](../arch/arm/cache.c).
The Secure AN505 also needs [early PPC setup](../boards/qemu_mps2_an505/board_init.c)
even without service threads: the bus can silently ignore unprivileged
accesses despite a valid MPU mapping.
