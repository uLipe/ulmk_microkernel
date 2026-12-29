# SPDX-License-Identifier: MIT
import unittest

import syscall_bench as bench


def fixture(profile="up-router"):
    router = profile.endswith("-router")
    smp = profile.startswith("smp-")
    lines = [f"BENCH {int(router)} {int(smp)} 200000000 100000000 128"]
    names = bench.inventory()
    if not router:
        names[0] = "PROBE"
    for nr, name in names.items():
        if name == "IRQ_KICK" or (not router and name in ("EXIT", "WCET_BIND")):
            continue
        paths = ["ok"]
        if name == "PROBE":
            paths = ["counter_pair", "first_store", "second_store"]
        elif name in bench.CACHE:
            paths = ["enotsup"]
        elif name == "THREAD_GET_PRIO":
            paths = ["live", "esrch"]
        elif name in ("EP_CREATE", "EP_DESTROY"):
            paths = ["base", "plus8"]
        elif name in ("EP_RECV", "EP_REPLY"):
            paths = ["local", "queued1", "queued4"]
        elif name.startswith("EP_"):
            paths = ["local", "timeout"] if name == "EP_CALL_TIMEOUT" else ["local"]
        elif name in ("MMAP", "MUNMAP", "MEM_GRANT", "MEM_REVOKE"):
            paths = ["anon64", "anon256", "anon1024", "anon256_plus4"]
        if smp and name in ("EP_CALL", "EP_CALL_TIMEOUT", "EP_RECV", "EP_REPLY", "EP_REPLY_RECV"):
            paths.append("remote")
        for path in paths:
            if name in bench.ONCE:
                lines.append(f"B {nr} once 1 99")
            else:
                for start in range(1, 129, 8):
                    lines.append(f"B {nr} {path} {start}" + " 99" * 8)
    return "\n".join(lines + ["BENCH PASS"])


class BenchTest(unittest.TestCase):
    def test_coverage(self):
        names = bench.inventory()
        self.assertEqual(len(names), 46, "classify new syscalls before release")
        self.assertEqual(names[68], "IRQ_KICK")
        runs = {}
        for profile in bench.PROFILES:
            result = bench.parse(fixture(profile), profile, names)
            self.assertIn("IRQ_KICK", result["excluded"])
            self.assertEqual(result["supported"], 42 if profile.endswith("-router") else 40)
            self.assertEqual(result["samples"]["IRQ_BIND/once"], [99])
            runs[profile] = result
        self.assertIn("| EP_CALL/remote | — | — | 0.495 | 0.990 |", bench.summary(runs))

    def test_missing_remote_or_probe(self):
        log = fixture("smp-user")
        for bad in (log.replace("B 31 remote", "ignored"),
                    log.replace("B 0 counter_pair", "ignored")):
            with self.assertRaisesRegex(ValueError, "missing paths"):
                bench.parse(bad, "smp-user", bench.inventory())

    def test_reject_invalid_capture(self):
        log = fixture()
        for bad in (log.replace("BENCH PASS", "BENCH FAIL"),
                    log.replace("B 11 ok", "B 11 ok_missing", 1),
                    log.replace("B 11 ok 9 ", "B 11 ok 1 "),
                    log.replace("B 11 ok", "B 99 ok"),
                    log.replace("B 11 ok 1 99", "B 11 ok 1 0"),
                    log.replace("B 4 enotsup", "B 4 ok"),
                    log.replace("B 75 live", "ignored"),
                    log.replace("B 1 anon64", "ignored"),
                    log.replace("BENCH 1 0", "BENCH 1 1")):
            with self.assertRaises(ValueError):
                bench.parse(bad, "up-router", bench.inventory())

    def test_nearest_rank(self):
        self.assertEqual(bench.stats([42]), (1, 42, 42, None, None, 42))
        self.assertEqual(bench.stats(list(range(128, 0, -1))),
                         (128, 1, 64.5, 122, 127, 128))

    def test_report_comparison(self):
        names = bench.inventory()
        run = bench.parse(fixture(), "up-router", names)
        run.update(flags="-Ofast", app_flags="-O2", elf_sha256="test",
                   config={"TICK_HZ": "1000"}, bytes={"kernel_text": 100})
        result = dict(ids=names, compiler="cc", runs={"up-router": run},
                      revisions={}, reserved=sorted(bench.RESERVED))
        report = bench.report(result, result)
        self.assertIn("0.495 | +0.0%", report)
        self.assertIn("`kernel_text`: 100 B (+0 B)", report)
        self.assertIn("IRQ_BIND/once | 1 | 99 | 99 | — | — | 99 | 0.495 | —", report)
        with self.assertRaises(ValueError):
            bench.report(result, dict(result, compiler="other"))
        old = dict(run, config={"TICK_HZ": "100"})
        with self.assertRaises(ValueError):
            bench.report(result, dict(result, runs={"up-router": old}))


if __name__ == "__main__":
    unittest.main()
