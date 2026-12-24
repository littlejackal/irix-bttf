/* SPDX-License-Identifier: GPL-2.0-or-later
   Copyright (C) 2026 littlejackal */
/*
 * The window around the browser's picture, with a menu bar and a status bar.
 * bttf-client.c calls window_main(CLIENT, HOST, WIDTHxHEIGHT, +X+Y [, VERSION]).
 *
 * It runs "CLIENT -into WINDOW WIDTHxHEIGHT", and the VNC viewer then puts
 * its own window inside ours and draws there by itself, so nothing here slows
 * the picture down. From the viewer's window we read the page's title and, about
 * once a second, the property _BTTF_STATUS (see client/viewer/frame.patch). Menu
 * entries for the page send the viewer the browser's own shortcuts.
 *
 * Menus and wording follow SGI's "IRIX Interactive Desktop User Interface
 * Guidelines" (007-2167). Plain C89 and Motif 1.2, which is what IRIX 5.3 has.
 */
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <X11/Intrinsic.h>
#include <X11/Shell.h>
#include <X11/StringDefs.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <Xm/Xm.h>
#include <Xm/AtomMgr.h>
#include <Xm/CascadeB.h>
#include <Xm/DrawingA.h>
#include <Xm/Form.h>
#include <Xm/Frame.h>
#include <Xm/Label.h>
#include <Xm/MessageB.h>
#include <Xm/Protocols.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/ScrolledW.h>
#include <Xm/Separator.h>
#include <Xm/ToggleB.h>

#include "version.h"

#define CONFIG ".bttf-client"
#define LINE 512                /* the launcher's limit for a line */
#define PATHLEN 1024

static XtAppContext app;
static Display *dpy;
static Widget top, form, scroll, area, bar;
static Window viewer = None;    /* the viewer's window, once it is inside ours */
static char *launcher, *host, *size;
static int picture_w, picture_h;
static int picture_depth = 0;   /* the display's, once the viewer has said it */
enum { LEAST_W = 640, LEAST_H = 480 };
/* The picture grows no larger than this. The settings can say otherwise. */
static int most_w, most_h;
enum { VIEWER_MOST = 8192 };            /* in each direction, whatever the settings say */
static int can_resize = 0;      /* the server can change its size */
static int wish_w, wish_h;      /* the last size we asked for */
static XtIntervalId settling = 0;
static char path[PATHLEN];      /* the settings file */

static pid_t child = 0;
static int from_child = -1;     /* what the launcher and the viewer print */
static XtInputId input;
static char said[LINE];         /* the launcher's last message */
static int leaving = 0;
static char launch[33];         /* names this connection, so that we close no newer one */

/* The fields of the status bar. */
enum { STATE, BROWSER, MEMORY, UPDATES, RATE, METHOD, SIZE, FIELDS };
#define RENDERER "Chromium"             /* the only one so far, and how it ends its titles */
static Widget field[FIELDS];
static char shown[FIELDS][LINE];
static XtIntervalId quiet = 0;

/* How much of its memory the server uses, in percent. -1: it didn't say. */
static Widget gauge;
static int memory = -1;
static long stopped = -1;       /* programs that Linux stopped for lack of memory */
enum { MEMORY_HIGH = 80, MEMORY_FINE = 70 };
static GC gauge_gc, gauge_high_gc;

/* These make it look like SGI's own windows, with the user's colour scheme. */
static String fallbacks[] = {
    "*sgiMode: True",
    "*useSchemes: all",
    "*schemeFileList: SgiSpec",
    "*paletteFileList: BaseColorPalette, FontPalette",
    "*dragReceiverProtocolStyle: DRAG_NONE",
    NULL
};

/* ---- our lines in the settings file ---- */

extern void monitor_size(Display *d, int *width, int *height);

static int is_line(const char *line, const char *name)
{
    int length = strlen(name);

    return !strncmp(line, name, length) && line[length] == ':';
}

/* The first word of a setting, or "" if the file doesn't have it. */
static void read_line(const char *name, char word[LINE])
{
    char line[LINE];
    FILE *f = fopen(path, "r");

    word[0] = 0;
    if (!f)
        return;
    while (fgets(line, sizeof line, f))
        if (is_line(line, name) && sscanf(line + strlen(name) + 1, "%s", word) != 1)
            word[0] = 0;
    fclose(f);
}

static int wants_bar(void)
{
    char word[LINE];

    read_line("StatusBar", word);
    return strcmp(word, "no") != 0;
}

static int wants_warning(void)
{
    char word[LINE];

    read_line("MemoryWarning", word);
    return strcmp(word, "no") != 0;
}

static void read_limit(void)
{
    char word[LINE];
    int w, h;

    /* The usual size, or less on a smaller screen. */
    monitor_size(dpy, &w, &h);
    most_w = w < 1280 ? w : 1280;
    most_h = h < 960 ? h : 960;
    read_line("MaxSize", word);
    if (!strcmp(word, "none"))
        most_w = most_h = VIEWER_MOST;
    else if (sscanf(word, "%dx%d", &w, &h) == 2 && w >= LEAST_W && h >= LEAST_H
             && w <= VIEWER_MOST && h <= VIEWER_MOST) {
        most_w = w;
        most_h = h;
    }
}

/*
 * Give a setting a value, or take its line out for "". Keep every other line.
 * Return 0 if the file could not be written.
 */
