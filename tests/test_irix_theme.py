import importlib.machinery
import importlib.util
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from xml.etree import ElementTree

ROOT = Path(__file__).resolve().parent.parent
SCRIPT = ROOT / "docker/irix-theme"
loader = importlib.machinery.SourceFileLoader("irix_theme", str(SCRIPT))
t = importlib.util.module_from_spec(importlib.util.spec_from_loader("irix_theme", loader))
sys.dont_write_bytecode = True
loader.exec_module(t)

PAIRS = (("fg", "bg"), ("field_fg", "field"), ("sel_fg", "sel"), ("button_fg", "button"),
         ("hover_fg", "hover"), ("strip_fg", "strip"), ("link", "bg"))


class Palette(unittest.TestCase):
    def read(self, text):
        self.warnings = []
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / "p"
            p.write_text(text)
            return t.read_palette(p, self.warnings.append)

    def resolve(self, text):
        found = self.read(text)
        return t.resolve(found, self.warnings.append)[0]

    def assertReadable(self, c):
        for fg, bg in PAIRS:
            ratio = t.contrast(t.parse_color(c[fg]), t.parse_color(c[bg]))
            self.assertGreaterEqual(ratio, 4.5, f"{fg} on {bg}")

    def test_formats(self):
        got = self.read("! note\nBasicBackground: #ABC\n#define TextForeground #112233\n"
                        "TextFieldBackground: rgb:ff/00/80 ! pink\nTextSelectedBackground: #ffff00008080\n")
        self.assertEqual(got, {"BasicBackground": "#aabbcc", "TextForeground": "#112233",
                               "TextFieldBackground": "#ff0080", "TextSelectedBackground": "#ff0080"})
        self.assertEqual(self.warnings, [])

    def test_bad_value_is_reported_and_ignored(self):
        c = self.resolve("BasicBackground: blurple; } evil\n")
        self.assertEqual(c["bg"], "#bcbcbc")
        self.assertEqual(len(self.warnings), 1)

    def test_empty_and_missing_give_default(self):
        default = t.resolve({}, self.fail)
        self.assertEqual(t.resolve(t.read_palette("/nonexistent", lambda m: None), self.fail), default)
        self.assertEqual(default[0]["field"], "#d8c4bc")

    def test_all_shipped_palettes_need_no_correction(self):
        for p in (ROOT / "docker/palettes").glob("*.palette"):
            c = self.resolve(p.read_text())
            self.assertEqual(self.warnings, [], p.name)
            self.assertReadable(c)

    def test_unreadable_palette_is_corrected(self):
        c = self.resolve((ROOT / "tests/poor-contrast.palette").read_text())
        self.assertEqual(len(self.warnings), 2)
        self.assertReadable(c)

    def test_every_grey_and_poor_pair_ends_readable(self):
        for bg in range(0, 256, 5):
            for fg in range(0, 256, 51):
                c = self.resolve("BasicBackground: #%s\nTextForeground: #%s\nTextFieldBackground: #%s\n"
                                 "TextSelectedBackground: #%s\nTextSelectedForeground: #%s\n"
                                 % tuple("%02x" % v * 3 for v in (bg, fg, 255 - bg, bg, fg)))
                self.assertReadable(c)

    def test_scrollbar_follows_palette(self):
        css = t.scrollbar_css(self.resolve("ScrollBarControlBackground: #604020\nButtonBackground: #802000\n"))
        for color in ("#604020", "%23802000", "#b0a090", "#483018"):  # body, button, light, shadow
            self.assertIn(color, css)
        self.assertNotIn("#bcbcbc", css)
        self.assertEqual(css.count("{"), css.count("}"))

    def test_scrollbar_arrow_shows_on_any_button(self):
        for v in range(0, 256, 5):
            c = self.resolve("ButtonBackground: #%s\n" % ("%02x" % v * 3))
            self.assertGreaterEqual(t.contrast(t.parse_color(c["arrow"]), t.parse_color(c["button"])), 2)

    def test_antialiasing_is_on_unless_turned_off(self):
        def files(text):
            with tempfile.TemporaryDirectory() as d:
                run = subprocess.run([sys.executable, SCRIPT, "-", "--home", d], input=text, capture_output=True, text=True, check=True)
                config = Path(d) / ".config"
                return run.stderr, [(config / f).read_text() for f in
                                    ("fontconfig/fonts.conf", "irix-look/xsettingsd.conf", "gtk-3.0/settings.ini")]

        for text in ("", "FontAntialiasing: on"):
            for content in files(text)[1]:
                self.assertNotIn("antialias", content.lower())
        off = files("FontAntialiasing: Off")[1]
        ElementTree.fromstring(off[0])
        self.assertIn('<edit name="antialias" mode="assign"><bool>false</bool>', off[0])
        self.assertIn("Xft/Antialias 0", off[1])
        self.assertIn("gtk-xft-antialias=0", off[2])
        warnings, content = files("FontAntialiasing: maybe")
        self.assertIn("should be on or off", warnings)
        self.assertEqual(content, files("")[1])

    def test_writes_files(self):
        with tempfile.TemporaryDirectory() as d:
            run = subprocess.run([sys.executable, SCRIPT, "-", "--home", d],
                                 input=(ROOT / "docker/palettes/night.palette").read_text(), capture_output=True, text=True, check=True)
            name = run.stdout.strip()
            self.assertIn("#34324a", (Path(d) / ".themes" / name / "gtk-3.0/gtk.css").read_text())
            self.assertIn(name, (Path(d) / ".config/irix-look/xsettingsd.conf").read_text())
            self.assertIn(name, (Path(d) / ".config/gtk-3.0/settings.ini").read_text())

    @unittest.skipUnless(importlib.util.find_spec("fontTools") and shutil.which("fc-match"), "needs fontTools and fontconfig")
    def test_font_is_regular_except_in_the_language_of_the_menus(self):
        from fontTools.pens.boundsPen import BoundsPen
        from fontTools.ttLib import TTFont

        def match(style):
            out = subprocess.run(["fc-match", "-f", "%{family}\n%{file}", "Nimbus Sans" + style + ":fontformat=CFF"],
                                  capture_output=True, text=True, check=True).stdout
            family, _, path = out.partition("\n")
            return family.split(","), path

        def look(font, glyph):
            pen = BoundsPen(font.getGlyphSet())
            font.getGlyphSet()[glyph].draw(pen)
            return pen.bounds, font["hmtx"][glyph][0]

        (family, plain), (menu_family, bold_italic) = match(""), match(":bold:italic")
        if "Nimbus Sans" not in family or "Nimbus Sans" not in menu_family or plain == bold_italic:
            self.skipTest("needs Nimbus Sans, regular and bold italic")
        regular, menu = TTFont(plain), TTFont(bold_italic)
        if "CFF " not in regular or "CFF " not in menu:
            self.skipTest("needs Nimbus Sans with CFF outlines")
        with tempfile.TemporaryDirectory() as d:
            warnings = []
            t.make_font("Nimbus Sans Bold Italic 10", Path(d), warnings.append)
            self.assertEqual(warnings, [])
            made = TTFont(next(Path(d).iterdir()))
        gsub = made["GSUB"].table
        swap = gsub.LookupList.Lookup[0].SubTable[0].mapping
        for record in gsub.ScriptList.ScriptRecord:
            languages = {r.LangSysTag.strip(): r.LangSys.FeatureIndex for r in record.Script.LangSysRecord}
            if record.ScriptTag != "DFLT":
                self.assertEqual(list(languages), [t.UI_LANGUAGE])
                self.assertEqual(len(languages[t.UI_LANGUAGE]), 1)
            if record.Script.DefaultLangSys:
                self.assertEqual(record.Script.DefaultLangSys.FeatureIndex, [])
        for char in "Ag5é&Жω":
            glyph = made.getBestCmap()[ord(char)]
            self.assertEqual(look(made, glyph), look(regular, regular.getBestCmap()[ord(char)]), char)
            self.assertEqual(look(made, swap[glyph]), look(menu, menu.getBestCmap()[ord(char)]), char)


if __name__ == "__main__":
    unittest.main()
