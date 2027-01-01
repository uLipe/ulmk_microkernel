#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Exercise the CLI on tiny standalone trees without generated headers or git."""

import json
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
        self.write("drivers/can/src/hardware.c", '#include "IfxCan_reg.h"')
        self.write("drivers/can/include/can.h", '#include "../src/can_internal.h"')
        self.write("include/ulmk/api.h", "#include <kernel/include/ulmk_sched.h>")
        self.write("include/private/local.h", '#include "other_internal.h"')
        out = self.check(1)
        self.assertEqual(out.count("[include]"), 6)
        self.assertIn("server.c:1: error [include]", out)
        self.assertNotIn("hardware.c", out)
        self.assertNotIn("local.h", out)

    def test_driver_private_headers_across_boards_and_apps(self):
        self.write("../b/kit/drivers/pwm/src/_protocol.h", "")
        self.write("../b/kit/drivers/pwm/src/pwm_internal.h", "")
        self.write("../b/kit/drivers/pwm/src/client.c", '#include "_protocol.h"')
        self.write("../b/kit/drivers/gpio/src/server.c", """
            #include <pwm.h>
            #include "../../pwm/src/_protocol.h"
            #include <pwm_internal.h>
            #include "drivers/pwm/private/registers.h"
        """)
        self.write("../b/kit/board_services.c", '#include "drivers/pwm/src/_protocol.h"')
        self.write("../b/kit/amp/_protocol.h", "")
        self.write("../b/kit/amp/src/peer.c", '#include "../_protocol.h"')
        self.write("../b/kit/setup.cmake", """
            set(ULMK_BOARD_SOURCES drivers/pwm/src/server.c)
            list(APPEND ULMK_BOARD_INCLUDES "${kit}/drivers/pwm/src")
        """)
        self.write("../a/display_hello/src/main.c", '#include "_protocol.h"')
        out = self.check(1, "--boards", "../b", "--apps", "../a")
        self.assertEqual(out.count("[driver-private]"), 6, out)
        self.assertNotIn("client.c", out)

    def test_portable_driver_roles_and_shared_contracts(self):
        self.write("../b/common/pwm/_hardware.h", "int pwm_hw_start(void);")
        self.write("../b/common/pwm/_protocol.h", "msg->words[2] = duty;")
        self.write("../b/common/drivers.cmake", """
            set_property(SOURCE "${common}/pwm/server.c" APPEND PROPERTY INCLUDE_DIRECTORIES
                "${ULMK_CHIP_DIR}/drivers/pwm/src")
        """)
        self.write("../b/kit/drivers/pwm/src/pwm_internal.h", "")
        self.write("../b/common/pwm/server.c", """
            #include "_hardware.h"
            #include "_protocol.h"
            #include "pwm_internal.h"
            return pwm_hw_start();
        """)
        self.write("../b/kit/drivers/pwm/src/hardware.c", """
            #include "../../../../common/pwm/_hardware.h"
            #include <stm32h7xx_ll_tim.h>
            LL_TIM_EnableCounter(TIM1);
            TIM1->CR1 = 1;
        """)
        self.check(0, "--boards", "../b")
        self.write("../b/common/pwm/server.c", """
            #include "board_ll.h"
            LL_TIM_EnableCounter(TIM1);
            *(volatile uint32_t *)((uintptr_t)TIM_BASE + 4) = 0;
            REG_WRITE(addr, msg->words[2]);
        """)
        self.write("../b/common/pwm/_hardware.h", "void setup(GPIO_TypeDef *port);")
        self.write("../b/kit/drivers/pwm/include/pwm.h", "int pwm(Ifx_GTM *gtm);")
        self.write("../b/kit/drivers/pwm/src/client.c", """
            HAL_GPIO_WritePin(port, pin, state);
            IfxPort_setPinHigh(port, pin);
            msg.words[1] = 1;
        """)
        out = self.check(1, "--boards", "../b")
        for error in ("[include] board_ll.h", "[server-hal] LL_TIM_EnableCounter",
                      "[contract-hal] GPIO_TypeDef", "[api-hal] Ifx_GTM",
                      "[client-hal] HAL_GPIO_WritePin", "[client-hal] IfxPort_setPinHigh"):
            self.assertIn(error, out)
        self.assertEqual(out.count("[server-mmio]"), 2)
        self.assertEqual(out.count("[ipc-layout]"), 2)

    def test_no_inline_wire_layout_even_for_formerly_exempt_clients(self):
        client = "../b/witte_linum/drivers/qspi/src/client.c"
        original = """
            ulmk_msg_t msg = { .words = { value, (uint32_t)len } };
            status = msg.words[1];
            if (!msg.words[0]) read_bytes(&msg.words[2]);
            return msg.words[0];
        """
        self.write(client, original)
        self.assertEqual(5, self.check(1, "--boards", "../b").count("[ipc-layout]"))
        self.write(client, "return qspi_result(&msg, data, len, sr, cr);")
        self.write("../b/witte_linum/drivers/qspi/src/qspi_internal.h", original)
        self.check(0, "--boards", "../b")
        self.write(client, original + " HAL_Unsafe();")
        self.write("../b/other/drivers/qspi/src/client.c", original)
        out = self.check(1, "--boards", "../b")
        self.assertIn("[client-hal]", out)
        self.assertIn("boards/other/drivers/qspi/src/client.c:2: error [ipc-layout]", out)

    def test_dm_consumers_and_backend_bindings(self):
        dm = '#include <ulmk_device.h>\nulmk_device_open("/dev/echo0", &dev);'
        requires = "REQUIRES ulmk_userspace_drivers"
        self.write("CMakeLists.txt", 'set(ULMK_EXTERNAL_COMPONENTS "ulmk_userspace_drivers")')
        self.write("tests/sdk_suite/device_manager/root.c", dm)
        self.write("../a/silicon/silicon_device_manager/src/root_thread.c", dm)
        self.write("../a/silicon/silicon_device_manager/CMakeLists.txt", requires)
        self.write("../a/display_hello/CMakeLists.txt", requires)
        self.write("../a/display_touch/src/root_thread.c", dm)
        self.write("../a/lvgl_benchmark/src/port_disp.h", "#include <ulmk/screen.h>")
        self.write("../a/tests/Makefile", "CPPFLAGS += -I../ulmk_userspace_drivers/include")
        self.write("../a/tests/dirty.c", dm)
        self.write("../b/kit/components/demo/CMakeLists.txt", requires)
        self.write("../b/kit/components/demo/root.c", dm)
        self.write("../b/common/drivers.cmake", "if(ULMK_COMP_ulmk_userspace_drivers_ENABLED)")
        self.write("../b/kit/drivers/qspi/src/server.c", """
            #include <ulmk/driver.h>
            struct ulmk_device_binding result;
            static const struct ulmk_dev_ops ops;
            ulmk_dev_serve(ep, &ops, ctx);
        """)
        self.write("../a/tests/standalone.c", dm)
        self.write("../b/kit/board_services.c", """
            /* #include <ulmk_device.h> */
            const char *msg = "ulmk_open not used";
            #include "board_internal.h"
        """)
        self.write("../b/kit/setup.cmake", """
            # ulmk_device_classes
            #[[ old
              set(ULMK_COMP_ulmk_device_manager_ENABLED ON)
            ]]
        """)
        self.check(0, "--boards", "../b", "--apps", "../a")
        bad = {
            "kernel/init.c": "ulmk_device_manager_init(info);",
            "include/ulmk/boot.h": "#include <ulmk/driver.h>",
            "arch/new/port.c": "ulmk_open(path, &dev);",
            "../b/kit/board_services.c": '#include "board_devices.h"',
            "../b/kit/drivers/adc/src/client.c": "ulmk_dev_t dev;",
            "../b/kit/drivers/can/src/server.c": "ulmk_dev_register(path, ep, tid, 0, 0);",
            "../b/kit/drivers/pwm/src/hardware.c": 'ulmk_device_open("/dev/pwm", &pwm);',
            "../b/kit/drivers/gpio/src/server.c": 'const char *path = "/dev/gpio0";',
            "../b/kit/drivers/pwm_dm/src/server.c": "int dummy;",
            "../b/kit/setup.cmake": "set(ULMK_COMP_ulmk_userspace_drivers_ENABLED ON)",
            "../b/kit/deps/driver.cmake": "if(EXISTS ${ROOT}/ulmk_device_classes/include)",
            "../b/kit/drivers/pwm/CMakeLists.txt": requires,
            "../a/display_hello/CMakeLists.txt": "REQUIRES ulmk_device_manager",
            "../a/tests/Makefile": "CPPFLAGS += -I../ulmk_device_classes/include",
            "boards/x/board.cmake": "list(APPEND SOURCES board_devices.c)",
        }
        for path, source in bad.items():
            self.write(path, source)
        out = self.check(1, "--boards", "../b", "--apps", "../a")
        for path in bad:
            self.assertIn(f"{path.removeprefix('../b/').removeprefix('../a/')}:1: error [native-dm]",
                          out)

    def test_board_examples_are_consumers_not_native_drivers(self):
        self.write("../b/examples/demo/CMakeLists.txt", "REQUIRES ulmk_userspace_drivers")
        self.write("../b/examples/demo/root.c", '#include <ulmk/can.h>')
        self.check(0, "--boards", "../b")
        self.write("../b/examples/demo/root.c", '#include <can.h>')
        self.write("../b/kit/drivers/can/examples/demo.c", '#include <ulmk_device.h>')
        out = self.check(1, "--boards", "../b")
        self.assertIn("examples/demo/root.c:1: error [native-client]", out)
        self.assertIn("kit/drivers/can/examples/demo.c:1: error [native-dm]", out)

    def test_consumers_cannot_import_private_driver_headers(self):
        self.write("../d/classes/pwm/_protocol.h", "")
        self.write("../d/classes/pwm/server.c", '#include "_protocol.h"')
        self.write("../b/kit/drivers/pwm/src/server.c", "#include <pwm/_protocol.h>")
        args = ("--boards", "../b", "--drivers", "../d")
        self.assertIn("[class-contract]", self.check(1, *args))
        self.write("../b/kit/components/demo/root.c", '#include "pwm/_protocol.h"')
        self.write("../b/kit/components/demo/CMakeLists.txt",
                   "include_directories(drivers/pwm/src)")
        self.write("../a/display_hello/src/root.c", '#include "device_internal.h"')
        self.write("../d/classes/pwm/client.c", "msg.words[0] = 1; REG_WRITE(reg, 1);")
        out = self.check(1, *args, "--apps", "../a")
        self.assertEqual(out.count("[driver-private]"), 3)
        self.assertIn("[client-mmio]", out)
        self.assertIn("[ipc-layout]", out)

    def test_port_cannot_reimplement_a_class_or_leak_legacy_client(self):
        for port, name in (("touch", "input"), ("asclin", "uart"), ("display", "screen"),
                           ("button", "input")):
            self.write(f"../d/classes/{name}/_hardware.h", "int init(void);")
            self.write(f"../b/kit/drivers/{port}/src/start.c",
                       f"#include <{name}/_hardware.h>\nulmk_ep_recv(ep, &msg, &sender);")
        self.write("../b/kit/drivers/dma/src/server.c", "ulmk_ep_recv(ep, &msg, &sender);")
        self.write("../b/kit/drivers/qspi/src/server.c", "ulmk_ep_recv(ep, &msg, &sender);")
        self.write("../a/demo/src/root.c", "#include <display.h>")
        out = self.check(1, "--boards", "../b", "--drivers", "../d", "--apps", "../a")
        self.assertNotIn("[driver-private]", out)
        self.assertEqual(out.count("[private-server]"), 6)
        self.assertIn("[native-client] display.h", out)

    def test_unlisted_ports_and_missing_drivers_are_visible(self):
        self.write("../b/kit/board.cmake", "set(UL_BOARD_ARCH arm)")
        self.write("../b/tc275_lite/board.cmake", "set(UL_BOARD_ARCH tricore)")
        self.write("../b/tc275_lite/drivers/foo/src/hardware.c", "int foo(void);")
        out = self.check(1, "--boards", "../b")
        self.assertIn("[driver-inventory] unlisted board", out)
        self.assertIn("[driver-inventory] unlisted foo", out)
        self.assertIn("[driver-inventory] missing button", out)

    def test_class_requires_common_server_in_conformance(self):
        for name in "adc can gpio i2c input pwm screen spi uart".split():
            base = f"../d/classes/{name}"
            self.write(f"../d/include/ulmk/{name}.h", "int api(void);")
            self.write(f"{base}/_hardware.h", "int start(void);")
            self.write(f"{base}/_protocol.h", "#define REQUEST 1")
            self.write(f"{base}/client.c", '#include "_protocol.h"\nulmk_ep_call(ep, &msg);')
            self.write(f"{base}/server.c", '#include "_protocol.h"\nulmk_ep_recv(ep, &msg, &tid);')
            self.write(f"../d/tests/conformance/{name}/Makefile",
                       f"SOURCES = {name}/client.c {name}/server.c")
        for name in ("gpsr", "dma", "pinmux"):
            base = f"../d/services/{name}"
            self.write(f"{base}/_protocol.h", "#define REQUEST 1")
            self.write(f"{base}/client.c", 'ulmk_ep_call(ep, &msg);')
            self.write(f"{base}/server.c", 'ulmk_ep_recv(ep, &msg, &tid);')
        self.write("../d/include/ulmk/spi_backend.h", "int start(void);")
        self.check(0, "--drivers", "../d")
        self.write("../d/tests/conformance/screen/Makefile", "SOURCES = screen/client.c # screen/server.c")
        self.write("../d/classes/gpio/server.c", "/* ulmk_ep_recv() */")
        self.write("../d/services/dma/server.c", "/* ulmk_ep_recv() */")
        out = self.check(1, "--drivers", "../d")
        self.assertIn("[class-test]", out)
        self.assertIn("[class-contract]", out)
        self.assertIn("[service-contract]", out)

    def test_native_build_checks_realized_dependencies(self):
        self.write("build/CMakeCache.txt", "_ULMK_ALL_COMPONENTS:INTERNAL=ulmk_userspace_drivers\n"
                   "ULMK_COMP_ulmk_userspace_drivers_ENABLED:BOOL=OFF\n"
                   "ULMK_CHIP_DIR:PATH=/b/witte_linum\n")
        self.write("build/compile_commands.json", '[{"file":"pwm.c"}]')
        self.write("build/ulmk.map", "LOAD pwm.c.o\n")
        self.check(0, "--native-build", "build")
        self.write("build/CMakeCache.txt", "ULMK_COMP_ulmk_userspace_drivers_ENABLED:BOOL=ON\n")
        self.write("build/compile_commands.json",
                   '[{"file":"pwm.c","command":"cc -I/ulmk_userspace_drivers/include"}]')
        self.write("build/ulmk.map", "    0x80000000 ulmk_dev_serve\n")
        out = self.check(1, "--native-build", "build", "--native-build", "absent")
        self.assertEqual(out.count("[native-dm]"), 3)
        self.assertEqual(out.count("missing native build artifact"), 3)

    def test_drivers_build_requires_all_backends_and_per_source_includes(self):
        self.write("build/CMakeCache.txt", "ULMK_CHIP_DIR:PATH=/b/witte_linum\n")
        self.write("build/ulmk.map", "LOAD libulmk_comp_ulmk_userspace_drivers.a\n")
        units = [{"file": f"/ulmk_userspace_drivers/classes/{name}/{unit}.c"}
                 for name in "i2c pwm uart can screen input gpio adc spi".split()
                 for unit in ("server", "client")]
        units[0]["command"] = "cc -I/b/witte_linum/drivers/i2c/src"
        units += [{"file": f"/ulmk_userspace_drivers/services/{name}/{unit}.c"}
                  for name in ("pinmux", "dma") for unit in ("server", "client")]
        units += [{"file": f"/b/witte_linum/drivers/{port}/src/hardware.c"}
                  for port in "i2c pwm adc can uart gpio display touch dma pinmux qspi".split()]
        commands = json.dumps(units)
        self.write("build/compile_commands.json", commands)
        self.check(0, "--drivers-build", "build")
        exposed = commands.replace("cc -I", "cc -I/b/witte_linum/deps/cmsis_core -I")
        self.write("build/compile_commands.json", exposed)
        self.assertIn("[vendor-private]", self.check(1, "--drivers-build", "build"))
        self.write("build/compile_commands.json", commands.replace("pwm/src/hardware.c", "foo.c")
                   .replace("classes/i2c/server.c", "app/client.c"))
        out = self.check(1, "--drivers-build", "build")
        self.assertIn("[driver-private] i2c", out)
        self.assertEqual(out.count("missing driver source"), 2)
        self.write("build/CMakeCache.txt",
                   "ULMK_CHIP_DIR:PATH=/board\nULMK_BOARD_NAME:STRING=witte_linum\n")
        self.write("build/compile_commands.json", commands.replace("/b/witte_linum", "/board"))
        self.check(0, "--drivers-build", "build")
        self.write("build/compile_commands.json", "[]")
        self.assertIn("invalid compilation database", self.check(1, "--native-build", "build"))

    def test_no_vendor_weak_macros_or_resurrected_board_fallback(self):
        self.write("../b/tc275_lite/board_printk_stub.c",
                   "__attribute__((weak, noreturn)) void ulmk_sim_exit(int code);")
        self.write("../b/kit/board.c", '__weak void f(void);\n__WEAK int g;\n_Pragma("weak h")')
        self.write("../b/kit/deps/vendor/hook.c", "__WEAK int h;")
        out = self.check(1, "--boards", "../b")
        self.assertEqual(out.count("[weak]"), 4)
        self.assertIn("[weak] ulmk_sim_exit", out)

    def test_missing_explicit_checkout_is_not_silently_skipped(self):
        self.assertIn("missing boards directory", self.check(2, "--boards", "../absent"))
        self.write("../empty/README.md", "")
        self.assertIn("empty apps checkout", self.check(2, "--apps", "../empty"))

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
