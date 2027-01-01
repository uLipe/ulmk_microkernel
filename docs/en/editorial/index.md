# Editing the uLmk books

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/editorial/index.md)

Markdown is the source for `ulmk`, `ulmk_apps`, `ulmk_boards`,
`ulmk_userspace_drivers` and `ulmk_assymetric`. Treat a behavior change and both language updates as one
review. Leave third-party checkouts and private design notes alone.

## Give each page one job

| Location | Reader's question | Leave out |
|---|---|---|
| README and overview | What problem does this solve? | Board-specific setup, register names, timings |
| Getting started | Can I reproduce one visible result? | Optional platforms, exhaustive flags |
| User guide | How do I change the example safely? | Kernel internals |
| Developer guide | Who owns the state and where does control go? | Installation steps |
| Porting | Which assumptions change on my hardware? | Release claims |
| Reference | What exactly is the contract, limit or measured result? | Unverified expectations |

Start a lesson with a problem the reader can predict. Explain the idea,
draw the exchange, run it, show the actual output, trace the implementation,
then change one variable. End with a check and a link to the relevant contract.
Distinguish a conceptual diagram from an exact trace. A reader must be able
to finish the task without finding a similar implementation or interpreting
a test. Keep links to source files and tests in the reference chapter or
in a section titled `## Reference`. For standalone specifications, put
`<!-- doc:reference -->` immediately after the language button. A tutorial
is not a specification.

## Publish a tested example

Show the smallest useful call in the root README, including the caller,
error path and expected result. Put the complete buildable example in the
same repository. Before its fenced `c`, `cmake` or `dts` block, insert
`<!-- example: examples/demo.c#use -->` with the actual repository-relative
path. Delimit the source with `/* doc:start use */` and `/* doc:end use */`
on separate lines (`# doc:start use` and `# doc:end use` in CMake).
Omit `#use` to embed the whole file. Use identical selectors in both books.

For example, from `ulmk/` inside the container with a writable driver checkout:

```sh
python3 -B tools/docs.py --sync-examples ../ulmk_userspace_drivers
python3 -B tools/docs.py --guides ../ulmk_userspace_drivers
```

Only the first command updates the Markdown. The second rejects drift,
unbound code in the main guides, misplaced implementation links and missing
or non-grayscale diagram sources. Build and run the lesson separately.

## Keep the same route in both languages

English is the default. Pair `README.md` with `README.pt-BR.md` and
`docs/en/<section>/<page>.md` with `docs/pt-BR/<section>/<page>.md`.
Keep existing technical URLs: `name.md` and `name.pt-BR.md` side by side.
Copy the language button from a neighboring page at the same depth and
point it at the exact counterpart. Use one H1, one blank line and then
the button. Both versions must be reachable from their own README.

Use the [shared vocabulary](../glossary/index.md). Explain a new term before
using its abbreviation. Translate the explanation, not identifiers, commands
or observed console text. Keep links relative within a repository, use
explicit Markdown filenames and translate local anchors. Name optional
sibling paths as code; a reader may have only one checkout. These conventions
let a future HTML builder discover the language pair without a second copy
of the content.

## Figures and console

Edit the native `.drawio` shapes in `docs/assets/diagrams/` and export both
`name.en.png` and `name.pt-BR.png`. Use white paper, charcoal headers, pale
gray notes, dark lines and short verb labels. Sequence time runs downward;
solid arrows go forward and dashed arrows go back. Number the steps. Keep
the same actor order in both languages. Review the export at reading width.

Run examples in the development container. Identify target, options and
expected exit. For a physical board, separate build, flash and serial output.
Keep the actual excerpt as `docs/assets/animations/name.txt` beside a `name.gif`
replay. Keep console text legible, use alt text, link the transcript and say
when pauses were changed. Never infer execution time from the animation.

## Before requesting review

From `ulmk/`, with the [development image](../getting-started/index.md) available:

```sh
docker run --rm -v "$PWD:/workspace:ro" -w /workspace \
  ulipe-microkernel:dev python3 tools/docs.py
```

For a coordinated change, prepare the four siblings and the dependencies of
both boards. From `ulmk/`, repeat the CI checks with read-only checkouts:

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

Expect zero documentation errors. The recipe tests assemble matching
English and Portuguese blocks in a temporary directory. Look for GPIO
readback and rollback, nine simulated clients, two linked CAN images,
`ADD: sum=42`, `ADD: open=-5` and passing native and QEMU tests. No board
is flashed. Ask a new reader to repeat each task without looking at the
implementation. Record the first missing step, fix it and repeat.

The checker uses Git's file list, including new
non-ignored files. It checks counterpart pages, buttons, navigation, local
links and anchors, diagram sources and transcripts. Use inline Markdown links,
ATX headings and fenced examples. It does not fetch external links, evaluate
translation quality or run commands. Read both pages and run the documented
example before calling the change complete.

---

[ulmk](../../../README.md) · [Reference](../reference/index.md) · [Glossary](../glossary/index.md)
