# Como editar os livros do uLmk

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/editorial/index.md)

O Markdown é a fonte de `ulmk`, `ulmk_apps`, `ulmk_boards`,
`ulmk_userspace_drivers` e `ulmk_assymetric`. Ao mudar um comportamento, inclua os dois idiomas na
mesma revisão. Deixe de fora dependências de terceiros e notas privadas de projeto.

## Dê uma função a cada página

| Local | Pergunta do leitor | Deixe de fora |
|---|---|---|
| README e visão geral | Que problema isso resolve? | Configuração de uma placa, nomes de registradores, medições |
| Primeiros passos | Consigo reproduzir um resultado visível? | Plataformas alternativas, lista completa de opções |
| Guia de uso | Como modifico o exemplo com segurança? | Implementação do kernel |
| Guia de desenvolvimento | Quem controla o estado e por onde passa a execução? | Instalação |
| Portabilidade | Que hipóteses mudam no meu hardware? | Promessas de versão |
| Referência | Qual é o contrato, o limite ou o resultado medido? | Expectativas sem verificação |

Abra a aula com um problema cujo resultado o aluno possa tentar prever.
Explique a ideia, desenhe a troca, execute o exemplo, mostre a saída real,
acompanhe a implementação e mude uma variável. Termine com uma forma de
conferir o resultado e um link para o contrato. Diferencie uma ilustração
conceitual do registro exato de uma execução. O leitor deve concluir a tarefa
sem procurar uma implementação semelhante nem interpretar um teste. Reserve
links para fontes e testes ao capítulo de referência ou a uma seção com o
título `## Referência`. Em especificações autônomas, insira
`<!-- doc:reference -->` logo após o botão de idioma. Um tutorial não é
uma especificação.

## Publique um exemplo testado

Mostre a menor chamada útil no README principal, incluindo quem chama, como
tratar falhas e o resultado esperado. Mantenha o exemplo completo compilável
no mesmo repositório. Antes do bloco `c`, `cmake` ou `dts`, insira
`<!-- example: examples/demo.c#use -->` com o caminho real a partir da raiz.
Delimite o trecho no fonte com `/* doc:start use */` e `/* doc:end use */`
em linhas separadas (`# doc:start use` e `# doc:end use` em CMake).
Omita `#use` para incluir o arquivo inteiro. Use os mesmos seletores nos dois idiomas.

Por exemplo, em `ulmk/` no contêiner, com acesso de escrita ao repositório de drivers:

```sh
python3 -B tools/docs.py --sync-examples ../ulmk_userspace_drivers
python3 -B tools/docs.py --guides ../ulmk_userspace_drivers
```

Só o primeiro comando atualiza o Markdown. O segundo rejeita divergências,
código sem fonte associado nos guias principais, links de implementação fora
de lugar e diagramas sem fonte ou fora da escala de cinza. Compile e execute
a lição à parte.

## Mantenha o mesmo caminho nos dois idiomas

O inglês é o padrão. Forme pares com `README.md` e `README.pt-BR.md` e com
`docs/en/<seção>/<página>.md` e `docs/pt-BR/<seção>/<página>.md`. Preserve
os endereços técnicos existentes: `nome.md` e `nome.pt-BR.md` lado a lado.
Copie o botão de uma página vizinha na mesma profundidade e aponte para o
capítulo correspondente. Use um título H1, uma linha vazia e então o botão.
Deve ser possível chegar a cada versão pelo README do respectivo idioma.

Consulte o [glossário compartilhado](../glossary/index.md). Apresente o termo
antes da sigla. Traduza a explicação, preservando identificadores, comandos e
saídas reais. Dentro do repositório use links relativos, nomes explícitos de
arquivos Markdown e âncoras do idioma correto. Para repositórios opcionais,
escreva o caminho como código: o leitor pode ter só um deles. Assim, um
futuro gerador de HTML consegue identificar os pares sem outra cópia do conteúdo.

## Figuras e console

Edite as formas nativas do `.drawio` em `docs/assets/diagrams/` e exporte
`nome.en.png` e `nome.pt-BR.png`. Use fundo branco, cabeçalhos em cinza-escuro,
notas em cinza-claro, linhas escuras e rótulos curtos com verbos. Nos diagramas
de sequência, o tempo avança de cima para baixo. Use setas contínuas na ida e
tracejadas na volta. Numere as etapas. Mantenha a ordem dos participantes nos
dois idiomas e confira a imagem na largura em que será lida.

Execute os exemplos no contêiner de desenvolvimento. Identifique o alvo, as
opções e a saída esperada. Em placa física, diferencie compilação, gravação
e saída serial. Guarde o trecho real em `docs/assets/animations/nome.txt`
ao lado da reprodução `nome.gif`. Use texto legível, descrição alternativa
e link para a transcrição. Avise se editou as pausas. Nunca deduza o tempo
de execução a partir da animação.

## Antes de pedir revisão

Na raiz de `ulmk/`, com a [imagem de desenvolvimento](../getting-started/index.md) disponível:

```sh
docker run --rm -v "$PWD:/workspace:ro" -w /workspace \
  ulipe-microkernel:dev python3 tools/docs.py
```

Para uma mudança conjunta, prepare os quatro repositórios vizinhos e as
dependências das duas placas. A partir de `ulmk/`, reproduza as verificações
da CI com os repositórios montados para leitura:

```sh
docker run --rm --network none --pull=never -v "$PWD:/workspace:ro" -w /workspace \
  -v "$(realpath ../ulmk_apps):/ulmk_apps:ro" \
  -v "$(realpath ../ulmk_boards):/ulmk_boards:ro" \
  -v "$(realpath ../ulmk_assymetric):/amp:ro" \
  -v "$(realpath ../ulmk_userspace_drivers):/ulmk_userspace_drivers:ro" \
  ulipe-microkernel:dev sh -ec '
    python3 -B tools/test_docs.py
    python3 -B tools/docs.py --guides . /ulmk_apps /ulmk_userspace_drivers /ulmk_boards /amp
    python3 -B tools/test_doc_recipes.py drivers /ulmk_userspace_drivers
    ULMK=/workspace python3 -B tools/test_doc_recipes.py boards /ulmk_boards
    python3 -B tools/test_doc_recipes.py amp /amp
  '
```

Espere zero erros de documentação. Os testes montam os arquivos em um
diretório temporário a partir de blocos idênticos em inglês e português.
Confira a leitura e a reversão da partida do GPIO, nove clientes simulados,
duas imagens CAN linkadas, `ADD: sum=42`, `ADD: open=-5` e os testes nativos
e QEMU aprovados. Não há gravação em placa. Peça a um novo leitor que repita
cada tarefa sem consultar a implementação. Registre a primeira etapa que
faltou, corrija-a e repita a experiência.

O verificador consulta a lista de arquivos do Git,
inclusive os novos que não estão ignorados. Confere pares, botões, navegação,
links e âncoras locais, fontes dos diagramas e transcrições. Use links Markdown
diretos, títulos com `#` e blocos de código delimitados. A ferramenta não
consulta links externos, avalia a tradução nem executa comandos. Leia as duas
versões e rode o exemplo documentado antes de encerrar a revisão.

---

[ulmk](../../../README.pt-BR.md) · [Referência](../reference/index.md) · [Glossário](../glossary/index.md)
