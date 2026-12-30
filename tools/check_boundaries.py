#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check production source boundaries, optionally including sibling checkouts.

Run from the dev container: python3 tools/check_boundaries.py
Optional: --boards ../ulmk_boards --apps ../ulmk_apps --amp ../ulmk_assymetric
          --drivers ../ulmk_userspace_drivers
For a native CMake build with CMAKE_EXPORT_COMPILE_COMMANDS=ON, also use
--native-build DIR to inspect enabled components, compile commands and link map.
Use --drivers-build DIR for a build with the portable PWM and I2C servers.

Inspect direct dependencies in all conditional branches, without expanding
macros or requiring generated headers. This is not a transitive call graph.
Long bodies, adjacent boolean arguments, port names in kernel comments and
documentation drift are hints only. MMIO checks target register helpers, CMSIS access
and volatile address casts, not arbitrary pointer aliases.
"""

import argparse
from collections import Counter, defaultdict
import json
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
}

TOKEN = re.compile(
    r"""//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|->|\w+|\S""", re.S)
CONCRETE = re.compile(
    r"__(?:arm__|thumb__|ARM_ARCH\w*|riscv\w*|tricore\w*|TRICORE\w*|mfcr|mtcr)|"
    r"pcxi|mstatus|mepc|(?:csa|tricore|riscv)_\w+|"
    r"(?:ULMK_(?:ARCH_|CONFIG_)?(?:ARM(?:V[78]M)?|RISCV|TRICORE|CSA)|"
    r"ULMK_ARCH_(?:NVIC|CSFR|CSR)|CSFR|NVIC)(?:_\w+)?")
MMIO = re.compile(r"(?:mmio_(?:read|write)\w*|REG_(?:READ|WRITE|SET_BIT|CLR_BIT)|"
                  r"(?:READ|WRITE|MODIFY)_REG|read[bwl]|write[bwl]|"
                  r"(?:MMIO|REG)(?:8|16|32|64)?|(?:rd|wr)(?:8|16|32|64))")
REGISTER = re.compile(r"0[xX]\w+|[A-Z]\w*_(?:BASE|REG|ADDR|STATUS|CTRL|DATA|EN)\d*")
PORT_TERM = re.compile(r"\b(?:TriCore|RISC-V|Cortex-M\w*|ARMv[78]\w*|PCXI|CSA|"
                       r"FCX|NVIC|GPSR|CLINT|MRET|RFE|PMP)\b", re.I)
REGISTER_HEADER = re.compile(
    r"(?:Ifx\w+|stm32\w+|core_cm\d+|cmsis\w*|illd\w*|board_ll|\w+_regs?)\.h", re.I)
VENDOR = re.compile(
    r"(?:Ifx\w+|IFX\w+|MODULE_\w+|STM32\w+|(?:LL|HAL)_\w+|\w+_TypeDef)")
DM = re.compile(
    r"\b(?:ulmk_(?:dev_\w+|device(?:_\w+)?|open|read|write|close|ioctl|"
    r"(?:disp|screen|input|gpio|adc|can|pwm|uart|i2c|spi)_\w+)|board_devices(?:_\w+)?|"
    r"\w+_dm(?:_\w+)?|_?ulmk_board_has_dev_mgr)\b|ulmk_device_(?:manager|classes)", re.I)
COMPONENT = "ulmk_userspace_drivers"
RETIRED_COMPONENT = re.compile(r"\bulmk_device_(?:manager|classes)\b")
START_TYPES = {"ulmk_device_desc", "ulmk_device_binding", "ulmk_device_start_t"}
SERVER_PROTOCOL = {"ulmk_dev_ops", "ulmk_dev_serve", "ULMK_CAN_LOOPBACK",
                   "ulmk_can_decode_filter"}
DRIVER_API = re.compile(r"ulmk/(?:driver|screen|input|gpio|adc|can|pwm|uart|i2c|spi"
                        r"|spi_backend)\.h")
SHARED_ROOTS = {"common", "portable", "classes"}
BUILD_FILES = {"CMakeLists.txt", "Makefile"}


def native_scope(repo, path):
    if "components" in path.parts and (repo == "boards" or path.parts[0] == "boards"):
        return False
    if repo == "ulmk":
        return path.parts[0] in {"kernel", "arch", "include", "stub", "boards", "drivers",
                                 "cmake", "CMakeLists.txt"}
    return repo == "boards"


