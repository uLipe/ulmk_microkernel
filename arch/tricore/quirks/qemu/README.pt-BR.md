# TriCore no QEMU: perfil da placa TC397B

[![Read this documentation in English](../../../../docs/assets/icons/en.svg)](README.md)

<!-- doc:reference -->

[Portabilidade](../../../../docs/pt-BR/porting/index.md) · [API de arquitetura](../../../../docs/arch_api_spec.pt-BR.md) · [Interpretação dos traps da MPU](TRAP_LIMITATIONS.pt-BR.md)

A máquina `KIT_AURIX_TC397B_TRB` do Linumiz executa o perfil `qemu_tc3xx`
(TC1.6.2, apenas CPU0). Use-o para verificar o boot, as interrupções e as
trocas de contexto. Ele não serve para deduzir os endereços do TC275 nem
para comprovar o isolamento do heap entre threads.

## Onde procurar cada constante

A [árvore de dispositivos](../../../../boards/qemu_tc3xx/dts/board.dts) define
as faixas de endereços. [board_config.h](../../../../boards/qemu_tc3xx/board_config.h)
seleciona funcionalidades e deriva endereços dos valores gerados `ULMK_DT_*`.
[arch_config.h](../../include/arch_config.h) define as regras da ISA. Cada
máquina deve ter seu próprio perfil de placa em `ULMK_CHIP_DIR`.

| Parâmetro | `qemu_tc3xx` | `tc275_lite` externa |
|---|---|---|
| `ULMK_BOARD_RAM_BASE` | `0x70000000` | `0x70000000` |
| `ULMK_BOARD_STM0_BASE` | `0xF0001000` | `0xF0000000` |
| `ULMK_BOARD_SRC_BASE` | `0xF0038000` | `0xF0038000` |
| `ULMK_BOARD_SRC_STM0_SR0` | `0xF0038300` | `0xF0038490` |
| `ULMK_BOARD_SRC_SRE_BIT` | 10 | 10 |
| `ULMK_BOARD_IDLE_IS_WAIT` | 0 | 1 |
| `ULMK_BOARD_MPU_NUM_DPR` / `ULMK_BOARD_MPU_NUM_CPR` | 4 / 4 | 16 / 8 |

## Como uma interrupção do timer chega ao kernel

1. `ulmk_tick_start()` arma o CMP0 do STM0. A placa fornece um clock de
   50 MHz. [arch.c](../../arch.c) programa a comparação com `TIM0 + período`
   e usa a contagem atual ao rearmar o timer no reconhecimento da IRQ.
2. O registrador de requisição de serviço fica em `SRC_BASE + 4 * 0xC0`,
   deslocamento `0x300`. O índice do slot **não** é o número da interrupção:
   o SRPN é 50. No TC275, use o deslocamento fixo `0x490` do periférico.
3. [vectors.S](../../vectors.S) entra na ISR comum. O caminho do tick chama
   `ulmk_kern_timer_tick()`, que já faz o despacho de saída. A thread idle
   usa `NOP` porque `WAIT` para o relógio de instruções do emulador. Espera
   ativa ou consultas na idle não validam a entrega de interrupções.

## O que o espaço de usuário pode mapear

O recurso do contador cobre TIM0/TIM1 em `0xF0001010`, sem incluir CMP0. O
recurso de teste de IRQ começa em `0xF0038308` (slots `0xC2` e `0xC3`), fora
do slot do tick. O console virtual (`0xBF000020`) e a saída do simulador
(`0xBF000028`) ocupam recursos distintos de oito bytes. Ter permissão para
imprimir não dá permissão para encerrar a máquina.

O modelo oferece quatro faixas de proteção de dados e não fornece em `DEADD`
um endereço de falha confiável. Com `ULMK_ARCH_MPU_EAGER_PHYS`, DPR3 mantém
no máximo um mapeamento físico por thread, instalado ao mapear e ao trocar
de thread e atualizado na revogação. DPR1 inclui as pilhas e o pool. No TC275,
DPR3 fixa uma pilha e DPR4–15 armazenam janelas sob demanda. Consulte as
[notas sobre traps](TRAP_LIMITATIONS.pt-BR.md) antes de interpretar o sucesso
da suíte de isolamento.

## Salvamento de contexto e falhas da MPU

A [imagem de desenvolvimento](../../../../tools/docker/Dockerfile) aplica uma
[correção de CSA](../../../../tools/docker/tricore-csa.patch) ao Linumiz `v2.0.0`.
Recompile imagens antigas com `python3 tools/dev.py --rebuild`. Sem a correção,
`mem_many_areas` podia gerar um trap de classe 1, TIN 2 ao acessar `0x70004000`
sem tradução em cache durante uma transferência implícita de contexto.

O [manual TC1.6.2, vol. 1, §10.3.3](https://www.infineon.com/assets/row/public/documents/10/44/infineon-aurix-architecture-vol1-usermanual-en.pdf)
isenta o salvamento e a restauração de contexto por hardware das verificações
da MPU. Um índice de TLB separado impede que acessos comuns a dados reutilizem
essas traduções. O [teste whitebox](../../../../tests/sdk_suite/arch_whitebox/ctx_early_tricore/csa_mpu.S)
exige que `CALL` e `RET` funcionem e que `LD.W` no mesmo frame gere um trap.
