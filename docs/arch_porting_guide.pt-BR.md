# Como portar o ulmk para uma nova arquitetura

[![Read this documentation in English](assets/icons/en.svg)](arch_porting_guide.md)

<!-- doc:reference -->

[Portabilidade](pt-BR/porting/index.md) · [Contrato de arquitetura](arch_api_spec.pt-BR.md) · [Sistema de build](build_system_spec.pt-BR.md) · [Linker](linker_spec.pt-BR.md)

Primeiro, decida se precisa de um porte. Outra UART, mapa de memória,
frequência de timer ou rota de interrupção geralmente exige um **perfil de
placa**. Outro retorno de exceção, convenção de chamada ou mecanismo de
proteção exige trabalho em `arch/`. Um novo mecanismo de proteção muitas
vezes pode compartilhar um porte existente.

Comece com uma CPU, uma placa e uma forma de imprimir um caractere antes
do escalonamento. Faça a thread raiz executar com proteção antes de habilitar
SMP. Cada etapa apresenta um resultado observável para ajudar a localizar
uma falha de inicialização.

## 1. Defina o que precisa entregar

Use esta lista como referência, sem obrigação de dividir os arquivos da mesma forma:

```text
arch/<isa>/
    include/arch_config.h
    include/ulmk_arch.h
    include/ulmk_syscall_abi.h
    startup.S
    vectors.S ou trap.S
    ctx_switch.S
    arch.c
    linker/prologue.ld.in
    linker/vectors.ld.in       (se necessário)
cmake/toolchain-<isa>-gcc.cmake
<board>/
    board.cmake
    board_config.h
    dts/board.dts              (perfil com recursos)
    memory.ld
    board_init.c
    board_console.c
    board_services.c
```

Leia um [cabeçalho de contrato](../arch/riscv/include/ulmk_arch.h) completo
e compare com as chamadas do [escalonador](../kernel/sched/sched.c).
O kernel vê `<ulmk_arch.h>`, não instruções da ISA. O porte vê callbacks
`ulmk_kern_*`, não cabeçalhos privados do kernel. A placa fornece constantes
físicas. Não coloque endereços da placa no escalonador comum nem nos valores
padrão da ISA.

## 2. Descreva a placa e a ABI

Em `board.cmake`, defina `UL_BOARD_ARCH`, `ULMK_BOARD_CPU`, fontes, caminhos
de inclusão da placa e opções de CPU. Use a mesma ABI em C, assembly, na
invocação do linker e nos consumidores do SDK. Para emulação, descreva a
máquina, a CPU e os argumentos extras do QEMU. Veja o
[perfil virt](../boards/qemu_riscv_virt/board.cmake).

Para uma placa com recursos, siga a [árvore de dispositivos](../boards/qemu_riscv_virt/dts/board.dts)
desse perfil. Nomeie as faixas físicas com `ulmk,name`. Adicione um `ulmk,id`
estável e `ulmk,kind` apenas aos recursos destinados à delegação. Por exemplo,
exponha o contador sem expor o comparador do kernel. O [gerador de recursos](../tools/gen_resources.py)
produz `ulmk/resources.h`, `resources.c` e `resources.ld`.
[board.h](../include/ulmk/board.h) fornece `ulmk_board_resource_mask()`.
Se `ULMK_RESOURCE_PROBE_MASK` não for zero, implemente `ulmk_board_ready_resources()`
para indicar quais sondagens tiveram sucesso.

`board_config.h` define controladores, clocks, número de CPUs e particularidades
da plataforma. [gen_config.py](../tools/gen_config.py) produz `ulmk/platform.h`
a partir dele e `ulmk/config.h` a partir das opções de build. Inclua o
cabeçalho da plataforma em `arch_config.h` do porte. Mantenha ali os
deslocamentos da ISA, tamanhos dos frames e limites de codificação.
Não edite arquivos gerados.

Por exemplo, a geometria a seguir descreve janelas de potência de dois com
alinhamento natural e mínimo de oito bytes; não é um mapa universal de MPU:

