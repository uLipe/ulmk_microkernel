# Da interrupção ao driver

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/developer-guide/irq.md)

A primeira conversão funciona. A seguinte estoura o prazo. Antes de
investigar a temporização, pergunte quem reabriu a fonte de interrupção
depois da primeira amostra. O kernel consegue entregar um evento sem saber
como eliminar a condição que o gerou. O driver sabe eliminá-la, mas precisa
de tempo de CPU para isso.

O contrato padrão divide o trabalho: a rotina de interrupção (ISR) mascara
a fonte e sinaliza uma notificação. Um servidor no espaço de usuário atende
o dispositivo e confirma a interrupção. O cliente só envia
[pedidos por IPC](ipc.md); sua thread nunca opera o dispositivo.

![A interrupção chega ao kernel, que mascara a fonte e sinaliza uma notificação; o driver atende o dispositivo e confirma a interrupção.](../../assets/diagrams/irq.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/irq.pt-BR.drawio)

## Prepare a rota antes de iniciar a operação

A raiz inicializa um servidor por instância do dispositivo. Dê à thread
que fará o vínculo `ULMK_PRIV_DRIVER` e `ULMK_CAP_IRQ`; conceda ao servidor
[acesso ao dispositivo](memory.md) em separado. Mantenha o endpoint, a
notificação e o estado do dispositivo associados à instância.

1. Crie uma notificação com `ulmk_notif_create()` e confira se o resultado
   difere de `ULMK_NOTIF_INVALID`. Mantenha a notificação viva enquanto o
   vínculo fizer referência a ela.
2. Vincule a linha da placa ao **índice** 0 com `ulmk_irq_bind(line, n, 0u)`.
   Use `ulmk_irq_bind_hw` quando a placa fornecer um registrador de fonte
   específico. Só depois de estabelecer o vínculo chame `ulmk_irq_enable(line)`.
   Confira os dois retornos antes de aceitar pedidos.
3. O servidor inicia a conversão e espera com a **máscara** `1u << 0`,
   usando `ulmk_notif_wait` ou a [variante com prazo](syscall.md). Passar
   o índice 0 como máscara não selecionaria bit algum.

O auxiliar do SDK usado por `irq_stress` vincula uma linha e só a habilita
depois que o vínculo dá certo:

<!-- example: tests/sdk_suite/irq_stress/root_thread.c#bind-line -->
```c
static int bind_enable(uint8_t srpn, ulmk_notif_t n, uintptr_t src)
{
	int rc;

	rc = ulmk_irq_bind_hw(srpn, n, IRQ_BIT_IDX, src);
	if (rc != ULMK_OK)
		return rc;
	return ulmk_irq_enable(srpn);
}
```

Em `irq.c`, `ulmk_kern_irq_bind` rejeita com
`ULMK_EINVAL` uma linha duplicada, a linha zero ou um índice acima de 31.
Se a tabela de vínculos estiver cheia, devolve `ULMK_ENOSPC`. O vínculo
nasce desabilitado; habilitá-lo é uma decisão separada. Se a placa exigir
uma etapa extra de roteamento, o kernel chama a
função da placa ao criar o vínculo. O
cliente nunca programa o controlador de interrupções.

## O que a interrupção entrega

A camada de arquitetura passa a linha a `ulmk_kern_irq_dispatch`. Uma
linha sem vínculo ou desabilitada não gera notificação. No caminho normal,
a rotina mascara a fonte **antes** de sinalizar. Sem isso, um dispositivo
que sinaliza por nível poderia pedir outra interrupção a cada retorno,
sem dar ao servidor a oportunidade de eliminar a causa.

`notif_signal_impl` combina o bit com a
palavra de pendências por OR. Se a conversão terminou antes da espera,
o bit fica guardado para o servidor. Se ele já espera, o kernel consome
os bits de interesse, preenche a saída, cancela um eventual prazo e
enfileira a thread. O [escalonador](threads.md) pode trocar de contexto
na saída da ISR. As IRQs locais permanecem desabilitadas na rotina; não
é preciso elevar a prioridade de hardware para escalonar o servidor.

Uma notificação tem lugar para uma única thread à espera e um conjunto
de bits, não um contador. Ativar o bit 0 duas vezes antes do consumo
ainda resulta em `1`. Se várias amostras puderem se acumular, consulte
os metadados do dispositivo ou do buffer para saber quantas estão prontas.
Não fique em espera ativa pela próxima amostra.

## Elimine a causa e só então reabra a fonte

Se a espera tiver sucesso, confira o bit, recolha o resultado e limpe a
condição na ordem exigida pelo dispositivo. Depois, chame `ulmk_irq_ack(line)`
e confira o retorno antes de responder ao cliente. `ulmk_kern_irq_ack`
confirma a interrupção no controlador e reabre a fonte de um vínculo comum
somente se ele continuar logicamente habilitado. Um ACK tardio não pode
desfazer uma desabilitação explícita.

A falta de ACK explica o silêncio na segunda conversão. Já reabrir a
linha com a causa ainda ativa pode gerar interrupções repetidas. Um
timeout não confirma a IRQ nem prova que o dispositivo parou: resolva a
operação pendente antes de atribuir um evento tardio a outro pedido.
Compare a sequência de prontidão, espera e ACK no
caso de estresse de IRQ do SDK.

## A exceção restrita: attach

Quando um requisito de latência comprovado por medição exigir ação imediata,
`ulmk_irq_attach` requer `ULMK_CONFIG_IRQ_ATTACH`, privilégio de driver e
`ULMK_CAP_IRQ`. O vínculo criado tem uma notificação própria no bit 0.
O callback executa no contexto do kernel: apenas algumas operações de
registrador de duração limitada, sem syscall, laço, log, bloqueio, manutenção
de cache ou rotina do fabricante. Retornar `true` pede ao kernel que confirme
a interrupção e sinalize; `false` deixa a confirmação e o rearme a cargo do
callback, sem emitir sinal. O trabalho do serviço fica na thread do driver.
`ulmk_irq_detach` desfaz o `attach` e destrói sua notificação, não um
vínculo comum. Veja o caso de attach do SDK.

## Referência

- Kernel: [irq.c](../../../kernel/irq/irq.c) · [notif.c](../../../kernel/notif/notif.c)
- API: [board.h](../../../include/ulmk/board.h)
- SDK: [irq_stress](../../../tests/sdk_suite/irq_stress/root_thread.c) · [irq_attach](../../../tests/sdk_suite/irq_attach/root_thread.c)

[Guia](index.md) · A seguir: [Delegação e isolamento](memory.md)
