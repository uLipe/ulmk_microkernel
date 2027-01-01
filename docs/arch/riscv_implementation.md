# RISC-V RV32: from reset to a protected thread

[![Leia esta documentação em Português (Brasil)](../assets/icons/pt-BR.svg)](riscv_implementation.pt-BR.md)

<!-- doc:reference -->

[Porting](../en/porting/index.md) · [Architecture API](../arch_api_spec.md) · [Porting guide](../arch_porting_guide.md) · [SMP](../smp_spec.md)

Use [QEMU virt](../../boards/qemu_riscv_virt/board.cmake) as the running
example. The board selects `rv32imac_zicsr_zifencei`, `ilp32`, 16 MiB of RAM
and `-bios none`. The [toolchain](../../cmake/toolchain-riscv-gcc.cmake)
uses xPack `riscv-none-elf-gcc`. CLINT and PLIC belong to this profile;
the CLIC path below describes other SoCs.

## 1. Start one kernel, then release the other harts

A hart is a hardware execution context. [startup.S](../../arch/riscv/startup.S)
clears `mstatus.MIE` and reads `mhartid`. Hart 0 aligns the kernel stack to
16 bytes and jumps to [ulmk_kern_start](../../kernel/init/init.c).
That function calls `ulmk_board_init()` **before** copying `.data` and
zeroing `.bss` for the kernel and userspace. It then calls `ulmk_arch_init()`,
publishes board resources when configured and enters `ulmk_kern_main()`.
The port sets `mtvec` to `_trap_handler` and initializes protection.

Other harts use private 4096-byte boot stacks. In [smp.c](../../arch/riscv/smp.c)
they wait for the shared boot gate and their own release flag. Hart 0
publishes the entry before releasing a hart and raises MSIP on `virt`.
The target clears MSIP and enters `ulmk_kern_secondary_main()`, initializes
local vectors, protection and tick, then starts its scheduler. It publishes
`current` before reporting ready. It never repeats RAM initialization.

The default board describes two harts but a UP image schedules only hart 0.
With SMP, affinity is fixed. Each CPU owns its runqueue; CPU0 owns IPC
and the timeout wheel. Spinlocks use `lr.w`/`sc.w` and fences. The separate
`ulmk_arch_atomic_cas()` in [arch.c](../../arch/riscv/arch.c) masks local
IRQs only; it is not a cross-hart lock. Before writing MSIP, `fence rw, ow`
orders the queue publication. Clear the local source before servicing work;
another local pulse can request a later drain. Pulses may merge.

## 2. Distinguish the two stack frames

| Frame | When it exists | What must survive |
|---|---|---|
| [Switch](../../arch/riscv/ctx_switch.S), 64 bytes | A suspended C call or first launch | `ra`, `s0`–`s11`; `ctx->sp` locates the frame. |
| [Trap](../../arch/riscv/trap.S), 148 bytes | An exception or IRQ on the interrupted stack | Integer registers including `t3`–`t6`, original SP, `mepc`, `mstatus`, `mcause`. |

`ulmk_arch_ctx_init()` builds the switch frame with the trampoline in `ra`,
entry in `s0` and argument in `s1`. `_ulmk_thread_trampoline_u` sets
`MPP=U`, `MPIE=1` and `mepc=ulmk_user_thread_entry`, then executes `mret`.
Both users and drivers run in U-mode. Idle uses `_ulmk_thread_trampoline_m`
in M-mode with interrupts enabled. The shipped switch saves no floating-point
registers; changing `-march` alone would not add FP context support.

On a syscall, the [ABI](../../arch/riscv/include/ulmk_syscall_abi.h) puts the
number in `a7` and arguments in `a0`–`a3`. `_ulmk_trap_dispatch()` recognizes
`ecall` (cause 8 or 11), advances saved `mepc` by four, calls
`ulmk_kern_trap_syscall()` and then `ulmk_kern_sched_dispatch(false)`.
If the caller blocks, its C continuation and trap frame remain on its stack.
When it resumes, `ulmk_kern_syscall_ret_resolve()` supplies the final `a0`
and `ulmk_kern_trap_mpu_restore()` restores the current map.

