# What the TriCore QEMU isolation test proves

[![Leia esta documentação em Português (Brasil)](../../../../docs/assets/icons/pt-BR.svg)](TRAP_LIMITATIONS.pt-BR.md)

<!-- doc:reference -->

[Porting](../../../../docs/en/porting/index.md) · [TC397B profile](README.md) · [Architecture API](../../../../docs/arch_api_spec.md)

`mem_isolation: PASS` means the enabled checks passed. It does **not** mean
that a user thread was denied access to the kernel. First read the scenario
lines in the [SDK case](../../../../tests/sdk_suite/mem_isolation/root_thread.c).
Its skip condition tests the TriCore compiler macros, not the QEMU version.

| Scenario today | TriCore build | What the result covers |
|---|---|---|
| 1. Anonymous mapping | Runs | The caller can use the mapping. |
| 2. Grant read | Runs | The receiver can read the grant. |
| 3. Unmap and revoke | `SKIP` | Losing the inherited block after the owner frees it. |
| 4. Execute kernel text | `SKIP` | Denying a user instruction fetch. |
| 5. Read kernel data | `SKIP` | Denying a data load. |
| 6. No inherited area | `SKIP` | Denying access to a parent's block. |
| 7. Read a TCB | `SKIP` | Denying a load through a thread handle. |

Two different limits matter. For 3, 6 and 7 the configured map itself
covers the pool. For 4 and 5 the map excludes the access, but the historical
emulator did not always recheck it. More slots alone cannot fix both.

## What the port programs today

In [arch.c](../../arch.c), `mpu_user_static()` and `ulmk_arch_mpu_switch()`
divide the four data ranges as follows:

| Range | Purpose |
|---|---|
| DPR0 | Privileged data access, protection set PRS 0. |
| DPR1 | PRS 1 read/write from user RAM through the pool, extended over `USER_HEAP` when contiguous. |
| DPR2 | PRS 1 read access to linked flash, not the console or all MMIO. |
| DPR3 | One physical mapping, installed eagerly because `DEADD` is unreliable. |

Code ranges are separate. PRS 1 may execute user text (CPR1), not kernel
text (CPR0). PRS 0 can execute both. `PSW.PRS[13:12]` selects the set;
`DPRE` and `DPWE` control data, `CPXE` controls execution. The current port
writes `CPXE` at `0xE000 + 4 * prs`. Old notes called this address `CPRE`.
There is no second code-enable bank at `0xE040`; that address belongs to
Safety RGNLA on TC27x. Do not duplicate the write.

## Reading the historical trace

On 2026-07-05 the former `tests/memory_isolation_integ` ran against Linumiz
`release/ifx/tricore-2.0` (v10.2.94). Scenarios 1 and 2 passed. The old
scenario 3 was a **cross-thread write**, not today's revoke check. It and
scenarios 4 and 5 reported `PARTIAL`: the probe reached progress value 2
instead of terminating in a trap.

Disassembly confirmed a `calli` to `ulmk_arch_cpu_irq_save` at `0x80002400`
in that image. It should have triggered MPX. A load from
`_ulmk_kernel_data_start` at `0x70000000` should have triggered MPR.
These addresses identify that ELF, not stable test inputs.

The `-d mmu` log showed these representative fills, the first two at boot
and the last two under PRS 1:

```text
tricore_cpu_tlb_fill address=0x70000000 ... prot 7
tricore_cpu_tlb_fill address=0x80004012 ... prot 7
tricore_cpu_tlb_fill address=0x7003bfc0 ... prot 3
tricore_cpu_tlb_fill address=0xbf000020 ... prot 3
```

`prot 7` means RWX and `prot 3` means RW. There were no corresponding
`TLBRET_MPX` or `TLBRET_MPR` entries for the denied probes. A first touch
could run `tricore_mpu_check()` in `helper.c` (a scan of 16 ranges in that
model) and route a denied access to a protection trap. A translation cached
under PRS 0 could instead retain RWX. The investigation attributed this to
missing invalidation on PRS changes and enable-register writes in that
fork, including the `gen_mtcr` path. The scan length is not the number of
ranges configured by the board.

## How to reassess a different emulator

Record its exact revision and the ELF's section bounds. Compare fresh and
previously cached accesses with MMU tracing; check invalidation on `RFE`
and `MTCR` writes to DPRE, DPWE and CPXE. Confirm a denied user access takes
the [protection vector](../../vectors.S) and terminates the offending thread.
Do not count `SKIP` as evidence or generalize the old trace to another
release. Use the TC275 hardware suite, including `silicon_mem_grant` for
pool checks, to establish what the silicon enforces.
