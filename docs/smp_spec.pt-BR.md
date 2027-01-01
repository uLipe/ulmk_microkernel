# SMP: responsabilidade pelo estado e requisições entre CPUs

[![Read this documentation in English](assets/icons/en.svg)](smp_spec.md)

<!-- doc:reference -->

Mova o servidor de amostragem do [guia do desenvolvedor](pt-BR/developer-guide/index.md)
para a CPU1 e deixe o cliente na CPU0. O cliente continua chamando um
endpoint; o servidor continua respondendo a um TID. O que muda é quem
pode alterar cada fila. A CPU0 consegue concluir uma entrega sem ter o
direito de escolher a próxima thread da CPU1. Esta especificação acompanha
essa divisão de responsabilidades e registra o custo medido na TC275 Lite.

O projeto evolui em etapas, com inspiração nas
[filas de IPI do DragonFly](https://leaf.dragonflybsd.org/mailarchive/kernel/2005-02/msg00009.html).
Uma interrupção entre processadores (IPI) avisa a CPU de que há trabalho
na fila. Essa fila (IPIQ) é interna, não um endpoint da aplicação. Código
de usuário não pode enviar um ponteiro de função para a IPIQ por syscall.
A afinidade da thread é imutável.

## Quem altera o estado na implementação atual

| Estado | Quem escreve | Operação remota |
|---|---|---|
| Filas de prontas, `current`, decisão de preempção | CPU de afinidade após o preparo da `idle` com a CPU ainda offline | Publicar pedido para acordar a thread ou solicitar controle síncrono |
| Ciclo de vida e escalonamento do TCB | CPU de afinidade; registro protegido em separado | Validar TID e geração antes de aplicar o comando |
| Espera no TCB, buffers IPC, prioridade herdada | CPU0 durante a transação IPC | Usar o TCB do chamador sem substituir `current` |
| Endpoints e esperas por notificação | CPU0 | Encaminhar a syscall, o sinal da IRQ ou a remoção da espera |
| Sono, cancelamento, IPC com prazo | CPU0, uma única roda na BSS do kernel | Encaminhar à mesma CPU que controla as filas de espera |
| Janelas ativas da MPU | CPU que executa a thread | Invalidar e confirmar antes da reutilização |
| Registros de áreas, reservas, TLSF e vínculos de IRQ | Compartilhados | Manter seções críticas curtas; não aguardar IPIs com lock retido |

Centralizar o IPC permite ordenar, em um só lugar, as duas alternativas
de `recv_or_notif`, a destruição, a expiração e a entrega. **Não há
particionamento por endpoint.** Mesmo duas threads na CPU1 passam pela
CPU0 para fazer IPC. Só a CPU0 avança a roda de temporizadores; nas demais
CPUs, o tick local ainda pode provocar reescalonamento. Permanecem os
locks de registro, IRQ, áreas e alocador, nessa ordem de aquisição aninhada.

Ao encaminhar uma chamada, [`ulmk_ipc_forward`](../kernel/syscall/syscall_router.c)
agrupa um ponteiro para o bloco de controle da thread chamadora (TCB), o
número da syscall e quatro argumentos. `ipc_execute` salva o `ipc_caller`
anterior e o restaura depois do roteamento. A implementação da espera deve
usar `ulmk_ipc_caller()` nessa transação: `ulmk_sched_current()` indicaria
a thread interrompida na CPU0. A distinção também vale quando o atendimento
de uma requisição leva ao atendimento de outra.

### Consulta à fila de prontas

Em [bitmap_rt.c](../kernel/sched/bitmap_rt.c), cada CPU mantém oito máscaras
de prioridade de 32 bits e um resumo de 32 bits. Um bit do resumo vale 1
se e somente se a máscara correspondente for diferente de zero. O bit da
prioridade continua ativo até sair a última thread da respectiva FIFO.
A prioridade zero ocupa o bit mais significativo da primeira máscara.
Para qualquer fila não vazia, `peek_next` e `pick_next` contam os zeros à
esquerda (CLZ) duas vezes, em vez de consultar até oito palavras para chegar
à `idle`. Não se aplica CLZ a zero. O caminho de consulta fixo custa quatro
bytes por CPU e a manutenção do resumo a cada atualização. Ambas as versões
eram O(1) para 256 prioridades. A suíte unitária percorre todas as prioridades
e verifica os dois caminhos de remoção e a reutilização dos grupos.

### Vida útil das requisições e garantia de progresso

Cada par ordenado de CPUs tem uma [fila circular de quatro ponteiros](../kernel/include/ulmk_ipiq.h)
em memória compartilhada coerente do kernel, com um produtor e um consumidor
(SPSC). As operações atômicas alinhadas de 32 bits precisam ser livres de
locks. A diferença sem sinal `head - tail` distingue fila cheia de vazia
mesmo quando os contadores dão a volta, sem desperdiçar uma posição.

O produtor escreve a posição antes de publicar `head` com *release*; o
consumidor lê `head` com *acquire* antes de ler a posição. A sincronização
inversa em `tail` libera a posição, não a requisição. Cada inserção bem-sucedida
gera uma IPI de hardware. A cada passagem, a CPU visita todas as outras
origens, retira até quatro requisições por origem e dispara uma nova IPI
local se restar trabalho. A ordem FIFO vale para a retirada em uma rota,
não para a conclusão entre origens.

O pedido assíncrono para acordar a thread reside no TCB. O `kill` primeiro
desfaz a espera na CPU0 e depois processa um eventual pedido pendente antes
de liberar essa memória. Uma thread suspensa durante a espera mantém o
registro; se a espera terminar, ela fica suspensa até a retomada. A criação
remota aguarda o enfileiramento. Suspensão, retomada, mudança de prioridade
e `kill` usam requisições síncronas com uma geração de 32 bits conferida no
registro de threads vivas. Isso protege requisições em trânsito, não
identificadores antigos do usuário nem a volta do contador de geração.
As duas consultas ao registro são lineares no número de threads vivas.

Em [xcall.c](../kernel/sched/xcall.c), as requisições síncronas e suas
respostas residem na pilha do remetente. A sincronização *release/acquire*
publica o resultado depois do último acesso. Enquanto espera por uma posição
livre ou pela confirmação (ACK), o remetente atende requisições recebidas
com as IRQs locais ainda desabilitadas. Não se reserva posição para as
respostas: são escritas diretas. A publicação e a espera pela conclusão
têm, cada uma, um limite de `2^20` consultas. Esgotar qualquer um dos
limites provoca pânico no kernel, pois abandonar um ponteiro ainda em uso
seria incorreto. Não se trata de um limite de tempo decorrido: os callbacks
podem atender outras requisições. Ainda não se estabeleceram a profundidade
de reentrada nem o progresso no pior caso sob saturação contínua. A `idle`
nunca faz sondagens; as trocas ocorrem na saída de syscall ou ISR.

### Percursos representativos

**Chamada local, servidor à espera na CPU0.** O cliente entra em trap na
CPU0. O [endpoint](../kernel/ipc/ep.c) o associa ao receptor, empresta
a prioridade e torna o servidor apto a executar. A saída da trap pode
selecionar o servidor. A trap de resposta restaura a prioridade e deixa o
cliente pronto. Não é preciso enviar IPI. Veja a
[entrega de mensagens](pt-BR/developer-guide/ipc.md).

**Chamada remota, servidor à espera na CPU1.** A CPU0 bloqueia o cliente
e publica um pedido para acordar o servidor. A CPU1 atende a IPI, enfileira
o servidor e pode escolhê-lo na saída. A trap de resposta encaminha uma
requisição à CPU0, que preenche o buffer do cliente e o enfileira. A CPU0
publica o ACK para que a CPU1 conclua sua trap; a CPU0 decide quem executar
na própria saída. Compare [`wake_local`](../kernel/sched/sched.c) com
[`ulmk_kern_ipi_from_isr`](../kernel/kernel_main.c).

**Revogação ou remoção do último mapeamento.** Sob o lock de áreas, a CPU
remove as referências derivadas e registra as CPUs afetadas. Depois de
soltar o lock, [`mem_settle`](../kernel/mem/mem.c) invalida as janelas
remotas e aguarda os ACKs antes de zerar o último bloco e liberar os bits
da reserva. Veja [delegação e isolamento](pt-BR/developer-guide/memory.md).

O ACK de uma syscall bloqueante encaminhada indica que a espera foi
registrada, não que a operação já retornou ao usuário. Uma concessão pode
sobreviver à thread de origem. A liberação final também verifica invalidações
pendentes de outras CPUs para que uma referência já removida não passe
despercebida na reutilização.

Em 32 bits, cada fila circular custa 24 bytes: `24 × N × (N−1)` bytes
(144 na TC275, 288 em SMP4, zero em UP), sem incluir os campos do TCB
e por CPU. Inserir e retirar são operações O(1); uma passagem percorre
N−1 origens e executa os callbacks. Nem a ida e volta do IPC nem uma
revogação têm garantia de custo O(1).

## Referência e meta

UP indica uma compilação para um processador; SMP, para vários. Nas tabelas
da malha, local e remoto indicam a posição do servidor em relação ao
cliente. A coluna p99 indica o percentil 99 observado do tempo de ida e
volta. As chamadas de fundo são contagens durante um lote de primeiro
plano, não chamadas por segundo. As tabelas mantêm o ponto decimal das
capturas originais.

Referência: TC275 Lite, três CPUs, clock de CPU de 200 MHz e STM0 de
100 MHz. Antes da mudança no escalonamento, `silicon_smp_ipc` verificou as
seis rotas direcionadas (16 rodadas, incluindo o anel) e mediu 128 idas e
voltas por par após oito aquecimentos. A CPU0 fez as chamadas de primeiro
plano; a CPU2 gerou a carga de fundo.

| Servidor | Carga | Chamadas de fundo | Mediana µs | p99 µs | Máximo µs |
|---|---|---:|---:|---:|---:|
| CPU0 | sem disputa | 0 | 104.13 | 120.93 | 123.64 |
| CPU1 | sem disputa | 0 | 109.95 | 112.40 | 112.67 |
| CPU0 | com disputa | 1294 | 522.28 | 1709.51 | 2207.59 |
| CPU1 | com disputa | 128 | 97.78 | 114.59 | 114.72 |

Meta: melhorar a mediana local sem aumentar o p99 remoto sem disputa em
mais de 10%. Registre as metas não atingidas, inclusive quanto à vazão de
fundo. O máximo observado não garante o tempo de execução no pior caso.

Antes da migração, `bitmap_rt` adquiria o mesmo spinlock em todas as CPUs,
até para consultar a fila sem disputa na saída de uma syscall. O lock de
IPC cobria as duas filas de uma espera combinada. Todas as chamadas
síncronas entre CPUs disputavam uma única posição por destino. A medição
em espaço de usuário inclui entrada, escalonamento e saída; o perfil do
roteador por CCNT usa outro ELF. Não subtraia os tempos dessas compilações
para estimar a disputa.

## Resultados na TC275

Com o mesmo programa de medição da malha, passaram as seis rotas e o anel.
A primeira versão candidata teve p99 remoto sem disputa de 129,52 µs.
Com as pequenas primitivas da fila e de publicação expandidas em linha
no kernel, que no restante usa `-fno-inline`, os resultados foram:

| Servidor | Carga | Chamadas de fundo | Mediana µs | p99 µs | Máximo µs |
|---|---|---:|---:|---:|---:|
| CPU0 | sem disputa | 0 | 78.05 | 89.33 | 89.39 |
| CPU1 | sem disputa | 0 | 104.40 | 115.83 | 115.95 |
| CPU0 | com disputa | 256 | 167.68 | 179.60 | 179.70 |
| CPU1 | com disputa | 128 | 122.24 | 148.75 | 148.75 |

Sem disputa, a mediana local caiu 25,0% e o p99 remoto subiu 3,1%, dentro
do limite de 10%. Com disputa, o p99 remoto subiu 29,8%, com 128 chamadas
de fundo nas duas execuções. No caso local com disputa, menos chamadas de
fundo terminaram (1294 → 256); o ganho em primeiro plano não demonstra
aumento de vazão. A CPU0 é um ponto de atendimento compartilhado. Essas
execuções não isolam os custos de trap, escalonamento, espera por lock e IPI.

### Medição separada das syscalls

TC275 Lite, GCC 13.4.1, CPU a 200 MHz, STM0 a 100 MHz. As três capturas são
`tc275-before-heap`, `tc275-heap-ready` e `tc275-ipiq-inline`. A mediana de
`MMAP/anon256` em UP passou de 19,04 para 18,47 e depois 16,68 µs. A segunda
captura é a referência anterior à reformulação do SMP. Entre a segunda e a
terceira, a limpeza da memória passou para o boot e a liberação final. As
diferenças de mapeamento e remoção incluem essa mudança. Os perfis de
usuário incluem espera e escalonamento; a carga não é a da malha acima.

| Cenário STM0 (128 amostras) | Mediana µs, antes → depois | p99 µs | Máximo µs |
|---|---:|---:|---:|
| UP local EP_CALL | 67.56 → 59.01 | 77.75 → 67.17 | 77.75 → 67.17 |
| UP MUNMAP 256 | 28.95 → 30.02 | 39.25 → 38.31 | 39.34 → 38.31 |
| SMP THREAD_SELF | 12.46 → 9.53 | 12.67 → 9.64 | 12.67 → 9.64 |
| SMP local EP_CALL | 112.35 → 82.75 | 130.45 → 96.00 | 132.59 → 96.17 |
| SMP remoto EP_CALL | 127.245 → 105.62 | 145.98 → 117.33 | 146.55 → 117.47 |
| SMP MMAP 256 | 29.22 → 24.855 | 29.71 → 37.11 | 32.17 → 37.21 |
| SMP MUNMAP 256 | 45.88 → 44.40 | 64.06 → 55.76 | 64.21 → 57.00 |
| SMP MEM_REVOKE 256 | 27.015 → 23.28 | 27.55 → 34.92 | 27.62 → 35.51 |

Nem todas as latências de cauda melhoraram. Na compilação SMP com o
roteador instrumentado, a mediana de `THREAD_SELF` subiu de 556 para 585
ciclos, apesar da ida e volta mais rápida em espaço de usuário. `EP_CALL`
local/remoto caiu de 3224/3743 para 1983/2197 ciclos. Em SMP, `MUNMAP` de
64/256/1024 bytes levou 43,52/44,40/48,11 µs em espaço de usuário; o custo
da limpeza continua proporcional à quantidade de bytes liberados.

| Seção do ELF do perfil de usuário | Bytes UP, antes → depois | Bytes SMP, antes → depois |
|---|---:|---:|
| Código do kernel | 25920 → 25216 | 27968 → 28480 |
| Dados + BSS do kernel | 9064 → 11656 | 22048 → 24856 |

Esses números são tamanhos de seções, não o pico de RAM nem a imagem
inteira na flash. A roda única agora ocupa a BSS do kernel em vez da BSS
de usuário. O pool reservado pelo linker em SMP cresceu 4992 bytes e é
distinto do banco `USER_HEAP` de 64 KiB.

### Segunda etapa: disputa e custo do escalonador

A mesma carga de `silicon_smp_ipc` na TC275, depois do mapa de bits em dois
níveis, da expansão em linha da consulta por CPU e das operações de ID de
CPU e CLZ no TriCore, e do acesso direto ao contexto da CPU responsável
pelo IPC:

| Servidor | Carga | Chamadas de fundo | Mediana µs | p99 µs | Máximo µs |
|---|---|---:|---:|---:|---:|
| CPU0 | sem disputa | 0 | 67.17 | 77.14 | 77.16 |
| CPU1 | sem disputa | 0 | 87.38 | 97.14 | 97.18 |
| CPU0 | com disputa | 135 | 101.58 | 145.16 | 145.20 |
| CPU1 | com disputa | 128 | 97.80 | 118.19 | 118.19 |

Com 128 chamadas concorrentes em cada execução remota, o p99 caiu 20,5%
em relação aos 148,75 µs. Ainda está 3,1% acima dos 114,59 µs da versão
original com locks. No caso local com disputa, terminaram 135 chamadas de
fundo em vez de 256 durante um lote de primeiro plano mais curto. As
contagens não são taxas; não demonstram ganho de vazão local nem divisão
mais justa da CPU. A CPU0 ainda serializa o IPC e os temporizadores.

Um experimento com oito consultas ao ACK a cada varredura da fila de
entrada elevou o p99 remoto com disputa a 172,96 µs (143 chamadas de
fundo) e foi descartado. Mantendo a política original de atendimento e
otimizando o acesso aos dados por CPU e ao contexto do IPC, o resultado foi
123,63 µs (142 chamadas) antes da alteração no mapa de bits e no CLZ. Não
se pode atribuir o resultado conjunto só ao mapa. A desmontagem do ELF SMP
de usuário mostra duas instruções `clz` em `bitmap_rt_peek_next` e nenhuma
chamada fora de linha a `ulmk_percpu` ou `ulmk_arch_cpu_id`.

Capturas separadas de syscalls, `tc275-ipiq-inline` → `tc275-rq-two-level`:

| Cenário STM0 | Mediana µs | p99 µs | Máximo µs |
|---|---:|---:|---:|
| UP local EP_CALL | 59.01 → 49.17 | 67.17 → 55.46 | 67.17 → 55.51 |
| SMP THREAD_SELF | 9.53 → 7.01 | 9.64 → 7.11 | 9.64 → 7.11 |
| SMP local EP_CALL | 82.75 → 71.82 | 96.00 → 82.45 | 96.17 → 82.60 |
| SMP remoto EP_CALL | 105.62 → 91.895 | 117.33 → 92.28 | 117.47 → 92.33 |
| SMP MMAP 256 | 24.855 → 22.01 | 37.11 → 31.44 | 37.21 → 31.68 |
| SMP MEM_REVOKE 256 | 23.28 → 20.75 | 34.92 → 29.58 | 35.51 → 30.27 |

Nos ELFs do perfil de usuário, o código e os dados+BSS do kernel cresceram,
respectivamente, 64 e 8 bytes em UP e 448 e 16 bytes em SMP, incluindo o
alinhamento. As medianas de suspensão, retomada e alteração de prioridade
no roteador SMP instrumentado subiram 17,0%, 16,2% e 12,4%; no perfil
separado de usuário, caíram 11,3%, 12,6% e 13,2%. Mantenha as compilações
separadas ao avaliar o custo das consultas ao registro.

## Reprodução

Compile `silicon_smp_ipc` sozinho com `--enable-smp` e o BSP da TC275 Lite.
Capture `ipc_mesh`, as quatro linhas `ipc_ticks` e `SILICON_SMP_IPC: PASS`.
Para a [medição separada das syscalls](../tools/hil/syscall_bench.py),
aponte `ULMK_HIL_SERIAL` para a UART do kit e use um diretório novo por execução:

```sh
python3 tools/hil/syscall_bench.py ../build/candidate --capture \
    --baseline ../build/tc275-ipiq-inline/benchmark.json
```

Use `tc275-heap-ready/benchmark.json` como referência para a comparação
com a versão anterior à IPIQ.

[tests/ipiq_unit](../tests/ipiq_unit/) cobre filas cheias, volta dos
contadores e agrupamento de sinais. Não demonstra saturação em hardware.
[smp_ipc_mesh](../tests/sdk_suite/smp_ipc_mesh/root_thread.c) exercita as
rotas em RISC-V SMP2 e SMP4;
[smp_mem_shootdown](../tests/sdk_suite/smp_mem_shootdown/root_thread.c)
cobre revogação e controle remoto na CPU1. `silicon_smp_smoke` exercita
revogação, suspensão e encerramento de threads em espera nas duas CPUs
secundárias. Use o QEMU para cobertura funcional, nunca como referência
de tempo.
