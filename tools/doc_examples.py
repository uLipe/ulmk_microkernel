# SPDX-License-Identifier: MIT
"""Source-backed examples and editorial checks for the bilingual books."""

from pathlib import Path
import re
from urllib.parse import unquote, urlsplit
import xml.etree.ElementTree as ET


EXAMPLE = re.compile(r"<!-- example: ([^\s#]+)(?:#([\w.-]+))? -->")
BOUNDARY = re.compile(r"\s*(?:/\*|#|//)\s*doc:(start|end) ([\w.-]+)\s*(?:\*/)?\s*")
FENCE = re.compile(r"^\s*(```|~~~)(.*)$")
CODE = {"c", "cmake", "dts"}


def is_reference_page(path, text):
    return (path.parts[2:3] == ("reference",)
            or "<!-- doc:reference -->" in text.splitlines()[:6])


def excerpt(root, paths, marker):
    name, region = marker.groups()
    path = Path(name)
    source = root / path
    if path not in paths or not source.resolve().is_relative_to(root.resolve()):
        raise ValueError(f"missing or external example: {name}")
    lines = source.read_text(encoding="utf-8").splitlines()
    bounds = [(i, m[1]) for i, line in enumerate(lines)
              if (m := BOUNDARY.fullmatch(line)) and m[2] == region]
    if region:
        if [kind for _, kind in bounds] != ["start", "end"]:
            raise ValueError(f"missing or ambiguous excerpt: {name}#{region}")
        lines = lines[bounds[0][0] + 1:bounds[1][0]]
    code = "\n".join(line for line in lines if not BOUNDARY.fullmatch(line)).strip("\n")
    if not code.strip() or any(FENCE.match(line) for line in code.splitlines()):
        raise ValueError(f"empty or nested code block: {name}")
    return code


def examples(root, paths, path, text, strict, sync, errors):
    """Read directives only outside fences. Return the rendered page and its source IDs."""
    lines = text.splitlines()
    ids = []
    edits = []
    marker = None
    opening = None
    readme = path in (Path("README.md"), Path("README.pt-BR.md"))
    for i, line in enumerate(lines):
        if opening:
            if line.strip() == opening[1]:
                if marker:
                    try:
                        code = excerpt(root, paths, marker)
                        if code != "\n".join(lines[start:i]).strip("\n"):
                            if sync:
                                edits.append((start, i, code))
                            else:
                                errors.append(f"{path}:{start}: stale example: {marker[0]}")
                    except ValueError as err:
                        errors.append(f"{path}:{start}: {err}")
                marker = opening = None
            continue
        if marker and not line.strip():
            continue
        opening = FENCE.match(line)
        if opening:
            start = i + 1
            lang = opening[2].strip()
            if marker:
                ids.append((lang, marker[0]))
                if not lang:
                    errors.append(f"{path}:{start}: missing example language")
            elif strict and lang in CODE and not is_reference_page(path, text):
                errors.append(f"{path}:{start}: unbound {lang} example")
            continue
        if marker:
            errors.append(f"{path}:{i}: expected fenced example after {marker[0]}")
        marker = EXAMPLE.fullmatch(line.strip())
        if not marker and line.strip().startswith("<!-- example:"):
            errors.append(f"{path}:{i + 1}: malformed example directive")
    if marker:
        errors.append(f"{path}: incomplete example {marker[0]}")
    if strict and readme and not any(lang == "c" for lang, _ in ids):
        errors.append(f"{path}: README needs an inline C example from a runnable source")
    for start, end, code in reversed(edits):
        lines[start:end] = [code]
    return ("\n".join(lines) + "\n" if edits else text), ids


def source_links(path, text, links):
    """Reference chapters, contract pages and explicitly titled reference sections."""
    if is_reference_page(path, text):
        return []
    errors = []
    targets = {}
    for number, url in links:
        link = urlsplit(url)
        dest = Path(unquote(link.path))
        if not link.path or dest.suffix.lower() in (
                ".md", ".png", ".drawio", ".svg", ".gif", ".pdf"):
            continue
        if dest.suffix == ".txt" and dest.name != "CMakeLists.txt":
            continue
        if link.scheme or link.netloc:
            if not re.search(r"/(blob|tree|raw)/", link.path):
                continue
        targets.setdefault(number, []).append(url)
    depth = None
    fence = None
    for number, line in enumerate(text.splitlines(), 1):
        if fence:
            if line.strip() == fence:
                fence = None
            continue
        if block := FENCE.match(line):
            fence = block[1]
            continue
        if heading := re.match(r"^(#{2,6})\s+(.+)", line):
            if depth is None or len(heading[1]) <= depth:
                depth = (len(heading[1]) if heading[2] in ("Reference", "Referência")
                         else None)
        if depth is None:
            for url in targets.get(number, ()):
                errors.append(f"{path}:{number}: source link outside reference: {url}")
    return errors


def diagrams(root, paths):
    errors = []
    for path in sorted(paths):
        if path.parts[:2] not in (("docs", "diagrams"), ("docs", "assets")):
            continue
        if path.suffix == ".png" and "diagrams" in path.parts:
            if path.with_suffix(".drawio") not in paths:
                errors.append(f"{path}: missing draw.io source")
        if path.suffix != ".drawio":
            continue
        png = path.with_suffix(".png")
        if png not in paths:
            errors.append(f"{path}: missing PNG export")
        else:
            with (root / png).open("rb") as image:
                if image.read(16) != b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR":
                    errors.append(f"{png}: invalid PNG header")
        # Older English figures predate the language suffix.
        stem = path.stem.removesuffix(".pt-BR").removesuffix(".en")
        if path.stem.endswith(".pt-BR"):
            peers = (path.with_name(stem + ".en.drawio"), Path("docs/diagrams", stem + ".drawio"))
        else:
            peers = (Path("docs/assets/diagrams", stem + ".pt-BR.drawio"),)
        if not any(peer in paths for peer in peers):
            errors.append(f"{path}: missing translated diagram")
        try:
            tree = ET.parse(root / path)
        except ET.ParseError as err:
            errors.append(f"{path}: {err}")
            continue
        if tree.find(".//mxGraphModel") is None:
            errors.append(f"{path}: expected editable, uncompressed draw.io XML")
        for node in tree.iter():
            colors = re.findall(r"(?:\w*color|background)\s*[:=]\s*([^;\"'<> ]+)",
                                node.get("style", "") + ";" + node.get("value", ""), re.I)
            if "background" in node.attrib:
                colors.append(node.get("background"))
            for color in colors:
                if (color.lower() not in ("none", "default", "black", "white", "transparent")
                        and not re.fullmatch(r"#([0-9a-f]{1,2})\1\1", color, re.I)):
                    errors.append(f"{path}: non-grayscale color {color}")
                    break
    return errors