static int save_line(const char *name, const char *value)
{
    char fresh[PATHLEN + 32], line[LINE];
    FILE *in, *out;
    int fd, bad;

    if (!(in = fopen(path, "r")))
        return 0;
    sprintf(fresh, "%s.%ld", path, (long)getpid());
    unlink(fresh);
    fd = open(fresh, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0 || !(out = fdopen(fd, "w"))) {
        if (fd >= 0)
            close(fd);
        fclose(in);
        return 0;
    }
    while (fgets(line, sizeof line, in))
        if (!is_line(line, name)) {
            fputs(line, out);
            if (!strchr(line, '\n') && feof(in))
                putc('\n', out);
        }
    if (value[0])
        fprintf(out, "%s: %s\n", name, value);
    /* On the disk before the rename, or a power cut could leave an empty file. */
    bad = ferror(in) || ferror(out) || fflush(out) || fsync(fileno(out)) < 0;
    fclose(in);
    bad |= fclose(out) != 0;
    if (bad || rename(fresh, path) < 0) {
        unlink(fresh);
        return 0;
    }
    return 1;
}

/* ---- small Motif helpers ---- */

static XmString text_of(const char *text)
{
    return XmStringCreateLtoR((char *)text, XmFONTLIST_DEFAULT_TAG);
}

static void show_field(int which, const char *text)
{
    XmString s;

    if (!strcmp(shown[which], text))
        return;                 /* don't redraw what hasn't changed */
    strncpy(shown[which], text, LINE - 1);
    s = text_of(text);
    XtVaSetValues(field[which], XmNlabelString, s, NULL);
    XmStringFree(s);
}

static void set_title(const char *title)
{
    XtVaSetValues(top, XmNtitle, title, XmNiconName, "BTTF",
                  XmNtitleEncoding, XA_STRING, XmNiconNameEncoding, XA_STRING, NULL);
}

static const char *version = VERSION;

static void information(const char *title, const char *text)
{
    static Widget box;
    XmString s = text_of(text);

    if (!box) {
        box = XmCreateInformationDialog(top, "information", NULL, 0);
        XtUnmanageChild(XmMessageBoxGetChild(box, XmDIALOG_CANCEL_BUTTON));
        XtUnmanageChild(XmMessageBoxGetChild(box, XmDIALOG_HELP_BUTTON));
    }
    XtVaSetValues(XtParent(box), XmNtitle, title, NULL);
    XtVaSetValues(box, XmNmessageString, s, NULL);
    XmStringFree(s);
    XtManageChild(box);
}

/* ---- the launcher and the viewer ---- */

static void start(void);

/* The settings can have the window open with its last size. */
static void save_size(void)
{
    char text[40], old[LINE];

    if (!can_resize)                    /* it never had a picture */
        return;
    sprintf(text, "%dx%d", picture_w, picture_h);
    read_line("LastSize", old);
    if (strcmp(text, old))
        save_line("LastSize", text);
}

/* The browser closes with its window. That may take a moment, so another process asks for it. */
static void close_browser(void)
{
    if (!launch[0] || fork() != 0)
        return;
    setsid();
    close(ConnectionNumber(dpy));
    execl(launcher, launcher, "-close", launch, (char *)0);
    _exit(127);
}

static void quit(Widget w, XtPointer data, XtPointer call)
{
    if (child > 0) {
        kill(-child, SIGTERM);
        kill(-child, SIGKILL);  /* a viewer that hangs doesn't hear the first */
    }
    save_size();
    close_browser();
    exit(0);
}

static void retry(Widget w, XtPointer data, XtPointer call)
{
    start();
}

static void show_failure(const char *text)
{
    static Widget box;
    XmString s = text_of(text), again, close_it;

    if (!box) {
        box = XmCreateErrorDialog(top, "error", NULL, 0);
        again = text_of("Retry");
        close_it = text_of("Exit");
        XtVaSetValues(XtParent(box), XmNtitle, "BTTF : Error", NULL);
        XtVaSetValues(box, XmNokLabelString, again, XmNcancelLabelString, close_it, NULL);
        XmStringFree(again);
        XmStringFree(close_it);
        XtUnmanageChild(XmMessageBoxGetChild(box, XmDIALOG_HELP_BUTTON));
        XtAddCallback(box, XmNokCallback, retry, NULL);
        XtAddCallback(box, XmNcancelCallback, quit, NULL);
    }
    XtVaSetValues(box, XmNmessageString, s, NULL);
    XmStringFree(s);
    XtManageChild(box);
}

/* Both have ended: the browser quit, another SGI took over, or it went wrong. */
static void show_memory(int percent);

static void ended(void)
{
    int status = 0;

    XtRemoveInput(input);
    close(from_child);
    from_child = -1;
    while (waitpid(child, &status, 0) < 0 && errno == EINTR)
        ;
    child = 0;
    viewer = None;
    if (leaving || (WIFEXITED(status) && !WEXITSTATUS(status))) {
        save_size();
        if (leaving)                    /* else the browser quit, or another window took over */
            close_browser();
        exit(0);
    }
    show_field(STATE, "Not connected");
    show_field(UPDATES, "");
    show_field(RATE, "");
    show_field(METHOD, "");
    show_memory(-1);
    stopped = -1;
    show_failure(said[0] ? said : "The browser could not be opened.");
}

/* Pass on what they print, and remember the launcher's own words. */
static void hear(XtPointer data, int *fd, XtInputId *id)
{
    static char line[LINE];
    static int n = 0;
    char buffer[256];
    int got = read(*fd, buffer, sizeof buffer), i;

    if (got < 0 && errno == EINTR)
        return;
    if (got <= 0) {
        n = 0;
        ended();
        return;
    }
    write(2, buffer, got);
    for (i = 0; i < got; i++) {
        if (buffer[i] != '\n') {
            if (n < LINE - 1)
                line[n++] = buffer[i];
            continue;
        }
        line[n] = 0;
        n = 0;
        if (!strncmp(line, "bttf:   ", 8)) {    /* more of the last message */
            if (strlen(said) + strlen(line + 8) + 2 <= sizeof said)
                strcat(strcat(said, "\n"), line + 8);
        } else if (!strncmp(line, "bttf: ", 6))
            strcpy(said, line + 6);
    }
}

