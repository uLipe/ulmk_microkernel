# Linker scripts: memory layout, resources and startup

[![Leia esta documentação em Português (Brasil)](assets/icons/pt-BR.svg)](linker_spec.pt-BR.md)

<!-- doc:reference -->

Start with `generated/ulmk.ld` to see the placement rules and `ulmk.map` to
see where each object actually landed. Both are in the firmware build directory
`../build/ulipe-<arch>-<board>/`. Change the inputs below, not the generated
script. For an SDK application use the matching `linker/linker_<tag>.ld`:
its archive selectors refer to the distributed filenames.

[Reference index](en/reference/index.md) · [Build system](build_system_spec.md) ·
[Components](component_spec.md) · [Porting guide](arch_porting_guide.md)

## 1. Choose the right input

| Change | Owner | Example |
|---|---|---|
| Common section layout and runtime boundaries | Layer 1: [kernel fragments](../linker/kernel/) | Split copied data from zeroed BSS. Use abstract bank names. |
| ELF metadata, vectors and ABI requirements | Layer 2: `arch/<arch>/linker/` | [Arm](../arch/arm/linker/), [RISC-V](../arch/riscv/linker/), [TriCore](../arch/tricore/linker/) |
| Physical addresses, stack budgets, boot header and chip overrides | Layer 3: `ULMK_CHIP_DIR` | [QEMU TC3xx board](../boards/qemu_tc3xx/) or an external BSP |
| Per-component, domain or legacy app sections | [Templates](../linker/snippets/) rendered from [CMake declarations](../cmake/linker_api.cmake) | A component adds text and a RAM domain. |

![Linker layers and generation of the ELF and SDK scripts](diagrams/linker_layers.png)

[Editable diagram](diagrams/linker_layers.drawio). The figure shows the
legacy board input, where `memory.ld` includes `MEMORY`. On DTS boards the
same layer supplies `resources.ld` for `MEMORY` and `memory.ld` for settings.

## 2. Describe the board

### Banks and resources are different

A linker bank tells GNU ld where sections may go. A resource describes a
physical interval the root can delegate. A name alone creates address and
size constants, not a resource ID. For example, the [RV32 board](../boards/qemu_riscv_virt/dts/board.dts)
exports the UART, not the entire peripheral aperture:

```dts
serial@10000000 {
	ulmk,name = "CONSOLE";
	ulmk,id = <1>;
	ulmk,kind = "mmio";
	reg = <0x10000000 0x1000>;
};
```

[CMake](../cmake/resources.cmake) detects `dts/board.dts` and invokes
[gen_resources.py](../tools/gen_resources.py) using `dtc` and `python3-libfdt`.
The intermediate `board.dtb` stays out of the ELF. `resources.ld` declares
the following banks, `resources.c` holds the indexed table and
`ulmk/resources.h` exports constants including `ULMK_DT_CONSOLE_BASE`,
`ULMK_DT_CONSOLE_SIZE` and `ULMK_RESOURCE_ID_CONSOLE`. All are generated
under `generated/`. Declare external DTS includes in `ULMK_DTS_DEPENDS`.

| Bank | Attributes | Contract |
|---|---|---|
| `KERNEL_FLASH` | `rx` | Required. Executable storage and load images; it may be DRAM on a simulator. |
| `KERNEL_RAM` | `rwx` | Required. Kernel state, static user RAM and the kernel allocator. |
| `SHARED_RAM` | `rw` | Required. Can also be exported as RAM. |
| `PERIPH` | `rw` | Required aperture. Export individual devices, never this bank. |
| `KERNEL_FLASH_NC` | `rx` | Optional alias, required when referenced by a board fragment. |
| `KERNEL_RAM_CPU1`, `KERNEL_RAM_CPU2` | `rwx` | Optional secondary banks for per-core CSA and stack fragments. |

### DTS validation and access

- Use unique names matching `[A-Z][A-Z0-9_]*` and one nonempty 32-bit
  `reg = <base size>` pair. Ancestors use one address cell and one size cell;
  intermediate buses need explicit identity `ranges;`. A disabled subtree
  is skipped. I²C and SPI device numbers are not MMIO addresses.
