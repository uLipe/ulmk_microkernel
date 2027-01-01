# 05 · O que um driver pode pedir ao kernel?

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/learn/05-capabilities.md)

## Autoridade para uma tarefa

Um driver precisa associar uma interrupção a uma notificação. Isso deveria
lhe dar o direito de criar threads, encerrar as de outro serviço ou repassar
permissões? Para descobrir, separe três perguntas.

- **Privilégio:** em que categoria a thread executa, por exemplo
  `ULMK_PRIV_USER` ou `ULMK_PRIV_DRIVER`?
- **Capacidade:** a máscara `caps` autoriza a operação solicitada, como
  `ULMK_CAP_IRQ` para lidar com interrupções?
- **Recurso:** para mapear um periférico, o identificador também está
  incluído em `resource_mask`?

É como autorizar uma pessoa a operar um equipamento específico. O cargo,
a operação e o equipamento não são intercambiáveis.

![A raiz delega direitos diferentes à aplicação e ao driver; o kernel confere cada pedido](../../assets/diagrams/05-capabilities.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/05-capabilities.pt-BR.drawio)

## Experimento: por que uma recusa imprime .ok?

Na raiz de `ulmk`, com `../ulmk_apps/` ao lado, rode a matriz no QEMU
RISC-V. `silicon` identifica a coleção de aplicações; não há gravação de placa.

```sh
python3 tools/dev.py tests silicon --board boards/qemu_riscv_virt --test silicon_cap_neg
```

Procure `> user/eperm`, `> drv/cap` e `> root/pos`. Entre os resultados
esperados estão `.ok u_irq`, `.ok d_spawn`, `.ok d_irq_ok`, `.ok d_mmap_ok`,
`.ok r_spawn` e `SILICON_CAP_NEG: PASS`. Cada `.ok` significa que a
comparação do teste deu certo, inclusive quando se esperava uma recusa.

![Matriz silicon_cap_neg mostrando verificações de usuário, driver e raiz no console](../../assets/animations/05-capabilities.gif)

[Transcrição](../../assets/animations/05-capabilities.txt) · Trecho real com pausas editadas.

## Caminhe pela matriz

O programa silicon e o caso do SDK `cap_neg` fazem as mesmas três
perguntas. A raiz prepara um driver com as operações de que precisa e o
bit do próprio recurso, depois cria a thread:

<!-- example: tests/sdk_suite/cap_neg/root_thread.c#driver-rights -->
```c
	ulmk_thread_attr_t a = {
		.name = "dprobe", .entry = driver_probe, .priority = 10u,
		.stack_size = 2048u, .privilege = ULMK_PRIV_DRIVER,
		.caps = ULMK_CAP_MAP_PERIPH | ULMK_CAP_MAP_SHARED | ULMK_CAP_IRQ,
		.resource_mask = UINT64_C(1) << OWN_ID,
	};
```

Essa filha só pode mapear o banco **delegado**:

<!-- example: tests/sdk_suite/cap_neg/root_thread.c#driver-map -->
```c
	p = ulmk_mem_map_resource(OWN_ID, ULMK_PERM_READ | ULMK_PERM_WRITE);
	g_drv_mmap_ok = (uintptr_t)p == ULMK_DT_CONSOLE_BASE &&
			ulmk_mem_unmap(p, ULMK_DT_CONSOLE_SIZE) == ULMK_OK;
```

1. `user_probe` recebe `ULMK_CAP_NONE`. A tentativa de associar uma IRQ
   deve retornar `ULMK_EPERM`. Para alocação e mapeamento, o teste verifica
   `NULL`: os contratos de retorno variam entre APIs.
2. `driver_probe` recebe `ULMK_CAP_MAP_PERIPH | ULMK_CAP_IRQ` e o bit de
   `PROBE_ID`. O vínculo da IRQ e o mapeamento do recurso devem funcionar.
   Criar uma thread continua proibido porque falta `ULMK_CAP_SPAWN`.
3. A raiz consegue criar uma thread de usuário, mas não uma de privilégio
   `ULMK_PRIV_KERNEL`. Os testes específicos de ASCLIN0 e P00 dependem de
   ambos os recursos da placa. Não os conte como cobertura do RISC-V `virt`.

## Exercício: uma máscara zerada

**Hipótese.** Substituir `ULMK_CAP_NONE` por zero mudaria a intenção do
teste de usuário.

**Roteiro.** Sem alterar o programa, compare `ULMK_CAP_NONE` e
`ULMK_CAP_INHERIT` em `include/ulmk/microkernel.h`. Siga o parâmetro `caps`
de `spawn` até `a.caps`. Identifique o controle positivo para `d_spawn`.

**Confira.** Zero pede herança; `ULMK_CAP_NONE` pede explicitamente nenhuma
capacidade. `.ok r_spawn` mostra que a criação funciona para quem tem
autoridade. Não se pode atribuir toda recusa a uma falta de memória.

Consulte a [API pública](../../api_spec.pt-BR.md) e a
[referência](../reference/index.md).
A seguir: [06 · LEDs e GPIO](06-led.md).
