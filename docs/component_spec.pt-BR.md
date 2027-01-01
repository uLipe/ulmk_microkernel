# Componentes: como empacotar uma aplicação ou um serviço

[![Read this documentation in English](assets/icons/en.svg)](component_spec.md)

<!-- doc:reference -->

Um componente é uma unidade de código de usuário que pode ser selecionada
na compilação. Habilitá-lo gera uma biblioteca estática. Isso **não** cria
threads, inicia serviços nem concede acesso ao hardware. A thread raiz decide
o que executar, em que ordem e com quais permissões.

[Índice de referência](pt-BR/reference/index.md) · [Guia de aplicações](application_development_guide.pt-BR.md) ·
[Sistema de compilação](build_system_spec.pt-BR.md) · [Linker](linker_spec.pt-BR.md)

## 1. Escolha um ponto de partida

| Necessidade | Exemplo | Quem inicia? |
|---|---|---|
| Uma aplicação completa | [hello_world](../components/hello_world/CMakeLists.txt) | O kernel inicia a `ROOT_THREAD` da aplicação. |
| Infraestrutura reutilizável em espaço de usuário | `../ulmk_userspace_drivers/` | A aplicação usa o [gerenciador e os clientes tipados](device_manager_spec.pt-BR.md). |
| Um serviço específico da placa | [Console do TC3xx](../boards/qemu_tc3xx/board_console.c) | A raiz chama `board_services_init(info)`. O BSP fornece o serviço entre os fontes da placa. |
| Uma demonstração específica de um kit | `<board>/components/<name>/` | Selecione a placa e o componente raiz da demonstração. |

Para executar uma aplicação isoladamente:

```bash
python3 tools/dev.py components list --board boards/qemu_riscv_virt
python3 tools/dev.py build --board boards/qemu_riscv_virt \
    --clean --no-components --component hello_world
python3 tools/dev.py build qemu --board boards/qemu_riscv_virt
```

A [raiz de hello_world](../components/hello_world/src/root_thread.c) inicia
os serviços da placa e chama `hello_world_init(info)`. A [thread de trabalho](../components/hello_world/src/hello_world.c)
roda com `ULMK_PRIV_USER`, prioridade 10 e pilha de 2048 bytes. Ela imprime
via `board_console_puts()`, sinaliza a conclusão e termina. Com
`ULMK_CONFIG_SIM_EXIT`, a raiz aguarda esse sinal e encerra o simulador com código 0.

Se o repositório irmão `ulmk_apps` estiver disponível, `ping_pong` oferece
sua própria raiz. Ela chama `ping_pong_init(info)` após iniciar os serviços
da placa. A demonstração usa IPC síncrono periódico e imprime `ping_pong: round`
repetidamente. Interrompa a execução manualmente. Gere um ELF separado:

```bash
python3 tools/dev.py build --clean --no-components --component ping_pong
python3 tools/dev.py build qemu
```

`build qemu` pode reutilizar o ELF anterior. Execute `build` primeiro após
alterar os fontes, as opções da placa ou a seleção de componentes.

## 2. Registre o pacote

Coloque um `CMakeLists.txt` no diretório do pacote. Mantenha a interface C
pública em `include/`, as implementações em `src/` e as declarações internas
compartilhadas em um cabeçalho privado. O [manifesto da demonstração](../components/hello_world/CMakeLists.txt)
é um exemplo completo:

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

Para criar uma biblioteca reutilizável, omita `ROOT_THREAD` e o fonte da
raiz. Uma aplicação que usa o gerenciador de dispositivos pode acrescentar
`REQUIRES ulmk_userspace_drivers` em uma linha própria antes de `ROOT_THREAD`.
Use nomes literais e um registro por pacote final para que o `dev.py`
consiga ler o manifesto sem executar o CMake.

| Argumento | Contrato em [component_api.cmake](../cmake/component_api.cmake) |
|---|---|
| `NAME` | Obrigatório. Escolha um identificador único válido em macros C, alvos CMake e símbolos do linker. |
| `ENABLED` | Obrigatório. `ON` ou `OFF` inicializa `ULMK_COMP_<name>_ENABLED` se ainda não estiver definido. Os manifestos deste repositório usam `OFF`. |
| `SOURCES` | Informe os arquivos-fonte da biblioteca com caminhos relativos ao diretório do pacote. |
| `INCLUDE_DIRS` | Diretórios públicos de cabeçalhos do alvo `ulmk_comp_<name>`, com caminhos relativos. Não entram na busca global. |
| `REQUIRES` | Nomes de outros componentes. A finalização cria dependências privadas de ligação, disponibilizando os cabeçalhos públicos dessas dependências ao alvo. |
| `ROOT_THREAD` | Identifica quem fornece `void ulmk_root_thread(const ulmk_boot_info_t *info)`. |
| `LINKER_FRAGMENT` | Aceito apenas para registro no log. O gerador não anexa o arquivo. |

