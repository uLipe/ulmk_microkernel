# Da primeira mensagem a um serviço

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/user-guide/index.md)

Você já executou um programa que termina. Um servidor de dispositivo precisa
ficar pronto para o próximo pedido. Antes de escrever o servidor, decida quem
vai iniciá-lo, o que ele pode acessar e como o cliente aguarda a resposta.

## 1. Escolha o ponto de entrada

A saudação ainda chega ao console sem nenhuma capability delegada?
Comece pelo registro em `components/hello_world/CMakeLists.txt`:

<!-- example: components/hello_world/CMakeLists.txt -->
```cmake
ulmk_component_register(
    NAME         hello_world
    ENABLED      OFF
    SOURCES
        src/root_thread.c
        src/hello_world.c
    INCLUDE_DIRS include
    ROOT_THREAD
)
```

`SOURCES` inclui a aplicação e seu código de inicialização. `ROOT_THREAD`
identifica o componente que fornece `ulmk_root_thread()`. Outro serviço pode
fazer parte da mesma imagem sem definir uma segunda root. Crie uma função de
inicialização para ele e chame-a a partir da root existente, depois de iniciar
os serviços de que ele depende. Não é preciso criar um `main()`.

Copie `components/hello_world` para uma nova pasta `components/my_console`.
No manifesto da cópia, altere apenas `NAME` para `my_console`. Mantenha
os nomes de `src/hello_world.c` e dos cabeçalhos. Em `hello_entry`, troque o
fim da saudação por `my_console!`. O [guia de componentes](../../component_spec.pt-BR.md)
explica como o projeto encontra cada componente e como separar um serviço
reutilizável do código que o inicia.

## 2. Decida o que delegar

O inicializador original deixa dois campos em zero:

<!-- example: components/hello_world/src/hello_world.c#spawn-hello -->
```c
ulmk_tid_t hello_world_init(const ulmk_boot_info_t *info)
{
	ulmk_thread_attr_t attr = {0};
	ulmk_tid_t         tid;
	static ULMK_PRIVATE int done;

	(void)info;

	if (done)
		return ULMK_TID_INVALID;
	done = 1;

	g_done = ulmk_notif_create();

	attr.name       = "hello";
	attr.entry      = hello_entry;
	attr.arg        = NULL;
	attr.priority   = 10u;
	attr.stack_size = 2048u;
	attr.privilege  = ULMK_PRIV_USER;

	tid = ulmk_thread_create(&attr);
	return tid;
}
```

Antes de divulgar o identificador
ou esperar pela thread, confira os dois retornos de erro de `ulmk_thread_create()`:
`tid == ULMK_TID_INVALID` e `(int32_t)tid == ULMK_EPERM`. O segundo indica
que o chamador não tinha permissão para criar a thread.

| Intenção | Como preencher os atributos |
|---|---|
| Cliente comum, sem capabilities delegadas | `ULMK_PRIV_USER`, `.caps = ULMK_CAP_NONE`, `.resource_mask = 0` |
| Driver de um banco de registradores | `ULMK_PRIV_DRIVER`, permissões necessárias, incluindo `ULMK_CAP_MAP_PERIPH`, e o bit do recurso correspondente ao banco |
| Herdar da thread criadora | As duas máscaras em zero. As áreas existentes seguem as regras de herança; threads de usuário não herdam mapeamentos de MMIO. |

Zero significa **herança**, não um conjunto vazio. Na cópia, insira
`attr.caps = ULMK_CAP_NONE;` depois de `attr.privilege` e deixe `resource_mask`
em zero. Com o [ambiente preparado](../getting-started/index.md), execute
em `ulmk/` na máquina anfitriã. Habilite uma única root:

```bash
python3 tools/dev.py build --board boards/qemu_riscv_virt --clean \
    --no-components --component my_console
python3 tools/dev.py build qemu --board boards/qemu_riscv_virt
```

Espere `ulmk: hello from userspace — my_console!` e código de saída 0.
O cliente consegue enviar a mensagem sem mapear o console. Isso demonstra
que a chamada funciona, não que todo acesso indevido falha.

### Dê ao driver acesso a um dispositivo

O programa `cap_neg` do SDK verifica o outro lado. A root prepara estes
atributos e chama `tid = ulmk_thread_create(&a);`. Aqui `OWN_ID` é
`ULMK_RESOURCE_ID_CONSOLE`. A thread também exercita operações de IRQ e
memória compartilhada; retire essas flags se o driver só precisar mapear o dispositivo.

<!-- example: tests/sdk_suite/cap_neg/root_thread.c#driver-rights -->
```c
	ulmk_thread_attr_t a = {
		.name = "dprobe", .entry = driver_probe, .priority = 10u,
		.stack_size = 2048u, .privilege = ULMK_PRIV_DRIVER,
		.caps = ULMK_CAP_MAP_PERIPH | ULMK_CAP_MAP_SHARED | ULMK_CAP_IRQ,
		.resource_mask = UINT64_C(1) << OWN_ID,
	};
```

Use um **bit** na máscara de recursos e um **ID** na chamada de mapeamento.
A filha confere o endereço e desfaz o mapeamento em seguida:

<!-- example: tests/sdk_suite/cap_neg/root_thread.c#driver-map -->
```c
	p = ulmk_mem_map_resource(OWN_ID, ULMK_PERM_READ | ULMK_PERM_WRITE);
	g_drv_mmap_ok = (uintptr_t)p == ULMK_DT_CONSOLE_BASE &&
			ulmk_mem_unmap(p, ULMK_DT_CONSOLE_SIZE) == ULMK_OK;
```

