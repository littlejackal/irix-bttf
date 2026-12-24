#!/bin/sh
# Checks the launcher's own logic on any Unix with a C compiler and X11 headers.
# usage: tests/launcher.sh       (set CFLAGS and LDFLAGS to find X11)
set -eu
cd "$(dirname "$0")/.."; root=$PWD
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
mkdir -p "$t/bin" "$t/home" "$t/schemes/Test"
${CC:-cc} -std=c89 -pedantic -Wall -Wextra -Wno-deprecated-declarations -g -fsanitize=address,undefined \
	-D_DEFAULT_SOURCE -DSCHEMES="\"$t/schemes\"" ${CFLAGS:-} -o "$t/bin/chromium" launcher/chromium.c ${LDFLAGS:-} -lX11
export HOME="$t/home"
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok: $1"; else echo "FAIL: $1"; echo "  got:    $2"; echo "  wanted: $3"; fail=1; fi; }
run() { "$t/bin/chromium" "$@" 2>&1 || true; }

cat > "$t/schemes/Test/BaseColorPalette" <<'P'
! comment
#define TextForeground #010101
#ifdef GAMMA_2_4
#define BasicBackground #242424
#endif
#ifdef GAMMA_1_0
#define BasicBackground   #101010
# define TextFieldBackground #111111
#define Unwanted #ffffff
#else
#define BasicBackground #999999
#endif
#ifdef GAMMA_1_7
#define BasicBackground #171717
#endif
P
check "no scheme" "$(run -colours)" "No colour scheme found. The browser will use its default."
printf '*sgiMode:\ttrue\n*scheme:\tTest\n' > "$HOME/.Sgiresources"
check "takes the GAMMA_1_0 colours" "$(run -colours)" "BasicBackground: #101010
TextForeground: #010101
TextFieldBackground: #111111"
mkdir -p "$t/schemes/Base" "$HOME/.desktop-$(hostname)/schemes/Base"
cat > "$t/schemes/Base/FontPalette" <<'P'
#ifdef USE_SMALL_FONTS
#define ObliqueLabelFont -*-helvetica-bold-o-normal-*-12-*-*-*-*-*-iso8859-1
#else
#define ObliqueLabelFont -*-helvetica-bold-o-normal-*-14-*-*-*-*-*-iso8859-1
#endif
P
check "takes the font from Base" "$(run -colours | tail -1)" "ObliqueLabelFont: -*-helvetica-bold-o-normal-*-14-*-*-*-*-*-iso8859-1"
echo '#define ObliqueLabelFont -*-times-bold-o-normal-*-18-*' > "$HOME/.desktop-$(hostname)/schemes/Base/FontPalette"
printf '#define BasicBackground #222222\n#define ButtonBackground #333333\n' > "$t/schemes/Base/BaseColorPalette"
check "colours the scheme leaves out come from Base" "$(run -colours | grep -i background | head -3 | tr '\n' ' ')" "BasicBackground: #101010 TextFieldBackground: #111111 ButtonBackground: #333333 "
check "the user's own font wins" "$(run -colours | tail -1)" "ObliqueLabelFont: -*-times-bold-o-normal-*-18-*"
printf '*scheme: ../Test\n' > "$HOME/.Sgiresources"
check "a scheme name can't be a path" "$(run -colours)" "No colour scheme found. The browser will use its default."

check "not set up" "$(run)" "chromium: Not set up yet. In a shell, run: chromium -setup HOST"
printf '#!/bin/sh\n' > "$t/bin/chromium-settings"; chmod +x "$t/bin/chromium-settings"
check "points to the settings window if it is there" "$(run)" "chromium: Not set up yet. Run chromium-settings."
printf 'Host: example\n' > "$HOME/.irix-bttf"; chmod 600 "$HOME/.irix-bttf"
check "incomplete settings" "$(run)" "chromium: The settings are incomplete. Run chromium-settings."
rm "$t/bin/chromium-settings" "$HOME/.irix-bttf"
check "no key" "$(echo | run -setup example)" "chromium: There is no key. Nothing was saved."
mkdir "$t/short"; echo a-b-c | HOME="$t/short" "$t/bin/chromium" -setup x >/dev/null
check "leaves a short key to the container" "$(sed -n 's/^Key: //p' "$t/short/.irix-bttf")" a-b-c
echo 0123456789abcdef0123 | run -setup example:6000 >/dev/null
check "settings file" "$(cat "$HOME/.irix-bttf")" "Host: example
Port: 6000
Key: 0123456789abcdef0123"
check "only the owner can read it" "$(ls -l "$HOME/.irix-bttf" | cut -c1-10)" "-rw-------"
echo "Size: 800x600" >> "$HOME/.irix-bttf"
echo fedcba9876543210fedc | run -setup other >/dev/null
check "a second setup keeps other lines" "$(cat "$HOME/.irix-bttf")" "Host: other
Port: 5902
Key: fedcba9876543210fedc
Size: 800x600"
for bad in "$(printf 'fedcba9876543210\351')" "$(printf 'fedcba98\t76543210')" " fedcba9876543210" "" "$(printf '%0256d' 1)"; do
	echo "$bad" | run -setup third 2>&1 | grep -c 'Nothing was saved' >> "$t/refused" || true
