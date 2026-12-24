# Compromises

What BTTF leaves out or does differently from Chromium on a PC, and why. The browser runs on another
machine and the SGI only shows its picture, so some things can't work, or would be slow or unsafe.
Add a line here with each new one.

**When in doubt about windows,** do what Chromium does on a phone, which has one window too, as long as
it suits a mouse, a keyboard and a big screen.

## By choice

| What | Why | Where |
|---|---|---|
| One window. Ctrl+N, Shift+click and pop-up windows open a tab, and tabs can't be torn off | The SGI shows one window. A second one would cover the first, with no way back | [one-window](server/one-window/one-window.js) |
| No incognito windows | They can't be tabs of the ordinary window | [policies.json](server/policies.json) |
| No sign-in to Chromium, and no sync | It isn't needed, and typing isn't encrypted yet | policies.json |
| No password manager | Typing and the picture aren't encrypted yet, and the server saves files without a password of its own | policies.json |
| No saved credit cards and addresses | Same reason as the password manager | policies.json |
| No camera, microphone or screen sharing | The server has no camera or microphone, and would share its own screen | policies.json |
| No notifications from websites | They would pop up as small windows over the page | policies.json |
| Websites can't be installed as apps, and there are no extra profiles or guest mode | Each opens a window of its own | policies.json |
| No USB, Bluetooth or serial devices, and no casting | They would be the server's, not the SGI's | policies.json |
| No AI features and no Google Lens | More buttons, which need Google's services | policies.json |
| No promotions, usage reports, feedback or ad topics | Clutter and privacy | policies.json |
| Nothing runs on after the browser closes | Closing the window should really close it | policies.json |
| Moving pictures are sent as JPEG, less sharp until they stop | Exact video is too much for a 100 Mb network. Text stays exact. Options > Browser Settings turns it off | [moving-jpeg.patch](server/tigervnc/moving-jpeg.patch) |
| No full screen, in pages or with F11 | Too much network traffic | policies.json |
| The title says BTTF, not Chromium | It is one program to its user. The status bar names the browser | [window.c](client/window.c) |

## Not possible, or not yet

| What | Why |
|---|---|
| The network connection isn't encrypted | Not built yet. The key itself is never sent. Use it on a trusted network only |
| No sound | Only the picture is sent |
| No WebGL, so many games and 3D maps don't work | The server has no graphics card to use, and Chromium's replacement in software isn't on |
| A page that needs more memory than the server may use is stopped | Better one page than the whole machine. The limit [can be changed](docs/hardware-requirements.md#memory) |
| Downloads stay on the server, in `/tmp/bttf-downloads` or a folder you choose | Nothing copies them to the SGI yet |
| One SGI at a time. A second one takes over | There is one browser on one screen |
| Tabs, the address box and some buttons stay rounded | Chromium draws them itself, and themes can't change that |
| Titles show only Western European letters | IRIX's window titles |
