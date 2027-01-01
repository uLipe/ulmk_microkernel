# A vida de uma thread

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/developer-guide/threads.md)

Suponha que a thread raiz crie, na mesma CPU, um servidor de amostragem
com prioridade 100 e um cliente com prioridade 10. As duas criações dão
certo. A raiz chama `ulmk_thread_yield()` em um laço, mas nenhuma das
duas threads começa a executar. Por quê?

Criar uma thread a torna apta a executar. Ceder a vez permite que outras
threads **da mesma prioridade** passem à frente. A raiz continua com
prioridade 0, a mais alta, e pode vencer todas as escolhas. Faça a raiz
bloquear à espera de um evento real ou encerrar a inicialização com
`ulmk_thread_exit()`. A diferença entre estar **pronta** e **em execução**
explica tanto a aparente paralisação quanto a troca de contexto.

![A thread passa da criação à fila de prontas, executa, bloqueia, acorda e termina com a liberação de recursos adiada.](../../assets/diagrams/threads.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/threads.pt-BR.drawio)

## Antes da primeira instrução

Após a etapa inicial do boot, `ulmk_kern_main`
instala `ulmk_bitmap_rt_class`, prepara uma thread ociosa (`idle`) por CPU
com prioridade 255 e cria a raiz na CPU0. A raiz é a primeira thread de
usuário, com privilégio de driver e todas as capabilities. O kernel ativa
o primeiro contexto com `ulmk_sched_start`; a raiz define a política do
sistema em `ulmk_root_thread(info)`.

A raiz inicializa o endpoint do driver e cria o servidor com
`ulmk_thread_create`. Acompanhe
`ULMK_SYS_THREAD_SPAWN` desde o roteador
até `ulmk_kern_thread_spawn`:

1. O roteador exige privilégio de driver e `ULMK_CAP_SPAWN`. Em caso de
   recusa, devolve `ULMK_EPERM` codificado na palavra do TID. Verifique
   esse valor e `ULMK_TID_INVALID` antes de usar o identificador.
2. A função de criação copia os atributos uma única vez. Valida o ponto
   de entrada, o tamanho da pilha, o privilégio, os recursos e, em SMP,
   o índice da CPU. Seleção inválida ou falha de alocação resulta em
   `ULMK_TID_INVALID`.
3. O kernel aloca o TCB separado da pilha alinhada para que a janela de
   proteção da pilha não exponha metadados do kernel. `ulmk_thread_init`
   prepara o contexto e registra o TCB. Alguns portes concluem a criação
   do contexto na CPU de afinidade com `ulmk_thread_ensure_ctx`.
4. A criação deriva [direitos e áreas](memory.md) antes de enfileirar a
   thread. Se a CPU de destino for outra, a criação aguarda a confirmação
   de que ela enfileirou a thread. A nova thread pode executar lá antes
   de a raiz usar o TID devolvido: publique os dados de entrada antes.

## Quem executa quando a raiz bloqueia?

Sem outro trabalho, o cliente de prioridade 10 executa primeiro. Ele chama
o servidor e bloqueia. Agora o servidor de prioridade 100 pode executar,
receber o pedido e esperar pelo dispositivo. Se ninguém mais estiver pronto,
entra a `idle`. Ela aguarda interrupções; nunca escolhe a próxima thread.

Leia `bitmap_rt.c` como um conjunto de
filas FIFO. A prioridade 100 fica no grupo 3, posição 4, pois
`100 = 3 × 32 + 4`. Um bit do resumo indica que o grupo 3 não está vazio.
Outro mapa de bits identifica as prioridades ativas no grupo.
`bitmap_rt_peek_next` consulta a primeira thread da fila mais prioritária;
`bitmap_rt_pick_next` a retira. Remover uma de duas threads com prioridade
100 não pode apagar o bit da prioridade. O bit do grupo só some quando a
última fila do grupo esvazia. Um tick por si só não garante rodízio.

## Acordar não é trocar de contexto

Quando a amostra chega, `ulmk_sched_enqueue` em
`sched.c` disponibiliza o trabalho à CPU
de afinidade. Na CPU local, pode marcar `needs_resched`; para outra CPU,
publica um pedido para acordar a thread e envia uma interrupção entre
processadores (IPI). Nenhuma das operações passa o controle direto ao driver.

Na saída da syscall ou da rotina de interrupção (ISR),
`ulmk_kern_sched_dispatch` chama `ulmk_sched_trap_dispatch`. Uma thread
bloqueada ou morta não pode continuar. Uma thread em execução pode
prosseguir se não houver pedido de reescalonamento nem candidata mais
prioritária. Na troca, o escalonador prepara o próximo contexto, muda a
proteção de memória ativa e atualiza `current`. Se a mesma thread vencer,
não há troca de contexto. Caso contrário, o escalonador passa os dois
contextos e o motivo a `ulmk_arch_sched_switch`. Só o porte sabe se deve
concluir a preempção no epílogo da interrupção.
O contexto salvo permite retomar o servidor dentro da
[syscall original](syscall.md).

## Suspender e encerrar têm consequências diferentes

Suspenda o servidor enquanto ele espera pelo dispositivo.
`thread_suspend_local` marca `suspend_on_wake` sem desfazer a espera. Se
o pedido de retomada vier primeiro, só limpa a marca: a amostra ainda não
chegou. Se a amostra chegar primeiro, a tentativa de enfileirar deixa o
servidor em `SUSPENDED` até a retomada. O resultado real fica preservado
nas duas ordens.

Já o `kill` precisa desfazer os registros de espera e cancelar o temporizador
antes de liberar o TCB. Em SMP, também precisa resolver um eventual pedido
remoto para acordar a thread. Quem chama `ulmk_thread_exit()` ainda usa
o próprio contexto. Por isso, `ulmk_kern_exit` marca a thread como `DEAD`
e adia a limpeza. Veja em `sched_reap_dead` e `ulmk_thread_free` por que
encerrar e liberar são eventos distintos.

Compare os casos de ciclo de vida
e ordem de escalonamento
do SDK. Para entender por que o servidor de prioridade 100 pode executar
com prioridade 10, acompanhe a mensagem.

## Referência

- Kernel: [kernel_main.c](../../../kernel/kernel_main.c) · [syscall_router.c](../../../kernel/syscall/syscall_router.c) · [thread.c](../../../kernel/thread/thread.c) · [bitmap_rt.c](../../../kernel/sched/bitmap_rt.c) · [sched.c](../../../kernel/sched/sched.c)
- API: [microkernel.h](../../../include/ulmk/microkernel.h)
- SDK: [thread_lifecycle](../../../tests/sdk_suite/thread_lifecycle/root_thread.c) · [sched_order](../../../tests/sdk_suite/sched_order/root_thread.c)

[Guia](index.md) · A seguir: [Uma mensagem e uma prioridade emprestada](ipc.md)
