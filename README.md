# irix-bttf

> [!NOTE]
> Current release extremely disjointed. Quality of life and unified application experience coming shortly!

![Steve Buscemi with a skateboard: "How do you do, fellow modern browser users"](docs/fellow-modern-browser-users.jpg)

Helping an SGI running IRIX reach the modern web.

It has two halves:

- **The server** runs a current Chromium in a Docker container on a Linux PC. It
  does the encryption of web pages, JavaScript and rendering.
- **The client** is a small program on the SGI. It draws the window, sends back your
  mouse and keyboard, and gives the browser your own desktop's colours. It needs
  no root.

## Not encrypted: trusted networks only

The picture and everything you type cross your network unencrypted. Anyone on
that network can read along.

- Use it only on a home network that you trust, never over the internet.
- Don't type passwords into it, and don't use it for banking, mail or anything
  else that is sensitive.

[How it is protected](docs/client.md#how-it-is-protected) says what the key
does and doesn't do.

## Try it

**[Download BTTF](https://github.com/littlejackal/irix-bttf/releases/latest)**. That page has
the two files you need, one for each machine, and says how to start:

1. **Linux PC or Mac**, which must have Docker: `bttf-server.sh` runs the browser. Do
   this first.
2. **SGI:** the other file has the IRIX programs, which run where you unpack them.
   Its README takes you through it.

The PC needs at least 1 core, 2 GB of memory and a 100 Mb/s network to the SGI:
[hardware requirements](docs/hardware-requirements.md).

### Start the server

Use the script or Docker Compose, whichever you prefer. Both download the same
ready-made image. On Linux you may need `sudo` in front of the commands.

With the script, which shows the address and key that the SGI asks for:

    sh bttf-server.sh start

It can also `stop`, `update` and `remove` it. Run it alone to see how.

With Docker Compose, put [compose.yaml](docker/compose.yaml) and
[seccomp.json](docker/seccomp.json) in one folder, and there:

    docker compose up -d
    docker exec bttf-server show-key

`bttf-server` on the releases page has both ways, with a longer README.

### Build the image yourself

You only need this to change something. It takes 5 to 20 minutes:

    git clone https://github.com/littlejackal/irix-bttf
    cd irix-bttf/docker
    docker build -t ghcr.io/littlejackal/bttf-server .
    ./bttf-server.sh start

`docker compose up -d` works here too. Both use your image, because it has the
same name, until you download a newer one.

## Status

An early test version. It works on the one SGI it was tested on, a 700 MHz R16000
with IRIX 6.5.30. Other machines with an R4000 or newer and IRIX 6.5 should work,
but haven't been tried. IRIX 5.3 is uncertain.

There is no sound, and downloads stay on the server.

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

## Colours

A palette file sets the colours of the browser's toolbar, tabs and menus:
[Set the browser's colours](docs/theme.md).

## The client

A small IRIX program opens the browser in your own desktop's colours:
[Open the browser from an SGI](docs/client.md).

## Scrolling

The image builds Debian's TigerVNC server with [a patch](docker/tigervnc/) that
notices when part of the page moved up or down. The SGI then moves the pixels it
already has, and only the new strip crosses the network. To turn it off, add
`-ScrollDetection=0` to the `Xvnc` command in [docker/start](docker/start).
`tests/scroll-detection.sh` checks it with random scrolls.

## Licence

Copyright (C) 2026 littlejackal. This project is free software under the
[GNU General Public License](COPYING), version 2 or (at your option) any later
version. It comes without any warranty.

[seccomp.json](docker/seccomp.json) is Playwright's, under the
[Apache License 2.0](package/licences/Apache-2.0.txt).
[key-words](docker/key-words) is the [EFF's large word list](https://www.eff.org/dice)
without four words that have a hyphen, under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). The patches in
[viewer/](viewer) and [docker/tigervnc/](docker/tigervnc) change TightVNC and
TigerVNC, which have the same licence as this project and copyright holders of
their own.
