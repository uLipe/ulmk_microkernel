# 03 · Uma conversa por vez com IPC

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/learn/03-ipc.md)

## Como dividir um temporizador?

`ping` e `pong` usam o mesmo serviço de temporização. Queremos que cada um
espere a sua vez sem consultar uma variável continuamente. Agora um bit não
basta: também queremos enviar um número e devolvê-lo ao remetente.

IPC é comunicação entre processos. Aqui duas threads se encontram num
**endpoint**, o objeto do kernel que recebe os pedidos. Uma chamada síncrona
tem duas etapas de espera: encontrar o receptor e obter a resposta. Mesmo
depois que o servidor recebe o pedido, o cliente ainda não pode seguir pelo
caminho normal. Esse intervalo dá ao servidor a vez de usar o temporizador.

![Ping chama o endpoint e aguarda enquanto pong recebe, usa o temporizador e responde](../../assets/diagrams/03-ipc.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/03-ipc.pt-BR.drawio)

## Experimento: conte as rodadas

Com `../ulmk_apps/` presente, execute na raiz de `ulmk` com o QEMU TriCore.
O limite externo usa o `timeout` do GNU coreutils no host.

```sh
python3 tools/dev.py build --clean --no-components --component ping_pong
timeout --kill-after=5 25 python3 tools/dev.py build qemu
```

Procure `ping_pong: round 1`, depois `ping_pong: round 2` e assim por
diante. A demonstração é periódica. O código 124 de `timeout` após haver
progresso é esperado; um timeout sem nenhuma rodada não confirma nada.

![Console de ping_pong com a contagem das rodadas sucessivas](../../assets/animations/03-ipc.gif)

[Transcrição](../../assets/animations/03-ipc.txt) · Trecho real com pausas editadas.

Para reproduzir a [gravação do README](../../../README.pt-BR.md) na TC275 Lite,
siga as [instruções de preparação e gravação do kit](06-led.md). No comando
de compilação, troque `--component board_blinky` por `--component ping_pong
--enable-smp`. O console mostra as mesmas rodadas após o banner de boot.

## Leia os dois lados da chamada

Em `../ulmk_apps/ping_pong/src/root_thread.c`, a raiz inicia os serviços e
chama `ping_pong_init`. Abra `../ulmk_apps/ping_pong/src/ping_pong.c`:

1. A inicialização cria `g_ep` antes das threads. `pong_entry` espera em
   `ulmk_ep_recv`, que lhe entrega a mensagem e a identidade `sender`.
2. `ping_entry` chama `board_timer_sleep_us`, põe o rótulo 1 em `label` e
   faz `msg.words[0] = seq++`. Na primeira vez, viaja o valor 0 e `seq`
   passa a valer 1. `ulmk_ep_call` bloqueia o cliente.
3. `pong` espera pelo temporizador, copia a palavra para a resposta e chama
   `ulmk_ep_reply(sender, &reply)`. O destinatário é o remetente daquele
   pedido. `ping` imprime o contador local após o retorno e dorme novamente.

As rodadas indicam progresso. A demonstração não compara o eco com o número
enviado nem verifica o retorno de cada chamada; não use a contagem como
prova de integridade dos dados.

## Exercício: dois segundos ou três?

**Hipótese.** Até a primeira impressão há duas esperas programadas; entre
duas impressões consecutivas há três.

**Roteiro.** Marque cada `board_timer_sleep_us` nas duas funções. Comece na
primeira impressão, atravesse o fim do laço e pare na segunda impressão.

**Confira.** Somam-se a espera final de `ping`, a inicial da próxima volta e
a de `pong`. Cada uma pede `1000000` µs. A soma é tempo solicitado, não uma
promessa de três segundos no relógio do host.

Consulte a [API de endpoints](../../api_spec.pt-BR.md) e o
[guia do usuário](../user-guide/index.md).
A seguir: [04 · Isolamento](04-isolation.md).
