# Scripts de linker: mapa de memória, recursos e inicialização

[![Read this documentation in English](assets/icons/en.svg)](linker_spec.md)

<!-- doc:reference -->

Consulte `generated/ulmk.ld` para entender as regras de posicionamento e
`ulmk.map` para ver onde cada objeto ficou. Ambos estão no diretório de
compilação do firmware, `../build/ulipe-<arch>-<board>/`. Altere as entradas
descritas abaixo, não o script gerado. Para uma aplicação que usa o SDK,
escolha o `linker/linker_<tag>.ld` correspondente: os seletores desse script
usam os nomes das bibliotecas distribuídas.

[Índice de referência](pt-BR/reference/index.md) · [Sistema de compilação](build_system_spec.pt-BR.md) ·
[Componentes](component_spec.pt-BR.md) · [Guia de portabilidade](arch_porting_guide.pt-BR.md)

## 1. Escolha a entrada certa

| Alteração | Responsável | Exemplo |
|---|---|---|
| Organização das seções comuns e limites usados em execução | Camada 1: [fragmentos do kernel](../linker/kernel/) | Separe os dados copiados da BSS zerada. Use nomes abstratos de bancos. |
| Metadados do ELF, vetores e requisitos da ABI | Camada 2: `arch/<arch>/linker/` | [Arm](../arch/arm/linker/), [RISC-V](../arch/riscv/linker/), [TriCore](../arch/tricore/linker/) |
| Endereços físicos, espaço para pilhas, cabeçalho de boot e particularidades do chip | Camada 3: `ULMK_CHIP_DIR` | [Placa QEMU TC3xx](../boards/qemu_tc3xx/) ou BSP externo |
| Seções de componentes, domínios ou aplicações legadas | [Modelos](../linker/snippets/) preenchidos a partir das [declarações do CMake](../cmake/linker_api.cmake) | Um componente acrescenta uma seção de código e um domínio de RAM. |

![Camadas do linker e geração dos scripts do ELF e do SDK](assets/diagrams/linker_layers.pt-BR.png)

[Diagrama editável](assets/diagrams/linker_layers.pt-BR.drawio). A figura mostra a entrada
de uma placa legada, com `MEMORY` dentro de `memory.ld`. Nas placas com DTS,
a mesma camada fornece `resources.ld` para `MEMORY` e `memory.ld` para os
parâmetros.

## 2. Descreva a placa

### Bancos e recursos têm funções diferentes

Um banco indica ao GNU ld onde posicionar seções. Um recurso descreve um
intervalo físico que a raiz pode delegar. O nome por si só gera constantes
de endereço e tamanho, sem criar um ID de recurso. Por exemplo, a
[placa RV32](../boards/qemu_riscv_virt/dts/board.dts) exporta a UART, não
toda a janela de periféricos:

```dts
serial@10000000 {
	ulmk,name = "CONSOLE";
	ulmk,id = <1>;
	ulmk,kind = "mmio";
	reg = <0x10000000 0x1000>;
};
```

O [CMake](../cmake/resources.cmake) detecta `dts/board.dts` e chama
[gen_resources.py](../tools/gen_resources.py), que usa `dtc` e `python3-libfdt`.
O arquivo intermediário `board.dtb` fica fora do ELF. `resources.ld` declara
os bancos abaixo, `resources.c` contém a tabela indexada e `ulmk/resources.h`
exporta constantes como `ULMK_DT_CONSOLE_BASE`, `ULMK_DT_CONSOLE_SIZE` e
`ULMK_RESOURCE_ID_CONSOLE`. Todos são gerados em `generated/`. Declare os
arquivos externos incluídos pelo DTS em `ULMK_DTS_DEPENDS`.

