#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build the 32-bit board memory map and root inventory. No FDT in the ELF."""

import argparse
from pathlib import Path
import re
import subprocess
import sys
from typing import NamedTuple

from gen_config import write_if_changed

try:
    import libfdt
except ImportError:
    sys.exit("gen_resources: install python3-libfdt or rebuild the dev image")


BANKS = {"KERNEL_FLASH": "rx", "KERNEL_RAM": "rwx", "SHARED_RAM": "rw",
         "PERIPH": "rw"}
OPTIONAL_BANKS = {"KERNEL_FLASH_NC": "rx", "KERNEL_RAM_CPU1": "rwx",
                  "KERNEL_RAM_CPU2": "rwx"}
KINDS = {"ram", "tcm", "sdram", "mmio"}


class Region(NamedTuple):
    name: str
    base: int
    size: int
    kind: str = ""
    index: int = -1
    probe: bool = False

    def overlaps(self, other):
        return self.base < other.base + other.size and other.base < self.base + self.size


def prop(tree, node, key):
    value = tree.getprop(node, key, quiet=(libfdt.NOTFOUND,))
    return None if isinstance(value, int) else value


def children(tree, parent):
    node = tree.first_subnode(parent, quiet=(libfdt.NOTFOUND,))
    while node >= 0:
        yield node
        node = tree.next_subnode(node, quiet=(libfdt.NOTFOUND,))


def region(tree, node, name):
    # Only one whole physical block. Never interpret a bus index as MMIO.
    parent = tree.parent_offset(node)
    while True:
        for key in ("#address-cells", "#size-cells"):
            if tree.getprop(parent, key).as_uint32() != 1:
                raise ValueError(f"{name}: expected one {key} cell")
        if not parent:
            break
        if prop(tree, parent, "ranges") != b"":
            raise ValueError(f"{name}: only explicit identity ranges supported")
        parent = tree.parent_offset(parent)
    reg = tree.getprop(node, "reg")
    if len(reg) != 8:
        raise ValueError(f"{name}: expected one reg pair")
    base = int.from_bytes(reg[:4], "big")
    size = int.from_bytes(reg[4:], "big")
    if not size or base + size > 1 << 32:
        raise ValueError(f"{name}: invalid physical range")
    return Region(name, base, size)


def walk(tree, parent, reserved, *, is_reserved=False):
    for node in children(tree, parent):
        status = prop(tree, node, "status")
        enabled = status is None or status.as_str() == "okay"
        if parent == 0 and tree.get_name(node) == "reserved-memory":
            if enabled:
                yield from walk(tree, node, reserved, is_reserved=True)
            continue
        name = prop(tree, node, "ulmk,name")
        index = prop(tree, node, "ulmk,id")
        kind = prop(tree, node, "ulmk,kind")
        # A disabled peripheral keeps its own explicit MMIO export only.
        if not enabled and (status != b"disabled\0" or is_reserved or
                            name is None or index is None or kind != b"mmio\0"):
            continue
        probe = prop(tree, node, "ulmk,requires-probe")
        if is_reserved:
            reserved.append(region(tree, node, tree.get_name(node)))
        if probe is not None and (probe != b"" or index is None):
            raise ValueError(f"{tree.get_name(node)}: invalid ulmk,requires-probe")
        if name is not None:
            name = name.as_str()
            if not re.fullmatch("[A-Z][A-Z0-9_]*", name):
                raise ValueError(f"invalid ulmk,name: {name}")
            item = region(tree, node, name)
            if index is not None and kind is not None:
                if len(index) != 4:
                    raise ValueError(f"{name}: expected one resource ID")
                item = item._replace(index=index.as_uint32(), kind=kind.as_str(),
                                     probe=probe is not None)
                if item.index >= 64 or item.kind not in KINDS:
                    raise ValueError(f"{name}: invalid resource ID or kind")
            elif index is not None or kind is not None:
                raise ValueError(f"{name}: ulmk,id and ulmk,kind must occur together")
            yield item
        elif index is not None or kind is not None:
            raise ValueError(f"{tree.get_name(node)}: missing ulmk,name")
        if enabled:
            yield from walk(tree, node, reserved)