## 3. Entenda a descoberta e a seleção

O [CMake](../CMakeLists.txt) visita os subdiretórios imediatos com
`CMakeLists.txt` em `components/`, depois em `<board>/components/` e por fim
no repositório opcional `../ulmk_apps/`. Um agregador como `ulmk_apps/silicon/`
adiciona seus próprios subdiretórios. Os fontes em `ULMK_BOARD_SOURCES`
independem dessa busca.

O [dev.py](../tools/dev.py) lê os manifestos como texto. Nos pacotes deste
repositório e do irmão, ele também procura um nível abaixo dos agregadores.
Para pacotes da placa, mantenha o registro diretamente em
`<board>/components/<name>/`.

### Bibliotecas opcionais em repositórios irmãos

No firmware, o CMake visita a raiz de cada repositório irmão de confiança quando
existem `CMakeLists.txt` e `cmake/ulmk_component.cmake`. No modo componente,
o primeiro arquivo inclui o segundo. Coloque um único registro literal no
segundo para que o `dev.py` o encontre sem executar a compilação independente.
O Docker monta o pacote somente para leitura. O padrão é `OFF`.

```bash
python3 tools/dev.py components list
python3 tools/dev.py build --board boards/qemu_riscv_virt \
    --no-components --component hello_world --component ulmk_assymetric
```

Isso compila a biblioteca do host AMP junto com a demonstração, sem iniciar
um processador remoto. Um cliente que usa a biblioteca deve declarar
`REQUIRES ulmk_assymetric`; assim, basta selecionar o cliente. Sem o
repositório, as demais compilações continuam funcionando, mas solicitar
explicitamente o componente ausente gera erro.

`ULMK_EXTERNAL_COMPONENTS` lista os **nomes dos diretórios irmãos** de confiança,
separados por ponto e vírgula. O padrão é `ulmk_assymetric;ulmk_userspace_drivers`.
Use aspas na lista no shell. Defina a variável
de ambiente para o `dev.py` ou passe `-DULMK_EXTERNAL_COMPONENTS=...` ao CMake.
Uma lista vazia desativa a busca, por exemplo `ULMK_EXTERNAL_COMPONENTS= python3
tools/dev.py build --no-components`. Isso não afeta `../ulmk_apps/`.

### Seleção

| Seleção | Efeito na compilação do firmware |
|---|---|
| `python3 tools/dev.py components status` | Compara os padrões do manifesto com as escolhas salvas. Adicione `--board PATH` para incluir os nomes da placa. |
| `python3 tools/dev.py components enable hello_world` | Salva o nome em `.ulmk/components.conf` para as próximas compilações. |
| `python3 tools/dev.py components disable hello_world` | Remove a escolha salva. Uma dependência ainda pode reativá-la. |
| `build --component NAME` | Adiciona um nome só para esta compilação. Repita para incluir outros. |
| `build --no-components` | Ignora a lista salva. Sem nomes explícitos, roda a implementação padrão da raiz. |

O `dev.py` expande transitivamente as dependências `REQUIRES` que reconhece
e passa valores explícitos `ON`/`OFF` para os nomes encontrados. O CMake
direto usa o cache existente ou os padrões dos manifestos: habilite cada
dependência por conta própria. `ulmk_components_finalize()` ignora consumidores
desabilitados, rejeita dependências desconhecidas ou desabilitadas de um
consumidor habilitado e rejeita duas raízes ativas. Sem raiz, a
[implementação padrão](../stub/root_thread_stub.c) encerra a thread. A opção
no manifesto não substitui a definição da função em C.

**No modo SDK**, a busca inclui `components/` e repositórios irmãos de
confiança habilitados explicitamente. O [script de empacotamento](../tools/sdk_build.sh)
não usa a seleção de aplicações do firmware.
As bibliotecas selecionadas são distribuídas como `libulmk_comp_<name>_<tag>.a`,
com cabeçalhos em `include/component/<name>/`. O ELF de validação usa a raiz
padrão e o consumidor do SDK fornece a raiz real. Veja a
[integração com o SDK](build_system_spec.pt-BR.md).

## 4. Inicie os serviços na thread raiz