- Export at least one resource. Pair a unique, stable `ulmk,id` from 0 to 63
  with `ulmk,kind` of `ram`, `tcm`, `sdram` or `mmio`. Banks cannot overlap
  one another. Exports must be word-aligned and disjoint from other exports,
  `KERNEL_*` banks, `/memreserve/` and fixed `/reserved-memory` children.
  Reserve alternate aliases explicitly. RAM cannot overlap `PERIPH`, nor
  MMIO `SHARED_RAM`.
- For an export marked `ulmk,requires-probe;`, the BSP must implement
  `uint64_t ulmk_board_ready_resources(void)`. The [board mask](../include/ulmk/board.h)
  uses its result only for marked bits. An unavailable device remains in
  the static table but disappears from the boot mask.
- On DTS boards `mem_count` is zero. The kernel saves the post-probe mask
  in the root TCB. [ulmk_boot_resource](../include/ulmk/microkernel.h)
  returns a descriptor or `NULL`. Reading it does not create a mapping.
  [Physical mappings](../kernel/mem/mem.c) require the delegated ID and
  `ULMK_CAP_MAP_PERIPH` or `ULMK_CAP_MAP_SHARED` as appropriate. Base and
  size must align to 8 bytes on TriCore and RV32 PMP, 32 on Cortex-M or
  4096 on Sv32. Requests are not widened to cover a neighboring device.
- `USER_HEAP`, when present, is a dedicated exported RAM interval at a
  nonzero base outside `SHARED_RAM`, not an extra `MEMORY` bank. It uses
  `ULMK_ARCH_REGION_ALIGN`, the heap ID and `ULMK_CAP_HEAP` for anonymous
  allocations. It cannot be mapped as an ordinary shared resource.

### Sizing and boot headers

The [TC3xx DTS](../boards/qemu_tc3xx/dts/board.dts) assigns 2 MiB at
`0x80000000` to `KERNEL_FLASH`, `0x2c000` bytes at `0x70000000` to
`KERNEL_RAM` and the next 64 KiB to `USER_HEAP`. Its [memory.ld](../boards/qemu_tc3xx/memory.ld)
does not redeclare those addresses:

```ld
ULMK_CSA_POOL_SIZE     = 0x4000;
ULMK_KERNEL_STACK_SIZE = 0x1000;
ULMK_ISR_STACK_SIZE    = 0x0800;
ULMK_MPU_ALIGN         = 64;
HAVE_CSA        = 1;
HAVE_SMALL_DATA = 1;
HAVE_BMHD       = 0;
```

All boards specify the two stack sizes in bytes and `ULMK_MPU_ALIGN`.
Use literal decimal `HAVE_* = 1;` assignments, one per line: the generator
reads these flags before ld evaluates expressions. Omitted flags are zero.
Without `dts/board.dts`, `memory.ld` must also supply the `MEMORY` block.

For contrast, the external TC275 Lite BSP enables `HAVE_BMHD` and supplies
`bmhd.ld.in`. Its 32-byte BMHD has runtime address `0xA0000000` in
`KERNEL_FLASH` and load address `0x80000000` via `KERNEL_FLASH_NC`. It pins
`.startup` at `0xA0000020` and asserts that its load address immediately
follows BMHD at `0x80000020`. An orphan section must not displace the
instructions in flash. `EXTERN(_ulmk_bmhd)` extracts the header from the
SDK archive; `KEEP` alone cannot do this. The kit selects
`ULMK_BOARD_HAS_EARLY_WDT` so the SDK contains only its real watchdog hook.
These are board-specific choices, not defaults for every TriCore chip.

## 3. Follow the generated script

[_ulmk_finalize_build](../cmake/linker_api.cmake) creates the
`ulmk_linker_script` dependency. [generate_ld.py](../cmake/generate_ld.py)
assembles the following inputs in order. The ELF link uses `-T`,
`-nostartfiles`, `--gc-sections` and a map file.

