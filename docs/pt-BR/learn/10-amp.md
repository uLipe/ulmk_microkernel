# 10 · AMP: uma chamada entre dois firmwares

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/learn/10-amp.md)

## E se cada CPU tiver seu próprio kernel?

Queremos reutilizar o cliente de um serviço de eco, mas agora o servidor
está em outra imagem. Em SMP, duas threads podem usar um endpoint do mesmo
kernel. Em multiprocessamento assimétrico (AMP), cada imagem administra seus
próprios objetos. O identificador de um endpoint local não identifica um
serviço no outro kernel.

Um intermediário local, o **proxy**, recebe o pedido por IPC. Entre as
imagens trafegam identificadores de serviço e de requisição e os dados da
mensagem. Uma região compartilhada transporta os dados; uma interrupção
avisa o outro lado. Na volta, o identificador da requisição permite associar
a resposta ao pedido certo.

![Do cliente ao proxy por IPC local, pela memória compartilhada até a segunda imagem e de volta](../../assets/diagrams/10-amp.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/10-amp.pt-BR.drawio)

## Experimento: duas imagens no mesmo QEMU

Use o repositório irmão `ulmk_assymetric` (com essa grafia) e a imagem Docker
preparada na [aula 01](01-hello.md). Comece na raiz de `ulmk` no host. O
subshell muda de diretório só para esta experiência. As duas árvores são
montadas só para leitura e o build fica no contêiner. Use uma versão do
kernel com suporte a `HAVE_IN_PLACE_DATA`.

```sh
(
  cd ../ulmk_assymetric || exit 1
  docker run --rm --user "$(id -u):$(id -g)" \
    -v "$PWD:/amp:ro" -v "$PWD/../ulmk:/workspace:ro" \
    -w /amp ulipe-microkernel:dev bash -ec '
      cmake -S tests/qemu -B /tmp/amp-qemu -G Ninja
      cmake --build /tmp/amp-qemu
      ctest --test-dir /tmp/amp-qemu -V -R "^dual_ulmk$"
    '
)
```

Procure `DUAL_ULMK: QEMU local calls=128` e `DUAL_ULMK: QEMU remote calls=128`,
cada uma com seu `elapsed_us=`, e depois `DUAL_ULMK: PASS`. O comando deve
terminar com código 0. Não há um tempo fixo a reproduzir.

![Chamadas de eco locais e remotas no QEMU RISC-V](../../assets/animations/10-amp.gif)

[Transcrição](../../assets/animations/10-amp.txt) · Comandos de build anteriores; compare a saída da máquina emulada.

## Onde termina o IPC local?

Os caminhos abaixo partem de `../ulmk_assymetric/`.

1. `tests/qemu/CMakeLists.txt` define um teste que inicia `host.elf` no
   hart 0 e carrega `remote_ulmk.elf` no hart 1. `-smp 2` fornece dois
   harts ao QEMU; não obriga os dois a compartilhar um escalonador.
2. Em `tests/qemu/boards/host/host.c`, `echo_call` escolhe `ulmk_ep_call`
   para o serviço local ou `amp_ulmk_call` para o importado. `benchmark`
   confere o retorno do transporte, o estado do serviço e o conteúdo de
   cada eco. Contar respostas sem comparar os dados seria insuficiente.
3. Em `tests/qemu/boards/remote_ulmk/remote.c`, `adapter` faz uma chamada
   ao `echo_server` por um endpoint **da segunda imagem**. Só o adaptador
   espera pelo serviço; a thread de transporte continua cuidando do enlace.

## Exercício: substitua o servidor

**Hipótese.** O mesmo cliente pode receber o eco de um firmware sem kernel.

**Roteiro.** Repita o bloco trocando `^dual_ulmk$` por `^hello_remote$`.
Compare o ELF passado a `-device loader` nas duas saídas detalhadas do CTest.
A segunda execução carrega `hello_remote1.elf`, compilado de `tests/qemu/baremetal/`.

**Confira.** O host continua o mesmo; muda o ELF do hart 1. Procure as duas
contagens de 128 e `DUAL_ULMK: PASS`. Se aparecer `rc=-5`, verifique primeiro
se a imagem remota foi carregada no hart correto. O nome do relatório vem
do host, não identifica qual firmware respondeu.

Para uma chamada de uma palavra fora do ulmk, compare `samples/hello_remote/host/hello.c`
com `samples/hello_remote/remote/echo.c` no repositório AMP. `samples/remote_service/`
mostra o Zephyr coletando amostras ao longo de duas sessões em uma imagem do simulador.

Leia `../ulmk_assymetric/docs/ipc_spec.pt-BR.md` e compare a
[especificação SMP](../../smp_spec.pt-BR.md) com a [API local](../../api_spec.pt-BR.md).
A seguir: [11 · Tempo de execução](11-timing.md).
