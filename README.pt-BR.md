# ulmk

[![Read this documentation in English](docs/assets/icons/en.svg)](README.md)

O ulmk é um microkernel para microcontroladores. Com ele, uma aplicação pode
usar um dispositivo sem ter permissão para acessar os registradores dele.

![Boot do ulmk e quatro rodadas de ping_pong na TC275 Lite](docs/assets/animations/tc275-ping-pong.gif)

`ping` envia um número, `pong` o devolve e `ping` pede ao driver do console
que imprima a rodada. As duas threads e o driver trocam mensagens pelo
kernel. Só o driver precisa acessar os registradores do console.

Captura da UART de uma TC275 Lite, com pausas editadas.
[Transcrição](docs/assets/animations/tc275-ping-pong.txt) · [Execute o ping-pong sem placa](docs/pt-BR/learn/03-ipc.md)

## O que torna o ulmk diferente?

- **Isolamento de memória.** A proteção de memória do processador permite
  dar a cada driver acesso apenas aos periféricos que ele controla.
- **Previsibilidade em tempo real.** O escalonador preemptivo escolhe a próxima
  thread pronta em tempo constante, O(1). Quando um cliente prioritário espera
  uma resposta, o servidor pode herdar sua prioridade para concluir o pedido.
- **Decisões em espaço de usuário.** A primeira thread da aplicação, a *root
  thread*, escolhe quais serviços iniciar e quais permissões delegar. O kernel
  verifica essas permissões a cada operação que as exige.

## Ambiente de desenvolvimento

Em um computador Linux com Git, Python e Docker, você pode compilar e executar
o primeiro exemplo sem placa física. O `tools/dev.py` prepara um contêiner com
os compiladores, o simulador e as ferramentas de depuração.

**[Prepare o ambiente e execute seu primeiro programa](docs/pt-BR/getting-started/index.md)** ·
[Entenda como as partes se encaixam](docs/pt-BR/overview/index.md) ·
[Siga as 11 aulas práticas](docs/pt-BR/learn/index.md)

## Por onde começar?

| Quero… | Comece por aqui |
|---|---|
| Escolher a placa, configurar a compilação ou gerar o SDK | [Sistema de compilação](docs/build_system_spec.pt-BR.md) |
| Criar uma aplicação e decidir quem pode usar um dispositivo | [Guia de uso](docs/pt-BR/user-guide/index.md) |
| Acompanhar uma chamada do código C até o kernel e de volta | [Guia de desenvolvimento](docs/pt-BR/developer-guide/index.md) |
| Levar o sistema para outro hardware | [Guia de portabilidade](docs/pt-BR/porting/index.md) |
| Consultar uma operação, opção de compilação ou medição | [Referência](docs/pt-BR/reference/index.md) |
| Entender um termo novo | [Glossário bilíngue](docs/pt-BR/glossary/index.md) |

## Projetos complementares

O primeiro programa já vem neste repositório. Quando precisar, coloque ao lado
dele o `ulmk_apps` para usar aplicações e serviços, o `ulmk_boards` para
placas físicas e backends de hardware, o `ulmk_userspace_drivers` para o
[gerenciador de dispositivos e clientes tipados](docs/device_manager_spec.pt-BR.md)
ou o `ulmk_assymetric` para conversar com outro firmware de partida independente.

Licença MIT. Consulte os identificadores SPDX nos arquivos-fonte.
