import hashlib
import hmac
import importlib.machinery
import importlib.util
import io
import socket
import subprocess
import sys
import threading
import unittest
from pathlib import Path

sys.dont_write_bytecode = True
path = Path(__file__).parent.parent / "docker/serve-launcher"
loader = importlib.machinery.SourceFileLoader("serve_launcher", str(path))
sl = importlib.util.module_from_spec(importlib.util.spec_from_loader("serve_launcher", loader))
loader.exec_module(sl)
sl.log = lambda message: None

KEY = b"0123456789abcdef0123456789abcdef"


class Settings(unittest.TestCase):
    def test_good(self):
        size, palette = sl.parse_settings(
            b"Size: 1024x768\nBasicBackground: #AABBCC\n"
            b"ObliqueLabelFont: -*-helvetica-bold-o-normal--14-*-*-*-*-*-iso8859-1\nFontAntialiasing: off\n")
        self.assertEqual(size, (1024, 768))
        self.assertEqual(palette, "BasicBackground: #aabbcc\nFontAntialiasing: off\nObliqueLabelFont: Nimbus Sans Bold Italic 10\n")

    def test_bad_values_fall_back(self):
        for line in (b"Size: 99999x1", b"Size: 100x100", b"Size: 9999x9999", b"Size: 1024x768;reboot",
                     b"BasicBackground: red", b"BasicBackground: #12345", b"BasicBackground: #112233;}*{x:y",
                     b"BasicBackground: url(http://example.com/)", b"BasicBackground: #112233 $(id)",
                     b"ObliqueLabelFont: ../../etc/passwd", b"FontAntialiasing: maybe", b"ObliqueLabelFont: -*-evil-bold-o-normal--14-*",
                     b"ObliqueLabelFont: -*-helvetica-bold-o-normal--14-*;}",
                     b"Command: reboot", b"\xff\xfe\x00", b"", b":::", b"Size", b"Size: \xd9\xa1\xd9\xa2\xd9\xa3x768"):
            with self.subTest(line):
                self.assertEqual(sl.parse_settings(line), (sl.DEFAULT_SIZE, ""))

    def test_one_bad_value_leaves_the_rest(self):
        self.assertEqual(sl.parse_settings(b"Size: x\nTextForeground: #000000\nNew: 1\nBasicBackground: no"),
                         (sl.DEFAULT_SIZE, "TextForeground: #000000\n"))

    def test_fonts(self):
        self.assertEqual(sl.parse_font("-adobe-times-medium-r-normal--24-240-75-75-p-124-iso8859-1"), "Nimbus Roman 18")
        self.assertEqual(sl.parse_font("-*-courier-medium-r-normal--12-*"), "Nimbus Mono PS 9")
        self.assertIsNone(sl.parse_font("Nimbus Sans 10"))


class FakeBrowser:
    def __init__(self):
        self.bodies = []

    def prepare(self, body, password):
        self.bodies.append(body)
        self.password = password
        return sl.parse_settings(body)[0]


class Conversation(unittest.TestCase):
    def talk(self, make):
        browser, slots = FakeBrowser(), threading.BoundedSemaphore(1)
        slots.acquire()
        ours, theirs = socket.socketpair()
        thread = threading.Thread(target=sl.handle, args=(theirs, "test", KEY, browser, slots))
        thread.start()
        ours.settimeout(5)
        hello = ours.recv(100)
        nonce = hello.split()[2]
        data = make(nonce)
        if data:
            ours.sendall(data)
        answer = ours.recv(200)
        ours.close()
        thread.join(5)
        self.assertTrue(slots.acquire(blocking=False), "the slot was not given back")
        return answer, browser

    def message(self, nonce, body, key=KEY):
        mac = hmac.new(key, b"settings " + nonce + b"\n" + body, hashlib.sha256).hexdigest().encode()
        return mac + b" %d\n" % len(body) + body

    def test_accepts(self):
        answer, browser = self.talk(lambda n: self.message(n, b"Size: 800x600\n"))
        self.assertEqual(answer, b"OK 800x600\n")
        self.assertRegex(browser.password, rb"^[\w-]{8}$")

    def test_refuses(self):
        body = b"Size: 800x600\n"
        cases = {
            "wrong key": lambda n: self.message(n, body, b"x" * 32),
            "replayed": lambda n: self.message(b"0" * 32, body),
            "changed": lambda n: self.message(n, body).replace(b"800x600", b"900x600"),
            "too long": lambda n: self.message(n, b"x" * 5000)[:80],
            "endless line": lambda n: b"a" * 81,
            "web request": lambda n: b"GET / HTTP/1.0\r\n",
        }
        for name, make in cases.items():
            with self.subTest(name):
                answer, browser = self.talk(make)
                self.assertEqual(answer[:3], b"NO ")
                self.assertEqual(browser.bodies, [])

    def test_gives_up_on_a_silent_client(self):
        sl.RECEIVE_SECONDS, before = 0.2, sl.RECEIVE_SECONDS
        try:
            answer, browser = self.talk(lambda n: b"")
        finally:
            sl.RECEIVE_SECONDS = before
        self.assertEqual((answer, browser.bodies), (b"", []))


