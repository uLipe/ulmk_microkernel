# Compilação do ulmk: imagens de firmware e SDK da placa

[![Read this documentation in English](assets/icons/en.svg)](build_system_spec.md)

<!-- doc:reference -->

Escolha primeiro o que precisa gerar. A **compilação do firmware** reúne o
kernel, o código da placa e a aplicação escolhida em um único ELF, `ulmk`.
A **geração do SDK** empacota um script de linker específico da placa,
cabeçalhos e bibliotecas estáticas. Quem usa o SDK fornece a aplicação e faz
a ligação do ELF final.

[Índice de referência](pt-BR/reference/index.md) · [Guia de aplicações](application_development_guide.pt-BR.md) ·
[Componentes](component_spec.pt-BR.md) · [Linker](linker_spec.pt-BR.md)

## 1. Compile e execute uma imagem de referência

Execute os comandos na raiz do repositório, no host com Docker disponível.
[O comando de desenvolvimento](../tools/dev.py) cria a imagem no primeiro uso
e executa CMake e Ninja no contêiner para as placas QEMU.

```bash
python3 tools/dev.py build --clean --no-components --component hello_world
python3 tools/dev.py build qemu
```

A placa padrão é `boards/qemu_tc3xx`. A aplicação deve imprimir a saudação e
o QEMU deve sair com código 0. **`build qemu` reutiliza um ELF existente sem
verificar se os fontes mudaram nem alterar a configuração.** Depois de editar
os fontes, execute `build` de novo. Para compilar e executar em um só comando,
informe `--clean` e a seleção completa:

```bash
python3 tools/dev.py build qemu --board boards/qemu_riscv_virt \
    --clean --enable-smp --no-components --component hello_world
```

| Objetivo | Comando na raiz do repositório |
|---|---|
| Abrir o shell de desenvolvimento ou recriar a imagem | `python3 tools/dev.py` ou `python3 tools/dev.py --rebuild` |
| Consultar as opções disponíveis e a seleção salva | `python3 tools/dev.py components list` ou `python3 tools/dev.py components status` |
| Compilar sem aplicação | `python3 tools/dev.py build --no-components` |
| Usar Sv32 em uma placa compatível | `python3 tools/dev.py build --board boards/qemu_riscv_virt --enable-mmu --no-components --component hello_world` |
| Gerar o SDK da placa | `python3 tools/dev.py build --kernel --clean --board boards/qemu_riscv_virt` |

O diretório `../build` do host é montado em `/build` e o repositório em
`/workspace`. Para o firmware, consulte `../build/ulipe-<arch>-<board>/`:
`ulmk` é o ELF, `ulmk.map` mostra a distribuição das seções e `generated/ulmk.ld`
é o script usado pelo linker. `--clean` remove a árvore de compilação selecionada.

![Entradas e saídas da compilação do firmware e do SDK](assets/diagrams/build_system_layers.pt-BR.png)

[Diagrama editável](assets/diagrams/build_system_layers.pt-BR.drawio). A busca por componentes
na figura vale para o firmware. O SDK exclui as demos da placa e das aplicações.
Em placas com DTS, a configuração também gera o mapa de memória e o inventário
de recursos.

## 2. Selecione a placa

`--board` indica um diretório, não uma CPU. O `dev.py` lê valores literais
de `set(...)` em `board.cmake` para escolher a toolchain e o comando do QEMU.
O CMake [resolve o diretório](../cmake/board_resolve.cmake) como `ULMK_CHIP_DIR`
e [determina `ULMK_ARCH`](../cmake/arch.cmake) a partir de `UL_BOARD_ARCH`.

| Descritor da placa | Alvo | Toolchain padrão |
|---|---|---|
| [qemu_tc3xx](../boards/qemu_tc3xx/board.cmake) | TriCore TC397B | [GCC para TriCore](../cmake/toolchain-tricore-gcc.cmake) |
| [qemu_riscv_virt](../boards/qemu_riscv_virt/board.cmake) | RV32 virt, UP ou dois harts | [GCC para RISC-V](../cmake/toolchain-riscv-gcc.cmake) |
| [qemu_riscv_virt_smp4](../boards/qemu_riscv_virt_smp4/board.cmake) | RV32 virt, SMP com quatro harts | [GCC para RISC-V](../cmake/toolchain-riscv-gcc.cmake) |
| [qemu_mps2_an500](../boards/qemu_mps2_an500/board.cmake) | ARMv7-M, Cortex-M7 | [GCC para Arm](../cmake/toolchain-arm-gcc.cmake) |
| [qemu_mps2_an505](../boards/qemu_mps2_an505/board.cmake) | ARMv8-M, Cortex-M33 | [GCC para Arm](../cmake/toolchain-arm-gcc.cmake) |

