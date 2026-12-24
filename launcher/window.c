/* SPDX-License-Identifier: GPL-2.0-or-later
   Copyright (C) 2026 littlejackal */
/*
 * The window around the browser's picture, with a menu bar and a status bar.
 * bttf-client.c calls window_main(CLIENT, HOST, WIDTHxHEIGHT, +X+Y).
 *
 * It runs "CLIENT -into WINDOW WIDTHxHEIGHT", and the VNC viewer then puts
 * its own window inside ours and draws there by itself, so nothing here slows
 * the picture down. From the viewer's window we read the page's title and, about
 * once a second, the property _BTTF_STATUS (see viewer/frame.patch). Menu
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

#define CONFIG ".bttf-client"
#define LINE 512                /* the launcher's limit for a line */
#define PATHLEN 1024

static XtAppContext app;
static Display *dpy;
static Widget top, form, scroll, area, bar;
static Window viewer = None;    /* the viewer's window, once it is inside ours */
static char *launcher, *host, *size;
static int picture_w, picture_h;
static char path[PATHLEN];      /* the settings file */

static pid_t child = 0;
static int from_child = -1;     /* what the launcher and the viewer print */
static XtInputId input;
static char said[LINE];         /* the launcher's last message */
static int leaving = 0;

/* The fields of the status bar. */
enum { STATE, BROWSER, UPDATES, RATE, METHOD, SIZE, FIELDS };
#define RENDERER "Chromium"             /* the only one so far, and how it ends its titles */
static Widget field[FIELDS];
static char shown[FIELDS][LINE];
static XtIntervalId quiet = 0;

/* These make it look like SGI's own windows, with the user's colour scheme. */
static String fallbacks[] = {
    "*sgiMode: True",
    "*useSchemes: all",
    "*schemeFileList: SgiSpec",
    "*paletteFileList: BaseColorPalette, FontPalette",
    "*dragReceiverProtocolStyle: DRAG_NONE",
    NULL
};

/* ---- the status bar's line in the settings file ---- */

static int is_ours(const char *line)
{
    return !strncmp(line, "StatusBar:", 10);
}

static int wants_bar(void)
{
    char line[LINE], word[LINE];
    int yes = 1;
    FILE *f = fopen(path, "r");

    if (!f)
        return 1;
    while (fgets(line, sizeof line, f))
        if (is_ours(line))
            yes = !(sscanf(line + 10, "%s", word) == 1 && !strcmp(word, "no"));
    fclose(f);
    return yes;
}

/* Keep every other line. Return 0 if the file could not be written. */
static int save_bar(int yes)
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
        if (!is_ours(line)) {
            fputs(line, out);
            if (!strchr(line, '\n') && feof(in))
                putc('\n', out);
        }
    if (!yes)
        fputs("StatusBar: no\n", out);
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

static void quit(Widget w, XtPointer data, XtPointer call)
{
    if (child > 0) {
        kill(-child, SIGTERM);
        kill(-child, SIGKILL);  /* a viewer that hangs doesn't hear the first */
    }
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
    if (leaving || (WIFEXITED(status) && !WEXITSTATUS(status)))
        exit(0);
    show_field(STATE, "Not connected");
    show_field(UPDATES, "");
    show_field(RATE, "");
    show_field(METHOD, "");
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
        if (!strncmp(line, "bttf-client: ", 13))
            strcpy(said, line + 13);
    }
}

static void start(void)
{
    char window[40], text[LINE];
    int ends[2];

    said[0] = 0;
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
        sprintf(text, "%d x %d, %d-bit", w, h, depth);
        show_field(SIZE, text);
        /* It says nothing while the picture stands still. */
        if (quiet)
            XtRemoveTimeOut(quiet);
        quiet = XtAppAddTimeOut(app, 2200, no_updates, NULL);
    }
    XFree(data);
}

/* The viewer has put its window into ours. */
static void adopt(Window w)
{
    XWindowAttributes a;
    Dimension width, height;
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
    XtVaGetValues(area, XmNwidth, &width, XmNheight, &height, NULL);
    XMoveResizeWindow(dpy, viewer, 0, 0, width, height);
    show_field(STATE, "");              /* the server isn't where the page comes from */
    read_title();
    read_status();
}

static void area_event(Widget w, XtPointer data, XEvent *event, Boolean *more)
{
    if (event->type == ReparentNotify && event->xreparent.parent == XtWindow(area))
        adopt(event->xreparent.window);
    else if (event->type == DestroyNotify && event->xdestroywindow.window == viewer)
        viewer = None;
}

