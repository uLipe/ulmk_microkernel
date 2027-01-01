# Port ulmk to a new architecture

[![Leia esta documentação em Português (Brasil)](assets/icons/pt-BR.svg)](arch_porting_guide.pt-BR.md)

<!-- doc:reference -->

[Porting](en/porting/index.md) · [Architecture contract](arch_api_spec.md) · [Build system](build_system_spec.md) · [Linker](linker_spec.md)

First decide whether you need a port. A different UART, memory map, timer
clock or interrupt route usually needs a **board profile**. A different
exception return, calling convention or protection mechanism needs work
in `arch/`. A new protection backend can often share an existing port.

Start with one CPU, one board and a way to print a character before the
scheduler runs. Bring up a protected root thread before enabling SMP.
Each step below names an observable result so that a failed launch can be
traced to one boundary.

## 1. Define the deliverables

Use this as a checklist, not a requirement to split files identically:

```text
arch/<isa>/
    include/arch_config.h
    include/ulmk_arch.h
    include/ulmk_syscall_abi.h
    startup.S
    vectors.S or trap.S
    ctx_switch.S
    arch.c
    linker/prologue.ld.in
    linker/vectors.ld.in       (if needed)
cmake/toolchain-<isa>-gcc.cmake
<board>/
    board.cmake
    board_config.h
    dts/board.dts              (resource-aware profile)
    memory.ld
    board_init.c
    board_console.c
    board_services.c
```

Read one complete [contract header](../arch/riscv/include/ulmk_arch.h)
and compare its callers in the [scheduler](../kernel/sched/sched.c).
The kernel sees `<ulmk_arch.h>`, not ISA instructions. The port sees
`ulmk_kern_*` callbacks, not private kernel headers. The board supplies
physical constants. Do not put board addresses in the common scheduler or
the ISA defaults.

## 2. Describe the board and the ABI

In `board.cmake`, set `UL_BOARD_ARCH`, `ULMK_BOARD_CPU`, sources, board
include paths and CPU flags. Use the same ABI in C, assembly, the linker
driver and SDK consumers. For emulation describe the machine, CPU and extra
QEMU arguments. See the [virt profile](../boards/qemu_riscv_virt/board.cmake).

For a resource-aware board, follow its [device tree](../boards/qemu_riscv_virt/dts/board.dts).
Name physical ranges with `ulmk,name`. Add a stable `ulmk,id` and `ulmk,kind`
only to resources intended for delegation. For instance, expose a counter
without exposing the kernel compare register. The [resource generator](../tools/gen_resources.py)
produces `ulmk/resources.h`, `resources.c` and `resources.ld`.
[board.h](../include/ulmk/board.h) supplies `ulmk_board_resource_mask()`.
If `ULMK_RESOURCE_PROBE_MASK` is nonzero, implement `ulmk_board_ready_resources()`
to report which probes succeeded.

`board_config.h` defines controller choices, clocks, CPU count and platform
quirks. [gen_config.py](../tools/gen_config.py) produces `ulmk/platform.h`
from it and `ulmk/config.h` from build options. Consume the platform header
in the port's `arch_config.h`. Keep ISA offsets, frame sizes and encoding
limits there. Do not edit generated files.

For example, the following geometry describes naturally aligned, power-of-two
windows with an eight-byte minimum; it is not a universal MPU layout:

```c
#define ULMK_ARCH_REGION_ALIGN	64
#define ULMK_ARCH_MPU_WIN_POW2	1
#define ULMK_ARCH_MPU_WIN_MIN	8u
```

Define `ulmk_arch_ctx_t`, `ulmk_arch_irq_key_t`, `ulmk_spinlock_t` and
`ulmk_arch_region_t` as specified in the [architecture API](arch_api_spec.md).
For a stack-based switch the saved handle can be as small as:

```c
typedef struct {
	uint32_t sp;
} ulmk_arch_ctx_t;
```

That example assumes a 32-bit SP and a complete saved frame elsewhere.
Keep `ctx` first in the TCB. Record offsets shared with assembly. Define
`ULMK_SYSCALL_0` through `ULMK_SYSCALL_4` against the [syscall numbers](../include/ulmk/syscall_nr.h);
describe all changed registers and memory to the compiler. Include the result
structures expected by the [ABI redirector](../include/ulmk/syscall_abi.h).