No contêiner, o diretório de uma placa externa é montado em `/board` somente
para leitura. O BSP pode definir `UL_BOARD_TOOLCHAIN` ou solicitar compilação
nativa do firmware com `UL_BOARD_HOST_BUILD`, por exemplo quando depende do
compilador do fabricante. `build qemu` exige `UL_BOARD_QEMU_MACHINE`; os
argumentos adicionais vêm de `UL_BOARD_QEMU_EXTRA` e `UL_BOARD_QEMU_SMP_EXTRA`.

### Arquivos da placa

| Entrada | Responsabilidade |
|---|---|
| [board.cmake](../boards/qemu_tc3xx/board.cmake) | Arquitetura, CPU, opções do compilador, `ULMK_BOARD_SOURCES` (caminhos absolutos ou relativos à placa), `ULMK_BOARD_INCLUDES` opcional, recursos habilitados e opções do simulador. |
| [board_config.h](../boards/qemu_tc3xx/board_config.h) | Definições da plataforma usadas pela camada de arquitetura. |
| [dts/board.dts](../boards/qemu_tc3xx/dts/board.dts) | Bancos físicos e recursos nomeados. As cinco placas QEMU usam esse arquivo. |
| [memory.ld](../boards/qemu_tc3xx/memory.ld) | Tamanhos de pilha, alinhamento e opções `HAVE_*`. Só as placas sem DTS definem `MEMORY` aqui. |
| Fragmentos opcionais da placa | Cabeçalho de boot, metadados da imagem, posicionamento específico de seções e símbolos da ROM. Veja o [contrato do linker](linker_spec.pt-BR.md). |

A [configuração dos recursos](../cmake/resources.cmake) detecta `dts/board.dts`.
Durante a configuração, [o gerador](../tools/gen_resources.py) usa `dtc` e
`python3-libfdt` para produzir `generated/resources.ld`, `generated/resources.c`
e `generated/ulmk/resources.h`. O DTB é intermediário: o firmware incorpora a
tabela, sem o interpretador. Liste em `ULMK_DTS_DEPENDS` os arquivos incluídos
que ficam fora de `dts/`.

## 3. Entenda o que entra no ELF

1. O [CMake principal](../CMakeLists.txt) seleciona os [fontes da arquitetura](../cmake/arch_sources.cmake)
   e gera os cabeçalhos de configuração. `ulmk_kernel` contém o kernel, a
   implementação da arquitetura e `qemu_printk_hook.c` se a placa o fornecer.