| Order | Input and output |
|---:|---|
| 1 | Architecture `prologue.ld.in` supplies `OUTPUT_FORMAT`, `OUTPUT_ARCH`, `ENTRY(_start)` and `EXTERN` references for archive extraction. Then come optional `resources.ld`, board `memory.ld` and user alignment settings. |
| 2 | Inside `SECTIONS`, optional board `app_desc.ld.in`, then `bmhd.ld.in` if enabled and present. Vector precedence: board, architecture, common [tables only](../linker/kernel/vectors_tables.ld.in) with BMHD, otherwise [common startup and tables](../linker/kernel/vectors.ld.in). |
| 3 | Board override or [kernel text](../linker/kernel/kernel_text.ld.in), `.user_text_start`, component snippets, legacy app snippets, [user runtime](../linker/kernel/user_runtime.ld.in), optional `flash_pad.ld.in` and [domain table](../linker/kernel/domain_table.ld.in). |
| 4 | Board override or [kernel data and BSS](../linker/kernel/kernel_data.ld.in), [kernel stack](../linker/kernel/kernel_stacks.ld.in), optional CSA and small data, then [kernel RAM end](../linker/kernel/kernel_ram_end.ld.in). |
| 5 | [User RAM start and copied data](../linker/kernel/user_ram_start.ld.in), domain snippets, [ISR stack](../linker/kernel/isr_stack.ld.in), [user BSS](../linker/kernel/user_bss.ld.in) and [pool](../linker/kernel/user_pool.ld.in) last in `KERNEL_RAM`. |
| 6 | Optional secondary CSA and stack fragments follow the primary bank so their location counters cannot shift the primary startup ranges. After `SECTIONS`, [memory symbols](../linker/kernel/memory_symbols.ld.in) and optional board `rom.ld` complete the script. |

`EXTERN` pulls objects out of archives; `KEEP` retains matching input sections
against garbage collection. The common TriCore layout retains `.text._start`
first, then `.trap_table` and `.int_table` aligned to 256 bytes. RISC-V uses
`.startup` and a 4-byte-aligned `.trap`; Arm puts `.isr_vector` first at
512-byte alignment. Do not assume a universal reset address.

## 4. Match symbols to runtime behavior

Ranges below include the start and exclude the end. The load memory address
(LMA) locates the initial bytes in the image. The virtual memory address
(VMA) is where the code accesses them at runtime.

| Symbols | Meaning |
|---|---|
| `_ulmk_trap_table`, `_ulmk_int_table` | Bases for TriCore BTV and BIV in the common table layout |
| `_ulmk_kernel_exec_start/end`, `_ulmk_kernel_text_start/end` | Privileged execution bounds and the narrower kernel archive text range |
| `_ulmk_user_text_start/end`, `_ulmk_comp_NAME_text_start/end`, `_ulmk_app_NAME_text_start/end` | User code range and individual component or legacy app sections |
| `__ulmk_kernel_data_load`, `_ulmk_kernel_data_start/end`, `_ulmk_kernel_bss_start/end` | Kernel copy source, destination and separate zero range |
| `_ulmk_kernel_stack_bottom/top`, `_ulmk_kernel_ram_end` | Supervisor stack and end of static kernel RAM |
| `_ulmk_user_ram_start`, `__ulmk_user_data_load`, `_ulmk_user_data_start/end` | Static user RAM boundary, copy source and destination |
| `_ulmk_domain_NAME_start/end`, `_ulmk_domain_table_start/end` | Domain storage and retained descriptor table, respectively |
| `_ulmk_isr_stack_bottom/top` | Separate ISR stack, placed inside static user RAM by the common script |
| `_ulmk_user_pool_start/end` | Remaining `KERNEL_RAM`, used by the **kernel heap** |
| `_ulmk_mem_{flash,ram,shared,periph}_{base,end}` | Bank limits supplied with `PROVIDE` when referenced |

[Common startup](../kernel/init/init.c) calls `ulmk_board_init()` before
initializing RAM. It copies `.kernel_data`, zeros `.kernel_bss`, copies
`.user_data` and zeros everything from `_ulmk_user_data_end` up to
`_ulmk_user_pool_start`. After `ulmk_arch_init()` it installs the resource
inventory and clears an available `USER_HEAP`. [Kernel main](../kernel/kernel_main.c)
initializes its own allocator from `.user_pool`. Despite the name, that pool
is not free RAM for applications.

