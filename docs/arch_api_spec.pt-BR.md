# O contrato entre o kernel e o porte de uma arquitetura

[![Read this documentation in English](assets/icons/en.svg)](arch_api_spec.md)

<!-- doc:reference -->

[Portabilidade](pt-BR/porting/index.md) · [Guia de porte](arch_porting_guide.pt-BR.md) · [API de usuário](api_spec.pt-BR.md) · [SMP](smp_spec.pt-BR.md)

Use esta especificação para decidir **quem toma cada decisão** e **o que
deve estar garantido no retorno**. As seções 1–12 tratam da interface comum.
As seções 13–15 mostram como os portes a implementam; seus registradores
e formatos de frame não são requisitos para uma nova ISA.

## 1. Localize a fronteira

O kernel decide qual thread executa, quais áreas ela pode acessar e qual
notificação recebe uma IRQ. O porte concretiza essas decisões na CPU local.
A placa descreve a memória e os dispositivos presentes.

| Local | Responsabilidade |
|---|---|
| `arch/<isa>/include/ulmk_arch.h` | Tipos, operações de hardware e callbacks do kernel. Compare [TriCore](../arch/tricore/include/ulmk_arch.h), [RV32](../arch/riscv/include/ulmk_arch.h) e [Cortex-M](../arch/arm/include/ulmk_arch.h). |
| `include/arch_config.h` do porte | Constantes da ISA, escolhas da plataforma e geometria da proteção. |
| `include/ulmk_syscall_abi.h` do porte | Instrução, operandos, registrador de retorno e registradores que o compilador deve considerar alterados. |
| `startup.S`, `vectors.S` ou `trap.S`, `ctx_switch.S` | Reset, entrada e saída de exceções, suspensão e retomada. |
| `arch.c` e implementações auxiliares | CPU, proteção, timer, interrupções e SMP. Veja a [seleção de fontes](../cmake/arch_sources.cmake). |

## 2. Respeite a direção das dependências

O kernel chama `ulmk_arch_*` via `<ulmk_arch.h>`; não deve nomear registradores
nem incluir cabeçalhos de implementação do porte. O porte extrai o estado
do hardware e chama `ulmk_kern_*` sem incluir cabeçalhos internos do kernel.
Os hooks da placa implementam a [interface de placa](../include/ulmk/board.h),
não a política de escalonamento. Os links para fontes do kernel explicam
quem chama cada função; não indicam cabeçalhos a importar.

## 3. Represente o estado sem expor a ISA

`ulmk_arch_ctx_t ctx` é o primeiro membro do [bloco de controle da thread
(TCB)](../kernel/include/ulmk_thread_internal.h). O assembly recebe um ponteiro
para o contexto. Mantenha os deslocamentos dos campos sincronizados com o
tipo; o restante do TCB é privado. Pode bastar um ponteiro de pilha ou a
cabeça de uma cadeia de frames, desde que permita recuperar os registradores
necessários à retomada.

`ulmk_arch_irq_key_t` é opaco. Restaure-o na mesma CPU.
`ulmk_spinlock_t` tem o inicializador estático `ULMK_SPINLOCK_INIT`.
O descritor comum de região é:

```c
typedef struct {
	uintptr_t base;
	size_t size;
	uint32_t perms;
	uint8_t type;
} ulmk_arch_region_t;
```

`[base, base + size)` exclui o limite superior. `perms` combina `ULMK_PERM_READ`,
`WRITE`, `EXEC` e `USER` com o mesmo prefixo definido em
[microkernel.h](../include/ulmk/microkernel.h). Os tipos `ULMK_REGION_*` são
`CODE=0`, `DATA=1`, `STACK=2`, `HEAP=3`, `PERIPH=4`, `SHARED=5`, `GRANT=6`.
O tipo descreve o uso; não concede acesso.

## 4. Prepare o ambiente C uma única vez

1. Na CPU primária, `_start` mascara interrupções e prepara a pilha e os
   demais pré-requisitos para chamar C. Entra em `void ulmk_kern_start(void)`
   e não retoma a execução.
2. A [inicialização comum](../kernel/init/init.c) chama `void ulmk_board_init(void)`
   **antes** de realocar `.data` ou zerar `.bss`. O hook pode ajustar tempos
   de espera da flash, clocks ou RAM externa. Deve retornar sem usar APIs do
   kernel, depender do conteúdo de variáveis globais em RAM ou habilitar IRQs.
