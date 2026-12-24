# The client: open the browser from an SGI

`bttf-client` is one program for IRIX 6.5, with the window, its settings and a VNC
viewer. It reads your desktop's colours and
menu font, sends them to the server with a window size, and opens the
browser's window when the browser is ready. Closing the window
leaves the browser running, so the next start brings back the same pages.

The server keeps working [without anything on the SGI](theme.md) too: set
`DISPLAY` and leave out the key.

## 1. Start the server

On the Docker host, let only the SGI in. Docker's published ports bypass
ordinary firewall rules, so use its own chain. `eth0` is the host's network port:

    iptables -I DOCKER-USER -i eth0 -p tcp -m conntrack --ctorigdstport 5901:5902 --ctdir ORIGINAL ! -s SGI_ADDRESS -j DROP

Then start it, and show the key that it made for itself, with the script or with
Docker Compose:

    cd docker
    ./bttf-server.sh start

    docker compose up -d
    docker exec bttf-server show-key

Both download the ready-made image. To use one address of the host only, put it
after `start`, or in [compose.yaml](../docker/compose.yaml). The key is in a volume, so it stays the
same when its container is replaced. To bring your own key, mount a file that
only root can read at `/run/secrets/browser-key`.

`user: root` is only for making and reading the key. The container then gives up
root for good, before it starts the browser or opens a port. Without that, a page
address like `file:///var/lib/bttf-server/key` would show the key.

**Trusted networks only.** The key never crosses the network, but the picture
and your typing do, unencrypted. Don't type passwords into web pages yet.

## 2. Set up the SGI

The viewer needs a 24-bit display for now.

`package/prepare.sh BUILD` lays out everything that the SGI needs. Copy BUILD there, run
`./build-sgi.sh` in it, and start `bttf-client` from `bin/`. The first time, it opens the
[settings](#settings). In a shell, this does the same:

    ./bttf-client -setup HOST
    Key (it is not shown):

Type the key that `show-key` showed. It is saved in `~/.bttf-client`, which only
you can read. From then on, run `bttf-client`.

The first time, it warns that the network connection isn't encrypted. It opens the
browser only if you choose Continue, and then doesn't ask again.

For an icon that you can double-click, run `install-icon`. It changes only your
own desktop, needs no root, and `install-icon -remove` undoes it.

### The window

![The browser's window on a Linux test display](browser-window.png)

- The title is the page's, followed by BTTF.
- The status bar shows the browser and the server that runs it (`Chromium @ HOST`),
  updates per second, data rate, how pictures arrive (`Exact` or `JPEG`), and the
  picture's size and the display's depth. Its left side is for messages, such as
  "Not connected". View > Status Bar hides it, and the choice is kept.
- Most menu entries press the browser's own shortcut. Alt and a menu's letter,
  F10 and Ctrl+Q belong to the window. All other keys go to the browser.
- File > Exit closes only the window. The browser keeps running on the server.
- `bttf-client -geometry +X+Y` opens the window at that place, in pixels from the top left.
  Without it, the window opens in the middle of the monitor that the pointer is on.
- There is no full screen, because it would need far more network traffic.

The names and order follow SGI's *IRIX Interactive Desktop User Interface
Guidelines* (007-2167). `tests/window.sh` tries the window on Linux.

### IRIX 5.3

Untested: IRIX 5.3 needs the o32 build, which `build-sgi.sh` makes too. It builds
and runs on IRIX 6.5. It may still need a stand-in for `__readenv_sigfpe`, which
the 6.5 compiler adds and 5.3 may lack.

## Settings

Options > Browser Settings opens a window for them, and so does `bttf-client -settings`.

![The Browser Settings window](browser-settings.png)

Like the windows under Desktop > Customize, it saves each change at once. A
saved key shows as `***-***-***`, whatever its length, and typing there replaces it. A
key with a `*` in it is not saved.
Show, next to the key, lets you see the saved key, or a new one while you type it.

The client's settings are in `~/.bttf-client`, a plain text file:

| Line | Needed | What it does |
|---|---|---|
| `Host: 10.0.0.5` | yes | name or address of the Docker host |
| `Key: ...` | yes | the key, up to 255 characters. The server decides what is long enough |
| `Port: 5902` | no | settings port. The viewer uses the one before it |
| `Size: 1024x768` | no | window size, 640x480 to 2560x2048. Without it: 1280x960, or less on a smaller screen |
| `Colours: no` | no | use the server's own palette instead of the desktop's colours |
| `Warned: yes` | no | the user has accepted the network warning. The client adds this line itself |
| `StatusBar: no` | no | hide the status bar. View > Status Bar changes it |
| `Viewer: -exact` | no | never use JPEG, for exact pictures but slower video |

For programs that write this file:

- One `Name: value` on each line, at most 510 characters. Names are
  case-sensitive, and spaces around the value are ignored. If a name is there
  twice, the last one counts.
- There are no comments. Unknown lines are ignored, and `-setup` keeps them, so
  keep them too.
- The file must belong to the user and have mode 600, or the client refuses to
  start. Create a new file with that mode and rename it over the old one, so that
  the key is never readable by others.
- The client reads it at each start, so changes apply the next time.

`bttf-client -colours` shows what would be sent. New colours apply each time you
open the browser. The font and the page scrollbars change only when the browser
itself starts, so quit it from its own menu first.

Use `-setup HOST:PORT` for a server on other ports.

## How it is protected

- The client proves that it has the key by signing a one-time number from the
  server together with its settings.
- Each start makes a new VNC password from the key and that number. It works for
  one minute.
- The server's own key is three random words, so that it is easy to type. Somebody
  who records a start on your network can find it by trying all combinations. For
  a stronger one, mount your own at `/run/secrets/browser-key`, with at least 11
  characters.
- The server accepts only `#rrggbb` colours, three font families and sizes
  within limits. It refuses messages over 4 KB and never puts the client's
  text into a command or style sheet.
- The browser runs as another user than the one that can read the key.
- The client can't check that it reached the right machine. Another machine that
  takes over the server's address could show a fake browser, or read along.
- Opening the browser a second time moves it to the new window.