done
check "refuses empty and long keys, and keys that aren't plain ASCII" "$(tr -d '\n' < "$t/refused"; head -1 "$HOME/.irix-bttf")" "11111Host: other"
mkdir "$t/long"; printf '%0255d\n' 1 | HOME="$t/long" "$t/bin/chromium" -setup x >/dev/null
check "saves the longest key whole" "$(tail -1 "$t/long/.irix-bttf")" "Key: $(printf '%0255d' 1)"
sh -c 'exit' & gone=$!; wait "$gone"
echo secret > "$HOME/.irix-bttf.$gone"; echo mine > "$HOME/.irix-bttf.$$"; echo mine > "$HOME/.irix-bttf.old"
echo fedcba9876543210fedc | run -setup other >/dev/null
check "a save removes what a broken one left" "$(cd "$HOME"; ls -d .irix-bttf.*)" "$(printf '.irix-bttf.%s\n' "$$" old)"
rm "$HOME/.irix-bttf.$$" "$HOME/.irix-bttf.old"
check "leaves no temporary files" "$(ls -A "$HOME" | grep -c 'irix-bttf\.' || true)" 0
chmod 644 "$HOME/.irix-bttf"
check "refuses a readable key" "$(run)" "chromium: Other users can read the key. In a shell, run: chmod 600 $HOME/.irix-bttf"

# The warning before the first start, with stand-ins for IRIX's dialog and for the display.
cat > "$t/xconfirm" <<X
#!/bin/sh
case "\$*" in *"-icon error"*) exit 0;; esac
echo shown >> "$t/shown"; printf '%s\n' "\$@" > "$t/asked"
answer=\$(cat "$t/answer")
case "\$answer" in broken) exit 255;; gone) rm "$HOME/.irix-bttf"; echo Continue;; *) echo "\$answer";; esac
X
cat > "$t/display.c" <<'C'
#include <stdlib.h>
#include <string.h>
#include <X11/Xlib.h>
Display *XOpenDisplay(const char *name)
{
    static Screen screen;
    _XPrivDisplay d = calloc(1, 4096);
    (void)name;
    if (!strcmp(getenv("DISPLAY"), "none:9")) return NULL;
    screen.width = 1280; screen.height = 1024; d->screens = &screen;
    return (Display *)d;
}
int XCloseDisplay(Display *d) { free(d); return 0; }
Bool XQueryPointer(Display *d, Window w, Window *r, Window *c, int *a, int *b, int *x, int *y, unsigned int *m)
{ (void)d; (void)w; (void)r; (void)c; (void)a; (void)b; (void)x; (void)y; (void)m; return 0; }
C
chmod +x "$t/xconfirm"; mkdir "$t/warn"; printf '#!/bin/sh\n' > "$t/warn/browser"; chmod +x "$t/warn/browser"; touch "$t/shown"
build() { ${CC:-cc} -D_DEFAULT_SOURCE -Wno-deprecated-declarations -DXCONFIRM="\"$2\"" ${CFLAGS:-} -o "$1" launcher/chromium.c "$t/display.c" ${LDFLAGS:-} -lX11; }
build "$t/warn/chromium" "$t/xconfirm"; build "$t/warn/plain" "$t/no-dialog"
fresh() { printf 'Host: 127.0.0.1\nPort: 9\nKey: 0123456789abcdef0123' > "$HOME/.irix-bttf"; chmod 600 "$HOME/.irix-bttf"; }
start() { echo "$1" > "$t/answer"; code=0; DISPLAY=${2:-fake:0} "$t/warn/chromium" >/dev/null 2>"$t/said" || code=$?; echo "$code, shown $(wc -l < "$t/shown" | tr -d ' ') times, saved $(grep -c '^Warned: yes$' "$HOME/.irix-bttf" 2>/dev/null || true)"; }
fresh
check "Cancel stops, and saves nothing" "$(start Cancel)" "0, shown 1 times, saved 0"
check "closing the warning counts as Cancel" "$(start '')" "0, shown 2 times, saved 0"
check "it says what the risk is" "$(grep -c -e unencrypted -e passwords "$t/asked")" 2
check "a warning that can't be shown is an error" "$(start broken)" "1, shown 3 times, saved 0"
check "it says so" "$(cat "$t/said")" "chromium: Cannot show the network warning."
check "no display is an error, without a warning" "$(start Continue none:9)" "1, shown 3 times, saved 0"
check "it says so too" "$(cat "$t/said")" "chromium: Cannot open this SGI's display. Start it from the desktop."
check "Continue is saved, and goes on" "$(start Continue)" "1, shown 4 times, saved 1"
check "it went on to the browser's machine" "$(grep -c "browser's machine" "$t/said")" 1
check "the other lines are kept" "$(cat "$HOME/.irix-bttf")" "Warned: yes
Host: 127.0.0.1
Port: 9
Key: 0123456789abcdef0123"
check "it isn't shown again" "$(start Cancel)" "1, shown 4 times, saved 1"
check "the file is still private" "$(ls -l "$HOME/.irix-bttf" | cut -c1-10)" "-rw-------"
fresh
check "deleted settings aren't made again" "$(start gone; ls "$HOME/.irix-bttf" 2>/dev/null || true)" "1, shown 5 times, saved "
# In a shell, without the dialog. Python makes the terminal.
shell() { fresh; python3 - "$t/warn/plain" "$1" <<'P'; grep -c '^Warned: yes$' "$HOME/.irix-bttf" || true; }
import os, pty, sys
pid, tty = pty.fork()
if not pid:
    os.environ["DISPLAY"] = "fake:0"
    os.execv(sys.argv[1], sys.argv[1:2])
