#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Compile the files a reader assembles from the guides. Never run Markdown shell blocks."""

import argparse
from pathlib import Path
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory


KERNEL = Path(__file__).resolve().parents[1]


def run(*args, cwd=None):
    result = subprocess.run(args, cwd=cwd, text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, timeout=180)
    if result.returncode:
        raise SystemExit(f"{' '.join(map(str, args))}\n{result.stdout}")
    return result.stdout


def pages(repo, name):
    for lang in ("en", "pt-BR"):
        yield (repo / "docs" / lang / name).read_text(encoding="utf-8")


def assemble(repo, chapter, dest, names):
    """Only emit the listed files, joining consecutive lesson steps in reading order."""
    for name in names:
        pattern = (r"^<!-- example: " + re.escape(name) +
                   r"(?:#[\w.-]+)? -->\s*^```(?:c|cmake|dts)\n(.*?)^```$")
        en, pt = [re.findall(pattern, page, re.M | re.S) for page in pages(repo, chapter)]
        if not en or en != pt:
            raise SystemExit(f"{chapter}: missing or different steps for {name}")
        path = dest / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("\n".join(en), encoding="utf-8")


def verify(repo, chapter, output, prefix):
    actual = "\n".join(line for line in output.splitlines() if line.startswith(prefix))
    if not actual or not all(f"\n{actual}\n" in page for page in pages(repo, chapter)):
        raise SystemExit(f"{chapter}: transcript mismatch\n{output}")
    print(actual, flush=True)


def drivers(repo, work):
    # Only the scaffold, not the tutorial implementation, comes from the checkout.
    for name in ("CMakeLists.txt", "classes", "cmake", "manager", "include", "tools"):
        (work / name).symlink_to(repo / name)
    board = work / "examples/my_board"
    board.mkdir(parents=True)
    for name in ("CMakeLists.txt", "host"):
        (board / name).symlink_to(repo / "examples/my_board" / name)
    assemble(repo, "porting/index.md", work, [
        "examples/my_board/" + name for name in (
            "board.cmake", "board_config.h", "dts/board.dts", "drivers/gpio/src/hardware.c",
            "drivers/gpio/src/server.c", "components/gpio_example/CMakeLists.txt",
            "components/gpio_example/src/root_thread.c")])
    build = work / "build"
    run("cmake", "-S", board, "-B", build, f"-DULMK={KERNEL}")
    run("cmake", "--build", build, "--parallel", "4")
    output = "".join(run(build / "gpio_demo", *args)
                     for args in (("1", "0"), ("0", "0"), ("1", "1")))
    verify(repo, "porting/index.md", output, ("gpio0:", "GPIO ", "READY "))

    counter = work / "examples/counter"
    assemble(repo, "developer-guide/counter.md", work, [
        "examples/counter/" + name for name in ("devices.dts", "counter.h", "server.c", "root_thread.c")])
    for name in ("Makefile", "simulation.c"):
        (counter / name).symlink_to(repo / "examples/counter" / name)
    for failed in ("0", "1"):
        output = run("make", "-s", "-C", counter, f"ULMK={KERNEL}", f"FAIL_READY={failed}",
                     "gen_config", "run")
        verify(repo, "developer-guide/counter.md", output, "counter0:")

    output = run("make", "-s", "-C", repo / "examples/usage", f"ULMK={KERNEL}", "gen_config", "run")
    verify(repo, "user-guide/index.md", output, "")

    adc = work / "adc"
    for name in ("include", "classes", "tests/conformance", "examples/irq"):
        shutil.copytree(repo / name, adc / name)
    assemble(repo, "developer-guide/class.md", adc, [
        "include/ulmk/adc.h", "classes/adc/_hardware.h", "classes/adc/_protocol.h",
        "classes/adc/client.c", "classes/adc/server.c"])
    conformance, irq = [run("make", "-s", "-C", adc / name, f"ULMK={KERNEL}", "gen_config", "run")
                        for name in ("tests/conformance/adc", "examples/irq")]
    verify(repo, "developer-guide/class.md", conformance + irq, "ADC:")
    verify(repo, "developer-guide/irq.md", irq, "ADC:")


def boards(repo, work):
    chapter = "user-guide/index.md"
    assemble(repo, chapter, work, ["examples/my_can/CMakeLists.txt", "examples/my_can/root_thread.c"])
    output = run("bash", "examples/build-my-can.sh", work / "examples/my_can", cwd=repo)
    verify(repo, chapter, output, ("tc275_lite: my_can", "witte_linum: my_can"))


def amp(repo, work):
    chapter = "getting-started/index.md"
    assemble(repo, chapter, work, ["samples/add/add.h", "samples/add/remote.c", "samples/add/host.c"])
    build = work / "native"
    sdk = work / "sdk"
    run("cmake", "-S", repo, "-B", build, "-G", "Ninja", "-DCMAKE_INSTALL_LIBDIR=lib")
    run("cmake", "--build", build, "--parallel", "4")
    print(run("ctest", "--test-dir", build, "--output-on-failure", "--no-tests=error"))
    run("cmake", "--install", build, "--prefix", sdk)
    app = work / "samples/add"
    shutil.copy(repo / "samples/add/native.c", app)
    run("cc", "-std=c11", "-Wall", "-Wextra", "-Werror", f"-I{sdk}/include",
        "native.c", "host.c", "remote.c", f"-L{sdk}/lib", "-lamp_host", "-lamp_remote",
        "-lamp_core", "-o", "demo", cwd=app)
    normal = run(app / "demo")
    verify(repo, chapter, normal + run(app / "demo", "--absent"), "ADD:")
    consumer = work / "consumer"
    run("cmake", "-S", repo / "samples/add", "-B", consumer, "-G", "Ninja",
        f"-DCMAKE_PREFIX_PATH={sdk}")
    run("cmake", "--build", consumer)
    if run(consumer / "add_service") != normal:
        raise SystemExit("ADD: installed CMake target and direct link disagree")

    header = work / "amp_topology.h"
    run("python3", "-B", "tools/gen_amp.py", "tests/qemu/boards/topology.dts", header,
        "--host-dts", KERNEL / "boards/qemu_riscv_virt/dts/board.dts", cwd=repo)
    qemu = work / "qemu"
    run("cmake", "-S", repo / "tests/qemu", "-B", qemu, "-G", "Ninja", f"-DULMK={KERNEL}")
    run("cmp", header, qemu / "hart1/amp_topology.h")
    run("cmake", "--build", qemu, "--parallel", "4")
    print(run("ctest", "--test-dir", qemu, "--output-on-failure", "--no-tests=error"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    cases = {"drivers": drivers, "boards": boards, "amp": amp}
    parser.add_argument("book", choices=cases)
    parser.add_argument("repository", type=Path)
    args = parser.parse_args()
    with TemporaryDirectory() as tmp:
        cases[args.book](args.repository.resolve(), Path(tmp))