2. O CMake percorre, nessa ordem, `components/`, `<board>/components/` e o
   repositório irmão opcional `../ulmk_apps/`. Cada subdiretório imediato com
   `CMakeLists.txt` pode registrar um componente ou incluir subdiretórios.
   Em seguida procura as [bibliotecas opcionais em repositórios irmãos](component_spec.pt-BR.md#bibliotecas-opcionais-em-repositórios-irmãos)
   de `ULMK_EXTERNAL_COMPONENTS` (padrão: `ulmk_assymetric;ulmk_userspace_drivers`).
   A [API de componentes](../cmake/component_api.cmake) valida as dependências
   habilitadas e rejeita um segundo `ROOT_THREAD`.
3. O firmware inclui fora de `libulmk_kernel.a` o código de partida, os vetores
   aplicáveis, os fontes da placa, o [heap de usuário](../components/ulmk_heap/heap.c)
   e a [rotina de entrada das threads](../kernel/init/user_entry.c). Cada
   componente habilitado gera uma biblioteca `libulmk_comp_<name>.a`. Sem
   componente raiz, [a implementação padrão](../stub/root_thread_stub.c)
   apenas encerra a thread, sem iniciar os serviços da placa.
4. O [alvo do linker](../cmake/linker_api.cmake) gera o script antes da ligação.
   Os seletores por biblioteca separam código de kernel e de usuário. A posição
   de uma seção não concede acesso: a arquitetura aplica os mapeamentos em execução.

`components enable NAME` e `components disable NAME` atualizam
`.ulmk/components.conf`. Para uma única compilação, repita `--component NAME`
para acrescentar componentes ou use `--no-components` para ignorar a seleção
salva. O `dev.py` expande as dependências `REQUIRES` que reconhece. Veja na
[seleção de componentes](component_spec.pt-BR.md) o comportamento do CMake direto.

## 4. Configure o kernel

Dentro do contêiner de desenvolvimento, a compilação direta permite alterar
explicitamente o cache. Use um diretório de saída por toolchain.

```bash
cmake -S /workspace -B /tmp/ulmk-tc -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE=/workspace/cmake/toolchain-tricore-gcc.cmake \
    -DULMK_CHIP_DIR=/workspace/boards/qemu_tc3xx \
    -DULMK_COMP_hello_world_ENABLED=ON \
    -DULMK_CONFIG_MAX_IRQ_BINDINGS=32 -DULMK_CONFIG_DEBUG_PRINTK=0
cmake --build /tmp/ulmk-tc
```

A placa pode alterar os [valores padrão do CMake](../cmake/config.cmake).
[gen_config.py](../tools/gen_config.py) valida a configuração e grava
`generated/ulmk/config.h` e `platform.h`, cópia de `board_config.h`. São
cabeçalhos internos da compilação, não da API de aplicações do SDK.

| Sufixo de `ULMK_CONFIG_` | Padrão | Significado |
|---|---:|---|
| `MAX_IRQ_BINDINGS` | 16 | Entradas da tabela de vínculos de IRQ, de 1 a 256 |
| `ROOT_STACK_SIZE` | 4096 | Pilha da thread raiz em bytes, de 1024 a 65536 |
| `TICK_HZ` | 1000 | Frequência da roda de temporizadores, de 1 a 10000 Hz |
| `DEBUG_PRINTK` | 1 | Diagnósticos do kernel |
| `BOOT_BANNER` | 2 | Mensagem de inicialização: 0 desativada, 1 compacta, 2 completa |
| `SYSCALL_WCET` | 0 | Medição em ciclos; `--syscall-wcet` ou `silicon_wcet` |
| `ENABLE_SMP` | 0 | `--enable-smp`; exige suporte a múltiplos núcleos, rejeitado em Cortex-M |
| `IRQ_ATTACH` | 0 | Permite callbacks restritos em contexto de interrupção do kernel |
| `BOARD_IRQ_CTRL`, `BOARD_IRQ_CLAIM` | 0 | Ganchos de roteamento e tratamento de IRQ pela placa antes do despacho genérico, respectivamente |
| `BOARD_PMP_EXTRA` | 0 | Entradas adicionais de proteção da placa |
| `BOARD_RESOURCES` | 0 | Passa automaticamente a 1 quando há DTS |
| `SIM_EXIT` | 0 | Placas QEMU habilitam o encerramento do simulador |
| `FPU` | 1 | ABI de ponto flutuante por hardware e suporte ao contexto, quando aplicável |
| `MMU` | 0 | Seleciona Sv32 em vez de PMP nas placas RV32 compatíveis |

`MMU=1` exige `ULMK_BOARD_HAVE_SV32=1` e não aceita `BOARD_PMP_EXTRA=1`.
Seleciona `mmu_sv32.c` em vez de `mpu_pmp.c` e alinha os limites de usuário
a páginas de 4096 bytes. Em produção não há opções de dimensionamento
`MAX_THREADS` ou `MAX_ENDPOINTS`: os objetos usam o heap do kernel.

### Como identificar o firmware no boot

Por padrão, o banner mostra o logo do ulmk, a versão, a arquitetura, a CPU,
a placa, o modo UP ou SMP, a proteção de memória, a frequência do tick e o
escalonador. São os dados da compilação, não uma sondagem do hardware. Se o
Git estiver disponível, a versão inclui o hash curto do commit do kernel.
O sufixo `-dirty` indica alterações em arquivos rastreados nesse repositório.
Em um pacote de fontes sem metadados do Git aparece só a versão. A imagem
não inclui data nem hora da compilação no banner.

Acrescente `--boot-banner 1` ao comando `python3 tools/dev.py build` para
imprimir uma única linha, ou `--boot-banner 0` para poupar espaço e tempo
de transmissão pela serial. Use `2` para voltar ao banner completo. Os
mesmos valores funcionam com `build --kernel` e com a opção do CMake
`-DULMK_CONFIG_BOOT_BANNER=1`. Recompile antes de usar `build qemu`, que
pode reutilizar a imagem anterior. Exemplos, testes e builds do SDK usam
o banner completo por padrão, mesmo com `ULMK_CONFIG_DEBUG_PRINTK=0`.
Essa opção desativa os diagnósticos do kernel sem afetar o banner.

Normalmente a CPU primária imprime o banner na entrada do kernel. Em placas
com `ULMK_BOARD_CONSOLE_BANNER`, quem imprime é o serviço de console ao
iniciar em espaço de usuário, antes de atender a primeira mensagem da
aplicação. Nessas placas, se a aplicação não iniciar o serviço, o banner
não aparece.

A [otimização](../cmake/optimize.cmake) padrão dos fontes do kernel e da
arquitetura é `-Ofast -fno-inline`. A restrição de inlining preserva as
fronteiras de contexto no TriCore. `--optimize-size` (`ULMK_OPTIMIZE_SIZE=ON`)
seleciona `-Os` para esses fontes, sem alterar serviços da placa ou componentes.

## 5. Gere e use o SDK

`build --kernel` exige `--board` e não executa o QEMU. A distribuição fica em
`../build/ulipe-<arch>-sdk/dist/ulmk/`. Placas da mesma arquitetura compartilham
esse diretório: use `--clean` ao trocar de placa ou opções e guarde uma cópia
da distribuição anterior se precisar dela.

[sdk_build.sh](../tools/sdk_build.sh) configura `ULMK_SDK=ON`. O SDK ignora
a seleção salva do firmware. `build --kernel` só aceita `ulmk_userspace_drivers`
como componente explícito. O SDK básico
dispensa `ulmk_userspace_drivers`. Um ELF de validação liga a raiz padrão às bibliotecas
da placa e do kernel. As bibliotecas de componentes são compiladas e distribuídas
separadamente; esse ELF não as exercita.

Para um perfil CAN no TC275, acrescente `--component ulmk_userspace_drivers --devices can0`
a `build --kernel --board ../ulmk_boards/tc275_lite --clean`. Para vários dispositivos, use uma
lista entre aspas separada por ponto e vírgula. No consumidor, adicione
`include/component/ulmk_userspace_drivers/` aos caminhos de inclusão e
`lib/libulmk_comp_ulmk_userspace_drivers_<tag>.a` ao grupo de linkedição.
A seleção de dispositivos fica definida ao empacotar o SDK.

| Caminho na distribuição | Conteúdo |
|---|---|
| `lib/libulmk_kernel_<tag>.a` | Kernel e implementação da arquitetura |
| `lib/libulmk_board_<tag>.a` | Partida, serviços da placa, heap e entrada das threads de usuário |
| `lib/libulmk_comp_<name>_<tag>.a` | Cada componente selecionado para empacotamento |
| `linker/linker_<tag>.ld` | Script com os seletores ajustados aos nomes das bibliotecas distribuídas |
| `include/ulmk/`, `include/ulmk_syscall_abi.h` | API pública, `resources.h` do DTS quando disponível e ABI de syscalls da arquitetura na raiz dos includes |
| `include/board/`, `include/component/<name>/` | Cabeçalhos públicos da placa, dos drivers e dos componentes selecionados |

A tag base é `<arch>_<board>_gcc`. O script aceita os sufixos `_smp`,
`_irqattach`, `_mmu`, nessa ordem. O comando `dev.py build --kernel` repassa
`--enable-mmu`, `--optimize-size` e `--clean`, mas não SMP nem IRQ attach.
As [regras da suíte do SDK](../tests/sdk_suite/sdk_case.mk) chamam o script
diretamente para essas variantes e mantêm um cache por tag.

Por exemplo, com `root.c` fornecendo `ulmk_root_thread()` e `SDK` apontando
para a distribuição, esta ligação para RV32 usa apenas o SDK básico:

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

Use as mesmas opções de CPU e ABI do SDK, inclusive a ABI de ponto flutuante
em Arm. Preserve os nomes das bibliotecas. O grupo resolve referências
circulares; o prólogo da arquitetura usa `EXTERN` para incluir os objetos de
reset e vetores necessários.

## 6. Do reset à aplicação

1. O reset ou um bootloader externo transfere o controle ao código de partida
   da placa. `_start` prepara a CPU, inclusive a pilha e, no TriCore, a lista
   de CSAs livres e os registradores de small data.
2. [ulmk_kern_start](../kernel/init/init.c) chama `ulmk_board_init()` **antes**
   de copiar os dados inicializados ou zerar a BSS. Restrinja essa função à
   preparação do hardware, sem globais inicializadas, chamadas ao kernel ou
   habilitação de interrupções. Se o bootloader já fez o trabalho, forneça
   uma definição forte com corpo vazio.
3. A rotina comum inicializa a RAM do kernel e de usuário, chama `ulmk_arch_init()`
   e, nas placas com DTS, instala o inventário de recursos após a sondagem.
   [ulmk_kern_main](../kernel/kernel_main.c) inicializa o heap do kernel,
   prepara as threads ociosas e a raiz e inicia o escalonamento.
4. A única entrada inicial de usuário é `ulmk_root_thread(const ulmk_boot_info_t *info)`,
   com privilégio de driver na CPU 0. Ela inicia os serviços em ordem de
   dependência usando `ulmk_device_manager_init(info)` para perfis de dispositivos
   ou uma função do BSP como `board_services_init(info)` no build nativo.
   A aplicação não define `main()` nem inicializa o kernel.

Use definições fortes para os ganchos da placa. Uma implementação fraca em uma
biblioteca estática pode satisfazer uma referência antes que o linker extraia a
implementação real. Ganchos opcionais dependem da [configuração](../include/ulmk/board.h):
habilitar um deles exige a definição correspondente. A ausência deve causar
erro de ligação.
