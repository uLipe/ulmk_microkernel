#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Capture the TC275 syscall benchmark or regenerate its release report offline."""

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import re
import shutil
import statistics
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
BOARD = ROOT.parent / "ulmk_boards/tc275_lite"
BUILD = ROOT.parent / "build/ulipe-tricore-tc275_lite"
RESERVED = {"PROC_CREATE", "PROC_DESTROY", "PROC_ADD_REGION", "PROC_GRANT_IRQ"}
CACHE = {"DCACHE_CLEAN", "DCACHE_INVALIDATE", "DCACHE_CLEAN_INV"}
ONCE = {"IRQ_BIND", "IRQ_ATTACH", "IRQ_BIND_HW"}
PROFILES = ("up-router", "up-user", "smp-router", "smp-user")


def inventory():
    header = (ROOT / "include/ulmk/syscall_nr.h").read_text()
    router = (ROOT / "kernel/syscall/syscall_router.c").read_text()
    ids = [(int(nr), name) for name, nr in
           re.findall(r"^#define\s+ULMK_SYS_(\w+)\s+(\d+)", header, re.M)
           if name != "MAX"]
    names = dict(ids)
    routed = set(re.findall(r"^\s*case ULMK_SYS_(\w+):", router, re.M))
    if len(names) != len(ids) or len(set(names.values())) != len(ids):
        raise ValueError("duplicate syscall ID or name")
    if set(names.values()) != routed | RESERVED or routed & RESERVED:
        raise ValueError("syscall header, router and reserved IDs disagree")
    return {nr: name for nr, name in ids if name in routed}


def parse(log, profile, names):
    """UART rows carry a 1-based index, including for one-shot resources."""
    router = profile.endswith("-router")
    smp = profile.startswith("smp-")
    headers = re.findall(r"^BENCH (\d+) (\d+) (\d+) (\d+) (\d+)$", log, re.M)
    failure = re.search(r"^BENCH FAIL.*$", log, re.M)
    if failure:
        raise ValueError(f"{profile}: {failure[0]}")
    if len(headers) != 1 or log.splitlines().count("BENCH PASS") != 1:
        raise ValueError(f"{profile}: incomplete or failed capture")
    mode, multi, cpu, stm, count = map(int, headers[0])
    if (mode, multi) != (router, smp) or min(cpu, stm) <= 0 or count < 100:
        raise ValueError(f"{profile}: unexpected mode, clock or sample count")
    data = {}
    for line in log.splitlines():
        if not line.startswith("B "):
            continue
        _, nr, path, start, *samples = line.split()
        if nr != "0" and int(nr) not in names:
            raise ValueError(f"unknown syscall {nr}")
        name = names[int(nr)] if nr != "0" else "PROBE"
        key = f"{name}/{path}"
        values = data.setdefault(key, [])
        if int(start) != len(values) + 1 or not samples:
            raise ValueError(f"{key}: missing or duplicate packet")
        values.extend(map(int, samples))
    excluded = {} if router else {"EXIT": "no return", "WCET_BIND": "instrumentation off"}
    if "IRQ_KICK" in names.values():
        excluded["IRQ_KICK"] = "paired IRQ only; disabled in the baseline BSP"
    expected = set(names.values()) - excluded.keys()
    covered = set()
    for key, values in data.items():
        name, path = key.split("/")
        n = 1 if name in ONCE else count
        if len(values) != n or min(values) <= 0 or max(values) > 0xffffffff:
            raise ValueError(f"{key}: invalid samples ({len(values)}/{n})")
        if name == "PROBE":
            continue
        if (name in CACHE) != (path == "enotsup"):
            raise ValueError(f"{key}: unexpected cache support")
        if path != "esrch":
            covered.add(name)
    if covered != expected:
        raise ValueError(f"{profile}: missing/unexpected IDs: {sorted(expected ^ covered)}")
    required = {"EP_CALL_TIMEOUT/timeout", "THREAD_GET_PRIO/esrch"}
    for name in ("EP_CALL", "EP_CALL_TIMEOUT", "EP_RECV", "EP_REPLY", "EP_REPLY_RECV"):
        required.add(f"{name}/local")
        if smp:
            required.add(f"{name}/remote")
    for name in ("MMAP", "MUNMAP", "MEM_GRANT", "MEM_REVOKE"):
        required.update(f"{name}/anon{size}" for size in (64, 256, 1024))
        required.add(f"{name}/anon256_plus4")
    for name in ("EP_RECV", "EP_REPLY"):
        required.update((f"{name}/queued1", f"{name}/queued4"))
    for name in ("EP_CREATE", "EP_DESTROY"):
        required.update((f"{name}/base", f"{name}/plus8"))
    if not router:
        required |= {"PROBE/counter_pair", "PROBE/first_store", "PROBE/second_store"}
    if not required <= data.keys():
        raise ValueError(f"{profile}: missing paths {sorted(required - data.keys())}")
    return {"cpu_hz": cpu, "stm_hz": stm, "samples": data, "excluded": excluded,
            "supported": len(covered - CACHE), "routed": len(names)}


