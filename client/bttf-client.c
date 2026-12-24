/* SPDX-License-Identifier: GPL-2.0-or-later
   Copyright (C) 2026 littlejackal */
/*
 * bttf: open the browser that runs on the server, on this SGI.
 *
 * usage: bttf                       open the browser
 *        bttf -setup HOST[:PORT]    save where the server is, and its key
 *        bttf -colours              show the colours and font it would send
 *
 * It reads the desktop's colours, sends them with a window size to the
 * server's settings port, and starts the VNC viewer when the browser is
 * ready. server/serve-client describes the messages. The settings are in
 * ~/.bttf-client, which only its owner may read.
 *
 * One program holds all the parts, and starts itself again for each of them.
 * So the picture can't hold up the menus, and a viewer that stops with an error
 * leaves the window open:
 *
 *   bttf                            the window with the menus (window.c)
 *     -into WINDOW SIZE             connects, for that window
 *     -close LAUNCH                 closes the browser of that window
 *       -viewer ...                 draws in it (viewer/embedded.c)
 *     -settings                     the settings window (settings.c)
 *
 * Plain C89 and X11, so that any compiler and a stock IRIX 6.5 will do. It also
 * avoids what IRIX 5.3 lacks, such as snprintf(), <ctype.h>'s newer tables and
 * the newer terminal calls.
 */
#define _OLD_TERMIOS
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#ifndef SCHEMES
#define SCHEMES "/usr/lib/X11/schemes"
#endif
#ifndef XCONFIRM
#define XCONFIRM "/usr/bin/X11/xconfirm"        /* IRIX's own dialog box */
#endif
#define CONFIG ".bttf-client"
#define DEFAULT_PORT 5902       /* the VNC port is the one before it */
#define PROTOCOL 2              /* the same as in server/serve-client, which says when to raise it */
#define CONNECT_SECONDS 10
#define READY_SECONDS 60        /* the first start of the browser takes a while */
#define LINE 512
#define BARS 64                 /* about the height of the window's two bars */
#define PATHLEN 1024
#define BODY 4096

/* The other parts, each with a main() of its own. */
extern int window_main(int argc, char **argv);
extern int settings_main(int argc, char **argv);
extern int viewer_main(int argc, char **argv);
#ifdef ALONE                    /* tests/client/logic.sh builds this file by itself */
int window_main(int argc, char **argv) { fprintf(stderr, "window %s\n", argv[1]); return 0; }
int settings_main(int argc, char **argv) { fprintf(stderr, "settings\n"); return 0; }
int viewer_main(int argc, char **argv) { return 0; }
#endif

static char home[PATHLEN];
static char host[256], key[256], size[32], last_size[32], max_size[32], viewer_option[32];
static int port = DEFAULT_PORT, send_colours = 1, may_restart = 1, name_bttf = 1, warned = 0;
static char *into = NULL;       /* the window that the picture goes in */

/* ---- messages ---- */

/* Started from an icon there is no terminal, so ask IRIX to show a dialog. */
static void fail(const char *text, const char *detail)
{
    pid_t pid;

    alarm(0);                   /* or it would end the dialog */
    fprintf(stderr, "bttf: %s%s%s\n", text, detail ? " " : "", detail ? detail : "");
    /* The window shows the line itself. */
    if (!isatty(2) && !into && (pid = fork()) >= 0) {
        if (!pid) {
            execl(XCONFIRM, "xconfirm", "-c", "-header", "BTTF", "-icon", "error",
                  "-B", "OK", "-t", text, detail ? "-t" : (char *)0, detail, (char *)0);
            _exit(1);
        }
        waitpid(pid, (int *)0, 0);
    }
    exit(1);
}

/* ---- SHA-256 and HMAC (FIPS 180-4, RFC 2104) ---- */

typedef unsigned int u32;       /* 32 bits on every IRIX ABI */
typedef struct { u32 h[8]; unsigned char block[64]; int used; u32 total; } Sha;

