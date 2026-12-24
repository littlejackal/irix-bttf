# Set the browser's colours

A palette file sets the colours and font of Chromium's toolbar, tabs and menus,
and the colours of the scrollbars on web pages. The rest of each page is left
alone. Without a palette file you get an IRIX-style grey.

## Start with your own palette

1. Copy [default.palette](../server/palettes/default.palette) and edit the copy.
   Every line is optional. [night](../server/palettes/night.palette) and
   [sandstone](../server/palettes/sandstone.palette) are two more to start from.
2. Mount it over `/etc/irix-theme/palette`. The file must be readable by every
   user, because the browser doesn't run as root:

       docker build -t bttf-server server
       docker run -d --name browser --init --shm-size=1g \
         --security-opt seccomp=$PWD/server/seccomp.json \
         --security-opt no-new-privileges \
         -e DISPLAY=sgi:0 \
         -v $PWD/my.palette:/etc/irix-theme/palette:ro \
         bttf-server

The seccomp profile is what lets Chromium start with its sandbox on.

## Change it while the browser is running

    docker exec -u browser -i browser apply-palette - < my.palette

The toolbar, tabs and menus change at once. The fonts, antialiasing and the page
scrollbars need a new start of Chromium. With the program on the SGI that happens by itself
the next time its window opens, and the open tabs come back, but text typed into a page
may be lost. `Restart: no` in the client's settings turns that off. This lasts until the container restarts, which reads
`/etc/irix-theme/palette` again.

## What you can set

| Name | What it colours |
|---|---|
| `BasicBackground` | toolbar, active tab, menus |
| `TextForeground` | text and icons |
| `TextFieldBackground` | address box |
| `TextSelectedBackground`, `TextSelectedForeground` | selected text, and highlighted buttons such as "Restore", where Chromium picks its own shade of the background |
| `ScrollBarControlBackground`, `ScrollBarTroughColor` | the page scrollbars' slider, and the trough it moves in |
| `ButtonBackground` | buttons in dialogs, and the scrollbars' arrow buttons |
| `ObliqueLabelFont` | tab and menu font, e.g. `Nimbus Sans Bold Italic 10`; web pages that ask for the system font get its regular face |
| `FontAntialiasing` | `off` draws all text without grey edges, like IRIX's own programs; `on` is the default |

Colours are `#rrggbb`, `#rgb`, `#rrrrggggbbbb` or `rgb:rr/gg/bb`. The names are
the ones in SGI's IRIX Interactive Desktop Integration Guide, chapter 3, and
`#define Name value` lines work as well. Unknown names are skipped.

## When something is missing or unreadable

`docker logs browser` shows the warnings.

- No file, or an empty one: the default palette.
- A missing colour: worked out from the background, or taken from the default.
  A trough with no colour of its own gets the slider's, as in IRIX's programs.
- A bad value: skipped, with a warning.
- Text with too little contrast: moved towards black or white until it reaches
  4.5:1 (WCAG AA for normal text). Colours set in the file get a warning.
- A background of a middle tone: made a little darker or lighter if needed, up to
  8 of 255 steps with IRIX's own schemes. Chromium has a light and a dark mode for its
  boxes in menus and dialogs, and the text has to suit both. A middle-toned address
  box can get darker by more than that, so that web addresses stay readable.
- `TextSelectedForeground` isn't used for buttons such as OK. They get white or
  black text, whichever suits Chromium's shade.

## Text without antialiasing

With `FontAntialiasing: off`, pages use Liberation in place of most of their
usual fonts. It has instructions for drawing each letter on whole pixels, and
stays readable at small sizes. Without antialiasing Nimbus Sans breaks up at
about 11 pixels, which can affect pages that ask for the system font. Pages that
bring their own fonts keep them, and those can look rough. Chromium doesn't draw
bitmap fonts such as Terminus.

It also sends less data to the client's viewer. For a Wikipedia article, one
screen of text took 83 KB instead of 193, and scrolling took half as much. With
`DISPLAY` set the picture is sent uncompressed, so that should gain little.

## Why Chromium runs in Manx

Web pages that ask for the system font (`system-ui`) get the tab and menu font,
which CSS can't change, so a bold italic menu font made those pages bold italic.
Chromium draws its own text in the language of `LC_CTYPE`, and pages in theirs.
So the font that `irix-theme` makes holds both faces: the regular one, and the
menu font for Manx, a language that hardly any page uses. `start-chromium` sets
only `LC_CTYPE` to Manx. The interface, spelling, dates and the language that
pages see stay English. If tabs and menus ever turn regular, look here first.

## Limits

- Page text in that font has no kerning, so pairs such as "AV" sit a little wide.
  Tabs and menus keep theirs. A page marked as Manx still gets the menu font.
- Tabs, the address box and some buttons stay rounded. Chromium's theme support
  has no setting for their shape.
- A few details in the main menu, such as the "Your Chromium" row, keep
  Chromium's own colours. In Chromium's Task Manager the selected row is hard to
  read, because it shares its text colour with the OK buttons. Tested with Chromium 156; other versions may differ.
- The page scrollbars cost about 15% more processor time while scrolling than
  Chromium's own. Even plain one-colour ones cost nearly as much, so the drawing
  is not the cause. It matters most with one core.
- A Chromium profile from before this theme keeps its own choice. Pick "Use GTK"
  under Settings > Appearance once.

[tests/server/irix-schemes.txt](../tests/server/irix-schemes.txt) lists the colours of
IRIX 6.5's 30 stock schemes, and the tests check that each stays readable.

SGI's own palette files are not included, because no free licence was found for
them.