Não acesse o endereço se receber `NULL`. Para o recurso 2 a mesma chamada
devolve `NULL`: o descritor existe, mas o bit não está na máscara. Defina
os direitos iniciais antes da criação, pois em outra CPU a filha pode
executar antes de a chamada retornar.

Para acrescentar uma operação depois, um driver com `ULMK_CAP_GRANT_CAP`
pode delegar uma flag que possui. Aqui `g_victim` é uma thread de usuário
viva e `CHECK` registra se a expressão teve sucesso:

<!-- example: tests/sdk_suite/cap_neg/root_thread.c#grant-flag -->
```c
	CHECK("r_cap", ulmk_cap_grant(g_victim, ULMK_CAP_SPAWN) == ULMK_OK);
```

Isso não altera o privilégio, não atribui IDs nem cria mapeamentos. A
thread de usuário continua sem poder criar outra: a operação também exige
privilégio de driver. Passar `ULMK_CAP_NONE` devolve `ULMK_EPERM`; **não**
revoga uma flag.

## 3. Escolha como trocar os dados

Para um pedido curto, use um endpoint: o cliente envia a mensagem e espera a
resposta. Para avisar que a transferência acabou, use uma notificação. Para
compartilhar um buffer, conceda acesso antes de avisar a outra thread. Um
ponteiro só informa o endereço. Defina quem pode escrever e espere o último
usuário terminar antes de revogar o acesso ou liberar a memória.

Em `mem_grant`, a root cria a notificação `g_done` e mapeia 256 bytes anônimos
para leitura e escrita. `sdk_spawn` encapsula a criação da thread. A outra
thread espera o bit 0, lê `0xC0FFEE`, escreve `0xBEEF` e sinaliza o bit 1:

<!-- example: tests/sdk_suite/mem_grant/root_thread.c#lend-page -->
```c
	page[0] = MAGIC_OWNER;
	g_shared = page;

	/* No inherited areas: the grant is the peer's only way in. */
	peer = sdk_spawn("peer", peer_entry, NULL, 10u, 1024u, ULMK_CAP_NONE);
	CHECK("peer", peer != ULMK_TID_INVALID);
	rc = ulmk_mem_grant((void *)page, 256u, peer,
			    ULMK_PERM_READ | ULMK_PERM_WRITE);
	CHECK("grant", rc == ULMK_OK);

	ulmk_notif_signal(g_done, 0x1u);
	bits = 0u;
	ulmk_notif_wait(g_done, 0x2u, &bits);
	CHECK("peer_read", g_peer_read_ok);
	CHECK("peer_wrote", g_peer_wrote);
	CHECK("owner_sees", page[0] == MAGIC_PEER);
```

`g_shared = page` divulga o endereço; `ulmk_mem_grant` concede o acesso.
`owner_sees` verifica os dados, não só a syscall. Ao contrário de `CHECK`,
um serviço deve interromper a operação em caso de erro: não autorize o
início se a concessão falhar nem reutilize o bloco sem confirmação.

Em outra troca, `mem_revoke` mantém a thread `peer` viva. Ela concede
leitura a `g_gc`. Depois da confirmação de ambos os leitores, a root
revoga o acesso de `peer`:

<!-- example: tests/sdk_suite/mem_revoke/root_thread.c#revoke-subtree -->
```c
	rc = ulmk_mem_revoke((void *)page, peer);
	CHECK("revoke", rc == ULMK_OK);
	rc = ulmk_mem_revoke((void *)page, peer);
	CHECK("revoke_gone", rc != ULMK_OK);
	CHECK("revoke_cascade",
	      ulmk_mem_revoke((void *)page, g_gc) != ULMK_OK);
```

As duas revogações seguintes falham porque a primeira retirou a subárvore
inteira. A root ainda pode ler o original e liberá-lo com
`ulmk_mem_unmap(page, 256u)`. A concessão cobre a área inteira naquela base;
mantenha os dados alheios ao pedido em outra alocação.

## 4. Deixe a falha visível

Teste o pedido que funciona, um destino inválido e o encerramento do servidor.
Se o serviço nem chegou a iniciar, informe o erro na inicialização. Um cliente
esperando para sempre pode dar a impressão de que o escalonador parou.
Mesmo durante a depuração, deixe o acesso aos registradores com o servidor.

Execute os três programas independentes na máquina anfitriã:

```bash
for case_name in cap_neg mem_grant mem_revoke; do
    python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt \
        --test "sdk_suite/$case_name" || break
done
```

Procure `cap_neg: PASS`, `mem_grant: PASS` e `mem_revoke: PASS`.
Compare `d_mmap_ok` com `mmio_other_denied`, depois `owner_sees` e
`revoke_cascade` com `owner_still`. São resultados em simulação.

[Crie uma aplicação](../../application_development_guide.pt-BR.md) ·
[Localize um serviço pelo nome](../../device_manager_spec.pt-BR.md) ·
[Acompanhe a chamada dentro do kernel](../developer-guide/index.md)

## Referência

- Espaço de usuário: [hello_world/CMakeLists.txt](../../../components/hello_world/CMakeLists.txt)
- API: [microkernel.h](../../../include/ulmk/microkernel.h)
- SDK: [cap_neg](../../../tests/sdk_suite/cap_neg/root_thread.c) · [mem_grant](../../../tests/sdk_suite/mem_grant/root_thread.c) · [mem_revoke](../../../tests/sdk_suite/mem_revoke/root_thread.c)

---

[ulmk](../../../README.pt-BR.md) · [Referência](../reference/index.md) · [Glossário](../glossary/index.md)
