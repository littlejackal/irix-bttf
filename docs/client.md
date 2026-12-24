# The client: open the browser from an SGI

`bttf` is one program for IRIX 6.5, with the window, its settings and a VNC
viewer. It reads your desktop's colours and
menu font, sends them to the server with a window size, and opens the
browser's window when the browser is ready. Closing the window
closes the browser too. Cookies and logins stay.

The server keeps working [without anything on the SGI](theme.md) too: set
`DISPLAY` and leave out the key.

## 1. Start the server

Start it on the Docker host, and show the key that it made for itself, with the
script or with Docker Compose:

    cd server
    ./bttf-server.sh start

    docker compose up -d
    docker exec bttf-server show-key

Both download the ready-made image. To use one address of the host only, put it
after `start`, or in [compose.yaml](../server/compose.yaml). The key is in a volume, so it stays the
same when its container is replaced. To bring your own key, mount a file that
only root can read at `/run/secrets/browser-key`.

The browser opens DuckDuckGo. For another page, put its address after the image's name in `docker run`,
or in `command:` in compose.yaml.

`user: root` is only for making and reading the key. The container then gives up
root for good, before it starts the browser or opens a port. Without that, a page
address like `file:///var/lib/bttf-server/key` would show the key.

**Trusted networks only.** The key never crosses the network, but the picture
and your typing do, unencrypted. Don't type passwords into web pages yet.

## 2. Set up the SGI

`package/prepare.sh BUILD` lays out everything that the SGI needs. Copy BUILD there, run
`./build-sgi.sh` in it, and start `bttf` from `bin/`. The first time, it opens the
[settings](#settings). In a shell, this does the same:

    ./bttf -setup HOST
    Key (it is not shown):

Type the key that `show-key` showed. It is saved in `~/.bttf-client`, which only
you can read. From then on, run `bttf`.

The first time, it warns that the network connection isn't encrypted. It opens the
browser only if you choose Continue, and then doesn't ask again.

For an icon that you can double-click, run `install-icon`. It changes only your
own desktop, needs no root, and `install-icon -remove` undoes it.

### The window

![The browser's window on an SGI](browser-window.png)

- The title is the page's, followed by BTTF.
- The status bar shows the browser and the server that runs it (`Chromium @ HOST`),
  how much of its memory the server uses, updates per second, data rate, how pictures arrive (`Exact` or `JPEG`), and the
  picture's size and the display's depth. Its left side is for messages, such as
  "Not connected". View > Status Bar hides it, and the choice is kept.
- At 80% of the server's memory the bar turns red, and a message suggests closing some tabs. It comes
  once, and again only after the use has been below 70%. Options > Memory Warning turns the message off.
  One huge page can fill the memory in seconds, before a warning helps. Linux then stops a page, and
  a message says so. The figure needs a [memory limit](hardware-requirements.md#memory) on the container.
- The page follows the window's size, a moment after you stop resizing it. Below 640x480 it
  scrolls instead, and it grows no larger than Max Window Size in the
  settings, which is 1280x960 at first.
- Most menu entries press the browser's own shortcut. Alt and a menu's letter,
  F10 and Ctrl+Q belong to the window. All other keys go to the browser.
- File > Exit closes the browser with its window. The next start opens a fresh one: the pages and
  their history are gone, cookies and logins stay. After a lost connection the browser keeps running,
  and the next start shows the same pages.
- `bttf -geometry +X+Y` opens the window at that place, in pixels from the top left.
  Without it, the window opens in the middle of the monitor that the pointer is on.
- There is no full screen, because it would need far more network traffic.

The names and order follow SGI's *IRIX Interactive Desktop User Interface
Guidelines* (007-2167). `tests/client/window.sh` tries the window on Linux.

### IRIX 5.3

Untested: IRIX 5.3 needs the o32 build, which `build-sgi.sh` makes too. It builds
and runs on IRIX 6.5. It may still need a stand-in for `__readenv_sigfpe`, which
the 6.5 compiler adds and 5.3 may lack.

## Settings

Options > Browser Settings opens a window for them, and so does `bttf -settings`.

![The Browser Settings window](browser-settings.png)

Apply saves the changes, and Cancel closes the window and forgets what was not applied. A
saved key shows as `***-***-***`, whatever its length, and typing there replaces it. A
key with a `*` in it is not saved.
Show, next to the key, lets you see the saved key, or a new one while you type it.

The client's settings are in `~/.bttf-client`, a plain text file:

| Line | Needed | What it does |
|---|---|---|
| `Host: 10.0.0.5` | yes | name or address of the Docker host |
| `Key: ...` | yes | the key, up to 255 characters. The server decides what is long enough |
| `Port: 5902` | no | settings port. The viewer uses the one before it |
| `Size: 1024x768` | no | the size the window opens with, 640x480 to 2560x2048, or `last` for the size it had before. Without it: 1280x960. It is always less on a smaller screen, and never more than `MaxSize` |
| `MaxSize: 1024x768` | no | the largest size of the window, or `none` for no limit. Without it: 1280x960, or less on a smaller screen |
| `LastSize: 1200x900` | no | the size the window had when it closed. The client writes this line itself |
| `Colours: no` | no | use the server's own palette instead of the desktop's colours, and the browser's own pointer |
| `Restart: no` | no | don't restart the browser for a new font, scrollbar colours or `NameBTTF`; they wait for its next start |
| `NameBTTF: no` | no | leave BTTF out of the name that the browser tells websites, its user agent. Without this line it ends in `BTTF/VERSION` |
| `Warned: yes` | no | the user has accepted the network warning. The client adds this line itself |
| `StatusBar: no` | no | hide the status bar. View > Status Bar changes it |
| `MemoryWarning: no` | no | don't warn when the server's memory is almost full. Options > Memory Warning changes it |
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
- The client reads it at each start, so changes apply the next time. An open window only takes over `MaxSize`, within a second.

Copy and paste works as in other IRIX programs. Text that you select in the browser
is there for the middle mouse button, and Edit > Copy or Ctrl+C also puts it in the
clipboard. The other way, Edit > Paste or Ctrl+V takes the newest text that you
selected or copied elsewhere, at most 1 MB of it. Only Western European letters get through, and only text, no pictures.

The pointer over the browser has the browser's shape, in the colours of IRIX's
own: `normalCursorForeground` and `normalCursorBackground` from the scheme, which
are red and white unless you change them.

`bttf -colours` shows what would be sent. New colours apply each time you
open the browser. A new font or new scrollbar colours need a restart of the
browser. The server does that by itself when you open the window: your tabs come
back, but text typed into a page may be lost. With `Restart: no` those changes
wait until the browser next starts.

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

## Scrolling

The image builds Debian's TigerVNC server with [a patch](../server/tigervnc/) that
notices when part of the page moved up or down. The SGI then moves the pixels it
already has, and only the new strip crosses the network. To turn it off, add
`-ScrollDetection=0` to the `Xvnc` command in [server/start](../server/start).
`tests/server/scroll-detection.sh` checks it with random scrolls.