3. A rotina comum copia os dados do kernel, zera sua BSS, copia os dados de
   usuário e zera de `_ulmk_user_data_end` a `_ulmk_user_pool_start`.
   `void ulmk_arch_init(ulmk_boot_info_t *info)` já pode usar a RAM. Instale
   os vetores e o estado local da CPU. Mantenha zerados os dois campos
   legados do pool de contextos. `boot_info` fica em `.user_bss`,
   não na pilha privada do kernel.
4. Com `ULMK_CONFIG_BOARD_RESOURCES`, a inicialização zera `mem_count`,
   publica `resources` e `resource_mask` e limpa `USER_HEAP` se disponível.
   A extensão legada de RAM não é uma lista de memória livre.
5. [ulmk_kern_main](../kernel/kernel_main.c) inicializa o escalonador, a roda
   de temporizadores, a tabela de IRQs, a proteção e o alocador. Cria uma
   idle do kernel por CPU e uma única thread raiz de usuário na CPU0
   (prioridade 0, `ULMK_PRIV_DRIVER`, `ULMK_CAP_ALL`), habilita a proteção,
   libera as secundárias e inicia o escalonamento. Não retorna.

Aplicações fornecem `void ulmk_root_thread(const ulmk_boot_info_t *info)`.
Não chamam as entradas do kernel. A placa deve fornecer definições fortes
de `ulmk_board_init()` e `void ulmk_printk_char_out(char c)`. Esta última
deve funcionar antes do escalonamento e nos diagnósticos de falha, sem IRQs
nem IPC. Um build sem configuração inicial pode selecionar um hook vazio explícito.

## 5. Controle a CPU local

```c
ulmk_arch_irq_key_t ulmk_arch_cpu_irq_save(void);
void ulmk_arch_cpu_irq_restore(ulmk_arch_irq_key_t key);
void ulmk_arch_cpu_irq_enable(void);
void ulmk_arch_cpu_irq_disable(void);
void ulmk_arch_cpu_idle(void);
void ulmk_arch_cpu_halt(void);
uint32_t ulmk_arch_cpu_id(void);
uint32_t ulmk_arch_cpu_clz(uint32_t val);
```

- `save` mascara IRQs locais; restaure chaves aninhadas na ordem inversa.
  Uma restauração interna não pode habilitar uma CPU já mascarada. As operações
  incondicionais servem para transições em que o estado anterior não importa.
- Nenhuma IRQ local pode interromper uma syscall, trap ou ISR. Use um único
  nível efetivo de IRQ para tick, IPI e dispositivos. Não habilite interrupções
  dentro dos tratadores.
- A idle habilita IRQs e aguarda ou executa `NOP` se o despertar não for
  confiável. Nunca chama yield, consulta uma caixa de IPI nem escalona.
  `halt` é terminal; entre com as interrupções mascaradas.
- `cpu_id` devolve a CPU lógica. O [escalonador por bitmap](../kernel/sched/bitmap_rt.c)
  aplica `clz` a dois valores de 32 bits não nulos: o resumo dos grupos e
  a palavra selecionada.

## 6. Monte, suspenda e libere um contexto

```c
void ulmk_arch_ctx_init(ulmk_arch_ctx_t *ctx, void (*entry)(void *),
		       void *arg, uintptr_t stack_top, ulmk_privilege_t priv);
void ulmk_arch_ctx_switch(ulmk_arch_ctx_t *from, const ulmk_arch_ctx_t *to);
void ulmk_arch_ctx_free(ulmk_arch_ctx_t *ctx);
void ulmk_arch_sched_switch(ulmk_arch_ctx_t *from, const ulmk_arch_ctx_t *to,
			    unsigned int flags);
```

`ctx_init` prepara o privilégio solicitado e a pilha alinhada. O PC inicial
deve alcançar [ulmk_user_thread_entry](../kernel/init/user_entry.c) no mapa
de destino. Ela chama `entry(arg)` e, se houver retorno, `ulmk_thread_exit()`.
O porte declara a reserva privada de pilha (`ULMK_ARCH_KSTACK_SIZE`) e
se a montagem do contexto exige recursos locais da CPU
(`ULMK_ARCH_CTX_FABRICATE_ON_AFFINITY_CPU`). Nesse caso, a própria CPU de
afinidade monta o contexto da thread remota ao selecioná-la pela primeira vez.