class Password(unittest.TestCase):
    def test_an_old_timer_leaves_a_newer_password(self):
        stored = []
        store, sl.store_password = sl.store_password, lambda path, password: stored.append(password)
        try:
            browser = sl.Browser("unused", [])
            browser.launch = 2
            browser.forget_password(1)
            self.assertEqual(stored, [])
            browser.forget_password(2)
            self.assertEqual(len(stored), 1)
        finally:
            sl.store_password = store


class Key(unittest.TestCase):
    def test_reads_twice_and_refuses_a_short_one(self):
        source = io.BytesIO(KEY + b"\n")
        self.assertEqual((sl.read_key(source), sl.read_key(source)), (KEY, KEY))
        self.assertEqual(sl.read_key(io.BytesIO(b"ant-bee-cow\n")), b"ant-bee-cow")
        with self.assertRaises(SystemExit) as e:
            sl.read_key(io.BytesIO(b"tooshort\n"))
        self.assertNotIn("tooshort", str(e.exception))


class Prepare(unittest.TestCase):
    """A launch goes on without the size or the colours when setting them fails."""

    def test_failed_colours_are_tried_again(self):
        browser, tried, stored = sl.Browser("unused", []), [], []

        def run(command, **kwargs):
            self.assertIn("timeout", kwargs, command)
            tried.append(command[0])
            if command[0] in ("apply-palette", "xrandr"):
                raise subprocess.TimeoutExpired(command, 1)
            return subprocess.CompletedProcess(command, 0, stdout=b"")

        browser.ensure_running = lambda: None
        store, real = sl.store_password, sl.subprocess.run
        sl.store_password = lambda path, password: stored.append(password)
        sl.subprocess.run = run
        try:
            for _ in range(2):
                self.assertEqual(browser.prepare(b"Size: 800x600\nTextForeground: #000000\n", b"new"), (800, 600))
        finally:
            sl.store_password, sl.subprocess.run = store, real
        self.assertEqual(tried.count("apply-palette"), 2)
        self.assertEqual(stored[1::2], [b"new", b"new"])
        self.assertNotIn(b"new", stored[::2])


class Watch(unittest.TestCase):
    def closed(self, replace):
        """Close the browser during a launch. Return how often the viewer was closed."""
        browser, disconnected, exited = sl.Browser("unused", []), [], threading.Event()

        class Process:
            def wait(self):
                exited.set()

        browser.disconnect = lambda: disconnected.append(1)
        browser.process = Process()
        with browser.lock:
            thread = threading.Thread(target=browser.watch, args=[browser.process])
            thread.start()
            exited.wait(5)
            thread.join(0.1)
            self.assertEqual(disconnected, [], "it did not wait for the launch")
            if replace:
                browser.process = Process()
        thread.join(5)
        return len(disconnected)

    def test_closes_the_viewer(self):
        self.assertEqual(self.closed(replace=False), 1)

    def test_leaves_the_viewer_of_a_new_browser(self):
        self.assertEqual(self.closed(replace=True), 0)


if __name__ == "__main__":
    unittest.main()
