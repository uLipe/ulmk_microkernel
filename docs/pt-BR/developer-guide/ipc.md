# Uma mensagem e uma prioridade emprestada

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/developer-guide/ipc.md)

O cliente quer uma leitura. Suponha que o protocolo use `label = 0x42`
para o pedido e coloque o canal `3` em `words[0]`. Uma resposta de sucesso
traz `label = 0xA11` e a amostra em `words[0]`. O kernel desconhece esses
rótulos. Ele põe as duas threads em contato e transporta uma
`ulmk_msg_t`: um rótulo de 32 bits
e seis palavras de 32 bits. Cabe ao servidor validar a operação e o canal.

`ulmk_ep_call(ep, &msg)` usa o **mesmo buffer** para o pedido e a resposta.
O cliente confere primeiro o retorno da syscall, depois o rótulo da resposta.
O sucesso do transporte não garante que a conversão deu certo.

![Cliente e servidor se encontram no endpoint, o servidor herda a prioridade do cliente, responde e recupera a prioridade anterior.](../../assets/diagrams/ipc.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/ipc.pt-BR.drawio)

## A fila guarda threads

Um endpoint é um ponto de encontro (rendezvous), não uma caixa postal com
cópias independentes de mensagens. Chamadas com e sem prazo usam `call_endpoint` em
`ep.c`. A função registra no TCB do cliente o
motivo `UL_BLOCKED_IPC_CALL`, o endpoint e o endereço do buffer. Acompanhe
as duas ordens de chegada:

* **Cliente primeiro.** O kernel coloca o `ipc_node` do cliente no fim de
  `send_queue`. Quando o servidor chama `ulmk_ep_recv`, `ep_recv_impl`
  retira o cliente que espera há mais tempo e copia `caller_request(caller)`
  para o buffer do servidor. Até lá, outra thread não pode reaproveitar a
  memória do pedido.
* **Servidor primeiro.** `ep_recv_impl` salva os endereços de saída do
  servidor, insere a thread em `recv_queue` e bloqueia. A chamada que chega
  retira o primeiro receptor. `prepare_server_delivery` registra o TID do
  remetente, copia a mensagem e desfaz a espera antes de tornar o servidor
  apto a executar.

Nos dois casos, o servidor tem uma cópia própria e o TID do cliente. O
cliente **continua bloqueado**, agora à espera da resposta, embora já
tenha saído de `send_queue`. Um ponteiro em uma palavra da mensagem só
transfere o valor numérico. Para dar acesso a um buffer maior, use uma
[concessão de memória](memory.md).

## Por que a herança começa no encontro

Suponha que o servidor de prioridade 100 já esteja à espera. O cliente de
prioridade 10 faz a chamada quando uma tarefa independente de prioridade
50 fica pronta na mesma CPU. Sem herança de prioridade (PI), essa tarefa
poderia passar à frente do servidor e atrasar indiretamente o cliente
mais prioritário.

`apply_prio_inherit` guarda 100 em `saved_prio` e muda a prioridade do
servidor para 10 antes de enfileirá-lo. Agora o servidor passa à frente da
outra tarefa. Se bloquear para aguardar a conversão, nenhuma prioridade
lhe dá tempo de CPU; a outra tarefa pode executar até a chegada da
[interrupção](irq.md).

Os dois caminhos de entrega aplicam PI. **Entrar na fila não basta.** Se
o cliente chegar primeiro, uma tarefa ocupada com prioridade 50 ainda
pode atrasar um servidor de prioridade 100 que não chegou à recepção.
A ordem FIFO é a de chegada, não a de prioridade. A implementação salva
uma prioridade por servidor; não presuma uma pilha de empréstimos nem um
limite de latência para cadeias de serviços.

## Devolva o resultado

`ulmk_ep_reply(sender, &reply)` identifica o cliente, não o endpoint.
`ep_reply_impl` verifica se o cliente continua bloqueado em uma chamada,
restaura a prioridade do servidor, escreve a resposta pelo ponteiro salvo
do cliente, cancela o temporizador e enfileira o cliente. Na saída da
trap, o cliente já pode tomar a CPU do servidor. O
exemplo de PI do SDK
confere a prioridade 10 durante o atendimento e 100 depois da resposta.

Quando o servidor atende um pedido por vez, `ulmk_ep_reply_recv` combina a
resposta e a próxima recepção em uma trap. Se também precisar reagir a
eventos espontâneos, `ulmk_ep_recv_or_notif` consulta os bits pendentes da
máscara antes dos clientes na fila. Sem nenhum dos dois, registra ambas
as esperas. Uma mensagem remove o registro na notificação;
`notif_signal_impl` remove o nó do
endpoint se o sinal chegar primeiro. Só um caminho fornece o resultado.

## Quando a resposta não chega

* Uma chamada com prazo
  pode expirar mesmo depois da entrega. `ep_call_timeout_cb` libera o
  cliente, mas não desfaz o trabalho do dispositivo. Uma resposta tardia
  não conclui a chamada de quem já não espera. Use um número de sequência
  no protocolo antes de repetir uma operação com efeitos colaterais.
* `ep_destroy_impl` acorda com `ULMK_EINVAL` as threads **ainda na fila**.
  Um pedido já aceito é outro caso. Quando o servidor é
  morto durante o atendimento,
  `detach_waiter` pode acordar o cliente
  bloqueado com `ULMK_ESRCH`.
* Hoje, `ep_grant_impl` verifica se existem o endpoint e o destinatário;
  não instala uma lista de acesso por cliente. O sucesso da concessão não
  significa que o kernel filtre os remetentes.

Em [SMP](../../smp_spec.pt-BR.md), a CPU0 ordena o encontro e as filas de
espera. O servidor continua executando em sua própria CPU.

## Referência

- API: [microkernel.h](../../../include/ulmk/microkernel.h)
- Kernel: [ep.c](../../../kernel/ipc/ep.c) · [notif.c](../../../kernel/notif/notif.c) · [thread.c](../../../kernel/thread/thread.c)
- SDK: [ipc_pi](../../../tests/sdk_suite/ipc_pi/root_thread.c) · [ipc_timeout](../../../tests/sdk_suite/ipc_timeout/root_thread.c) · [kill_rendezvous](../../../tests/sdk_suite/kill_rendezvous/root_thread.c)

[Guia](index.md) · A seguir: [Da interrupção ao driver](irq.md)
