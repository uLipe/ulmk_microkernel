# Gerenciador de dispositivos: E/S por nome e protocolo dos adaptadores

[![Read this documentation in English](assets/icons/en.svg)](device_manager_spec.md)

[Referência](pt-BR/reference/index.md) · [Manual de aplicações](application_development_guide.pt-BR.md) · [API C pública](api_spec.pt-BR.md)

Use `<ulmk_device.h>` quando a aplicação precisar conhecer o dispositivo
pelo nome, sem depender do controlador ou do driver. Abrir `/dev/input0`
resolve o nome e contata o dispositivo. Cada leitura posterior custa uma
chamada síncrona ao adaptador, além do IPC que o próprio adaptador fizer.
Não há sistema de arquivos, posição de leitura ou descritor de arquivo do kernel.

## 1. Responsabilidades

| Participante | Responsabilidade |
|---|---|
| [`ulmk_device_manager`](../components/ulmk_device_manager/) | Registro de nomes, cliente genérico e laço servidor em espaço de usuário. Não define operações de produto. |
| `ulmk_apps/ulmk_device_classes` | IDs de classe, números de requisição, formatos de dados e funções C tipadas. |
| Adaptador da placa | Uma thread e um endpoint por instância. Traduz operações de classe em chamadas ao serviço de hardware. |
| Aplicação | Abre o nome, verifica o resultado, usa a classe acordada e fecha o handle. Dispensa o cabeçalho do controlador e a capability de MMIO. |

## 2. Modelo de execução

1. Na thread raiz, inicie o gerenciador, os serviços de hardware e os
   adaptadores em ordem de dependência. Publique cada adaptador já pronto.
2. `ulmk_open` consulta o registro para obter endpoint, TID do servidor,
   classe e instância. Em seguida envia `OPEN` ao endpoint. As duas
   etapas precisam ter sucesso.
3. O [cliente](../components/ulmk_device_manager/src/client.c) chama esse
   endpoint diretamente nas operações seguintes, inclusive `CLOSE`.
   Até `submit` e `wait` são IPC síncrono; cada classe define quando o
   trabalho termina. Um callback bloqueado atrasa o próximo pedido ao dispositivo.
4. Remover o nome impede novas consultas. Isso **não** fecha os handles
   dos outros clientes nem para o servidor. Coordene a conclusão das operações
   e o fechamento antes de destruir o endpoint ou encerrar o adaptador.

## 3. API genérica (`ulmk_device.h`)

### Tipos

O [cabeçalho público](../components/ulmk_device_manager/include/ulmk_device.h)
define `ulmk_dev_t`: `ep`, `server`, `class` (`uint16_t`), `instance` e
`flags` (`uint8_t`), `grant_addr` e `grant_size`. Os dois últimos guardam
a faixa compartilhada em cache. Mantenha um handle por cliente, serialize o
acesso e não copie um handle aberto nem edite o cache. `ULMK_DEV_CLASS_NONE`
vale 0; `ULMK_DEV_CLASS_ECHO` (0xFE) serve para testes.

### Gerenciador

```c
int ulmk_dev_manager_init(void);
int ulmk_dev_register(const char *path, ulmk_ep_t ep, ulmk_tid_t server,
		      uint16_t class, uint8_t instance);
int ulmk_dev_unregister(const char *path);
```

Inicialize uma vez pela raiz. Se já estiver pronto, o gerenciador volta a
retornar `ULMK_OK`; falha de alocação retorna `ULMK_ENOMEM`. Se a criação
da thread falhar, o gerenciador libera o endpoint e invalida o handle para
que a raiz possa tentar novamente. Se a própria liberação falhar, a
inicialização retorna esse erro. Informe o
**TID real do adaptador**: ele recebe os grants de memória e não é
necessariamente o TID do driver de hardware.