### Components, domains and legacy apps

The [component API](../cmake/component_api.cmake) requests `--comp NAME` and
`--domain NAME:KERNEL_RAM`. The [component template](../linker/snippets/comp_text.ld.in)
selects `.text.*`, `.rodata.*` and `.rodata` by archive name. The kernel
selector also takes bare `.text`, including assembly. Remaining code and
constants go to `.user_runtime`. Renaming an SDK archive without updating
the linker script can change placement.

```c
#include <ulmk/linker.h>

static ULMK_PRIVATE uint8_t rx_buf[512];
static ULMK_DOMAIN_BSS(console) uint32_t rx_head;
```

For a component named `console`, `ULMK_MODULE_NAME` makes both examples
target `.domain_console.bss`. [linker.h](../include/ulmk/linker.h) also
defines `ULMK_DOMAIN_DATA(name)` and `ULMK_PRIVATE_INIT`. **The current
[domain template](../linker/snippets/domain_data.ld.in) collects both
`.data` and `.bss` into a `NOLOAD` section.** In the primary zero range,
nonzero initializers are lost. Assign them explicitly at initialization or
use ordinary `.data`. A separate `SHARED_RAM` domain is outside that zero
range and needs its own initialization.

`.domain_table` retains descriptors in flash at 4-byte alignment.
`ULMK_DEFINE_DOMAIN` is the descriptor macro, not an access grant. Common
startup does not scan that table to install a private MPU map per component.

```cmake
ulmk_add_domain(shared_log REGION SHARED_RAM)
ulmk_add_app(logger SOURCES logger.c DOMAIN shared_log)
```

These are low-level interfaces, not the usual application manifest.
`ulmk_add_domain` takes a positional name and defaults to `KERNEL_RAM`.
The legacy `ulmk_add_app` creates an object target, records `DOMAIN` as a
property and requests `--app logger` for [`.text.logger.*` and `.rodata.logger.*`](../linker/snippets/app_code.ld.in).
It does not automatically link those objects or create a thread. For a
bootable application use `ulmk_component_register(... ROOT_THREAD)` instead.

## 5. Check alignment and capacity

| Boundary | Constraint |
|---|---|
| Kernel text | Starts on 32 bytes; ends on `ULMK_MPU_ALIGN`. Component text and domains align both ends to `ULMK_MPU_ALIGN`. |
| Kernel and ISR stacks | 8-byte alignment. The ISR stack must not straddle `ULMK_ISR_STACK_BOUNDARY` when set. |
| [TriCore CSA](../arch/tricore/linker/csa_pool.ld.in) | `HAVE_CSA=1`: contiguous, encodable SRAM, `NOLOAD`, 64-byte alignment and frames. `0x4000` bytes gives 256 frames, not 256 threads. Startup builds the free list before C calls using `_ulmk_csa_pool_start/end`. |
| Secondary cores | `HAVE_CSA_CPU1` and `HAVE_CSA_CPU2` select separate banks, `ULMK_CSA_POOL_CPU1_SIZE` / `ULMK_CSA_POOL_CPU2_SIZE`, ISR and park stacks. Never share CSA lists. |
| [TriCore small data](../arch/tricore/linker/small_data.ld.in) | `HAVE_SMALL_DATA=1`: `_small_data_` and `_small_data3_` use RAM origin plus `0x8000` for A0/A8; `_small_data2_` and `_small_data4_` use flash origin plus `0x8000` for A1/A9. |
| Sv32 | `--page-align 4096` sets `ULMK_USER_PAGE_ALIGN` for user text and static RAM boundaries. The default without an MMU is 0. |

On a power-of-two MPU, [AN500](../boards/qemu_mps2_an500/memory.ld) sets
`ULMK_USER_TEXT_ALIGN` and `ULMK_USER_RAM_ALIGN` to `0x8000`. Small text
images round up to a subregion of their covering window. Larger ones round
to the configured alignment and must fit one aligned window eight times that
size. Static user RAM must fit its configured window. If an `ASSERT` fires,
inspect the map for growth and padding before increasing the alignment:
larger gaps reduce the remaining pool.
