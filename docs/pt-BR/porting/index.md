# Que parte do sistema precisa mudar?

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/porting/index.md)

Imagine que a saudação já aparece no simulador, mas o produto usa outro
controlador serial. Você precisa de um driver e da descrição da placa, não de
um novo escalonador. Comece pela menor diferença entre um alvo que funciona
e o hardware na bancada.

## Mesmo processador, ligações diferentes

Mantenha as chamadas da aplicação. Ajuste a pinagem, os clocks, a descrição
dos recursos e as instâncias dos drivers no pacote de suporte da placa (BSP).
Para exemplos físicos, comece pelo `ulmk_boards/README.pt-BR.md`. O kernel
inclui a placa virtual `boards/qemu_riscv_virt`, que
mostra as interfaces sem os detalhes elétricos.

## Outro mapa de memória ou de periféricos

1. Descreva a placa e selecione a arquitetura em `board.cmake`.
2. Separe o posicionamento da imagem da delegação. Nesta placa virtual,
   `dts/board.dts` fornece as regiões ao linker e os IDs dos recursos
   delegáveis. `memory.ld` define tamanhos de pilha, alinhamento e opções
   de layout. Uma região usada pelo kernel não pode virar heap do usuário.
3. Prepare clocks e memória externa antes que a inicialização do sistema
   dependa deles. Nessa etapa, a função de inicialização da placa ainda não
   pode contar com variáveis globais inicializadas nem com drivers em execução.
4. Comece com um núcleo, um console e o tick. Confirme que uma interrupção
   real acorda uma thread bloqueada. Inicie os demais drivers pela root thread.

Confira a [primeira compilação](../getting-started/index.md) antes de adaptar
o layout. Em `../build/ulipe-riscv-qemu_riscv_virt/`, compare o bloco `MEMORY`
de `generated/ulmk.ld` com `ulmk.map`. `KERNEL_RAM` começa em `0x80040000`
e ocupa `0xc0000` bytes. Seu limite superior exclusivo é `0x80100000`,
início de `SHARED_RAM` (ID 0). `USER_HEAP` começa em `0x80200000` (ID 6).
Se uma seção do kernel ultrapassar aquele primeiro limite, corrija o
layout antes de testar o acesso de usuário. Preserve os IDs ao mover um banco.

A [referência do linker](../../linker_spec.pt-BR.md) explica o alinhamento e o
destino das seções. O cabeçalho da placa mostra os pontos de integração.

## Outra arquitetura de processador

Se não der para reaproveitar a entrada de exceções, a restauração de contexto
ou a programação da proteção de memória, siga o [guia de nova arquitetura](../../arch_porting_guide.pt-BR.md).
Antes de incluir outras CPUs, teste o retorno ao código de usuário, a troca
de thread em uma chamada bloqueante, o temporizador e um acesso negado à
memória. A saudação sozinha não demonstra os três últimos.

Separe resultados do simulador de medições em placa. Registre a revisão da
placa, os clocks, as opções de compilação e a imagem de teste com cada resultado.

[Contrato de arquitetura](../../arch_api_spec.pt-BR.md) · [Validação e medições](../reference/index.md)

## Referência

- BSP: [qemu_riscv_virt](../../../boards/qemu_riscv_virt/) · [board.cmake](../../../boards/qemu_riscv_virt/board.cmake) · [memory.ld](../../../boards/qemu_riscv_virt/memory.ld) · [board.dts](../../../boards/qemu_riscv_virt/dts/board.dts)
- API: [board.h](../../../include/ulmk/board.h)

---

[ulmk](../../../README.pt-BR.md) · [Referência](../reference/index.md) · [Glossário](../glossary/index.md)