O [registro](../components/ulmk_device_manager/src/registry.c) aceita
`ULMK_DEV_MAX` (16) entradas. Compara os nomes byte a byte, sem normalização.
O nome começa com `/` e ocupa **2 a 19 bytes antes do NUL**, contando a barra.
O terminador precisa caber nos 20 bytes da mensagem, embora
`ULMK_DEV_PATH_MAX` reserve 21 bytes. Caminho inválido, nome duplicado ou
endpoint inválido retornam `ULMK_EINVAL`; tabela cheia, `ULMK_ENOSPC`.
Consultar ou remover um nome ausente retorna `ULMK_ESRCH`.

Serialize os registros: o cliente envia `PATH` com o nome na mensagem e
depois `REGISTER` com os quatro atributos. O gerenciador guarda um único
caminho pendente e verifica o remetente. Outro registro entre as chamadas
pode substituir esse caminho.
Só o remetente correspondente consome o caminho, mesmo se a inserção falhar.

Os rótulos do registro são locais ao endpoint do gerenciador. As respostas
têm rótulo zero e status com sinal em `words[0]`. O nome usa a mesma
codificação dos dados inline, com o byte menos significativo primeiro.

| Rótulo do registro | Requisição | Resposta de sucesso após o status |
|---|---|---|
| `PATH` (4) | Nome em `words[1..5]` | — |
| `REGISTER` (1) | Endpoint, TID, classe e instância em `words[0..3]` | — |
| `LOOKUP` (3) | Nome em `words[1..5]` | Endpoint, TID, classe e instância em `words[1..4]` |
| `UNREGISTER` (2) | Nome em `words[1..5]` | — |

### Cliente

```c
int ulmk_open(const char *path, ulmk_dev_t *dev);
int ulmk_close(ulmk_dev_t *dev);
int ulmk_read(ulmk_dev_t *dev, void *buf, size_t len);
int ulmk_write(ulmk_dev_t *dev, const void *buf, size_t len);
int ulmk_ioctl(ulmk_dev_t *dev, uint32_t req, uint32_t *args, uint32_t nargs);
int ulmk_dev_info(ulmk_dev_t *dev, uint32_t *out, uint32_t nout);
int ulmk_dev_submit(ulmk_dev_t *dev, const void *buf, size_t len);
int ulmk_dev_wait(ulmk_dev_t *dev, void *buf, size_t len);
```

