# O que muda quando o driver tem sua própria thread?

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/overview/index.md)

Imagine um coletor de dados e um menu de configuração usando a mesma porta
serial. Se os dois escreverem direto no hardware, o menu pode mudar a taxa de
transmissão no meio de uma amostra. Um mutex ajuda se ambos seguirem a regra.
Mas quem escreveu por engano no registrador talvez nem tenha passado pelo mutex.

## Uma thread fica responsável pela porta

Dê acesso à porta a um único driver. Para o coletor e o menu, ofereça uma forma
de pedir o serviço. Cada um chama uma pequena função C que monta uma mensagem.
O driver recebe a mensagem, executa a operação e responde. Só ele precisa
mapear os registradores da porta. Essa troca é uma forma de **comunicação
entre processos**, ou IPC.

![O cliente aguarda enquanto o servidor recebe o pedido e responde pelo kernel](../../assets/diagrams/ipc.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/ipc.pt-BR.drawio)

Enquanto espera, o cliente não ocupa a CPU. Se a porta estiver ocupada, o
driver também pode esperar uma notificação de interrupção. Nesse intervalo,
o escalonador pode colocar outra thread pronta para executar. A notificação
avisa que algo aconteceu; os bytes que o driver vai transmitir podem estar
em outro lugar.

## Quem escolhe o driver?

O kernel entrega o controle à primeira thread da aplicação, a *root thread*.
Ela recebe os recursos descritos pela placa e cria as demais threads. Pode
dar a uma delas permissão para mapear a porta e deixar as outras sem essa
permissão. A aplicação decide qual driver atende cada cliente. O kernel
verifica se o pedido de mapeamento respeita as permissões.

Isso vale mesmo quando o sistema inteiro está em um único executável (ELF).
Normalmente, a memória de código do usuário permite leitura e execução, mas
não escrita. A memória de dados permite escrita, mas não execução. Dados
estáticos podem ser compartilhados: **uma variável global não é um buffer
privado**. Para controlar o acesso a um buffer, use um mapeamento privado e
conceda ao destinatário as permissões necessárias. A quantidade de janelas
de proteção e o alinhamento dependem do hardware.

## Mapa do sistema

Exemplo de organização. A lista de serviços e as regiões de memória dependem da configuração.

![Como o driver da UART recebe pedidos e notificações](../../assets/diagrams/microkernel_philosophy.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/microkernel_philosophy.pt-BR.drawio)

## Quanto custa?

Com um conjunto fixo de prioridades, o escalonador por bitmap escolhe a
prioridade pronta em tempo constante. Isso não limita a duração do pedido
inteiro: o cliente pode esperar uma interrupção, um servidor ou outra CPU.
Ao [interpretar medições](../reference/index.md), separe esses intervalos.

[Experimente imprimir uma linha](../getting-started/index.md) ou [acompanhe o caminho do IPC](../developer-guide/ipc.md).

---

[ulmk](../../../README.pt-BR.md) · [Referência](../reference/index.md) · [Glossário](../glossary/index.md)