ISR preemption uses the same synchronous switch, with `from_isr=true`.
Keep `MIE` clear through the epilogue: only `mret` restores it from `MPIE`.
Dropping `t3`–`t6` can corrupt compiler-generated address calculations;
dropping `mcause` can leave CLIC interrupts masked.

## 3. Decide whether a fault can retry

[CMake](../../cmake/arch_sources.cmake) selects exactly one implementation of
`ulmk_arch_mpu_*`. Both separate the list of authorized areas from the
small set of resident windows. User text is RX, user RAM from
`_ulmk_user_ram_start` up to `_ulmk_user_pool_start` is RW, and a stack
outside that range is pinned. Changing threads discards dynamic mappings.
Restoring the same thread need not evict them. MMIO requires delegation.

| Access | PMP access fault | Sv32 page fault |
|---|---|---|
| Fetch | 1 | 12 |
| Load | 5 | 13 |
| Store | 7 | 15 |

For a fault from U-mode, the dispatcher passes `mtval` and the access type
to [ulmk_kern_mem_fault](../../kernel/mem/mem.c). If the area permits it and
the backend installs a window, return **without advancing `mepc`**.
Otherwise take the thread fault path. For example, a first load from a
delegated counter can retry; a store to a read-only counter cannot. Neither
backend accepts a dynamic executable or write-only window.

### PMP: exact bounds with eight slots

With `ULMK_CONFIG_MMU=0`, [mpu_pmp.c](../../arch/riscv/mpu_pmp.c) uses
unlocked entries, which do not constrain normal M-mode accesses.
On `virt`, top-of-range (TOR) pairs use an OFF slot for the lower bound:

| Slots | Use |
|---|---|
| 1–2 | User text, `ULMK_ARCH_PMP_UTEXT=2`. |
| 3–4 | User RAM, `ULMK_ARCH_PMP_URAM=4`. Rounding outward could include kernel RAM. |
| 7 | `ULMK_ARCH_PMP_TEMP0/1` coincide here. Pair `ulmk_arch_pmp_map_temp()` with `ulmk_arch_pmp_unmap_temp()` during setup. |
| 0, 5, 6 | First free slot for a stack if needed, then round-robin dynamic windows. |

Subtract any `ULMK_ARCH_PMP_RESERVED_MASK` on other boards. NAPOT windows
are naturally aligned powers of two, at least 8 bytes, entirely inside the
area. Allocation alignment is 64 bytes. See [arch_config.h](../../arch/riscv/include/arch_config.h).

### Sv32: identity translation with page permissions

`ULMK_CONFIG_MMU=1` requires `ULMK_BOARD_HAVE_SV32` and excludes
`ULMK_CONFIG_BOARD_PMP_EXTRA`. [mmu_sv32.c](../../arch/riscv/mmu_sv32.c)
maps each virtual address to the same physical address. Normal M-mode
accesses bypass `satp`; page faults stay in M-mode with delegation off.
A catch-all RWX NAPOT PMP entry allows page-table permissions to govern
U-mode accesses. Otherwise an unmatched PMP access would be denied first.
Initialization reads `satp` back and panics if the hart rejects the mode.

Each hart has a 1024-entry root and `ULMK_ARCH_SV32_L2_NUM` second-level
tables (default two), all static and 4 KiB aligned. Leaves set U, A and D
to avoid access/dirty faults. The port keeps the static map, pins stack
pages and loads one 4 KiB page per fault. The `ULMK_ARCH_SV32_DYN_MAX`
ring (default 32) evicts round-robin. `sfence.vma` invalidates individual
translations or the full local set when table structure changes. A flush
releases dynamic-only tables. Remote revocation uses the same cross-CPU
call mechanism as PMP; no page table is shared.

`ULMK_ARCH_REGION_ALIGN` and `ULMK_ARCH_MPU_WIN_MIN/MAX` are all 4096.
The linker generator uses `--page-align`; aligned anonymous allocations
and stacks consume at least one page each. Delegate whole MMIO pages.

## 4. Follow an interrupt to its exit