said = b""
while b"(yes or no)" not in said:
    said += os.read(tty, 999)
os.write(tty, sys.argv[2].encode() + b"\n")
try:
    while os.read(tty, 999): pass
except OSError: pass
os.waitpid(pid, 0)
P
check "in a shell, yes is saved" "$(shell yes)" 1
check "in a shell, anything else isn't" "$(shell 'yes?')" 0

# The viewer's script is found next to the program itself, also through links.
echo "Host: 127.0.0.1" > "$HOME/.irix-bttf"; printf 'Key: 0123456789abcdef0123\nWarned: yes\n' >> "$HOME/.irix-bttf"; chmod 600 "$HOME/.irix-bttf"
mkdir "$t/links"; ln -s ../bin/chromium "$t/links/relative"; ln -s "$t/bin/chromium" "$t/links/absolute"
missing() { DISPLAY=none:9 "$@" 2>&1 | grep -c 'viewer is missing' || true; }
check "says when the viewer is missing" "$(missing "$t/links/relative")" 1
printf '#!/bin/sh\n' > "$t/bin/browser"; chmod +x "$t/bin/browser"
check "finds the viewer through a relative link" "$(missing "$t/links/relative")" 0
check "finds the viewer through an absolute link" "$(missing "$t/links/absolute")" 0
check "finds the viewer through PATH" "$(PATH="$t/links:$PATH" missing relative)" 0

# The signature, against Python's, for every length around the block size.
cat > "$t/mac.c" <<'C'
#define main launcher_main
#include "chromium.c"
#undef main
int main(void)
{
    char body[301];
    unsigned char sum[32];
    int n, i, k;
    for (k = 16; k <= 80; k += 32)
        for (n = 0; n <= 300; n++) {
            memset(key, 'k', k); key[k] = 0;
            memset(body, 'b', n); body[n] = 0;
            mac("settings", "0123456789abcdef0123456789abcdef", body, sum);
            for (i = 0; i < 32; i++) printf("%02x", sum[i]);
            printf("\n");
        }
    return 0;
}
C
${CC:-cc} -D_DEFAULT_SOURCE -Wno-deprecated-declarations -Ilauncher ${CFLAGS:-} -o "$t/mac" "$t/mac.c" ${LDFLAGS:-} -lX11
check "signs messages of every length correctly" "$("$t/mac" | cksum)" "$(python3 - <<'P' | cksum
import hashlib, hmac
for k in (16, 48, 80):
    for n in range(301):
        print(hmac.new(b"k" * k, b"settings 0123456789abcdef0123456789abcdef\n" + b"b" * n, hashlib.sha256).hexdigest())
P
)"
exit $fail