/* The viewer draws the pointer in the browser's shape. Give it the colours that the
 * scheme has for programs' pointers (Base sets red and white), if there are any. */
static void find_pointer(void)
{
    static struct { String inside, edge; } name;
    static XtResource wanted[] = {
        { "normalCursorForeground", "NormalCursorForeground", XtRString, sizeof(String), 0, XtRString, NULL },
        { "normalCursorBackground", "NormalCursorBackground", XtRString, sizeof(String), sizeof(String), XtRString, NULL }
    };
    static char variable[80];
    XColor in, out;
    Colormap map = DefaultColormap(dpy, DefaultScreen(dpy));

    XtGetApplicationResources(top, (XtPointer)&name, wanted, XtNumber(wanted), NULL, 0);
    if (!name.inside || !name.edge || !XParseColor(dpy, map, name.inside, &in)
        || !XParseColor(dpy, map, name.edge, &out))
        return;
    sprintf(variable, "BTTF_POINTER=#%04x%04x%04x #%04x%04x%04x",
            in.red, in.green, in.blue, out.red, out.green, out.blue);
    putenv(variable);
}

static void start(void)
{
    static char variable[60];
    char window[40], text[LINE];
    int ends[2];

    said[0] = 0;
    sprintf(launch, "%08lx%08lx", (unsigned long)time(NULL) & 0xffffffff,
            (unsigned long)getpid() & 0xffffffff);
    sprintf(variable, "BTTF_LAUNCH=%s", launch);
    putenv(variable);
    sprintf(window, "0x%lx", (unsigned long)XtWindow(area));
    if (pipe(ends) < 0 || (child = fork()) < 0) {
        child = 0;
        show_failure("This SGI could not start another program.");
        return;
    }
    if (child == 0) {
        setpgid(0, 0);          /* so that we can end the viewer along with it */
        dup2(ends[1], 1);
        dup2(ends[1], 2);
        close(ends[0]);
        close(ends[1]);
        close(ConnectionNumber(dpy));
        execl(launcher, launcher, "-into", window, size, (char *)0);
        _exit(127);
    }
    close(ends[1]);
    from_child = ends[0];
    fcntl(from_child, F_SETFD, 1);
    input = XtAppAddInput(app, from_child, (XtPointer)XtInputReadMask, hear, NULL);
    sprintf(text, "Connecting to %.300s", host);
    show_field(STATE, text);
}

static void give_up(XtPointer data, XtIntervalId *id)
{
    quit(NULL, NULL, NULL);
}

/* Ask the viewer to end, as closing its own window would. */
static void leave(Widget w, XtPointer data, XtPointer call)
{
    XClientMessageEvent e;

    if (viewer == None || leaving)
        quit(w, data, call);
    leaving = 1;
    memset(&e, 0, sizeof e);
    e.type = ClientMessage;
    e.window = viewer;
    e.message_type = XmInternAtom(dpy, "WM_PROTOCOLS", False);
    e.format = 32;
    e.data.l[0] = XmInternAtom(dpy, "WM_DELETE_WINDOW", False);
    e.data.l[1] = CurrentTime;
    XSendEvent(dpy, viewer, False, 0, (XEvent *)&e);
    XtAppAddTimeOut(app, 2000, give_up, NULL);
}

/* ---- the viewer's window ---- */

static void limit_size(void);

/* The viewer's window may go away at any moment. */
static int ignore(Display *d, XErrorEvent *e)
{
    return 0;
}

static void no_updates(XtPointer data, XtIntervalId *id)
{
    quiet = 0;
    show_field(UPDATES, "0 updates/s");
    show_field(RATE, "0 KB/s");
}

/* The page's title, with our name in place of the browser's. */
static void read_title(void)
{
    static const char ending[] = " - " RENDERER;
    char *title = NULL, text[1024];
    int length;

    if (!XFetchName(dpy, viewer, &title) || !title)
        return;
    length = strlen(title);
    if (length >= (int)sizeof ending - 1 && !strcmp(title + length - (sizeof ending - 1), ending))
        length -= sizeof ending - 1;
    if (!strcmp(title, RENDERER) || length > (int)sizeof text - 8)
        length = 0;
    sprintf(text, "%.*s%sBTTF", length, title, length ? " - " : "");
    if (title[0])
        set_title(text);
    XFree(title);
}

static void draw_gauge(Widget w, XtPointer data, XtPointer call)
{
    Dimension width, height;
    int part;

    if (!XtIsRealized(gauge))
        return;
    XClearWindow(dpy, XtWindow(gauge));
    if (memory < 0)
        return;
    XtVaGetValues(gauge, XmNwidth, &width, XmNheight, &height, NULL);
    part = (int)width * memory / 100;
    if (part > 0)
        XFillRectangle(dpy, XtWindow(gauge), memory >= MEMORY_HIGH ? gauge_high_gc : gauge_gc,
                       0, 0, part, height);
}

static void show_memory(int percent)
{
    char text[LINE];

    if (percent == memory)
        return;
    memory = percent;
    strcpy(text, "Memory");
    if (percent >= 0)
        sprintf(text, "Memory %d%%", percent);
    show_field(MEMORY, text);
    draw_gauge(NULL, NULL, NULL);
}