static const u32 K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha_block(Sha *s)
{
    u32 w[64], v[8], a, b;
    int i;

    for (i = 0; i < 16; i++)
        w[i] = (u32)s->block[i * 4] << 24 | (u32)s->block[i * 4 + 1] << 16
             | (u32)s->block[i * 4 + 2] << 8 | (u32)s->block[i * 4 + 3];
    for (; i < 64; i++) {
        a = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        b = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + a + w[i - 7] + b;
    }
    for (i = 0; i < 8; i++)
        v[i] = s->h[i];
    for (i = 0; i < 64; i++) {
        a = v[7] + (ROR(v[4], 6) ^ ROR(v[4], 11) ^ ROR(v[4], 25))
          + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
        b = (ROR(v[0], 2) ^ ROR(v[0], 13) ^ ROR(v[0], 22))
          + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        v[7] = v[6]; v[6] = v[5]; v[5] = v[4]; v[4] = v[3] + a;
        v[3] = v[2]; v[2] = v[1]; v[1] = v[0]; v[0] = a + b;
    }
    for (i = 0; i < 8; i++)
        s->h[i] += v[i];
    s->used = 0;
}

static void sha_start(Sha *s)
{
    static const u32 h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                              0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    memcpy(s->h, h, sizeof h);
    s->used = 0;
    s->total = 0;
}

static void sha_add(Sha *s, const void *data, int n)
{
    const unsigned char *p = (const unsigned char *)data;

    s->total += n;
    while (n-- > 0) {
        s->block[s->used++] = *p++;
        if (s->used == 64)
            sha_block(s);
    }
}

static void sha_end(Sha *s, unsigned char out[32])
{
    u32 bits = s->total * 8;    /* messages here are far below 512 MB */
    unsigned char c = 0x80;
    int i;

    sha_add(s, &c, 1);
    c = 0;
    while (s->used != 56)
        sha_add(s, &c, 1);
    for (i = 0; i < 4; i++)     /* the length has 64 bits; the upper half is 0 */
        sha_add(s, &c, 1);
    for (i = 24; i >= 0; i -= 8) {
        c = (unsigned char)(bits >> i);
        sha_add(s, &c, 1);
    }
    for (i = 0; i < 32; i++)
        out[i] = (unsigned char)(s->h[i / 4] >> (24 - i % 4 * 8));
}

/* MIPSpro 7.4.4m at -O2 builds the code above wrongly, without a warning. */
static void check_sha(void)
{
    static const unsigned char abc[4] = { 0xba, 0x78, 0x16, 0xbf };
    unsigned char out[32];
    Sha s;

    sha_start(&s);
    sha_add(&s, "abc", 3);
    sha_end(&s, out);
    if (memcmp(out, abc, 4))
        fail("This program was built wrongly. Build it again with -O1.", NULL);
}

/* HMAC of "PURPOSE NONCE\nBODY" with the key. */
static void mac(const char *purpose, const char *nonce, const char *body, unsigned char out[32])
{
    unsigned char pad[64], k[64];
    Sha s;
    int i, n = strlen(key);

    memset(k, 0, sizeof k);
    if (n > 64) {
        sha_start(&s);
        sha_add(&s, key, n);
        sha_end(&s, k);
    } else
        memcpy(k, key, n);
    for (i = 0; i < 64; i++)
        pad[i] = k[i] ^ 0x36;
    sha_start(&s);
    sha_add(&s, pad, 64);
    sha_add(&s, purpose, strlen(purpose));
    sha_add(&s, " ", 1);
    sha_add(&s, nonce, strlen(nonce));
    sha_add(&s, "\n", 1);
    sha_add(&s, body, strlen(body));
    sha_end(&s, out);
    for (i = 0; i < 64; i++)
        pad[i] = k[i] ^ 0x5c;
    sha_start(&s);
    sha_add(&s, pad, 64);
    sha_add(&s, out, 32);
    sha_end(&s, out);
}

/* ---- settings file ---- */

static int blank(int c)
{
    return c == ' ' || (c >= '\t' && c <= '\r');
}

/* Split "Name: value" in place. Return the value, or NULL. */
static char *value_of(char *line)
{
    char *v = strchr(line, ':'), *end;

    if (!v)
        return NULL;
    *v++ = 0;
    while (blank(*v))
        v++;
    end = v + strlen(v);
    while (end > v && blank(end[-1]))
        *--end = 0;
    return v;
}

static void copy(char *to, int room, const char *from)
{
    strncpy(to, from, room - 1);
    to[room - 1] = 0;
}

static void config_path(char *path)
{
    sprintf(path, "%s/%s", home, CONFIG);
}

