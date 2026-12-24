# BTTF: a current Chromium on your SGI

<img src="docs/fellow-modern-browser-users.jpg" width="480" alt="Steve Buscemi with a skateboard: How do you do, fellow modern browser users">

**Browse to the Future!** ...well, Present.

IRIX's own browsers can't open most of today's web. BTTF can: it runs a current Chromium on a Linux PC or
a Mac, and shows it on your SGI in a window that looks and works like an IRIX program.

![BTTF on an SGI, showing NASA's page about the Webb telescope, in the colours of the user's desktop](docs/browser-window.png)

*BTTF on an SGI with IRIX 6.5.*

- **A real, current browser.** Modern encryption, JavaScript and layout, with tabs, history and downloads.
- **Part of your desktop.** The toolbar, tabs, menus, scrollbars and pointer follow your own colour scheme and
  menu font, and the window has ordinary Motif menus.
- **Older machines and networks are the goal.** We aim to make it usable on them, but can't promise how far that
  will go. To help, scrolling sends only the new lines, and moving pictures are sent as JPEG. Text stays sharp.
- **Nothing to install on the SGI.** One program that runs from the folder where you unpack it, without root.

> [!NOTE]
> **This is a hobby project.** It will never be as good as a browser on a modern desktop. Expect bugs, errors and
> websites that work poorly or not at all.

> [!WARNING]
> **The picture and everything you type cross your network unencrypted.** Use BTTF only on a home network
> that you trust, never over the internet. Don't type passwords into it, and don't use it for banking, mail
> or anything else that is sensitive. [What the key does and doesn't protect](docs/client.md#how-it-is-protected).

## How it works

```mermaid
flowchart LR
    web((The web)) <-->|HTTPS| server
    subgraph pc [Linux PC or Mac]
        server["<b>Server</b><br>Chromium in Docker"]
    end
    subgraph sgi [Your SGI]
        client["<b>Client</b><br>bttf"]
    end
    server -->|picture| client
    client -->|mouse, keyboard, colours| server
```

The **server** does the heavy work: it loads the pages and draws them. The **client** shows the picture in its
window and sends back your mouse and keyboard. A key of three words, which the server makes, connects the two.

## What you need

| | |
|---|---|
| **SGI** | R4000 or newer with IRIX 6.5, and a display with 8 to 24 bits. See [what has been tested](#what-has-been-tested) |
| **Server** | A 64-bit Linux PC or a Mac with [Docker](https://docs.docker.com/get-started/get-docker/). At least 1 core and 2 GB of memory, better 2 cores and 4 GB |
| **Network** | 100 Mb/s or faster between them |

[Hardware requirements](docs/hardware-requirements.md) has the details and measurements.

## Get started

Download both files from the **[newest release](https://github.com/littlejackal/irix-bttf/releases/latest)**.

**1. On the PC or Mac,** start the server. On Linux you may need `sudo` in front:

    sh bttf-server.sh start

It downloads the server, starts it, and shows an address and a key.

**2. On the SGI,** unpack the client and start it, with the file's own version in place of `VERSION`:

    gunzip bttf-client-VERSION.tar.gz
    tar xof bttf-client-VERSION.tar
    cd bttf-client-VERSION/n32-mips3
    ./bttf

The first time, it opens the settings. Type the address and the key there, click Apply and close the window:

![The Browser Settings window](docs/browser-settings.png)

After that, it opens the browser right away. The README in the package also covers the desktop icon, what to try, and
what to do when something goes wrong.

<details>
<summary>Start the server with Docker Compose instead</summary>

Put [compose.yaml](server/compose.yaml) and [seccomp.json](server/seccomp.json) in one folder, and there:

    docker compose up -d
    docker exec bttf-server show-key

The second line shows the key. The address is the PC's own on your network.

</details>

`bttf-server.sh` can also `stop`, `update` and `remove` the server. Run it alone to see how.

## What has been tested

BTTF is an early test version. So far it has run on two SGIs, both with IRIX 6.5.30:

| SGI | Scrolling a page of text | 854x480 video |
|---|---|---|
| 700 MHz R16000 | about 60 updates a second | about 30 |
| O2, 200 MHz R5000 | about 17 updates a second | about 6 |

Other SGIs with an R4000 or newer should work, but nobody has tried. There is a build for IRIX 5.3 too, which has
only ever run on 6.5. [How this was measured](tests/speed/viewer/README.md).

## What doesn't work

- There is no sound, and no WebGL, so many games and 3D maps don't work.
- Downloads stay on the server, in `/tmp/bttf-downloads`. To choose another folder, start the server the first time
  with `DOWNLOADS=/full/path sh bttf-server.sh start`.
- A page with many huge pictures can fill the server's memory, and is then stopped. The status bar shows how full it is.
- There is one window. Pop-ups and new windows open as tabs.
- Signing in to Chromium and its password manager are turned off.

[Compromises](COMPROMISES.md) lists everything that BTTF leaves out, and why.

## Report a problem

Please [open an issue](https://github.com/littlejackal/irix-bttf/issues).
Reports from other SGI models help most, also when everything works. Include:

- the versions of the client and the server
- what you did, what you expected and what happened
- what `machine-info` in the unpacked client prints about your SGI
- the processor, memory and system of the machine that runs the server

Issues are public, so look through logs and screenshots first, and never post
your key.

Found a security problem? Please don't open an issue. Use "Report a
vulnerability" on the
[Security page](https://github.com/littlejackal/irix-bttf/security),
which only the maintainer can read.

## More to read

| | |
|---|---|
| [The client](docs/client.md) | The window, all settings, and how the connection is protected |
| [Colours](docs/theme.md) | Your own palette for the browser |
| [Hardware requirements](docs/hardware-requirements.md) | How much server you need, with measurements |
| [Is it slow?](docs/performance.md) | How to find out why, for you or for an AI agent |
| [The VNC viewer](client/viewer/README.md) | What is inside the client, and how to build it |
| [Compromises](COMPROMISES.md) | What is left out, and why |

## Build it yourself

You only need this to change something. The server's image takes 5 to 20 minutes:

    git clone https://github.com/littlejackal/irix-bttf
    cd irix-bttf/server
    docker build -t ghcr.io/littlejackal/bttf-server .
    ./bttf-server.sh start

The script and Docker Compose then use your image, because it has the same name, until you download a newer one.

The client is built on an SGI with MIPSpro 7.4: [how to build it](docs/client.md#2-set-up-the-sgi).

## Licence

Copyright (C) 2026 littlejackal. This project is free software under the
[GNU General Public License](COPYING), version 2 or (at your option) any later
version. It comes without any warranty.

[seccomp.json](server/seccomp.json) is Playwright's, under the
[Apache License 2.0](package/licences/Apache-2.0.txt).
[key-words](server/key-words) is the [EFF's large word list](https://www.eff.org/dice)
without four words that have a hyphen, under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). The patches in
[client/viewer/](client/viewer) and [server/tigervnc/](server/tigervnc) change TightVNC and
TigerVNC, which have the same licence as this project and copyright holders of
their own.