/*
 * The server says how much memory it uses, and warns us in time if that grows
 * slowly. One huge page can fill it within seconds, so also say what happened.
 */
static void read_memory(void)
{
    static int warned = 0;
    unsigned char *data = NULL;
    unsigned long n, left;
    int percent, format;
    long count;
    Atom type;

    if (XGetWindowProperty(dpy, viewer, XmInternAtom(dpy, "_BTTF_MEMORY", False), 0, 10, False,
                           XA_STRING, &type, &format, &n, &left, &data) != Success || !data)
        return;
    if (format == 8 && sscanf((char *)data, "%d %ld", &percent, &count) == 2
        && percent >= 0 && percent <= 100 && count >= 0) {
        show_memory(percent);
        if (stopped >= 0 && count > stopped) {
            warned = 1;                 /* one message is enough */
            information("BTTF : Out of Memory",
                "The server ran out of memory, so a page was stopped.\n\n"
                "Close some tabs before you load it again. If it happens again,\n"
                "the page is too large for the server's memory.");
        } else if (percent >= MEMORY_HIGH && !warned) {
            warned = 1;
            if (wants_warning())
                information("BTTF : Memory",
                    "The server's memory is almost full. Close some tabs,\n"
                    "or it may have to stop a page.");
        } else if (percent < MEMORY_FINE)
            warned = 0;
        stopped = count;
    }
    XFree(data);
}

static void show_size(int w, int h)
{
    char text[LINE];

    if (!picture_depth)
        return;
    sprintf(text, "%d x %d, %d-bit", w, h, picture_depth);
    show_field(SIZE, text);
}

static void read_status(void)
{
    unsigned char *data = NULL;
    unsigned long n, left, bytes;
    int w, h, depth, updates, jpeg, format;
    long ms;
    double rate;
    Atom type;
    char text[LINE];

    if (XGetWindowProperty(dpy, viewer, XmInternAtom(dpy, "_BTTF_STATUS", False), 0, 60, False,
                           XA_STRING, &type, &format, &n, &left, &data) != Success || !data)
        return;
    if (format == 8 && sscanf((char *)data, "%d %d %d %ld %d %lu %d", &w, &h, &depth, &ms,
                              &updates, &bytes, &jpeg) == 7 && ms > 0) {
        sprintf(text, "%ld updates/s", (updates * 1000L + ms / 2) / ms);
        show_field(UPDATES, text);
        rate = (double)bytes / ms;      /* thousands of bytes a second */
        if (rate < 999.5)
            sprintf(text, "%.0f KB/s", rate);
        else
            sprintf(text, "%.1f MB/s", rate / 1000);
        show_field(RATE, text);
        show_field(METHOD, jpeg ? "JPEG" : "Exact");
        picture_depth = depth;
        show_size(w, h);
        /* It says nothing while the picture stands still. */
        if (quiet)
            XtRemoveTimeOut(quiet);
        quiet = XtAppAddTimeOut(app, 2200, no_updates, NULL);
    }
    XFree(data);
}

/* Ask for a picture as large as the space for it. */
static void ask_size(XtPointer data, XtIntervalId *id)
{
    Dimension width, height;
    int w, h;
    char text[40];

    settling = 0;
    if (!can_resize || viewer == None)
        return;
    XtVaGetValues(scroll, XmNwidth, &width, XmNheight, &height, NULL);
    w = width < LEAST_W ? LEAST_W : width > most_w ? most_w : width;
    h = height < LEAST_H ? LEAST_H : height > most_h ? most_h : height;
    /* Once for each size: the server may have refused it. */
    if ((w == picture_w && h == picture_h) || (w == wish_w && h == wish_h))
        return;
    wish_w = w;
    wish_h = h;
    sprintf(text, "%d %d", w, h);
    XChangeProperty(dpy, viewer, XmInternAtom(dpy, "_BTTF_WISH", False), XA_STRING, 8,
                    PropModeReplace, (unsigned char *)text, strlen(text));
}

/* The browser draws its page anew for each size, so wait until the user is done. */
static void space_changed(Widget w, XtPointer data, XEvent *event, Boolean *more)
{
    if (event->type != ConfigureNotify)
        return;
    if (settling)
        XtRemoveTimeOut(settling);
    settling = XtAppAddTimeOut(app, 300, ask_size, NULL);
}

/* The viewer says how large the picture is, if the server can change that. */
static void read_size(void)
{
    unsigned char *data = NULL;
    unsigned long n, left;
    int w, h, format;
    Atom type;

    if (XGetWindowProperty(dpy, viewer, XmInternAtom(dpy, "_BTTF_SIZE", False), 0, 10, False,
                           XA_STRING, &type, &format, &n, &left, &data) != Success || !data)
        return;
    if (format == 8 && sscanf((char *)data, "%d %d", &w, &h) == 2
        && w > 0 && h > 0 && w <= VIEWER_MOST && h <= VIEWER_MOST) {
        can_resize = 1;
        picture_w = w;
        picture_h = h;
        XtVaSetValues(area, XmNwidth, w, XmNheight, h, NULL);
        XResizeWindow(dpy, viewer, w, h);
        limit_size();
        show_size(w, h);
        if (!settling)                  /* the window may have changed again */
            ask_size(NULL, NULL);
    }
    XFree(data);
}

