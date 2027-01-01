# Guia do desenvolvedor: acompanhe um pedido pelo kernel

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/developer-guide/index.md)

Uma aplicação pede ao serviço de amostragem uma leitura do canal 3. Para o
cliente, basta uma chamada de função. Até ela retornar, o processador pode
executar o servidor, uma tarefa sem relação com a leitura e uma rotina de
interrupção. Quem pode escrever a resposta? O que mantém a pilha do cliente
intacta enquanto ele está fora da CPU? E se o dispositivo nunca terminar?

Vamos acompanhar esse exemplo na implementação. O protocolo de amostragem
é didático; as funções e os casos da suíte do SDK indicados nos links são
reais. Comece com uma CPU e o serviço já inicializado. A cada capítulo,
mudamos uma hipótese para ver quais garantias continuam valendo.

## Roteiro de leitura

1. [Os dois retornos de uma syscall](syscall.md). Comece no servidor, à
   espera de uma amostra. Acompanhe separadamente o código de retorno e o
   buffer de saída.
2. [A vida de uma thread](threads.md). Volte ao boot. Descubra quem cria o
   servidor, onde fica o contexto quando ele para e o que o faz voltar à CPU.
3. [Uma mensagem e uma prioridade emprestada](ipc.md). Acompanhe o cliente
   até a fila do servidor e depois inverta a ordem de chegada. Veja quando
   a prioridade muda.
4. [Da interrupção ao driver](irq.md). Siga o evento de conclusão até o
   servidor e entenda por que a segunda interrupção depende de um ACK.
5. [Delegação e isolamento](memory.md). Troque uma amostra por um bloco de
   leituras. Decida quem pode mapear o dispositivo, ler o bloco e liberá-lo.

Depois, coloque o cliente na CPU0 e o servidor na CPU1. A
[especificação de SMP](../../smp_spec.pt-BR.md) acompanha essas mesmas
transições entre CPUs e detalha a vida útil das requisições, os custos e as
latências medidas.

## Mapa do sistema

Exemplo de organização. A lista de serviços e as regiões de memória dependem da configuração.

![Onde um pedido entra no kernel](../../assets/diagrams/architecture.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/architecture.pt-BR.drawio)

## Como ler o código

Faça três perguntas a cada passo: **de quem é o estado que muda, quem pode
alterá-lo e quando a mudança se torna visível?** O bloco de controle da
thread (TCB) guarda o estado dela mesmo quando a CPU executa outra thread.
Por exemplo, quando um servidor bloqueia, o TCB dele mantém o endereço do
buffer de saída. O campo `current` da CPU passa a indicar a próxima thread
em execução. Escrever o resultado para `current` em vez de quem espera
atingiria a thread errada.

Para saber o que a aplicação pode esperar, consulte o
[guia do usuário](../user-guide/index.md) e a [API pública](../../api_spec.pt-BR.md).
Para portar o kernel, comece pela [interface de arquitetura](../../arch_api_spec.pt-BR.md)
e pelo [guia de portabilidade](../porting/index.md). A disposição dos
registradores e a programação do controlador ficam nessa camada; elas não
definem o que significa o sucesso de uma chamada.

## Reproduza as transições

Com o [ambiente preparado](../getting-started/index.md), execute estes
programas independentes do SDK em `ulmk/` na máquina anfitriã. O executor
usa o contêiner de desenvolvimento e encerra outros que usam a mesma imagem.

```bash
for case_name in notif_timeout sched_order preempt thread_lifecycle ipc_pi irq_stress cap_neg; do
    python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt \
        --test "sdk_suite/$case_name" || break
done
```

Espere `<case_name>: PASS` para cada programa. Os capítulos explicam as
verificações intermediárias. Os programas isolam uma transição por vez;
nenhum mede a latência de ponta a ponta do serviço de amostragem ilustrativo.

## Como revisar uma mudança entre camadas

* **Dê nome à transição.** Encerrar uma thread pode retirar da fila tanto
  um remetente quanto um receptor. Use o papel comum às duas filas e
  explicite as unidades: zero milissegundos pede um tick, não uma espera
  sem prazo.
* **Mantenha os mecanismos com seus responsáveis.** O escalonador escolhe
  a thread; o porte a restaura. O cliente do driver codifica a transferência;
  só o servidor opera o controlador. Teste o formato da mensagem à parte do
  hardware.
* **Confira o que o leitor vai aprender.** Revise headers, os dois idiomas,
  exemplos e fontes dos diagramas contra o mesmo comportamento. Execute os
  exemplos afetados e compare o consumo de memória com a mesma placa,
  toolchain e opções de build. Separe mudanças de comportamento ou de ABI
  da refatoração.

Na raiz do kernel, dentro do contêiner de desenvolvimento, execute
`python3 tools/check_boundaries.py`. Para incluir os repositórios montados,
acrescente `--boards ../ulmk_boards`, `--apps ../ulmk_apps`,
`--amp ../ulmk_assymetric` e `--drivers ../ulmk_userspace_drivers`. Cada
classe precisa de cliente, codec, servidor e teste de conformidade.
Use `--drivers-build DIR` em um build com `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`
para comparar os fontes compilados com o inventário da placa. Use
`--native-build DIR` para o kernel sem drivers.
Erros bloqueiam a verificação. Notas indicam
pontos para revisar, sem exigir reescrita. O verificador analisa includes
diretos e tokens do código, sem expandir macros nem seguir chamadas indiretas.

## Referência

- Kernel: [ulmk_thread_internal.h](../../../kernel/include/ulmk_thread_internal.h) · [ulmk_percpu.h](../../../kernel/include/ulmk_percpu.h)

Comece pela [espera do servidor](syscall.md) ou volte à [visão geral](../overview/index.md).