| Banco | Atributos | Contrato |
|---|---|---|
| `KERNEL_FLASH` | `rx` | Obrigatório. Armazena código executável e imagens de carga; no simulador pode ser DRAM. |
| `KERNEL_RAM` | `rwx` | Obrigatório. Estado do kernel, RAM estática de usuário e alocador do kernel. |
| `SHARED_RAM` | `rw` | Obrigatório. Também pode ser exportado como RAM. |
| `PERIPH` | `rw` | Janela obrigatória. Exporte dispositivos individuais, nunca o banco inteiro. |
| `KERNEL_FLASH_NC` | `rx` | Alias opcional, necessário quando um fragmento da placa faz referência a ele. |
| `KERNEL_RAM_CPU1`, `KERNEL_RAM_CPU2` | `rwx` | Bancos secundários opcionais para os fragmentos de CSA e pilhas de cada núcleo. |

### Validação do DTS e acesso aos recursos

- Use nomes únicos no formato `[A-Z][A-Z0-9_]*` e um único par de células de
  32 bits `reg = <base size>` com tamanho não nulo. Os nós ancestrais usam uma
  célula de endereço e uma de tamanho; barramentos intermediários exigem
  `ranges;` explícito, sem tradução. O gerador ignora subárvores desabilitadas.
  Números de dispositivos I²C e SPI não são endereços MMIO.
- Exporte pelo menos um recurso. Combine um `ulmk,id` único e estável de 0 a
  63 com `ulmk,kind` igual a `ram`, `tcm`, `sdram` ou `mmio`. Os bancos não
  podem se sobrepor. As exportações devem ter alinhamento de palavra e não
  podem se sobrepor a outras exportações, bancos `KERNEL_*`, `/memreserve/`
  ou filhos fixos de `/reserved-memory`. Reserve explicitamente os aliases.
  A RAM não pode se sobrepor a `PERIPH`, nem MMIO a `SHARED_RAM`.
- Se uma exportação tiver `ulmk,requires-probe;`, o BSP deve implementar
  `uint64_t ulmk_board_ready_resources(void)`. A [máscara da placa](../include/ulmk/board.h)
  usa o resultado só nos bits marcados. Um dispositivo indisponível permanece
  na tabela estática, mas sai da máscara de boot.
- Nas placas com DTS, `mem_count` vale zero. O kernel salva no TCB da raiz
  a máscara após a sondagem. [ulmk_boot_resource](../include/ulmk/microkernel.h)
  devolve um descritor ou `NULL`. Consultá-lo não cria um mapeamento.
  [Mapeamentos físicos](../kernel/mem/mem.c) exigem o ID delegado e
  `ULMK_CAP_MAP_PERIPH` ou `ULMK_CAP_MAP_SHARED`, conforme o tipo. Base e
  tamanho devem estar alinhados a 8 bytes no TriCore e no RV32 PMP, 32 no
  Cortex-M ou 4096 no Sv32. O kernel não amplia o intervalo para incluir
  um dispositivo vizinho.
- `USER_HEAP`, quando presente, é um intervalo de RAM dedicado e exportado,
  de base não nula e fora de `SHARED_RAM`. Não é um banco adicional de
  `MEMORY`. As alocações anônimas usam `ULMK_ARCH_REGION_ALIGN`, o ID do heap
  e `ULMK_CAP_HEAP`. Não é permitido mapeá-lo como recurso compartilhado comum.

### Dimensionamento e cabeçalhos de boot

O [DTS do TC3xx](../boards/qemu_tc3xx/dts/board.dts) reserva 2 MiB a partir
de `0x80000000` para `KERNEL_FLASH`, `0x2c000` bytes a partir de `0x70000000`
para `KERNEL_RAM` e os 64 KiB seguintes para `USER_HEAP`. Seu
[memory.ld](../boards/qemu_tc3xx/memory.ld) não repete os endereços:

```ld
ULMK_CSA_POOL_SIZE     = 0x4000;
ULMK_KERNEL_STACK_SIZE = 0x1000;
ULMK_ISR_STACK_SIZE    = 0x0800;
ULMK_MPU_ALIGN         = 64;
HAVE_CSA        = 1;
HAVE_SMALL_DATA = 1;
HAVE_BMHD       = 0;
```

