# TriCore on QEMU: the TC397B board profile

[![Leia esta documentação em Português (Brasil)](../../../../docs/assets/icons/pt-BR.svg)](README.pt-BR.md)

<!-- doc:reference -->

[Porting](../../../../docs/en/porting/index.md) · [Architecture API](../../../../docs/arch_api_spec.md) · [Interpreting MPU traps](TRAP_LIMITATIONS.md)

The Linumiz machine `KIT_AURIX_TC397B_TRB` runs the `qemu_tc3xx` profile
(TC1.6.2, CPU0 only). Use it to check boot, interrupts and context switches.
Do not infer TC275 register addresses or per-thread heap isolation from it.

## Find the right source for a constant

The [device tree](../../../../boards/qemu_tc3xx/dts/board.dts) defines address
ranges. [board_config.h](../../../../boards/qemu_tc3xx/board_config.h) selects
features and derives addresses from generated `ULMK_DT_*` values.
[arch_config.h](../../include/arch_config.h) supplies ISA rules. A different
machine gets its own board profile under `ULMK_CHIP_DIR`.

| Setting | `qemu_tc3xx` | External `tc275_lite` |
|---|---|---|
| `ULMK_BOARD_RAM_BASE` | `0x70000000` | `0x70000000` |
| `ULMK_BOARD_STM0_BASE` | `0xF0001000` | `0xF0000000` |
| `ULMK_BOARD_SRC_BASE` | `0xF0038000` | `0xF0038000` |
| `ULMK_BOARD_SRC_STM0_SR0` | `0xF0038300` | `0xF0038490` |
| `ULMK_BOARD_SRC_SRE_BIT` | 10 | 10 |
| `ULMK_BOARD_IDLE_IS_WAIT` | 0 | 1 |
| `ULMK_BOARD_MPU_NUM_DPR` / `ULMK_BOARD_MPU_NUM_CPR` | 4 / 4 | 16 / 8 |

## Follow one timer interrupt

1. `ulmk_tick_start()` arms STM0 CMP0. The board supplies a 50 MHz clock.
   [arch.c](../../arch.c) sets the compare to `TIM0 + period` and rearms
   from the current count on acknowledgement.
2. The service request register is at `SRC_BASE + 4 * 0xC0`, offset
   `0x300`. The slot number is **not** the interrupt number: SRPN is 50.
   On TC275 use the peripheral's fixed offset `0x490`.
3. [vectors.S](../../vectors.S) enters the common ISR. The tick path calls
   `ulmk_kern_timer_tick()`, which already handles exit dispatch.
   Idle uses `NOP` because `WAIT` stalls the emulator's instruction clock.
   A delay loop or a poll in idle cannot validate interrupt delivery.

## Know what userspace can map

The counter resource covers TIM0/TIM1 at `0xF0001010`, not CMP0. The IRQ
test resource starts at `0xF0038308` (slots `0xC2` and `0xC3`), outside the
tick slot. The virtual console (`0xBF000020`) and simulator exit
(`0xBF000028`) occupy distinct eight-byte resources. Permission to print
does not grant permission to stop the machine.

The model offers four data protection ranges and no reliable data fault
address in `DEADD`. With `ULMK_ARCH_MPU_EAGER_PHYS`, DPR3 holds at most one
physical mapping per thread, installed on map and switch and updated on
revoke. DPR1 includes stacks and the pool. On TC275, DPR3 pins a stack and
DPR4–15 cache windows on demand. See the [trap notes](TRAP_LIMITATIONS.md)
before interpreting a passing isolation suite.

## Context saves and MPU faults

The [dev image](../../../../tools/docker/Dockerfile) applies a
[CSA patch](../../../../tools/docker/tricore-csa.patch) to Linumiz `v2.0.0`.
Rebuild older images with `python3 tools/dev.py --rebuild`. Without the
patch, `mem_many_areas` could trap with class 1, TIN 2 on a cold translation
of `0x70004000` during an implicit context transfer.

[TC1.6.2, vol. 1, §10.3.3](https://www.infineon.com/assets/row/public/documents/10/44/infineon-aurix-architecture-vol1-usermanual-en.pdf)
exempts hardware context saves and restores from MPU checks. A separate
TLB index keeps those translations out of ordinary data accesses. The
[whitebox test](../../../../tests/sdk_suite/arch_whitebox/ctx_early_tricore/csa_mpu.S)
requires `CALL` and `RET` to succeed and `LD.W` on the same frame to trap.
