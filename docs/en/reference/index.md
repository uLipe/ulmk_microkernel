# Reference by task

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/reference/index.md)

For an explanation, start with the [overview](../overview/index.md). For
a working project, start with the [application guide](../../application_development_guide.md).

## Application contracts

| Question | Contract | Implementation or example |
|---|---|---|
| Which operations are available and what can fail? | [Public API](../../api_spec.md) | [C wrappers](../../../include/ulmk/microkernel.h) |
| How do I register a service? | [Device manager](../../device_manager_spec.md) | [Integration fixtures](../../../tests/device_manager_common/README.md) |
| Which component owns startup? | [Components](../../component_spec.md) | [Built-in application](../../../components/hello_world/) |
| How do I configure and link the firmware? | [Build system](../../build_system_spec.md) · [Linker](../../linker_spec.md) | [CMake modules](../../../cmake/) |

## Ports and processors

- [Board or architecture?](../porting/index.md) · [New architecture checklist](../../arch_porting_guide.md) · [Kernel/architecture interface](../../arch_api_spec.md)
- [RISC-V implementation](../../arch/riscv_implementation.md) · [TriCore emulator notes](../../../arch/tricore/quirks/qemu/README.md) · [Trap limitations](../../../arch/tricore/quirks/qemu/TRAP_LIMITATIONS.md) · [Arm sources](../../../arch/arm/)
- [SMP design and results](../../smp_spec.md) · [Per-CPU state](../../../kernel/include/ulmk_percpu.h)

## Validation and measurements

Run these separately from the host in `ulmk/`. The test runner stops other
development containers using the same image before it starts. Unit tests
exercise modules with simulated dependencies. The SDK suite builds programs
against the public interface. The last two commands add multicore coverage.

```bash
python3 tools/dev.py tests unit --board boards/qemu_riscv_virt
python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt --test sdk_suite/mem_grant
python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt --include-smp
python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt_smp4 --include-smp4
```

For a single CPU, the other emulated targets are `boards/qemu_tc3xx`,
`boards/qemu_mps2_an500` and `boards/qemu_mps2_an505`. Use a matching
`--board` for build and run. See [the command frontend](../../../tools/dev.py)
for the exact selection logic.

Before comparing two numbers, check whether they measure [time in a syscall](../../../kernel/syscall/syscall_wcet.c)
or a complete request including waiting. The [lab exercises](../learn/index.md)
explain how to interpret the output. Hardware procedures live with their
board in `ulmk_boards`. A simulated cycle count is not a hardware deadline.

[Terminology](../glossary/index.md) · [Kernel internals](../developer-guide/index.md)

---

[ulmk](../../../README.md) · [Editorial guide](../editorial/index.md)
