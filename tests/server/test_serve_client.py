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
path = Path(__file__).parent.parent.parent / "server/serve-client"
loader = importlib.machinery.SourceFileLoader("serve_client", str(path))
sl = importlib.util.module_from_spec(importlib.util.spec_from_loader("serve_client", loader))
loader.exec_module(sl)
sl.log = lambda message: None

KEY = b"0123456789abcdef0123456789abcdef"


class Settings(unittest.TestCase):
    def test_good(self):
        size, palette, may_restart, named = sl.parse_settings(
            b"Size: 1024x768\nBasicBackground: #AABBCC\n"
            b"ObliqueLabelFont: -*-helvetica-bold-o-normal--14-*-*-*-*-*-iso8859-1\nFontAntialiasing: off\n")
        self.assertEqual((size, may_restart, named), ((1024, 768), True, True))
        self.assertEqual(palette, "BasicBackground: #aabbcc\nFontAntialiasing: off\nObliqueLabelFont: Nimbus Sans Bold Italic 10\n")

    def test_bad_values_fall_back(self):
        for line in (b"Size: 99999x1", b"Size: 100x100", b"Size: 9999x9999", b"Size: 1024x768;reboot",
                     b"BasicBackground: red", b"BasicBackground: #12345", b"BasicBackground: #112233;}*{x:y",
                     b"BasicBackground: url(http://example.com/)", b"BasicBackground: #112233 $(id)",
                     b"ObliqueLabelFont: ../../etc/passwd", b"FontAntialiasing: maybe", b"ObliqueLabelFont: -*-evil-bold-o-normal--14-*",
                     b"ObliqueLabelFont: -*-helvetica-bold-o-normal--14-*;}",
                     b"Command: reboot", b"\xff\xfe\x00", b"", b":::", b"Size", b"Size: \xd9\xa1\xd9\xa2\xd9\xa3x768"):
            with self.subTest(line):
                self.assertEqual(sl.parse_settings(line), (sl.DEFAULT_SIZE, "", True, True))

    def test_one_bad_value_leaves_the_rest(self):
        self.assertEqual(sl.parse_settings(b"Size: x\nTextForeground: #000000\nNew: 1\nBasicBackground: no"),
                         (sl.DEFAULT_SIZE, "TextForeground: #000000\n", True, True))

    def test_restart_can_be_refused(self):
        self.assertEqual(sl.parse_settings(b"Restart: no"), (sl.DEFAULT_SIZE, "", False, True))

    def test_name_can_be_refused(self):
        self.assertEqual(sl.parse_settings(b"NameBTTF: no"), (sl.DEFAULT_SIZE, "", True, False))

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

    def close(self, launch):
        self.closed = launch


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

    def test_closes(self):
        answer, browser = self.talk(lambda n: self.message(n, b"Close: 12ab\n"))
        self.assertEqual((answer, browser.closed, browser.bodies), (b"OK closed\n", "12ab", []))

    def test_launch_names(self):
        for body, name in ((b"Size: 800x600\nLaunch: 0f\nRestart: no\n", "0f"), (b"Launch: xyz\n", None),
                           (b"Launch: \n", None), (b"Launch: " + b"a" * 33, None), (b"X-Launch: 0f\n", None), (b"", None)):
            self.assertEqual(sl.parse_name(body, "Launch"), name)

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

        browser.ensure_running = lambda may_restart: None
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


class Restart(unittest.TestCase):
    """A running browser restarts only for what it can't change while it runs."""

    def started(self, before, after, may_restart=True, named=True):
        browser, commands, stopped = sl.Browser("unused", ["--flag", "http://start.example/"]), [], []
        names = self.names = []

        class Process:
            def __init__(self, command, **kwargs):
                commands.append(command)
                names.append(kwargs["env"]["NAME_BTTF"])

            def poll(self):
                return None

            def wait(self, timeout=None):
                return 0

        def x(*command, **kwargs):
            if command == ("close-windows",):
                stopped.append(1)
            return "0x1"

        looks = [before]
        real = sl.look_at_start, sl.subprocess.Popen, browser.x
        sl.look_at_start, sl.subprocess.Popen = lambda: looks[0], Process
        browser.x = x
        browser.disconnect = lambda: None
        try:
            browser.ensure_running()
            looks[0], browser.name_bttf = after, named
            browser.ensure_running(may_restart)
            browser.ensure_running(may_restart)
        finally:
            sl.look_at_start, sl.subprocess.Popen = real[:2]
        return commands, len(stopped)

    def test_same_look(self):
        self.assertEqual(self.started("a", "a"), ([["start-chromium", "--flag", "http://start.example/"]], 0))

    def test_new_look_brings_the_tabs_back(self):
        commands, stopped = self.started("a", "b")
        self.assertEqual(commands[1:], [["start-chromium", "--restore-last-session", "--flag"]])
        self.assertEqual(stopped, 1)

    def test_another_name_too(self):
        commands, stopped = self.started("a", "a", named=False)
        self.assertEqual((len(commands), stopped, self.names), (2, 1, ["yes", "no"]))

    def test_not_if_the_user_said_no(self):
        commands, stopped = self.started("a", "b", may_restart=False)
        self.assertEqual((len(commands), stopped), (1, 0))


class Close(unittest.TestCase):
    def closed(self, opened_by, launch, running=True):
        browser, done = sl.Browser("unused", []), []

        class Process:
            def poll(self):
                return None if running else 0

        browser.process, browser.opened_by = Process(), opened_by
        browser.stop = lambda: done.append("stop")
        browser.disconnect = lambda: done.append("disconnect")
        browser.lock_out = lambda: done.append("lock out")
        browser.close(launch)
        return done

    def test_closes_its_own_browser(self):
        self.assertEqual(self.closed("1", "1"), ["lock out", "disconnect", "stop"])

    def test_leaves_the_browser_of_a_newer_window(self):
        self.assertEqual(self.closed("2", "1"), [])

    def test_browser_has_quit_already(self):
        self.assertEqual(self.closed("1", "1", running=False), ["lock out", "disconnect"])

    def test_browser_that_does_not_close_gets_a_signal(self):
        browser, done = sl.Browser("unused", []), []

        class Process:
            def terminate(self):
                done.append("terminate")

            def wait(self, timeout=None):
                if not done[1:]:
                    raise subprocess.TimeoutExpired("chromium", timeout)

        browser.process = Process()
        browser.x = lambda *command, **kwargs: done.append(command[0])
        browser.stop()
        self.assertEqual(done, ["close-windows", "terminate"])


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
