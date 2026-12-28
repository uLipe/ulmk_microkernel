# Contratos de display e entrada nos testes do gerenciador de dispositivos

[![Read this documentation in English](../../docs/assets/icons/en.svg)](README.md)

Estes dois cabeçalhos permitem que a CI do kernel exercite as classes de
dispositivos sem baixar `ulmk_apps`. São cópias para testes. O cadastro genérico
e o protocolo de IPC pertencem ao
[`ulmk_device_manager`](../../components/ulmk_device_manager/include/ulmk_device.h).
As definições oficiais de cada classe ficam em `ulmk_apps/ulmk_device_classes/include/`.

## Quais cabeçalhos a compilação usa?

Tanto o [Makefile dos testes unitários](../device_manager_unit/Makefile) quanto
o [caso da suíte do SDK](../sdk_suite/device_manager/Makefile) escolhem **um único
diretório**, nesta ordem:

1. `../ulmk_apps/ulmk_device_classes/include`, a partir da raiz do repositório do kernel.
2. `/ulmk_apps/ulmk_device_classes/include`, na montagem do contêiner.
3. [As cópias locais](include/), se nenhum dos diretórios anteriores existir.

A escolha vale para o diretório inteiro, não para cada arquivo. Uma cópia
incompleta de `ulmk_apps` pode ocultar os dois cabeçalhos locais. Se o resultado
local divergir da CI, confira primeiro o caminho passado ao compilador com `-I`.

## O que precisa ficar em sincronia?

| Cabeçalho | Contrato exercitado pelos dispositivos simulados |
|---|---|
| [Display](include/ulmk_device_display.h) | `/dev/dispN`, classe 1. `INFO` devolve largura, altura, bits por pixel, bytes por linha e número de framebuffers. `GET_FB` seleciona o buffer e `ON` liga ou desliga o display. A escrita envia um cabeçalho e, opcionalmente, os retângulos alterados. Se a lista não couber na mensagem, a função solicita o quadro inteiro (`n_rects = 0`). |
| [Entrada](include/ulmk_device_input.h) | `/dev/inputN`, classe 2. A leitura não bloqueante devolve um evento de 8 bytes (`x`, `y`, estado e preenchimento), zero quando não há evento ou um erro negativo. Solto vale 0 e pressionado vale 1. |

Quando o contrato de uma classe mudar, compare os dois cabeçalhos com os
arquivos de mesmo nome em `ulmk_apps`, incluindo a disposição dos campos, os
códigos das requisições e as funções inline. Revise em conjunto os
[simuladores dos testes unitários](../device_manager_unit/protocol_dummy.c)
e os [servidores do QEMU](../sdk_suite/device_manager/root_thread.c). O caso
do SDK compila `registry.c` e `client.c` diretamente, embora o SDK também
distribua a biblioteca do gerenciador.

[Gerenciador de dispositivos](../../docs/device_manager_spec.pt-BR.md) ·
[Componentes](../../docs/component_spec.pt-BR.md) ·
[Índice de referência](../../docs/pt-BR/reference/index.md)