def stats(values):
    ordered = sorted(values)
    n = len(values)
    return (n, ordered[0], statistics.median(ordered),
            ordered[math.ceil(.95 * n) - 1] if n >= 20 else None,
            ordered[math.ceil(.99 * n) - 1] if n >= 100 else None, ordered[-1])


def footprint(elf):
    sections = output("size", "-A", "-d", str(elf))
    sizes = {name: int(size) for name, size in
             re.findall(r"^(\.\S+)\s+(\d+)\s+\d+$", sections, re.M)}
    return {"kernel_text": sizes[".kernel_text"],
            "kernel_data_bss": sizes[".kernel_data"] + sizes[".kernel_bss"],
            "user_pool": sizes[".user_pool"]}


def summary(runs):
    lines = ["## Medianas em µs", "",
             "| Cenário | UP router | UP usuário | SMP router | SMP usuário |",
             "|---|---:|---:|---:|---:|"]
    for key in ("THREAD_SELF/self", "THREAD_SPAWN/no_caps", "MMAP/anon256",
                "MMAP/anon256_plus4", "PROBE/first_store", "PROBE/second_store",
                "PROBE/counter_pair", "MEM_GRANT/anon256", "MEM_REVOKE/anon256",
                "EP_RECV/queued1", "EP_RECV/queued4", "EP_CALL/local", "EP_CALL/remote"):
        row = [key]
        for profile in PROFILES:
            run = runs[profile]
            hz = run["cpu_hz" if profile.endswith("-router") else "stm_hz"]
            samples = run["samples"].get(key)
            row.append(f"{statistics.median(samples)*1e6/hz:.3f}" if samples else "—")
        lines.append("| " + " | ".join(row) + " |")
    return lines + [""]


