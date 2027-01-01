# RISC-V RV32: do reset à primeira thread protegida

[![Read this documentation in English](../assets/icons/en.svg)](riscv_implementation.md)

<!-- doc:reference -->

[Portabilidade](../pt-BR/porting/index.md) · [API de arquitetura](../arch_api_spec.pt-BR.md) · [Guia de porte](../arch_porting_guide.pt-BR.md) · [SMP](../smp_spec.pt-BR.md)

O exemplo deste guia é a placa [QEMU virt](../../boards/qemu_riscv_virt/board.cmake).
Ela seleciona `rv32imac_zicsr_zifencei`, `ilp32`, 16 MiB de RAM e `-bios none`.
A [toolchain](../../cmake/toolchain-riscv-gcc.cmake) usa o `riscv-none-elf-gcc`
do xPack. CLINT e PLIC fazem parte desse perfil; o caminho do CLIC descrito
adiante se aplica a outros SoCs.

## 1. Inicialize um único kernel e libere os demais harts

Um hart é um contexto de execução de hardware. [startup.S](../../arch/riscv/startup.S)
limpa `mstatus.MIE` e lê `mhartid`. O hart 0 alinha a pilha do kernel em
16 bytes e salta para [ulmk_kern_start](../../kernel/init/init.c).
Essa função chama `ulmk_board_init()` **antes** de copiar `.data` e zerar
`.bss` do kernel e do espaço de usuário. Em seguida chama `ulmk_arch_init()`,
publica os recursos da placa quando configurados e entra em `ulmk_kern_main()`.
O porte aponta `mtvec` para `_trap_handler` e inicializa a proteção.

Os demais harts usam pilhas de boot privadas de 4096 bytes. Em
[smp.c](../../arch/riscv/smp.c), aguardam primeiro o sinal global de boot e
depois a liberação individual. O hart 0 publica a função de entrada antes
de liberar cada hart e, na `virt`, aciona MSIP. O destino limpa MSIP e entra
em `ulmk_kern_secondary_main()`, inicializa vetores, proteção e tick locais e
inicia seu escalonador. Publica `current` antes de sinalizar prontidão.
Não repete a inicialização da RAM.

A placa padrão descreve dois harts, mas uma imagem UP escalona apenas no
hart 0. Em SMP, a afinidade é fixa. Cada CPU controla sua fila de prontas;
a CPU0 controla o IPC e a roda de temporizadores. Os spinlocks usam
`lr.w`/`sc.w` e barreiras. A operação `ulmk_arch_atomic_cas()` de
[arch.c](../../arch/riscv/arch.c) mascara apenas IRQs locais; não serve de
lock entre harts. Antes da escrita em MSIP, `fence rw, ow` ordena a
publicação na fila. Limpe a fonte local antes de consumir o trabalho;
outro pulso local pode solicitar nova rodada. Pulsos podem se combinar.

## 2. Distinga os dois frames na pilha

| Frame | Quando existe | O que deve sobreviver |
|---|---|---|
| [Troca](../../arch/riscv/ctx_switch.S), 64 bytes | Chamada C suspensa ou primeira execução | `ra`, `s0`–`s11`; `ctx->sp` localiza o frame. |
| [Trap](../../arch/riscv/trap.S), 148 bytes | Exceção ou IRQ na pilha interrompida | Registradores inteiros, incluindo `t3`–`t6`, SP original, `mepc`, `mstatus`, `mcause`. |

`ulmk_arch_ctx_init()` monta o frame de troca com o trampolim em `ra`, a
função de entrada em `s0` e o argumento em `s1`. `_ulmk_thread_trampoline_u`
define `MPP=U`, `MPIE=1` e `mepc=ulmk_user_thread_entry` e executa `mret`.
Usuários e drivers executam em U-mode. A idle usa `_ulmk_thread_trampoline_m`
em M-mode com interrupções habilitadas. A troca atual não salva registradores
de ponto flutuante; mudar apenas `-march` não adiciona suporte ao contexto FP.

Em uma syscall, a [ABI](../../arch/riscv/include/ulmk_syscall_abi.h) coloca o
número em `a7` e os argumentos em `a0`–`a3`. `_ulmk_trap_dispatch()` reconhece
`ecall` (causa 8 ou 11), avança o `mepc` salvo em quatro bytes, chama
`ulmk_kern_trap_syscall()` e depois `ulmk_kern_sched_dispatch(false)`.
Se o chamador bloquear, a continuação em C e o frame do trap ficam na pilha
dele. Na retomada, `ulmk_kern_syscall_ret_resolve()` fornece o valor final de
`a0` e `ulmk_kern_trap_mpu_restore()` restaura o mapa atual.