/* Find this program's own file, to start it again. */
static void find_self(const char *self, char *path)
{
    char dir[PATHLEN], *p, *slash;
    int n;

    if (strchr(self, '/'))
        copy(path, PATHLEN - 20, self);
    else {
        for (p = getenv("PATH"), path[0] = 0; p && *p; p += n + (p[n] == ':')) {
            n = strcspn(p, ":");
            if (n + strlen(self) + 22 > PATHLEN)
                continue;
            sprintf(path, "%.*s/%s", n ? n : 1, n ? p : ".", self);
            if (!access(path, X_OK))
                break;
            path[0] = 0;
        }
    }
    /* An installed command may be a link into the program's folder. */
    n = readlink(path, dir, sizeof dir - 1);
    if (n > 0) {
        dir[n] = 0;
        slash = strrchr(path, '/');
        /* A relative link starts from its own folder. */
        p = dir[0] == '/' || !slash ? path : slash + 1;
        if (p - path + n < PATHLEN - 20)
            strcpy(p, dir);
    }
    if (access(path, X_OK))
        fail("This program can't find itself. Start it with its whole path.", NULL);
}

static void fail_setup(const char *problem)
{
    fail(problem, "Run: bttf -settings");
}

static void read_config(void)
{
    char path[PATHLEN + 32], line[LINE], *v;
    struct stat st;
    FILE *f;

    config_path(path);
    f = fopen(path, "r");
    if (!f)
        fail_setup("Not set up yet.");
    if (fstat(fileno(f), &st) < 0 || st.st_uid != getuid() || (st.st_mode & 077))
        fail("Other users can read the key. In a shell, run: chmod 600", path);
    while (fgets(line, sizeof line, f)) {
        if (!(v = value_of(line)))
            continue;
        if (!strcmp(line, "Host")) copy(host, sizeof host, v);
        else if (!strcmp(line, "Port")) port = atoi(v);
        else if (!strcmp(line, "Key")) copy(key, sizeof key, v);
        else if (!strcmp(line, "Size")) copy(size, sizeof size, v);
        else if (!strcmp(line, "LastSize")) copy(last_size, sizeof last_size, v);
        else if (!strcmp(line, "MaxSize")) copy(max_size, sizeof max_size, v);
        else if (!strcmp(line, "Viewer")) copy(viewer_option, sizeof viewer_option, v);
        else if (!strcmp(line, "Warned")) warned = !strcmp(v, "yes");
        else if (!strcmp(line, "Colours")) send_colours = strcmp(v, "no") != 0;
        else if (!strcmp(line, "Restart")) may_restart = strcmp(v, "no") != 0;
        else if (!strcmp(line, "NameBTTF")) name_bttf = strcmp(v, "no") != 0;
    }
    fclose(f);
    if (!host[0] || host[0] == '-' || !key[0] || port < 2 || port > 65535)
        fail_setup("The settings are incomplete.");
}

static struct termios before;

/* Interrupted while the key was being typed: show typing again. */
static void echo_again(int sig)
{
    (void)sig;
    tcsetattr(0, TCSAFLUSH, &before);
    _exit(1);
}

/* Remove what a save that was cut short left behind, as it has the key in it. */
static void remove_leftovers(void)
{
    static const char name[] = ".bttf-client.";
    char path[PATHLEN + 300], *end;
    struct dirent *e;
    long pid;
    DIR *d = opendir(home);

    while (d && (e = readdir(d))) {
        if (strncmp(e->d_name, name, sizeof name - 1) || strlen(e->d_name) > 250)
            continue;
        pid = strtol(e->d_name + sizeof name - 1, &end, 10);
        if (pid <= 0 || *end || kill((pid_t)pid, 0) == 0 || errno != ESRCH)
            continue;           /* not ours, or that program is still running */
        sprintf(path, "%s/%s", home, e->d_name);
        unlink(path);
    }
    if (d)
        closedir(d);
}

/*
 * Put these lines in the settings file, in place of the older ones with the same names,
 * and keep the rest. The new file replaces the old one only when it is safely on the disk.
 */
