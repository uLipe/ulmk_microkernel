# Desenvolvimento de aplicações e serviços com ulmk

[![Read this documentation in English](assets/icons/en.svg)](application_development_guide.md)

<!-- doc:reference -->

[Visão geral](pt-BR/overview/index.md) · [Primeiros passos](pt-BR/getting-started/index.md) · [Guia do usuário](pt-BR/user-guide/index.md) · [Referência](pt-BR/reference/index.md)

Este manual parte da primeira demonstração e explica como dividir a
aplicação em threads que cooperam, definir quem controla memória e hardware
e integrar o resultado ao firmware. Para um exemplo completo em C, vá à
[§14](#14-exemplo-completo); para uma IDE do fabricante ou um Makefile
externo, à [§15](#15-modo-sdk--integração-com-uma-toolchain-externa).

## 1. Conceitos

O kernel, o pacote de suporte da placa (BSP) e a aplicação formam **um único
ELF**. O componente é uma unidade de build. A thread é uma unidade de
execução com pilha, prioridade, afinidade de CPU, permissões e mapeamentos.
Compilar uma biblioteca não inicia um serviço nem cria uma fronteira de proteção.

Escolha a interface mais simples que preserve a responsabilidade pelos dados:

| Necessidade | Mecanismo | Decisão de projeto |
|---|---|---|
| Cálculo puro sobre dados do chamador | Função C comum | Executa na pilha do chamador; reserve espaço nela. |
| Acesso serializado a estado mutável ou periférico | Thread servidora e endpoint | O cliente envia um pedido e aguarda a resposta. Só o servidor acessa o estado. |
| Acordar um consumidor quando houver trabalho | Notificação | Bits repetidos se fundem. Guarde contagens ou registros à parte se cada evento importar. |
| Transferir mais de seis palavras de dados | Área compartilhada e IPC | Defina posse e tempo de vida antes de enviar um endereço. |
| Trocar dispositivos entre placas | [Gerenciador de dispositivos](device_manager_spec.pt-BR.md) | Combine caminho, classe, instância e operações. |

A [API pública](api_spec.pt-BR.md) especifica assinaturas, códigos de erro e
verificações de privilégio. O console, os nomes dos dispositivos e a
configuração de clocks da placa não fazem parte dessa API.

## 2. Organização dos repositórios

Para compilar a partir dos fontes, mantenha aplicações portáteis no
repositório irmão opcional `ulmk_apps`. Mantenha a pinagem, a configuração
dos controladores e demonstrações do kit com a placa. A estrutura abaixo
inclui o exemplo desenvolvido neste manual:

```text
project/
  ulmk/
    components/hello_world/
    boards/qemu_tc3xx/
  ulmk_apps/
    one_ping/
      CMakeLists.txt
      src/root_thread.c
    sample_service/
      CMakeLists.txt
      include/sample_service.h
      src/client.c
      src/server.c
      src/_protocol.h
  ulmk_boards/
    my_board/
  build/
```

O [CMake](../CMakeLists.txt) procura filhos imediatos com `CMakeLists.txt`
em `components/`, em `components/` da placa selecionada e em `../ulmk_apps/`.
Um agregador como `ulmk_apps/silicon/` adiciona os próprios filhos. Não
conte com recursão arbitrária. O modo SDK exclui deliberadamente os
componentes de aplicação da placa e do repositório irmão.

## 3. Criação de um componente

Para `ulmk_apps/one_ping/CMakeLists.txt`, use:

```cmake
ulmk_component_register(
	NAME one_ping
	ENABLED OFF
	SOURCES src/root_thread.c
	ROOT_THREAD
)

if(TARGET ulmk_comp_one_ping)
	target_include_directories(ulmk_comp_one_ping PRIVATE "${ULMK_CHIP_DIR}")
endif()
```

O exemplo usa os cabeçalhos públicos de serviços da placa selecionada.
O caminho de inclusão privado dá acesso a eles mesmo se a placa não exportar
seu diretório principal aos componentes. A condição é necessária: um
componente desabilitado não tem alvo. Veja o [manifesto de hello](../components/hello_world/CMakeLists.txt)
e a [função de registro](../cmake/component_api.cmake).

Para um serviço reutilizável, omita `ROOT_THREAD`, liste os dois fontes
e exporte `INCLUDE_DIRS include`. Adicione `REQUIRES sample_service` antes
de `ROOT_THREAD` no consumidor. `dev.py` resolve transitivamente as dependências
reconhecidas; no CMake direto, habilite explicitamente todos os alvos
necessários. Consulte o [empacotamento de componentes](component_spec.pt-BR.md)
para o manifesto completo.

### Serviço com servidor e cliente

Mantenha o endpoint e os rótulos de requisição no protocolo privado. Se duas
unidades de compilação compartilharem um endpoint, use uma definição e a
declaração privada correspondente, ou passe o endpoint explicitamente ao
cliente. Um objeto `static` em um arquivo não resolve `extern` em outro.

- O cabeçalho público descreve inicialização, unidades, posse, bloqueio e
  convenções de erro. A inicialização retorna o TID verdadeiro do servidor
  quando esse for o contrato do serviço.
- O cliente valida argumentos, inicializa `ulmk_msg_t`, chama o endpoint
  e verifica o status do transporte antes de decodificar a resposta.
- O servidor valida rótulo e limites mesmo que o cliente já tenha conferido.
  Responda também a operações desconhecidas; senão o chamador fica bloqueado.
- Crie um servidor de hardware por instância. Inicialize cada um na raiz,
  conceda apenas as capabilities necessárias e mantenha MMIO fora do cliente.

## 4. Criação da thread raiz

Forneça exatamente uma definição forte de
`void ulmk_root_thread(const ulmk_boot_info_t *info)`. Não há `main` da
aplicação, inicialização manual do kernel ou chamada para iniciar o
escalonador. A raiz já executa em espaço de usuário como `ULMK_PRIV_DRIVER`
com todos os flags de operação e os IDs disponíveis da placa.

1. Copie os valores de boot necessários após a inicialização. Não guarde
   `info` nem passe o endereço de uma variável da pilha da raiz como estado
   permanente de outra thread.
2. Chame `board_services_init(info)` nas placas que o fornecem antes de
   usar o console ou esperas temporizadas.
3. Crie endpoints e notificações, prepare argumentos persistentes e atribua
   permissões **antes** de criar as threads que usam esses objetos.
4. Inicialize os provedores antes dos clientes. Uma filha pode executar
   imediatamente, sobretudo em outra CPU. Criar a thread não garante que
   o hardware esteja pronto: peça confirmação explícita quando necessário.
5. Verifique `ULMK_TID_INVALID` e `(int32_t)tid == ULMK_EPERM`. Não inicie
   os clientes dependentes após uma falha. Libere os objetos sem uso em
   ordem inversa e informe a etapa que falhou.
6. Chame `ulmk_thread_exit()` ao concluir ou continue atendendo requisições.
   Nunca retorne da raiz. Encerrar uma thread não desliga um simulador.

A [raiz da demonstração](../components/hello_world/src/root_thread.c) e a
[thread de trabalho](../components/hello_world/src/hello_world.c) mostram por
que o simulador precisa de uma notificação de conclusão: a thread imprime
antes que a raiz solicite o encerramento da simulação.

## 5. Memória: capabilities, áreas e heap

### Escolha as permissões antes da criação

Inicializar com zeros evita bits residuais, mas zero **tanto em `caps` quanto
em `resource_mask`** seleciona herança. Defina `.caps = ULMK_CAP_NONE` para
um cliente que só usa IPC. Flags explícitos ou máscara de IDs não nula evitam
copiar áreas dinâmicas existentes. `ulmk_cap_grant` pode adicionar flags de
operação mais tarde, mas não IDs. Veja a [tabela de herança](api_spec.pt-BR.md#5-capabilities).

Para uma thread que aloca mas nunca acessa periféricos, use este inicializador
com `<ulmk/resources.h>` e `worker_entry` declarada:

```c
ulmk_thread_attr_t attr = {
	.name = "worker",
	.entry = worker_entry,
	.priority = 10u,
	.stack_size = 2048u,
	.privilege = ULMK_PRIV_USER,
	.caps = ULMK_CAP_HEAP,
	.resource_mask = UINT64_C(1) << ULMK_RESOURCE_ID_USER_HEAP,
};
```

Isso exige uma placa que exporte `USER_HEAP`. Antes de depender do banco,
confirme a disponibilidade no boot com
`ulmk_boot_resource(info, ULMK_RESOURCE_ID_USER_HEAP)`. Se a placa não o
oferecer, projete o armazenamento com tamanho fixo ou escolha outra placa.
O ID descreve o recurso; não o mapeia.

### Escolha a memória pelo tempo de vida

| Armazenamento | Uso adequado | Restrição |
|---|---|---|
| Pilha da thread | Cálculo local e mensagens síncronas | Dimensione para o caminho de chamadas mais profundo. Um ponteiro em uma mensagem não compartilha a pilha. |
| Memória estática de usuário | Estado por instância e handles persistentes | Confira o mapa de linkedição. `ULMK_PRIVATE` e `ULMK_PRIVATE_INIT` de `<ulmk/linker.h>` selecionam seções do componente, não cópias por thread. |
| `ulmk_malloc` | Buffers de duração dinâmica | Exige o ID do banco **e** `ULMK_CAP_HEAP`. Verifique `NULL` e o resultado de `ulmk_free`. |
| Mapeamento físico | Controlador ou banco de memória delegado | O responsável mapeia o recurso por ID com o flag correspondente; MMIO exige também `DRIVER`. |

O [alocador de usuário](../components/ulmk_heap/heap.c) já integra o firmware
e o SDK; não o habilite como componente independente. Ele escolhe faixas
alinhadas no banco dedicado. Cada alocação cria uma área. Prefira poucos
buffers reutilizáveis a pequenas alocações repetidas em um caminho crítico.
Uma placa pode executar threads e IPC mesmo sem heap de aplicação.

### Compartilhe um buffer, não apenas um endereço

Imagine um produtor com um bloco de 4096 bytes e um consumidor que só
precisa de 80. Passar `80` como tamanho do grant **não isola esses bytes**.
O grant cobre a área identificada pela base. Aloque outra área se o
consumidor não puder ver o restante.

1. Aloque, inicialize e conceda a base original ao TID consumidor.
   Peça `ULMK_PERM_READ`, a menos que ele precise escrever. Receber um
   grant de heap não exige o direito de alocar.
2. Após o grant, envie a base e o tamanho válido ou um ID de buffer. O
   consumidor verifica limites e responde quando termina de usar os dados.
   Se o trabalho continuar de forma assíncrona, defina uma conclusão separada.
3. Em caso de timeout, confirme quem ainda usa a memória antes de reutilizá-la.
   O fim da espera não prova que o servidor ou um DMA tenha parado.
4. Revogue com `ulmk_mem_revoke(base, tid)` antes de voltar ao uso privado ou
   libere o bloco original para remover todos os grants derivados. Verifique
   cada retorno. Não conte com a morte do produtor para revogar grants ativos.

Compare [alocação no heap](../tests/sdk_suite/mem_heap/root_thread.c),
[grant](../tests/sdk_suite/mem_grant/root_thread.c) e
[revogação](../tests/sdk_suite/mem_revoke/root_thread.c). O QEMU TriCore com
quatro DPRs compartilha uma janela estática de heap; não valida isolamento físico.

## 6. Serviços da placa

Na aplicação, use as funções públicas de cliente do BSP. No [exemplo do
QEMU TC3xx](../boards/qemu_tc3xx/board_services.c), a raiz inicia o console
antes do temporizador. O [console](../boards/qemu_tc3xx/board_console.c)
mapeia o recurso na própria thread. O cliente copia o texto em trechos de
20 bytes, por isso pode imprimir uma string da pilha do chamador. Não conte
com atomicidade da string inteira se ela for longa.

Em um novo serviço, mantenha o estado de hardware no servidor. Vincule uma
interrupção a uma notificação, habilite a fonte, aguarde na thread, limpe a
condição no dispositivo e reconheça a linha. Use `ulmk_ep_recv_or_notif` se
essa mesma thread também receber comandos. Uma notificação retorna `1` com
os bits correspondentes; só o resultado IPC (`0` e remetente válido) exige
resposta. Veja a [espera combinada](../tests/sdk_suite/recv_or_notif_race/root_thread.c).

## 7. Integração com uma placa própria

Selecione um BSP pelo diretório, não por um arquivo fonte isolado.
Se o hardware for novo, use o [guia de portabilidade](pt-BR/porting/index.md)
e a [referência de linkedição](linker_spec.pt-BR.md). Antes de integrar a aplicação, defina:

- Quais cabeçalhos de serviço e caminhos de dispositivo estão disponíveis e
  quem inicia os serviços.
- Quais recursos são publicados, inclusive heap e RAM compartilhada, e quanto
  a imagem pode gastar com pilhas e armazenamento estático.
- Qual toolchain, formato da imagem de boot, console e procedimento de gravação usar.

Para um exemplo concreto, compare [board.cmake](../boards/qemu_tc3xx/board.cmake),
[memory.ld](../boards/qemu_tc3xx/memory.ld) e a [árvore de dispositivos](../boards/qemu_tc3xx/dts/board.dts).
Não copie endereços de registradores ou rotinas de partida para a aplicação.

## 8. Configuração por camada

| Decisão | Onde definir |
|---|---|
| Pacotes habilitados, dependências, provedor da raiz | Manifestos dos componentes e configuração selecionada |
| Prioridades, afinidade, pilhas das threads e grants | Inicialização da aplicação |
| Pilha da raiz, frequência do tick, limite de vínculos de IRQ e opções | [Configuração CMake](../cmake/config.cmake) e ajustes da placa, validados por [gen_config.py](../tools/gen_config.py) |
| Hardware disponível, IDs e limites de memória | BSP selecionado e cabeçalho de recursos gerado |

Os padrões genéricos são 4096 bytes para a pilha da raiz, 1000 Hz para o
tick e 16 vínculos de IRQ. Confira o build antes de dimensionar a aplicação.
`sleep_ms` fornece atraso mínimo, não um prazo periódico. `yield` dá a vez
a threads de mesma prioridade e não substitui bloqueio. Em SMP, defina
`.cpu` explicitamente por thread. Veja o [exemplo de afinidade](../tests/sdk_suite/smp_affinity/root_thread.c).
Não inclua cabeçalhos gerados de política do kernel numa aplicação externa do SDK.

## 9. Build

No host, a partir do diretório `ulmk` e com os arquivos das §§3 e 14:

```bash
python3 tools/dev.py components list --board boards/qemu_tc3xx
python3 tools/dev.py build --board boards/qemu_tc3xx --clean \
    --no-components --component one_ping
```

`--no-components` ignora as escolhas salvas nesta execução. Sem ele,
`--component` acrescenta à seleção salva. Duas raízes habilitadas causam
erro de configuração; sem raiz entra um stub, que pode gerar uma imagem
válida mas silenciosa. Confira a linha `ROOT_THREAD`. Para CMake direto,
opções de configuração e toolchain, veja a [referência de build](build_system_spec.pt-BR.md).

## 10. Artefatos gerados

`dev.py` grava builds normais em `../build/ulipe-<arch>-<board>/` no
host, sob `/build` no contêiner. Para o exemplo:

```text
../build/ulipe-tricore-qemu_tc3xx/
  ulmk
  ulmk.map
  libulmk_kernel.a
  generated/ulmk.ld
  generated/ulmk/config.h
  generated/ulmk/platform.h
  generated/ulmk/resources.h
```

Carregue `ulmk`, o ELF final. Use `ulmk.map` e o script de linkedição gerado
para conferir onde ficaram o código e os buffers. Os componentes geram
bibliotecas separadas `libulmk_comp_<name>.a`. `resources.h` depende da placa.
Nunca corrija o posicionamento editando arquivos gerados.

## 11. Execução no QEMU

```bash
python3 tools/dev.py build qemu --board boards/qemu_tc3xx
```

O comando pode reutilizar o ELF anterior. Repita a §9 após editar os fontes.
Na §14, espere `one_ping: PASS` e depois o sistema ocioso; encerre o QEMU
com Ctrl+C. Já em `hello_world`, espere a saudação e a saída automática.
Para comparar outra placa, altere `--board` nos **dois** comandos.

## 12. Execução em hardware real

Compile para o kit real, nunca com o mapa de memória do QEMU. Por exemplo,
com o BSP externo do TC275 Lite instalado:

```bash
python3 tools/dev.py build --board ../ulmk_boards/tc275_lite \
    --clean --no-components --component hello_world
```

Forneça `../build/ulipe-tricore-tc275_lite/ulmk` ao procedimento de gravação
do BSP. Use o depurador, a sequência de reset e os parâmetros de UART
indicados pela placa. Comece a janela de observação após a gravação e a
partida do núcleo. Se o gravador exigir Intel HEX, converta o ELF **do kit**
com a toolchain correspondente (`tricore-elf-objcopy -O ihex ulmk ulmk.hex`
no diretório do build). Verifique a saudação, não a saída do simulador.
Se não aparecer, confira primeiro a raiz, a placa, a inicialização do console
e a porta serial.

## 13. Gerenciador de dispositivos e E/S por nome

Adicione `REQUIRES ulmk_userspace_drivers` ao manifesto da aplicação e
selecione os dispositivos lógicos no [perfil da imagem](device_manager_spec.pt-BR.md).
Chame `ulmk_device_manager_init(info)` uma vez na raiz e confira o resultado
antes de iniciar os clientes. Inclua `<ulmk_device.h>` e o cabeçalho da
classe, por exemplo `<ulmk/can.h>`.

Cada consumidor abre seu próprio `ulmk_dev_t` com `ulmk_device_open(path, &dev)`
e verifica o resultado. Para PURE, a consulta ao registro estático não faz
IPC. Só as operações tipadas contatam o endpoint real do servidor. Ao terminar,
verifique `ulmk_device_close(&dev)`. O [exemplo do SDK](../tests/sdk_suite/device_manager/root_thread.c)
exercita o protocolo genérico opcional para servidores personalizados.

## 14. Exemplo completo

Este serviço de uso único segue a [troca ping/pong do SDK](../tests/sdk_suite/ipc/root_thread.c).
A raiz é a cliente. O servidor dispensa acesso a dispositivos, heap e áreas
herdadas. O próprio endpoint cabe em `arg`; nenhum ponteiro para a pilha
da raiz escapa. Salve como `ulmk_apps/one_ping/src/root_thread.c` junto
ao manifesto da §3.

```c
#include <ulmk/microkernel.h>
#include <board_console.h>
#include <board_services.h>

#define LABEL_PING 0xA1u
#define LABEL_PONG 0xA2u

static void ping_server(void *arg)
{
	ulmk_ep_t ep = (ulmk_ep_t)(uintptr_t)arg;
	ulmk_msg_t req;
	ulmk_msg_t reply = { .label = 0u };
	ulmk_tid_t sender;

	if (ulmk_ep_recv(ep, &req, &sender) != ULMK_OK) {
		ulmk_thread_exit();
	}
	if (req.label == LABEL_PING && req.words[0] == 0xDEADu) {
		reply.label = LABEL_PONG;
		reply.words[0] = 0xBEEFu;
	}
	if (ulmk_ep_reply(sender, &reply) != ULMK_OK) {
		board_console_puts("one_ping: reply failed\n");
	}
	ulmk_thread_exit();
}

static int ping_once(ulmk_ep_t ep)
{
	ulmk_msg_t msg = { .label = LABEL_PING, .words = { 0xDEADu } };
	int rc;

	rc = ulmk_ep_call(ep, &msg);
	if (rc != ULMK_OK) {
		return rc;
	}
	if (msg.label != LABEL_PONG || msg.words[0] != 0xBEEFu) {
		return ULMK_EINVAL;
	}
	return ULMK_OK;
}

void ulmk_root_thread(const ulmk_boot_info_t *info)
{
	ulmk_thread_attr_t attr = {
		.name = "ping",
		.entry = ping_server,
		.priority = 10u,
		.stack_size = 2048u,
		.privilege = ULMK_PRIV_USER,
		.caps = ULMK_CAP_NONE,
	};
	ulmk_ep_t ep;
	ulmk_tid_t tid;
	int rc;

	board_services_init(info);
	ep = ulmk_ep_create();
	if (ep == ULMK_EP_INVALID) {
		board_console_puts("one_ping: no endpoint\n");
		ulmk_thread_exit();
	}
	attr.arg = (void *)(uintptr_t)ep;
	tid = ulmk_thread_create(&attr);
	if (tid == ULMK_TID_INVALID || (int32_t)tid == ULMK_EPERM) {
		board_console_puts("one_ping: spawn failed\n");
		rc = ULMK_EINVAL;
	} else {
		rc = ping_once(ep);
	}
	if (ulmk_ep_destroy(ep) != ULMK_OK) {
		board_console_puts("one_ping: destroy failed\n");
	} else {
		board_console_puts(rc == ULMK_OK ? "one_ping: PASS\n" :
				   "one_ping: FAIL\n");
	}
	ulmk_thread_exit();
}
```

`ping_once` bloqueia até a resposta. O servidor não recebe novos pedidos,
portanto o cliente pode destruir o endpoint após a troca. Um serviço de
produção que precise tolerar um servidor ausente exige uma chamada com prazo
e um protocolo de encerramento. Para pedidos repetidos, mantenha o endpoint
ativo e considere `ulmk_ep_reply_recv`. Para trabalho periódico, bloqueie
entre os pedidos.

## 15. Modo SDK — Integração com uma toolchain externa

### 15.1 Escolha quem controla o build

Use o build pelos fontes quando o ulmk selecionar componentes e gerar o
ELF. Use o SDK quando um sistema de build ou IDE existente fornecer os objetos
da aplicação e fizer a linkedição final. O resultado continua sendo uma
imagem de firmware. O SDK é específico para placa, ABI do compilador e configuração.

### 15.2 Produza o SDK

```bash
python3 tools/dev.py build --kernel --clean --board boards/qemu_tc3xx
```

`--board` é obrigatório. `--kernel` não executa o QEMU. A distribuição fica
em `../build/ulipe-tricore-sdk/dist/ulmk/` no host, não no ELF de validação
que usa uma raiz stub. Esse diretório é por **arquitetura**: guarde uma
cópia antes de empacotar outra placa da mesma arquitetura.

| Dentro da distribuição | Finalidade |
|---|---|
| `include/ulmk/`, `include/ulmk_syscall_abi.h` | API pública, ABI do alvo e recursos gerados quando disponíveis |
| `include/board/` | Cabeçalhos públicos de BSP e drivers |
| `include/component/<name>/` | Cabeçalhos dos componentes empacotados |
| `lib/libulmk_kernel_<tag>.a` | Biblioteca do kernel e da arquitetura |
| `lib/libulmk_board_<tag>.a` | Partida, vetores, serviços da placa, entrada de usuário e alocador do heap |
| `lib/libulmk_comp_<name>_<tag>.a` | Componente selecionado para este SDK |
| `linker/linker_<tag>.ld` | Script processado com os nomes das bibliotecas distribuídas |

A tag básica é `<arch>_<board>_gcc`. O [empacotamento](../tools/sdk_build.sh)
pode acrescentar `_smp`, `_irqattach`, `_mmu` nessa ordem para as variantes
habilitadas. Use os nomes distribuídos; não renomeie bibliotecas nem misture
configurações.

### 15.3 Forneça a aplicação

Compile uma definição forte da raiz, por exemplo o fonte da §14 como
`root_thread.c`. Mantenha `board_services_init(info)` e os cabeçalhos
públicos de cliente. Remova o `main`, o tratador de reset, a tabela de
vetores, os arquivos de partida e o script de linkedição padrão da IDE.
Não inclua a raiz stub de validação do SDK.

### 15.4 Compile e faça a linkedição

Com o compilador cruzado TriCore disponível, aponte `SDK` para a distribuição
e execute no diretório que contém `root_thread.c`:

```bash
TAG=tricore_qemu_tc3xx_gcc
tricore-elf-gcc -mcpu=tc39xx -ffreestanding -O2 -g \
    -I"$SDK/include" -I"$SDK/include/board" \
    -T "$SDK/linker/linker_${TAG}.ld" -nostartfiles \
    -Wl,--gc-sections -Wl,--no-warn-rwx-segments \
    root_thread.c -L"$SDK/lib" -Wl,--start-group \
    -lulmk_board_${TAG} -lulmk_kernel_${TAG} -Wl,--end-group \
    -lc -lgcc -o firmware.elf
```

Mantenha as duas bibliotecas em grupo para resolver referências circulares.
Inclua bibliotecas de componentes no grupo e seus diretórios públicos nos
caminhos de inclusão. `-nostartfiles` impede que a toolchain forneça sua
própria partida; a entrada vem do SDK. Use as mesmas opções do alvo na
compilação e na linkedição, inclusive a ABI de ponto flutuante no ARM e
as opções de ISA e ABI no RISC-V.

### 15.5 Consumidor de referência

Compare [sdk_case.mk](../tests/sdk_suite/sdk_case.mk) para as opções por
alvo e o [caso básico de ABI](../tests/sdk_suite/abi_smoke/root_thread.c)
para um consumidor. Os utilitários de `_common` são infraestrutura de
teste, não cabeçalhos do SDK. Ao atualizar o SDK, recompile cada consumidor:
nomes de arquivo iguais não garantem compatibilidade de ABI.

Próximos passos: [consulte a API](api_spec.pt-BR.md), [empacote um serviço](component_spec.pt-BR.md)
ou siga o [guia do desenvolvedor](pt-BR/developer-guide/index.md) para validação.
