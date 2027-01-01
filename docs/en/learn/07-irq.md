# 07 · Waking up on an interrupt

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/learn/07-irq.md)

## Who waits for the device?

A device may take much longer to finish an operation than the CPU needs
to start it. Continually checking a register occupies the CPU. Instead, the
device can issue an interrupt request (IRQ). The kernel records the event in
a notification and the driver thread handles the work when it runs again.

There are two distinct acknowledgments: the thread acknowledges the IRQ to
allow another delivery, and the test tells the generator it can fire again.
Mixing them up makes it hard to explain what happens when two events arrive.

![An IRQ signals the server notification; the server acknowledges the line and allows the next trigger](../../assets/diagrams/07-irq.en.png)

[Draw.io source](../../assets/diagrams/07-irq.en.drawio)

## Experiment: deliver, disable, re-enable

From the root of `ulmk`, use TriCore QEMU. A second thread triggers the IRQ
in software. You don't need to connect a button or generate pulses on a pin.

```sh
python3 tools/dev.py tests e2e --test sdk_suite/irq_sw
```

Look for the three stages and the final result:

```text
irq_sw: basic delivery PASS
irq_sw: disable PASS
irq_sw: re-enable PASS
irq_sw: PASS
```

![irq_sw console checking delivery, suppression and recovery](../../assets/animations/07-irq.gif)

[Transcript](../../assets/animations/07-irq.txt) · Recorded excerpt with edited pauses.

## Two notifications, two jobs

Root creates `g_irq_notif` for the interrupt and `g_sync_notif` for test
coordination. `irq_server` receives `ULMK_CAP_IRQ`. It binds logical line
10 to bit **index 0**, enables the line and then waits:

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

1. After `ulmk_irq_enable`, the server announces that it's ready.
2. `trigger` generates one interrupt per round. The server waits for
   **mask 1** (`1u << 0`) with `ulmk_notif_wait`, checks the bit, calls
   `ulmk_irq_ack` and signals `BIT_SRV_RDY`. This repeats ten times.
   A pending bit doesn't count how many times it was signaled.
3. With the line disabled, `BIT_TRG_ACK` confirms that a trigger was
   attempted. Only then does the server check `ulmk_notif_poll` once:
   there should be no delivery. After re-enabling, it requires another
   delivery and acknowledges the IRQ.

With a real peripheral, the driver also needs to service the cause at the
device before rearming the line. This test doesn't check that a FIFO was
drained or that a sensor is wired correctly.

## Exercise: change the event source

**Hypothesis.** The trigger mechanism changes between boards; the three
stages of the protocol remain.

**Procedure.** Append `--board boards/qemu_mps2_an500` to the command.
Keep the server's wait loop unchanged. Compare only how the trigger
function pokes the controller on TriCore versus ARM.

**Check.** Look for the same three stages. TriCore uses SRC SETR; ARM uses
NVIC STIR. Neither register appears in the server's wait loop.

## At the bench: does the button use an IRQ?

With the kit from [lesson 06](06-led.md), repeat the build and flash steps,
replacing `board_blinky` with `gpio_led_notify`. When the console prints
`gpio_led_notify: ready (press Button1)`, press and release Button1. The
LEDs should exchange states on each high-to-low transition.

`gpio_led_notify` opens `/dev/gpio0` once, then alternates
`board_timer_sleep_us_checked()` and `ulmk_gpio_get()`. The timer wakes
the thread, not the pin edge. A pulse between two samples can go unnoticed.
Compare that with the previous IRQ experiment: which information can each
mechanism lose?

See the [interrupt API](../../api_spec.md) and the
[architecture interface](../../arch_api_spec.md).
Next: [08 · Shared memory](08-shared-memory.md).