def report(result, previous=None):
    if previous and previous["compiler"] != result["compiler"]:
        raise ValueError("incompatible baseline compiler")
    lines = ["# TC275 Lite — syscall benchmark", "",
             "CCNT: delta do router sem entrada/saída do trap. STM0: latência em userspace "
             "sem instrumentação, inclui espera e escalonamento. Tempos brutos; "
             "`counter_pair` mede o custo de duas leituras consecutivas. "
             "Os dois perfis são builds distintos: a diferença não isola o tempo bloqueado. "
             "Máximos observados, não WCET formal nem prova de O(1).", "",
             "IDs sem implementação: " + ", ".join(sorted(result["reserved"])) + ".",
             "Cache: somente retorno ENOTSUP. `once`: uma amostra por boot. "
             "Demais séries descartam uma iteração de aquecimento.", ""]
    lines += ["`anon256_plus4`: quatro mapeamentos extras; `plus8`: oito endpoints "
              "extras; `queued1/4`: um ou quatro clientes em espera. `local`: CPU0; "
              "`remote`: cliente CPU0, servidor CPU1. `preempt_exit` inclui o despertar "
              "e a saída do filho na medição STM0.", ""]
    for repo, rev in result["revisions"].items():
        lines.append(f"- {repo}: `{rev}`")
    lines += ["", result["compiler"], ""]
    if previous:
        lines += ["Δ = variação da mediana em relação à referência. "
                  "Valores positivos representam aumento de latência.", ""]
    if set(result["runs"]) == set(PROFILES):
        lines += summary(result["runs"])
    lines += ["## Escala", "",
              "Em `kernel/mem/area.c`, inserção e busca percorrem a lista ordenada; "
              "a revogação em cascata visita os descendentes. O custo pode crescer "
              "com o número de áreas. Em `kernel/ipc/ep.c`, retirar a cabeça da fila "
              "é constante, mas destruir um endpoint com esperas drena as filas. "
              "Os casos de destruição abaixo usam endpoints ociosos.", ""]
    for profile, run in result["runs"].items():
        router = profile.endswith("-router")
        hz = run["cpu_hz" if router else "stm_hz"]
        unit = "ciclos CCNT" if router else "ticks STM0"
        old = previous["runs"][profile] if previous else None
        if old and any(run[k] != old[k] for k in ("cpu_hz", "stm_hz", "flags", "app_flags",
                                                  "config")):
            raise ValueError(f"{profile}: incompatible baseline")
        lines += [f"## {profile} — {unit} @ {hz} Hz",
                  f"{run['supported']} IDs suportados, {len(CACHE)} ENOTSUP, "
                  f"{len(run['excluded'])} não aplicáveis, {run['routed']} IDs roteados.",
                  f"Kernel: `{run['flags']}`. App: `{run['app_flags']}`.",
                  f"ELF SHA-256: `{run['elf_sha256']}`."]
        if "bytes" in run:
            lines += ["", "Seções do ELF (não representam pico de uso de RAM):"]
            for section, size in run["bytes"].items():
                delta = ""
                if old and section in old.get("bytes", {}):
                    delta = f" ({size - old['bytes'][section]:+d} B)"
                lines.append(f"- `{section}`: {size} B{delta}")
        for name, why in run["excluded"].items():
            lines.append(f"- {name}: {why}")
        lines += ["", "| ID | Syscall/cenário | N | Mín | Mediana | P95 | P99 | Máx | Mediana µs | Δ |",
                  "|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|"]
        ids = {name: nr for nr, name in result["ids"].items()}
        ids["PROBE"] = 0
        for key in sorted(run["samples"], key=lambda k: (ids[k.split("/")[0]], k)):
            nr = ids[key.split("/")[0]]
            row = stats(run["samples"][key])
            fields = " | ".join("—" if v is None else f"{v:.12g}" for v in row)
            diff = "—"
            if old and row[0] > 1 and len(old["samples"].get(key, [])) > 1:
                ref = statistics.median(old["samples"][key])
                diff = f"{100 * (row[2] / ref - 1):+.1f}%"
            lines.append(f"| {nr or '—'} | {key} | {fields} | {row[2]*1e6/hz:.3f} | {diff} |")
        lines.append("")
    return "\n".join(lines)


def output(*cmd, cwd=ROOT):
    return subprocess.check_output(cmd, cwd=cwd, text=True).strip()