Toda placa informa os dois tamanhos de pilha em bytes e `ULMK_MPU_ALIGN`.
Use atribuições decimais literais como `HAVE_CSA = 1;`, uma por linha:
o gerador lê as opções `HAVE_*` antes que o ld avalie expressões. Opções
omitidas valem zero. Sem `dts/board.dts`, `memory.ld` também deve fornecer
o bloco `MEMORY`.

Em contraste, o BSP externo do TC275 Lite habilita `HAVE_BMHD` e fornece
`bmhd.ld.in`. Seu BMHD de 32 bytes tem endereço de execução `0xA0000000` em
`KERNEL_FLASH` e endereço de carga `0x80000000` via `KERNEL_FLASH_NC`.
O BSP fixa `.startup` em `0xA0000020` e exige que a carga comece logo após
o BMHD em `0x80000020`. Uma seção órfã não pode deslocar as instruções na
flash. `EXTERN(_ulmk_bmhd)` extrai o cabeçalho da biblioteca do SDK; `KEEP`
sozinho não faz isso. O kit seleciona `ULMK_BOARD_HAS_EARLY_WDT` para que o
SDK contenha apenas a implementação real do watchdog. São escolhas da placa,
não padrões para todo TriCore.

## 3. Acompanhe a montagem do script

[_ulmk_finalize_build](../cmake/linker_api.cmake) cria a dependência
`ulmk_linker_script`. [generate_ld.py](../cmake/generate_ld.py) reúne as
entradas na ordem abaixo. A ligação do ELF usa `-T`, `-nostartfiles`,
`--gc-sections` e gera o arquivo de mapa.

| Ordem | Entradas e resultado |
|---:|---|
| 1 | `prologue.ld.in` da arquitetura fornece `OUTPUT_FORMAT`, `OUTPUT_ARCH`, `ENTRY(_start)` e referências `EXTERN` para extrair objetos das bibliotecas. Seguem `resources.ld` opcional, `memory.ld` da placa e os alinhamentos de usuário. |
| 2 | Dentro de `SECTIONS`, entram `app_desc.ld.in` opcional e `bmhd.ld.in` se habilitado e presente. Precedência dos vetores: placa, arquitetura, [apenas tabelas comuns](../linker/kernel/vectors_tables.ld.in) com BMHD ou [partida e tabelas comuns](../linker/kernel/vectors.ld.in) nos demais casos. |
| 3 | Fragmento específico da placa ou [código do kernel](../linker/kernel/kernel_text.ld.in), `.user_text_start`, seções dos componentes, aplicações legadas, [runtime de usuário](../linker/kernel/user_runtime.ld.in), `flash_pad.ld.in` opcional e [tabela de domínios](../linker/kernel/domain_table.ld.in). |
| 4 | Fragmento específico da placa ou [dados e BSS do kernel](../linker/kernel/kernel_data.ld.in), [pilha do kernel](../linker/kernel/kernel_stacks.ld.in), CSA e small data opcionais e [fim da RAM do kernel](../linker/kernel/kernel_ram_end.ld.in). |
| 5 | [Início da RAM de usuário e dados copiados](../linker/kernel/user_ram_start.ld.in), domínios, [pilha de ISR](../linker/kernel/isr_stack.ld.in), [BSS de usuário](../linker/kernel/user_bss.ld.in) e, por último em `KERNEL_RAM`, [pool](../linker/kernel/user_pool.ld.in). |
| 6 | Os fragmentos opcionais de CSA e pilhas secundárias vêm depois do banco principal para que seus contadores de posição não alterem os intervalos inicializados no boot. Após `SECTIONS`, entram os [símbolos de memória](../linker/kernel/memory_symbols.ld.in) e o `rom.ld` opcional da placa. |