O [escalonador](../kernel/sched/sched.c) instala o mapa de destino e passa
`&pc->startup_ctx` como `from` na primeira execução. **Não exija `from`
nulo.** Uma troca síncrona normal só retorna quando a thread de origem
volta a executar. Nunca libere frames ativos; `ctx_free` recupera os recursos
do porte depois que a thread deixa a CPU.

O escalonador chama `ulmk_arch_sched_switch` com `ULMK_SCHED_SWITCH_COOP`
na primeira execução e na suspensão cooperativa, ou com
`ULMK_SCHED_SWITCH_PREEMPT_ISR` quando uma interrupção causa a preempção
da thread em execução. Se a mesma thread vencer, não há chamada ao porte.
ARM e RISC-V fazem a troca síncrona; TriCore prepara a preempção para
**o epílogo desta interrupção**. Nenhum porte escolhe a próxima thread
ou adia o trabalho para a idle.

## 7. Instale apenas a memória autorizada

```c
void ulmk_arch_mpu_init(void);
void ulmk_arch_mpu_enable(void);
void ulmk_arch_mpu_disable(void);
void ulmk_arch_mpu_configure(uint8_t prs, const ulmk_arch_region_t *regions,
			     uint8_t count);
void ulmk_arch_mpu_switch(const ulmk_arch_region_t *regions, uint8_t count,
			 uint8_t prs);
bool ulmk_arch_mpu_load(const ulmk_arch_region_t *win);
void ulmk_arch_mpu_flush(void);
bool ulmk_arch_mpu_addr_permitted(uintptr_t addr, size_t size, uint32_t perms);
```

`init` prepara a proteção local. A entrada comum do kernel a chama mesmo
quando o porte já inicializou a proteção. `enable` e `disable` dependem do
hardware; nem todo mecanismo possui uma chave geral. `prs` é lógico
(0 kernel, 1 usuário/driver). `configure` é um hook de compatibilidade; o
escalonador usa `switch`. As implementações atuais de `addr_permitted`
retornam `true` e **não validam ponteiros de syscalls**.

1. Ao mudar o dono, `switch` remove as janelas dinâmicas anteriores e
   instala o mapa estático mais a região fixa da nova thread (normalmente a
   pilha). Usar o mesmo seletor não comprova que o dono é o mesmo. Não há
   mapeamento geral dos periféricos para usuários.
2. Em uma falha de proteção de usuário, passe o endereço e `ULMK_PERM_READ`,
   `ULMK_PERM_WRITE` ou `ULMK_PERM_EXEC` a
   [ulmk_kern_mem_fault](../kernel/mem/mem.c). Ela verifica a área e pede a
   [ulmk_area_window](../kernel/mem/area.c) uma janela dentro dos limites.
3. `load` só retorna verdadeiro para uma janela recém-instalada. Repita a
   mesma instrução. Se a janela já estiver residente, não puder ser codificada
   ou não tiver autorização, não entre em laço: siga a política da seção 12.
4. Ao desmapear ou revogar, `flush` descarta janelas dinâmicas locais.
   Um dono remoto exige uma chamada entre CPUs. Retornar ao mesmo mapa sem
   revogação pode preservar as janelas residentes.

| Constante do porte | Efeito |
|---|---|
| `ULMK_ARCH_REGION_ALIGN` | Alinhamento de alocação para áreas anônimas e pilhas. |
| `ULMK_ARCH_MPU_WIN_POW2` | Quando ativa, exige potências de dois com alinhamento natural. |
| `ULMK_ARCH_MPU_WIN_MIN` / `ULMK_ARCH_MPU_WIN_MAX` opcional | Granularidade mínima e extensão máxima em torno da falha. |
| `ULMK_ARCH_MPU_EAGER_PHYS` | Sem endereço de falha confiável, cubra as pilhas estaticamente e fixe uma área física. Atualize-a ao mapear, trocar e revogar. |

## 8. Entregue IRQs de dispositivos