def driver_root(path):
    """Keep the board in the identity: two kits can both have an i2c driver."""
    if len(path.parts) >= 3 and path.parts[0] in SHARED_ROOTS:
        return Path(*path.parts[:2])
    if "drivers" in path.parts:
        i = path.parts.index("drivers")
        if len(path.parts) > i + 2 and path.parts[i + 1] != "common":
            return Path(*path.parts[:i + 2])
    return None


def private_import(path, header, headers):
    dependency = Path(os.path.normpath(header))
    owner = driver_root(path)
    resolved = Path(os.path.normpath(path.parent / header))
    if resolved in headers["local"]:
        return False
    if dependency.name == "device_internal.h":
        return True
    owners = headers["private"]
    target = driver_root(resolved)
    if dependency.parts[:1] == ("drivers",):
        target = driver_root(dependency)
        if target and owner:
            target = owner.parent.parent / target
    if (target and target.parts[0] in SHARED_ROOTS and
            dependency.name.startswith("_") and len(dependency.parts) > 1):
        return not owner or owner.name != target.name
    if target and ({"src", "private"} & set(dependency.parts)):
        return owner != target
    if dependency.name in owners:
        if len(dependency.parts) == 2 and dependency.name.startswith("_"):
            return not owner or dependency.parts[0] != owner.name
        if owner and owner.parts[0] in SHARED_ROOTS:
            return all(other.name != owner.name for other in owners[dependency.name])
        if not owner:
            return True
        allowed = {owner, *(Path(root, owner.name) for root in SHARED_ROOTS)}
        return not (allowed & owners[dependency.name])
    if owner and dependency.name.endswith("_internal.h"):
        return dependency.name != f"{owner.name}_internal.h"
    return False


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


def sources(root, repo):
    for base, dirs, files in os.walk(root):
        relative = Path(base).relative_to(root)
        # The BSP owns the CMake glue directly in deps/, not vendor subtrees.
        dirs[:] = sorted(d for d in dirs if not d.startswith(".") and
                         d not in {"build", "tools", "vendor", "openocd"} and
                         (d != "deps" or repo == "boards") and
                         (d != "tests" or (repo == "apps" and relative == Path())))
        if relative.name in {"deps", "tests"}:
            dirs.clear()
        for name in sorted(files):
            path = Path(base, name)
            if path.is_symlink() or (relative.name == "tests" and
                                     name not in {"dirty.c", "panel.c", "Makefile"}):
                continue
            if (path.suffix in {".c", ".h", ".s", ".S", ".cmake", ".mk"} or
                    name in BUILD_FILES):
                yield relative / name


