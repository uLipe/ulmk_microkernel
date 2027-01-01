# 11 · O que o relógio mediu?

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/learn/11-timing.md)

## Uma chamada rápida garante uma resposta rápida?

Imagine um cliente que pede uma leitura de sensor. O kernel entrega a
mensagem, o servidor espera o dispositivo e, ao final, responde. O custo de
processar a chamada no kernel e o tempo até o cliente receber a leitura são
duas medidas válidas para perguntas diferentes.

Chame de **latência** o intervalo entre o pedido do cliente e a chegada
da resposta. Se a mesma operação leva 40, 43 e 49 µs em três tentativas,
a diferença entre a maior e a menor latência é 9 µs. Essa é uma forma de
expressar a variação, ou *jitter*. Os números são ilustrativos: o relatório
desta aula mede só o trecho dentro do kernel.

WCET significa *worst-case execution time*, o pior tempo de execução sob
condições definidas. O maior valor de uma amostra é o maior **observado**.
Ele não garante um limite para todas as entradas, estados de cache e cargas
possíveis. Vamos aprender a ler o relatório sem confundir essas duas ideias.

![A seção medida no kernel é só uma parte da linha do tempo entre pedido e resposta do cliente](../../assets/diagrams/11-timing.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/11-timing.pt-BR.drawio)

## Experimento: leia uma linha de cada vez

Na raiz de `ulmk`, com `../ulmk_apps/`, use o QEMU RISC-V com **um hart**:

```sh
python3 tools/dev.py tests silicon --board boards/qemu_riscv_virt --test silicon_wcet
```

Procure `SILICON_WCET: REPORT`, `unit=cpu_cycles slot=kern_pure` e
`n=8 tol%=10 floor=` seguido do piso adotado. Localize `thread_self`,
`ep_call` e `mem_map_size_o1`. Se todas as verificações passarem, o programa
imprime `SILICON_WCET: PASS`. Em caso de falha, procure `o1=0` e mensagens
de erro antes do resumo.

![Relatório silicon_wcet com amostras de chamadas de sistema e verificação de tolerância](../../assets/animations/11-timing.gif)

[Transcrição](../../assets/animations/11-timing.txt) · Trecho real com pausas editadas.

`tools/dev.py` habilita a instrumentação e usa `-icount shift=0` neste caso.
Apesar do rótulo `cpu_cycles`, no emulador o contador avança com as instruções
virtuais. Não converta os números em microssegundos de uma TC275. No QEMU
com SMP, os harts compartilham o relógio virtual e o executor pula este caso.

## Do contador à estatística

Cada thread pode associar a si um slot privado. `seq` distingue amostras
sucessivas. `delta = (end - begin) - blocked` mede o trecho instrumentado:

<!-- example: include/ulmk/syscall_wcet.h#slot -->
```c
struct ulmk_syscall_wcet_slot {
	uint32_t magic;
	uint32_t seq;
	uint32_t nr;
	/*
	 * delta   = (end - begin) - blocked  — pure router/handler cycles
	 * blocked = legacy mid-handler switch pause (0 with deferred
	 *           trap-exit switch; ctx switch is outside begin..end)
	 * Wall of the timed section is end - begin (== delta when blocked=0).
	 */
	uint32_t delta;
	uint32_t begin;
	uint32_t end;
	uint32_t blocked;
};
```

1. Com a troca de contexto na saída da trap, a espera pela resposta fica
   fora desse trecho. A ausência de `blk=` não prova que o cliente nunca
   bloqueou.
2. O coletor silicon faz uma chamada de aquecimento e depois registra oito
   amostras para `thread_self`. `stats_from_samples` calcula mínimo, média
   inteira e máximo. `emit_row` imprime esses três valores separados por
   barras.
3. Cuidado com as linhas especiais. `mem_map_size_o1` traz **três médias**,
   para 64, 256 e 1024 bytes, comparadas com a primeira. `thread_exit` tem
   zeros porque a chamada não retorna, não porque seja gratuita.

## Exercício: refaça a decisão

**Hipótese.** É possível prever o campo `o1` de `thread_self` com a própria
linha e o piso do cabeçalho.

**Roteiro.** Copie mínimo, média e máximo. Calcule a tolerância como o maior
entre `floor` e 10% da média arredondados para baixo. Subtraia a tolerância
da média e depois some-a à média para obter os dois limites.

**Confira.** Se mínimo e máximo estiverem dentro do intervalo, inclusive nas
bordas, espere `o1=1`. Compare com `o1_ok`. Essa verificação mede dispersão
nas condições ensaiadas; não demonstra complexidade constante nem garante
o prazo do cliente.

## Próximo passo

Volte ao [ping-pong](03-ipc.md) e desenhe onde começaria e terminaria uma
medida de ida e volta. Identifique as esperas que o relatório do kernel não
inclui. Use o [guia do desenvolvedor](../developer-guide/index.md) e a
[referência](../reference/index.md) para planejar a medição. Consulte também
o [índice da trilha](index.md).
