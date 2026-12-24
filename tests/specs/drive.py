#!/usr/bin/env python3
"""Drive the browser under test through its debugging port. Used by bench.sh.

usage: drive wait | load URL | tabs URL... | scroll SECONDS | speedometer
"""
import json
import sys
import time
import urllib.request

import websocket

BASE = "http://localhost:9222/json"


def http(path, method="GET"):
    request = urllib.request.Request(BASE + path, method=method)
    with urllib.request.urlopen(request, timeout=60) as reply:
        return json.load(reply)


class Page:
    def __init__(self, info):
        self.ws = websocket.create_connection(
            info["webSocketDebuggerUrl"], suppress_origin=True, timeout=120)
        self.n = 0

    def call(self, method, **params):
        self.n += 1
        self.ws.send(json.dumps({"id": self.n, "method": method, "params": params}))
        while True:
            reply = json.loads(self.ws.recv())
            if reply.get("id") == self.n:
                if "error" in reply:
                    raise RuntimeError(reply["error"]["message"])
                return reply["result"]

    def go(self, url):
        error = self.call("Page.navigate", url=url).get("errorText")
        if error:
            raise RuntimeError(f"{url}: {error}")

    def js(self, expression):
        return self.call("Runtime.evaluate", expression=expression)["result"].get("value")

    def wait_loaded(self, limit=90):
        """Seconds the page took to load, by its own clock."""
        end = time.time() + limit
        while time.time() < end:
            t = self.js("location.href != 'about:blank' && document.readyState == 'complete'"
                        " && performance.timing.loadEventEnd"
                        " - performance.timing.navigationStart")
            if t and t > 0:
                return t / 1000
            time.sleep(0.2)
        raise RuntimeError("page did not finish loading")


def front():
    """The visible tab: the debugging port lists the most recent one first."""
    return Page(next(t for t in http("/list") if t["type"] == "page"))


def main():
    command, *args = sys.argv[1:] or [""]
    if command == "wait":
        end = time.time() + 120
        while True:
            try:
                front().wait_loaded()
                return
            except (OSError, StopIteration):
                if time.time() > end:
                    raise
                time.sleep(0.2)
    elif command == "load":
        page = front()
        page.call("Network.clearBrowserCache")
        page.go("about:blank")
        time.sleep(1)
        page.go(args[0])
        print(f"{page.wait_loaded():.1f}")
    elif command == "tabs":
        # Open them all first, so that they load side by side.
        pages = [Page(http("/new?about:blank", "PUT")) for _ in args]
        for page, url in zip(pages, args):
            page.go(url)
        for page in pages:
            page.wait_loaded()
    elif command == "scroll":
        speed = 1000
        page = front()
        # A striped column that scrolls with the page. Text has blank gaps, where a frame
        # would go uncounted, and a wide strip can catch a frame half drawn.
        page.js("""{const d = document.createElement('div'); d.style.cssText =
            'position:absolute;z-index:99999;left:320px;top:0;width:80px;height:'
            + document.documentElement.scrollHeight
            + 'px;background:repeating-linear-gradient(#000,#fff 397px)';
            document.body.append(d)}""")
        page.call("Input.synthesizeScrollGesture", x=640, y=500, speed=speed,
                  yDistance=-int(speed * float(args[0])))
    elif command == "speedometer":
        page = front()
        page.go("https://browserbench.org/Speedometer3.1/?startAutomatically&iterationCount=5")
        end = time.time() + 900
        while time.time() < end:
            time.sleep(3)
            score = page.js("document.querySelector('#result-number')?.textContent")
            if score and score.strip():
                print(score.strip())
                return
        raise RuntimeError("Speedometer did not finish")
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
