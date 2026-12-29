# SPDX-License-Identifier: MIT
"""External component discovery without a sibling checkout."""

import os
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

import dev


class ComponentTest(unittest.TestCase):
    def test_sibling(self):
        with TemporaryDirectory() as tmp, patch.dict(os.environ):
            os.environ.pop("ULMK_EXTERNAL_COMPONENTS", None)
            workspace = Path(tmp) / "ulmk"
            with patch.object(dev, "WORKSPACE_ROOT", workspace):
                self.check_sibling(workspace)

    def check_sibling(self, workspace):
        self.assertEqual(dev._component_mounts(), [])
        with self.assertRaisesRegex(SystemExit, "unknown component"):
            dev._resolve_enabled_components(["ulmk_assymetric"], True)

        repo = workspace.parent / "ulmk_assymetric"
        (repo / "cmake").mkdir(parents=True)
        (repo / "CMakeLists.txt").write_text("include(cmake/ulmk_component.cmake)\n")
        (repo / "cmake/ulmk_component.cmake").write_text(
            "ulmk_component_register(NAME ulmk_assymetric ENABLED OFF)\n")
        app = workspace / "components/client"
        app.mkdir(parents=True)
        (app / "CMakeLists.txt").write_text(
            "ulmk_component_register(NAME client ENABLED OFF\n"
            "    REQUIRES ulmk_assymetric)\n")

        self.assertIn(f"{repo}:/ulmk_assymetric:ro", dev._component_mounts())
        enabled = dev._resolve_enabled_components(["client"], True)
        self.assertEqual(enabled, {"client", "ulmk_assymetric"})
        self.assertIn("-DULMK_COMP_ulmk_assymetric_ENABLED=ON",
                      dev._component_cmake_flags(enabled))
        self.assertIn("-DULMK_COMP_ulmk_assymetric_ENABLED=OFF",
                      dev._component_cmake_flags(dev._resolve_enabled_components([], True)))

        os.environ["ULMK_EXTERNAL_COMPONENTS"] = ""
        self.assertEqual(dev._component_mounts(), [])
        self.assertEqual(dev._component_names(), ["client"])
        self.assertIn("-DULMK_EXTERNAL_COMPONENTS=", dev._component_cmake_flags(set()))


if __name__ == "__main__":
    unittest.main()