```c
#define ULMK_ARCH_REGION_ALIGN	64
#define ULMK_ARCH_MPU_WIN_POW2	1
#define ULMK_ARCH_MPU_WIN_MIN	8u
```

Defina `ulmk_arch_ctx_t`, `ulmk_arch_irq_key_t`, `ulmk_spinlock_t` e
`ulmk_arch_region_t` conforme a [API de arquitetura](arch_api_spec.pt-BR.md).
Para uma troca baseada na pilha, o estado salvo no descritor pode se resumir a:

```c
typedef struct {
	uint32_t sp;
} ulmk_arch_ctx_t;
```

O exemplo pressupõe um SP de 32 bits e um frame completo salvo em outro
local. Mantenha `ctx` como primeiro campo do TCB. Registre os deslocamentos
compartilhados com o assembly. Defina de `ULMK_SYSCALL_0` a `ULMK_SYSCALL_4`
de acordo com os [números de syscall](../include/ulmk/syscall_nr.h);
informe ao compilador quais registradores e memória podem mudar. Inclua as
estruturas de resultado esperadas pelo [redirecionador da ABI](../include/ulmk/syscall_abi.h).

## 3. Integre o build antes de escrever o reset

A [resolução da placa](../cmake/board_resolve.cmake) lê o perfil. Registre
a ISA e a toolchain em [arch.cmake](../cmake/arch.cmake); indicar uma
toolchain explicitamente não elimina a verificação de ISA suportada.
Use o triplo real do compilador. Este trecho segue a
[toolchain RV32](../cmake/toolchain-riscv-gcc.cmake):

```cmake
include("${CMAKE_CURRENT_LIST_DIR}/board_resolve.cmake")
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR riscv32)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(triple "riscv-none-elf")
find_program(CMAKE_C_COMPILER "${triple}-gcc" REQUIRED)
find_program(CMAKE_ASM_COMPILER "${triple}-gcc" REQUIRED)
find_program(CMAKE_OBJCOPY "${triple}-objcopy" REQUIRED)
find_program(CMAKE_SIZE "${triple}-size" REQUIRED)
set(CMAKE_C_FLAGS_INIT "-ffreestanding -fno-builtin")
set(CMAKE_ASM_FLAGS_INIT "-ffreestanding")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-nostartfiles -Wl,--gc-sections")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
```

Em [arch_sources.cmake](../cmake/arch_sources.cmake), coloque os mecanismos em
`ULMK_ARCH_KERNEL_SOURCES` e os objetos de reset e do lado da placa em
`ULMK_ARCH_EXE_SOURCES`. Confira os [alvos de demo e SDK](../CMakeLists.txt):
o SDK empacota bibliotecas estáticas separadas do kernel e da placa.
Exija símbolos fortes para hooks obrigatórios; selecione pelo build um stub
para um hook vazio de placa. Controle hooks opcionais por configuração.
Uma referência fraca pode não extrair o objeto da biblioteca.

**Verificação:** uma configuração limpa seleciona o compilador, os cabeçalhos
do porte, o mecanismo de proteção e a placa corretos nas duas bibliotecas.
Rejeite combinações sem suporte em [config.cmake](../cmake/config.cmake).

## 4. Faça o linker e o reset concordarem

Mantenha seções genéricas em [linker/kernel](../linker/kernel/), fragmentos
da ISA em `arch/<isa>/linker/` e bancos físicos na placa. Com DTS,
`resources.ld` fornece `MEMORY`; placas legadas o fornecem em `memory.ld`.
Declare `KERNEL_FLASH`, `KERNEL_RAM`, `SHARED_RAM` e `PERIPH` e qualquer
alias exigido pelo cabeçalho de boot do chip. Estes valores vêm da
[virt](../boards/qemu_riscv_virt/memory.ld):

```ld
ULMK_KERNEL_STACK_SIZE = 0x1000;
ULMK_ISR_STACK_SIZE    = 0x0800;
ULMK_MPU_ALIGN         = 64;
HAVE_CSA               = 0;
HAVE_SMALL_DATA        = 0;
HAVE_BMHD              = 0;
```