/* The viewer has put its window into ours. */
static void adopt(Window w)
{
    XWindowAttributes a;
    Window both[2];

    viewer = w;
    XSelectInput(dpy, viewer, PropertyChangeMask);
    if (!XGetWindowAttributes(dpy, viewer, &a)) {
        viewer = None;
        return;
    }
    if (a.colormap != DefaultColormapOfScreen(XtScreen(top))) {
        /* The window manager installs these colours along with ours. */
        both[0] = viewer;
        both[1] = XtWindow(top);
        XSetWMColormapWindows(dpy, XtWindow(top), both, 2);
    }
    XMoveResizeWindow(dpy, viewer, 0, 0, picture_w, picture_h);
    show_field(STATE, "");              /* the server isn't where the page comes from */
    read_title();
    read_status();
    read_memory();
    read_size();
}

static void area_event(Widget w, XtPointer data, XEvent *event, Boolean *more)
{
    if (event->type == ReparentNotify && event->xreparent.parent == XtWindow(area))
        adopt(event->xreparent.window);
    else if (event->type == DestroyNotify && event->xdestroywindow.window == viewer)
        viewer = None;
}

/*
 * Alt and a menu's letter open it, also with the mouse over the picture: Motif
 * has X send it those keys. They no longer reach the browser.
 */
static KeyCode menu_key[8];
static int menu_keys = 0;

static int is_menu_key(XKeyEvent *e)
{
    int i;

    for (i = 0; i < menu_keys; i++)
        if ((e->state & Mod1Mask) && e->keycode == menu_key[i])
            return 1;
    return 0;
}

static char passed[256];                /* by keycode: down in the browser because of us */

/*
 * X sends keys to the picture by itself while the mouse is over it. If the
 * window has the keyboard and the mouse is elsewhere, pass each key on.
 */
static void pass_key(Widget w, XtPointer data, XEvent *event, Boolean *more)
{
    if (viewer == None || event->xkey.send_event || is_menu_key(&event->xkey))
        return;
    event->xkey.window = viewer;
    XSendEvent(dpy, viewer, False, 0, event);
    passed[event->xkey.keycode & 255] = event->type == KeyPress;
    *more = False;
}

/*
 * The keyboard goes elsewhere, such as to a menu, which then also gets the
 * release. The browser would think that Alt is still down.
 */
static void release_keys(void)
{
    XKeyEvent e;
    int i;

    memset(&e, 0, sizeof e);
    e.type = KeyRelease;
    e.display = dpy;
    e.window = viewer;
    e.root = RootWindowOfScreen(XtScreen(top));
    e.same_screen = True;
    for (i = 0; i < 256; i++)
        if (passed[i]) {
            passed[i] = 0;
            e.keycode = i;
            if (viewer != None)
                XSendEvent(dpy, viewer, False, 0, (XEvent *)&e);
        }
}

/* Press a shortcut in the browser, such as "Control_L r". */
static void send_keys(Widget w, XtPointer data, XtPointer call)
{
    char text[60], *word;
    KeyCode code[4];
    int n = 0, i;
    XKeyEvent e;

    if (viewer == None)
        return;
    strcpy(text, (char *)data);
    for (word = strtok(text, " "); word && n < 4; word = strtok(NULL, " "))
        if (!(code[n++] = XKeysymToKeycode(dpy, XStringToKeysym(word))))
            return;
    release_keys();
    memset(&e, 0, sizeof e);
    e.display = dpy;
    e.window = viewer;
    e.root = RootWindowOfScreen(XtScreen(top));
    e.time = XtLastTimestampProcessed(dpy);
    e.same_screen = True;
    for (i = 0; i < 2 * n; i++) {       /* down in order, then up in reverse */
        e.type = i < n ? KeyPress : KeyRelease;
        e.keycode = code[i < n ? i : 2 * n - 1 - i];
        XSendEvent(dpy, viewer, False, 0, (XEvent *)&e);
    }
}

/*
 * The viewer looks for text to paste when the mouse reaches the picture. It
 * should also do that for the menus, and when the keyboard comes to us.
 */
static void look_for_text(void)
{
    if (viewer != None)
        XChangeProperty(dpy, viewer, XmInternAtom(dpy, "_BTTF_ENTER", False), XA_STRING, 8,
                        PropModeReplace, (unsigned char *)"", 0);
}

static void entered(Widget w, XtPointer data, XEvent *event, Boolean *more)
{
    if (event->type == EnterNotify || event->type == FocusIn)
        look_for_text();
    if (event->type == FocusOut)
        release_keys();
}

static void press_paste(XtPointer data, XtIntervalId *id)
{
    send_keys(NULL, "Control_L v", NULL);
}

/* The text has to be there before the keys. */
static void paste(Widget w, XtPointer data, XtPointer call)
{
    look_for_text();
    XtAppAddTimeOut(app, 250, press_paste, NULL);
}

/* ---- menus ---- */

static void limit_size(void)
{
    Dimension width, height, aw, ah;

    XtVaGetValues(top, XmNwidth, &width, XmNheight, &height, NULL);
    XtVaGetValues(scroll, XmNwidth, &aw, XmNheight, &ah, NULL);
    /* No larger than the picture can be, and never too small for the menus. */
    XtVaSetValues(top, XmNmaxWidth, width - aw + (can_resize ? most_w : picture_w),
                  XmNmaxHeight, height - ah + (can_resize ? most_h : picture_h),
                  XmNminWidth, 320, XmNminHeight, height - ah + 100, NULL);
}

