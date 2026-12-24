# Open the browser from an SGI

`chromium` is a small program for IRIX 6.5. It reads your desktop's colours and
menu font, sends them to the container with a window size, and opens the
[VNC viewer](../viewer/README.md) when the browser is ready. Closing the window
leaves the browser running, so the next start brings back the same pages.

The container keeps working [without anything on the SGI](theme.md) too: set
`DISPLAY` and leave out the key.

## 1. Start the container

On the Docker host, let only the SGI in. Docker's published ports bypass
ordinary firewall rules, so use its own chain. `eth0` is the host's network port:

    iptables -I DOCKER-USER -i eth0 -p tcp -m conntrack --ctorigdstport 5901:5902 --ctdir ORIGINAL ! -s SGI_ADDRESS -j DROP

Then start it, and show the key that it made for itself, with the script or with
Docker Compose:

    cd docker
    ./irix-bttf-server.sh start

    docker compose up -d
    docker exec irix-bttf show-key

Both download the ready-made image. To use one address of the host only, put it
after `start`, or in [compose.yaml](../docker/compose.yaml). The key is in a volume, so it stays the
same when the container is replaced. To bring your own key, mount a file that
only root can read at `/run/secrets/browser-key`.

`user: root` is only for making and reading the key. The container then gives up
root for good, before it starts the browser or opens a port. Without that, a page
address like `file:///var/lib/irix-bttf/key` would show the key.

**Trusted networks only.** The key never crosses the network, but the picture
and your typing do, unencrypted. Don't type passwords into web pages yet.

## 2. Set up the SGI

The viewer needs a 24-bit display for now.

Put [launcher/](../launcher) on the SGI and run `make` in it. Copy `chromium`
into the folder that has the viewer's `browser` script, then:

    ./chromium -setup HOST
    Key (it is not shown):

Type the key that `show-key` showed. It is saved in `~/.irix-bttf`, which only
you can read. From then on, run `chromium`.

The first time, it warns that the network connection isn't encrypted. It opens the
browser only if you choose Continue, and then doesn't ask again.

For an icon that you can double-click, run `./install-icon`. It changes only your
own desktop, needs no root, and `./install-icon -remove` undoes it.

### IRIX 5.3

Untested: IRIX 5.3 needs an o32 build, `make CFLAGS="-32 -mips2 -O1"`. It builds
and runs on IRIX 6.5. It may still need a stand-in for `__readenv_sigfpe`, which
the 6.5 compiler adds and 5.3 may lack.

## Settings

`chromium-settings` opens a window for them. It needs IRIX's Motif, and `make`
builds it together with the launcher. It can also do the first setup, in place
of `-setup`.

![The Browser Settings window](browser-settings.png)

Like the windows under Desktop > Customize, it saves each change at once. It
never shows the saved key. Show, next to the key, lets you see a new one while you
type it.

The launcher's settings are in `~/.irix-bttf`, a plain text file:

| Line | Needed | What it does |
|---|---|---|
| `Host: 10.0.0.5` | yes | name or address of the Docker host |
| `Key: ...` | yes | the key, up to 255 characters. The container decides what is long enough |
| `Port: 5902` | no | settings port. The viewer uses the one before it |
| `Size: 1024x768` | no | window size, 640x480 to 2560x2048. Without it: 1280x960, or less on a smaller screen |
| `Colours: no` | no | use the container's own palette instead of the desktop's colours |
| `Warned: yes` | no | the user has accepted the network warning. The launcher adds this line itself |
| `Viewer: -exact` | no | never use JPEG, for exact pictures but slower video |

For programs that write this file:

- One `Name: value` on each line, at most 510 characters. Names are
  case-sensitive, and spaces around the value are ignored. If a name is there
  twice, the last one counts.
- There are no comments. Unknown lines are ignored, and `-setup` keeps them, so
  keep them too.
- The file must belong to the user and have mode 600, or the launcher refuses to
  start. Create a new file with that mode and rename it over the old one, so that
  the key is never readable by others.
- The launcher reads it at each start, so changes apply the next time.

`chromium -colours` shows what would be sent. New colours apply each time you
open the browser. The font and the page scrollbars change only when the browser
itself starts, so quit it from its own menu first.

Use `-setup HOST:PORT` for a container on other ports.

## How it is protected

- The launcher proves that it has the key by signing a one-time number from the
  container together with its settings.
- Each start makes a new VNC password from the key and that number. It works for
  one minute.
- The container's own key is three random words, so that it is easy to type. Somebody
  who records a start on your network can find it by trying all combinations. For
  a stronger one, mount your own at `/run/secrets/browser-key`, with at least 11
  characters.
- The container accepts only `#rrggbb` colours, three font families and sizes
  within limits. It refuses messages over 4 KB and never puts the launcher's
  text into a command or style sheet.
- The browser runs as another user than the one that can read the key.
- The launcher can't check that it reached the right machine. Another machine that
  takes over the container's address could show a fake browser, or read along.
- Opening the browser a second time moves it to the new window.