Verifique os [erros negativos](api_spec.pt-BR.md#3-códigos-de-erro) antes de
interpretar o resultado. Falhas de IPC chegam diretamente ao cliente.
Quando o transporte funciona:

| Operação | Resultado e unidade |
|---|---|
| `open`, `close` | `ULMK_OK` em caso de sucesso. Fechar invalida o handle local mesmo se a chamada ao servidor falhar. Fechar de novo retorna `ULMK_EINVAL`. |
| `read`, `wait` | Número de bytes recebidos, possivelmente menor que o pedido. O contador tem 16 bits; divida leituras maiores. |
| `write`, `submit` | Resultado do adaptador, não necessariamente uma contagem. O exemplo de eco retorna `ULMK_OK` na escrita. |
| `dev_info` | `ULMK_OK` e até cinco valores `uint32_t`. Forneça `out` e uma quantidade positiva de palavras. |
| `ioctl` | Primeira palavra da resposta como `int`. Até cinco palavras de entrada/saída; reserve espaço para o status em `args[0]`. |

Com handle aberto, `read` e `write` de tamanho zero retornam 0 sem IPC.
Em `submit` e `wait`, `(NULL, 0)` envia uma requisição sem dados.
Por compatibilidade, `wait` também trata um buffer nulo com tamanho positivo
como pedido sem dados. Use `(NULL, 0)` para indicar essa intenção.

Por exemplo, depois de registrar o [dispositivo de eco do SDK](../tests/sdk_suite/device_manager/root_thread.c),
o ioctl de ping devolve um valor na segunda palavra:

```c
#include <ulmk_device.h>

static int echo_ping(void)
{
	ulmk_dev_t dev;
	uint32_t args[2] = { 0 };
	int rc;
	int close_rc;

	rc = ulmk_open("/dev/echo0", &dev);
	if (rc != ULMK_OK) {
		return rc;
	}
	rc = ulmk_ioctl(&dev, ULMK_DEV_REQ_IOCTL + 1u, args, 2u);
	close_rc = ulmk_close(&dev);
	if (rc != ULMK_OK) {
		return rc;
	}
	return args[1] == 0xA5A5u ? close_rc : ULMK_EINVAL;
}
```

### Laço servidor

```c
void ulmk_dev_serve(ulmk_ep_t ep, const struct ulmk_dev_ops *ops, void *ctx);
```

Com `ep` e `ops` válidos, o [laço servidor](../components/ulmk_device_manager/src/serve.c)
recebe o pedido, invoca um callback com `ctx` como primeiro argumento e
responde. A ausência de callback resulta em `ULMK_ENOTSUP`, inclusive para
`open` e `close`. Implemente ambos mesmo que só retornem sucesso. `read` e
`write` recebem também `flags` (`ULMK_DEV_F_INLINE` ou zero); `submit` e
`wait` não. Não guarde o ponteiro do buffer inline temporário após o retorno.

No registro e no adaptador, `recv` e `reply` ficam nos laços de transporte.
O despacho reutiliza a mensagem recebida para responder. Só `ioctl` preserva
as palavras de entrada para atualização no próprio buffer. Em `read` e `wait`,
o adaptador deve retornar a quantidade de bytes produzidos, no máximo `len`.

### Formato das mensagens

Os rótulos `ULMK_DEV_REQ_` são `OPEN` 1, `CLOSE` 2, `READ` 3, `WRITE` 4,
`INFO` 5, `SUBMIT` 6 e `WAIT` 7. Para as quatro operações com buffer:

| Transferência | Requisição | Resposta de sucesso |
|---|---|---|
| 1 a 20 bytes (`ULMK_DEV_INLINE_BYTES`) | Ative `ULMK_DEV_REQ_F_INLINE` em `label`; `words[0]` = tamanho. Em write/submit, os bytes começam em `words[1]`, do menos significativo para o mais significativo. | Read/wait: `words[0]` = contagem OU `(ULMK_DEV_F_INLINE << 16)`, bytes em `words[1..5]`. Write/submit: só o resultado. |
| Mais de 20 bytes | Deixe o flag do rótulo desligado; `words[0]` = endereço, `words[1]` = tamanho em bytes. | Contagem ou resultado em `words[0]`; dados no buffer compartilhado. |

Um endereço pode ter o bit 16 ativo. Decodifique a **requisição** com
`label & ~ULMK_DEV_REQ_F_INLINE`, nunca pelo endereço. Reserve o bit 31
dos rótulos de classe. `INFO` envia `nout` na palavra 0; a resposta começa
pelo status seguido dos dados. Os ioctls de classe começam em
`ULMK_DEV_REQ_IOCTL` (0x40). O cliente zera as palavras não usadas; o
callback recebe **seis** palavras, não o `nargs` do chamador. Em caso de
sucesso, escreva o retorno pretendido em `args[0]` e preencha as saídas.
Um erro do callback substitui a palavra 0.

Em `READ`/`WAIT`, o cliente verifica primeiro os erros com sinal de −16 a −1.
Nos demais casos, usa os 16 bits inferiores como contagem. Copia dados
inline para pedidos curtos mesmo se faltar o flag na resposta, ou para
pedidos maiores quando a resposta trouxer o flag. Nesses casos, limita a
cópia e o retorno ao menor valor entre o tamanho pedido e 20. Para grants
sem flag na resposta, retorna os 16 bits inferiores sem esse limite.
As outras operações usam a palavra de status inteira.

### Buffers compartilhados

Para transferências grandes, use a base de um mapeamento dedicado de
leitura e escrita. O cliente pede um [grant](api_spec.pt-BR.md#9-api-de-memória)
de leitura e escrita mesmo para escrever. O grant cobre **a área inteira**,
não apenas `len`. O handle reutiliza a faixa em cache em pedidos contidos
nela e tenta revogar o grant na troca ou no fechamento. Conclua o trabalho
pendente, feche e só então libere o bloco.

O cliente atual também prossegue sem guardar o grant se receber
`ULMK_EPERM`, para memória já visível aos dois lados. Isso não torna
acessível uma pilha privada ou um ponteiro interno. Um endereço dentro
dos dados enviados, como o de um framebuffer, também precisa de permissão
de acesso própria.

## 4. Contratos de classe

São convenções de `ulmk_apps/ulmk_device_classes/include/`, não dispositivos
presentes em toda placa. O mesmo número de requisição pode ter diferentes
significados conforme a classe.

| Cabeçalho | Exemplo de nome | Contrato |
|---|---|---|
| `ulmk_device_display.h` | `/dev/disp0` | Geometria por `INFO`, `GET_FB` e `ON` por ioctl, apresentação por escrita |
| `ulmk_device_input.h` | `/dev/input0` | Leitura de `struct ulmk_input_event` |
| `ulmk_device_can.h` | `/dev/can0` | Envio e recepção de `struct ulmk_can_frame` |
| `ulmk_device_pwm.h` | `/dev/pwm0` | Configuração do canal, ajuste do ciclo de trabalho e habilitação por ioctl |
| `ulmk_device_adc.h` | `/dev/adc0` | Configuração e seleção do canal, leitura de amostra |
| `ulmk_device_gpio.h` | `/dev/gpio0` | Configuração e consulta por ioctl, alteração por escrita |

## 5. Adaptador de placa

Mantenha o estado por instância em memória persistente de usuário. Na raiz,
inicie o driver, crie o endpoint do adaptador, crie a thread servidora e
verifique cada resultado antes de registrar. Não inicialize um driver ao
atender um cliente bloqueado. O adaptador chama o **cliente IPC** do
driver; só o servidor de hardware acessa registradores.

Uma entrada típica recebe a instância por `arg` e usa callbacks declarados
pelo adaptador:

```c
static const struct ulmk_dev_ops ops = {
	.open = dm_open,
	.close = dm_close,
	.read = dm_read,
	.ioctl = dm_ioctl,
};

static void dm_server(void *arg)
{
	struct dm_instance *inst = arg;

	ulmk_dev_serve(inst->ep, &ops, inst);
	ulmk_thread_exit();
}
```

Os BSPs TC275 Lite e Witte Linum não registram mais hardware neste componente.
Inicie os drivers nativos na thread raiz e use seus clientes IPC.
O teste independente do SDK usa `ulmk_dev_serve` no eco.
Os servidores de display e input implementam o protocolo de forma independente.

## 6. Habilitação no build

Declare `REQUIRES ulmk_device_manager` no componente consumidor. Adicione
`ulmk_device_classes` para usar as funções externas. Habilite as dependências
com o componente raiz. O [manifesto do gerenciador](../components/ulmk_device_manager/CMakeLists.txt)
usa `OFF` por padrão no build a partir dos fontes. O [empacotamento do SDK](../tools/sdk_build.sh)
habilita o componente e distribui `include/component/ulmk_device_manager/ulmk_device.h`
e `lib/libulmk_comp_ulmk_device_manager_<tag>.a`. Adicione o diretório de
inclusão e coloque a biblioteca no grupo de linkedição do SDK. Forneça os
cabeçalhos de classe separadamente. O [Makefile do caso do SDK](../tests/sdk_suite/device_manager/Makefile)
vincula o componente empacotado e usa cabeçalhos de classe de teste quando
falta a árvore de aplicações. Os [testes unitários](../tests/device_manager_unit/)
exercitam os dois laços servidores com IPC simulado e vetores de mensagens
independentes.

## 7. Próximos passos

[Integre o componente à aplicação](application_development_guide.pt-BR.md),
[consulte o empacotamento de componentes](component_spec.pt-BR.md) ou
[porte um serviço de placa](pt-BR/porting/index.md).