```c
void ulmk_arch_irq_vectors_init(uintptr_t trap_table, uintptr_t irq_table,
				uintptr_t isr_stack_top);
void ulmk_arch_irq_src_configure(uint8_t srpn, uint8_t priority, uint8_t cpu_id);
void ulmk_arch_irq_src_register(uint8_t srpn, uint32_t src_reg_addr);
void ulmk_arch_irq_src_enable(uint8_t srpn);
void ulmk_arch_irq_src_disable(uint8_t srpn);
void ulmk_arch_irq_src_ack(uint8_t srpn);
bool ulmk_arch_irq_src_is_pending(uint8_t srpn);
void ulmk_arch_irq_src_trigger(uint8_t srpn);
bool ulmk_arch_irq_attach_call(ulmk_irq_attach_fn_t fn, void *data,
			       const ulmk_arch_region_t *regions, uint8_t count);
```

Instale as tabelas e pilhas de exceção aplicáveis antes de aceitar IRQs.
`srpn` identifica uma fonte lógica. Configure a rota separadamente da
habilitação da entrega. Vínculos de hardware usam `register` para o endereço
da fonte. Consultas de pendência e disparos sintéticos de teste dependem
do controlador. Com `ULMK_CONFIG_BOARD_IRQ_CTRL`, o kernel conecta e
desconecta a rota da placa ao criar e remover o vínculo.

O [despacho de IRQ](../kernel/irq/irq.c) ignora vínculos ausentes ou
desabilitados. Normalmente mascara a fonte e sinaliza uma notificação. O
servidor aguarda, limpa a condição no periférico e chama `ulmk_irq_ack()`
para reabrir a linha. Concluir a requisição no controlador não elimina
um nível ativo no dispositivo.

Com `ULMK_CONFIG_IRQ_ATTACH`, um driver com `ULMK_CAP_IRQ` pode registrar
um callback privilegiado curto. O kernel registra por CPU o dono, a fonte
e `in_irq_attach` e passa o descritor de pilha do dono, se houver.
Isso não garante um mapa isolado do dono. Limite-se a poucas operações em
registradores: nada de esperas, logs, chamadas de ROM, manutenção de cache
ou syscalls (o roteador retorna `ULMK_EPERM`). `true` solicita ACK e
notificação pelo kernel; `false` deixa o rearme com o callback, sem
notificação. Uma falha no attach segue o tratamento de falha do dono,
não equivale a um retorno normal `false`.

## 9. Diferencie o tick de hardware do tempo em software

`ulmk_tick_start()` solicita `ulmk_arch_tick_init(uint32_t tick_hz)` uma
vez no caminho primário, com `ULMK_CONFIG_TICK_HZ`. As secundárias também
chamam o hook local. Não arme o timer primário na primeira carga de contexto.

`ulmk_kern_timer_tick()` chama `ulmk_arch_tick_ack()`, avança o tempo por
`ulmk_kern_timer_pulse()` e verifica a preempção se há uma thread atual.
Só a CPU0 avança a roda de temporizadores, mesmo com comparadores por CPU.
`ulmk_arch_timer_wheel_cpu()` é um seletor legado, não define o dono da roda.
Ao agrupar interrupções, o porte pode reconhecer o tick antes e usar apenas
`pulse`; nesse caso, deve despachar uma vez ao final do lote.

## 10. Ordene operações compartilhadas e exponha recursos opcionais

```c
uint32_t ulmk_arch_atomic_cas(volatile uint32_t *ptr,
			      uint32_t expected, uint32_t desired);
uint32_t ulmk_arch_atomic_add(volatile uint32_t *ptr, uint32_t val);
void ulmk_arch_spin_lock(ulmk_spinlock_t *lock);
void ulmk_arch_spin_unlock(ulmk_spinlock_t *lock);
ulmk_arch_irq_key_t ulmk_arch_spin_lock_irqsave(ulmk_spinlock_t *lock);
void ulmk_arch_spin_unlock_irqrestore(ulmk_spinlock_t *lock,
				      ulmk_arch_irq_key_t key);
```

As duas operações atômicas retornam o valor anterior. CAS só escreve em
caso de igualdade. Verifique o alcance da implementação: mascarar IRQs
locais não basta para estado compartilhado em SMP. Use operações nativas
sem locks na sincronização entre CPUs. Em UP, as operações de spin não
fazem nada; o par com chave ainda salva e restaura IRQs.

