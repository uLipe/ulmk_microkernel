#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check each book as an independent checkout. Never fetch external links."""

import argparse
import os
from pathlib import Path
import re
import subprocess
import sys
from urllib.parse import unquote, urlsplit

if __package__:
    from . import doc_examples
else:
    import doc_examples


LABEL = {
    "pt-BR": "Leia esta documentação em Português (Brasil)",
    "en": "Read this documentation in English",
}
SECTIONS = ("overview", "getting-started", "user-guide", "developer-guide",
            "porting", "reference")
LINK = re.compile(r"\]\(([^)\s]+)(?:\s+\"[^\"]+\")?\)|^\s*\[[^]]+\]:\s+(\S+)")


def language(path):
    if path.parts[:2] == ("docs", "pt-BR") or path.name.endswith(".pt-BR.md"):
        return "pt-BR"
    return "en"


def other(path):
    if path.parts[:2] in (("docs", "en"), ("docs", "pt-BR")):
        return Path("docs", "en" if language(path) == "pt-BR" else "pt-BR",
                    *path.parts[2:])
    if language(path) == "pt-BR":
        return path.with_name(path.name[:-len(".pt-BR.md")] + ".md")
    return path.with_suffix(".pt-BR.md")


def button(path):
    peer = other(path)
    lang = language(peer)
    icon = Path("docs/assets/icons") / (lang + ".svg")
    return (f"[![{LABEL[lang]}]({os.path.relpath(icon, path.parent)})]"
            f"({os.path.relpath(peer, path.parent)})")


def parse(text):
    """The books use ATX headings, inline links and fenced code blocks."""
    anchors = set()
    links = []
    outline = []
    fence = None
    for number, line in enumerate(text.splitlines(), 1):
        stripped = line.lstrip()
        if fence:
            if stripped.startswith(fence):
                fence = None
            continue
        if stripped.startswith(("```", "~~~")):
            fence = stripped[:3]
            outline.append(stripped[3:].strip())
            continue
        heading = re.match(r"^#{1,6}\s+(.+)", line)
        if heading:
            outline.append(line.split()[0])
            title = re.sub(r"\[([^]]+)\]\([^)]+\)", r"\1", heading[1])
            slug = re.sub(r"[^\w -]", "", title.lower().strip()).replace(" ", "-")
            candidate = slug
            i = 0
            while candidate in anchors:
                i += 1
                candidate = f"{slug}-{i}"
            anchors.add(candidate)
        anchors.update(re.findall(r'<a\s+(?:name|id)="([^"]+)"', line))
        line = re.sub(r"`[^`]+`", "", line)
        for match in LINK.finditer(line):
            links.append((number, match[1] or match[2]))
    return anchors, links, fence, outline


def check(root, *, guides=False, sync=False):
    files = subprocess.check_output(
        ["git", "-c", f"safe.directory={root}", "ls-files", "-z",
         "--cached", "--others", "--exclude-standard"], cwd=root)
    paths = {Path(p) for p in os.fsdecode(files).split("\0") if p and (root / p).is_file()}
    pages = {p: (root / p).read_text(encoding="utf-8") for p in paths if p.suffix == ".md"}
    errors = doc_examples.diagrams(root, paths) if guides else []
    sources = {}
    changed = []
    for path, text in sorted(pages.items()):
        rendered, sources[path] = doc_examples.examples(
            root, paths, path, text, guides, sync, errors)
        if text != rendered:
            if (root / path).is_symlink():
                errors.append(f"{path}: refusing to rewrite a symlink")
            pages[path] = rendered
            changed.append(path)
    parsed = {p: parse(text) for p, text in pages.items()}
    edges = {p: set() for p in pages}
    dirs = {d for p in paths for d in p.parents}

    for path in [Path("README.md"), *(Path("docs/en", s, "index.md") for s in SECTIONS)]:
        if path not in pages:
            errors.append(f"missing entry: {path}")
    for path, text in sorted(pages.items()):
        lines = text.splitlines()
        peer = other(path)
        if peer not in pages:
            errors.append(f"{path}: missing translation {peer}")
        if not text.startswith("# ") or lines[1:3] != ["", button(path)]:
            errors.append(f"{path}: expected title, blank line and {button(path)}")
        _, links, fence, outline = parsed[path]
        if guides:
            errors.extend(doc_examples.source_links(path, text, links))
        if language(path) == "en" and peer in sources and sources[path] != sources[peer]:
            errors.append(f"{path}: examples differ from {peer}")
        if language(path) == "en" and peer in parsed and outline != parsed[peer][3]:
            errors.append(f"{path}: heading levels or code blocks differ from {peer}")
        if fence:
            errors.append(f"{path}: unclosed {fence} block")
        for number, url in links:
            link = urlsplit(url)
            if link.scheme or link.netloc:
                continue
            dest = Path(os.path.normpath(path.parent / unquote(link.path))) if link.path else path
            at = f"{path}:{number}"
            if dest not in paths and dest not in dirs:
                errors.append(f"{at}: missing or ignored target {url}")
            if dest in pages:
                if dest != peer or number != 3:
                    if language(path) != language(dest):
                        errors.append(f"{at}: cross-language link {url}")
                    edges[path].add(dest)
                if link.fragment and unquote(link.fragment) not in parsed[dest][0]:
                    errors.append(f"{at}: unknown heading {url}")
            if dest.suffix == ".png" and dest.with_suffix(".drawio") not in paths:
                errors.append(f"{at}: missing diagram source for {url}")
            if dest.suffix == ".gif" and dest.with_suffix(".txt") not in paths:
                errors.append(f"{at}: missing transcript for {url}")
            if dest.parts[:3] == ("docs", "assets", "diagrams"):
                if not dest.stem.endswith("." + language(path)):
                    errors.append(f"{at}: wrong diagram language {url}")

    seen = set()
    todo = [Path("README.md"), Path("README.pt-BR.md")]
    while todo:
        path = todo.pop()
        if path not in seen:
            seen.add(path)
            todo.extend(edges.get(path, ()))
    for path in sorted(pages.keys() - seen):
        errors.append(f"{path}: unreachable from its README")
    for path in sorted(pages):
        if language(path) == "en" and other(path) in pages:
            destinations = {other(d) for d in edges[path]}
            for diff in sorted(destinations ^ edges[other(path)]):
                errors.append(f"{path}: translations disagree on link to {diff}")
    for err in errors:
        print(f"{root.name}: {err}", file=sys.stderr)
    if sync and not errors:
        for path in changed:
            (root / path).write_text(pages[path], encoding="utf-8")
            print(f"{root.name}: synchronized {path}")
    print(f"{root.name}: {len(pages)} pages, {sum(len(p[1]) for p in parsed.values())} "
          f"links, {sum(map(len, sources.values()))} examples, {len(errors)} errors")
    return len(errors)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--guides", action="store_true",
                        help="require source-backed tutorials and grayscale diagram pairs")
    parser.add_argument("--sync-examples", action="store_true",
                        help="refresh marked examples in the books (default: check only)")
    parser.add_argument("repositories", type=Path, nargs="*", default=[Path.cwd()])
    args = parser.parse_args()
    sys.exit(int(sum(check(root.resolve(), guides=args.guides, sync=args.sync_examples)
                     for root in args.repositories) != 0))
