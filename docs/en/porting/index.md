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
includes [a small virtual board](../../../boards/qemu_riscv_virt/) to show the
interfaces without the electrical details.

## Different memory or peripheral layout

1. Describe the board and select an architecture in [board.cmake](../../../boards/qemu_riscv_virt/board.cmake).
2. Compare [the linker memory map](../../../boards/qemu_riscv_virt/memory.ld)
   with [the device tree](../../../boards/qemu_riscv_virt/dts/board.dts).
   The first places the image. The second describes resources that may be delegated.
   A region used for kernel storage must not become a userspace heap bank.
3. Prepare clocks and external memory before the runtime uses them. The
   early board hook cannot rely on initialized globals or on a running driver.
4. Bring up one core, one console and the tick. Verify that a blocked thread
   wakes on a real interrupt. Add the other drivers from the root thread.

The [linker reference](../../linker_spec.md) describes alignment and section
ownership. The [board header](../../../include/ulmk/board.h) lists the hooks.

## New processor architecture

If the target cannot reuse trap entry, context restore or protection
programming, follow the [architecture port](../../arch_porting_guide.md).
Test return to userspace, switching on a blocking call, the timer and a
denied memory access before adding multiple CPUs. A greeting alone does
not demonstrate any of the last three.

Keep simulator results and measurements on the physical board separate.
Record the board revision, clocks, build flags and test image alongside each result.

[Architecture contract](../../arch_api_spec.md) · [Validation and measurements](../reference/index.md)

---

[ulmk](../../../README.md) · [Reference](../reference/index.md) · [Glossary](../glossary/index.md)
