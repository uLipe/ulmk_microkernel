# Referência por tarefa

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/reference/index.md)

Para entender os conceitos, comece pela [visão geral](../overview/index.md).
Para montar um projeto, abra o [guia de aplicações](../../application_development_guide.pt-BR.md).

## Contratos da aplicação

| Dúvida | Contrato | Implementação ou exemplo |
|---|---|---|
| Quais operações posso chamar e como elas falham? | [API pública](../../api_spec.pt-BR.md) | [Funções C](../../../include/ulmk/microkernel.h) |
| Como registro um serviço? | [Gerenciador de dispositivos](../../device_manager_spec.pt-BR.md) | [Infraestrutura dos testes](../../../tests/device_manager_common/README.pt-BR.md) |
| Que componente inicia a aplicação? | [Componentes](../../component_spec.pt-BR.md) | [Aplicação incluída](../../../components/hello_world/) |
| Como configurar e ligar o firmware? | [Sistema de compilação](../../build_system_spec.pt-BR.md) · [Linker](../../linker_spec.pt-BR.md) | [Módulos CMake](../../../cmake/) |

## Portes e processadores

- [Placa ou arquitetura?](../porting/index.md) · [Roteiro para uma nova arquitetura](../../arch_porting_guide.pt-BR.md) · [Interface entre arquitetura e kernel](../../arch_api_spec.pt-BR.md)
- [Implementação RISC-V](../../arch/riscv_implementation.pt-BR.md) · [Notas do emulador TriCore](../../../arch/tricore/quirks/qemu/README.pt-BR.md) · [Limitações de traps](../../../arch/tricore/quirks/qemu/TRAP_LIMITATIONS.pt-BR.md) · [Código Arm](../../../arch/arm/)
- [Projeto e resultados de SMP](../../smp_spec.pt-BR.md) · [Estado por CPU](../../../kernel/include/ulmk_percpu.h)

## Validação e medições

Execute os comandos separadamente na máquina anfitriã, em `ulmk/`. Antes de
começar, o executor de testes encerra outros contêineres de desenvolvimento
que usam a mesma imagem. Os testes unitários exercitam módulos com dependências
simuladas. A suíte do SDK compila programas contra a interface pública. Os
dois últimos comandos incluem cobertura de múltiplos núcleos.

```bash
python3 tools/dev.py tests unit --board boards/qemu_riscv_virt
python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt --test sdk_suite/mem_grant
python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt --include-smp
python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt_smp4 --include-smp4
```

Para uma CPU, os outros alvos emulados são `boards/qemu_tc3xx`,
`boards/qemu_mps2_an500` e `boards/qemu_mps2_an505`. Use o mesmo `--board`
na compilação e na execução. O [programa de linha de comando](../../../tools/dev.py)
mostra os critérios de seleção.

Antes de comparar dois números, confira se medem [tempo dentro da syscall](../../../kernel/syscall/syscall_wcet.c)
ou o pedido completo, incluindo esperas. As [aulas práticas](../learn/index.md)
explicam como interpretar a saída. Os procedimentos de bancada ficam junto
à placa no `ulmk_boards`. Uma contagem de ciclos simulada não garante um
prazo no hardware.

[Terminologia](../glossary/index.md) · [Funcionamento do kernel](../developer-guide/index.md)

---

[ulmk](../../../README.pt-BR.md) · [Guia editorial](../editorial/index.md)