static void save(const char *lines, int only_if_there)
{
    char path[PATHLEN + 32], fresh[PATHLEN + 64], line[LINE];
    const char *p;
    FILE *in, *out = NULL;
    int fd, ok, whole = 1;

    config_path(path);
    if (!(in = fopen(path, "r")) && only_if_there)
        fail("Cannot read", path);
    remove_leftovers();
    sprintf(fresh, "%s.%ld", path, (long)getpid());
    unlink(fresh);
    fd = open(fresh, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0 || !(out = fdopen(fd, "w")))
        fail("Cannot write", fresh);
    fputs(lines, out);
    while (in && fgets(line, sizeof line, in)) {
        for (p = lines; p; p = (p = strchr(p, '\n')) && p[1] ? p + 1 : NULL)
            if (!strncmp(p, line, strcspn(line, ":") + 1))
                break;
        if (p)
            continue;
        fputs(line, out);
        whole = strchr(line, '\n') != NULL;
    }
    if (!whole)
        fputs("\n", out);
    ok = !(in && ferror(in)) && !ferror(out) && !fflush(out) && !fsync(fd);
    if (in)
        fclose(in);
    if (fclose(out) || !ok || rename(fresh, path) < 0) {
        unlink(fresh);
        fail("Cannot write", path);
    }
}

