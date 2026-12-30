# Aprenda ulmk: da primeira mensagem ao tempo de execução

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/learn/index.md)

Quando uma frase aparece no console, quem escreveu no dispositivo? Quem ficou
esperando? Quem tinha permissão para fazer isso? Vamos seguir essas perguntas
desde uma aplicação com uma única tarefa até dois sistemas que cooperam sem
compartilhar um escalonador.

Você precisa saber ler funções, ponteiros e máscaras de bits em C. Não precisa
conhecer o kernel por dentro. Em cada aula, leia o problema, faça uma previsão
e só então compare a execução com o código. Anote separadamente o que viu no
console e o que precisou deduzir da implementação.

## Prepare a bancada

Siga os [primeiros passos](../getting-started/index.md) para configurar Python 3
e Docker. Execute os comandos no terminal do host, na raiz de `ulmk`, salvo
indicação em contrário. `python3 tools/dev.py` cuida da imagem de desenvolvimento,
dos compiladores e do QEMU. A primeira construção da imagem pode demorar.

| O que colocar lado a lado | Aulas que usam o repositório |
|---|---|
| `ulmk/` | Kernel, exemplos internos e suíte do SDK |
| `ulmk_apps/` | 03, 05, 09 e 11 |
| `ulmk_userspace_drivers/` | 06 e 07: perfis de dispositivos da TC275 Lite |
| `ulmk_boards/` | 06: BSP e aplicação da TC275 Lite |
| `ulmk_assymetric/` | 10: dois firmwares no QEMU |

Use versões compatíveis. Os caminhos como `../ulmk_apps/` partem de `ulmk/`.
Sem placa, acompanhe a captura da aula 06 e faça o exercício no papel.
As outras dez experiências usam emulação.

## Percurso

| Aula | Pergunta para levar ao laboratório |
|---|---|
| [01 · Primeiro programa](01-hello.md) | Quem inicia e quem encerra a execução? |
| [02 · Threads](02-threads.md) | Quando a prioridade passa a importar? |
| [03 · IPC](03-ipc.md) | Quem pode prosseguir antes da resposta? |
| [04 · Isolamento](04-isolation.md) | Como reconhecer um acesso recusado? |
| [05 · Capacidades](05-capabilities.md) | O que um driver tem autorização para fazer? |
| [06 · LEDs](06-led.md) | Como um pedido chega ao pino? |
| [07 · Interrupções](07-irq.md) | Como aguardar um evento sem ocupar a CPU? |
| [08 · Memória compartilhada](08-shared-memory.md) | Quem pode alterar o mesmo bloco e quando? |
| [09 · SMP](09-smp.md) | Como controlar uma thread que roda em outra CPU? |
| [10 · AMP](10-amp.md) | Como chamar um serviço em outra imagem? |
| [11 · Tempo de execução](11-timing.md) | Que intervalo o contador realmente mede? |

## Como ler o console

- `build qemu` pode reutilizar o último executável da placa. Compile primeiro
  o componente indicado. Cada demonstração fornece sua própria thread raiz.
- `tests e2e` compila um cliente do SDK; `tests silicon` também pode executar
  aplicações de validação no QEMU. Rode um caso por vez: `dev.py tests`
  encerra outros contêineres da mesma imagem antes de começar.
- Leia o nome do caso e as etapas antes do resumo. `PASS` vale para as
  verificações executadas; `SKIP` não é evidência. Uma demonstração periódica
  pode estar correta sem nunca imprimir `PASS`.

Para se orientar, consulte a [visão geral](../overview/index.md) e a
[referência](../reference/index.md). Comece pela [primeira mensagem](01-hello.md).