## 3. Connect the build before writing reset code

[Board resolution](../cmake/board_resolve.cmake) reads the profile.
Register the ISA and toolchain in [arch.cmake](../cmake/arch.cmake);
an explicit toolchain alone does not bypass the supported-ISA check.
Use the actual compiler triple. This excerpt follows the
[RV32 toolchain](../cmake/toolchain-riscv-gcc.cmake):

```cmake
include("${CMAKE_CURRENT_LIST_DIR}/board_resolve.cmake")
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR riscv32)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(triple "riscv-none-elf")
find_program(CMAKE_C_COMPILER "${triple}-gcc" REQUIRED)
find_program(CMAKE_ASM_COMPILER "${triple}-gcc" REQUIRED)
find_program(CMAKE_OBJCOPY "${triple}-objcopy" REQUIRED)
find_program(CMAKE_SIZE "${triple}-size" REQUIRED)
set(CMAKE_C_FLAGS_INIT "-ffreestanding -fno-builtin")
set(CMAKE_ASM_FLAGS_INIT "-ffreestanding")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-nostartfiles -Wl,--gc-sections")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
```

In [arch_sources.cmake](../cmake/arch_sources.cmake), put mechanisms in
`ULMK_ARCH_KERNEL_SOURCES` and reset/board-side objects in
`ULMK_ARCH_EXE_SOURCES`. Check both [demo and SDK targets](../CMakeLists.txt):
the SDK packages kernel and board archives separately. Make required hooks
strong; use a build-selected stub for an empty board hook. Gate optional
hooks by configuration. A weak reference may fail to extract an archive member.

**Checkpoint:** a clean configure selects the right compiler, port headers,
protection backend and board for both archives. Reject unsupported combinations
in [config.cmake](../cmake/config.cmake).

## 4. Make the linker agree with reset

Keep generic sections in [linker/kernel](../linker/kernel/), ISA fragments
under `arch/<isa>/linker/` and physical banks in the board. With DTS,
`resources.ld` supplies `MEMORY`; legacy boards supply it in `memory.ld`.
Provide `KERNEL_FLASH`, `KERNEL_RAM`, `SHARED_RAM` and `PERIPH` plus any
boot-header alias required by the chip. These example settings are from
[virt](../boards/qemu_riscv_virt/memory.ld):

```ld
ULMK_KERNEL_STACK_SIZE = 0x1000;
ULMK_ISR_STACK_SIZE    = 0x0800;
ULMK_MPU_ALIGN         = 64;
HAVE_CSA               = 0;
HAVE_SMALL_DATA        = 0;
HAVE_BMHD              = 0;
```

Use the linker's real format and architecture in `prologue.ld.in`.
`ENTRY` names the entry point; `EXTERN` forces archive extraction:

```ld
OUTPUT_FORMAT("elf32-littleriscv")
OUTPUT_ARCH(riscv)
ENTRY(_start)
EXTERN(_start)
```

[generate_ld.py](../cmake/generate_ld.py) prefers board vector fragments,
then architecture fragments, then common defaults. Use `KEEP` for reset and
vectors. Verify actual reset fetches, not just ELF entry: [Cortex-M](../arch/arm/linker/vectors.ld.in)
needs initial MSP and PC in the vector table first; [RV32](../arch/riscv/linker/vectors.ld.in)
places startup first. Register extra sections only when needed, as for
[CSA pools](../arch/tricore/linker/csa_pool.ld.in), `ULMK_CSA_POOL_SIZE`,
secondary pools and small data. `HAVE_BMHD` selects a chip boot header.

**Checkpoint:** inspect the generated script and link map. Check stack
alignment, vector spacing, load versus run addresses and region boundaries.
The user entry trampoline must be executable without kernel privileges.

## 5. Reach the common boot path

Mask interrupts, set an ABI-aligned kernel SP and prepare only the resources
needed to execute C. Transfer control to `ulmk_kern_start`. For example, this
is the primary path of [RV32 reset](../arch/riscv/startup.S), with secondary
selection omitted:

```asm
csrci   mstatus, 0x8
la      sp, _ulmk_kernel_stack_top
andi    sp, sp, -16
j       ulmk_kern_start
```

