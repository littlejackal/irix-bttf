#!/bin/sh
# Asks Chromium whether it accepts every setting in server/policies.json, and tries some in a page.
# usage: [POLICIES=FILE] tests/server/policies.sh IMAGE    with FILE, tries that in place of the image's
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
set -eu
image=$1 name=policies-test; cd "$(dirname "$0")/../.."
trap 'docker rm -f $name >/dev/null 2>&1 || true' EXIT
docker rm -f $name >/dev/null 2>&1 || true
docker run -d --name $name --user browser --init --shm-size=1g --security-opt seccomp=server/seccomp.json \
	--security-opt no-new-privileges --entrypoint sleep "$image" 300 >/dev/null
[ -z "${POLICIES:-}" ] || docker cp -q "$POLICIES" $name:/etc/chromium/policies/managed/bttf.json
docker exec -i $name timeout 100 python3 -u - <<'P'
import http.server, json, os, subprocess, sys, threading, time

class Page(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200)
        self.send_header("Content-Type", "text/html")
        self.end_headers()
        self.wfile.write(b"<title>x</title><p>hello")
    def log_message(self, *a):
        pass
server = http.server.HTTPServer(("127.0.0.1", 8000), Page)
threading.Thread(target=server.serve_forever, daemon=True).start()

# Chromium takes commands on its file 3 and answers on 4.
in_r, in_w = os.pipe(); out_r, out_w = os.pipe()
def files():
    a, b = os.dup2(in_r, 20), os.dup2(out_w, 21)
    os.dup2(a, 3); os.dup2(b, 4)
subprocess.Popen(["chromium", "--headless=new", "--disable-gpu", "--remote-debugging-pipe", "--user-data-dir=/tmp/profile"],
                 preexec_fn=files, close_fds=False, stderr=subprocess.DEVNULL)
os.close(in_r); os.close(out_w)
answers, count = os.fdopen(out_r, "rb"), 0
def ask(method, session=None, **params):
    global count
    count += 1
    os.write(in_w, json.dumps({"id": count, "method": method, "params": params, **({"sessionId": session} if session else {})}).encode() + b"\0")
    while True:
        text = b""
        while not text.endswith(b"\0"):
            c = answers.read(1)
            if not c:
                sys.exit("FAIL: Chromium stopped")
            text += c
        reply = json.loads(text[:-1])
        if reply.get("id") == count:
            return reply.get("result") or sys.exit(f"FAIL: {reply}")
def visit(url):
    target = ask("Target.createTarget", url=url)["targetId"]
    session = ask("Target.attachToTarget", targetId=target, flatten=True)["sessionId"]
    time.sleep(3)
    return lambda js: ask("Runtime.evaluate", session, expression=js, awaitPromise=True, returnByValue=True, userGesture=True)["result"].get("value")

failed = False
def check(what, got, wanted):
    global failed
    good = got == wanted
    failed |= not good
    print(f"ok: {what}" if good else f"FAIL: {what}\n  got:    {got}\n  wanted: {wanted}")

rows = visit("chrome://policy")("""(() => { const rows = [];
  const walk = n => { if (n.localName === 'policy-row') rows.push([...n.shadowRoot.querySelectorAll('.policy.row > div')].map(d => d.innerText.trim()));
    for (const c of [...(n.shadowRoot ? n.shadowRoot.children : []), ...n.children]) walk(c); };
  walk(document.documentElement); return rows; })()""")
shown = {r[0].split("\n")[0]: r for r in rows if r}
wanted = json.load(open("/etc/chromium/policies/managed/bttf.json"))
bad = {n: shown.get(n, "not shown") for n in wanted if n not in shown or not {"OK", "Deprecated"} & set(shown[n])}
check(f"Chromium accepts all {len(wanted)} settings", bad, {})

page = visit("http://127.0.0.1:8000/")
check("notifications are refused", page("Notification.permission"), "denied")
refused = "Promise.race([(%s).then(() => 'allowed', e => e.name), new Promise(done => setTimeout(done, 3000, 'no answer'))])"
check("camera and microphone too", [page(f"navigator.permissions.query({{name: '{k}'}}).then(p => p.state)")
                                    for k in ("camera", "microphone")], ["denied"] * 2)
check("screen sharing too", page(refused % "navigator.mediaDevices.getDisplayMedia()"), "NotAllowedError")
check("printing stays", len(ask("Page.printToPDF", ask("Target.attachToTarget", targetId=ask("Target.createTarget", url="http://127.0.0.1:8000/")["targetId"], flatten=True)["sessionId"])["data"]) > 1000, True)
sys.stdout.flush()
os._exit(failed)
P
