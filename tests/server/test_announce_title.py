# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
import importlib.machinery
import importlib.util
import pathlib
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.dont_write_bytecode = True
loader = importlib.machinery.SourceFileLoader("announce_title", str(ROOT / "server/announce-title"))
a = importlib.util.module_from_spec(importlib.util.spec_from_loader("announce_title", loader))
loader.exec_module(a)
G = 1 << 30


class MemoryTest(unittest.TestCase):
    def figures(self, limit=4 * G, used=2 * G, cache=G, stopped=0, machine=64 * G, **files):
        files = {"memory.max": f"{limit}\n", "memory.current": f"{used}\n",
                 "memory.stat": f"anon 5\ninactive_file {cache}\n", "memory.events": f"oom 9\noom_kill {stopped}\n",
                 "meminfo": f"MemTotal:  {machine // 1024} kB\n", **files}
        with tempfile.TemporaryDirectory() as t:
            for name, text in files.items():
                if text is not None:
                    pathlib.Path(t, name).write_text(text)
            return a.Memory(t, t + "/meminfo").figures()

    def test_leaves_out_file_cache(self):
        self.assertEqual(self.figures(stopped=3), (25, 3))

    def test_no_limit_no_figures(self):
        self.assertIsNone(self.figures(limit="max"))

    def test_the_machine_can_have_less_than_the_limit(self):
        self.assertEqual(self.figures(limit=64 * G, machine=2 * G), (50, 0))

    def test_stays_within_0_and_100(self):
        self.assertEqual(self.figures(used=5 * G, cache=0), (100, 0))
        self.assertEqual(self.figures(used=1, cache=5), (0, 0))

    def test_another_kind_of_system(self):
        self.assertIsNone(self.figures(**{"memory.max": None}))
        self.assertIsNone(self.figures(**{"memory.events": "low 0\n"}))

    def test_the_name(self):
        self.assertEqual(a.name_for("A page", (43, 1)), "\x0143 1\x02A page")
        self.assertEqual(a.name_for("A page", None), "A page")

    def test_a_title_cannot_fake_it(self):
        self.assertEqual(a.mirror.latin1("\x0199 9\x02Bad"), "99 9Bad")


if __name__ == "__main__":
    unittest.main()
