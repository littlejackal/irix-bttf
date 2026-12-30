> [!IMPORTANT]
> **This repository has been renamed from `irix-bttf` to `songdog`, in preparation for a rebrand.** Browse to the Future (BTTF) will be
> called Songdog from the next release. The current release, v0.7.0, still uses the name BTTF, and its downloads and server image are unaffected.

# Browse to the Future: A current browser "on" your IRIX desktop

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
- **It reconnects by itself.** After a lost connection the window counts down and connects again.
- **Your files on the SGI, if you like.** Downloads, logins and bookmarks can be kept there. This is
  [experimental](#files-on-the-sgi).
- **Nothing to install on the SGI.** One program that runs from the folder where you unpack it, without root.

> [!NOTE]
> **This is a hobby project.** It will never be as good as a browser on a modern desktop. Expect bugs, errors and
> websites that work poorly or not at all.

> [!WARNING]
> **Display encryption is available, but nobody has audited it.** What you type is always encrypted. The picture
> is too, unless you turn that off. Claude, an AI, wrote most of it from
> scratch, following the published ChaCha20-Poly1305 specification, not with a library that experts have checked. AI makes mistakes. Use BTTF only on a home network
> that you trust, never over the internet, and not for banking or anything else that is sensitive.
> [What is protected, and how](docs/client.md#display-encryption).

## How it works

```mermaid
flowchart LR
    web((The web)) <-->|HTTPS| server
    subgraph pc [Linux PC or Mac]
        server["<b>Server</b><br>Chromium in Docker"]
    end
    subgraph sgi [Your SGI]
        client["<b>Client</b><br>bttf"]
        files[("<b>Files</b><br>on the SGI's disk")]
    end
    server -->|picture| client
    client -->|mouse, keyboard, colours| server
    server -.->|"experimental: downloads"| files
    server <-.->|"experimental: logins, bookmarks, history, tabs"| files
```

The **server** does the heavy work: it loads the pages and draws them. The **client** shows the picture in its
window and sends back your mouse and keyboard. A key of three words, which the server makes, connects the two.

**The dotted lines are experimental,** and off until you turn them on. They use a second encrypted connection, only for files:

- **Downloads:** the server passes each file on while it arrives, and the client writes it to a folder on the SGI.
- **Browser data:** the client lends the server your logins, bookmarks, history and tabs when the browser starts. Changes come back
  while you browse, and the server deletes its copy when the browser closes.

[More about files on the SGI](#files-on-the-sgi).

**If the connection breaks,** the window says so and connects again by itself. When the SGI is gone for a minute, the server
closes the browser. The next start brings your tabs back. Closing the window closes the browser too, and logins stay.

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

It downloads the server, starts it, and shows an address and a key. For 10 minutes, the first SGI that connects gets the
key by itself. [Somebody else on your network could be first](docs/client.md#pairing).

**2. On the SGI,** unpack the client and start it, with the file's own version in place of `VERSION`:

    gunzip bttf-client-VERSION.tar.gz
    tar xof bttf-client-VERSION.tar
    cd bttf-client-VERSION/n32-mips3
    ./bttf

The first time, it asks which server to connect to. Type the address there and click Connect. It gets the key by itself. After those
10 minutes it asks for the key too.

![The window of the first start, which asks for the server's address](docs/first-start.png)

After that, it opens the browser right away. Everything else is in Options > Browser Settings, here with files on the SGI turned on:

![The Browser Settings window](docs/browser-settings.png)

The README in the package also covers the desktop icon, what to try, and
what to do when something goes wrong.

<details>
<summary>Start the server with Docker Compose instead</summary>

Put [compose.yaml](server/compose.yaml) and [seccomp.json](server/seccomp.json) in one folder, and there:

    docker compose up -d
    docker exec bttf-server show-key

The second line shows the key, if you need it. The address is the PC's own on your network.

</details>

`bttf-server.sh` can also `pair` one more SGI, `stop`, `update` and `remove` the server. Run it alone to see how.

## Files on the SGI

**Experimental, and off at first.** Without them, downloads and logins stay on the server. Options > Browser Settings has two
settings, and you can use either alone:

- **Enable Downloads Folder on SGI.** Downloads arrive in `~/Downloads`, or in another folder that you choose, while the browser
  receives them. A file that you have already is never replaced. The Downloads window shows them, and a click on a folder icon
  opens IRIX's File Manager there.
- **Keep Browser Data on This SGI.** Logins, bookmarks, history and open tabs are kept in `~/.bttf` on the SGI. The server only
  borrows them while the browser is open, and then deletes its copy. If the connection is lost, the last half minute of changes
  can be lost too.

![The Downloads window, with one download arriving and three saved](docs/downloads-window.png)

[More about files on the SGI](docs/client.md#files-on-the-sgi).

## What has been tested

BTTF 0.7.0 has run on the R16000 below. The O2 has only run earlier builds of it. Both have IRIX 6.5.30. The speeds are from
builds before 0.7.0:

| SGI | Scrolling a page of text | 854x480 video |
|---|---|---|
| 700 MHz R16000 | about 60 updates a second | about 30 |
| O2, 200 MHz R5000 | about 17 updates a second | about 6 |

Other SGIs with an R4000 or newer should work, but nobody has tried. There is a build for IRIX 5.3 too, which has
only ever run on 6.5. A Mac as the server hasn't been tried either. [How this was measured](tests/speed/viewer/README.md).

## What doesn't work

- There is no sound, and no WebGL, so many games and 3D maps don't work.
- Downloads stay on the server, in `/tmp/bttf-downloads`, unless you turn on [files on the SGI](#files-on-the-sgi). To choose another folder, start the server the first time
  with `DOWNLOADS=/full/path sh bttf-server.sh start`.
- Websites can't upload files, and nothing can be printed. To save something, right-click it: see [Saving files](docs/client.md#saving-files).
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
| [Files on the SGI](docs/files.md) | What is kept where, and the protocol, for people who work on BTTF |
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
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).

[client/viewer/](client/viewer/ORIGINALS.md) holds TightVNC's viewer and
[server/tigervnc/](server/tigervnc/ORIGINALS.md) TigerVNC's server, both with our
changes. They have the same licence as this project and copyright holders of
their own. libjpeg, zlib and mips-pseudo-simd, also in client/viewer/, have licences of
their own.
