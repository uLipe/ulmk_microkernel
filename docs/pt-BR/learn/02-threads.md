# 02 · Por que a thread mais urgente está parada?

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/learn/02-threads.md)

## O problema da fila

Dois trabalhadores têm serviço, um supervisor coordena o trabalho e uma
quarta thread precisa reagir a um aviso. Se a quarta tiver prioridade maior,
como as outras conseguirão executar?

Imagine três estados. **Pronta** significa que a thread pode disputar a CPU.
**Em execução** significa que a CPU está executando suas instruções.
**Bloqueada** significa que falta algo, por exemplo um bit de notificação.
A prioridade só ordena quem está apto a executar. No ulmk, quanto menor o
número, maior a prioridade. Uma thread bloqueada com prioridade 5 não impede
uma de prioridade 15 de trabalhar.

![A thread de prioridade 5 bloqueia, o supervisor sinaliza e a thread volta a disputar a CPU](../../assets/diagrams/02-threads.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/02-threads.pt-BR.drawio)

## Experimento: acorde a thread de prioridade 5

Na raiz de `ulmk`, execute o caso do SDK no QEMU TriCore, com uma CPU:

```sh
python3 tools/dev.py tests e2e --test sdk_suite/preempt
```

Procure estas linhas, nessa ordem:

```text
preempt: start
preempt: signalling waiter
preempt: PASS
```

![Console do caso preempt desde o início até a confirmação do supervisor](../../assets/animations/02-threads.gif)

[Transcrição](../../assets/animations/02-threads.txt) · Trecho real com pausas editadas.

## Reconstrua a sequência

A raiz cria `supervisor` (15) e lhe concede `ULMK_CAP_SPAWN`. Ele cria
`worker_a` e `worker_b` (20) e `waiter` (5). Há duas notificações para
separar ordem de serviço e recibo.

O supervisor envia o pedido e confere o recibo. Em `sdk_spawn`, o
argumento depois de `NULL` é a prioridade, seguida do tamanho da pilha
e das capabilities.

<!-- example: tests/sdk_suite/preempt/root_thread.c#wake-request -->
```c
	g_wake_notif = ulmk_notif_create();
	g_done_notif = ulmk_notif_create();

	sdk_spawn("worker_a", worker, NULL, 20u, 1024u, 0u);
	sdk_spawn("worker_b", worker, NULL, 20u, 1024u, 0u);
	sdk_spawn("waiter", high_prio_waiter, NULL, 5u, 1024u, 0u);

	sdk_puts("preempt: signalling waiter\n");
	ulmk_notif_signal(g_wake_notif, BIT_WAKE);

	bits = 0u;
	ulmk_notif_wait(g_done_notif, BIT_DONE, &bits);
	g_stop = 1;

	if (g_preempt_seen)
		sdk_puts("preempt: PASS\n");
	else
		sdk_puts("preempt: FAIL\n");
```

Só o waiter grava a flag:

<!-- example: tests/sdk_suite/preempt/root_thread.c#wake-receipt -->
```c
static void high_prio_waiter(void *arg)
{
	uint32_t bits;

	(void)arg;
	ulmk_notif_wait(g_wake_notif, BIT_WAKE, &bits);
	g_preempt_seen = 1;
	ulmk_notif_signal(g_done_notif, BIT_DONE);
	ulmk_thread_exit();
}
```

1. `high_prio_waiter` espera `BIT_WAKE` em `g_wake_notif`. Se o bit não
   chegou, ela deixa de competir pela CPU.
2. O supervisor anuncia que vai sinalizar e chama `ulmk_notif_signal`.
   Ao tornar a thread de maior prioridade pronta, o kernel pode trocar de
   contexto na saída da chamada de sistema. Isso é preempção: o supervisor
   não precisa ceder voluntariamente a CPU.
3. A thread acordada grava `g_preempt_seen = 1` antes de sinalizar
   `BIT_DONE` em `g_done_notif`. O supervisor espera esse recibo antes de
   encerrar o trabalho e conferir a variável.

Os trabalhadores chamam `ulmk_thread_yield()`. Ceder a vez mantém a thread
apta a executar; esperar um bit ausente a bloqueia. O teste não imprime uma
linha a cada troca de contexto.

## Exercício: o que o PASS consegue provar?

**Hipótese.** Os três textos não bastam para localizar a instrução exata em
que o supervisor perdeu a CPU.

**Roteiro.** Em `tests/sdk_suite/preempt/root_thread.c`, troque apenas
`5u` por `16u` na chamada `sdk_spawn("waiter", …)` acima. Repita o
comando e depois restaure `5u`. Deixe os dois trabalhadores em 20.

**Confira.** Com 5, o waiter pode executar antes de o supervisor pedir o
recibo. Com 16, ele espera o supervisor em 15 bloquear; `BIT_WAKE` já
está pendente quando o waiter começa. As duas execuções imprimem as
mesmas três linhas. A flag confirma uma resposta, não a latência da
preempção.

## Referência

[Cliente completo do preempt](../../../tests/sdk_suite/preempt/root_thread.c)

Aprofunde-se na [API de threads e notificações](../../api_spec.pt-BR.md) e no
[guia do desenvolvedor](../developer-guide/index.md).
A seguir: [03 · Pedido e resposta](03-ipc.md).
