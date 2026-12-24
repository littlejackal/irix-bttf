# Compromises

What BTTF leaves out or does differently from Chromium on a PC, and why. The browser runs on another
machine and the SGI only shows its picture, so some things can't work, or would be slow or unsafe.
Add a line here with each new one.

**When in doubt about windows,** do what Chromium does on a phone, which has one window too, as long as
it suits a mouse, a keyboard and a big screen.

## By choice

| What | Why | Where |
|---|---|---|
| One window. Ctrl+N, Shift+click and pop-up windows open a tab, and tabs can't be torn off | The SGI shows one window. A second one would cover the first, with no way back | [one-window](docker/one-window/one-window.js) |
| No incognito windows | They can't be tabs of the ordinary window | [policies.json](docker/policies.json) |
| No sign-in to Chromium, and no sync | It isn't needed, and typing isn't encrypted yet | policies.json |
| No password manager | Typing and the picture aren't encrypted yet, and the server saves files without a password of its own | policies.json |
| Moving pictures are sent as JPEG, less sharp until they stop | Exact video is too much for a 100 Mb network. Text stays exact. Options > Browser Settings turns it off | [moving-jpeg.patch](docker/tigervnc/moving-jpeg.patch) |
| No full screen | Too much network traffic | |
| The title says BTTF, not Chromium | It is one program to its user. The status bar names the browser | [window.c](launcher/window.c) |

## Not possible, or not yet

| What | Why |
|---|---|
| The network connection isn't encrypted | Not built yet. The key itself is never sent. Use it on a trusted network only |
| No sound | Only the picture is sent |
| No graphics acceleration, so WebGL and games are slow | The server has no graphics card to use |
| Downloads stay on the server | Nothing copies them to the SGI yet |
| The window's size is fixed when it opens | The server's screen gets that size at the start |
| One SGI at a time. A second one takes over | There is one browser on one screen |
| Tabs, the address box and some buttons stay rounded | Chromium draws them itself, and themes can't change that |
| Titles show only Western European letters | IRIX's window titles |