On [TriCore](../arch/tricore/startup.S), build the free CSA chain before
any `CALL` and load the small-data anchors. On [Cortex-M](../arch/arm/startup.S),
install VTOR and prepare the selected FP ABI. These are CPU prerequisites,
not reasons to duplicate the C runtime.

[ulmk_kern_start](../kernel/init/init.c) calls `ulmk_board_init()` **first**.
Use raw hardware and constants only; no initialized RAM, assumed-zero BSS,
kernel calls or interrupt enable. Return to common code, which performs:

| Operation | Linker symbols |
|---|---|
| Copy kernel data | `__ulmk_kernel_data_load` into `[_ulmk_kernel_data_start, _ulmk_kernel_data_end)` |
| Clear kernel BSS | `[_ulmk_kernel_bss_start, _ulmk_kernel_bss_end)` |
| Copy user data | `__ulmk_user_data_load` into `[_ulmk_user_data_start, _ulmk_user_data_end)` |
| Clear user BSS and padding | `[_ulmk_user_data_end, _ulmk_user_pool_start)` |

Only then does `ulmk_arch_init(info)` install local state and return. Common
startup finalizes board resources and calls `ulmk_kern_main(info)`.
Provide `ulmk_printk_char_out()` for early diagnostics. Start userspace
services separately from `ulmk_root_thread()`, never from the reset hook.

**Checkpoint:** the [boot BSS case](../tests/sdk_suite/boot_bss/) should see
initialized and cleared data. If no character appears, check reset placement,
stack, early hooks and the actual console symbol before debugging IPC.

## 6. Launch and resume a thread

Implement CPU masking, nested save/restore, idle, halt, CPU ID and CLZ.
Fabricate a context for `ulmk_user_thread_entry(entry, arg)` at the requested
privilege. It exits if the entry returns. First launch saves into a real
startup context; it need not pass `NULL`. Reclaim only inactive contexts.

Declare `ULMK_ARCH_KSTACK_SIZE` in bytes (zero for no private reserve) and
`ULMK_ARCH_CTX_FABRICATE_ON_AFFINITY_CPU` in `arch_config.h`. Set the latter
only if a remote creator cannot build the context. Implement both reasons
for `ulmk_arch_sched_switch` as specified in the [port contract](arch_api_spec.md).
Keep local interrupts masked until the port's first launch transition.

For a software switch, preserve the full callee-save set and return address,
store the old SP, load the new SP and unwind the incoming frame. An
asynchronous trap must also preserve interrupted scratch registers.

- [ARM example](../arch/arm/ctx_switch.S): `push {r4-r11, lr}` is only the
  beginning. Preserve PSP, CONTROL, PRIMASK and optional FP state on the
  thread's private MSP. First launch needs Handler mode.
- [TriCore example](../arch/tricore/ctx_switch.S): `svlcx` completes the
  saved context. Exchange PCXI with `dsync` before `mtcr` and `isync`
  afterwards. Clear live CDC before `rslcx` and `rfe`.

**Checkpoint:** switch away and back at several call depths. If only optimized
builds fail, compare saved offsets, compiler clobbers and stack alignment.
Budget each stack for the deepest handler call chain, including idle under IPI.

## 7. Route traps, interrupts and time

Install vectors and exception stacks before accepting IRQs. Keep local IRQs
masked through the kernel path. Capture arguments before the first C prologue
can overwrite them. A syscall gateway has this essential ordering:

```c
ret = ulmk_kern_trap_syscall(nr, args);
ulmk_kern_sched_dispatch(false);
ret = ulmk_kern_syscall_ret_resolve(ret);
```

Write `ret` into the resumed caller's frame and restore its protection.
Check the return PC: a syscall must continue after the instruction; a
resolved memory fault must retry it.

For device IRQs, implement configure/register, mask/unmask, ACK, pending
query and test trigger as supported. Call `ulmk_kern_irq_dispatch(srpn)`,
complete controller work, then `ulmk_kern_sched_dispatch(true)`. A server
clears the device condition before `ulmk_irq_ack()`. Use one IRQ level.
If a switch requires assembly, stage it for the current epilogue.