Use o formato e a arquitetura reais do linker em `prologue.ld.in`.
`ENTRY` nomeia o ponto de entrada; `EXTERN` força a extração da biblioteca:

```ld
OUTPUT_FORMAT("elf32-littleriscv")
OUTPUT_ARCH(riscv)
ENTRY(_start)
EXTERN(_start)
```

[generate_ld.py](../cmake/generate_ld.py) prioriza os fragmentos de vetores
da placa, depois os da arquitetura e por fim os padrões comuns. Use `KEEP`
para reset e vetores. Confira as leituras reais no reset, não apenas a entrada
do ELF: [Cortex-M](../arch/arm/linker/vectors.ld.in) exige MSP e PC iniciais
na tabela de vetores no início; [RV32](../arch/riscv/linker/vectors.ld.in)
coloca a inicialização primeiro. Registre seções adicionais só quando
necessárias, como [pools de CSAs](../arch/tricore/linker/csa_pool.ld.in),
`ULMK_CSA_POOL_SIZE`, pools secundários e small data. `HAVE_BMHD` seleciona
um cabeçalho de boot do chip.

**Verificação:** inspecione o script gerado e o mapa de linkedição. Confira
alinhamento das pilhas, espaçamento dos vetores, endereços de carga e
execução e limites das regiões. O trampolim de entrada do usuário precisa
ser executável sem privilégios de kernel.

## 5. Chegue ao boot comum

Mascare interrupções, defina o SP do kernel alinhado conforme a ABI e prepare
apenas os recursos necessários para executar C. Transfira o controle para
`ulmk_kern_start`. Por exemplo, este é o caminho primário do
[reset RV32](../arch/riscv/startup.S), omitindo a seleção das secundárias:

```asm
csrci   mstatus, 0x8
la      sp, _ulmk_kernel_stack_top
andi    sp, sp, -16
j       ulmk_kern_start
```

No [TriCore](../arch/tricore/startup.S), monte a cadeia de CSAs livres antes
de qualquer `CALL` e carregue as bases de small data. No
[Cortex-M](../arch/arm/startup.S), instale VTOR e prepare a ABI de ponto
flutuante escolhida. São pré-requisitos da CPU, não motivos para duplicar
a inicialização do ambiente C.

[ulmk_kern_start](../kernel/init/init.c) chama `ulmk_board_init()` **primeiro**.
Use apenas hardware e constantes; não dependa de RAM inicializada ou BSS
zerada, não chame o kernel nem habilite interrupções. Retorne ao código comum,
que executa:

| Operação | Símbolos do linker |
|---|---|
| Copiar dados do kernel | De `__ulmk_kernel_data_load` para `[_ulmk_kernel_data_start, _ulmk_kernel_data_end)` |
| Zerar BSS do kernel | `[_ulmk_kernel_bss_start, _ulmk_kernel_bss_end)` |
| Copiar dados de usuário | De `__ulmk_user_data_load` para `[_ulmk_user_data_start, _ulmk_user_data_end)` |
| Zerar BSS de usuário e preenchimento | `[_ulmk_user_data_end, _ulmk_user_pool_start)` |

Só então `ulmk_arch_init(info)` instala o estado local e retorna. A rotina
comum finaliza os recursos da placa e chama `ulmk_kern_main(info)`.
Forneça `ulmk_printk_char_out()` para diagnósticos iniciais. Inicie os
serviços de usuário separadamente em `ulmk_root_thread()`, nunca no hook de reset.

**Verificação:** o [caso de BSS no boot](../tests/sdk_suite/boot_bss/) deve
encontrar dados inicializados e zerados. Se nenhum caractere aparecer, confira
a posição do reset, a pilha, os hooks iniciais e o símbolo efetivo do console
antes de depurar o IPC.

## 6. Inicie e retome uma thread

Implemente mascaramento de IRQs, salvamento e restauração aninhados, idle,
halt, ID da CPU e CLZ. Monte um contexto para `ulmk_user_thread_entry(entry, arg)`
no privilégio solicitado. Ela encerra a thread se a função retornar.
A primeira execução salva um contexto inicial real; não precisa passar
`NULL`. Recupere apenas contextos inativos.

