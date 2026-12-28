# SPDX-License-Identifier: MIT
"""Check the independent CPU2 image without booting it on CPU0-only QEMU."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile


def disassemble(objdump, obj, symbol):
    text = subprocess.check_output(
        [objdump, "-dr", "--no-show-raw-insn", f"--disassemble={symbol}", obj],
        text=True,
    )
    # Keep relocations: the assembler has not resolved the pool or ISR slots.
    text = re.sub(r"(?m)^[ \t]*[0-9a-f]+:\s*", "", text)
    return " ".join(text.split())


def check_objects(objdump, primary, remote):
    isr = "_arch_generic_preempt_isr"
    wdt = "ulmk_board_wdt_disable_early"
    if wdt not in disassemble(objdump, primary / "startup.o", "_start"):
        sys.exit("primary startup lost the early watchdog hook")
    if "mfcr %d15,$core_id" not in disassemble(objdump, primary / "vectors.o", isr):
        sys.exit("primary ISR lost physical CPU indexing")

    vector = disassemble(objdump, remote / "vectors.o", isr)
    after_call = vector.partition("_arch_generic_isr_handler")[2]
    slot, _, access = after_call.partition("g_preempt_new_ctx")
    if ("$core_id" in vector or "mov %d15,0 " not in slot
            or "addsc.a %a14,%a14,%d15,0" not in access):
        sys.exit("CPU2 ISR must index g_preempt_new_ctx with logical CPU0")

    startup = disassemble(objdump, remote / "startup.o", "_start")
    if wdt in startup or "mfcr %d0,$core_id and %d0,%d0,7 jne %d0,2," not in startup:
        sys.exit("CPU2 startup must guard CORE_ID and omit the primary watchdog")

    # DSPR2 is segment 5, not 7. Derive PCXS from the linker pool address
    # and combine it with PCXO for the free list, FCX and LCX.
    pool = startup.partition("_ulmk_csa_pool_start")[2]
    segment = "mov.d %d1,%a2 extr.u %d1,%d1,28,3 sh %d1,%d1,16"
    links = pool.partition(segment)[2]
    for target in ("st.w [%a4],%d0", "mtcr $fcx,%d0", "mtcr $lcx,%d0"):
        block, write, links = links.partition(target)
        if not write or "movh %d1," in block or "extr.u %d0,%d0,6,16 or %d0,%d1 " not in block:
            sys.exit(f"CPU2 CSA must use the pool segment before {target}")


def check_config(root, arch, cc, flags, tmp):
    # A separate header is needed: the generated UP config overrides -D.
    subprocess.run([sys.executable, root / "tools/gen_config.py", "--out-dir", tmp,
                    "--set", "ULMK_CONFIG_ENABLE_SMP=1"], check=True)
    cases = (
        (f"-I{tmp}", "single logical CPU"),
        ("-DULMK_ARCH_NUM_CPU=2", "single logical CPU"),
        ("-UULMK_BOARD_REMOTE_TICK_BASE", "reserve its own STM and SRC"),
        ("-UULMK_BOARD_REMOTE_TICK_SRC", "reserve its own STM and SRC"),
        ("-DULMK_TRICORE_BOOT_CPU=0", "physical CPU1 or CPU2"),
        ("-DULMK_TRICORE_BOOT_CPU=3", "physical CPU1 or CPU2"),
    )
    for option, expected in cases:
        # The SMP header must precede the generated UP header on the include path.
        args = [option, *flags] if option.startswith("-I") else [*flags, option]
        result = subprocess.run([cc, *args, "-fsyntax-only", arch / "arch.c"],
                                stderr=subprocess.PIPE, text=True)
        if result.returncode == 0 or expected not in result.stderr:
            sys.exit(f"expected '{expected}' for {option}\n{result.stderr}")


def main():
    root, cc, *flags = sys.argv[1:]
    root = Path(root)
    arch = root / "arch/tricore"
    objdump = subprocess.check_output([cc, "-print-prog-name=objdump"], text=True).strip()
    flags += ["-DULMK_TRICORE_BOOT_CPU=2", "-DULMK_BOARD_REMOTE_TICK_BASE=0xf0003000u",
              "-DULMK_BOARD_REMOTE_TICK_SRC=0xf0038310u"]
    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        for source in ("vectors.S", "startup.S", "arch.c"):
            obj = tmp / Path(source).with_suffix(".o")
            subprocess.run([cc, *flags, "-c", arch / source, "-o", obj], check=True)
        check_objects(objdump, Path("integ_kernel/arch/tricore"), tmp)
        check_config(root, arch, cc, flags, tmp)
    print("ctx_early_tricore: CPU2 boot profile PASS")


if __name__ == "__main__":
    main()