`ulmk_arch_cycle_enable()` e `ulmk_arch_cycle_read()` oferecem amostras de
32 bits por CPU para o WCET das syscalls. `ULMK_ARCH_HAS_CACHE` controla
as operações de faixa `ulmk_arch_dcache_clean`, `invalidate` e
`clean_invalidate` com `(void *addr, size_t len)` para drivers. Sem suporte,
o [roteador](../kernel/syscall/syscall_router.c) retorna `ULMK_ENOTSUP`
a chamadores autorizados. O porte também expõe `ulmk_arch_cache_enable()`,
variantes `_all` de D-cache e `ulmk_arch_icache_invalidate_all()`; consulte
a implementação para saber quais operações têm efeito.

## 11. Ative as CPUs e entregue trabalho

`ULMK_NR_CPUS` vale um em UP e `ULMK_ARCH_NUM_CPU` em SMP (deve ser maior
que um). `ulmk_thread_attr_t.cpu` define a afinidade permanente. Cada CPU
controla sua fila de prontas. A CPU0 controla IPC e timeouts. Consulte
[responsabilidades em SMP](smp_spec.pt-BR.md).

```c
void ulmk_arch_smp_park(void);
void ulmk_arch_smp_mark_ready(void);
void ulmk_arch_start_secondary(uint32_t cpu_id, void (*entry)(void));
void ulmk_arch_secondary_init(void);
void ulmk_arch_secondary_mark_ready(void);
void ulmk_arch_send_ipi(uint32_t cpu_id);
void ulmk_arch_ipi_clear_self(void);
void ulmk_arch_ipi_note_enter(void);
void ulmk_arch_ipi_pulse_self(void);
```

Mantenha em espera as CPUs que chegam cedo. Após a inicialização compartilhada,
a primária sinaliza prontidão e inicia cada secundária em
`ulmk_kern_secondary_main()`. Prepare vetores, proteção, recepção de IPI e
tick locais. O escalonador publica `current` antes de `online` e de
`secondary_mark_ready()`. Preserve pedidos de reescalonamento pendentes
durante essa transição.

Cada par ordenado de CPUs tem uma [fila de requisições](../kernel/sched/xcall.c)
em RAM coerente. Publique com release, ordene a RAM antes da IPI de hardware,
limpe a fonte antes de drenar a fila e consuma com acquire. Um pulso não é
uma contagem. Se atingir o limite da rodada, `ipi_pulse_self()` deve provocar
uma interrupção real. `ipi_note_enter()` é um hook do porte, não uma consulta periódica.

## 12. Retorne pelo caminho correto

Os [callbacks do kernel](../kernel/kernel_main.c) separam tornar uma thread
pronta de trocar para ela. O despertar usa `ulmk_sched_enqueue()`; o bloqueio
altera o estado da thread. Solicite reescalonamento quando necessário.
Os caminhos normais de syscall e IRQ só trocam de contexto na saída por
`ulmk_kern_sched_dispatch(bool from_isr)`.

| Entrada | Comportamento de saída |
|---|---|
| Syscall | Capture o número e quatro palavras antes que C os altere. Chame `ulmk_kern_trap_syscall(uint8_t tin, uint32_t args[4])`, despache com `false` e use `ulmk_kern_syscall_ret_resolve(ret)` para o chamador retomado. Grave o retorno final de 32 bits. |
| IRQ de dispositivo | Chame `ulmk_kern_irq_dispatch(uint8_t srpn)`, conclua o trabalho do controlador e despache com `true` antes de restaurar registradores. |
| Tick completo | `ulmk_kern_timer_tick()` já inclui o despacho de saída. |
| IPI dedicada | Limpe a fonte primeiro. `ulmk_kern_ipi_from_isr()` atende requisições e despacha se há `current`. |
| Vetor de IPI compartilhado | `ulmk_kern_ipi_resched()` atende requisições e pede reescalonamento. A ISR comum ainda precisa do despacho final. |
| Falha de thread não resolvida | `ulmk_kern_trap_recoverable()` remove a thread responsável; durante attach, trate o dono do vínculo. Não retome a instrução que falhou. |
| Falha que não pode ser isolada | Preserve os diagnósticos de hardware no porte e chame `ulmk_kern_trap_panic()`; não há retorno. |

Restaure a proteção da thread retomada antes de voltar ao espaço de usuário.
Portes que precisam reaplicá-la chamam `ulmk_kern_trap_mpu_restore()`. Uma
falha resolvida sob demanda retorna diretamente com a nova janela intacta.

## 13. Particularidades do TriCore

### 13.1. Reset e primeiro contexto

