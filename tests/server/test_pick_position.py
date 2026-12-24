import importlib.machinery
import importlib.util
import os
import sys
import unittest

path = os.path.join(os.path.dirname(__file__), "..", "..", "server", "pick-position")
loader = importlib.machinery.SourceFileLoader("pick_position", path)
pick = importlib.util.module_from_spec(importlib.util.spec_from_loader("pick_position", loader))
sys.dont_write_bytecode = True
loader.exec_module(pick)


class PickPosition(unittest.TestCase):
    def test_guess(self):
        self.assertEqual(pick.guess_monitors(3840, 1080), [(0, 0, 1920, 1080), (1920, 0, 1920, 1080)])
        for one in ((1280, 1024), (1920, 1200), (3440, 1440)):
            self.assertEqual(pick.guess_monitors(*one), [(0, 0) + one])
        self.assertEqual(len(pick.guess_monitors(2560, 1024)), 2)

    def test_position(self):
        two = pick.guess_monitors(3840, 1080)
        self.assertEqual(pick.position(two, (100, 100), (1280, 960)), (320, 60))
        self.assertEqual(pick.position(two, (1920, 100), (1280, 960)), (2240, 60))
        self.assertEqual(pick.position([(0, 0, 1024, 768)], (5, 5), (1280, 960)), (0, 0))


if __name__ == "__main__":
    unittest.main()