Declare `ULMK_ARCH_KSTACK_SIZE` em bytes (zero se não houver reserva
privada) e `ULMK_ARCH_CTX_FABRICATE_ON_AFFINITY_CPU` em `arch_config.h`.
Ative a segunda opção só quando a CPU remota não puder montar o contexto.
Implemente os dois motivos de troca de `ulmk_arch_sched_switch` conforme o
[contrato do porte](arch_api_spec.pt-BR.md). Mantenha as interrupções locais
mascaradas até a transição do porte para a primeira thread.

Em uma troca por software, preserve todos os registradores que a função
chamada deve salvar e o endereço de retorno, grave o SP antigo, carregue o
novo SP e restaure o frame de destino. Um trap assíncrono também precisa
preservar os registradores temporários interrompidos.

- [Exemplo ARM](../arch/arm/ctx_switch.S): `push {r4-r11, lr}` é só o
  começo. Preserve PSP, CONTROL, PRIMASK e o estado FP opcional no MSP
  privado da thread. A primeira execução exige modo Handler.
- [Exemplo TriCore](../arch/tricore/ctx_switch.S): `svlcx` completa o
  contexto salvo. Troque PCXI com `dsync` antes de `mtcr` e `isync`
  depois. Zere o CDC ativo antes de `rslcx` e `rfe`.

**Verificação:** alterne entre threads e retome em várias profundidades de
chamada. Se só builds otimizados falharem, compare os deslocamentos salvos,
os registradores declarados como alterados e o alinhamento da pilha.
Dimensione cada pilha para a cadeia de chamadas mais profunda do tratador,
inclusive a idle ao receber uma IPI.

## 7. Encaminhe traps, interrupções e ticks

Instale vetores e pilhas de exceção antes de aceitar IRQs. Mantenha as IRQs
locais mascaradas durante a execução do kernel. Capture os argumentos antes
que o primeiro prólogo C possa sobrescrevê-los. A ordem essencial de uma
syscall é:

```c
ret = ulmk_kern_trap_syscall(nr, args);
ulmk_kern_sched_dispatch(false);
ret = ulmk_kern_syscall_ret_resolve(ret);
```

Grave `ret` no frame do chamador retomado e restaure sua proteção. Confira
o PC de retorno: uma syscall deve continuar após a instrução; uma falha
de memória resolvida deve repetir a instrução.

Para IRQs de dispositivos, implemente configuração e registro, mascaramento
e desmascaramento, ACK, consulta de pendência e disparo de teste conforme o
suporte. Chame `ulmk_kern_irq_dispatch(srpn)`, conclua o trabalho do controlador
e chame `ulmk_kern_sched_dispatch(true)`. O servidor limpa a condição no
dispositivo antes de `ulmk_irq_ack()`. Use um único nível de IRQ. Se a troca
exigir assembly, prepare-a para o epílogo atual.

Implemente `ulmk_arch_tick_init()` e `ulmk_arch_tick_ack()` com o clock da
placa. Inicie o tick primário com `ulmk_tick_start()`. A chamada completa
`ulmk_kern_timer_tick()` já reconhece e despacha. Para um lote, use ACK
de hardware e `ulmk_kern_timer_pulse()` seguidos por uma saída comum.
Nunca consulte o tempo em laço nem peça à idle para executar o escalonador.

**Verificação:** [preempção](../tests/sdk_suite/preempt/) e
[timeouts de notificação](../tests/sdk_suite/notif_timeout/) devem funcionar
mesmo se a thread interrompida não ceder a CPU. Se o tempo parar, confira a
máscara restaurada, o rearme do timer e o despacho de saída.

## 8. Proteja a thread de destino

Codifique exatamente os limites estáticos de código e RAM de usuário.
Fixe a pilha se ainda não estiver coberta. Mantenha MMIO fora do mapa
estático de usuário. Ao mudar o dono, descarte as janelas dinâmicas.
Em falhas de proteção de usuário, extraia endereço e acesso, chame
`ulmk_kern_mem_fault()` e repita a instrução apenas em caso de sucesso.
Uma janela já residente ou impossível de representar não é sucesso.
Encaminhe falhas isoláveis a `ulmk_kern_trap_recoverable()` e fatais
a `ulmk_kern_trap_panic()`.