`EXTERN` força a extração de objetos das bibliotecas; `KEEP` impede o descarte
das seções de entrada correspondentes. No layout comum do TriCore, `.text._start`
vem primeiro, seguido de `.trap_table` e `.int_table` alinhadas a 256 bytes.
O RISC-V usa `.startup` e `.trap` alinhada a 4 bytes; o Arm começa com
`.isr_vector` alinhada a 512 bytes. Não presuma um endereço de reset universal.

## 4. Relacione os símbolos ao comportamento em execução

Os intervalos incluem o início e excluem o fim. O endereço de carga (LMA)
indica onde estão os bytes iniciais na imagem. O endereço virtual (VMA)
indica onde o código acessa esses bytes durante a execução.

| Símbolos | Significado |
|---|---|
| `_ulmk_trap_table`, `_ulmk_int_table` | Bases de BTV e BIV no TriCore com as tabelas comuns |
| `_ulmk_kernel_exec_start/end`, `_ulmk_kernel_text_start/end` | Limites da execução privilegiada e intervalo mais restrito do código da biblioteca do kernel |
| `_ulmk_user_text_start/end`, `_ulmk_comp_NAME_text_start/end`, `_ulmk_app_NAME_text_start/end` | Intervalo do código de usuário e seções individuais de componentes ou aplicações legadas |
| `__ulmk_kernel_data_load`, `_ulmk_kernel_data_start/end`, `_ulmk_kernel_bss_start/end` | Origem e destino da cópia do kernel e intervalo separado a zerar |
| `_ulmk_kernel_stack_bottom/top`, `_ulmk_kernel_ram_end` | Pilha do supervisor e fim da RAM estática do kernel |
| `_ulmk_user_ram_start`, `__ulmk_user_data_load`, `_ulmk_user_data_start/end` | Limite inicial da RAM estática de usuário, origem e destino da cópia |
| `_ulmk_domain_NAME_start/end`, `_ulmk_domain_table_start/end` | Armazenamento do domínio e tabela de descritores preservada, respectivamente |
| `_ulmk_isr_stack_bottom/top` | Pilha separada de ISR, situada na RAM estática de usuário pelo script comum |
| `_ulmk_user_pool_start/end` | Restante de `KERNEL_RAM`, usado pelo **heap do kernel** |
| `_ulmk_mem_{flash,ram,shared,periph}_{base,end}` | Limites dos bancos fornecidos por `PROVIDE` quando referenciados |

A [rotina comum de partida](../kernel/init/init.c) chama `ulmk_board_init()`
antes de inicializar a RAM. Ela copia `.kernel_data`, zera `.kernel_bss`,
copia `.user_data` e zera o intervalo de `_ulmk_user_data_end` até
`_ulmk_user_pool_start`. Após `ulmk_arch_init()`, instala o inventário de
recursos e limpa `USER_HEAP` se estiver disponível. A [entrada do kernel](../kernel/kernel_main.c)
inicializa seu próprio alocador com `.user_pool`. Apesar do nome, esse pool
não é RAM livre para as aplicações.

### Componentes, domínios e aplicações legadas

A [API de componentes](../cmake/component_api.cmake) solicita `--comp NAME`
e `--domain NAME:KERNEL_RAM`. O [modelo do componente](../linker/snippets/comp_text.ld.in)
seleciona `.text.*`, `.rodata.*` e `.rodata` pelo nome da biblioteca. O
seletor do kernel também inclui `.text` sem sufixo, inclusive assembly.
O código e as constantes restantes entram em `.user_runtime`. Renomear uma
biblioteca do SDK sem ajustar o script pode mudar o posicionamento das seções.

```c
#include <ulmk/linker.h>

static ULMK_PRIVATE uint8_t rx_buf[512];
static ULMK_DOMAIN_BSS(console) uint32_t rx_head;
```

