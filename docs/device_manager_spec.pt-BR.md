# Gerenciador de dispositivos: descoberta, clientes PURE e servidores personalizados

[![Read this documentation in English](assets/icons/en.svg)](device_manager_spec.md)

<!-- doc:reference -->

[Referência](pt-BR/reference/index.md) · [Manual de aplicações](application_development_guide.pt-BR.md) · [API C pública](api_spec.pt-BR.md)

Use `<ulmk_device.h>` para abrir um dispositivo pelo nome. Um caminho como
`/dev/can0` identifica um dispositivo lógico da imagem, não um arquivo nem
um descritor do kernel. Para um dispositivo PURE, a abertura é uma consulta
local. O cliente tipado envia as operações diretamente ao servidor do controlador.

## 1. Responsabilidades

| Participante | Responsabilidade |
|---|---|
| `../ulmk_userspace_drivers/` | Um único componente externo. `manager/` cuida da descoberta e `include/ulmk_device.h` declara a API. O gerenciador é obrigatório no componente, não no kernel. |
| BSP | Descreve dispositivos no DTS e fornece os vínculos e backends de hardware. Um servidor por controlador realiza o acesso ao hardware. |
| Aplicação | Seleciona o perfil da imagem, inicia o gerenciador pela raiz e abre uma referência por consumidor. |

## 2. Modelo de execução

```c
int ulmk_device_manager_init(const ulmk_boot_info_t *info);
int ulmk_device_open(const char *path, ulmk_dev_t *dev);
int ulmk_device_close(ulmk_dev_t *dev);
```

1. Chame `ulmk_device_manager_init(info)` uma vez na thread raiz. Confira
   `ULMK_OK` antes de iniciar os consumidores. A raiz inicia os serviços
   selecionados em ordem de dependência. Não reinicie esses controladores à mão.
2. O registro é estático após a inicialização. Cada consumidor declara seu
   `ulmk_dev_t dev` e verifica o retorno de `ulmk_device_open(path, &dev)`
   antes do uso. Abrir um dispositivo PURE não faz IPC, não inicia hardware
   nem concede permissões adicionais.
3. Use o cabeçalho da classe correspondente. O cliente tipado fala com o
   endpoint real em `dev`, sem passar o pedido pelo gerenciador ou por um
   adaptador. Confira o resultado da operação separadamente do da abertura.
4. Ao terminar, verifique `ulmk_device_close(&dev)`. Nunca envie `OPEN` ou
   `CLOSE` genéricos a endpoints PURE: os mesmos números podem designar
   operações de hardware nesses protocolos.

`manager/bootstrap.c` publica o registro após a partida dos serviços
obrigatórios. Não repita uma partida parcial. Abrir um caminho indisponível
retorna `ULMK_ESRCH`. Para um nó marcado com `ulmk,custom`, a mesma API de
abertura e fechamento envia `OPEN` e `CLOSE` genéricos ao dispositivo.
As operações genéricas de dados e controle não se aplicam a referências PURE.

## 3. Protocolo genérico opcional para servidores personalizados

### Tipos

O cabeçalho público `include/ulmk_device.h` de `ulmk_userspace_drivers`
define `ulmk_dev_t`: `ep`, `server`, `class` (`uint16_t`), `instance` e
`flags` (`uint8_t`), `grant_addr` e `grant_size`. Os dois últimos guardam
a faixa compartilhada em cache. Mantenha um handle por cliente, serialize o
acesso e não copie um handle aberto nem edite o cache. `ULMK_DEV_CLASS_NONE`
vale 0; `ULMK_DEV_CLASS_ECHO` (0xFE) serve para testes.

### Registro dinâmico (apenas para compatibilidade)

As chamadas a seguir pertencem ao protocolo legado de servidores personalizados.
Não fazem parte da inicialização estática acima. `ulmk_open` consulta o registro
por IPC e envia `OPEN` ao endpoint recebido. `ulmk_close` envia `CLOSE`.
Remover o nome não fecha as referências existentes.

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
inicialização retorna esse erro. Informe o **TID real do servidor**:
ele recebe os grants de memória.

O registro dinâmico em `manager/registry.c` aceita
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

Com `ep` e `ops` válidos, o laço servidor em `manager/serve.c`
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

## 4. Cabeçalhos das classes

Em `../ulmk_userspace_drivers/include/ulmk/`, consulte `adc.h`, `can.h`,
`screen.h`, `input.h`, `gpio.h`, `pwm.h`, `uart.h`, `i2c.h` e `spi.h`.
Por exemplo, inclua `<ulmk/can.h>` para CAN. As nove classes fornecem cliente,
codec e servidor em `classes/<classe>/`. O BSP associa cada instância às
operações de hardware; o gerenciador não participa da transferência.

A existência de um cabeçalho não garante que a placa implemente a classe
ou que um caminho específico exista na imagem.

## 5. Servidor personalizado

Mantenha o estado por instância em memória persistente de usuário. O próprio
servidor da instância pode executar `ulmk_dev_serve()` com seus callbacks.
Não interponha esse laço entre um cliente PURE e seu servidor. Exemplo parcial:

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

O [exemplo do SDK](../tests/sdk_suite/device_manager/root_thread.c) exercita
o protocolo genérico com dispositivos simulados. Não comprova o suporte a
classes PURE nem valida hardware físico.

## 6. Habilitação no build

Mantenha `../ulmk_userspace_drivers` ao lado de `ulmk`. O padrão
`ULMK_EXTERNAL_COMPONENTS=ulmk_assymetric;ulmk_userspace_drivers` permite
a descoberta, sem ativar o componente. Adicione `REQUIRES ulmk_userspace_drivers`
em `ulmk_component_register()` e defina `ULMK_DEVICES_<nome_componente>`
para a imagem consumidora. Para o componente `board_can_loopback`:

```cmake
set_property(GLOBAL PROPERTY ULMK_DEVICES_board_can_loopback can0)
```

`can0` seleciona um nó lógico de `/ulmk-devices` no DTS da placa, com
`compatible = "ulmk,can"` para CAN. Em execução, use o caminho declarado
nesse nó. O perfil e o DTS determinam os dispositivos e suas dependências.
Exportar um recurso físico MMIO não inicia um servidor, e desabilitar um
dispositivo lógico não revoga por si só um recurso exportado.

Compare o [caso do SDK](../tests/sdk_suite/device_manager/Makefile) com
os [testes unitários](../tests/device_manager_unit/) do protocolo genérico.
Para o empacotamento, veja a [compilação do SDK](build_system_spec.pt-BR.md).

## 7. Próximos passos

[Integre o componente à aplicação](application_development_guide.pt-BR.md),
[consulte o empacotamento de componentes](component_spec.pt-BR.md) ou
[porte um serviço de placa](pt-BR/porting/index.md).