/* Take over another Max Window Size at once. The settings are a program of their own. */
static void watch_settings(XtPointer data, XtIntervalId *id)
{
    static struct stat last;
    struct stat st;
    int old_w = most_w, old_h = most_h;
    Dimension width, height, aw, ah;

    XtAppAddTimeOut(app, 1000, watch_settings, NULL);
    if (stat(path, &st) < 0
        || (st.st_ino == last.st_ino && st.st_mtime == last.st_mtime && st.st_size == last.st_size))
        return;
    last = st;
    read_limit();
    if (most_w == old_w && most_h == old_h)
        return;
    limit_size();
    XtVaGetValues(top, XmNwidth, &width, XmNheight, &height, NULL);
    XtVaGetValues(scroll, XmNwidth, &aw, XmNheight, &ah, NULL);
    if (can_resize && ((int)aw > most_w || (int)ah > most_h))
        XtVaSetValues(top, XmNwidth, (int)aw > most_w ? width - aw + most_w : width,
                      XmNheight, (int)ah > most_h ? height - ah + most_h : height, NULL);
}

/* The window grows or shrinks, so that the picture keeps its size. */
static void place_bar(int yes)
{
    Dimension height, bar_height;

    if (XtIsManaged(bar) == yes)
        return;
    XtVaGetValues(top, XmNheight, &height, NULL);
    XtVaGetValues(bar, XmNheight, &bar_height, NULL);
    XtVaSetValues(top, XmNmaxHeight, 32767, XmNminHeight, 1, NULL);
    if (yes) {
        XtVaSetValues(top, XmNheight, height + bar_height, NULL);
        XtManageChild(bar);
        XtVaSetValues(scroll, XmNbottomAttachment, XmATTACH_WIDGET, XmNbottomWidget, bar, NULL);
    } else {
        XtVaSetValues(scroll, XmNbottomAttachment, XmATTACH_FORM, NULL);
        XtUnmanageChild(bar);
        XtVaSetValues(top, XmNheight, height - bar_height, NULL);
    }
    limit_size();
}

static void bar_chosen(Widget w, XtPointer data, XtPointer call)
{
    int yes = ((XmToggleButtonCallbackStruct *)call)->set;

    place_bar(yes);
    if (!save_line("StatusBar", yes ? "" : "no"))
        information("BTTF : Information", "The status bar's setting could not be saved.");
}

static void warning_chosen(Widget w, XtPointer data, XtPointer call)
{
    if (!save_line("MemoryWarning", ((XmToggleButtonCallbackStruct *)call)->set ? "" : "no"))
        information("BTTF : Information", "The setting could not be saved.");
}

static void open_settings(Widget w, XtPointer data, XtPointer call)
{
    pid_t pid = fork();

    if (pid == 0) {
        /* Let init be its parent, so that nobody has to wait for it. */
        close(ConnectionNumber(dpy));
        if (from_child >= 0)
            close(from_child);
        if (fork() == 0) {
            execl(launcher, "bttf-settings", "-settings", (char *)0);
            _exit(127);
        }
        _exit(0);
    }
    while (pid > 0 && waitpid(pid, NULL, 0) < 0 && errno == EINTR)
        ;
}

static void show_keys(Widget w, XtPointer data, XtPointer call)
{
    information("BTTF : Keys & Shortcuts",
        "F10: use the menu bar\n"
        "Ctrl+Q: exit\n"
        "\n"
        "All other keys go to the browser. The menus show its most useful shortcuts.");
}

static void show_product(Widget w, XtPointer data, XtPointer call)
{
    char text[400];

    sprintf(text, "BTTF: Chromium for IRIX\n"
            "Browse to the Future! ...well, Present.\n\n"
            "Client: %.100s\n"
            "Commit: " COMMIT, version);
    information("BTTF : Product Information", text);
}

static Widget menu(Widget menubar, const char *name, char mnemonic)
{
    Widget pane = XmCreatePulldownMenu(menubar, "menu", NULL, 0), title;
    XmString s = text_of(name);

    title = XtVaCreateManagedWidget("title", xmCascadeButtonWidgetClass, menubar, XmNlabelString, s,
                                    XmNmnemonic, (KeySym)mnemonic, XmNsubMenuId, pane, NULL);
    XmStringFree(s);
    menu_key[menu_keys++] = XKeysymToKeycode(dpy, (KeySym)(mnemonic + 'a' - 'A'));
    if (!strcmp(name, "Help"))
        XtVaSetValues(menubar, XmNmenuHelpWidget, title, NULL);
    return pane;
}

/* "keys" is only shown: the browser itself, or "accelerator", acts on it. */
static Widget entry(Widget pane, const char *name, char mnemonic, const char *keys,
                    XtCallbackProc run, const char *data)
{
    XmString s = text_of(name), k = text_of(keys);
    Widget w = XtVaCreateManagedWidget("entry", xmPushButtonWidgetClass, pane, XmNlabelString, s,
                                       XmNmnemonic, (KeySym)mnemonic, XmNacceleratorText, k, NULL);
    XmStringFree(s);
    XmStringFree(k);
    XtAddCallback(w, XmNactivateCallback, run, (XtPointer)data);
    return w;
}

static void line(Widget pane)
{
    XtVaCreateManagedWidget("line", xmSeparatorWidgetClass, pane, NULL);
}

