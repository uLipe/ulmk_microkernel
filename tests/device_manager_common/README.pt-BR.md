# Contratos de display e entrada nos testes do gerenciador de dispositivos

[![Read this documentation in English](../../docs/assets/icons/en.svg)](README.md)

<!-- doc:reference -->

Os simuladores de tela e ponteiro exercitam o protocolo genérico opcional.
Não são os contratos PURE de SCREEN e INPUT. O gerenciador e os cabeçalhos
públicos ficam em `../ulmk_userspace_drivers/`, a partir de `ulmk/`.

## Quais cabeçalhos a compilação usa?

Tanto o [Makefile dos testes unitários](../device_manager_unit/Makefile) quanto
o [caso da suíte do SDK](../sdk_suite/device_manager/Makefile) usam
`$(DRIVERS)/include` e fontes de `$(DRIVERS)/manager`. Por padrão, `DRIVERS`
aponta para o repositório irmão. O SDK compartilhado dispensa o componente.

## O que precisa ficar em sincronia?

| Cabeçalho | Contrato exercitado pelos dispositivos simulados |
|---|---|
| [Display](include/ulmk_device_display.h) | `/dev/dispN`, classe 1. `INFO` devolve largura, altura, bits por pixel, bytes por linha e número de framebuffers. `GET_FB` seleciona o buffer e `ON` liga ou desliga o display. A escrita envia um cabeçalho e, opcionalmente, os retângulos alterados. Se a lista não couber na mensagem, a função solicita o quadro inteiro (`n_rects = 0`). |
| [Entrada](include/ulmk_device_input.h) | `/dev/inputN`, classe 2. A leitura não bloqueante devolve um evento de 8 bytes (`x`, `y`, estado e preenchimento), zero quando não há evento ou um erro negativo. Solto vale 0 e pressionado vale 1. |

Confira a disposição dos campos e os códigos das requisições com os
[simuladores dos testes unitários](../device_manager_unit/protocol_dummy.c)
e os [servidores do QEMU](../sdk_suite/device_manager/root_thread.c). Não
interprete a mensagem do ponteiro como uma sequência de eventos de entrada tipados.

[Gerenciador de dispositivos](../../docs/device_manager_spec.pt-BR.md) ·
[Componentes](../../docs/component_spec.pt-BR.md) ·
[Índice de referência](../../docs/pt-BR/reference/index.md)
