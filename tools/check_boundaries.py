#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check production source boundaries, optionally including sibling checkouts.

Run from the dev container: python3 tools/check_boundaries.py
Optional: --boards ../ulmk_boards --apps ../ulmk_apps --amp ../ulmk_assymetric

Inspect direct dependencies in all conditional branches, without expanding
macros or requiring generated headers. This is not a transitive call graph.
Long bodies, adjacent boolean arguments, port names in kernel comments and
documentation drift are hints only. MMIO checks target register helpers, CMSIS access
and volatile address casts in client files, not arbitrary pointer aliases.
"""

import argparse
from collections import Counter
import os
from pathlib import Path
import re
import sys


# Existing fallbacks only, never blanket exemptions for a file or directory.
LEGACY_WEAK = {
    ("ulmk", "arch/tricore/arch.c", "ulmk_board_cpu_endinit_clear"):
        "QEMU has no CPU EndInit; silicon supplies the real hook",
    ("ulmk", "arch/tricore/arch.c", "ulmk_board_cpu_endinit_set"):
        "QEMU has no CPU EndInit; silicon supplies the real hook",
    ("ulmk", "arch/tricore/board_wdt_early_stub.S", "ulmk_board_wdt_disable_early"):
        "early boot fallback for boards without watchdog setup",
    ("ulmk", "stub/board_timer_stub.c", "board_timer_start"):
        "boardless timer stub returns an invalid TID",
    ("ulmk", "stub/board_timer_stub.c", "board_timer_sleep_us"):
        "boardless timer stub has no hardware clock",
    ("boards", "tc275_lite/board_printk_stub.c", "ulmk_sim_exit"):
        "silicon trap for integration tests without a simulator",
}

TOKEN = re.compile(
    r"""//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|->|\w+|\S""", re.S)
CONCRETE = re.compile(
    r"__(?:arm__|thumb__|ARM_ARCH\w*|riscv\w*|tricore\w*|TRICORE\w*|mfcr|mtcr)|"
    r"pcxi|mstatus|mepc|(?:csa|tricore|riscv)_\w+|"
    r"(?:ULMK_(?:ARCH_|CONFIG_)?(?:ARM(?:V[78]M)?|RISCV|TRICORE|CSA)|"
    r"ULMK_ARCH_(?:NVIC|CSFR|CSR)|CSFR|NVIC)(?:_\w+)?")
MMIO = re.compile(r"(?:mmio_(?:read|write)\w*|REG_(?:READ|WRITE|SET_BIT|CLR_BIT)|"
                  r"read[bwl]|write[bwl]|MMIO(?:8|16|32|64)?|REG(?:8|16|32|64))")
REGISTER = re.compile(r"0[xX]\w+|[A-Z]\w*_(?:BASE|REG|ADDR|STATUS|CTRL|DATA|EN)\d*")
PORT_TERM = re.compile(r"\b(?:TriCore|RISC-V|Cortex-M\w*|ARMv[78]\w*|PCXI|CSA|"
                       r"FCX|NVIC|GPSR|CLINT|MRET|RFE|PMP)\b", re.I)
REGISTER_HEADER = re.compile(r"(?:Ifx\w+|stm32\w+|core_cm\d+|\w+_regs?)\.h")


def tokens(source, comment_report=None):
    """Keep literals atomic and retain physical locations across C line splices."""
    lines = [1]
    parts = []
    for number, line in enumerate(source.splitlines(keepends=True), 1):
        if line.endswith("\\\n"):
            parts.append(line[:-2])
        else:
            parts.append(line)
            lines.append(number + 1)
    text = "".join(parts)
    row = end = 0
    for match in TOKEN.finditer(text):
        row += text.count("\n", end, match.start())
        word = match[0]
        if word.startswith(("/*", "//")):
            if comment_report and (term := PORT_TERM.search(word)):
                comment_report(lines[row + word.count("\n", 0, term.start())],
                               "port-comment", term[0])
        else:
            yield lines[row], word
        row += word.count("\n")
        end = match.end()


def sources(root):
    for base, dirs, files in os.walk(root):
        # Vendor code, generated output and test doubles are not production code.
        dirs[:] = sorted(d for d in dirs if not d.startswith(".") and
                         d not in {"deps", "build", "tests", "tools", "vendor", "openocd"})
        for name in sorted(files):
            path = Path(base, name)
            if path.suffix in {".c", ".h", ".s", ".S"} and not path.is_symlink():
                yield path.relative_to(root)


def forbidden_include(path, header, headers):
    layer = path.parts[0]
    if layer not in {"kernel", "arch"}:
        dependency = Path(os.path.normpath(header))
        if "client" in path.stem.split("_") and REGISTER_HEADER.fullmatch(dependency.name):
            return True
        if path.suffix == ".h" and "include" in path.parts and "private" not in path.parts:
            return ("private" in dependency.parts or "kernel" in dependency.parts or
                    dependency.name.endswith("_internal.h"))
        return False

    target = "kernel" if layer == "arch" else "arch"
    # Accept the port-neutral include spelling, not a particular port's path.
    for base in (path.parent, Path()):
        resolved = Path(os.path.normpath(base / header))
        if resolved.parts[:1] == (target,):
            return True
        if resolved in headers[layer]:
            return False
    if header in {"ulmk_arch.h", "arch_config.h", "ulmk_syscall_abi.h"}:
        return False
    return any(os.path.normpath(header) == p.name for p in headers[target])


