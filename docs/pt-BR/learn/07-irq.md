# 07 · Acordar com uma interrupção

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/learn/07-irq.md)

## Quem espera pelo dispositivo?

Um dispositivo pode levar muito mais tempo para concluir uma operação do
que a CPU leva para iniciá-la. Consultar um registrador sem parar ocupa a
CPU. Em vez disso, o dispositivo pode fazer um pedido de interrupção (IRQ).
O kernel registra o evento numa notificação e a thread do driver trata o
trabalho quando volta a executar.

Há duas confirmações distintas: a thread reconhece a IRQ para permitir nova
entrega e o programa de teste avisa ao gerador que ele pode disparar de novo.
Confundi-las dificulta explicar o que acontece quando chegam dois eventos.

![Uma IRQ sinaliza a notificação do servidor; o servidor reconhece a linha e libera o próximo disparo](../../assets/diagrams/07-irq.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/07-irq.pt-BR.drawio)

## Experimento: entregar, desabilitar, reabilitar

Na raiz de `ulmk`, use o QEMU TriCore. Uma segunda thread provoca a IRQ por
software. Não é preciso conectar um botão ou gerar pulsos num pino.

```sh
python3 tools/dev.py tests e2e --test sdk_suite/irq_sw
```

Procure as três etapas e o resultado final:

```text
irq_sw: basic delivery PASS
irq_sw: disable PASS
irq_sw: re-enable PASS
irq_sw: PASS
```

![Console de irq_sw com as verificações de entrega, bloqueio e retomada](../../assets/animations/07-irq.gif)

[Transcrição](../../assets/animations/07-irq.txt) · Trecho real com pausas editadas.

## Duas notificações, dois papéis

A raiz cria `g_irq_notif` para a interrupção e `g_sync_notif` para o
diálogo do teste. `irq_server` recebe `ULMK_CAP_IRQ`. Ele associa a linha
lógica 10 ao bit de **índice 0**, habilita a linha e então espera:

<!-- example: tests/sdk_suite/irq_sw/root_thread.c#irq-delivery -->
```c
	ret = ulmk_irq_bind_hw(UL_IRQ_SRPN, g_irq_notif, 0u,
			       (uintptr_t)UL_IRQ_SRC_REG);
	if (ret != ULMK_OK) {
		sdk_puts("irq_sw: bind FAIL\n");
		g_test_result = 0;
		ulmk_thread_exit();
	}
	if (ulmk_irq_enable(UL_IRQ_SRPN) != ULMK_OK) {
		sdk_puts("irq_sw: enable FAIL\n");
		g_test_result = 0;
		ulmk_thread_exit();
	}

	ulmk_notif_signal(g_sync_notif, BIT_SRV_RDY);
	sdk_puts("irq_sw: server ready\n");

	for (i = 0; i < ITER_COUNT; i++) {
		bits = 0u;
		ret  = ulmk_notif_wait(g_irq_notif, IRQ_BIT, &bits);
		if (ret < 0 || !(bits & IRQ_BIT)) {
			g_test_result = 0;
			ulmk_thread_exit();
		}
		ulmk_irq_ack(UL_IRQ_SRPN);
		g_irq_count++;
		ulmk_notif_signal(g_sync_notif, BIT_SRV_RDY);
	}
	sdk_puts("irq_sw: basic delivery PASS\n");
```

1. Depois de `ulmk_irq_enable`, o servidor anuncia que está pronto.
2. `trigger` provoca uma interrupção por rodada. O servidor espera a
   **máscara 1** (`1u << 0`) com `ulmk_notif_wait`, confere o bit, chama
   `ulmk_irq_ack` e sinaliza `BIT_SRV_RDY`. Isso se repete dez vezes.
   Um bit pendente não conta quantas vezes foi sinalizado.
3. Com a linha desabilitada, `BIT_TRG_ACK` confirma que houve uma tentativa.
   Só então o servidor consulta uma vez `ulmk_notif_poll`: não deve haver
   entrega. Depois de reabilitar, exige nova entrega e reconhece a IRQ.

Em um periférico real, o driver também precisa tratar a causa no dispositivo
antes de rearmar a linha. O teste não verifica a limpeza de um FIFO ou a
fiação de um sensor.

## Exercício: troque a origem do evento

**Hipótese.** O mecanismo de disparo muda entre placas; as três etapas do
protocolo permanecem.

**Roteiro.** Acrescente `--board boards/qemu_mps2_an500` ao comando.
Mantenha o laço de espera do servidor. Compare só como a função de
disparo aciona o controlador no TriCore e no ARM.

**Confira.** Procure as mesmas três etapas. No TriCore usa-se SETR do SRC;
no ARM, STIR do NVIC. Nenhum desses registradores aparece no laço de espera
do servidor.

## Na bancada: o botão usa uma IRQ?

Com o kit da [aula 06](06-led.md), repita o procedimento de compilação e
gravação trocando `board_blinky` por `gpio_led_notify`. Quando aparecer
`gpio_led_notify: ready (press Button1)`, pressione e solte Button1.
Os LEDs devem trocar de estado a cada transição de nível alto para baixo.

`gpio_led_notify` abre `/dev/gpio0` uma vez e alterna
`board_timer_sleep_us_checked()` e `ulmk_gpio_get()`. O temporizador a
acorda, não a borda no pino. Um pulso inteiro entre duas leituras pode
passar despercebido. Compare com a IRQ do exercício anterior: que
informação se perde em cada caso?

Veja a [API de interrupções](../../api_spec.pt-BR.md) e a
[interface de arquitetura](../../arch_api_spec.pt-BR.md).
A seguir: [08 · Memória compartilhada](08-shared-memory.md).