A preempção por ISR usa a mesma troca síncrona, com `from_isr=true`.
Mantenha `MIE` zerado durante o epílogo: só `mret` o restaura a partir de
`MPIE`. Perder `t3`–`t6` pode corromper os cálculos de endereço gerados
pelo compilador; perder `mcause` pode deixar as IRQs do CLIC mascaradas.

## 3. Decida se a instrução pode ser repetida

O [CMake](../../cmake/arch_sources.cmake) seleciona uma única implementação de
`ulmk_arch_mpu_*`. Ambas separam a lista de áreas autorizadas do pequeno
conjunto de janelas residentes. O código de usuário é RX, a RAM entre
`_ulmk_user_ram_start` e `_ulmk_user_pool_start` é RW e uma pilha fora dessa
faixa fica fixa. Trocar de thread descarta os mapeamentos dinâmicos.
Restaurar a mesma thread pode preservá-los. MMIO exige delegação.

| Acesso | Falha de acesso PMP | Falha de página Sv32 |
|---|---|---|
| Busca de instrução | 1 | 12 |
| Leitura | 5 | 13 |
| Escrita | 7 | 15 |

Para uma falha de U-mode, o despachante passa `mtval` e o tipo de acesso a
[ulmk_kern_mem_fault](../../kernel/mem/mem.c). Se a área permitir o acesso e
o mecanismo instalar a janela, retorne **sem avançar `mepc`**. Caso contrário,
siga o tratamento de falha da thread. Por exemplo, a primeira leitura de um
contador delegado pode ser repetida; uma escrita em um contador somente de
leitura não pode. Nenhum dos dois mecanismos aceita janelas dinâmicas de
execução ou somente de escrita.

### PMP: limites exatos com oito slots

Com `ULMK_CONFIG_MMU=0`, [mpu_pmp.c](../../arch/riscv/mpu_pmp.c) usa entradas
sem bloqueio, que não restringem acessos normais de M-mode. Na `virt`, cada
par top-of-range (TOR) usa um slot OFF como limite inferior:

| Slots | Uso |
|---|---|
| 1–2 | Código de usuário, `ULMK_ARCH_PMP_UTEXT=2`. |
| 3–4 | RAM de usuário, `ULMK_ARCH_PMP_URAM=4`. Arredondar para fora poderia incluir RAM do kernel. |
| 7 | `ULMK_ARCH_PMP_TEMP0/1` coincidem aqui. Use `ulmk_arch_pmp_map_temp()` e `ulmk_arch_pmp_unmap_temp()` em par na inicialização. |
| 0, 5, 6 | Primeiro slot livre para a pilha se necessário; os demais recebem janelas dinâmicas em rodízio. |

Em outras placas, desconte `ULMK_ARCH_PMP_RESERVED_MASK`. Janelas NAPOT são
potências de dois com alinhamento natural e no mínimo 8 bytes, inteiramente
dentro da área. O alinhamento de alocação é 64 bytes. Consulte
[arch_config.h](../../arch/riscv/include/arch_config.h).

### Sv32: tradução identidade com permissões por página

`ULMK_CONFIG_MMU=1` exige `ULMK_BOARD_HAVE_SV32` e exclui
`ULMK_CONFIG_BOARD_PMP_EXTRA`. [mmu_sv32.c](../../arch/riscv/mmu_sv32.c)
mapeia cada endereço virtual para o mesmo endereço físico. Acessos normais
de M-mode ignoram `satp`; sem delegação, falhas de página chegam a M-mode.
Uma entrada PMP NAPOT RWX cobre todo o espaço para que as tabelas de páginas
controlem os acessos de U-mode. Sem ela, o PMP negaria primeiro um acesso
sem correspondência. A inicialização relê `satp` e aciona o pânico se o
hart rejeitar o modo.

Cada hart tem uma raiz de 1024 entradas e `ULMK_ARCH_SV32_L2_NUM` tabelas
de segundo nível (duas por padrão), todas estáticas e alinhadas em 4 KiB.
As folhas marcam U, A e D para evitar falhas de acesso e modificação por
esses bits. O porte mantém o mapa estático, fixa as páginas da pilha e
carrega uma página de 4 KiB por falha. O anel `ULMK_ARCH_SV32_DYN_MAX`
(32 por padrão) substitui páginas em rodízio. `sfence.vma` invalida traduções
individuais ou todo o conjunto local quando a estrutura das tabelas muda.
A invalidação libera tabelas exclusivamente dinâmicas. A revogação remota
usa as mesmas chamadas entre CPUs do PMP; não há tabelas compartilhadas.

`ULMK_ARCH_REGION_ALIGN` e `ULMK_ARCH_MPU_WIN_MIN/MAX` valem 4096.
O gerador do linker usa `--page-align`; alocações anônimas alinhadas e
pilhas consomem ao menos uma página cada. Delegue páginas inteiras de MMIO.

