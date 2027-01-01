# Delegação e isolamento

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/developer-guide/memory.md)

Troque o pedido de uma amostra por 128 amostras de 16 bits. Os 256 bytes
já não cabem em uma mensagem IPC. O servidor precisa programar o dispositivo
e gravar as amostras. O cliente precisa ler as amostras, mas não deve ter
acesso ao dispositivo. Como os dois podem usar os mesmos bytes sem
compartilhar todos os seus direitos?

Separe quatro questões. Um **ID de recurso** identifica um recurso da
placa. Uma **capability** autoriza uma classe de operações. Uma **área**
registra um intervalo e suas permissões para uma thread. Uma **janela**
é o mecanismo da arquitetura que efetiva o acesso na CPU em execução.
Conhecer o endereço base não resolve nenhuma questão de permissão.

![A raiz delega recursos selecionados ao servidor, que mapeia uma região, concede acesso restrito ao cliente e depois o revoga.](../../assets/diagrams/memory.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/memory.pt-BR.drawio)

## Dê ao servidor o que ele precisa

Nas placas com descoberta de recursos, `ulmk_kern_main`
copia a máscara de recursos do boot para a raiz. Em
`microkernel.h`, `ulmk_boot_resource(info, id)`
confere se o ID está na máscara antes de devolver o descritor. A placa
atribui IDs estáveis de 0 a 63; pode haver lacunas na tabela. O descritor
não é um mapeamento.

No exemplo, a raiz seleciona os IDs do dispositivo e de `USER_HEAP` em
`resource_mask` do servidor. Seleciona `ULMK_CAP_MAP_PERIPH` e
`ULMK_CAP_HEAP`, além de `ULMK_CAP_IRQ` se o próprio servidor vincular a
linha. Cria o servidor com privilégio de driver. Um cliente que só recebe
uma concessão do heap pode começar com `ULMK_CAP_NONE` e máscara vazia.

Leia `ulmk_kern_thread_spawn` com atenção:

* `caps = 0` significa `ULMK_CAP_INHERIT`. Com a máscara de recursos vazia,
  a thread herda as capabilities, os IDs e as áreas da criadora, exceto
  áreas de MMIO se a filha tiver privilégio de usuário. Zerar os atributos
  não é pedir o mínimo de permissões.
* Uma seleção explícita não herda áreas. Valem as capabilities pedidas que
  a criadora também possui; pedir IDs fora do conjunto da criadora faz a
  criação falhar. `ULMK_CAP_NONE` exige máscara vazia.
* Depois da criação, `ulmk_cap_grant` exige privilégio de driver e
  `ULMK_CAP_GRANT_CAP`. Só acrescenta capabilities que a thread concedente
  possui. Não acrescenta IDs nem cria mapeamentos.

## Transforme a autorização em uma área

`ulmk_mem_map_resource(id, perms)` recebe um ID, não uma máscara de bits.
`physical_area` verifica se o recurso foi
delegado e qual é seu tipo. MMIO exige privilégio de driver e
`ULMK_CAP_MAP_PERIPH`; memória física compartilhada exige `ULMK_CAP_MAP_SHARED`.
Um mapeamento por endereço precisa caber inteiro em um único recurso
delegado do tipo certo. Mapeamentos de dados exigem leitura, podem permitir
escrita e não aceitam execução. O wrapper público devolve `NULL` em caso
de falha.

`USER_HEAP` é diferente: o kernel não permite mapear o banco inteiro por ID.
Para `ulmk_malloc(256)`, o alocador em espaço de usuário
arredonda o tamanho para a granularidade da arquitetura e propõe uma faixa
explícita. `claim_area` confere a delegação do banco, os limites e o
alinhamento; `claim_range` reserva as unidades em um mapa de bits. Duas
threads podem propor o mesmo endereço, mas só uma consegue reservá-lo.
Com `ULMK_ENOSPC`, o alocador tenta outra posição. Sem o banco, a alocação
devolve `NULL`.

`ulmk_area_insert` impede sobreposição entre
áreas da mesma thread. Nos portes que informam o endereço da falha,
`ulmk_kern_mem_fault` confere o acesso e carrega uma janela calculada por
`ulmk_area_window`. O arredondamento nunca pode avançar sobre a alocação
vizinha. Portes com `ULMK_ARCH_MPU_EAGER_PHYS` fixam uma área física na
troca de contexto; uma segunda área física resulta em `ULMK_ENOSPC` no
kernel. O registro de áreas por si só não garante isolamento físico em uma
placa que expõe o banco por uma janela compartilhada.

## Empreste as amostras, não o dispositivo

Depois de preencher o bloco, o servidor chama
`ulmk_mem_grant(buf, 256u, sender, ULMK_PERM_READ)`. Confira se o retorno é
`ULMK_OK` antes de responder com o endereço e o tamanho dos dados. O cliente
ganha outra referência à mesma memória, não uma cópia. As permissões ficam
limitadas às da origem. Para MMIO ou memória física compartilhada, o
destinatário também precisa do ID e da autoridade de mapeamento correspondentes.

A implementação atual procura a **base exata** e concede a **área inteira**;
`size` não recorta uma janela menor. Não guarde dados alheios ao pedido
nessa alocação, nem na sobra do alinhamento. Combine uma mensagem de
liberação para o servidor saber quando o cliente terminou a leitura.

* `ulmk_mem_revoke(buf, sender)` verifica a relação de origem e remove a
  subárvore do destinatário. O servidor mantém a área. `ulmk_free(buf)`
  desfaz o mapeamento de origem e todas as concessões derivadas. A remoção
  do mapeamento também usa a base, não o tamanho.
* O encerramento da thread é diferente. `ulmk_area_set_release` remove as
  áreas da thread que sai sem revogar as descendentes. O bloco continua
  vivo até desaparecer a última referência.
* Antes da reutilização, `mem_settle` aguarda,
  sem segurar o lock de áreas, que as CPUs afetadas invalidem as janelas
  ativas. Só então `release_claim` pode zerar o bloco sem referências e
  liberar os bits da reserva.

Compare a alocação no heap
e a revogação remota.
A distinção essencial é entre remover um registro e garantir que nenhuma
CPU ainda consiga usar o acesso antigo.

## Referência

- Kernel: [kernel_main.c](../../../kernel/kernel_main.c) · [thread.c](../../../kernel/thread/thread.c) · [mem.c](../../../kernel/mem/mem.c) · [area.c](../../../kernel/mem/area.c)
- API: [microkernel.h](../../../include/ulmk/microkernel.h)
- Espaço de usuário: [heap.c](../../../components/ulmk_heap/heap.c)
- SDK: [mem_heap](../../../tests/sdk_suite/mem_heap/root_thread.c) · [smp_mem_shootdown](../../../tests/sdk_suite/smp_mem_shootdown/root_thread.c)

[Guia](index.md) · Continue com [responsabilidades e medições em SMP](../../smp_spec.pt-BR.md)