O [kernel](../kernel/kernel_main.c) inicia uma única raiz em espaço de usuário,
com privilégio de driver, as capacidades iniciais e os IDs de recursos
disponíveis. Não há `main()` nem lista automática de inicializadores. Use os
dados de boot durante a partida e copie os campos necessários depois dela.

1. Para um perfil de dispositivos, chame `ulmk_device_manager_init(info)` e
   confira o resultado. Para um exemplo nativo como `hello_world`, use
   `board_services_init(info)` em seu lugar.
2. Inicialize os serviços compartilhados antes dos clientes. Não inicie os
   mesmos serviços duas vezes nem inicie drivers a partir de outro servidor.
3. Crie as threads da aplicação apenas com os direitos necessários. Termine com
   `ulmk_thread_exit()` ou mantenha a raiz ativa se ela também atuar como supervisora.

![Serviços da placa, clientes e funções privilegiadas do BSP](assets/diagrams/board_bsp_split.pt-BR.png)

[Diagrama editável](assets/diagrams/board_bsp_split.pt-BR.drawio). A lista de serviços
depende do BSP. No [TC3xx](../boards/qemu_tc3xx/board_services.c), a placa inicia
o console e o temporizador. `ulmk_board_init()` é outra função, dedicada à
preparação do hardware antes da inicialização dos dados de C. Nenhuma das
duas depende de uma definição fraca.

### O driver é um servidor, não uma biblioteca do cliente

Mantenha um endpoint, uma thread servidora e um registro de estado para cada
instância do controlador. O inicializador valida a instância, trata chamadas
repetidas, cria o endpoint antes da thread e configura `attr.caps` e
`attr.resource_mask` conforme necessário. Ele devolve o TID real ou
`ULMK_TID_INVALID`. Em caso de falha, desfaça a preparação parcial. A criação
do endpoint já permite enfileirar chamadas. Se o cliente precisa saber se o
hardware iniciou corretamente, use uma notificação de prontidão.

O cabeçalho público expõe operações, não identificadores de endpoints. Por
exemplo, a função interna do cliente pode codificar um argumento e distinguir
falhas de transporte do código devolvido pelo servidor:

```c
static int send_value(ulmk_ep_t ep, uint32_t value)
{
	ulmk_msg_t msg = { .label = MSG_SET_VALUE };
	int rc;

	msg.words[0] = value;
	rc = ulmk_ep_call(ep, &msg);
	if (rc != ULMK_OK) {
		return rc;
	}
	return (int32_t)msg.words[0];
}
```

`MSG_SET_VALUE` e o formato da resposta pertencem ao protocolo privado. A
[API de endpoints](../include/ulmk/microkernel.h) grava a resposta sobre a
requisição. O servidor verifica `ulmk_ep_recv(ep, &msg, &sender)`, valida a
operação e os dados, executa o pedido e verifica `ulmk_ep_reply(sender, &reply)`.
Responda até às requisições não suportadas. Só o servidor acessa MMIO; ele
aguarda notificações de IRQ e confirma a interrupção após atender o dispositivo.

O [console do TC3xx](../boards/qemu_tc3xx/board_console.c) ilustra essa divisão.
O servidor mapeia `ULMK_RESOURCE_ID_CONSOLE` com `ULMK_CAP_MAP_PERIPH`.
`board_console_putc()` envia um caractere. `puts` e `printf` dividem o texto
em mensagens: `words[0]` guarda o comprimento e as outras cinco palavras
transportam até 20 bytes. O servidor não acessa a string por um ponteiro do cliente.

## 5. Confira a disposição das seções no mapa de ligação

Um alvo habilitado recebe as definições privadas `ULMK_MODULE_NAME` e
`ULMK_APP_NAME`. A [API do linker](../cmake/linker_api.cmake) pede uma seção
`.comp_<name>_text` e um domínio registrado automaticamente em `KERNEL_RAM`.
Isso não cria um executável nem um espaço de endereçamento próprio. Membros
da biblioteca sem referências podem ficar fora da imagem final.

```c
#include <ulmk/linker.h>

static ULMK_PRIVATE ulmk_notif_t completion;
```

`ULMK_PRIVATE` coloca o objeto em `.domain_<name>.bss`. O [modelo de domínio](../linker/snippets/domain_data.ld.in)
atual usa `NOLOAD` inclusive para `.domain_<name>.data`. Atribua valores não
nulos durante a inicialização; não conte com `ULMK_PRIVATE_INIT` para preservar
um inicializador. Para dados comuns de usuário com valor inicial, use a `.data`
normal. Consulte os intervalos de cópia e limpeza na [especificação do linker](linker_spec.pt-BR.md).
