# Building ulmk: firmware images and the board SDK

[![Leia esta documentação em Português (Brasil)](assets/icons/pt-BR.svg)](build_system_spec.pt-BR.md)

<!-- doc:reference -->

Choose the output first. A **firmware build** links the kernel, board and
selected application into one ELF named `ulmk`. An **SDK build** packages a
board-specific linker script, headers and static libraries. The SDK consumer
supplies the application and links the final ELF.

[Reference index](en/reference/index.md) · [Application guide](application_development_guide.md) ·
[Components](component_spec.md) · [Linker](linker_spec.md)

## 1. Build and run a known image

Run these commands from the repository root on the host with Docker available.
[The development frontend](../tools/dev.py) builds its image on first use and
runs CMake and Ninja in the container for the QEMU boards.

```bash
python3 tools/dev.py build --clean --no-components --component hello_world
python3 tools/dev.py build qemu
```

The default board is `boards/qemu_tc3xx`. Expect the userspace greeting and
QEMU exit status 0. **`build qemu` reuses an existing ELF without checking
source timestamps or changing its configuration.** After edits, run `build`
again first. To build and run in one command, supply `--clean` and the full
selection:

```bash
python3 tools/dev.py build qemu --board boards/qemu_riscv_virt \
    --clean --enable-smp --no-components --component hello_world
```

| Goal | Command from the repository root |
|---|---|
| Open the development shell or rebuild its image | `python3 tools/dev.py` or `python3 tools/dev.py --rebuild` |
| Inspect available choices and saved selection | `python3 tools/dev.py components list` or `python3 tools/dev.py components status` |
| Build without an application | `python3 tools/dev.py build --no-components` |
| Use Sv32 on a supported board | `python3 tools/dev.py build --board boards/qemu_riscv_virt --enable-mmu --no-components --component hello_world` |
| Package the board SDK | `python3 tools/dev.py build --kernel --clean --board boards/qemu_riscv_virt` |

The host directory `../build` is mounted at `/build`; the repository is
`/workspace`. For a firmware build, inspect `../build/ulipe-<arch>-<board>/`:
`ulmk` is the ELF, `ulmk.map` shows the linked sections and `generated/ulmk.ld`
is the script used by the linker. `--clean` removes the selected build tree.

![Inputs and outputs of the firmware and SDK builds](diagrams/build_system_layers.png)

[Editable diagram](diagrams/build_system_layers.drawio). The scan shown is
for firmware. The SDK skips board and application demos. On DTS boards,
configuration also generates the memory map and resource inventory.

## 2. Select a board

`--board` names a directory, not a CPU. The frontend reads literal `set(...)`
values from `board.cmake` to choose the toolchain and QEMU command. CMake
[resolves the directory](../cmake/board_resolve.cmake) as `ULMK_CHIP_DIR` and
[derives `ULMK_ARCH`](../cmake/arch.cmake) from `UL_BOARD_ARCH`.

| Board descriptor | Target | Default toolchain |
|---|---|---|
| [qemu_tc3xx](../boards/qemu_tc3xx/board.cmake) | TriCore TC397B | [TriCore GCC](../cmake/toolchain-tricore-gcc.cmake) |
| [qemu_riscv_virt](../boards/qemu_riscv_virt/board.cmake) | RV32 virt, UP or two harts | [RISC-V GCC](../cmake/toolchain-riscv-gcc.cmake) |
| [qemu_riscv_virt_smp4](../boards/qemu_riscv_virt_smp4/board.cmake) | RV32 virt, four-hart SMP | [RISC-V GCC](../cmake/toolchain-riscv-gcc.cmake) |
| [qemu_mps2_an500](../boards/qemu_mps2_an500/board.cmake) | ARMv7-M, Cortex-M7 | [Arm GCC](../cmake/toolchain-arm-gcc.cmake) |
| [qemu_mps2_an505](../boards/qemu_mps2_an505/board.cmake) | ARMv8-M, Cortex-M33 | [Arm GCC](../cmake/toolchain-arm-gcc.cmake) |

