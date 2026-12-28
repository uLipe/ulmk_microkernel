# Como editar os quatro livros

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/editorial/index.md)

O Markdown é a fonte de `ulmk`, `ulmk_apps`, `ulmk_boards` e
`ulmk_assymetric`. Ao mudar um comportamento, inclua os dois idiomas na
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
conceitual do registro exato de uma execução.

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

Para uma mudança conjunta, com os outros três repositórios ao lado:

```sh
docker run --rm -v "$PWD:/workspace:ro" -w /workspace \
  -v "$(realpath ../ulmk_apps):/ulmk_apps:ro" \
  -v "$(realpath ../ulmk_boards):/ulmk_boards:ro" \
  -v "$(realpath ../ulmk_assymetric):/ulmk_assymetric:ro" \
  ulipe-microkernel:dev python3 tools/docs.py . /ulmk_apps /ulmk_boards /ulmk_assymetric
```

[O verificador](../../../tools/docs.py) consulta a lista de arquivos do Git,
inclusive os novos que não estão ignorados. Confere pares, botões, navegação,
links e âncoras locais, fontes dos diagramas e transcrições. Use links Markdown
diretos, títulos com `#` e blocos de código delimitados. A ferramenta não
consulta links externos, avalia a tradução nem executa comandos. Leia as duas
versões e rode o exemplo documentado antes de encerrar a revisão.

---

[ulmk](../../../README.pt-BR.md) · [Referência](../reference/index.md) · [Glossário](../glossary/index.md)