[startup.S](../arch/tricore/startup.S) trata o watchdog primário sem `CALL`,
define A10, limpa PSW.IS, monta FCX/LCX e carrega A0/A1/A8/A9 antes de C.
Cada núcleo precisa de um pool próprio na DSPR, alinhado em 64 bytes, com
áreas de salvamento de contexto (CSAs) de 64 bytes.
[arch.c](../arch/tricore/arch.c) instala BTV, BIV e ISP. Respeite CPU EndInit
nas escritas protegidas, inclusive no reset sem depurador.

`ctx->pcxi` identifica um CSA inferior (UL=0). A palavra 0 liga o CSA superior
com UL=1 e PIE=1 para `RFE` restaurar as interrupções. As palavras inferiores
8/9 levam A4/A5 (entrada/argumento); a inferior 1 e a superior 3 apontam
para `ulmk_user_thread_entry` em `.user_runtime`. As superiores 1/2 guardam
PSW/A10. Use IS=0 e CDC=0, herde CDE e GW e defina IO como 0/1/2 para
usuário/driver/kernel e PRS como 1/1/0.

### 13.2. Troca e recuperação de recursos

[ctx_switch.S](../arch/tricore/ctx_switch.S) salva o contexto inferior depois
que `CALL` salvou o superior. O trecho central da troca é:

```asm
disable
svlcx
mfcr    %d0, 0xFE00
st.w    [%a4] 0, %d0
ld.w    %d0, [%a5] 0
dsync
mtcr    0xFE00, %d0
isync
```

Zere o CDC ativo antes de `rslcx` e `rfe` para evitar NEST. O epílogo da
ISR consome `g_preempt_old_ctx`/`g_preempt_new_ctx` por CPU com o contexto
inferior já salvo. Ambos os caminhos custam O(1), sem chamada C após salvar.
O ID da CPU e CLZ ficam inline para evitar CSAs superiores extras.

`ctx_free` percorre a cadeia inativa em O(profundidade) e a reconecta a FCX.
Mantenha apenas PCXS/PCXO (`0x000fffff`) em cada elo, inclusive na cabeça.
Um bit UL residual pode provocar classe 3 TIN 6 no próximo `RSLCX`. Veja o
[caso inicial de CSA](../tests/sdk_suite/arch_whitebox/ctx_early_tricore/).

### 13.3. Interrupções e proteção

[vectors.S](../arch/tricore/vectors.S) usa slots de IRQ idênticos de 32 bytes:
a CPU forma `BIV | (PIPN << 5)`, portanto diferentes entradas podem coincidir.
Leia `ICR.CCPN` para obter o SRPN. Entre em supervisor PRS 0 antes de acessar
CSAs. A placa fornece os endereços das fontes e SRE. O vínculo por endereço
preserva o TOS existente.

Em MPR/MPW de classe 1 (TIN 2/3) fora de attach, o caminho sob demanda verifica
o PSW salvo, exige DSTR não nulo, lê DEADD e limpa DSTR antes de consultar o
kernel. Falhas de usuário não resolvidas das classes 0/1 podem ser isoladas.
A classe 3, inclusive FCD (TIN 1) e FCU (TIN 4), não tem caminho que apenas
avisa e continua. Veja as [limitações do QEMU](../arch/tricore/quirks/qemu/README.pt-BR.md).

### 13.4. ABI de syscall de classe 6

O vetor salva D15 (TIN) e D4–D7 em 20 bytes antes de chamar C e passa o
ponteiro do frame em D4. A entrada eleva CCPN a 255 e retorna o resultado
em D2. `RFE` restaura apenas o contexto superior. As [macros da ABI](../arch/tricore/include/ulmk_syscall_abi.h)
marcam os argumentos com `"+d"` e declaram os demais registradores temporários
do contexto inferior (D0–D7, A2–A7). Caso contrário, chamadas consecutivas
otimizadas como `ulmk_ep_reply_recv()` podem reutilizar um D6 já alterado.

### 13.5. SMP no TC275 ou uma segunda imagem UP

Em SMP na `tc275_lite`, [smp.c](../arch/tricore/smp.c) usa GPSR SETR e
SRB TRIG. TOS 0/1/2 seleciona CPU0/1/2; 3 seleciona DMA. Compartilhar os
comparadores do STM0 causou uma corrida em hardware. Cada CPU usa CMP0 no
seu próprio STM em `0xF0000000`, `0xF0000100` ou `0xF0000200` e seu próprio
`SRC_STMx_SR0`. Só a CPU0 avança timeouts. O QEMU TriCore é UP.