An external board directory is mounted read-only at `/board` for container
builds. A BSP can select `UL_BOARD_TOOLCHAIN` or request a native firmware
build with `UL_BOARD_HOST_BUILD`, for example when it needs a vendor compiler.
`build qemu` requires `UL_BOARD_QEMU_MACHINE`; `UL_BOARD_QEMU_EXTRA` and
`UL_BOARD_QEMU_SMP_EXTRA` supply additional arguments.

### Board inputs

| Input | Responsibility |
|---|---|
| [board.cmake](../boards/qemu_tc3xx/board.cmake) | Architecture, CPU, compiler flags, `ULMK_BOARD_SOURCES` (board-relative or absolute), optional `ULMK_BOARD_INCLUDES`, feature switches and simulator settings. |
| [board_config.h](../boards/qemu_tc3xx/board_config.h) | Platform definitions consumed by the architecture port. |
| [dts/board.dts](../boards/qemu_tc3xx/dts/board.dts) | Physical banks and named resources. Used by all five QEMU boards. |
| [memory.ld](../boards/qemu_tc3xx/memory.ld) | Stack sizes, alignment and `HAVE_*` flags. Only boards without DTS define `MEMORY` here. |
| Optional board fragments | Boot header, image metadata, placement overrides and ROM symbols. See the [linker contract](linker_spec.md). |

[Resource configuration](../cmake/resources.cmake) detects `dts/board.dts`.
[The generator](../tools/gen_resources.py) uses `dtc` and `python3-libfdt`
at configure time. It emits `generated/resources.ld`, `generated/resources.c`
and `generated/ulmk/resources.h`. The DTB is intermediate; firmware contains
the table, not a parser. List includes outside `dts/` in `ULMK_DTS_DEPENDS`.

## 3. Understand what enters the ELF

1. [The top-level build](../CMakeLists.txt) selects the [architecture sources](../cmake/arch_sources.cmake)
   and generates configuration headers. `ulmk_kernel` contains kernel and port
   code, plus `qemu_printk_hook.c` when the board supplies it.