static void setup(char *where)
{
    char path[PATHLEN + 32], lines[LINE + 300], *colon;
    struct termios quiet;
    int tty = isatty(0), i, c = '\n';

    if ((colon = strchr(where, ':'))) {
        *colon = 0;
        port = atoi(colon + 1);
    }
    if (!where[0] || where[0] == '-' || strlen(where) > 250 || port < 2 || port > 65535)
        fail("usage: bttf -setup HOST[:PORT]", NULL);
    if (tty) {
        printf("Key (it is not shown): ");
        fflush(stdout);
        tcgetattr(0, &before);
        signal(SIGINT, echo_again);
        signal(SIGQUIT, echo_again);
        signal(SIGTERM, echo_again);
        signal(SIGHUP, echo_again);
        quiet = before;
        quiet.c_lflag &= ~ECHO;
        tcsetattr(0, TCSAFLUSH, &quiet);
    }
    if (!fgets(key, sizeof key, stdin))
        key[0] = 0;
    if (strlen(key) == sizeof key - 1 && key[sizeof key - 2] != '\n')
        c = getchar();
    if (tty) {
        tcsetattr(0, TCSAFLUSH, &before);
        signal(SIGINT, SIG_DFL);
        signal(SIGQUIT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        signal(SIGHUP, SIG_DFL);
        printf("\n");
    }
    if (c != '\n' && c != EOF)
        fail("That key is too long. Nothing was saved.", NULL);
    for (i = strlen(key); i > 0 && blank(key[i - 1]); i--)
        key[i - 1] = 0;
    if (!key[0])
        fail("There is no key. Nothing was saved.", NULL);

    for (i = 0; key[i]; i++)
        if (key[i] < ' ' || key[i] > '~')
            fail("That key has a character that isn't plain ASCII. Nothing was saved.", NULL);
    if (key[0] == ' ')
        fail("That key starts with a space. Nothing was saved.", NULL);

    sprintf(lines, "Host: %s\nPort: %d\nKey: %s\n", where, port, key);
    save(lines, 0);
    config_path(path);
    printf("Saved in %s\n", path);
}

/* ---- the warning before the first start ---- */

/* Ask with a dialog, or in the shell if there is none. Return 1 to go on. */
static int accepts_risk(void)
{
    static const char dialog[] = XCONFIRM " -c -header BTTF -icon warning"
        " -t 'What you see and type in this browser crosses the network unencrypted.'"
        " -t 'Others on the network could read it or change it.'"
        " -t 'Do not use it for passwords, banking or anything else sensitive.'"
        " -b Cancel -B Continue";
    char answer[LINE];
    int status;
    FILE *f;

    answer[0] = 0;
    if (!access(XCONFIRM, X_OK)) {
        if (!(f = popen(dialog, "r")))
            fail("Cannot show the network warning.", NULL);
        if (!fgets(answer, sizeof answer, f))
            answer[0] = 0;
        status = pclose(f);
        /* 255: xconfirm could not start. 127: the shell could not run it. */
        if (!answer[0] && WIFEXITED(status) && WEXITSTATUS(status) >= 127)
            fail("Cannot show the network warning.", NULL);
        return !strncmp(answer, "Continue", 8);
    }
    if (!isatty(0) || !isatty(2))
        fail("Start it from a shell the first time, to read a warning.", NULL);
    fprintf(stderr, "What you see and type in this browser crosses the network unencrypted.\n"
            "Others on the network could read it or change it.\n"
            "Do not use it for passwords, banking or anything else sensitive.\n"
            "Continue? (yes or no) ");
    return fgets(answer, sizeof answer, stdin) && !strcmp(answer, "yes\n");
}

/* Warn once for each user. The answer is kept with the settings. */
static void warn_once(void)
{
    if (warned)
        return;
    if (!accepts_risk())
        exit(0);
    save("Warned: yes\n", 1);
}

/* ---- the desktop's colours ---- */

static const char *const wanted[] = {
    "BasicBackground", "TextForeground", "TextFieldBackground", "TextSelectedBackground",
    "TextSelectedForeground", "ScrollBarTroughColor", "ScrollBarControlBackground",
    "ButtonBackground", "ObliqueLabelFont", NULL
};

static char found[sizeof wanted / sizeof wanted[0]][LINE];

/* The scheme's name is the "*scheme:" line in ~/.Sgiresources. */
static int scheme_name(char *name, int room)
{
    char path[PATHLEN + 32], line[LINE], *v;
    FILE *f;

    name[0] = 0;
    sprintf(path, "%s/.Sgiresources", home);
    if (!(f = fopen(path, "r")))
        return 0;
    while (fgets(line, sizeof line, f))
        if ((v = value_of(line)) && !strcmp(line, "*scheme"))
            copy(name, room, v);
    fclose(f);
    return name[0] && name[0] != '.' && !strchr(name, '/') && strlen(name) < 100;
}

/*
 * Note the values of the names we want; a later file wins. The files hold a version for
 * each of three gamma ranges, under #ifdef. IRIX uses GAMMA_1_0 at the usual
 * settings, so take that one and anything outside an #ifdef.
 */
static void read_palette(const char *path)
{
    char line[LINE], word[LINE], name[LINE], value[LINE];
    int depth = 0, skipping = 0, i;     /* skipping: the depth that turned us off */
    FILE *f = fopen(path, "r");

    if (!f)
        return;
    while (fgets(line, sizeof line, f)) {
        char *p = line;
        while (blank(*p)) p++;
        if (*p++ != '#')
            continue;
        name[0] = value[0] = 0;
        if (sscanf(p, "%s %s %s", word, name, value) < 1)
            continue;
        if (!strncmp(word, "if", 2)) {
            int on = !strcmp(name, "GAMMA_1_0");
            depth++;
            if (!strcmp(word, "ifndef"))
                on = !on;
            if (!skipping && !on)
                skipping = depth;
        } else if (!strncmp(word, "el", 2)) {
            if (skipping == depth) skipping = 0;
            else if (!skipping) skipping = depth;
        } else if (!strcmp(word, "endif")) {
            if (skipping == depth) skipping = 0;
            if (depth) depth--;
        } else if (!strcmp(word, "define") && !skipping && value[0]) {
            for (i = 0; wanted[i]; i++)
                if (!strcmp(name, wanted[i]))
                    strcpy(found[i], value);
        }
    }
    fclose(f);
}

/* Read one file of the scheme: the user's own copy, or else the system's. */
static void read_file(const char *machine, const char *scheme, const char *file)
{
    char path[PATHLEN + LINE + 300];

    sprintf(path, "%s/.desktop-%s/schemes/%s/%s", home, machine, scheme, file);
    if (access(path, R_OK) < 0)
        sprintf(path, "%s/%s/%s", SCHEMES, scheme, file);
    read_palette(path);
}

/* Add "Name: value" lines for what the scheme sets. */
static void add_colours(char *body)
{
    static const char *const files[] = { "BaseColorPalette", "FontPalette", NULL };
    char scheme[LINE], machine[256];
    int i;

    if (!scheme_name(scheme, sizeof scheme))
        return;
    if (gethostname(machine, sizeof machine) < 0)
        machine[0] = 0;
    machine[sizeof machine - 1] = 0;
    /* A scheme holds only what differs from the one called Base. */
    for (i = 0; files[i]; i++) {
        read_file(machine, "Base", files[i]);
        read_file(machine, scheme, files[i]);
    }
    for (i = 0; wanted[i]; i++)
        if (found[i][0] && strlen(body) + strlen(wanted[i]) + strlen(found[i]) + 4 < BODY)
            sprintf(body + strlen(body), "%s: %s\n", wanted[i], found[i]);
}

/* ---- the window ---- */

/* The size of one monitor. Two of them make one wide screen. */
void monitor_size(Display *d, int *width, int *height)
{
    int screens;

    *width = DisplayWidth(d, DefaultScreen(d));
    *height = DisplayHeight(d, DefaultScreen(d));
    screens = (int)((double)*width / *height / 1.6 + 0.5);
    if (screens > 1)
        *width /= screens;
}

/* Pick a size that fits, and the middle of the monitor that the mouse is on. */
static void place_window(char *geometry, int bars)
{
    Display *d = XOpenDisplay(NULL);
    Window w;
    int width, height, x, y, wx, wy, want_w = 1280, want_h = 960, most_w = 1280, most_h = 960, left;
    unsigned int mask;

    if (!d)
        fail("Cannot open this SGI's display. Start it from the desktop.", NULL);
    monitor_size(d, &width, &height);
    if (!XQueryPointer(d, DefaultRootWindow(d), &w, &w, &x, &y, &wx, &wy, &mask))
        x = 0;
    XCloseDisplay(d);
    left = x / width * width;
    if (sscanf(!strcmp(size, "last") ? last_size : size, "%dx%d", &want_w, &want_h) != 2) {
        want_w = 1280;
        want_h = 960;
    }
    if (!strcmp(max_size, "none")) {    /* the server opens no larger; the window grows later */
        most_w = 2560;
        most_h = 2048;
    } else if (sscanf(max_size, "%dx%d", &most_w, &most_h) != 2 || most_w < 640 || most_h < 480) {
        most_w = 1280;
        most_h = 960;
    }
    if (want_w > most_w) want_w = most_w;
    if (want_h > most_h) want_h = most_h;
    /* Leave room for the frame, the title bar and any bars of our own. */
    if (want_w > width - 16) want_w = width - 16;
    if (want_h > height - 48 - bars) want_h = height - 48 - bars;
    if (want_w < 640) want_w = 640;     /* the server's smallest */
    if (want_h < 480) want_h = 480;
    sprintf(size, "%dx%d", want_w, want_h);
    x = left + (width > want_w ? (width - want_w) / 2 : 0);
    y = height - 32 - bars > want_h ? (height - 32 - bars - want_h) / 2 : 0;
    sprintf(geometry, "+%d+%d", x, y);
}

/* ---- the conversation ---- */

static void ring(int sig)
{
    /* Only here to interrupt a slow call. Ring again in case none was waiting. */
    (void)sig;
    alarm(1);
}

static int dial(void)
{
    struct sockaddr_in to;
    struct hostent *h;
    int fd;

    memset(&to, 0, sizeof to);
    to.sin_family = AF_INET;
    to.sin_port = htons((unsigned short)port);
    to.sin_addr.s_addr = inet_addr(host);
    if (to.sin_addr.s_addr == (unsigned int)-1) {
        if (!(h = gethostbyname(host)) || h->h_addrtype != AF_INET)
            fail("This SGI does not know the machine", host);
        memcpy(&to.sin_addr, h->h_addr_list[0], sizeof to.sin_addr);
    }
    fd = socket(AF_INET, SOCK_STREAM, 0);
    alarm(CONNECT_SECONDS);
    if (fd < 0 || connect(fd, (struct sockaddr *)&to, sizeof to) < 0)
        fail("The browser's machine did not answer:", host);
    alarm(0);
    return fd;
}

/* Read one line within the time, without its end. Return 0 on failure. */
static int read_line(int fd, char *line, int room, int seconds)
{
    int n = 0;

    alarm(seconds);
    while (n < room - 1) {
        if (read(fd, line + n, 1) != 1)
            break;
        if (line[n] == '\n') {
            line[n] = 0;
            alarm(0);
            return 1;
        }
        n++;
    }
    alarm(0);
    line[0] = 0;
    return 0;
}

/* A continued line starts with two more spaces, and window.c puts it under the first. */
static void check_protocol(int theirs)
{
    if (theirs < PROTOCOL)
        fail("The server is older than this client, and they don't work together.\n"
             "bttf:   To update it, run this on the server's PC or Mac:\n"
             "bttf:   sh bttf-server.sh update", NULL);
    if (theirs > PROTOCOL)
        fail("This client is older than the server, and they don't work together.\n"
             "bttf:   Get a newer client for this SGI from:\n"
             "bttf:   https://github.com/littlejackal/irix-bttf/releases", NULL);
}

static void send_settings(const char *body, char *password)
{
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    char line[LINE], message[BODY + 100], nonce[40] = "";
    unsigned char sum[32];
    u32 bits;
    int fd = dial(), i, n, sent = 0, protocol;

    if (!read_line(fd, line, sizeof line, CONNECT_SECONDS)
        || sscanf(line, "WHISPERER %4d %32[0-9a-f]", &protocol, nonce) < 1)
        fail("This is not the browser's settings port:", host);
    check_protocol(protocol);
    if (strlen(nonce) != 32)
        fail("This is not the browser's settings port:", host);
    mac("settings", nonce, body, sum);
    for (i = 0; i < 32; i++)
        sprintf(message + i * 2, "%02x", sum[i]);
    sprintf(message + 64, " %d\n%s", (int)strlen(body), body);
    n = strlen(message);
    alarm(CONNECT_SECONDS);
    while (sent < n) {
        i = write(fd, message + sent, n - sent);
        if (i <= 0)
            fail("The connection broke while sending to", host);
        sent += i;
    }
    alarm(0);
    if (!read_line(fd, line, sizeof line, READY_SECONDS))
        fail("The browser did not get ready in time on", host);
    if (strncmp(line, "OK ", 3)) {
        for (i = 0; line[i]; i++)
            if (line[i] < ' ' || line[i] > '~')
                line[i] = '?';
        fail("The server refused:", strncmp(line, "NO ", 3) ? "unknown answer" : line + 3);
    }
    close(fd);

    /* The first 48 bits of the MAC in base 64, as serve-client does it. */
    mac("vnc", nonce, "", sum);
    for (i = 0; i < 8; i++) {
        bits = (u32)sum[i / 4 * 3] << 16 | (u32)sum[i / 4 * 3 + 1] << 8 | sum[i / 4 * 3 + 2];
        password[i] = alphabet[bits >> (18 - i % 4 * 6) & 63];
    }
    password[8] = 0;
}

/* The password goes through a pipe, so that "ps" does not show it. */
static void run_viewer(const char *path, const char *password)
{
    char server[300], *argv[20];
    int ends[2], n = 0, status;
    pid_t child = 0;
    time_t started = time(NULL);

    sprintf(server, "%s::%d", host, port - 1);
    argv[n++] = "bttf-viewer";
    argv[n++] = "-viewer";
    argv[n++] = "-title";
    argv[n++] = "%s";
    argv[n++] = "-x11cursor";
    argv[n++] = "-encodings";
    argv[n++] = "copyrect tight";
    argv[n++] = "-compresslevel";
    argv[n++] = "1";
    /* The server sends moving pictures as JPEG and everything else exactly. */
    if (!strcmp(viewer_option, "-exact"))
        argv[n++] = "-nojpeg";
    else {
        argv[n++] = "-quality";
        argv[n++] = "2";
    }
    argv[n++] = "-autopass";
    argv[n++] = "-into";
    argv[n++] = into;
    argv[n++] = server;
    argv[n] = NULL;
    if (pipe(ends) < 0 || (child = fork()) < 0)
        fail("Cannot start the viewer:", strerror(errno));
    if (child == 0) {
        signal(SIGPIPE, SIG_DFL);
        if (!send_colours)
            putenv("BTTF_POINTER=");    /* keep the browser's own pointer too */
        dup2(ends[0], 0);
        close(ends[0]);
        close(ends[1]);
        execv(path, argv);
        _exit(127);
    }
    close(ends[0]);
    write(ends[1], password, 8);
    write(ends[1], "\n", 1);
    close(ends[1]);
    while (waitpid(child, &status, 0) < 0 && errno == EINTR)
        ;
    /* Later on, it also ends with an error when its window is closed. */
    if (WIFEXITED(status) && WEXITSTATUS(status) && time(NULL) - started < 10)
        fail("The viewer stopped with an error. Run bttf in a shell to see it.", NULL);
    /* If the browser was closed, its machine still answers. If not, say so. */
    close(dial());
}

/* The first start: let the user fill in the settings, then go on. */
static void first_setup(const char *path)
{
    char file[PATHLEN + 32], *args[3];
    pid_t child;

    config_path(file);
    if (!access(file, F_OK) || !getenv("DISPLAY"))
        return;
    args[0] = "bttf-settings";
    args[1] = "-settings";
    args[2] = NULL;
    if ((child = fork()) == 0) {
        execv(path, args);
        _exit(127);
    }
    while (child > 0 && waitpid(child, (int *)0, 0) < 0 && errno == EINTR)
        ;
    if (access(file, F_OK))
        exit(0);                /* closed without filling anything in */
}

int main(int argc, char **argv)
{
    char body[BODY], geometry[64], password[9], self[PATHLEN], *args[7];
    struct sigaction act;
    struct passwd *pw;
    char *h = getenv("HOME"), *place = NULL, *label = NULL, *launch;
    int x, y;
    unsigned int wide, high;

    /* The other parts see the rest of the command line, under their own name. */
    if (argc > 1 && !strcmp(argv[1], "-viewer")) {
        argv[1] = argv[0];
        return viewer_main(argc - 1, argv + 1);
    }
    if (argc > 1 && !strcmp(argv[1], "-settings")) {
        argv[1] = "bttf-settings";
        return settings_main(argc - 1, argv + 1);
    }

    if (!h && (pw = getpwuid(getuid())))
        h = pw->pw_dir;
    if (!h || strlen(h) > PATHLEN - 300)
        fail("Cannot find your home folder.", NULL);
    strcpy(home, h);
    /* No SA_RESTART, so that an alarm ends connect() and read(). */
    memset(&act, 0, sizeof act);
    act.sa_handler = ring;
    sigaction(SIGALRM, &act, NULL);
    act.sa_handler = SIG_IGN;
    sigaction(SIGPIPE, &act, NULL);

    body[0] = 0;
    if (argc == 3 && !strcmp(argv[1], "-setup")) {
        setup(argv[2]);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "-colours")) {
        add_colours(body);
        fputs(body[0] ? body : "No colour scheme found. The browser will use its default.\n", stdout);
        return 0;
    }
    /* For test builds, and not in the usage: what Product Information shows as the version. */
    if (argc > 2 && !strcmp(argv[argc - 2], "-label") && strlen(argv[argc - 1]) <= 100) {
        label = argv[argc - 1];
        argc -= 2;
    }
    if (argc == 4 && !strcmp(argv[1], "-into"))
        into = argv[2];
    else if (argc == 3 && !strcmp(argv[1], "-close") && strlen(argv[2]) <= 32) {
        into = "";                      /* no window, and no dialogs: the user has left */
        check_sha();
        read_config();
        sprintf(body, "Close: %s\n", argv[2]);
        send_settings(body, password);
        return 0;
    }
    else if (argc == 3 && !strcmp(argv[1], "-geometry") && strlen(argv[2]) < sizeof geometry
             && (XParseGeometry(argv[2], &x, &y, &wide, &high) & (XValue | YValue | WidthValue | HeightValue))
                == (XValue | YValue))
        place = argv[2];
    else if (argc != 1)
        fail("usage: bttf [-geometry +X+Y | -settings | -setup HOST[:PORT] | -colours]", NULL);

    check_sha();
    find_self(argv[0], self);
    if (!into)
        first_setup(self);
    read_config();
    if (!into) {
        place_window(geometry, BARS);   /* first, as it checks that there is a display */
        if (place)
            strcpy(geometry, place);
        warn_once();
        signal(SIGPIPE, SIG_DFL);
        args[0] = "bttf";
        args[1] = self;
        args[2] = host;
        args[3] = size;
        args[4] = geometry;
        args[5] = label;                /* or the end of the list */
        args[6] = NULL;
        return window_main(label ? 6 : 5, args);
    }
    copy(size, sizeof size, argv[3]);
    sprintf(body, "Size: %s\n%s%s", size, may_restart ? "" : "Restart: no\n",
            name_bttf ? "" : "NameBTTF: no\n");
    if ((launch = getenv("BTTF_LAUNCH")) && strlen(launch) <= 32)
        sprintf(body + strlen(body), "Launch: %s\n", launch);
    if (send_colours)
        add_colours(body);
    send_settings(body, password);
    run_viewer(self, password);
    return 0;
}
