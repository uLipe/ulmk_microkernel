# SPDX-License-Identifier: MIT
"""Compile real DTS syntax, including reservations, using the build toolchain."""

from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest

from gen_resources import generate


TREE = """
/dts-v1/;
/memreserve/ 0x5000 0x100;
/ {
    #address-cells = <1>;
    #size-cells = <1>;
    code@0 { ulmk,name = "KERNEL_FLASH"; reg = <0 0x1000>; };
    data@1000 { ulmk,name = "KERNEL_RAM"; reg = <0x1000 0x1000>; };
    memory@2000 {
        ulmk,name = "SHARED_RAM"; reg = <0x2000 0x1000>;
        ulmk,id = <63>; ulmk,kind = "ram";
    };
    io@40000000 { ulmk,name = "PERIPH"; reg = <0x40000000 0x10000000>; };
    reserved-memory {
        #address-cells = <1>;
        #size-cells = <1>;
        ranges;
        rom@4000 { reg = <0x4000 0x100>; ulmk,name = "MARKER"; };
        scratch { status = "disabled"; };
    };
    %s
};
"""


class ResourceTest(unittest.TestCase):
    def outputs(self, nodes, tree=TREE):
        with TemporaryDirectory() as tmp:
            out = Path(tmp)
            src = out / "board.dts"
            src.write_text(tree % nodes)
            generate(src, out)
            return {file: (out / file).read_text()
                    for file in ("ulmk/resources.h", "resources.c", "resources.ld")}

    def compile(self, nodes, tree=TREE):
        return self.outputs(nodes, tree)["ulmk/resources.h"]

    def test_disabled_mmio_preserves_export_and_probe(self):
        node = """
            can@40001000 {
                status = "%s"; reg = <0x40001000 0x400>;
                ulmk,name = "CAN"; ulmk,id = <42>; ulmk,kind = "mmio";
                ulmk,requires-probe;
            };
        """
        active = self.outputs(node % "okay")
        self.assertIn("ULMK_RESOURCE_ID_CAN 42u", active["ulmk/resources.h"])
        self.assertIn("ULMK_RESOURCE_PROBE_MASK 0x0000040000000000ULL",
                      active["ulmk/resources.h"])
        self.assertEqual(self.outputs(node % "disabled"), active)
        for status in ("reserved", "fail", "fail-test"):
            with self.subTest(status=status):
                self.assertNotIn("ULMK_DT_CAN", self.compile(node % status))

    def test_disabled_mmio_never_enables_children_or_reservations(self):
        tree = TREE.replace('scratch { status = "disabled"; };', """
            scratch@40001000 {
                status = "disabled"; reg = <0x40001000 0x100>;
                ulmk,name = "SCRATCH"; ulmk,id = <5>; ulmk,kind = "mmio";
            };
        """)
        header = self.compile("""
            bus@40001000 {
                status = "disabled"; reg = <0x40001000 0x100>;
                ulmk,name = "BUS"; ulmk,id = <4>; ulmk,kind = "mmio";
                #address-cells = <1>; #size-cells = <1>; ranges;
                port@40002000 {
                    reg = <0x40002000 0x100>;
                    ulmk,name = "PORT"; ulmk,id = <6>; ulmk,kind = "mmio";
                };
            };
            ram@6000 {
                status = "disabled"; reg = <0x6000 0x100>;
                ulmk,name = "RAM"; ulmk,id = <7>; ulmk,kind = "ram";
            };
            other { status = "disabled"; ulmk,name = "OTHER"; };
        """, tree)
        self.assertIn("ULMK_RESOURCE_ID_BUS 4u", header)
        for name in ("SCRATCH", "PORT", "RAM", "OTHER"):
            self.assertNotIn(f"ULMK_DT_{name}_", header)

    def test_disabled_mmio_still_checked(self):
        with self.assertRaisesRegex(ValueError, "duplicate resource ID"):
            self.compile("""
                spi@40001000 {
                    status = "disabled"; reg = <0x40001000 0x100>;
                    ulmk,name = "SPI"; ulmk,id = <63>; ulmk,kind = "mmio";
                };
            """)

    def test_sparse_mask(self):
        header = self.compile("""
            serial@40000100 {
                reg = <0x40000100 0x100>; ulmk,name = "UART";
                ulmk,id = <3>; ulmk,kind = "mmio";
            };
            bus {
                status = "disabled";
                child { ulmk,name = "DISABLED"; };
            };
        """)
        self.assertIn("ULMK_RESOURCE_MASK 0x8000000000000008ULL", header)
        self.assertIn("ULMK_RESOURCE_PROBE_MASK 0x0000000000000000ULL", header)
        self.assertIn("ULMK_RESOURCE_ID_UART 3u", header)
        self.assertIn("ULMK_DT_MARKER_BASE 0x00004000u", header)
        self.assertNotIn("ULMK_RESOURCE_ID_MARKER", header)
        self.assertNotIn("DISABLED", header)
        self.assertNotIn("ULMK_RESOURCE_ID_PERIPH", header)

    def test_tricore_mpu_limits(self):
        # TC275 HIL: fill 11 after rotating 64-byte blocks used phantom DPR16.
        with TemporaryDirectory() as tmp:
            out = Path(tmp) / "ulmk"
            out.mkdir()
            (out / "platform.h").write_text("""
#define ULMK_BOARD_SRC_BASE 0
#define ULMK_BOARD_SRC_SRE_BIT 10
#define ULMK_BOARD_FLASH_BASE 0
""")
            for patch, data, code, valid in (
                (1, 16, 8, True), (1, 18, 8, False), (1, 16, 10, False),
                (2, 18, 10, True), (2, 4, 4, True),
            ):
                with self.subTest(patch=patch, data=data, code=code):
                    proc = subprocess.run([
                        "cc", "-E", "-I", tmp, f"-DULMK_BOARD_TRICORE_ISA_PATCH={patch}",
                        f"-DULMK_BOARD_MPU_NUM_DPR={data}", f"-DULMK_BOARD_MPU_NUM_CPR={code}",
                        "../../arch/tricore/include/arch_config.h",
                    ], capture_output=True, text=True)
                    self.assertEqual(proc.returncode == 0, valid, proc.stderr)
                    if not valid:
                        self.assertIn("MPU range count", proc.stderr)

    def test_invalid_exports(self):
        for base, index, reason in (
            (0x1100, 0, "KERNEL_RAM"),
            (0x2f80, 0, "SHARED_RAM"),
            (0x4000, 0, "rom@4000"),
            (0x5000, 0, "memreserve"),
            (0x6000, 63, "duplicate resource ID"),
            (0x6000, 64, "invalid resource ID"),
            (0xfffffff0, 0, "invalid physical range"),
        ):
            with self.subTest(base=base, index=index), self.assertRaisesRegex(ValueError, reason):
                self.compile(f"""
                    block@{base:x} {{
                        reg = <0x{base:x} 0x100>; ulmk,name = "BLOCK";
                        ulmk,id = <{index}>; ulmk,kind = "tcm";
                    }};
                """)

    def test_heap_needs_exclusive_ram(self):
        for base, props in (("6000", ""), ("40001000", 'ulmk,id = <1>; ulmk,kind = "mmio";'),
                            ("2000", 'ulmk,id = <1>; ulmk,kind = "ram";')):
            with self.subTest(base=base), self.assertRaisesRegex(ValueError, "USER_HEAP"):
                self.compile(f"""
                    heap@{base} {{
                        reg = <0x{base} 0x100>; ulmk,name = "USER_HEAP"; {props}
                    }};
                """)

    def test_board_probe(self):
        header = self.compile("""
            memory@c0000000 {
                ulmk,name = "SDRAM"; reg = <0xc0000000 0x800000>;
                ulmk,id = <32>; ulmk,kind = "sdram"; ulmk,requires-probe;
            };
        """)
        self.assertIn("ULMK_RESOURCE_MASK 0x8000000100000000ULL", header)
        self.assertIn("ULMK_RESOURCE_PROBE_MASK 0x0000000100000000ULL", header)
        with TemporaryDirectory() as tmp:
            out = Path(tmp)
            (out / "ulmk").mkdir()
            (out / "ulmk/resources.h").write_text(header)
            (out / "ulmk/config.h").write_text("#define ULMK_CONFIG_BOARD_RESOURCES 1\n")
            (out / "arch_config.h").touch()
            exe = out / "probe"
            subprocess.run(["cc", "-Wall", "-Werror", "-I", out, "-I../../include",
                            "-x", "c", "-", "-o", exe], check=True, text=True, input="""
#include <assert.h>
#include <ulmk/board.h>

static uint64_t ready;

uint64_t ulmk_board_ready_resources(void)
{
	return ready;
}

int main(void)
{
	assert(ulmk_board_resource_mask() == (UINT64_C(1) << 63));
	ready = UINT64_MAX;
	assert(ulmk_board_resource_mask() == ULMK_RESOURCE_MASK);
	return 0;
}
""")
            subprocess.run([exe], check=True)

    def test_invalid_banks(self):
        for old, new, reason in (
            ("0 0x1000", "0 0x1100", "overlaps KERNEL_FLASH"),
            ('"KERNEL_RAM"', '"KERNEL_FLASH"', "duplicate name"),
            ('"PERIPH";', '"PERIPH"; ulmk,id = <1>; ulmk,kind = "mmio";', "aperture"),
            ("<63>", "<2 3>", "expected one resource ID"),
            ("<63>", "<63>; ulmk,requires-probe = <0>", "invalid ulmk,requires-probe"),
            ('"ram"', '"invalid"', "invalid resource ID or kind"),
            ("ulmk,id = <63>;", "", "must occur together"),
            ("<0x2000 0x1000>", "<0x2000 0x1000 0x8000 0x1000>", "one reg pair"),
        ):
            with self.subTest(new=new), self.assertRaisesRegex(ValueError, reason):
                self.compile("", TREE.replace(old, new, 1))

    def test_secondary_banks_are_kernel_only(self):
        banks = """
            flash@80000000 { ulmk,name = "KERNEL_FLASH_NC"; reg = <0x80000000 0x400000>; };
            dspr@60000000 { ulmk,name = "KERNEL_RAM_CPU1"; reg = <0x60000000 0x6000>; };
            dspr@50000000 { ulmk,name = "KERNEL_RAM_CPU2"; reg = <0x50000000 0x6000>; };
        """
        with TemporaryDirectory() as tmp:
            out = Path(tmp)
            src = out / "board.dts"
            src.write_text(TREE % banks)
            generate(src, out)
            ld = (out / "resources.ld").read_text()
            self.assertIn("KERNEL_FLASH_NC (rx) : ORIGIN = 0x80000000, LENGTH = 0x400000", ld)
            self.assertIn("KERNEL_RAM_CPU1 (rwx) : ORIGIN = 0x60000000, LENGTH = 0x6000", ld)
            self.assertIn("KERNEL_RAM_CPU2 (rwx) : ORIGIN = 0x50000000, LENGTH = 0x6000", ld)
        for addr in (0x80000020, 0x60002000, 0x50002800):
            with self.subTest(addr=addr), self.assertRaisesRegex(ValueError, "overlaps KERNEL_"):
                self.compile(banks + f"""
                    bad@{addr:x} {{
                        reg = <0x{addr:x} 0x100>; ulmk,name = "BAD";
                        ulmk,id = <1>; ulmk,kind = "ram";
                    }};
                """)

    def test_bus_index_is_not_mmio(self):
        with self.assertRaisesRegex(ValueError, "#size-cells"):
            self.compile("""
                i2c {
                    #address-cells = <1>;
                    #size-cells = <0>;
                    touch@38 { ulmk,name = "TOUCH"; reg = <0x38>; };
                };
            """)

    def test_an505_ram_boundary(self):
        # cap_neg on M33 ended kernel RAM at 0x38003ef0, half an MPU granule.
        with TemporaryDirectory() as tmp:
            out = Path(tmp)
            script = out / "layout.ld"
            obj = out / "user.o"
            script.write_text("""
MEMORY {
    KERNEL_RAM (rw) : ORIGIN = 0x38000000, LENGTH = 1M
    KERNEL_FLASH (rx) : ORIGIN = 0x10000000, LENGTH = 512K
}
ULMK_MPU_ALIGN = 32;
ULMK_USER_RAM_ALIGN = 0;
ULMK_USER_PAGE_ALIGN = 0;
SECTIONS {
    .kernel (NOLOAD) : { . += 0x3ef0; } > KERNEL_RAM
    INCLUDE ../../linker/kernel/user_ram_start.ld.in
    ASSERT(_ulmk_user_ram_start == 0x38003f00, "wrong user RAM boundary")
    ASSERT(_ulmk_user_data_start == _ulmk_user_ram_start, "user data outside RAM")
}
""")
            subprocess.run(["as", "-o", obj], input=".data\n.long 1\n", text=True, check=True)
            subprocess.run(["ld", "-T", script, obj, "-o", out / "user.elf"], check=True)

    def test_linum_text_window(self):
        # Kernel in the first 256 KiB, LVGL in five of the remaining seven.
        with TemporaryDirectory() as tmp:
            out = Path(tmp)
            script = out / "layout.ld"
            obj = out / "user.o"
            script.write_text("""
MEMORY { KERNEL_FLASH (rx) : ORIGIN = 0x08000000, LENGTH = 4M }
ULMK_USER_TEXT_ALIGN = 0x40000;
ULMK_USER_PAGE_ALIGN = 0;
SECTIONS {
    .kernel : { . += 0x40000; _ulmk_user_text_start = .; } > KERNEL_FLASH
    INCLUDE ../../linker/kernel/user_runtime.ld.in
    ASSERT(_ulmk_user_text_end == expected_end, "wrong user text end")
}
""")
            for size, end in ((0x113d44, 0x08180000), (0x1c0000, 0x08200000),
                              (0x1c0001, 0x08240000)):
                with self.subTest(size=size):
                    subprocess.run(["as", "-o", obj], input=f".text\n.space {size}\n",
                                   text=True, check=True)
                    p = subprocess.run(["ld", f"--defsym=expected_end={end}", "-T", script,
                                        obj, "-o", out / "user.elf"], text=True,
                                       stderr=subprocess.PIPE)
                    if size > 0x1c0000:
                        self.assertNotEqual(p.returncode, 0)
                        self.assertIn("crosses a protection window", p.stderr)
                    else:
                        self.assertEqual(p.returncode, 0, p.stderr)


if __name__ == "__main__":
    unittest.main()