static Widget build_menus(void)
{
    Widget menubar = XmCreateMenuBar(form, "menubar", NULL, 0), m, w;
    XmString s;

    m = menu(menubar, "File", 'F');
    entry(m, "Open Location...", 'L', "Ctrl+L", send_keys, "Control_L l");
    line(m);
    w = entry(m, "Exit", 'x', "Ctrl+Q", leave, NULL);
    XtVaSetValues(w, XmNaccelerator, "Ctrl<Key>q", NULL);

    m = menu(menubar, "Edit", 'E');
    entry(m, "Undo", 'U', "Ctrl+Z", send_keys, "Control_L z");
    line(m);
    entry(m, "Cut", 't', "Ctrl+X", send_keys, "Control_L x");
    entry(m, "Copy", 'C', "Ctrl+C", send_keys, "Control_L c");
    entry(m, "Paste", 'P', "Ctrl+V", paste, NULL);
    entry(m, "Select All", 'A', "Ctrl+A", send_keys, "Control_L a");
    line(m);
    entry(m, "Find...", 'F', "Ctrl+F", send_keys, "Control_L f");

    m = menu(menubar, "View", 'V');
    entry(m, "Reload", 'R', "Ctrl+R", send_keys, "Control_L r");
    line(m);
    entry(m, "Zoom In", 'I', "Ctrl+=", send_keys, "Control_L equal");
    entry(m, "Zoom Out", 'O', "Ctrl+-", send_keys, "Control_L minus");
    entry(m, "Normal Size", 'N', "Ctrl+0", send_keys, "Control_L 0");
    line(m);
    s = text_of("Status Bar");
    w = XtVaCreateManagedWidget("entry", xmToggleButtonWidgetClass, m, XmNlabelString, s,
                                XmNmnemonic, (KeySym)'S', XmNindicatorType, XmN_OF_MANY,
                                XmNvisibleWhenOff, True, XmNset, wants_bar(), NULL);
    XmStringFree(s);
    XtAddCallback(w, XmNvalueChangedCallback, bar_chosen, NULL);

    m = menu(menubar, "Go", 'G');
    entry(m, "Back", 'B', "Alt+Left", send_keys, "Alt_L Left");
    entry(m, "Forward", 'F', "Alt+Right", send_keys, "Alt_L Right");
    entry(m, "Home", 'H', "Alt+Home", send_keys, "Alt_L Home");

    m = menu(menubar, "Options", 'O');
    entry(m, "Browser Settings...", 'S', "", open_settings, NULL);
    s = text_of("Memory Warning");
    w = XtVaCreateManagedWidget("entry", xmToggleButtonWidgetClass, m, XmNlabelString, s,
                                XmNmnemonic, (KeySym)'M', XmNindicatorType, XmN_OF_MANY,
                                XmNvisibleWhenOff, True, XmNset, wants_warning(), NULL);
    XmStringFree(s);
    XtAddCallback(w, XmNvalueChangedCallback, warning_chosen, NULL);

    m = menu(menubar, "Help", 'H');
    entry(m, "Keys & Shortcuts", 'K', "", show_keys, NULL);
    entry(m, "Product Information", 'P', "", show_product, NULL);

    XtVaSetValues(menubar, XmNtopAttachment, XmATTACH_FORM, XmNleftAttachment, XmATTACH_FORM,
                  XmNrightAttachment, XmATTACH_FORM, NULL);
    XtManageChild(menubar);
    return menubar;
}

/* ---- the window ---- */

static void build_gauge(Widget inner)
{
    XGCValues v;
    XColor red, exact;
    Pixel ground;
    Widget frame;

    XtVaSetValues(field[MEMORY], XmNtopAttachment, XmATTACH_FORM, XmNbottomAttachment, XmATTACH_FORM,
                  XmNleftAttachment, XmATTACH_FORM, NULL);
    frame = XtVaCreateManagedWidget("frame", xmFrameWidgetClass, inner, XmNshadowType, XmSHADOW_IN,
        XmNshadowThickness, 1, XmNtopAttachment, XmATTACH_FORM, XmNtopOffset, 3,
        XmNbottomAttachment, XmATTACH_FORM, XmNbottomOffset, 3, XmNleftAttachment, XmATTACH_WIDGET,
        XmNleftWidget, field[MEMORY], XmNrightAttachment, XmATTACH_FORM, XmNrightOffset, 4, NULL);
    gauge = XtVaCreateManagedWidget("gauge", xmDrawingAreaWidgetClass, frame, XmNwidth, 50, XmNheight, 6,
        XmNmarginWidth, 0, XmNmarginHeight, 0, XmNresizePolicy, XmRESIZE_NONE, NULL);
    XtAddCallback(gauge, XmNexposeCallback, draw_gauge, NULL);
    /* The colour of the text, so it shows in every scheme. */
    XtVaGetValues(field[MEMORY], XmNforeground, &v.foreground, XmNbackground, &ground, NULL);
    /* A scheme gives a drawing area the colour of a canvas. */
    XtVaSetValues(gauge, XmNbackground, ground, NULL);
    gauge_gc = XtGetGC(gauge, GCForeground, &v);
    if (XAllocNamedColor(dpy, DefaultColormapOfScreen(XtScreen(top)), "red", &red, &exact)
        && red.pixel != ground)
        v.foreground = red.pixel;
    gauge_high_gc = XtGetGC(gauge, GCForeground, &v);
    show_field(MEMORY, "Memory");
}