[board_config.h](../../boards/qemu_riscv_virt/board_config.h) sets
`ULMK_ARCH_HAVE_CLINT`, `ULMK_ARCH_HAVE_PLIC` and `ULMK_ARCH_HAVE_CLIC`.
[irq.c](../../arch/riscv/irq.c) routes `mcause` to the selected backends.

- [CLINT](../../arch/riscv/irq_clint.c): MTIP calls `ulmk_kern_timer_tick()`
  directly. Each hart rearms its own `mtimecmp` from `mtime + period`
  (10 MHz on `virt`); only CPU0 advances timeouts. MSIP clears the source,
  calls `ulmk_kern_ipi_resched()` in SMP, handles any test bindings and
  dispatches once at the common ISR exit.
- [PLIC](../../arch/riscv/irq_plic.c): claim the external ID, translate to
  SRPN, dispatch the binding, complete the ID, then check for preemption.
  A driver server waits on its notification and clears the device condition.
- [CLIC](../../arch/riscv/irq_clic.c), **not stock virt**: `mtvec` mode 3
  needs 64-byte alignment. Drain up to 16 same-level requests, drop MIL
  once through `riscv_clic_drop_mil()` with interrupts masked, then dispatch
  once. `mret` reloads MIL from `mcause.MPIL`. Without CLINT, board hooks
  supply the tick; a batch can acknowledge it and use `ulmk_kern_timer_pulse()`.

## 5. Locate board resources

The [device tree](../../boards/qemu_riscv_virt/dts/board.dts) distinguishes
an address known to the kernel from a resource that can be delegated.

| Base | `virt` use |
|---|---|
| `0x80000000`, `0x80040000` | Code and kernel RAM in the first MiB of DRAM |
| `0x80100000`, `0x80200000` | Shared RAM and user heap |
| `0x02000000`, `0x0200B000` | CLINT/MSIP and `MTIME_PAGE`; `mtimecmp` remains private |
| `0x0C000000`, `0x10000000` | PLIC and 16550 UART |
| `0x00101000`, `0x00100000` | Goldfish RTC and test finisher |

[board_timer_start](../../boards/qemu_riscv_virt/board_timer.c) maps
`MTIME_PAGE` read-only with `ulmk_mem_map_resource()` and starts the tick.
`board_timer_now_ticks()` reads the low word at offset `0xFF8`, not the
`time` CSR. `board_timer_sleep_us()` rounds up to milliseconds (minimum
one) and calls `ulmk_sleep_ms()`. Neither the RTC nor a spin loop drives sleep.

## 6. Exercise one configuration at a time

From the repository root, the wrapper runs the build and suites in the
development container:

```bash
BOARD=boards/qemu_riscv_virt
python3 tools/dev.py build --board "$BOARD" --clean --no-components --component hello_world
python3 tools/dev.py build qemu --board "$BOARD"
python3 tools/dev.py tests unit --board "$BOARD"
python3 tools/dev.py tests e2e --board "$BOARD"
python3 tools/dev.py tests e2e --board "$BOARD" --include-smp
python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt_smp4 --include-smp4
python3 tools/dev.py build --board "$BOARD" --clean --enable-mmu
python3 tools/dev.py tests e2e --board "$BOARD" --enable-mmu
python3 tools/dev.py tests silicon --board "$BOARD" --enable-smp
python3 tools/dev.py tests silicon --board "$BOARD" --enable-mmu
```

[sv32_unit](../../tests/sv32_unit/) mocks `satp` and `sfence.vma` for PTEs,
eviction, L2 exhaustion and per-hart state. The four-hart job runs only
`smp_*` and `smp4_*`. The TriCore CSA white-box case does not apply.

On `virt`, [tests silicon](../../tools/dev.py) runs separate `ulmk_apps`
images **on QEMU** until `SILICON_<NAME>: PASS` or `FAIL`. There are no
device-manager adapters. `silicon_smp_smoke` and `silicon_smp_ipc` need SMP.
`silicon_wcet` uses `-icount shift=0` on one hart: the virtual clock counts
instructions across all harts, so concurrent execution would contaminate
the sample. `silicon_stress` also uses instruction counting.
