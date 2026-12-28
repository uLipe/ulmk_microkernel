# 01 · A primeira mensagem, sem main()

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/learn/01-hello.md)

## Quem chama a aplicação?

Queremos imprimir uma frase e encerrar o simulador. Se pedirmos para sair
assim que criarmos a tarefa que imprime, talvez ela nem tenha começado.
Precisamos distinguir dois acontecimentos: **criar uma thread** e **terminar
o trabalho dela**.

Uma thread é uma sequência de execução com pilha e estado próprios. Após
preparar a máquina, o kernel inicia a primeira thread da aplicação, a raiz.
Ela recebe informações de boot, organiza os serviços e escolhe quem fará o
trabalho. É aqui que começamos a ler o programa, mesmo sem `main()`.

![Do boot à thread raiz, à tarefa hello e ao serviço de console; a conclusão volta à raiz](../../assets/diagrams/01-hello.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/01-hello.pt-BR.drawio)

## Experimento: uma frase e uma saída limpa

Na raiz de `ulmk`, use a placa emulada padrão `boards/qemu_tc3xx` (TriCore).
O componente já vem no repositório. Execute a segunda linha só se a primeira
terminar com sucesso.

```sh
python3 tools/dev.py build --clean --no-components --component hello_world
python3 tools/dev.py build qemu
echo $?
```

Procure `ulmk: hello from userspace — hello world!` entre as mensagens de boot.
O shell deve voltar sozinho e `echo $?` deve mostrar `0`. A frase comprova
que chegamos à escrita; voltar ao shell sem intervenção testa também a saída.
Se precisar interromper o QEMU, a segunda parte não foi demonstrada.

![Execução de hello_world no QEMU com a saudação do espaço de usuário](../../assets/animations/01-hello.gif)

[Transcrição](../../assets/animations/01-hello.txt) · Trecho real com pausas editadas.

## Siga a mensagem no código

1. Em `components/hello_world/src/root_thread.c`, `ulmk_root_thread(info)`
   chama `board_services_init(info)` antes de `hello_world_init(info)`.
   Assim a tarefa encontra o serviço de console pronto.
2. Em `components/hello_world/src/hello_world.c`, a inicialização cria a
   notificação `g_done` e registra `hello_entry` com prioridade 10, pilha de
   2048 bytes e privilégio `ULMK_PRIV_USER`. O retorno de
   `ulmk_thread_create` identifica a thread, não a conclusão da impressão.
3. `hello_entry` pede a escrita por IPC com `board_console_puts`. Só depois
   sinaliza `HELLO_DONE_BIT` e chama `ulmk_thread_exit()`. A aplicação não
   escreve num registrador da placa.
4. Com `ULMK_CONFIG_SIM_EXIT`, a raiz espera esse bit em `hello_world_wait()`
   antes de `ulmk_board_sim_exit(0)`. O bit registra um acontecimento, mesmo
   que já esteja pendente ao iniciar a espera. Encerrar uma thread e encerrar
   o simulador são operações distintas.

## Exercício: troque a máquina

**Hipótese.** Trocar o dispositivo de console preserva a frase e a conclusão,
porque o componente depende de um serviço da placa.

**Roteiro.** Repita os dois comandos Python acrescentando
`--board boards/qemu_mps2_an505` em ambos. É uma máquina ARMv8-M. Consulte
o código de saída logo após a execução.

**Confira.** Compare a frase e o `0`, não os cabeçalhos de boot. Localize a
chamada comum a `board_console_puts` e explique por que a tarefa não precisa
identificar a arquitetura.

Leia mais no [guia do usuário](../user-guide/index.md) e na
[especificação de componentes](../../component_spec.pt-BR.md).
Continue em [02 · Threads e prioridades](02-threads.md).