**Verificação:** exercite [mais áreas que slots](../tests/sdk_suite/mem_many_areas/),
[revogação](../tests/sdk_suite/mem_revoke/) e [política de falhas](../tests/sdk_suite/fault_policy/).
Se o hardware não fornecer o endereço da falha, documente as garantias
reduzidas, como no [perfil TriCore QEMU](../arch/tricore/quirks/qemu/TRAP_LIMITATIONS.pt-BR.md).

## 9. Adicione SMP somente depois de validar UP

Garanta RAM coerente para o kernel, publicação alinhada de 32 bits sem locks,
spinlocks reais entre CPUs e uma interrupção capaz de acordar cada destino.
Mascarar IRQs locais não serializa outra CPU. CAS e soma devem retornar o
valor anterior. Inspecione as instruções geradas antes de confiar nas
operações atômicas do compilador.

Mantenha as CPUs secundárias em espera com pilhas privadas. Libere-as só
após a inicialização compartilhada; entre em `ulmk_kern_secondary_main()`
para a inicialização local. Publique `current` antes de sinalizar prontidão.
Preserve afinidade fixa e despertares pendentes. Só a CPU0 avança timeouts
em software, mesmo com um timer por CPU.

Publique entradas da fila com release, ordene a RAM antes da escrita de IPI,
limpe a fonte antes de consumir com acquire e implemente uma interrupção
local real para o trabalho restante. Siga as [responsabilidades em SMP](smp_spec.pt-BR.md)
e teste [revogação remota](../tests/sdk_suite/smp_mem_shootdown/) além dos despertares.

## 10. Valide a interface distribuída

Adicione o compilador, a invocação do QEMU e a seleção de placa a
[dev.py](../tools/dev.py) e [sdk_case.mk](../tests/sdk_suite/sdk_case.mk).
Confira o [empacotamento do SDK](../tools/sdk_build.sh), as chaves de cache
para opções incompatíveis e as [regras de arquitetura de caixa branca](../tests/arch/).
Os casos do SDK usam as bibliotecas distribuídas; não duplique listas de
fontes do kernel em cada caso. O modo `integ` de caixa branca usa `gen_config`;
o SDK gera seus próprios cabeçalhos.

Execute a partir da raiz do repositório pelo utilitário do contêiner de
desenvolvimento. O exemplo usa uma placa UP suportada; substitua-a pelo novo
perfil assim que o executor o reconhecer:

```bash
BOARD=boards/qemu_riscv_virt
python3 tools/dev.py tests unit --board "$BOARD"
python3 tools/dev.py tests e2e --board "$BOARD"
python3 tools/dev.py build --board "$BOARD" --clean --no-components --component hello_world
python3 tools/dev.py build qemu --board "$BOARD"
python3 tools/dev.py build --board "$BOARD" --clean --no-components --component ping_pong
timeout --kill-after=5 25 python3 tools/dev.py build qemu --board "$BOARD"
```

Exija a saudação e a saída normal do simulador em `hello_world`. `ping_pong`
precisa do repositório irmão `ulmk_apps`; como executa continuamente, exija
`ping_pong: round` antes do timeout. Compile separadamente: cada demo possui
sua própria thread raiz. Repita em `qemu_tc3xx`, `qemu_riscv_virt`,
`qemu_mps2_an500` e `qemu_mps2_an505`. Confira os casos ignorados além do
resultado final.

Mantenha separadas as verificações específicas de arquitetura:

```bash
python3 tools/dev.py tests integ --test sdk_suite/arch_whitebox/ctx_early_tricore
python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt --include-smp
python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt_smp4 --include-smp4
```

Esses jobs SMP são exclusivos do RV32. Veja o [guia RV32](arch/riscv_implementation.pt-BR.md)
para Sv32 e a distinção entre simulação e hardware. Registre qual placa,
ABI, mecanismo de proteção e número de CPUs cada resultado realmente cobre.