2. CMake scans `components/`, `<board>/components/` and the optional sibling
   `../ulmk_apps/`, in order. Immediate children with a `CMakeLists.txt` can
   register a component or add subdirectories. It then checks the
   [optional sibling libraries](component_spec.md#optional-sibling-libraries)
   in `ULMK_EXTERNAL_COMPONENTS` (default: `ulmk_assymetric;ulmk_userspace_drivers`).
   The [component API](../cmake/component_api.cmake)
   validates enabled dependencies and rejects a second `ROOT_THREAD`.
3. Firmware links startup, vectors as applicable, board sources,
   [userspace heap support](../components/ulmk_heap/heap.c) and
   [the userspace entry trampoline](../kernel/init/user_entry.c) outside
   `libulmk_kernel.a`. Enabled components are separate `libulmk_comp_<name>.a`
   archives. With no root provider, [the stub](../stub/root_thread_stub.c)
   simply exits; it does not start board services.
4. [The linker target](../cmake/linker_api.cmake) generates the script before
   link. Archive selectors separate kernel and user code. Section placement
   alone does not grant access; the port enforces the runtime mappings.

`components enable NAME` and `components disable NAME` update
`.ulmk/components.conf`. For a single build, repeat `--component NAME` to add
choices or use `--no-components` to ignore the saved set. The frontend expands
recognized `REQUIRES` dependencies. See [component selection](component_spec.md)
for direct CMake behavior.

## 4. Configure the kernel

Inside a development container, the equivalent direct build can override
cache values explicitly. Use a separate binary directory per toolchain.

```bash
cmake -S /workspace -B /tmp/ulmk-tc -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE=/workspace/cmake/toolchain-tricore-gcc.cmake \
    -DULMK_CHIP_DIR=/workspace/boards/qemu_tc3xx \
    -DULMK_COMP_hello_world_ENABLED=ON \
    -DULMK_CONFIG_MAX_IRQ_BINDINGS=32 -DULMK_CONFIG_DEBUG_PRINTK=0
cmake --build /tmp/ulmk-tc
```

[CMake defaults](../cmake/config.cmake) can be overridden by the board.
[gen_config.py](../tools/gen_config.py) validates settings and writes
`generated/ulmk/config.h` and the `board_config.h` snapshot `platform.h`.
These are build internals, not SDK application headers.

| Suffix after `ULMK_CONFIG_` | Default | Meaning |
|---|---:|---|
| `MAX_IRQ_BINDINGS` | 16 | IRQ binding slots, 1–256 |
| `ROOT_STACK_SIZE` | 4096 | Root stack in bytes, 1024–65536 |
| `TICK_HZ` | 1000 | Timing wheel frequency, 1–10000 Hz |
| `DEBUG_PRINTK` | 1 | Kernel diagnostics |
| `BOOT_BANNER` | 2 | Startup message: 0 off, 1 compact, 2 full |
| `SYSCALL_WCET` | 0 | Cycle instrumentation; `--syscall-wcet` or `silicon_wcet` |
| `ENABLE_SMP` | 0 | `--enable-smp`; requires a multicore port, rejected on Cortex-M |
| `IRQ_ATTACH` | 0 | Allow restricted callbacks in kernel interrupt context |
| `BOARD_IRQ_CTRL`, `BOARD_IRQ_CLAIM` | 0 | Routing hooks and board-first IRQ handling, respectively |
| `BOARD_PMP_EXTRA` | 0 | Additional board protection entries |
| `BOARD_RESOURCES` | 0 | Set automatically to 1 when the board has DTS |
| `SIM_EXIT` | 0 | QEMU boards enable simulator termination |
| `FPU` | 1 | Hardware floating-point ABI and context support where applicable |
| `MMU` | 0 | Select Sv32 instead of PMP on supported RV32 boards |

`MMU=1` requires `ULMK_BOARD_HAVE_SV32=1` and excludes `BOARD_PMP_EXTRA=1`.
It selects `mmu_sv32.c` instead of `mpu_pmp.c` and page-aligns user bounds
to 4096 bytes. There are no production `MAX_THREADS` or `MAX_ENDPOINTS` pool
knobs; kernel objects draw on the kernel heap.

### Identifying the firmware at boot

The default banner shows the ulmk logo, version, target architecture, CPU,
board, UP or SMP configuration, memory protection, tick rate and scheduler.
These are build settings, not a runtime probe. When Git is available, the
version includes the kernel's short commit ID. `-dirty` means tracked files
in that checkout changed. A source archive without Git metadata shows just
the version. No build timestamp is embedded.

Pass `--boot-banner 1` to `python3 tools/dev.py build` for a single line,
or `--boot-banner 0` to save space and serial transmission time. Use `2`
to restore the full banner. The same values work with `build --kernel`
and CMake's `-DULMK_CONFIG_BOOT_BANNER=1`. Rebuild before `build qemu`,
which can reuse an existing image. Examples, tests and SDK builds default
to the full banner even with `ULMK_CONFIG_DEBUG_PRINTK=0`. That option
disables kernel diagnostics independently of the banner.

The primary CPU normally prints the banner at kernel entry. Boards with
`ULMK_BOARD_CONSOLE_BANNER` instead print it when their userspace console
starts, before it handles the first application message. An application
that never starts that service won't see the banner on those boards.

[Optimization](../cmake/optimize.cmake) defaults to `-Ofast -fno-inline` for
kernel and architecture sources. The inlining restriction protects TriCore
context boundaries. `--optimize-size` (`ULMK_OPTIMIZE_SIZE=ON`) selects `-Os`
for those sources, not board services or components.

## 5. Package and consume the SDK

`build --kernel` requires `--board` and cannot run QEMU. The distribution
lands in `../build/ulipe-<arch>-sdk/dist/ulmk/`. This directory is shared
by boards of one architecture: use `--clean` when changing boards or options
and preserve any distribution you need before rebuilding.

[sdk_build.sh](../tools/sdk_build.sh) configures `ULMK_SDK=ON`. The SDK
ignores saved firmware selections. `build --kernel` accepts only
`ulmk_userspace_drivers` as an explicit component. The base SDK does not require
`ulmk_userspace_drivers`. A validation ELF links the root stub against board and kernel;
component libraries are built and shipped separately, not exercised by that ELF.

For a CAN profile on TC275, add `--component ulmk_userspace_drivers --devices can0`
to `build --kernel --board ../ulmk_boards/tc275_lite --clean`. Quote multiple device names as one
semicolon-separated list. In the consumer, add `include/component/ulmk_userspace_drivers/`
to the include path and `lib/libulmk_comp_ulmk_userspace_drivers_<tag>.a`
to the link group. The selected devices are fixed when packaging the SDK.

| Path under the distribution | Contents |
|---|---|
| `lib/libulmk_kernel_<tag>.a` | Kernel and architecture implementation |
| `lib/libulmk_board_<tag>.a` | Startup, board services, userspace heap and entry code |
| `lib/libulmk_comp_<name>_<tag>.a` | Each component selected for packaging |
| `linker/linker_<tag>.ld` | Script with archive selectors rewritten to the shipped names |
| `include/ulmk/`, `include/ulmk_syscall_abi.h` | Public API, DTS `resources.h` when available, and architecture syscall ABI at the include root |
| `include/board/`, `include/component/<name>/` | Public board and driver headers, and each selected component's headers |

The base tag is `<arch>_<board>_gcc`. The packaging script supports suffixes
`_smp`, `_irqattach`, `_mmu` in that order. The `dev.py build --kernel`
wrapper forwards `--enable-mmu`, `--optimize-size` and `--clean`, not SMP or
IRQ attach. [SDK suite rules](../tests/sdk_suite/sdk_case.mk) call the script
directly for those variants and cache by tag.

For example, with `root.c` providing `ulmk_root_thread()` and `SDK` pointing
to the distribution, this RV32 link uses only the base SDK:

```bash
tag=riscv_qemu_riscv_virt_gcc
riscv-none-elf-gcc -march=rv32imac_zicsr_zifencei -mabi=ilp32 \
    -ffreestanding -nostartfiles -Wl,--gc-sections \
    -I"$SDK/include" -I"$SDK/include/board" root.c \
    -T"$SDK/linker/linker_${tag}.ld" -L"$SDK/lib" \
    -Wl,--start-group \
    -lulmk_board_${tag} -lulmk_kernel_${tag} -Wl,--end-group \
    -o firmware.elf
```

Match CPU and ABI flags, including the floating-point ABI on Arm. Keep the
archive names intact. The group resolves circular references; the architecture
prologue uses `EXTERN` to pull in reset and vector objects as needed.

## 6. From reset to the application

1. Reset or an external bootloader enters the board's startup path. `_start`
   establishes the CPU prerequisites, including the stack and, on TriCore,
   the CSA free list and small-data registers.
2. [ulmk_kern_start](../kernel/init/init.c) calls `ulmk_board_init()` **before**
   copying initialized data or clearing BSS. Use only early hardware operations
   here, without initialized globals, kernel calls or interrupt enable. Provide
   a strong no-op if the bootloader already did the work.
3. Common startup initializes kernel and user RAM, calls `ulmk_arch_init()`,
   then installs the post-probe resource inventory on DTS boards.
   [ulmk_kern_main](../kernel/kernel_main.c) initializes the kernel heap,
   prepares idle threads and the root, and starts scheduling.
4. The only initial userspace entry is `ulmk_root_thread(const ulmk_boot_info_t *info)`,
   at driver privilege on CPU 0. It starts services in dependency order
   using `ulmk_device_manager_init(info)` for device profiles or a BSP
   initializer such as `board_services_init(info)` for a native build.
   Applications do not define `main()` or call kernel initialization.

Use strong definitions for board hooks. An archive member containing a weak
stub can satisfy a reference before the real implementation is extracted.
Optional hooks are [feature-gated](../include/ulmk/board.h): enabling one
requires its definition. A missing hook should fail at link time.