Implement `ulmk_arch_tick_init()` and `ulmk_arch_tick_ack()` using the
board's clock. Start the primary tick with `ulmk_tick_start()`. A full
`ulmk_kern_timer_tick()` already acknowledges and dispatches. For a batch
use hardware ACK and `ulmk_kern_timer_pulse()` followed by one common exit.
Never poll for elapsed time or ask idle to run the scheduler.

**Checkpoint:** [preemption](../tests/sdk_suite/preempt/) and
[notification timeouts](../tests/sdk_suite/notif_timeout/) must work even when
the interrupted thread does not yield. Check the restored interrupt mask,
timer rearm and exit dispatch if time stops.

## 8. Protect the incoming thread

Encode static user text and RAM exactly. Pin the stack unless already
covered. Keep MMIO out of the static user map. On an owner change discard
dynamic windows. For a user protection fault, extract address and access,
call `ulmk_kern_mem_fault()` and retry only on success. An already live or
unrepresentable window is not success. Route isolated faults to
`ulmk_kern_trap_recoverable()` and fatal ones to `ulmk_kern_trap_panic()`.

**Checkpoint:** exercise [more areas than slots](../tests/sdk_suite/mem_many_areas/),
[revocation](../tests/sdk_suite/mem_revoke/) and [fault policy](../tests/sdk_suite/fault_policy/).
If the hardware lacks a fault address, document any reduced guarantees as in
the [TriCore QEMU profile](../arch/tricore/quirks/qemu/TRAP_LIMITATIONS.md).

## 9. Add SMP only after UP works

Provide coherent kernel RAM, aligned lock-free 32-bit publication, real
cross-CPU spinlocks and an interrupt that wakes each target. A local IRQ
mask cannot serialize another CPU. CAS and add must return the old word.
Inspect generated instructions before trusting compiler atomics.

Park secondary CPUs on private stacks. Release them only after shared
startup; enter `ulmk_kern_secondary_main()` for local initialization.
Publish `current` before ready. Preserve fixed affinity and pending wakes.
Only CPU0 advances software timeouts, even with a timer on every CPU.

Publish queue entries with release, order RAM before the IPI write, clear
the source before consuming with acquire and implement a real self-pulse
for remaining work. Follow [SMP ownership](smp_spec.md) and test
[remote revocation](../tests/sdk_suite/smp_mem_shootdown/) as well as wakeups.

## 10. Validate the shipped interface

Add the compiler, QEMU invocation and board selection to
[dev.py](../tools/dev.py) and [sdk_case.mk](../tests/sdk_suite/sdk_case.mk).
Check [SDK packaging](../tools/sdk_build.sh), cache keys for incompatible
options and any [white-box architecture rules](../tests/arch/). SDK cases
link the distributed archives; do not duplicate kernel source lists in each
case. White-box `integ` uses `gen_config`; the SDK generates its own headers.

Run from the repository root through the development container wrapper.
This example uses a supported UP board; substitute the new profile once
the runner recognizes it:

```bash
BOARD=boards/qemu_riscv_virt
python3 tools/dev.py tests unit --board "$BOARD"
python3 tools/dev.py tests e2e --board "$BOARD"
python3 tools/dev.py build --board "$BOARD" --clean --no-components --component hello_world
python3 tools/dev.py build qemu --board "$BOARD"
python3 tools/dev.py build --board "$BOARD" --clean --no-components --component ping_pong
timeout --kill-after=5 25 python3 tools/dev.py build qemu --board "$BOARD"
```

Require a greeting and clean simulator exit for `hello_world`. `ping_pong`
needs the sibling `ulmk_apps`; it runs continuously, so require
`ping_pong: round` before the timeout. Build them separately: each owns the
root thread. Repeat on `qemu_tc3xx`, `qemu_riscv_virt`, `qemu_mps2_an500`
and `qemu_mps2_an505`. Check individual skips as well as the final result.

Keep architecture-specific checks separate:

```bash
python3 tools/dev.py tests integ --test sdk_suite/arch_whitebox/ctx_early_tricore
python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt --include-smp
python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt_smp4 --include-smp4
```

These SMP jobs are RV32-only. See the [RV32 walkthrough](arch/riscv_implementation.md)
for Sv32 and the distinction between simulation and hardware. Record which
board, ABI, protection backend and CPU count each result actually covers.
