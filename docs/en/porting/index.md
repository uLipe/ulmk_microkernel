# Which layer needs to change?

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/porting/index.md)

Suppose the greeting runs in the simulator, but your product has a different
serial controller. You need a driver and a board description, not another
scheduler. Start with the smallest difference between a working target and
the hardware in front of you.

## Same processor, different wiring

Keep application calls stable. Change pin assignments, clocks, resource
descriptions and driver instances in the board support package (BSP).
For physical examples, start at `ulmk_boards/README.md`. The kernel checkout
includes `boards/qemu_riscv_virt` to show the interfaces without the
electrical details.

## Different memory or peripheral layout

1. Describe the board and select an architecture in `board.cmake`.
2. Separate placement from delegation. On this virtual board, `dts/board.dts`
   supplies the regions for the linker and the IDs of delegable resources.
   `memory.ld` sets stack sizes, alignment and layout options. A region used
   for kernel storage must not become a userspace heap bank.
3. Prepare clocks and external memory before the runtime uses them. The
   early board hook cannot rely on initialized globals or on a running driver.
4. Bring up one core, one console and the tick. Verify that a blocked thread
   wakes on a real interrupt. Add the other drivers from the root thread.

Check the [first build](../getting-started/index.md) before adapting the
layout. Under `../build/ulipe-riscv-qemu_riscv_virt/`, compare the `MEMORY`
block in `generated/ulmk.ld` with `ulmk.map`. `KERNEL_RAM` starts at
`0x80040000` and spans `0xc0000` bytes. Its exclusive end is `0x80100000`,
the start of `SHARED_RAM` (ID 0). `USER_HEAP` starts at `0x80200000`
(ID 6). If a kernel section crosses that first boundary, correct the
layout before testing user access. Keep the IDs stable when moving a bank.

The [linker reference](../../linker_spec.md) describes alignment and section
ownership. The board header lists the hooks.

## New processor architecture

If the target cannot reuse trap entry, context restore or protection
programming, follow the [architecture port](../../arch_porting_guide.md).
Test return to userspace, switching on a blocking call, the timer and a
denied memory access before adding multiple CPUs. A greeting alone does
not demonstrate any of the last three.

Keep simulator results and measurements on the physical board separate.
Record the board revision, clocks, build flags and test image alongside each result.

[Architecture contract](../../arch_api_spec.md) · [Validation and measurements](../reference/index.md)

## Reference

- BSP: [qemu_riscv_virt](../../../boards/qemu_riscv_virt/) · [board.cmake](../../../boards/qemu_riscv_virt/board.cmake) · [memory.ld](../../../boards/qemu_riscv_virt/memory.ld) · [board.dts](../../../boards/qemu_riscv_virt/dts/board.dts)
- API: [board.h](../../../include/ulmk/board.h)

---

[ulmk](../../../README.md) · [Reference](../reference/index.md) · [Glossary](../glossary/index.md)