def weak_symbol(words, i, assembly):
    word = words[i]
    if assembly and word == "." and words[i + 1] in {"weak", "weakref"}:
        return words[i + 2] if words[i + 3] != "," else ".weak"
    if word == "#" and words[i + 1:i + 3] == ["pragma", "weak"]:
        return words[i + 3]
    if word == "__WEAK" or (word == "weak" and words[i - 3:i] == ["gnu", ":", ":"]):
        return word
    if word not in {"__attribute__", "__attribute"}:
        return None
    depth = 0
    weak = False
    for j in range(i + 1, len(words)):
        depth += (words[j] == "(") - (words[j] == ")")
        if depth == 2 and words[j] in {"weak", "__weak__", "weakref"}:
            weak = True
        if not depth:
            if weak:
                # Only a prefix attribute with a simple return type can
                # match a legacy exception. All other forms fail closed.
                return words[j + 2] if words[j + 3] == "(" else word
            break
    return None


def client_mmio(words, i):
    word = words[i]
    if words[i + 1] == "(":
        if MMIO.fullmatch(word):
            return True
        if word in {"rd", "wr"} and (words[i + 2].isupper() or
                                    REGISTER.fullmatch(words[i + 2])):
            return True
    if (words[i + 1] == "->" and words[i + 2].isupper() and
            re.fullmatch(r"(?:GPIO|UART|USART|SPI|I2C|TIM|DMA|ADC|NVIC|SCB)\w*", word)):
        return True
    # Volatile shared RAM is legal. Look for a pointer cast to a register
    # address, not just a qualifier or the presence of an address in an IPC.
    if word == "volatile":
        for j in range(i + 1, min(i + 7, len(words) - 1)):
            if words[j] in {";", "=", ","}:
                break
            if words[j] == ")" and words[j - 1] == "*":
                k = j + 1
                if words[k:k + 3] == ["(", "uintptr_t", ")"]:
                    k += 3
                while words[k] == "(":
                    k += 1
                return bool(REGISTER.fullmatch(words[k]))
    return False


def inspect(path, source, headers, report):
    layer = path.parts[0]
    items = list(tokens(source, report if layer == "kernel" else None))
    words = [word for _, word in items] + [""] * 6
    client = "client" in path.stem.split("_")
    assembly = path.suffix.lower() == ".s"
    braces = 0
    start = None
    for i, (line, word) in enumerate(items):
        next_word = words[i + 1]
        if word == "#" and next_word == "include":
            header = words[i + 2]
            if header == "<":
                j = i + 3
                while j < len(items) and items[j][0] == line and words[j] != ">":
                    j += 1
                header = "".join(words[i + 3:j])
            elif header.startswith('"'):
                header = header[1:-1]
            else:
                continue
            if forbidden_include(path, header, headers):
                report(line, "include", header)
        inline_asm = word in {"asm", "__asm", "__asm__"} and '""' not in words[i + 1:i + 4]
        if layer == "kernel" and (CONCRETE.fullmatch(word) or inline_asm):
            report(line, "concrete-arch", word)
        if client and client_mmio(words, i):
            report(line, "client-mmio", word)
        symbol = weak_symbol(words, i, assembly)
        if symbol:
            report(line, "weak", symbol)

        if (word in {"true", "false"} and next_word == "," and
                words[i + 2] in {"true", "false"} and words[i - 1] in {"(", ","}):
            report(line, "boolean-pair", f"{word}, {words[i + 2]}")
        if word == "{":
            if not braces and i and words[i - 1] == ")":
                start = line
            braces += 1
        elif word == "}":
            braces = max(0, braces - 1)
            if not braces and start:
                if line - start + 1 > 60:
                    report(start, "long-body", f"{line - start + 1} lines")
                start = None
    return {word for i, (_, word) in enumerate(items)
            if word.startswith("ulmk_arch_") and words[i + 1] == "("}


def check(root, repo):
    paths = list(sources(root))
    headers = {layer: {p for p in paths if p.parts[0] == layer and p.suffix == ".h"}
               for layer in ("kernel", "arch")}
    counts = Counter()
    interface = set()

    def report(line, rule, detail):
        location = f"{repo}/{path}:{line}"
        if rule in {"long-body", "boolean-pair", "docs-arch", "port-comment"}:
            counts["notes"] += 1
            print(f"{location}: note [{rule}] {detail}")
        elif rule == "weak" and (repo, str(path), detail) in LEGACY_WEAK:
            counts["legacy"] += 1
        else:
            counts["errors"] += 1
            print(f"{location}: error [{rule}] {detail}", file=sys.stderr)

    for path in paths:
        names = inspect(path, (root / path).read_text(), headers, report)
        if path.parts[0] == "arch" and path.name == "ulmk_arch.h":
            interface.update(names)
    if repo == "ulmk":
        for page in sorted([*root.glob("README*.md"), *(root / "docs").rglob("*.md")]):
            path = page.relative_to(root)
            seen = set()
            for number, line in enumerate(page.read_text().splitlines(), 1):
                for name in re.findall(r"\b(ulmk_arch_\w+)\s*\(", line):
                    if name not in interface and name not in seen:
                        report(number, "docs-arch", f"{name} absent from ulmk_arch.h")
                        seen.add(name)
    print(f"{repo}: {len(paths)} sources, {counts['legacy']} legacy weak, "
          f"{counts['notes']} notes, {counts['errors']} errors")
    return counts["errors"]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--boards", type=Path)
    parser.add_argument("--apps", type=Path)
    parser.add_argument("--amp", type=Path)
    args = parser.parse_args()
    errors = check(Path(__file__).resolve().parents[1], "ulmk")
    for repo, root in vars(args).items():
        if root:
            if not root.is_dir():
                parser.error(f"missing {repo} directory: {root}")
            errors += check(root, repo)
    sys.exit(int(errors != 0))