## 4. Acompanhe uma interrupção até a saída

[board_config.h](../../boards/qemu_riscv_virt/board_config.h) define
`ULMK_ARCH_HAVE_CLINT`, `ULMK_ARCH_HAVE_PLIC` e `ULMK_ARCH_HAVE_CLIC`.
[irq.c](../../arch/riscv/irq.c) encaminha `mcause` aos controladores escolhidos.

- [CLINT](../../arch/riscv/irq_clint.c): MTIP chama `ulmk_kern_timer_tick()`
  diretamente. Cada hart rearma seu `mtimecmp` com `mtime + período`
  (10 MHz na `virt`); só a CPU0 avança os timeouts. O tratamento de MSIP
  limpa a fonte, chama `ulmk_kern_ipi_resched()` em SMP, atende eventuais
  vínculos de teste e faz um único despacho na saída comum da ISR.
- [PLIC](../../arch/riscv/irq_plic.c): obtenha o ID externo, converta-o em
  SRPN, despache o vínculo, conclua o ID e verifique se há preempção.
  O servidor do driver aguarda a notificação e limpa a condição no dispositivo.
- [CLIC](../../arch/riscv/irq_clic.c), **ausente na virt padrão**: o modo 3
  de `mtvec` exige alinhamento de 64 bytes. Atenda até 16 requisições do mesmo
  nível, reduza MIL uma vez por `riscv_clic_drop_mil()` com as IRQs mascaradas
  e despache uma vez. `mret` recarrega MIL de `mcause.MPIL`. Sem CLINT, a
  placa fornece o tick; ao processar um lote, ela pode reconhecer o tick
  e usar `ulmk_kern_timer_pulse()`.

## 5. Localize os recursos da placa

A [árvore de dispositivos](../../boards/qemu_riscv_virt/dts/board.dts) distingue
um endereço conhecido pelo kernel de um recurso que pode ser delegado.

| Base | Uso na `virt` |
|---|---|
| `0x80000000`, `0x80040000` | Código e RAM do kernel no primeiro MiB da DRAM |
| `0x80100000`, `0x80200000` | RAM compartilhada e heap de usuário |
| `0x02000000`, `0x0200B000` | CLINT/MSIP e `MTIME_PAGE`; `mtimecmp` permanece privado |
| `0x0C000000`, `0x10000000` | PLIC e UART 16550 |
| `0x00101000`, `0x00100000` | RTC Goldfish e encerramento do teste |

[board_timer_start](../../boards/qemu_riscv_virt/board_timer.c) mapeia
`MTIME_PAGE` somente para leitura com `ulmk_mem_map_resource()` e inicia o tick.
`board_timer_now_ticks()` lê a palavra baixa no deslocamento `0xFF8`, não o
CSR `time`. `board_timer_sleep_us()` arredonda para cima em milissegundos
(mínimo de um) e chama `ulmk_sleep_ms()`. A espera não usa RTC nem laço ativo.

## 6. Exercite uma configuração por vez

Na raiz do repositório, o utilitário executa o build e as suítes no contêiner
de desenvolvimento:

```bash
BOARD=boards/qemu_riscv_virt
python3 tools/dev.py build --board "$BOARD" --clean --no-components --component hello_world
python3 tools/dev.py build qemu --board "$BOARD"
python3 tools/dev.py tests unit --board "$BOARD"
python3 tools/dev.py tests e2e --board "$BOARD"
python3 tools/dev.py tests e2e --board "$BOARD" --include-smp
python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt_smp4 --include-smp4
python3 tools/dev.py build --board "$BOARD" --clean --enable-mmu
python3 tools/dev.py tests e2e --board "$BOARD" --enable-mmu
python3 tools/dev.py tests silicon --board "$BOARD" --enable-smp
python3 tools/dev.py tests silicon --board "$BOARD" --enable-mmu
```

[sv32_unit](../../tests/sv32_unit/) simula `satp` e `sfence.vma` para verificar
PTEs, substituição, esgotamento de L2 e estado por hart. O job de quatro
harts executa apenas `smp_*` e `smp4_*`. O teste de caixa branca dos CSAs do
TriCore não se aplica.

Na `virt`, [tests silicon](../../tools/dev.py) executa imagens separadas de
`ulmk_apps` **no QEMU** até `SILICON_<NAME>: PASS` ou `FAIL`. Não há adaptadores
do gerenciador de dispositivos. `silicon_smp_smoke` e `silicon_smp_ipc` exigem
SMP. `silicon_wcet` usa `-icount shift=0` em um hart: o relógio virtual conta
instruções de todos os harts, por isso a execução concorrente contaminaria a
amostra. `silicon_stress` também usa contagem de instruções.
