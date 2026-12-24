"""Runs mirror-window between two Xvfb servers. Needs Xvfb and python-xlib."""
import importlib.machinery
import importlib.util
import os
import subprocess
import sys
import time
import unittest

from Xlib import X, Xatom
from Xlib.display import Display

SCRIPT = os.path.join(os.path.dirname(__file__), "..", "..", "server", "mirror-window")
loader = importlib.machinery.SourceFileLoader("mirror_window", SCRIPT)
mirror = importlib.util.module_from_spec(importlib.util.spec_from_loader("mirror_window", loader))
sys.dont_write_bytecode = True
loader.exec_module(mirror)
SRC, DST = ":91", ":92"


def connect(name):
    for _ in range(50):
        try:
            return Display(name)
        except Exception:
            time.sleep(0.1)
    raise RuntimeError("no display " + name)


def window(d, parent, instance=None):
    w = parent.create_window(0, 0, 50, 50, 0, d.screen().root_depth)
    if instance:
        w.set_wm_class(instance, "Vncviewer")
    d.sync()
    return w


class MirrorWindow(unittest.TestCase):
    def setUp(self):
        self.procs = [subprocess.Popen(["Xvfb", n], stderr=subprocess.DEVNULL) for n in (SRC, DST)]
        self.src, self.dst = connect(SRC), connect(DST)
        frame = window(self.dst, self.dst.screen().root)  # as a reparenting WM does
        self.viewer = window(self.dst, frame, "mine")
        self.other = window(self.dst, self.dst.screen().root, "vncviewer")
        self.other.set_wm_name("TightVNC: other")
        self.dst.sync()
        self.page = window(self.src, self.src.screen().root)
        self.titler = subprocess.Popen([sys.executable, SCRIPT, SRC, DST, "mine"])
        self.procs.append(self.titler)

    def tearDown(self):
        self.src.close(), self.dst.close()
        for p in reversed(self.procs):
            p.terminate()
            p.wait()

    def title(self, win, text):
        a = self.src.intern_atom
        win.change_property(a("_NET_WM_NAME"), a("UTF8_STRING"), 8, text.encode())
        self.src.sync()

    def activate(self, win):
        self.src.screen().root.change_property(
            self.src.intern_atom("_NET_ACTIVE_WINDOW"), Xatom.WINDOW, 32, [win.id if win else 0])
        self.src.sync()

    def expect(self, text):
        want = text.encode("latin-1")
        got = None
        for _ in range(50):
            got = [self.viewer.get_full_property(p, X.AnyPropertyType) for p in (Xatom.WM_NAME, Xatom.WM_ICON_NAME)]
            got = [g and (g.value if isinstance(g.value, bytes) else g.value.encode("latin-1")) for g in got]
            if got == [want, want]:
                return
            time.sleep(0.1)
        self.fail(f"wanted {want!r}, got {got!r}")

    def test_follows_browser(self):
        self.expect("Chromium")
        self.title(self.page, "Silicon Graphics \u2013 Wikipedia - Chromium")
        self.activate(self.page)
        self.expect("Silicon Graphics - Wikipedia - Chromium")
        self.title(self.page, "Caf\u00e9 \u201cM\u0101ori\u201d - Chromium")
        self.expect('Caf\u00e9 "Maori" - Chromium')
        self.title(self.page, "\u65e5\u672c\u8a9e - Chromium")
        self.expect("Chromium")

        second = window(self.src, self.src.screen().root)
        self.title(second, "Second window - Chromium")
        self.activate(second)
        self.expect("Second window - Chromium")

        dialog = window(self.src, self.src.screen().root)
        dialog.set_wm_transient_for(self.page)
        self.title(dialog, "Save File")
        self.title(self.page, "Page - Chromium")
        self.activate(dialog)
        self.expect("Page - Chromium")

        self.activate(None)
        second.destroy()
        self.src.sync()
        time.sleep(0.5)
        self.expect("Page - Chromium")
        self.assertEqual(self.other.get_wm_name(), "TightVNC: other")

        self.viewer.destroy()
        self.dst.sync()
        self.assertEqual(self.titler.wait(5), 0)

    def cursor(self, d):
        d.sync()
        return mirror.GetCursorImage(
            display=d.display, opcode=d.display.get_extension_major("XFIXES"))

    def test_cursor(self):
        self.expect("Chromium")
        for d in (self.src, self.dst):
            d.xfixes_query_version()
        self.viewer.query_tree().parent.map()
        self.viewer.map()
        self.viewer.warp_pointer(20, 20)
        root = self.src.screen().root
        root.warp_pointer(20, 20)
        font = self.src.open_font("cursor")
        seen = set()
        for glyph in (68, 60, 152):  # arrow, hand, text
            root.change_attributes(cursor=font.create_glyph_cursor(
                font, glyph, glyph + 1, (0, 0, 0), (65535, 65535, 65535)))
            want = self.cursor(self.src)
            for _ in range(50):
                got = self.cursor(self.dst)
                if list(got.pixels) == list(want.pixels):
                    break
                time.sleep(0.1)
            self.assertEqual(list(got.pixels), list(want.pixels))
            self.assertEqual((got.xhot, got.yhot), (want.xhot, want.yhot))
            seen.add(tuple(got.pixels))
        self.assertEqual(len(seen), 3)

    def test_two_color(self):
        class Image:
            width, height, xhot, yhot = 4, 2, 3, 1
            pixels = [0xFF000000, 0xFFFFFFFF, 0, 0x40000000, 0xFF0000FF, 0xFFFFFF00, 0, 0]
        self.assertEqual(mirror.two_color(Image, 64, 64), (
            4, 2, 3, 1, [(0, 0), (1, 0), (0, 1), (1, 1)], [(0, 0), (0, 1)]))
        self.assertEqual(mirror.two_color(Image, 2, 2)[:4], (2, 1, 1, 0))


if __name__ == "__main__":
    unittest.main()
