#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Exercise the CLI on tiny standalone trees without generated headers or git."""

from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


class Boundaries(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name) / "kernel-checkout"
        self.script = self.root / "tools/check_boundaries.py"
        self.script.parent.mkdir(parents=True)
        shutil.copyfile(Path(__file__).with_name(self.script.name), self.script)

    def write(self, name, source):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(source)

    def check(self, status, *args):
        result = subprocess.run([sys.executable, self.script, *args], cwd=self.root,
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, status, result.stdout + result.stderr)
        return result.stdout + result.stderr

    def test_public_api_and_lookalikes(self):
        self.write("kernel/include/list.h", "")
        self.write("arch/new/list.h", "")
        self.write("arch/new/port.c", """
            #include "list.h"
            #include <ulmk/microkernel.h>
            /* #include <kernel/include/list.h> */
            const char *text = "escaped \\" __attribute__((weak))";
        """)
        self.write("arch/new/include/ulmk_arch.h", "")
        self.write("kernel/init.c", """
            #include <ulmk_arch.h>
            #include <ulmk/config.h>
            #if ULMK_ARCH_MPU_WIN_POW2
            ulmk_arch_cpu_idle();
            #endif
            __asm__ volatile ("" ::: "memory");
            struct value v = { .weak = 1 };
            // ignored \\
            #include <arch/new/port.h>
        """)
        for folder in ("tests", "deps", "build"):
            self.write(folder + "/mock.c", "#pragma weak mock")
        self.check(0)

    def test_private_paths_bare_headers_and_concrete_port(self):
        self.write("kernel/include/ulmk_thread_internal.h", "")
        self.write("arch/new/irq_internal.h", "")
        self.write("arch/new/port.c", """
            # include /* gap */ "../../kernel/include/list.h"
            #include <ulmk_thread_internal.h>
        """)
        self.write("kernel/sched/context.c", """
            #include <arch/arm/include/ulmk_arch.h>
            #include "irq_internal.h"
            #if defined(__riscv)
            __asm__ volatile("wfi");
            #elif ULMK_ARCH_ARMV8M
            __mfcr(CSFR_PSW);
            #elif defined(ULMK_CSA_CTX_EARLY_TEST)
            th->ctx.pcxi = 0u;
            #endif
        """)
        out = self.check(1)
        self.assertEqual(out.count("[include]"), 4)
        for name in ("__riscv", "__asm__", "ULMK_ARCH_ARMV8M", "__mfcr", "CSFR_PSW",
                     "ULMK_CSA_CTX_EARLY_TEST", "pcxi"):
            self.assertIn(f"[concrete-arch] {name}", out)

    def test_weak_exceptions_are_symbol_and_file_specific(self):
        old = "__attribute__((weak)) void ulmk_board_cpu_endinit_set(void) {}"
        self.write("arch/tricore/arch.c", old + """
            __attribute__((noreturn,
                           __weak__)) void extra(void);
        """)
        self.write("arch/tricore/board_wdt_early_stub.S",
                   ".weak ulmk_board_wdt_disable_early\n.weak other")
        self.write("stub/other.c", old)
        self.write("components/a.h", "#pragma weak hook\n[[gnu::weak]] void fn(void);")
        out = self.check(1)
        self.assertIn("2 legacy weak", out)
        self.assertIn("[weak] extra", out)
        self.assertIn("[weak] other", out)
        self.assertEqual(out.count("[weak]"), 5)

    def test_client_access_not_ipc_payload_or_server(self):
        mmio = """
            *(volatile uint32_t *)(uintptr_t)0x40000000u = 1;
            wr(DMA_CHEN, rd(DMA_STATUS));
            mmio_write32(addr, 1);
            GPIOA->ODR = 0;
        """
        self.write("boards/x/server.c", mmio)
        self.write("components/a/client.c", """
            volatile uint32_t shared;
            volatile uint32_t *p = (volatile uint32_t *)msg.data;
            msg.words[0] = 0x40000000u;
            const char *s = "wr(DMA_CHEN, 1)";
            ulmk_ep_call(ep, &msg);
        """)
        self.write("../board-tree/drivers/a/src/client.c", mmio)
        self.write("../app-tree/src/foo_client.c", "REG_WRITE(x, 1);")
        self.check(0)
        out = self.check(1, "--boards", "../board-tree", "--apps", "../app-tree")
        self.assertEqual(out.count("[client-mmio]"), 6)
        self.assertIn("boards/drivers/a/src/client.c:2", out)
        self.assertIn("apps/src/foo_client.c:1", out)

    def test_register_headers_and_private_dependencies(self):
        self.write("drivers/can/src/client.c", """
            #include "can_internal.h"
            #include "IfxCan_reg.h"
            #include <soc/twai_reg.h>
            #include <stm32f429xx.h>
        """)
        self.write("drivers/can/src/server.c", '#include "IfxCan_reg.h"')
        self.write("drivers/can/include/can.h", '#include "../src/can_internal.h"')
        self.write("include/ulmk/api.h", "#include <kernel/include/ulmk_sched.h>")
        self.write("include/private/local.h", '#include "other_internal.h"')
        out = self.check(1)
        self.assertEqual(out.count("[include]"), 5)
        self.assertNotIn("server.c", out)
        self.assertNotIn("local.h", out)

    def test_missing_explicit_checkout_is_not_silently_skipped(self):
        self.assertIn("missing boards directory", self.check(2, "--boards", "../absent"))

    def test_optional_amp_tree_checks_production_clients(self):
        self.write("../transport/host/client.c", "mmio_write32(addr, 1);")
        self.write("../transport/tests/client.c", "mmio_write32(addr, 2);")
        out = self.check(1, "--amp", "../transport")
        self.assertIn("amp/host/client.c:1: error [client-mmio]", out)
        self.assertEqual(out.count("[client-mmio]"), 1)

    def test_port_terms_are_notes_only_in_kernel_comments(self):
        self.write("kernel/sched.c", 'const char *s = "/* CSA */";\n'
                   '/* CPU-local resource:\n * PCXI */\n// RISC-V\n')
        self.write("arch/new/port.c", "/* PCXI */")
        out = self.check(0)
        self.assertIn("sched.c:3: note [port-comment] PCXI", out)
        self.assertIn("sched.c:4: note [port-comment] RISC-V", out)
        self.assertEqual(out.count("[port-comment]"), 2)

    def test_notes_do_not_fail(self):
        self.write("arch/a/include/ulmk_arch.h", """
            /* void ulmk_arch_removed(void); */
            void ulmk_arch_present(void);
        """)
        self.write("docs/example.md", "`ulmk_arch_removed()` and `ulmk_arch_present()`")
        self.write("kernel/large.c", "void run(void)\n{\nsetup(true, false);\n"
                   + "step();\n" * 61 + "}\n")
        out = self.check(0)
        self.assertIn("[long-body]", out)
        self.assertIn("[boolean-pair]", out)
        self.assertIn("[docs-arch] ulmk_arch_removed", out)
        self.assertNotIn("ulmk_arch_present", out)


if __name__ == "__main__":
    unittest.main()
