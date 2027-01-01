# API C pública do ulmk

[![Read this documentation in English](assets/icons/en.svg)](api_spec.md)

<!-- doc:reference -->

[Referência](pt-BR/reference/index.md) · [Manual de aplicações](application_development_guide.pt-BR.md) · [Gerenciador de dispositivos](device_manager_spec.pt-BR.md)

Inclua [`<ulmk/microkernel.h>`](../include/ulmk/microkernel.h). Esta referência
descreve a árvore atual ([versão 1.0.0 do projeto CMake](../CMakeLists.txt)),
sem prometer compatibilidade binária. Recompile o SDK e os consumidores
juntos: `resource_mask` alterou os atributos de thread e o mapeamento
anônimo agora usa uma faixa explícita na interface de syscalls.

**Localize o contrato:** [tipos](#2-tipos-e-constantes) · [erros](#3-códigos-de-erro) ·
[privilégios](#4-níveis-de-privilégio) · [capabilities](#5-capabilities) ·
[threads](#6-api-de-threads) · [IPC](#7-api-de-endpoints-ipc) ·
[notificações](#8-api-de-notificações) · [memória](#9-api-de-memória) ·
[IRQs](#10-api-de-irqs) · [tempo](#11-tempo-e-temporizador-da-placa) ·
[números de syscall](#12-tabela-de-syscalls) · [delegação](#13-delegação-de-capabilities) ·
[boot](#14-entrada-de-boot).

## 1. Modelo

Chame as funções C a partir de uma thread em espaço de usuário. A maioria
encapsula uma syscall em uma função inline; outras combinam chamadas ou
executam localmente. Por exemplo, `ulmk_boot_resource` apenas consulta um
descritor, enquanto `ulmk_malloc` executa um alocador antes de pedir um
mapeamento. Nem o descritor nem um ponteiro enviado por mensagem transferem
permissões.

Salvo indicação em contrário, funções de status retornam `ULMK_OK` em caso
de sucesso. Verifique o status **antes** de ler as saídas. Mantenha os buffers
válidos, acessíveis e sem alterações por outras threads durante toda a chamada,
inclusive enquanto estiver bloqueada. O console e os dispositivos acessados
por nome têm interfaces próprias em espaço de usuário.

## 2. Tipos e constantes

`ulmk_tid_t`, `ulmk_ep_t` e `ulmk_notif_t` são handles opacos do tipo
`uintptr_t`. Seus valores zero são `ULMK_TID_INVALID`, `ULMK_EP_INVALID` e
`ULMK_NOTIF_INVALID`. Não os desreferencie, não fabrique valores e não os
reutilize após encerramento ou destruição. Um endereço alto por si só não
indica erro.

### Mensagem IPC

```c
#define ULMK_MSG_WORDS 6
typedef struct {
	uint32_t label;
	uint32_t words[ULMK_MSG_WORDS];
} ulmk_msg_t;
```

São 28 bytes: um rótulo definido pelo protocolo e 24 bytes de dados.
Inicialize as palavras não usadas. Pedido e resposta usam o mesmo formato.
Para dados maiores, combine uma área compartilhada, deslocamento, tamanho
e tempo de vida (§9).

### Atributos de thread

```c
typedef struct {
	const char *name;
	void (*entry)(void *arg);
	void *arg;
	uint8_t priority;
	size_t stack_size;
	ulmk_privilege_t privilege;
	uint32_t caps;
	uint8_t cpu;
	uint64_t resource_mask;
} ulmk_thread_attr_t;
```

Use inicializadores designados para zerar os campos omitidos. Defina
`entry` e uma pilha de tamanho positivo em bytes. `arg` passa um valor,
não copia os dados apontados. A prioridade 0 é a mais alta e 255 a mais
baixa. `cpu` fixa a afinidade; o build uniprocessador usa CPU0 e o SMP
rejeita uma CPU inexistente. **Zero nos dois campos de permissão significa
herança**, não ausência de permissões.

### Informações de boot

`ulmk_boot_info_t` contém, nesta ordem:

| Campo | Significado |
|---|---|
| `mem[ULMK_BOOT_MAX_MEM_REGIONS]` | Até quatro descrições de memória `{ uintptr_t base; size_t size; }` |
| `uint32_t mem_count` | Número de entradas válidas em `mem` |
| `uintptr_t csa_pool_base`, `size_t csa_pool_size` | Reservados para compatibilidade binária. Ambos valem zero nos portes atuais. |
| `const ulmk_boot_resource_t *resources` | Catálogo esparso indexado por IDs estáveis da placa, não pela ordem de enumeração |
| `uint64_t resource_mask` | IDs disponíveis, bit *n* para ID *n*; pode estar vazia |

```c
const ulmk_boot_resource_t *ulmk_boot_resource(const ulmk_boot_info_t *info,
					       uint32_t id);
```

Retorna `NULL` se faltarem as informações, o catálogo ou o ID, ou se
`id >= ULMK_RESOURCE_LIMIT` (64). Caso contrário, leia `uintptr_t base`,
`size_t size` e `uint32_t kind`: `ULMK_RESOURCE_RAM` (1), `TCM` (2),
`SDRAM` (3) ou `MMIO` (4), todos com o prefixo `ULMK_RESOURCE_`. Use o
`<ulmk/resources.h>` gerado quando disponível. O registro de boot não
contém `tick_hz`. Veja a validade em §14.

### Descritor de domínio de memória

`ulmk_domain_desc_t` contém `const char *name`, `uintptr_t start`, `uintptr_t end`
e `uint32_t perms`. As permissões estáticas `ULMK_PERM_READ`,
`ULMK_PERM_WRITE`, `ULMK_PERM_EXEC` e `ULMK_PERM_USER` ocupam os bits 0–3.
[`<ulmk/linker.h>`](../include/ulmk/linker.h) define macros de posicionamento
e `ULMK_DEFINE_DOMAIN`. Colocar dados em um domínio não concede um grant dinâmico.

## 3. Códigos de erro

| Constante | Valor | Significado |
|---|---:|---|
| `ULMK_OK` | 0 | Sucesso |
| `ULMK_EINVAL` | -1 | Argumento ou estado inválido, ou espera interrompida pela destruição do objeto |
| `ULMK_ENOMEM` | -2 | Falha de alocação |
| `ULMK_EPERM` | -3 | Privilégio, capability ou acesso insuficiente |
| `ULMK_ENOSPC` | -4 | Sem vaga ou faixa disponível |
| `ULMK_EDEADLK` | -5 | Indicação de deadlock; não presuma que ciclos de IPC sejam detectados |
| `ULMK_ESRCH` | -6 | Alvo não encontrado |
| `ULMK_ETIMEOUT` | -7 | Prazo de espera esgotado |
| `ULMK_ECANCELED` | -8 | Operação cancelada |
| `ULMK_ENOTSUP` | -9 | Recurso ou operação sem suporte |

Use `rc != ULMK_OK` nas chamadas que só devolvem status. Alguns erros
imediatos de argumento nas implementações atuais de endpoints e notificações
devolvem `+1` em vez de `-1`. Na espera combinada, confira também as saídas
(§7). Handles, endereços, prioridades e máscaras de bits têm convenções próprias.

## 4. Níveis de privilégio

`ulmk_privilege_t` distingue `ULMK_PRIV_USER` (0, aplicações comuns),
`ULMK_PRIV_DRIVER` (1, raiz e serviços privilegiados em espaço de usuário)
e `ULMK_PRIV_KERNEL` (2, reservado). Só os dois primeiros podem ser pedidos
na criação. O privilégio de driver não mapeia hardware nem implica todas
as capabilities.

## 5. Capabilities

Um flag de operação responde **o que a thread pode fazer?** O ID do recurso
responde **em qual bloco?** O mapeamento determina quais bytes ela pode
acessar. A raiz começa com `ULMK_CAP_ALL` e os IDs disponíveis. A criação
deriva permissões da thread criadora imediata, não de dados de boot editáveis.

| `attr.caps` | `attr.resource_mask` | Flags da filha | IDs da filha | Áreas herdadas |
|---|---|---|---|---|
| `ULMK_CAP_INHERIT` (0) | 0 | Da criadora | Da criadora | Da criadora, exceto MMIO para `USER` |
| `ULMK_CAP_INHERIT` | Subconjunto não vazio | Da criadora | Solicitados | Nenhuma |
| Bits explícitos | Subconjunto ou 0 | Interseção com os da criadora | Solicitados | Nenhuma |
| `ULMK_CAP_NONE` (bit 31) | 0 | Nenhum | Nenhum | Nenhuma |

Um bit desconhecido, um ID ausente na criadora ou `ULMK_CAP_NONE` junto
com outros flags ou IDs impedem a criação. Use `UINT64_C(1) << id` para
IDs abaixo de 64. Use `ULMK_CAP_NONE` para um cliente que só precisa de IPC.

| Flag | Bit | Operação |
|---|---:|---|
| `ULMK_CAP_SPAWN` | 0 | Criar threads |
| `ULMK_CAP_KILL` | 1 | Encerrar uma thread |
| `ULMK_CAP_IRQ` | 2 | Vincular fontes de interrupção, instalar ou remover callbacks |
| `ULMK_CAP_MAP_PERIPH` | 3 | Mapear MMIO delegado como driver |
| `ULMK_CAP_GRANT_CAP` | 4 | Conceder flags de operação (§13) |
| `ULMK_CAP_MAP_SHARED` | 5 | Mapear memória física delegada |
| `ULMK_CAP_HEAP` | 6 | Reservar faixas do banco delegado `USER_HEAP` |

`ULMK_CAP_ALL` vale `0x7F`, não é uma máscara de IDs. Veja os [casos de capabilities](../tests/sdk_suite/cap_neg/root_thread.c).

## 6. API de threads

```c
ulmk_tid_t ulmk_thread_self(void);
uint32_t ulmk_cpu_id(void);
int ulmk_thread_yield(void);
__attribute__((noreturn)) void ulmk_thread_exit(void);
int ulmk_wcet_bind(volatile struct ulmk_syscall_wcet_slot *slot);
```

Qualquer thread pode consultar seu TID e CPU, ceder a CPU ou encerrar-se.
`yield` dá a vez a uma thread pronta da mesma prioridade (FIFO); não faz
uma de prioridade inferior executar. Bloqueie quando precisar esperar.
`exit` nunca retorna.

Com `ULMK_CONFIG_SYSCALL_WCET=1`, associe um [registro de amostra](../include/ulmk/syscall_wcet.h)
gravável e persistente à thread para evitar que outra sobrescreva a amostra
por CPU. Passe `NULL` para desassociar antes de liberá-lo. `magic`, `seq`
e `nr` identificam a amostra; `delta` mede `end - begin - blocked` em
ciclos, não a latência de ida e volta. Sem a opção, retorna `ULMK_EINVAL`.

```c
ulmk_tid_t ulmk_thread_create(const ulmk_thread_attr_t *attr);
int ulmk_thread_kill(ulmk_tid_t tid);
int ulmk_thread_suspend(ulmk_tid_t tid);
int ulmk_thread_resume(ulmk_tid_t tid);
int ulmk_thread_priority_set(ulmk_tid_t tid, uint8_t prio);
int ulmk_thread_priority_get(ulmk_tid_t tid);
```

Essas seis chamadas exigem `DRIVER`. Um alvo inexistente em geral resulta
em `ULMK_ESRCH`.

- **Criação** exige também `ULMK_CAP_SPAWN`. A filha já pode executar em
  caso de sucesso. Confira `tid == ULMK_TID_INVALID` (atributos inválidos
  ou falha de alocação) e `(int32_t)tid == ULMK_EPERM` (permissão negada).
- **Encerramento** por `kill` exige também `ULMK_CAP_KILL`. Remove esperas
  pendentes; encerrar um servidor após a recepção pode acordar o cliente
  com `ULMK_ESRCH`.
- **Suspensão e retomada** preservam a thread. Suspender uma thread bloqueada
  adia sua execução após o despertar; retomá-la não conclui a operação
  pendente. Retomar uma thread não suspensa pode retornar `ULMK_EINVAL`.
- **Prioridade** afeta o escalonamento. A consulta devolve a prioridade atual
  (0–255) ou erro negativo. Veja o [ciclo de vida](../tests/sdk_suite/thread_lifecycle/root_thread.c).

## 7. API de endpoints IPC

Um endpoint combina clientes e receptores em espera na ordem FIFO. Na
entrega, o servidor herda a maior prioridade (o **menor** número) até a
resposta. Projete o servidor para um pedido por vez e evite ciclos de chamadas.

### `ulmk_ep_create`

```c
ulmk_ep_t ulmk_ep_create(void);
int ulmk_ep_grant(ulmk_ep_t ep, ulmk_tid_t target);
int ulmk_ep_destroy(ulmk_ep_t ep);
```

Crie o endpoint antes do servidor; falha de alocação retorna `ULMK_EP_INVALID`.
`ulmk_ep_grant` atualmente valida endpoint e alvo, mas não impõe uma lista
de chamadores autorizados. Destruir o endpoint acorda remetentes e receptores
enfileirados com `ULMK_EINVAL`. Conclua separadamente os pedidos já aceitos.

### `ulmk_ep_call`

```c
int ulmk_ep_call(ulmk_ep_t ep, ulmk_msg_t *msg);
int ulmk_ep_call_timeout(ulmk_ep_t ep, ulmk_msg_t *msg, uint32_t timeout_ms);
```

Ambas bloqueiam até a resposta, que substitui `*msg`. `ULMK_OK` significa
sucesso do transporte; interprete o status do serviço conforme o protocolo.
Use prazo positivo na variante com timeout e `call` simples para esperar
sem prazo. `ULMK_ETIMEOUT` encerra a espera, **não** necessariamente a
operação. O servidor pode já ter agido. Veja [IPC com prazo](../tests/sdk_suite/ipc_timeout/root_thread.c).

### `ulmk_ep_recv`

```c
int ulmk_ep_recv(ulmk_ep_t ep, ulmk_msg_t *msg, ulmk_tid_t *sender);
int ulmk_ep_reply(ulmk_tid_t sender, const ulmk_msg_t *reply);
int ulmk_ep_reply_recv(ulmk_ep_t ep, ulmk_tid_t sender,
		       const ulmk_msg_t *reply, ulmk_msg_t *next,
		       ulmk_tid_t *next_sender);
```

A recepção bloqueia até chegar uma chamada. Responda uma vez ao `sender`
recebido, inclusive em caso de erro de protocolo. `reply_recv` combina a
resposta e a próxima recepção numa syscall; `ULMK_TID_INVALID` pula a
resposta. Use chamadas separadas se precisar verificar a resposta isoladamente.

### `ulmk_ep_recv_or_notif`

```c
int ulmk_ep_recv_or_notif(ulmk_ep_t ep, ulmk_notif_t notif, uint32_t mask,
			  ulmk_msg_t *msg, ulmk_tid_t *sender,
			  uint32_t *notif_bits);
```

Espera por um dos dois eventos. Bits pendentes que atendem à máscara têm
precedência sobre uma chamada enfileirada. As saídas podem ser `NULL`;
mantenha `sender` e `notif_bits` para distinguir os [dois casos de sucesso](../tests/sdk_suite/recv_or_notif_race/root_thread.c):

| Retorno | Saídas | Ação |
|---|---|---|
| `0` | Remetente válido, bits zerados | Trate `msg` e responda |
| `1` | Remetente inválido, bits não nulos | Trate os bits; não responda |

Trate qualquer outra combinação como falha.

## 8. API de notificações

```c
ulmk_notif_t ulmk_notif_create(void);
int ulmk_notif_signal(ulmk_notif_t notif, uint32_t bits);
uint32_t ulmk_notif_poll(ulmk_notif_t notif, uint32_t mask);
int ulmk_notif_wait(ulmk_notif_t notif, uint32_t mask, uint32_t *bits);
int ulmk_notif_wait_timeout(ulmk_notif_t notif, uint32_t mask,
			    uint32_t *bits, uint32_t timeout_ms);
int ulmk_notif_destroy(ulmk_notif_t notif);
```

Uma notificação guarda 32 flags pendentes e admite **uma única thread em
espera** por vez, inclusive na espera combinada. Não é difusão nem contador:
sinalizar duas vezes o mesmo bit antes do consumo mantém um único bit ativo.

- Criar retorna `ULMK_NOTIF_INVALID` se a alocação falhar. Sinalizar combina
  os bits por OU e acorda a thread se algum corresponder à máscara.
- `poll` devolve e limpa os bits correspondentes imediatamente ou retorna zero.
  `wait` bloqueia se necessário e escreve os bits consumidos em `*bits`.
  Forneça máscara não nula e saída válida. Os demais bits ficam pendentes.
- Uma [espera com prazo](../tests/sdk_suite/notif_timeout/root_thread.c) pode
  retornar `ULMK_ETIMEOUT`. Destruir acorda quem espera com `ULMK_EINVAL`.
  Não destrua uma notificação ainda vinculada a uma fonte de hardware.

## 9. API de memória

### Áreas e programação sob demanda

Uma área dinâmica descreve `[base, base + size)` para uma thread. Peça
`ULMK_PERM_READ` sozinho ou com `ULMK_PERM_WRITE`. Áreas só de escrita ou
executáveis são rejeitadas. O mapeamento autoriza o acesso; o hardware pode
carregar a janela só no primeiro uso. Acesso fora das faixas permitidas pode
causar falha. Dados estáticos de usuário podem ser compartilhados; nem toda
global é privada da thread.

**Limitação do alvo:** o QEMU TriCore com quatro DPRs fixa uma área física
por thread e compartilha uma janela estática de RAM para pilhas e heap.
Ele exercita reservas e grants, mas não demonstra isolamento físico do heap.
Valide essa propriedade num alvo com mapeamentos privados.

### `ulmk_malloc` / `ulmk_free`

```c
void *ulmk_malloc(size_t size);
void *ulmk_heap_map(size_t size, uint32_t perms);
int ulmk_free(void *ptr);
```

`ulmk_malloc` pede uma área anônima de leitura e escrita. O [alocador do SDK](../components/ulmk_heap/heap.c)
arredonda o tamanho para a granularidade de proteção e tenta posições alinhadas
em `USER_HEAP` pelo método *next fit*. O cursor é uma sugestão, não uma reserva.
São necessários `ULMK_CAP_HEAP` e o ID do banco. Tamanho zero, banco ausente,
permissões insuficientes, esgotamento ou falta de faixa contígua retornam
`NULL`. A fragmentação pode aumentar a busca; aloque fora de caminhos críticos.

Passe a base original a `ulmk_free`, que desfaz o mapeamento e revoga os
grants derivados. A morte da thread, por outro lado, remove as referências
dela; um grant sobrevivente pode manter o bloco vivo. Após a última referência
e as invalidações remotas, a faixa é zerada antes do reúso. Veja os [casos de heap](../tests/sdk_suite/mem_heap/root_thread.c).

### `ulmk_mem_map_resource` / `ulmk_mem_map`

```c
void *ulmk_mem_map_resource(uint32_t id, uint32_t perms);
void *ulmk_mem_map(void *hint, size_t size, uint32_t perms, uint32_t flags);
```

Prefira a função por ID para um recurso inteiro. Ambas retornam a base ou
`NULL`. Escolha exatamente um flag. Mapeamentos físicos exigem catálogo,
ID delegado e operação compatível com o tipo. Um pedido por endereço precisa
de base e tamanho alinhados e deve caber em **um único** recurso.

| Flag | Entradas e restrições |
|---|---|
| `ULMK_MMAP_RESOURCE` | ID em `hint`, tamanho 0; a função por ID usa essa forma. O tipo determina as verificações abaixo. |
| `ULMK_MMAP_PERIPH` | Endereço físico de MMIO e tamanho; `DRIVER` e `ULMK_CAP_MAP_PERIPH` |
| `ULMK_MMAP_SHARED` | Endereço e tamanho de memória física, como SDRAM; `ULMK_CAP_MAP_SHARED` |
| `ULMK_MMAP_ANON` | A função C ignora `hint` e chama `ulmk_heap_map`. Só este modo pode reservar `USER_HEAP`. |

### `ulmk_mem_unmap`

```c
int ulmk_mem_unmap(void *addr, size_t size);
int ulmk_mem_grant(void *addr, size_t size, ulmk_tid_t target, uint32_t perms);
int ulmk_mem_revoke(void *addr, ulmk_tid_t target);
```

Use a base exata e passe o tamanho da área. **Nem unmap nem grant selecionam
subfaixas**: ambos operam sobre a área inteira identificada pela base.
O grant cria outro mapeamento com a interseção das permissões pedidas e as
da origem. Quem recebe um bloco de heap não precisa de permissão para alocar.
Num grant físico, o alvo já deve ter ID, operação e privilégio exigidos.

A revogação remove a área derivada no alvo e todos os grants abaixo dela.
Não retira um ID de recurso independente. `unmap` remove a área do chamador
e suas derivadas. Espere `ULMK_ESRCH` para alvo ausente, `ULMK_EPERM` para
grant sem autorização ou mapeamento sem relação, `ULMK_EINVAL` para argumento
inválido ou área ausente no alvo ao revogar. Veja a [revogação em cascata](../tests/sdk_suite/mem_revoke/root_thread.c).

### Manutenção da cache de dados

```c
int ulmk_dcache_clean(const void *addr, size_t size);
int ulmk_dcache_invalidate(const void *addr, size_t size);
int ulmk_dcache_clean_invalidate(const void *addr, size_t size);
```

Exigem `DRIVER`; alvos sem suporte retornam `ULMK_ENOTSUP`. `clean` grava
linhas modificadas na memória, `invalidate` descarta cópias em cache e a
terceira função combina ambas. `clean(addr, 0)` pede limpeza da cache toda.
Siga as regras de posse de buffers DMA do alvo; grant não garante coerência.

## 10. API de IRQs

### `ulmk_irq_bind`

```c
int ulmk_irq_bind(uint8_t srpn, ulmk_notif_t notif, uint32_t bit);
int ulmk_irq_bind_hw(uint8_t srpn, ulmk_notif_t notif, uint32_t bit,
		     uintptr_t src_reg);
int ulmk_irq_enable(uint8_t srpn);
int ulmk_irq_disable(uint8_t srpn);
int ulmk_irq_ack(uint8_t srpn);
```

Use `DRIVER` com `ULMK_CAP_IRQ`. A vinculação exige ambos; atualmente
enable/disable/ack verificam `DRIVER` e a existência do vínculo. Use o número
de fonte da placa (1–255) e um **índice de bit** (0–31), não uma máscara.
`_hw` exige também o endereço fixo não nulo do registrador da fonte.
Vínculos duplicados ou inválidos retornam `ULMK_EINVAL`; o limite é
`ULMK_CONFIG_MAX_IRQ_BINDINGS` (`ULMK_ENOSPC`).

Vincule, habilite e espere por `1u << bit` na thread de serviço. A entrega
mascara a fonte. Atenda o dispositivo e limpe a condição **antes** de
`ulmk_irq_ack` reabrir a entrega. Desabilitar não libera o vínculo.

### `ulmk_irq_attach` / `ulmk_irq_attach_hw`

```c
typedef bool (*ulmk_irq_attach_fn_t)(void *data);
ulmk_notif_t ulmk_irq_attach(uint8_t srpn, ulmk_irq_attach_fn_t fn, void *data);
ulmk_notif_t ulmk_irq_attach_hw(uint8_t srpn, ulmk_irq_attach_fn_t fn,
			       void *data, uintptr_t src_reg);
int ulmk_irq_detach(uint8_t srpn);
```

Somente para drivers de confiança. As três exigem `DRIVER`, `ULMK_CAP_IRQ`
e `ULMK_CONFIG_IRQ_ATTACH=1` (sem a opção, `ULMK_ENOTSUP` para chamadores
autorizados). `attach` conflita com vínculos existentes. Verifique **ambas**
as formas de falha: `n == ULMK_NOTIF_INVALID` ou
`((int32_t)n < 0 && (int32_t)n >= -16)`.

Habilite a fonte e aguarde o bit 0 da notificação retornada. `fn(data)`
executa em contexto privilegiado de interrupção: mantenha os dados válidos;
nada de syscalls, bloqueio, laços, logs, rotinas do fabricante ou manutenção
de cache. Retorne `true` para reconhecimento e notificação, `false` se o
callback já rearmou a fonte e não for preciso acordar a thread. `detach`
desabilita o callback e destrói a notificação associada; não remove vínculos
comuns. Veja o [exemplo de attach](../tests/sdk_suite/irq_attach/root_thread.c).

## 11. Tempo e temporizador da placa

```c
int ulmk_sleep_ms(uint32_t ms);
int ulmk_sleep_cancel(ulmk_tid_t tid);
void ulmk_tick_start(void);
```

`ulmk_sleep_ms(0)` aguarda o próximo tick. Um prazo positivo é arredondado
para cima em ticks, mais um porque o primeiro pode ser parcial. A 1 kHz,
1 ms vence no segundo tick e o máximo é 258047 ms. Um pedido maior retorna
`ULMK_EINVAL`. Estar pronta não garante execução imediata.

`DRIVER` pode cancelar o sono (`ULMK_ESRCH` para alvo ausente, `ULMK_EINVAL`
se não estiver dormindo). A thread acordada recebe `ULMK_ECANCELED`. Iniciar
o tick exige `DRIVER` e costuma caber aos serviços de placa. Esperas de IPC
e notificações usam a mesma fonte de tempo sem o tick adicional de `sleep`.
Use prazos positivos; zero não é uma convenção portátil de consulta imediata.

**Exemplo de placa:** o [temporizador do QEMU TC3xx](../boards/qemu_tc3xx/board_timer.c)
arredonda `board_timer_sleep_us` para milissegundos. Nem essa função nem
o console da placa são syscalls do microkernel.

## 12. Tabela de syscalls

[`syscall_nr.h`](../include/ulmk/syscall_nr.h) define a ABI de numeração
esparsa. Leia cada linha da esquerda para a direita, um símbolo por número
consecutivo. Use as funções C, não números fixos. `ULMK_SYS_MAX` (128) é
o limite exclusivo.

| Número | Sufixo após `ULMK_SYS_` |
|---|---|
| 1–3 | `MMAP`, `MUNMAP`, `MEM_GRANT` |
| 4–6 | `DCACHE_CLEAN`, `DCACHE_INVALIDATE`, `DCACHE_CLEAN_INV` |
| 7–8 | Retirados |
| 9 | `MEM_REVOKE` |
| 10–15 | `YIELD`, `EXIT`, `SLEEP`, `SLEEP_CANCEL`, `EP_CALL_TIMEOUT`, `TICK_START` |
| 20–22 | `THREAD_SELF`, `CPU_ID`, `WCET_BIND` |
| 30–33 | `EP_CREATE`, `EP_CALL`, `EP_RECV`, `EP_REPLY` |
| 34–37 | `EP_REPLY_RECV`, `EP_GRANT`, `EP_RECV_OR_NOTIF`, `EP_DESTROY` |
| 40–45 | `NOTIF_CREATE`, `NOTIF_SIGNAL`, `NOTIF_WAIT`, `NOTIF_POLL`, `NOTIF_DESTROY`, `NOTIF_WAIT_TIMEOUT` |
| 60–63 | `IRQ_BIND`, `IRQ_ENABLE`, `IRQ_DISABLE`, `IRQ_ACK` |
| 64–67 | `IRQ_BIND_HW`, `IRQ_ATTACH`, `IRQ_ATTACH_HW`, `IRQ_DETACH` |
| 70–75 | `THREAD_SPAWN`, `THREAD_KILL`, `THREAD_SUSPEND`, `THREAD_RESUME`, `THREAD_SET_PRIO`, `THREAD_GET_PRIO` |
| 80–82 | `PROC_CREATE`, `PROC_DESTROY`, `PROC_ADD_REGION` (reservados) |
| 83 | `PROC_GRANT_CAP` |
| 84 | `PROC_GRANT_IRQ` (reservado) |

O `MMAP` anônimo bruto recebe base e tamanho alinhados escolhidos pelo SDK,
diferentemente do `hint` da função C pública. As convenções de registradores
ficam na [documentação de portabilidade](pt-BR/porting/index.md).

## 13. Delegação de capabilities

```c
int ulmk_cap_grant(ulmk_tid_t target, uint32_t caps);
```

O chamador precisa de `DRIVER`, `ULMK_CAP_GRANT_CAP` e todos os flags pedidos.
Um bit desconhecido ou indisponível retorna `ULMK_EPERM` sem concessão parcial;
um alvo ausente retorna `ULMK_ESRCH`. O sucesso só adiciona flags. Não eleva
privilégio, adiciona IDs nem cria mapeamentos. Defina os direitos necessários
desde a primeira instrução **antes da criação**, sem depender de chamada posterior.

## 14. Entrada de boot

```c
void ulmk_root_thread(const ulmk_boot_info_t *info);
```

Forneça exatamente uma definição forte. A raiz é a primeira thread da
aplicação e executa como `DRIVER` com todos os flags de operação. Trate
`info` como emprestado só para a inicialização; copie os valores necessários
para memória persistente antes de iniciar as filhas. Inicie os serviços
em ordem de dependência. Nunca retorne: chame `ulmk_thread_exit()` ao
terminar ou continue atendendo requisições.

Próximos passos: siga o [exemplo de raiz](../components/hello_world/src/root_thread.c),
[desenvolva uma aplicação](application_development_guide.pt-BR.md) ou consulte
o [guia do desenvolvedor](pt-BR/developer-guide/index.md) para detalhes internos.
