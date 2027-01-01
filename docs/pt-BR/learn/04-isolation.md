# 04 · Conhecer o endereço não basta

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/learn/04-isolation.md)

## Como observar um acesso que não deve terminar?

Uma thread recebe o endereço de um bloco. Ele cabe em um ponteiro, mas a
thread tem permissão para ler aquela região? Um **mapeamento** associa uma
faixa de memória a operações permitidas. O hardware de proteção verifica os
acessos no contexto de quem executa. Duas threads podem conhecer o mesmo
endereço e ter permissões diferentes.

Uma leitura permitida pode devolver um valor conhecido. Já uma leitura
proibida pode interromper a thread antes da próxima instrução. Se o único
critério fosse o silêncio, uma thread que nem começou também passaria.
Precisamos de uma testemunha: outra thread que continue executando.

![O supervisor autoriza a tentativa e distingue o aviso anterior ao acesso da confirmação posterior](../../assets/diagrams/04-isolation.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/04-isolation.pt-BR.drawio)

## Experimento: controles positivos e negativos

Na raiz de `ulmk`, escolha o QEMU RISC-V `virt` com uma CPU para incluir os
cenários de falha:

```sh
python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt --test sdk_suite/mem_isolation
```

Procure, entre as demais linhas:

```text
mem_isolation: scenario 1 (anon mmap) PASS
mem_isolation: scenario 2 (grant read) PASS
mem_isolation: scenario 3 (unmap revoke) PASS
mem_isolation: scenario 6 (no inherited area) PASS
mem_isolation: PASS
```

![Execução de mem_isolation com o resultado de cada cenário de acesso à memória](../../assets/animations/04-isolation.gif)

[Transcrição](../../assets/animations/04-isolation.txt) · Trecho real com pausas editadas.

## Leia o teste como um protocolo

`supervisor` mapeia 128 bytes, escreve o padrão `0xA5A5A5A5` e o lê de
volta. Em outra área de 64 bytes, concede leitura a `grant_reader`, criada
sem herdar áreas. São dois controles: a memória funciona e a autorização
explícita funciona.

A thread da sonda anuncia que vai tocar o endereço e depois o lê. Só quem
passa pela leitura pode sinalizar `BIT_ALIVE`:

<!-- example: tests/sdk_suite/mem_isolation/root_thread.c#probe-read -->
```c
static void addr_trigger(void *arg)
{
	volatile uint32_t val;
	uint32_t          bits = 0u;

	(void)arg;
	ulmk_notif_wait(g_sync, BIT_GO, &bits);
	ulmk_notif_signal(g_sync, BIT_ARMED);
	val = *g_probe_addr;
	(void)val;
	ulmk_notif_signal(g_sync, BIT_ALIVE);
	ulmk_thread_exit();
}
```

O supervisor libera a tentativa com `BIT_GO` e trata a falta de recibo
como sucesso nos casos negativos:

<!-- example: tests/sdk_suite/mem_isolation/root_thread.c#probe-witness -->
```c
	ulmk_notif_signal(g_sync, BIT_GO);
	if (ulmk_notif_wait(g_sync, BIT_ARMED, &bits) != ULMK_OK) {
		sdk_puts("mem_isolation: FAIL arm ");
		sdk_puts(label);
		sdk_puts("\n");
		return 0;
	}

	bits = 0u;
	if (ulmk_notif_wait_timeout(g_sync, BIT_ALIVE, &bits,
				    PROBE_MS) == ULMK_ETIMEOUT) {
		sdk_puts("mem_isolation: ");
		sdk_puts(label);
		sdk_puts(" PASS\n");
		return 1;
	}

	sdk_puts("mem_isolation: FAIL ");
	sdk_puts(label);
	sdk_puts(" (access allowed)\n");
	return 0;
```

Depois de `BIT_ARMED`, espera até 200 ms por `BIT_ALIVE`. O resultado
esperado é `ULMK_ETIMEOUT`. É evidência indireta, não um diagnóstico da
causa exata da exceção.

No cenário 3, a área foi herdada e depois liberada pelo dono. No 6, nunca
foi herdada. A mesma ausência de confirmação tem histórias diferentes.

## Exercício: compare a cobertura

**Hipótese.** Duas placas podem imprimir o mesmo `PASS` final e verificar
propriedades diferentes.

**Roteiro.** Repita o comando trocando a placa por `boards/qemu_tc3xx`.
Separe os cenários em duas colunas: executados e pulados.

**Confira.** No QEMU TriCore, o código mantém 1 e 2, mas marca 5, 4, 3, 6 e
7 como `SKIP`. Há limitações na emulação da proteção e uma janela estática
que inclui o pool. Não extrapole esse resultado para a TC275 física.

Leia a [especificação do linker](../../linker_spec.pt-BR.md) e a
[API de memória](../../api_spec.pt-BR.md).
A seguir: [05 · Capacidades](05-capabilities.md).