static void build(void)
{
    /* Each field is as wide as the widest text it should hold. */
    static const char *const widest[FIELDS] = {
        NULL, NULL, "Memory 100%", "000 updates/s", "000.0 MB/s", "Exact", "0000 x 0000, 00-bit"
    };
    Widget menubar, frame, inner, right = NULL;
    XmString s;
    Dimension width;
    char browser[LINE];
    /* A picture that doesn't fit gets scrollbars. */
    int i, room_w = WidthOfScreen(XtScreen(top)) - 16, room_h = HeightOfScreen(XtScreen(top)) - 112;

    /* A long name is cut, so that the other fields keep their room. */
    sprintf(browser, RENDERER " @ %.40s", host);
    form = XtVaCreateWidget("form", xmFormWidgetClass, top, NULL);
    menubar = build_menus();

    bar = XtVaCreateManagedWidget("bar", xmFormWidgetClass, form, XmNmarginHeight, 1,
        XmNleftAttachment, XmATTACH_FORM, XmNrightAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM, NULL);
    for (i = FIELDS - 1; i >= 0; i--) {
        frame = XtVaCreateManagedWidget("frame", xmFrameWidgetClass, bar,
            XmNshadowType, XmSHADOW_IN, XmNtopAttachment, XmATTACH_FORM,
            XmNbottomAttachment, XmATTACH_FORM, XmNrightOffset, 2,
            XmNrightAttachment, right ? XmATTACH_WIDGET : XmATTACH_FORM, NULL);
        if (right)
            XtVaSetValues(frame, XmNrightWidget, right, NULL);
        s = text_of(i == BROWSER ? browser : widest[i] ? widest[i] : " ");
        inner = frame;
        if (i == MEMORY)
            inner = XtVaCreateManagedWidget("memory", xmFormWidgetClass, frame, NULL);
        field[i] = XtVaCreateManagedWidget("field", xmLabelWidgetClass, inner, XmNlabelString, s,
            XmNalignment, i == STATE ? XmALIGNMENT_BEGINNING : XmALIGNMENT_CENTER, NULL);
        XmStringFree(s);
        /* The scheme beats a resource here, so set the font in code. */
        XtVaSetValues(field[i], XtVaTypedArg, XmNfontList, XmRString,
                      "SGI_DYNAMIC SmallPlainLabelFont", 32, NULL);
        XtVaGetValues(field[i], XmNwidth, &width, NULL);
        XtVaSetValues(field[i], XmNrecomputeSize, False, XmNwidth, width, NULL);
        if (i == STATE)
            XtVaSetValues(frame, XmNleftAttachment, XmATTACH_FORM, XmNleftOffset, 2, NULL);
        else if (i == MEMORY)
            build_gauge(inner);
        else if (i != BROWSER)          /* that one never changes */
            show_field(i, " ");
        right = frame;
    }

    scroll = XtVaCreateManagedWidget("scroll", xmScrolledWindowWidgetClass, form,
        XmNscrollingPolicy, XmAUTOMATIC, XmNscrollBarDisplayPolicy, XmAS_NEEDED,
        XmNshadowThickness, 0, XmNspacing, 0,
        XmNscrolledWindowMarginWidth, 0, XmNscrolledWindowMarginHeight, 0,
        XmNwidth, picture_w < room_w ? picture_w : room_w,
        XmNheight, picture_h < room_h ? picture_h : room_h,
        XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, menubar,
        XmNleftAttachment, XmATTACH_FORM, XmNrightAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_WIDGET, XmNbottomWidget, bar, NULL);
    area = XtVaCreateManagedWidget("area", xmDrawingAreaWidgetClass, scroll,
        XmNwidth, picture_w, XmNheight, picture_h, XmNmarginWidth, 0, XmNmarginHeight, 0,
        XmNresizePolicy, XmRESIZE_NONE, NULL);
    XtAddEventHandler(scroll, StructureNotifyMask, False, space_changed, NULL);
    XtAddEventHandler(area, SubstructureNotifyMask, False, area_event, NULL);
    XtAddEventHandler(top, EnterWindowMask | FocusChangeMask, False, entered, NULL);
    XtInsertEventHandler(area, KeyPressMask | KeyReleaseMask, False, pass_key, NULL, XtListHead);
    XtManageChild(form);
    if (!wants_bar()) {
        XtVaSetValues(scroll, XmNbottomAttachment, XmATTACH_FORM, NULL);
        XtUnmanageChild(bar);
    }
}

int window_main(int argc, char **argv)
{
    struct passwd *pw;
    char *h = getenv("HOME");
    XEvent event;

    if (!h && (pw = getpwuid(getuid())))
        h = pw->pw_dir;
    if (!h || strlen(h) + strlen(CONFIG) + 2 > sizeof path) {
        fprintf(stderr, "bttf: Cannot find your home folder.\n");
        return 1;
    }
    sprintf(path, "%s/%s", h, CONFIG);

    top = XtVaAppInitialize(&app, "BttfClient", NULL, 0, &argc, argv, fallbacks,
                            XmNdeleteResponse, XmDO_NOTHING, NULL);
    if (argc < 5 || argc > 6 || sscanf(argv[3], "%dx%d", &picture_w, &picture_h) != 2
        || picture_w < 100 || picture_h < 100 || picture_w > 8192 || picture_h > 8192) {
        fprintf(stderr, "bttf: The window got a bad size.\n");
        return 1;
    }
    launcher = argv[1];
    host = argv[2];
    size = argv[3];
    if (argc == 6)
        version = argv[5];
    dpy = XtDisplay(top);
    XSetErrorHandler(ignore);
    XtVaSetValues(top, XmNgeometry, argv[4], NULL);
    set_title("BTTF");
    XmAddWMProtocolCallback(top, XmInternAtom(dpy, "WM_DELETE_WINDOW", False), leave, NULL);
    read_limit();
    build();
    XtRealizeWidget(top);
    limit_size();
    find_pointer();
    watch_settings(NULL, NULL);
    start();
    for (;;) {
        XtAppNextEvent(app, &event);
        if (viewer != None && event.type == PropertyNotify && event.xproperty.window == viewer) {
            if (event.xproperty.atom == XA_WM_NAME)
                read_title();
            else if (event.xproperty.atom == XmInternAtom(dpy, "_BTTF_SIZE", False))
                read_size();
            else if (event.xproperty.atom == XmInternAtom(dpy, "_BTTF_MEMORY", False))
                read_memory();
            else if (event.xproperty.atom == XmInternAtom(dpy, "_BTTF_STATUS", False))
                read_status();
        } else
            XtDispatchEvent(&event);
    }
}