def forbidden_include(path, header, headers):
    layer = path.parts[0]
    if layer not in {"kernel", "arch"}:
        dependency = Path(os.path.normpath(header))
        if path.suffix == ".h" and "include" in path.parts and "private" not in path.parts:
            return ("private" in dependency.parts or "kernel" in dependency.parts or
                    (driver_root(path) and ("src" in dependency.parts or
                                            dependency.name.startswith("_"))) or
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
    if word == "_Pragma" and words[i + 1] == "(" and re.match(r'"\s*weak\b', words[i + 2]):
        return words[i + 2]
    if word == "#" and words[i + 1:i + 3] == ["pragma", "weak"]:
        return words[i + 3]
    if word in {"__WEAK", "__weak"} or (
            word in {"weak", "weakref"} and words[i - 3:i] == ["gnu", ":", ":"]):
        return word
    if word not in {"__attribute__", "__attribute"}:
        return None
    depth = 0
    weak = False
    for j in range(i + 1, len(words)):
        depth += (words[j] == "(") - (words[j] == ")")
        if depth == 2 and words[j] in {"weak", "__weak__", "weakref", "__weakref__"}:
            weak = True
        if not depth:
            if weak:
                # Only a prefix attribute with a simple return type can
                # match a legacy exception. All other forms fail closed.
                return words[j + 2] if words[j + 3] == "(" else word
            break
    return None


def register_access(words, i):
    word = words[i]
    if word == "ULMK_MMAP_PERIPH":
        return True
    if words[i + 1] == "(":
        if MMIO.fullmatch(word):
            return True
        if word in {"rd", "wr"}:
            return True
    if (words[i + 1] == "->" and words[i + 2].isupper() and
            re.fullmatch(r"(?:GPIO|UART|USART|SPI|I2C|TIM|DMA|ADC|NVIC|SCB|RCC|"
                         r"EXTI|LTDC|FDCAN|QUADSPI|regs?)\w*", word)):
        return True
    # Volatile shared RAM is legal. Look for a pointer cast to a register
    # address, not just a qualifier or the presence of an address in an IPC.
    if word == "volatile":
        for j in range(i + 1, min(i + 7, len(words) - 1)):
            if words[j] in {";", "=", ","}:
                break
            if words[j] == ")" and words[j - 1] == "*":
                k = j + 1
                while words[k] == "(":
                    k += 3 if words[k + 1:k + 3] == ["uintptr_t", ")"] else 1
                return bool(REGISTER.fullmatch(words[k]))
    return False


def inspect_build(source, report, native, discovery):
    # Keep line numbers when removing CMake bracket comments.
    source = re.sub(r"#\[(=*)\[.*?\]\1\]", lambda m: "\n" * m[0].count("\n"),
                    source, flags=re.S)
    source_local = False
    for line, text in enumerate(source.splitlines(), 1):
        text = text.partition("#")[0]
        if re.match(r"\s*set_property\s*\(\s*SOURCE\b", text, re.I):
            source_local = True
        if match := (DM if native else RETIRED_COMPONENT).search(text):
            report(line, "native-dm", match[0])
        if native and COMPONENT in text.lower() and (not discovery or re.search(
                r"\bset\s*\(\s*ULMK_COMP_ulmk_userspace_drivers_ENABLED\b", text, re.I)):
            report(line, "native-dm", COMPONENT)
        # Source-local options are checked against their actual translation
        # unit in compile_commands.json, e.g. the I2C server's board codec.
        match = re.search(r"drivers/[\w-]+/(?:src|private)/?(?=[\";\s)]|$)", text)
        if match and not source_local:
            report(line, "driver-private", match[0])
        if ")" in text:
            source_local = False


def inspect(repo, path, source, headers, report):
    layer = path.parts[0]
    native = native_scope(repo, path)
    if native and (match := DM.search(str(path))):
        report(1, "native-dm", match[0])
    if path.name in BUILD_FILES or path.suffix in {".cmake", ".mk"}:
        discovery = ((repo == "ulmk" and path == Path("CMakeLists.txt")) or
                     (repo == "boards" and path == Path("common/drivers.cmake")))
        inspect_build(source, report, native, discovery)
        return set()
    items = list(tokens(source, report if layer == "kernel" else None))
    words = [word for _, word in items] + [""] * 6
    driver = driver_root(path)
    binding = repo == "boards" and (driver or path == Path("common/start.c") or
                                    path.name == "board_services.c")
    role = None
    if "client" in path.stem.split("_"):
        role = "client"
    elif (driver or "portable" in path.parts) and "server" in path.stem.split("_"):
        role = "server"
    elif driver and path.suffix == ".h" and "include" in path.parts:
        role = "api"
    elif driver and (path.name in {"_protocol.h", "_hardware.h", "_server.h"} or
                     path.name.endswith("_internal.h")):
        role = "contract"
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
            if native and not binding and DRIVER_API.fullmatch(header):
                report(line, "native-dm", header)
            if (forbidden_include(path, header, headers) or
                    (role and REGISTER_HEADER.fullmatch(Path(header).name))):
                report(line, "include", header)
            elif (layer != "tests" and (driver or native or repo in {"apps", "boards"})
                  and private_import(path, header, headers)):
                report(line, "driver-private", header)
        if (native and (DM.fullmatch(word) or word.startswith('"/dev/')) and
                not (binding and word in START_TYPES) and
                not (binding and role == "server" and word in SERVER_PROTOCOL)):
            report(line, "native-dm", word)
        if native and word.startswith('"') and words[i - 1] == "include" and DM.search(word):
            report(line, "native-dm", word)
        inline_asm = word in {"asm", "__asm", "__asm__"} and '""' not in words[i + 1:i + 4]
        if layer == "kernel" and (CONCRETE.fullmatch(word) or inline_asm):
            report(line, "concrete-arch", word)
        if role and register_access(words, i):
            report(line, f"{role}-mmio", word)
        if role and VENDOR.fullmatch(word):
            report(line, f"{role}-hal", word)
        if (driver and role in {"client", "server"} and word == "words" and
                (repo != "drivers" or driver in headers["codecs"]) and
                words[i - 1] in {".", "->"} and next_word in {"[", "="}):
            report(line, "ipc-layout", "move wire fields to the private codec")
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


def check(root, repo, paths, owners):
    headers = {layer: {p for p in paths if p.parts[0] == layer and p.suffix == ".h"}
               for layer in ("kernel", "arch")}
    headers["private"] = owners
    headers["codecs"] = {p.parent for p in paths if p.name == "_protocol.h"}
    headers["local"] = {p for p in paths if p.suffix == ".h" and not driver_root(p)}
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
        names = inspect(repo, path, (root / path).read_text(), headers, report)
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


def check_commands(path, source, board, drivers):
    try:
        commands = json.loads(source)
        units = {Path(item["file"]) for item in commands}
    except (ValueError, KeyError, TypeError):
        units = set()
    if not units:
        print(f"{path}: empty or invalid compilation database", file=sys.stderr)
        return 1
    errors = 0
    for item in commands:
        file = Path(item["file"])
        command = item.get("command") or " ".join(item.get("arguments", []))
        if board and str(board / "deps") + "/" in command:
            if (not file.is_relative_to(board) or file.name == "client.c" or
                    (board.name == "witte_linum" and file.name == "server.c")):
                print(f"{file}: error [vendor-private] unexpected board SDK path",
                      file=sys.stderr)
                errors += 1
        for driver in re.findall(r"(?:-I|-isystem)\s*\"?(?:[^\s\"]*/)?"
                                 r"drivers/([\w-]+)/(?:src|private)(?=/|\s|\"|$)", command):
            if (f"/drivers/{driver}/" not in str(file) and
                    f"/{COMPONENT}/classes/{driver}/" not in str(file)):
                print(f"{file}: error [driver-private] {driver} include path", file=sys.stderr)
                errors += 1
    if drivers and board and board.name in {"tc275_lite", "witte_linum"}:
        for pilot in ("pwm", "i2c"):
            for unit in (board.parent.parent / COMPONENT / "classes" / pilot / "server.c",
                         board / "drivers" / pilot / "src/hardware.c"):
                if unit not in units:
                    print(f"{path}: missing pilot source: {unit}", file=sys.stderr)
                    errors += 1
    return errors


def check_build(root, drivers=False):
    errors = 0
    board = None
    for name in ("CMakeCache.txt", "compile_commands.json", "ulmk.map"):
        path = root / name
        if not path.is_file() or not path.stat().st_size:
            print(f"missing native build artifact: {path}", file=sys.stderr)
            errors += 1
            continue
        source = path.read_text()
        if name == "compile_commands.json":
            errors += check_commands(path, source, board, drivers)
        for line, text in enumerate(source.splitlines(), 1):
            if name == "CMakeCache.txt" and text.startswith("ULMK_CHIP_DIR:"):
                board = Path(text.partition("=")[2])
            # CMake always records disabled and discoverable components too.
            if name == "CMakeCache.txt" and not re.match(
                    r"ULMK_COMP_\w+_ENABLED:\w+=(?:1|ON|YES|TRUE)$", text, re.I):
                continue
            if not drivers and ((match := DM.search(text)) or COMPONENT in text):
                detail = match[0] if match else COMPONENT
                print(f"{path}:{line}: error [native-dm] {detail}", file=sys.stderr)
                errors += 1
    return errors


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--boards", type=Path)
    parser.add_argument("--apps", type=Path)
    parser.add_argument("--amp", type=Path)
    parser.add_argument("--drivers", type=Path)
    parser.add_argument("--native-build", type=Path, action="append", default=[])
    parser.add_argument("--drivers-build", type=Path, action="append", default=[])
    args = parser.parse_args()
    roots = {"ulmk": Path(__file__).resolve().parents[1]}
    owners = defaultdict(set)
    trees = {}
    for repo in ("boards", "apps", "amp", "drivers"):
        if root := getattr(args, repo):
            roots[repo] = root
    for repo, root in roots.items():
        if not root.is_dir():
            parser.error(f"missing {repo} directory: {root}")
        trees[repo] = list(sources(root, repo))
        if repo != "ulmk" and not trees[repo]:
            parser.error(f"empty {repo} checkout: {root}")
        for path in trees[repo]:
            if path.suffix == ".h" and (owner := driver_root(path)):
                if "src" in path.parts or "private" in path.parts or path.name.startswith("_"):
                    owners[path.name].add(owner)
    errors = sum(check(root, repo, trees[repo], owners) for repo, root in roots.items())
    errors += sum(check_build(root) for root in args.native_build)
    errors += sum(check_build(root, drivers=True) for root in args.drivers_build)
    sys.exit(int(errors != 0))