Em um componente chamado `console`, `ULMK_MODULE_NAME` faz com que os dois
objetos fiquem em `.domain_console.bss`. [linker.h](../include/ulmk/linker.h)
também define `ULMK_DOMAIN_DATA(name)` e `ULMK_PRIVATE_INIT`. **O [modelo de
domínio](../linker/snippets/domain_data.ld.in) atual reúne `.data` e `.bss`
em uma seção `NOLOAD`.** No intervalo principal zerado no boot, valores
iniciais não nulos se perdem. Atribua-os explicitamente na inicialização ou
use a `.data` comum. Um domínio separado em `SHARED_RAM` fica fora desse
intervalo e precisa de inicialização própria.

`.domain_table` preserva descritores na flash com alinhamento de 4 bytes.
`ULMK_DEFINE_DOMAIN` é a macro de descritor, não uma concessão de acesso.
A partida comum não percorre essa tabela para instalar um mapa de MPU
privado por componente.

```cmake
ulmk_add_domain(shared_log REGION SHARED_RAM)
ulmk_add_app(logger SOURCES logger.c DOMAIN shared_log)
```

Essas interfaces são de baixo nível e não substituem o manifesto da aplicação.
`ulmk_add_domain` recebe o nome como argumento posicional e usa `KERNEL_RAM`
por padrão. A função legada `ulmk_add_app` cria um alvo de objetos, registra
`DOMAIN` como propriedade e solicita `--app logger` para
[`.text.logger.*` e `.rodata.logger.*`](../linker/snippets/app_code.ld.in).
Ela não liga os objetos automaticamente nem cria uma thread. Para uma
aplicação que inicia no boot, use `ulmk_component_register(... ROOT_THREAD)`.

## 5. Confira alinhamento e capacidade

| Limite | Restrição |
|---|---|
| Código do kernel | Início alinhado a 32 bytes e fim a `ULMK_MPU_ALIGN`. Código de componentes e domínios alinham as duas extremidades a `ULMK_MPU_ALIGN`. |
| Pilhas do kernel e de ISR | Alinhamento de 8 bytes. A pilha de ISR não pode atravessar `ULMK_ISR_STACK_BOUNDARY` quando definido. |
| [CSA do TriCore](../arch/tricore/linker/csa_pool.ld.in) | `HAVE_CSA=1`: SRAM contígua com endereços codificáveis, `NOLOAD`, alinhamento e quadros de 64 bytes. `0x4000` bytes comportam 256 quadros, não 256 threads. Antes das chamadas C, a partida monta a lista livre usando `_ulmk_csa_pool_start/end`. |
| Núcleos secundários | `HAVE_CSA_CPU1` e `HAVE_CSA_CPU2` selecionam bancos separados, `ULMK_CSA_POOL_CPU1_SIZE` / `ULMK_CSA_POOL_CPU2_SIZE` e pilhas de ISR e de espera. Nunca compartilhe listas de CSA. |
| [Small data do TriCore](../arch/tricore/linker/small_data.ld.in) | `HAVE_SMALL_DATA=1`: `_small_data_` e `_small_data3_` usam a origem da RAM mais `0x8000` para A0/A8; `_small_data2_` e `_small_data4_` usam a origem da flash mais `0x8000` para A1/A9. |
| Sv32 | `--page-align 4096` define `ULMK_USER_PAGE_ALIGN` para os limites do código e da RAM estática de usuário. Sem MMU, o padrão é 0. |

Na MPU com regiões de tamanho potência de dois, a [AN500](../boards/qemu_mps2_an500/memory.ld)
define `ULMK_USER_TEXT_ALIGN` e `ULMK_USER_RAM_ALIGN` como `0x8000`. Para
imagens pequenas, o fim do código é arredondado até o limite de uma sub-região
da janela que o cobre. Para imagens maiores, usa-se o alinhamento configurado,
e todo o código deve caber em uma janela alinhada de oito vezes esse tamanho.
A RAM estática de usuário deve caber na janela configurada. Se um `ASSERT`
falhar, confira no mapa o crescimento das seções e o preenchimento antes de
aumentar o alinhamento: lacunas maiores reduzem o espaço restante do pool.
