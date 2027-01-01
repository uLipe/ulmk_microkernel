#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Exercise the documentation gate without modifying the checkout."""

from contextlib import redirect_stderr, redirect_stdout
from io import StringIO
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest

import docs


class GuideTests(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        subprocess.run(["git", "init", "-q"], cwd=self.root, check=True)
        self.source = self.root / "sample.c"
        self.source.write_text("/* doc:start use */\nrun();\n/* doc:end use */\n")
        self.block = "<!-- example: sample.c#use -->\n```c\nrun();\n```\n"
        for name in docs.LABEL:
            self.write(Path("docs/assets/icons", name + ".svg"), "<svg/>")
        for path in [Path("README.md"), *(Path("docs/en", s, "index.md") for s in docs.SECTIONS)]:
            for page in (path, docs.other(path)):
                text = f"# Test\n\n{docs.button(page)}\n\n"
                if page.parent == Path("."):
                    links = [f"[{s}](docs/{docs.language(page)}/{s}/index.md)" for s in docs.SECTIONS]
                    text += "\n".join(links) + "\n\n" + self.block
                self.write(page, text)
        self.readme = self.root / "README.md"

    def write(self, path, content):
        file = self.root / path
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text(content)

    def check(self, expected=None, sync=False):
        errors = StringIO()
        with redirect_stdout(StringIO()), redirect_stderr(errors):
            count = docs.check(self.root, guides=True, sync=sync)
        if expected:
            self.assertGreater(count, 0)
            self.assertIn(expected, errors.getvalue())
        else:
            self.assertEqual(count, 0, errors.getvalue())

    def test_read_only_then_sync(self):
        self.check()
        old = self.readme.read_text()
        self.source.write_text(self.source.read_text().replace("run();", "stop();"))
        self.check("stale example")
        self.assertEqual(old, self.readme.read_text())
        self.check(sync=True)
        self.assertIn("stop();", self.readme.read_text())
        self.check()

    def test_no_partial_sync(self):
        old = self.readme.read_text()
        self.source.write_text(self.source.read_text().replace("run();", "stop();"))
        peer = self.root / "README.pt-BR.md"
        peer.write_text(peer.read_text().replace("#use", "#unknown"))
        self.check("ambiguous excerpt", sync=True)
        self.assertEqual(old, self.readme.read_text())
        peer.write_text(peer.read_text().replace("#unknown", "#use"))
        self.source.write_text(self.source.read_text() * 2)
        self.check("ambiguous excerpt", sync=True)
        self.source.unlink()
        self.check("missing or external example")

    def test_invalid_source_and_unbound_code(self):
        old = self.readme.read_text()
        self.source.write_text("/* doc:start use */\n\n/* doc:end use */")
        self.check("empty or nested code block")
        self.readme.write_text(old.replace("sample.c#use", "sample.c#"))
        self.check("malformed example directive")
        self.readme.write_text(old.replace("<!-- example: sample.c#use -->", ""))
        self.check("unbound c example")

    def test_readme_without_example(self):
        self.readme.write_text(self.readme.read_text().replace(self.block, ""))
        self.check("README needs an inline C example")

    def test_language_drift(self):
        self.source.write_text(self.source.read_text() +
                               "/* doc:start other */\nrun();\n/* doc:end other */\n")
        self.readme.write_text(self.readme.read_text().replace("#use", "#other"))
        self.check("examples differ")

    def test_references_are_local_to_a_section(self):
        text = self.readme.read_text() + "\n## Reference\n[code](sample.c)\n"
        self.readme.write_text(text)
        peer = self.root / "README.pt-BR.md"
        peer.write_text(peer.read_text() + "\n## Referência\n[code](sample.c)\n")
        self.check()
        self.readme.write_text(text + "\n## Next\n[code](sample.c#L1)\n")
        self.check("outside reference")

    def test_diagrams(self):
        folder = Path("docs/assets/diagrams")
        xml = '<mxGraphModel background="#FFFFFF"><mxCell style="fillColor=#333333;"/></mxGraphModel>'
        xml = f"<mxfile><diagram>{xml}</diagram></mxfile>"
        for lang in ("en", "pt-BR"):
            path = folder / f"sample.{lang}.drawio"
            self.write(path, xml)
            png = self.root / path.with_suffix(".png")
            png.write_bytes(b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR")
        self.check()
        self.write(path, xml.replace("#333333", "#3333aa"))
        self.check("non-grayscale")
        self.write(path, xml.replace("#FFFFFF", "red"))
        self.check("non-grayscale")
        self.write(path, xml)
        png.write_bytes(b"placeholder")
        self.check("invalid PNG header")
        png.unlink()
        self.check("missing PNG export")
        png.write_bytes(b"placeholder")
        (self.root / path).unlink()
        self.check("missing translated diagram")
        self.check("missing draw.io source")


if __name__ == "__main__":
    unittest.main()
