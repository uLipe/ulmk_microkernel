# 09 · SMP: um kernel em várias CPUs

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/learn/09-smp.md)

## E se o leitor ainda estiver executando?

Na aula anterior, o leitor sinalizou que havia terminado. Agora imagine que
ele continua lendo numa segunda CPU e o dono precisa retirar o acesso. Mudar
uma tabela na CPU0 basta se a CPU1 já carregou as permissões antigas?

No multiprocessamento simétrico (SMP), uma instância do kernel administra
várias CPUs. Em RISC-V, cada contexto de execução de hardware é chamado de
*hart*. A **afinidade** associa uma thread a uma CPU. Uma interrupção entre
processadores (IPI) permite pedir ação à CPU remota, mesmo quando a thread
em execução não faz chamadas de sistema.

![CPU0 e CPU1 sob o mesmo kernel; a revogação exige atualizar a proteção no processador remoto](../../assets/diagrams/09-smp.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/09-smp.pt-BR.drawio)

## Experimento: confirme onde a thread executou

Na raiz de `ulmk`, com `../ulmk_apps/`, use o QEMU RISC-V de dois harts:

```sh
python3 tools/dev.py tests silicon --board boards/qemu_riscv_virt \
  --enable-smp --test silicon_smp_smoke
```

Procure a sequência:

```text
SILICON_SMP_SMOKE: cpus=2
SILICON_SMP_SMOKE: cpu1 ok
SILICON_SMP_SMOKE: cpu1 revoke+kill ok
SILICON_SMP_SMOKE: PASS
```

Sem `--enable-smp`, esse comando de teste pula o caso. `SKIP` não verifica
afinidade. A trilha usa RISC-V para SMP emulado, não o QEMU TriCore ou ARM.

![Execução de silicon_smp_smoke com identificação das CPUs e resultado do controle remoto](../../assets/animations/09-smp.gif)

[Transcrição](../../assets/animations/09-smp.txt) · Trecho real com pausas editadas.

## Da afinidade à revogação

O programa silicon posiciona os trabalhadores por CPU. O caso do SDK
`smp_mem_shootdown` mostra a mesma concessão, revogação e encerramento
remotos em outro hart. O dono publica uma página, concede leitura, espera
tráfego e só então retira a concessão antes de mudar a palavra:

<!-- example: tests/sdk_suite/smp_mem_shootdown/root_thread.c#remote-reader -->
```c
	tid = spawn_cpu1("reader", reader, ULMK_CAP_NONE);
	if (tid == ULMK_TID_INVALID)
		fail("spawn reader");
	if (ulmk_mem_grant((void *)g_page, 256u, tid, ULMK_PERM_READ) !=
	    ULMK_OK)
		fail("grant");
	ulmk_notif_signal(g_go, 0x1u);

	for (i = 0u; i < 100u && g_reads < 1000u; i++)
		ulmk_sleep_ms(1u);
	if (g_reads < 1000u)
		fail("reader never ran");

	if (ulmk_mem_revoke((void *)g_page, tid) != ULMK_OK)
		fail("revoke");
	g_page[0] = 2u;
	ulmk_sleep_ms(20u);
	if (g_leak)
		fail("reader saw a write made after revoke");
	if (ulmk_thread_priority_get(tid) != ULMK_ESRCH)
		fail("reader not killed");
	board_console_puts("smp_mem_shootdown: revoke ok\n");
```

1. A raiz verifica que está na CPU0 e configura `attr.cpu` para cada
   secundária. `worker` grava `ulmk_cpu_id() + 1` na posição solicitada.
   Zero significa “ainda não executou”; o valor 2 comprova execução na CPU1.
2. Em `remote_revoke`, o dono grava 1 e concede leitura. Depois de pelo
   menos mil leituras, revoga a concessão e só então grava 2. O leitor não
   deve observar a mudança. A próxima leitura sem permissão deve causar
   uma falha; a consulta ao identificador deve retornar `ULMK_ESRCH`.
3. `remote_kill` verifica se o contador de uma thread interrompida para de
   avançar. `remote_timeout` testa também espera temporizada com suspensão,
   retomada ou encerramento. A linha `revoke+kill ok` vem após as três etapas.

Os laços de carga desse teste mantêm a CPU ocupada de propósito. Em uma
aplicação, espere eventos por notificação, como na [aula 07](07-irq.md).

## Exercício: escale a previsão

**Hipótese.** Quatro harts devem produzir três confirmações de afinidade
e três de controle remoto.

**Roteiro.** Troque apenas a placa por `boards/qemu_riscv_virt_smp4`.
Antes de rodar, desenhe os valores esperados de `g_seen[1]` a `g_seen[3]`.

**Confira.** Procure `cpus=4` e os dois tipos de linha para CPU1, CPU2 e
CPU3. Os valores internos esperados são 2, 3 e 4. A execução em mais CPUs
não demonstra ganho de desempenho.

Leia a [especificação SMP](../../smp_spec.pt-BR.md) e o
[guia do desenvolvedor](../developer-guide/index.md).
A seguir: [10 · AMP](10-amp.md).