def catalog(tree):
    reserved = []
    for i in range(tree.num_mem_rsv()):
        rc, base, size = tree.get_mem_rsv(i)
        if rc:
            raise ValueError(f"invalid reservation {i}")
        reserved.append(Region("memreserve", base, size))
    items = {}
    for item in walk(tree, 0, reserved):
        if item.name in items:
            raise ValueError(f"duplicate name: {item.name}")
        items[item.name] = item
    missing = BANKS.keys() - items.keys()
    if missing:
        raise ValueError(f"missing linker banks: {sorted(missing)}")
    banks = [items[name] for name in BANKS | OPTIONAL_BANKS if name in items]
    for i, bank in enumerate(banks):
        for other in banks[:i]:
            if bank.overlaps(other):
                raise ValueError(f"{bank.name} overlaps {other.name}")
    reserved.extend(bank for bank in banks if bank.name.startswith("KERNEL_"))
    heap = items.get("USER_HEAP")
    if heap and (heap.index < 0 or heap.kind == "mmio" or not heap.base
                 or heap.overlaps(items["SHARED_RAM"])):
        raise ValueError("USER_HEAP needs a dedicated, exported RAM bank")
    exports = {}
    for item in items.values():
        if item.index < 0:
            continue
        if item.index in exports:
            raise ValueError(f"duplicate resource ID: {item.index}")
        if item.name == "PERIPH":
            raise ValueError("PERIPH is an aperture, not a device")
        if item.kind != "mmio" and item.overlaps(items["PERIPH"]):
            raise ValueError(f"{item.name}: RAM within PERIPH")
        if item.kind == "mmio" and item.overlaps(items["SHARED_RAM"]):
            raise ValueError(f"{item.name}: MMIO within SHARED_RAM")
        if (item.base | item.size) & 3:
            raise ValueError(f"{item.name}: unaligned resource")
        for other in reserved + list(exports.values()):
            if item.overlaps(other):
                raise ValueError(f"{item.name} overlaps {other.name}")
        exports[item.index] = item
    if not exports:
        raise ValueError("no resources exported")
    return items, exports


def generate(source, out):
    out.mkdir(parents=True, exist_ok=True)
    blob = out / "board.dtb"
    subprocess.run(["dtc", "-I", "dts", "-O", "dtb", "-o", blob, source], check=True)
    items, exports = catalog(libfdt.FdtRo(blob.read_bytes()))
    header = ["#ifndef ULMK_RESOURCES_H", "#define ULMK_RESOURCES_H", ""]
    for r in items.values():
        header += [f"#define ULMK_DT_{r.name}_BASE 0x{r.base:08x}u",
                   f"#define ULMK_DT_{r.name}_SIZE 0x{r.size:08x}u"]
    table = ["#include <ulmk/microkernel.h>", "#include <ulmk/resources.h>", "",
             "const ulmk_boot_resource_t ulmk_board_resources[] = {"]
    mask = 0
    probes = 0
    for index, r in sorted(exports.items()):
        mask |= 1 << index
        if r.probe:
            probes |= 1 << index
        header.append(f"#define ULMK_RESOURCE_ID_{r.name} {index}u")
        table.append(f"\t[{index}] = {{ ULMK_DT_{r.name}_BASE, ULMK_DT_{r.name}_SIZE, "
                     f"ULMK_RESOURCE_{r.kind.upper()} }},")
    header += [f"#define ULMK_RESOURCE_MASK 0x{mask:016x}ULL",
               f"#define ULMK_RESOURCE_PROBE_MASK 0x{probes:016x}ULL", "", "#endif", ""]
    ld = ["MEMORY {"]
    for name, attrs in (BANKS | OPTIONAL_BANKS).items():
        if name not in items:
            continue
        r = items[name]
        ld.append(f"\t{name} ({attrs}) : ORIGIN = 0x{r.base:08x}, LENGTH = 0x{r.size:x}")
    write_if_changed(out / "resources.ld", "\n".join(ld + ["}", ""]))
    write_if_changed(out / "ulmk/resources.h", "\n".join(header))
    write_if_changed(out / "resources.c", "\n".join(table + ["};", ""]))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    try:
        generate(args.source, args.out)
    except (OSError, subprocess.CalledProcessError, libfdt.FdtException, ValueError) as exc:
        sys.exit(f"gen_resources: {args.source}: {exc}")