Deixe `ULMK_TRICORE_BOOT_CPU` indefinido nas imagens primária e SMP. Uma
imagem UP independente define 1 ou 2 **em C e assembly**, usa
`ULMK_ARCH_NUM_CPU=1`, desabilita SMP e reserva `ULMK_BOARD_REMOTE_TICK_BASE`
e `ULMK_BOARD_REMOTE_TICK_SRC`. Verifique o ID físico antes de tocar na RAM.
Mantenha todo o pool de CSAs em um segmento global de DSPR. Pule o hook do
watchdog primário; inicialize apenas watchdog/EndInit locais, não PLL,
Safety WDT, heap do anfitrião nem periféricos compartilhados. Escalonamento,
roda e troca na ISR usam a CPU0 lógica; roteie as linhas para a CPU física
antes do vínculo.

Os perfis `DUAL-UP` e `DUAL-BENCH` em `ulmk_assymetric/tests/tc275/`
usam o port da CPU2 em `ulmk_boards/tc275_lite/amp/remote/`. A CPU1 fica
parada. STM0 gera o tick da CPU0, STM1 o da CPU2 e GPSR21/GPSR01 sinalizam
mensagens. STM2 só mede o tempo decorrido. O teste inicial verifica objetos
e configurações inválidas; o hardware deve confirmar tick, preempção e IPC.

## 14. Particularidades do RV32

[RV32 em detalhe](arch/riscv_implementation.pt-BR.md) cobre o kernel em M-mode,
usuários e drivers em U-mode, `ecall` (`a7`, `a0`–`a3`, resultado em `a0`),
PMP ou Sv32, CLINT/PLIC e CLIC. [trap.S](../arch/riscv/trap.S) reserva 148
bytes na pilha da thread. O [frame de troca de 64 bytes](../arch/riscv/ctx_switch.S)
preserva uma continuação C suspensa; o epílogo do trap restaura os registradores
inteiros, exceto o resultado da syscall, e retorna com `mret`.

## 15. Particularidades do Cortex-M

O porte ARM é UP. A [inicialização](../arch/arm/startup.S) recarrega MSP,
aponta VTOR para a [tabela de vetores](../arch/arm/vectors.S) e habilita
CP10/11 quando aplicável. Com `ULMK_ARCH_HAVE_FPU`, desabilite o empilhamento
automático e sob demanda; a [troca](../arch/arm/ctx_switch.S) salva S0–S31
e FPSCR explicitamente.

Cada thread possui uma pilha privada de kernel (MSP) acima da pilha de usuário
(PSP). A troca síncrona salva R4–R11, LR, PSP, CONTROL e PRIMASK. Não usa
PendSV. A primeira execução passa `g_arm_first_launch` por
`SVC #ULMK_ARCH_SVC_LAUNCH` ao [modo Handler](../arch/arm/trap.S). O frame
básico de oito palavras retorna via `0xFFFFFFFD`. Drivers e usuários executam
em modo Thread sem privilégio. O [despacho de SVC](../arch/arm/arch.c) decodifica
o imediato no PC empilhado menos dois, lê R0–R3 e retorna R0.
SysTick e as IRQs do [NVIC](../arch/arm/irq.c) compartilham a prioridade de SVC.

`ULMK_ARCH_ARMV8M` seleciona [PMSAv7](../arch/arm/mpu_v7m.c) (M4F/M7,
RBAR/RASR, sub-regiões exatas) ou [PMSAv8](../arch/arm/mpu_v8m.c) (M33,
RBAR/RLAR e MAIR). Código e RAM de usuário são estáticos, as pilhas ficam
fixas e as demais janelas entram sob demanda. A [AN500](../boards/qemu_mps2_an500/)
modela o M7; `ULMK_BOARD_ENABLE_CPU_CACHE` controla o [suporte a cache](../arch/arm/cache.c).
A AN505 em modo Secure também precisa da [configuração inicial do PPC](../boards/qemu_mps2_an505/board_init.c)
mesmo sem threads de serviço: o barramento pode ignorar silenciosamente
acessos sem privilégio apesar de um mapeamento válido na MPU.
