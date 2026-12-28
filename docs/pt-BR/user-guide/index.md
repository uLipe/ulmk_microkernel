# Da primeira mensagem a um serviço

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/user-guide/index.md)

Você já executou um programa que termina. Um servidor de dispositivo precisa
ficar pronto para o próximo pedido. Antes de escrever o servidor, decida quem
vai iniciá-lo, o que ele pode acessar e como o cliente aguarda a resposta.

## 1. Escolha o ponto de entrada

Abra o [registro do componente](../../../components/hello_world/CMakeLists.txt).
`SOURCES` inclui a aplicação e seu código de inicialização. `ROOT_THREAD`
identifica o componente que fornece `ulmk_root_thread()`. Outro serviço pode
fazer parte da mesma imagem sem definir uma segunda root. Crie uma função de
inicialização para ele e chame-a a partir da root existente, depois de iniciar
os serviços de que ele depende. Não é preciso criar um `main()`.

Para experimentar, faça uma cópia de `components/hello_world` dentro de
`components/` e mude o `NAME` para `my_console`. Repita a
[primeira compilação](../getting-started/index.md) trocando
`--component hello_world` por `--component my_console`. Mantenha
`--no-components`: as duas cópias definem o mesmo ponto de entrada. Mude a
mensagem na cópia e veja se a nova linha aparece. O [guia de componentes](../../component_spec.pt-BR.md)
explica como o projeto encontra cada componente e como separar um serviço
reutilizável do código que o inicia.

## 2. Decida o que delegar

Os atributos de thread no [cabeçalho público](../../../include/ulmk/microkernel.h)
permitem escolher as permissões na criação. Antes de divulgar o identificador
ou esperar pela thread, confira os dois retornos de erro de `ulmk_thread_create()`:
`tid == ULMK_TID_INVALID` e `(int32_t)tid == ULMK_EPERM`. O segundo indica
que o chamador não tinha permissão para criar a thread.

| Intenção | Como preencher os atributos |
|---|---|
| Cliente comum, sem capabilities delegadas | `ULMK_PRIV_USER`, `.caps = ULMK_CAP_NONE`, `.resource_mask = 0` |
| Driver de um banco de registradores | `ULMK_PRIV_DRIVER`, permissões necessárias, incluindo `ULMK_CAP_MAP_PERIPH`, e o bit do recurso correspondente ao banco |
| Herdar da thread criadora | As duas máscaras em zero. As áreas existentes seguem as regras de herança; threads de usuário não herdam mapeamentos de MMIO. |

Zerar os dois campos **não** significa pedir um conjunto vazio de permissões.
O kernel compara o subconjunto pedido com o que a thread criadora possui.
Receber a descrição de um recurso informa que ele existe, não que você pode usá-lo.

## 3. Escolha como trocar os dados

Para um pedido curto, use um endpoint: o cliente envia a mensagem e espera a
resposta. Para avisar que a transferência acabou, use uma notificação. Para
compartilhar um buffer, conceda acesso antes de avisar a outra thread. Um
ponteiro só informa o endereço. Defina quem pode escrever e espere o último
usuário terminar antes de revogar o acesso ou liberar a memória.

No [exemplo de compartilhamento](../../../tests/sdk_suite/mem_grant/root_thread.c),
compare `g_shared = page` com `ulmk_mem_grant()`. A atribuição divulga o
endereço. A chamada permite que outra thread, criada sem herdar áreas, use
a memória. Ela escreve um valor diferente no buffer. Assim o proprietário
consegue verificar a troca inteira, não só o retorno de uma syscall.

## 4. Deixe a falha visível

Teste o pedido que funciona, um destino inválido e o encerramento do servidor.
Se o serviço nem chegou a iniciar, informe o erro na inicialização. Um cliente
esperando para sempre pode dar a impressão de que o escalonador parou.
Mesmo durante a depuração, deixe o acesso aos registradores com o servidor.

[Crie uma aplicação](../../application_development_guide.pt-BR.md) ·
[Localize um serviço pelo nome](../../device_manager_spec.pt-BR.md) ·
[Acompanhe a chamada dentro do kernel](../developer-guide/index.md)

---

[ulmk](../../../README.pt-BR.md) · [Referência](../reference/index.md) · [Glossário](../glossary/index.md)
