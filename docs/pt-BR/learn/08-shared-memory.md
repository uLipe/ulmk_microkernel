# 08 · Duas threads, um bloco de memória

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/learn/08-shared-memory.md)

## Como devolver dados sem copiar o bloco?

Uma thread prepara um bloco de amostras e outra deve processá-lo no próprio
lugar. Passar o endereço informa **onde** estão os dados. Uma concessão
(`grant`) define **quem** pode acessá-los e com quais permissões. Ainda
falta combinar **quando** cada participante pode escrever.

Neste laboratório só a primeira palavra de um bloco muda. Isso permite
acompanhar todo o protocolo com dois valores fáceis de distinguir. O bloco
transporta os dados e dois bits de notificação marcam a passagem da vez.

![O dono concede leitura e escrita, sinaliza o início e recebe a confirmação após a alteração do mesmo bloco](../../assets/diagrams/08-shared-memory.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/08-shared-memory.pt-BR.drawio)

## Experimento: verifique a escrita dos dois lados

Na raiz de `ulmk`, rode o caso do SDK no QEMU RISC-V com uma CPU:

```sh
python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt --test sdk_suite/mem_grant
```

Procure `.ok grant`, `.ok peer_read`, `.ok peer_wrote` e `.ok owner_sees`.
No fim, espere `.ok unmap`, `mem_grant: pass=11 fail=0` e `mem_grant: PASS`.
Uma concessão bem-sucedida, sozinha, ainda não mostraria que a escrita ficou
visível para o dono.

![Console de mem_grant com as verificações de leitura, escrita e observação pelo dono](../../assets/animations/08-shared-memory.gif)

[Transcrição](../../assets/animations/08-shared-memory.txt) · Trecho real com pausas editadas.

## Acompanhe a primeira palavra

Em `tests/sdk_suite/mem_grant/root_thread.c`, leia `ulmk_root_thread` e
`peer_entry` em paralelo:

| Momento | Dono | Outra thread |
|---|---|---|
| Preparação | Mapeia 256 bytes, grava `0xC0FFEE` e publica `g_shared` | Criada com `ULMK_CAP_NONE`, sem herdar a área |
| Entrega | Concede leitura e escrita e sinaliza `0x1` | Aguarda `0x1` antes de ler |
| Processamento | Espera `0x2` | Confere `0xC0FFEE`, grava `0xBEEF` e sinaliza `0x2` |
| Devolução | Confere `page[0] == MAGIC_PEER` | Encerra a execução |

O teste também exige que concessões com endereço nulo ou destinatário já
encerrado falhem. Por isso `.ok grant_dead` indica uma recusa. Depois o dono
desfaz o mapeamento. `volatile` no código não é um mecanismo de exclusão:
o protocolo é que separa os turnos de acesso.

## Exercício: qual verificação é indispensável?

**Hipótese.** Se a outra thread alterasse uma cópia privada, poderia declarar
que escreveu mesmo sem mudar o bloco original.

**Roteiro.** No papel, faça uma coluna para `page[0]` e outra para a cópia.
Comece ambas com `MAGIC_OWNER`. Mude só a cópia, marque `g_peer_wrote` e
siga os três `CHECK` após a espera por `0x2`.

**Confira.** `peer_read` e `peer_wrote` poderiam passar; `owner_sees`
falharia. Compare com a captura. Para verificar o efeito de retirar acesso,
retome o cenário 3 de [isolamento](04-isolation.md).

Consulte a [API de memória](../../api_spec.pt-BR.md) e o
[guia do desenvolvedor](../developer-guide/index.md).
A seguir: [09 · SMP](09-smp.md).