def capture(folder, profile, names):
    serial = os.environ["ULMK_HIL_SERIAL"]
    if not Path(serial).is_char_device():
        raise ValueError(f"invalid UART: {serial}")
    for check in (["pgrep", "-x", "openocd"], ["fuser", serial]):
        if subprocess.run(check).returncode != 1:
            raise RuntimeError("OpenOCD or UART in use")
    cmd = [sys.executable, "tools/dev.py", "build", "--board", str(BOARD), "--clean",
           "--no-components", "--component", "syscall_bench"]
    if profile.endswith("-router"):
        cmd.append("--syscall-wcet")
    if profile.startswith("smp-"):
        cmd.append("--enable-smp")
    print(f"Building {profile}", flush=True)
    with (folder / f"{profile}.build.log").open("w") as build:
        subprocess.run(cmd, cwd=ROOT, stdout=build, stderr=subprocess.STDOUT, check=True)
    elf = folder / f"{profile}.elf"
    shutil.copyfile(BUILD / "ulmk", elf)
    ninja = (BUILD / "build.ninja").read_text()

    def flags(target):
        match = re.search(rf"^build .*?{re.escape(target)}: .*\n(?:  .*\n)*?  FLAGS = (.*)$",
                          ninja, re.M)
        if not match:
            raise ValueError(f"flags unavailable for {target}")
        return match[1]

    kernel_flags = flags("kernel/time/sleep.c.obj")
    app_flags = flags("ulmk_comp_syscall_bench.dir/src/root_thread.c.obj")
    config = (BUILD / "generated/ulmk/config.h").read_text()
    settings = dict(re.findall(r"^#define ULMK_CONFIG_(\w+)\s+(\d+)$", config, re.M))
    if (int(settings["SYSCALL_WCET"]), int(settings["ENABLE_SMP"])) != (
            profile.endswith("-router"), profile.startswith("smp-")):
        raise ValueError("build configuration does not match requested profile")
    sizes = footprint(elf)
    hil = [str(BOARD / "scripts/hil-serial-capture.sh"), str(elf), "BENCH (PASS|FAIL)", "90"]
    log = folder / f"{profile}.uart.log"
    with log.open("wb") as stream:
        subprocess.run(hil, cwd=ROOT, stdout=stream, stderr=subprocess.STDOUT, check=True)
    run = parse(log.read_text(errors="replace"), profile, names)
    run["flags"] = kernel_flags
    run["app_flags"] = app_flags
    run["config"] = settings
    run["elf_sha256"] = hashlib.sha256(elf.read_bytes()).hexdigest()
    run["bytes"] = sizes
    print(f"{profile}: {run['supported']} supported, {len(run['samples'])} series", flush=True)
    return run


def load(raw):
    result = json.loads(raw.read_text())
    result["ids"] = {int(k): v for k, v in result["ids"].items()}
    if set(result["runs"]) != set(PROFILES):
        raise ValueError(f"{raw}: incomplete benchmark")
    for profile, run in result["runs"].items():
        log = raw.parent / f"{profile}.uart.log"
        if log.exists():
            observed = parse(log.read_text(errors="replace"), profile, result["ids"])
            if any(run[k] != v for k, v in observed.items()):
                raise ValueError(f"{profile}: UART does not match capture")
        elf = raw.parent / f"{profile}.elf"
        if elf.exists():
            if hashlib.sha256(elf.read_bytes()).hexdigest() != run["elf_sha256"]:
                raise ValueError(f"{profile}: ELF does not match capture")
            if "bytes" not in run:
                run["bytes"] = footprint(elf)
    return result


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folder", type=Path)
    cli.add_argument("--capture", action="store_true", help="flash the TC275 four times")
    cli.add_argument("--baseline", type=Path, help="previous benchmark.json")
    args = cli.parse_args()
    folder = args.folder.resolve()
    raw = folder / "benchmark.json"
    if args.capture:
        names = inventory()
        folder.mkdir(parents=True, exist_ok=False)
        result = {"ids": names, "reserved": sorted(RESERVED), "revisions": {}, "runs": {}}
        for repo in (ROOT, ROOT.parent / "ulmk_apps", BOARD.parent):
            rev = output("git", "rev-parse", "HEAD", cwd=repo)
            if output("git", "status", "--porcelain", cwd=repo):
                rev += " + local changes"
            result["revisions"][repo.name] = rev
        gcc = "/opt/tricore-gcc-bin/tricore-elf-gcc"
        result["compiler"] = output("docker", "run", "--rm", "ulipe-microkernel:dev",
                                    gcc, "--version").splitlines()[0]
        for profile in PROFILES:
            result["runs"][profile] = capture(folder, profile, names)
        raw.write_text(json.dumps(result, indent=2) + "\n")
    else:
        result = load(raw)
    old = load(args.baseline) if args.baseline else None
    (folder / "benchmark.md").write_text(report(result, old))


if __name__ == "__main__":
    main()