static void area_resized(Widget w, XtPointer data, XtPointer call)
{
    Dimension width, height;

    XtVaGetValues(area, XmNwidth, &width, XmNheight, &height, NULL);
    if (viewer != None)
        XResizeWindow(dpy, viewer, width, height);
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
    *more = False;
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

/* ---- menus ---- */

static void limit_size(void)
{
    Dimension width, height, aw, ah;

    XtVaGetValues(top, XmNwidth, &width, XmNheight, &height, NULL);
    XtVaGetValues(scroll, XmNwidth, &aw, XmNheight, &ah, NULL);
    /* No larger than the picture, and never too small for the menus. */
    XtVaSetValues(top, XmNmaxWidth, width - aw + picture_w, XmNmaxHeight, height - ah + picture_h,
                  XmNminWidth, 320, XmNminHeight, height - ah + 100, NULL);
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
    if (!save_bar(yes))
        information("BTTF : Information", "The status bar's setting could not be saved.");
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
    char text[LINE + 300];

    sprintf(text, "BTTF: Chromium for IRIX\n\n"
            "The browser runs on %.300s.\n"
            "This window shows its picture with a VNC viewer based on TightVNC.", host);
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
    entry(m, "Paste", 'P', "Ctrl+V", send_keys, "Control_L v");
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

    m = menu(menubar, "Help", 'H');
    entry(m, "Keys & Shortcuts", 'K', "", show_keys, NULL);
    entry(m, "Product Information", 'P', "", show_product, NULL);

    XtVaSetValues(menubar, XmNtopAttachment, XmATTACH_FORM, XmNleftAttachment, XmATTACH_FORM,
                  XmNrightAttachment, XmATTACH_FORM, NULL);
    XtManageChild(menubar);
    return menubar;
}

/* ---- the window ---- */

static void build(void)
{
    /* Each field is as wide as the widest text it should hold. */
    static const char *const widest[FIELDS] = {
        NULL, NULL, "000 updates/s", "000.0 MB/s", "Exact", "0000 x 0000, 00-bit"
    };
    Widget menubar, frame, right = NULL;
    XmString s;
    Dimension width;
    char browser[LINE];
    /* A picture that doesn't fit gets scrollbars. */
    int i, most_w = WidthOfScreen(XtScreen(top)) - 16, most_h = HeightOfScreen(XtScreen(top)) - 112;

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
        field[i] = XtVaCreateManagedWidget("field", xmLabelWidgetClass, frame, XmNlabelString, s,
            XmNalignment, i == STATE ? XmALIGNMENT_BEGINNING : XmALIGNMENT_CENTER, NULL);
        XmStringFree(s);
        /* The scheme beats a resource here, so set the font in code. */
        XtVaSetValues(field[i], XtVaTypedArg, XmNfontList, XmRString,
                      "SGI_DYNAMIC SmallPlainLabelFont", 32, NULL);
        XtVaGetValues(field[i], XmNwidth, &width, NULL);
        XtVaSetValues(field[i], XmNrecomputeSize, False, XmNwidth, width, NULL);
        if (i == STATE)
            XtVaSetValues(frame, XmNleftAttachment, XmATTACH_FORM, XmNleftOffset, 2, NULL);
        else if (i != BROWSER)          /* that one never changes */
            show_field(i, " ");
        right = frame;
    }

    scroll = XtVaCreateManagedWidget("scroll", xmScrolledWindowWidgetClass, form,
        XmNscrollingPolicy, XmAUTOMATIC, XmNscrollBarDisplayPolicy, XmAS_NEEDED,
        XmNshadowThickness, 0, XmNspacing, 0,
        XmNscrolledWindowMarginWidth, 0, XmNscrolledWindowMarginHeight, 0,
        XmNwidth, picture_w < most_w ? picture_w : most_w,
        XmNheight, picture_h < most_h ? picture_h : most_h,
        XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, menubar,
        XmNleftAttachment, XmATTACH_FORM, XmNrightAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_WIDGET, XmNbottomWidget, bar, NULL);
    area = XtVaCreateManagedWidget("area", xmDrawingAreaWidgetClass, scroll,
        XmNwidth, picture_w, XmNheight, picture_h, XmNmarginWidth, 0, XmNmarginHeight, 0,
        XmNresizePolicy, XmRESIZE_NONE, NULL);
    XtAddCallback(area, XmNresizeCallback, area_resized, NULL);
    XtAddEventHandler(area, SubstructureNotifyMask, False, area_event, NULL);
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
        fprintf(stderr, "bttf-client: Cannot find your home folder.\n");
        return 1;
    }
    sprintf(path, "%s/%s", h, CONFIG);

    top = XtVaAppInitialize(&app, "BttfClient", NULL, 0, &argc, argv, fallbacks,
                            XmNdeleteResponse, XmDO_NOTHING, NULL);
    if (argc != 5 || sscanf(argv[3], "%dx%d", &picture_w, &picture_h) != 2
        || picture_w < 100 || picture_h < 100 || picture_w > 8192 || picture_h > 8192) {
        fprintf(stderr, "bttf-client: The window got a bad size.\n");
        return 1;
    }
    launcher = argv[1];
    host = argv[2];
    size = argv[3];
    dpy = XtDisplay(top);
    XSetErrorHandler(ignore);
    XtVaSetValues(top, XmNgeometry, argv[4], NULL);
    set_title("BTTF");
    XmAddWMProtocolCallback(top, XmInternAtom(dpy, "WM_DELETE_WINDOW", False), leave, NULL);
    build();
    XtRealizeWidget(top);
    limit_size();
    start();
    for (;;) {
        XtAppNextEvent(app, &event);
        if (viewer != None && event.type == PropertyNotify && event.xproperty.window == viewer) {
            if (event.xproperty.atom == XA_WM_NAME)
                read_title();
            else
                read_status();
        } else
            XtDispatchEvent(&event);
    }
}
