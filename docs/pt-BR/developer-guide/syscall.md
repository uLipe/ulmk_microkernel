# Os dois retornos de uma syscall

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/developer-guide/syscall.md)

O servidor iniciou uma conversão no canal 3. Ele chama
`ulmk_notif_wait_timeout(n, 1u, &bits, 20u)` e só vai ler o dispositivo se
a chamada tiver sucesso e o bit 0 estiver ativo. Coloque um breakpoint na
saída da função que trata a espera no kernel. Ela retorna zero, mas o
servidor pode receber `ULMK_ETIMEOUT`. As duas observações são compatíveis.

A função devolve o controle ao kernel quando termina de **registrar** a
espera. O wrapper devolve o controle à aplicação quando o servidor **volta
a executar**. Só há um retorno ao espaço de usuário.

![O wrapper entra no kernel, o roteador registra a espera e a thread retomada recebe o resultado final na saída da trap.](../../assets/diagrams/syscall.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/syscall.pt-BR.drawio)

## Atravesse a fronteira

O invólucro público `ulmk_notif_wait_timeout` em `microkernel.h` usa
`ULMK_SYSCALL_4` para passar o número da syscall e quatro palavras:
o identificador da notificação, a máscara, o endereço de `bits` e o prazo
em milissegundos. A terceira palavra é um endereço, não uma cópia da saída.
O servidor precisa manter essa memória válida durante toda a espera.

`syscall_abi.h` seleciona a convenção
de chamada da arquitetura. Na entrada da trap, a camada de arquitetura
preserva o contexto interrompido e entrega o mesmo número e vetor de
argumentos a `ulmk_kern_trap_syscall`.
As interrupções locais permanecem mascaradas durante a execução do kernel.
Por isso, uma syscall bloqueante não pode ficar aqui à espera de uma
interrupção local.

`ulmk_syscall_router` rejeita
números fora da faixa e chamadas feitas de dentro de um callback de IRQ
instalado por `attach`. As permissões dependem da operação: esperar uma
notificação dispensa privilégio de driver; vincular a fonte exige esse
privilégio e `ULMK_CAP_IRQ`. O roteador encaminha a espera para
`ulmk_kern_notif_wait_timeout`, que converte as palavras da ABI nos tipos
usados pela implementação.

## Acompanhe as duas saídas

Em `notif.c`, `notif_wait_timeout_impl`
converte o prazo de milissegundos para ticks uma única vez. Zero milissegundos
equivale a um tick. Um prazo fora do intervalo falha antes de consumir os bits
pendentes. A partir daí, esperas com e sem prazo seguem o mesmo registro.

* **O sinal já chegou.** Se `n` contém `0x5`, a máscara `0x1` consome só
  o bit 0. O servidor recebe `bits = 1`; o bit 2 continua pendente. Não
  há temporizador a cancelar.
* **O sinal ainda não chegou.** A função guarda a máscara e
  `notif_bits_outptr` no TCB, marca a thread como `BLOCKED`, registra quem
  espera e confere os bits de novo. Se nenhum corresponder à máscara,
  `ulmk_timeout_arm_ticks` insere o prazo da thread na
  roda de temporizadores. A função
  já pode retornar zero sem escrever em `bits`.

Antes de devolver o resultado, a arquitetura chama
`ulmk_kern_sched_dispatch(false)`. Se o servidor continua bloqueado, o
escalonador escolhe outra thread. Agora
há dois caminhos para concluir a espera:

| Quem chega primeiro | O que muda antes de tornar o servidor apto a executar |
|---|---|
| `notif_signal_impl` | Consome os bits correspondentes, remove o registro de espera, cancela o prazo e escreve pelo ponteiro salvo. |
| `notif_wait_timeout_cb` | Confere se a thread ainda espera, remove o registro e define `block_status = ULMK_ETIMEOUT`. |

A espera só pode terminar uma vez. Em SMP, a CPU0 ordena o registro, o
sinal e a expiração, mesmo que o servidor execute em outra CPU. O ACK
interno pode, portanto, chegar quando ainda não há amostra.

## Conclua a trap original

Quando o servidor volta à CPU,
`ulmk_kern_syscall_ret_resolve` primeiro
consome um eventual `block_status` diferente de zero e limpa os ponteiros
de saída salvos. Caso contrário, um `syscall_wake_ret` válido pode substituir
a palavra do roteador, como ocorre quando uma notificação vence uma recepção
combinada. Sem essas substituições, vale a palavra original. O wrapper
entrega o resultado como `int`. Em caso de erro, um valor antigo de `bits`
não indica uma nova amostra.

Compare com `ulmk_thread_self()`: a função já pode fornecer o TID definitivo
na hora. Mesmo assim, a saída ainda verifica se outra thread deve executar.
Procure `ulmk_kern_trap_syscall` nos portes para ARM,
RISC-V e TriCore
para conferir a mesma ordem de chamadas.

O caso de timeout do SDK
deixa a notificação sem sinal de propósito. A 1 kHz, 20 ms equivalem a
20 ticks em `ulmk_ms_to_ticks`. Esse é o
prazo solicitado em ticks, não uma garantia de quando o servidor voltará à
CPU. O contador de ciclos do roteador também não inclui o tempo fora da
CPU depois da decisão de escalonamento.

## Referência

- API: [microkernel.h](../../../include/ulmk/microkernel.h) · [syscall_nr.h](../../../include/ulmk/syscall_nr.h) · [syscall_abi.h](../../../include/ulmk/syscall_abi.h)
- Kernel: [kernel_main.c](../../../kernel/kernel_main.c) · [syscall_router.c](../../../kernel/syscall/syscall_router.c) · [notif.c](../../../kernel/notif/notif.c) · [timer_wheel.c](../../../kernel/time/timer_wheel.c) · [sched.c](../../../kernel/sched/sched.c) · [sleep.c](../../../kernel/time/sleep.c)
- Portes: [arm](../../../arch/arm/arch.c) · [riscv](../../../arch/riscv/arch.c) · [tricore](../../../arch/tricore/arch.c)
- SDK: [notif_timeout](../../../tests/sdk_suite/notif_timeout/root_thread.c)

[Guia](index.md) · A seguir: [A vida de uma thread](threads.md)
