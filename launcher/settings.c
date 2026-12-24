/* SPDX-License-Identifier: GPL-2.0-or-later
   Copyright (C) 2026 littlejackal */
/*
 * The settings window of bttf-client. bttf-client.c calls settings_main().
 *
 * It edits ~/.bttf-client, the client's own file, one line at a time,
 * and keeps lines that it does not know. Like SGI's own windows under
 * Desktop > Customize, it saves each change at once, so there is no OK button.
 * The client reads the file when it opens the browser.
 *
 * The key only shows while Show is on. Otherwise MASK stands for a saved key,
 * whatever its length, and a new one shows as stars.
 *
 * Plain C89 and Motif 1.2, which is what IRIX 5.3 has. To add a setting, give
 * it a name in "names", a factory value, and a row in build().
 */
#include <sys/types.h>
#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <X11/Intrinsic.h>
#include <X11/Shell.h>
#include <X11/StringDefs.h>
#include <Xm/Xm.h>
#include <Xm/AtomMgr.h>
#include <Xm/DrawingA.h>
#include <Xm/Form.h>
#include <Xm/Label.h>
#include <Xm/MessageB.h>
#include <Xm/MwmUtil.h>
#include <Xm/Protocols.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/TextF.h>
#include <Xm/ToggleB.h>

#define CONFIG ".bttf-client"
#define DEFAULT_PORT "5902"
#define LINE 512                /* the client's limit for a line */
#define VALUE 256
#define PATHLEN 1024

/* The lines of the file that this window edits. */
enum { HOST, PORT, KEY, SIZE, COLOURS, VIEWER, SETTINGS };
static const char *const names[SETTINGS] = { "Host", "Port", "Key", "Size", "Colours", "Viewer" };

static char now[SETTINGS][VALUE];       /* "" means that the file has no such line */
static char before[SETTINGS][VALUE];    /* as they were when the window opened */
static char path[PATHLEN];

static const char *const sizes[] = {
    "800x600", "1024x768", "1152x864", "1280x960", "1280x1024", "1600x1200", "1920x1080", NULL
};
#define MAX_SIZES 10

static XtAppContext app;
static Widget top, address, port, key, key_state, message;
static Widget size_menu, size_auto, size_item[MAX_SIZES];
static char size_value[MAX_SIZES][VALUE];
static int size_count;
static Widget desktop_colours, own_colours, jpeg;
static Widget show_typed;
#define MASK "***-***-***"
static int replacing;                   /* the first letters typed over MASK are on their way */
static char typed[VALUE];               /* the key that is being typed, which its field may show as stars */
static const char *problem = "";        /* what is wrong with a field, if anything */
static int loading;                     /* we are changing a field, not the user */

#define HINT "Changes apply the next time you open the browser."
static const char *hint = HINT;         /* the bottom line, when there is nothing else to say */

/* These make it look like SGI's own windows, with the user's colour scheme. */
static String fallbacks[] = {
    "*sgiMode: True",
    "*useSchemes: all",
    "*schemeFileList: SgiSpec",
    "*paletteFileList: BaseColorPalette, FontPalette",
    "*keyboardFocusPolicy: explicit",
    "*title: Browser Settings",
    "*iconName: BTTF",
    "*XmToggleButton.highlightThickness: 1",
    "*dragReceiverProtocolStyle: DRAG_NONE",
    NULL
};

/* ---- the file ---- */

static int blank(int c)
{
    return c == ' ' || (c >= '\t' && c <= '\r');
}

static void trim(char *s)
{
    char *from = s, *end = s + strlen(s);

    while (blank(*from))
        from++;
    while (end > from && blank(end[-1]))
        end--;
    memmove(s, from, end - from);
    s[end - from] = 0;
}

/* Which setting a line holds, or -1. */
static int setting_of(const char *line)
{
    int i, n;

    for (i = 0; i < SETTINGS; i++) {
        n = strlen(names[i]);
        if (!strncmp(line, names[i], n) && line[n] == ':')
            return i;
    }
    return -1;
}

static void load(void)
{
    char line[LINE], *v;
    struct stat st;
    FILE *f = fopen(path, "r");
    int i, exposed = 0;

    if (!f)
        return;
    /* The client refuses a file that others can read. */
    if (!fstat(fileno(f), &st) && st.st_uid == getuid() && (st.st_mode & 077)
        && !chmod(path, 0600))
        exposed = 1;
    while (fgets(line, sizeof line, f)) {
        if ((i = setting_of(line)) < 0)
            continue;
        v = line + strlen(names[i]) + 1;
        trim(v);
        strncpy(now[i], v, VALUE - 1);
    }
    fclose(f);
    if (exposed && now[KEY][0])
        hint = "Other users could read the key until now. It's safer to make a new one.";
}

/*
 * Replace one line of the file, or remove it if the value is "". The file is
 * read again each time, so a change made elsewhere meanwhile is kept.
 */
static int write_line(int which, const char *value)
{
    char fresh[PATHLEN + 32], line[LINE];
    FILE *in, *out;
    int fd, done = 0, bad, why;

    /* Another window, or "bttf-client -setup", may be saving too. */
    sprintf(fresh, "%s.%ld", path, (long)getpid());
    unlink(fresh);
    fd = open(fresh, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0)
        return 0;
    if (!(out = fdopen(fd, "w"))) {
        close(fd);
        return 0;
    }
    if ((in = fopen(path, "r"))) {
        while (fgets(line, sizeof line, in)) {
            if (setting_of(line) != which) {
                fputs(line, out);
                if (!strchr(line, '\n') && feof(in))
                    putc('\n', out);
            } else if (value[0] && !done++)
                fprintf(out, "%s: %s\n", names[which], value);
        }
        bad = ferror(in);
        fclose(in);
    } else
        bad = errno != ENOENT;
    if (value[0] && !done)
        fprintf(out, "%s: %s\n", names[which], value);
    /* On the disk before the rename, or a power cut could leave an empty file. */
    bad |= ferror(out) || fflush(out) || fsync(fileno(out)) < 0;
    bad |= fclose(out) != 0;
    if (bad || rename(fresh, path) < 0) {
        why = errno;
        unlink(fresh);
        errno = why;
        return 0;
    }
    return 1;
}

/* ---- small Motif helpers ---- */

static void set_label(Widget w, const char *text)
{
    XmString s = XmStringCreateLtoR((char *)text, XmFONTLIST_DEFAULT_TAG);

    XtVaSetValues(w, XmNlabelString, s, NULL);
    XmStringFree(s);
}

/* Labels are bold unless told otherwise here: the scheme beats a resource. */
static void set_font(Widget w, const char *font)
{
    XtVaSetValues(w, XtVaTypedArg, XmNfontList, XmRString, font, strlen(font) + 1, NULL);
}

static void say(const char *text)
{
    set_label(message, text[0] ? text : problem[0] ? problem : hint);
}

static void set_field(Widget w, const char *text)
{
    loading = 1;
    XmTextFieldSetString(w, (char *)text);
    loading = 0;
}

static void dialog(unsigned char type, const char *title, const char *text)
{
    static Widget box;
    XmString s = XmStringCreateLtoR((char *)text, XmFONTLIST_DEFAULT_TAG);

    if (!box) {
        box = XmCreateMessageDialog(top, "dialog", NULL, 0);
        XtUnmanageChild(XmMessageBoxGetChild(box, XmDIALOG_CANCEL_BUTTON));
        XtUnmanageChild(XmMessageBoxGetChild(box, XmDIALOG_HELP_BUTTON));
    }
    XtVaSetValues(XtParent(box), XmNtitle, title, NULL);
    XtVaSetValues(box, XmNdialogType, type, XmNmessageString, s, NULL);
    XmStringFree(s);
    XtManageChild(box);
}

static void show(void);

/* Save one setting. Return 0, with a message, if that fails. */
static int change(int which, const char *value)
{
    char text[PATHLEN + 100];

    if (!strcmp(now[which], value))
        return 1;
    if (!write_line(which, value)) {
        sprintf(text, "Cannot save the settings in\n%s\n%s", path, strerror(errno));
        dialog(XmDIALOG_ERROR, "Browser Settings", text);
        return 0;
    }
    strcpy(now[which], value);
    return 1;
}

/* ---- the fields ---- */

static void show_key_state(void)
{
    set_label(key_state, now[KEY][0] ? "Saved" : "Not set");
}

/* Forget what was typed. The saved key takes its place, or MASK without Show. */
static void refresh_key(int shown)
{
    memset(typed, 0, sizeof typed);
    if (now[KEY][0])
        strcpy(typed, shown ? now[KEY] : MASK);
    set_field(key, typed);
}

/* Save what was typed into the three fields. Return 0 if one is wrong. */
static int save_fields(void)
{
    char text[VALUE], *s;
    int i, digits, saved = 1;

    problem = "";

    s = XmTextFieldGetString(address);
    strncpy(text, s, VALUE - 1);
    text[VALUE - 1] = 0;
    XtFree(s);
    trim(text);
    for (i = 0; text[i]; i++)
        if (!strchr("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-_", text[i]))
            break;
    if (text[i] || text[0] == '-' || i > 250)
        problem = "The address is a machine's name or number, such as 192.0.2.10.";
    else if (text[0])
        saved &= change(HOST, text);
    else if (now[HOST][0])
        problem = "The address is empty. The old one is still saved.";

    s = XmTextFieldGetString(port);
    strncpy(text, s, VALUE - 1);
    text[VALUE - 1] = 0;
    XtFree(s);
    trim(text);
    digits = strspn(text, "0123456789");
    if (!digits || text[digits] || digits > 5 || atoi(text) < 2 || atoi(text) > 65535)
        problem = "The port is a number from 2 to 65535, usually " DEFAULT_PORT ".";
    else if (strcmp(text, now[PORT][0] ? now[PORT] : DEFAULT_PORT))
        saved &= change(PORT, text);

    strcpy(text, typed);
    trim(text);
    /* A line break would add lines of its own to the file, behind the stars. */
    for (i = 0; text[i] >= ' ' && text[i] <= '~'; i++)
        ;
    if (text[i])
        problem = "That key has a line break or an odd character, so it was not saved.";
    else if (!text[0] || !strcmp(text, MASK) || !strcmp(text, now[KEY]))
        refresh_key(XmToggleButtonGetState(show_typed));
    else if (strchr(text, '*'))         /* most likely some of MASK, by mistake */
        problem = "A key can't have a * in it, so it was not saved.";
    else {
        if (!change(KEY, text))
            saved = 0;
        else {
            refresh_key(XmToggleButtonGetState(show_typed));
            hint = HINT;
        }
        show_key_state();
    }
    memset(text, 0, sizeof text);
    if (!saved)
        problem = "The settings could not be saved.";
    say("");
    return !problem[0];
}

static void field_done(Widget w, XtPointer data, XtPointer call)
{
    save_fields();
}

/* Put what is typed so far in the field, as stars unless Show is on. */
static void redraw_key(XtPointer data, XtIntervalId *id)
{
    char text[VALUE];

    replacing = 0;
    strcpy(text, typed);
    if (!XmToggleButtonGetState(show_typed))
        memset(text, '*', strlen(text));
    set_field(key, text);
    XmTextFieldSetInsertionPosition(key, strlen(text));
    memset(text, 0, sizeof text);
}

/* Keep the key in "typed" and let the field show stars, unless Show is on. */
static void hide_key(Widget w, XtPointer data, XtPointer call)
{
    XmTextVerifyCallbackStruct *v = (XmTextVerifyCallbackStruct *)call;
    int length = strlen(typed), added, i;

    if (loading || v->reason != XmCR_MODIFYING_TEXT_VALUE)
        return;
    added = v->text && v->text->ptr ? v->text->length : 0;
    /* A change to MASK replaces all of it. The field can't be set from in here. */
    if (replacing || (now[KEY][0] && !strcmp(typed, MASK))) {
        v->doit = False;
        if (!replacing) {
            typed[0] = 0;
            replacing = 1;
            XtAppAddTimeOut(XtWidgetToApplicationContext(w), 0, redraw_key, NULL);
        }
        length = strlen(typed);
        if (length + added < VALUE) {
            memcpy(typed + length, v->text ? v->text->ptr : "", added);
            typed[length + added] = 0;
        }
        return;
    }
    if (v->startPos < 0 || v->endPos > length || v->startPos > v->endPos
        || length - (v->endPos - v->startPos) + added >= VALUE) {
        v->doit = False;
        return;
    }
    memmove(typed + v->startPos + added, typed + v->endPos, length - v->endPos + 1);
    for (i = 0; i < added; i++) {
        typed[v->startPos + i] = v->text->ptr[i];
        if (!XmToggleButtonGetState(show_typed))
            v->text->ptr[i] = '*';
    }
}

/* Show the saved key, or what is typed so far. Or hide it again. */
static void show_chosen(Widget w, XtPointer data, XtPointer call)
{
    char text[VALUE];
    XmTextPosition at = XmTextFieldGetInsertionPosition(key);

    if (!typed[0] || !strcmp(typed, MASK) || !strcmp(typed, now[KEY])) {
        refresh_key(((XmToggleButtonCallbackStruct *)call)->set);
        return;
    }
    strcpy(text, typed);
    if (!((XmToggleButtonCallbackStruct *)call)->set)
        memset(text, '*', strlen(text));
    set_field(key, text);
    XmTextFieldSetInsertionPosition(key, at);
    memset(text, 0, sizeof text);
}

/* ---- the choices ---- */

static void size_chosen(Widget w, XtPointer data, XtPointer call)
{
    if (!change(SIZE, (char *)data))
        show();
}

static void colours_chosen(Widget w, XtPointer data, XtPointer call)
{
    if (((XmToggleButtonCallbackStruct *)call)->set
        && !change(COLOURS, w == own_colours ? "no" : ""))
        show();
}

static void jpeg_chosen(Widget w, XtPointer data, XtPointer call)
{
    if (!change(VIEWER, ((XmToggleButtonCallbackStruct *)call)->set ? "" : "-exact"))
        show();
}

static void add_size(const char *value)
{
    char label[VALUE + 8], *x;
    XmString s;
    Widget menu;

    if (size_count == MAX_SIZES)
        return;
    strcpy(size_value[size_count], value);
    strcpy(label, value);
    if ((x = strchr(label, 'x')))
        sprintf(x, " x %s", strchr(value, 'x') + 1);
    s = XmStringCreateSimple(label);
    XtVaGetValues(size_menu, XmNsubMenuId, &menu, NULL);
    size_item[size_count] = XtVaCreateManagedWidget("size", xmPushButtonWidgetClass, menu,
                                                    XmNlabelString, s, NULL);
    XmStringFree(s);
    XtAddCallback(size_item[size_count], XmNactivateCallback, size_chosen, size_value[size_count]);
    size_count++;
}

/* Make the window show what is in "now". */
static void show(void)
{
    Widget item = size_auto;
    int i, own = !strcmp(now[COLOURS], "no");

    set_field(address, now[HOST]);
    set_field(port, now[PORT][0] ? now[PORT] : DEFAULT_PORT);
    refresh_key(XmToggleButtonGetState(show_typed));
    show_key_state();
    if (now[SIZE][0]) {
        for (i = 0; i < size_count && strcmp(size_value[i], now[SIZE]); i++)
            ;
        if (i == size_count)
            add_size(now[SIZE]);        /* one typed into the file by hand */
        if (i < size_count)
            item = size_item[i];
    }
    XtVaSetValues(size_menu, XmNmenuHistory, item, NULL);
    XmToggleButtonSetState(desktop_colours, !own, False);
    XmToggleButtonSetState(own_colours, own, False);
    XmToggleButtonSetState(jpeg, strcmp(now[VIEWER], "-exact") != 0, False);
    problem = "";
    say("");
}

/* ---- Close, Reset and Help ---- */

static void leave(Widget w, XtPointer data, XtPointer call)
{
    exit(0);
}

static void close_window(Widget w, XtPointer data, XtPointer call)
{
    static Widget box;
    char text[200];
    XmString s;

    if (save_fields())
        exit(0);
    if (!box) {
        box = XmCreateQuestionDialog(top, "unsaved", NULL, 0);
        XtVaSetValues(XtParent(box), XmNtitle, "Browser Settings", NULL);
        XtUnmanageChild(XmMessageBoxGetChild(box, XmDIALOG_HELP_BUTTON));
        XtAddCallback(box, XmNokCallback, leave, NULL);
    }
    sprintf(text, "%s\n\nClose anyway?", problem);
    s = XmStringCreateLtoR(text, XmFONTLIST_DEFAULT_TAG);
    XtVaSetValues(box, XmNmessageString, s, NULL);
    XmStringFree(s);
    XtManageChild(box);
}

static Widget factory;

static void reset_now(Widget w, XtPointer data, XtPointer call)
{
    int i, to_factory = XmToggleButtonGetState(factory);

    /* The file may have changed since: compare with what it holds now. */
    memset(now, 0, sizeof now);
    load();
    for (i = 0; i < SETTINGS; i++) {
        if (!to_factory)
            change(i, before[i]);
        else if (i != HOST && i != PORT && i != KEY)
            change(i, "");
    }
    show();
}

static Widget choice(Widget parent, const char *text)
{
    XmString s = XmStringCreateSimple((char *)text);
    Widget w = XtVaCreateManagedWidget("choice", xmToggleButtonWidgetClass, parent,
                                       XmNlabelString, s, XmNindicatorType, XmONE_OF_MANY, NULL);
    XmStringFree(s);
    return w;
}

static void ask_reset(Widget w, XtPointer data, XtPointer call)
{
    static Widget box, previous;
    Widget radio;
    XmString text, ok, cancel;
    Arg args[3];

    if (!box) {
        text = XmStringCreateSimple("Reset Browser Settings To:");
        ok = XmStringCreateSimple("OK");
        cancel = XmStringCreateSimple("Cancel");
        /* Motif makes these three only if they are here from the start. */
        XtSetArg(args[0], XmNmessageString, text);
        XtSetArg(args[1], XmNokLabelString, ok);
        XtSetArg(args[2], XmNcancelLabelString, cancel);
        box = XmCreateTemplateDialog(top, "reset", args, 3);
        XmStringFree(text);
        XmStringFree(ok);
        XmStringFree(cancel);
        XtVaSetValues(XtParent(box), XmNtitle, "Reset Browser Settings", NULL);
        radio = XmCreateRadioBox(box, "radio", NULL, 0);
        previous = choice(radio, "Previous Settings");
        factory = choice(radio, "Factory Settings (keeps the address and key)");
        XtManageChild(radio);
        XtAddCallback(box, XmNokCallback, reset_now, NULL);
    }
    XmToggleButtonSetState(previous, True, True);
    XtManageChild(box);
}

static void show_help(Widget w, XtPointer data, XtPointer call)
{
    dialog(XmDIALOG_INFORMATION, "Browser Settings Help",
        "These settings are for the browser that runs on another machine.\n"
        "Each change is saved at once and applies the next time you open the browser.\n"
        "\n"
        "Address and Port: where the server runs.\n"
        "\n"
        "Key: what the server shows when you start it. It is saved\n"
        "where only you can read it. Type a new one to replace it. Show lets you see the\n"
        "saved key, or the one that you are typing.\n"
        "\n"
        "Window Size: Automatic uses 1280 x 960, or less on a smaller screen.\n"
        "\n"
        "Colours: Same as Desktop sends your colour scheme and menu font. The font and\n"
        "the page scrollbars change only after you quit the browser from its own menu.\n"
        "\n"
        "Use JPEG for Moving Pictures: makes video and animation much faster. Text and\n"
        "still pictures are always exact.");
}

/* ---- the window ---- */

/* The line at the bottom explains whatever the mouse is on. */
static void explain(Widget w, XtPointer text, XEvent *event, Boolean *more)
{
    say(event->type == EnterNotify ? (char *)text : "");
}

static void help_for(Widget w, const char *text)
{
    XtAddEventHandler(w, EnterWindowMask | LeaveWindowMask, False, explain, (XtPointer)text);
}

static unsigned long colour(Display *d, const char *name, int light)
{
    XColor c, exact;

    /* A full 8-bit colour map has no room: use black or white. */
    if (XAllocNamedColor(d, DefaultColormap(d, DefaultScreen(d)), (char *)name, &c, &exact))
        return c.pixel;
    return light ? WhitePixel(d, DefaultScreen(d)) : BlackPixel(d, DefaultScreen(d));
}

/* Our own small picture: a browser window with a slider in front of it. */
static void draw_icon(Widget w, XtPointer data, XtPointer call)
{
    static XPoint shadow[] = { {14, 42}, {38, 30}, {47, 35}, {23, 47} };
    static XPoint page[] = { {7, 15}, {33, 2}, {33, 28}, {7, 41} };
    static XPoint bar[] = { {7, 15}, {33, 2}, {33, 8}, {7, 21} };
    static XPoint side[] = { {33, 2}, {37, 4}, {37, 30}, {33, 28} };
    static XPoint foot[] = { {7, 41}, {33, 28}, {37, 30}, {11, 43} };
    static XPoint knob[] = { {25, 31}, {31, 28}, {31, 37}, {25, 40} };
    static GC gc;
    static unsigned long dark, white, grey, blue, red;
    Display *d = XtDisplay(w);
    Window win = XtWindow(w);

    if (!gc) {
        gc = XCreateGC(d, win, 0, NULL);
        dark = colour(d, "gray25", 0);
        white = colour(d, "white", 1);
        grey = colour(d, "gray70", 1);
        blue = colour(d, "royal blue", 0);
        red = colour(d, "firebrick", 0);
    }
#define FILL(p, c) (XSetForeground(d, gc, c), \
                    XFillPolygon(d, win, gc, p, XtNumber(p), Convex, CoordModeOrigin))
    FILL(shadow, dark);
    FILL(foot, dark);
    FILL(side, grey);
    FILL(page, white);
    FILL(bar, blue);
    XSetForeground(d, gc, grey);
    XDrawLine(d, win, gc, 11, 24, 29, 15);
    XDrawLine(d, win, gc, 11, 29, 29, 20);
    XDrawLine(d, win, gc, 11, 34, 22, 28);
    XSetForeground(d, gc, dark);
    XDrawLine(d, win, gc, 16, 41, 44, 27);
    XDrawLine(d, win, gc, 16, 42, 44, 28);
    FILL(knob, red);
    XSetForeground(d, gc, BlackPixel(d, DefaultScreen(d)));
    XDrawLines(d, win, gc, page, XtNumber(page), CoordModeOrigin);
    XDrawLine(d, win, gc, 7, 41, 7, 15);
    XDrawLines(d, win, gc, knob, XtNumber(knob), CoordModeOrigin);
    XDrawLine(d, win, gc, 25, 40, 25, 31);
}

#define ROWS 8
static Widget captions[ROWS];
static int rows;

/* One row: a bold caption, and room for the control after it. */
static Widget row(Widget column, const char *text)
{
    Widget form = XtVaCreateManagedWidget("row", xmFormWidgetClass, column, NULL);
    XmString s = XmStringCreateSimple((char *)text);

    captions[rows] = XtVaCreateManagedWidget("caption", xmLabelWidgetClass, form,
        XmNlabelString, s, XmNalignment, XmALIGNMENT_END,
        XmNleftAttachment, XmATTACH_FORM, XmNtopAttachment, XmATTACH_FORM,
        XmNbottomAttachment, XmATTACH_FORM, NULL);
    XmStringFree(s);
    rows++;
    return form;
}

static void after(Widget w, Widget left)
{
    XtVaSetValues(w, XmNleftAttachment, XmATTACH_WIDGET, XmNleftWidget, left, XmNleftOffset, 10,
                  XmNtopAttachment, XmATTACH_FORM, XmNbottomAttachment, XmATTACH_FORM, NULL);
}

static Widget field(Widget form, int columns, int most)
{
    Widget w = XtVaCreateManagedWidget("field", xmTextFieldWidgetClass, form,
                                       XmNcolumns, columns, XmNmaxLength, most, NULL);
    after(w, captions[rows - 1]);
    XtAddCallback(w, XmNactivateCallback, field_done, NULL);
    XtAddCallback(w, XmNlosingFocusCallback, field_done, NULL);
    return w;
}

static Widget button(Widget parent, const char *text, XtCallbackProc run, const char *help)
{
    XmString s = XmStringCreateSimple((char *)text);
    Widget w = XtVaCreateManagedWidget("button", xmPushButtonWidgetClass, parent,
                                       XmNlabelString, s, NULL);
    XmStringFree(s);
    XtAddCallback(w, XmNactivateCallback, run, NULL);
    help_for(w, help);
    return w;
}

static void build(void)
{
    Widget form, head, icon, column, r, menu, radio, buttons;
    XmString s;
    Arg args[4];
    Dimension width, widest = 0;
    int i, n, w, h;

    form = XtVaCreateWidget("form", xmFormWidgetClass, top, NULL);

    head = XtVaCreateManagedWidget("head", xmFormWidgetClass, form,
        XmNtopAttachment, XmATTACH_FORM, XmNtopOffset, 8,
        XmNleftAttachment, XmATTACH_FORM, XmNleftOffset, 8, NULL);
    icon = XtVaCreateManagedWidget("icon", xmDrawingAreaWidgetClass, head,
        XmNwidth, 50, XmNheight, 50, XmNborderWidth, 1, XmNtraversalOn, False,
        XmNbackground, colour(XtDisplay(top), "steel blue", 1),
        XmNleftAttachment, XmATTACH_FORM, XmNtopAttachment, XmATTACH_FORM, NULL);
    XtAddCallback(icon, XmNexposeCallback, draw_icon, NULL);
    s = XmStringCreateSimple("Browser Settings");
    after(XtVaCreateManagedWidget("heading", xmLabelWidgetClass, head, XmNlabelString, s, NULL), icon);
    XmStringFree(s);

    column = XtVaCreateManagedWidget("column", xmRowColumnWidgetClass, form,
        XmNspacing, 6, XmNmarginWidth, 0,
        XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, head, XmNtopOffset, 10,
        XmNleftAttachment, XmATTACH_FORM, XmNleftOffset, 12,
        XmNrightAttachment, XmATTACH_FORM, XmNrightOffset, 12, NULL);

    r = row(column, "Address:");
    address = field(r, 24, 250);
    help_for(address, "The machine that runs the browser: its name or number.");
    r = row(column, "Port:");
    port = field(r, 6, 5);
    help_for(port, "The server's settings port, usually " DEFAULT_PORT ".");
    r = row(column, "Key:");
    key = field(r, 24, VALUE - 1);
    XtAddCallback(key, XmNmodifyVerifyCallback, hide_key, NULL);
    help_for(key, "Type a new key to replace the saved one.");
    key_state = XtVaCreateManagedWidget("key_state", xmLabelWidgetClass, r, NULL);
    set_font(key_state, "SGI_DYNAMIC PlainLabelFont");
    s = XmStringCreateSimple("Show");
    /* Without a place in the Tab order: leaving the field saves the key and empties it. */
    show_typed = XtVaCreateManagedWidget("show_typed", xmToggleButtonWidgetClass, r,
                                         XmNlabelString, s, XmNindicatorType, XmN_OF_MANY,
                                         XmNtraversalOn, False, NULL);
    XmStringFree(s);
    after(show_typed, key);
    XtAddCallback(show_typed, XmNvalueChangedCallback, show_chosen, NULL);
    help_for(show_typed, "Show the saved key, or the one that you are typing.");
    after(key_state, show_typed);

    r = row(column, "Window Size:");
    menu = XmCreatePulldownMenu(r, "sizes", NULL, 0);
    s = XmStringCreateSimple("Automatic");
    size_auto = XtVaCreateManagedWidget("size", xmPushButtonWidgetClass, menu, XmNlabelString, s, NULL);
    XmStringFree(s);
    XtAddCallback(size_auto, XmNactivateCallback, size_chosen, (XtPointer)"");
    n = 0;
    XtSetArg(args[n], XmNsubMenuId, menu); n++;
    XtSetArg(args[n], XmNmarginWidth, 0); n++;
    XtSetArg(args[n], XmNmarginHeight, 0); n++;
    size_menu = XmCreateOptionMenu(r, "size_menu", args, n);
    XtUnmanageChild(XmOptionLabelGadget(size_menu));
    after(size_menu, captions[rows - 1]);
    XtManageChild(size_menu);
    for (i = 0; sizes[i]; i++)
        if (sscanf(sizes[i], "%dx%d", &w, &h) == 2
            && w <= WidthOfScreen(XtScreen(top)) && h <= HeightOfScreen(XtScreen(top)))
            add_size(sizes[i]);
    help_for(size_menu, "How big the browser's window is when it opens.");

    r = row(column, "Colours:");
    n = 0;
    XtSetArg(args[n], XmNorientation, XmHORIZONTAL); n++;
    XtSetArg(args[n], XmNmarginWidth, 0); n++;
    XtSetArg(args[n], XmNmarginHeight, 0); n++;
    radio = XmCreateRadioBox(r, "radio", args, n);
    after(radio, captions[rows - 1]);
    desktop_colours = choice(radio, "Same as Desktop");
    own_colours = choice(radio, "Browser's Own");
    XtManageChild(radio);
    XtAddCallback(desktop_colours, XmNvalueChangedCallback, colours_chosen, NULL);
    XtAddCallback(own_colours, XmNvalueChangedCallback, colours_chosen, NULL);
    help_for(desktop_colours, "The browser uses your desktop's colour scheme and font.");
    help_for(own_colours, "The browser uses the colours set on its own machine.");

    r = row(column, "Use JPEG for Moving Pictures:");
    s = XmStringCreateSimple(" ");
    jpeg = XtVaCreateManagedWidget("jpeg", xmToggleButtonWidgetClass, r,
                                   XmNlabelString, s, XmNindicatorType, XmN_OF_MANY, NULL);
    XmStringFree(s);
    after(jpeg, captions[rows - 1]);
    XtAddCallback(jpeg, XmNvalueChangedCallback, jpeg_chosen, NULL);
    help_for(jpeg, "Check for faster video. Uncheck for exact pictures.");

    /* Line up the captions. */
    for (i = 0; i < rows; i++) {
        XtVaGetValues(captions[i], XmNwidth, &width, NULL);
        if (width > widest)
            widest = width;
    }
    for (i = 0; i < rows; i++)
        XtVaSetValues(captions[i], XmNrecomputeSize, False, XmNwidth, widest, NULL);

    buttons = XtVaCreateManagedWidget("buttons", xmRowColumnWidgetClass, form,
        XmNorientation, XmHORIZONTAL, XmNpacking, XmPACK_COLUMN, XmNspacing, 10,
        XmNentryAlignment, XmALIGNMENT_CENTER, XmNmarginWidth, 0,
        XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, column, XmNtopOffset, 14,
        XmNrightAttachment, XmATTACH_FORM, XmNrightOffset, 10, NULL);
    button(buttons, "Close", close_window, "Close this window.");
    button(buttons, "Reset ...", ask_reset, "Go back to the previous or factory settings.");
    button(buttons, "Help", show_help, "Show more information about this window.");

    s = XmStringCreateSimple(HINT);
    message = XtVaCreateManagedWidget("message", xmLabelWidgetClass, form,
        XmNlabelString, s, XmNalignment, XmALIGNMENT_BEGINNING, XmNrecomputeSize, False,
        XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, buttons, XmNtopOffset, 8,
        XmNleftAttachment, XmATTACH_FORM, XmNleftOffset, 6,
        XmNrightAttachment, XmATTACH_FORM, XmNrightOffset, 6,
        XmNbottomAttachment, XmATTACH_FORM, XmNbottomOffset, 4, NULL);
    XmStringFree(s);
    set_font(message, "SGI_DYNAMIC SmallPlainLabelFont");

    show();
    XtManageChild(form);
}

int settings_main(int argc, char **argv)
{
    struct passwd *pw;
    char *h = getenv("HOME");
    Atom closing;

    if (!h && (pw = getpwuid(getuid())))
        h = pw->pw_dir;
    if (!h || strlen(h) + strlen(CONFIG) + 2 > sizeof path) {
        fprintf(stderr, "bttf-settings: Cannot find your home folder.\n");
        return 1;
    }
    sprintf(path, "%s/%s", h, CONFIG);
    load();
    memcpy(before, now, sizeof before);

    top = XtVaAppInitialize(&app, "BttfSettings", NULL, 0, &argc, argv, fallbacks,
                            XmNallowShellResize, True,
                            XmNmwmDecorations, MWM_DECOR_ALL | MWM_DECOR_RESIZEH | MWM_DECOR_MAXIMIZE,
                            XmNmwmFunctions, MWM_FUNC_ALL | MWM_FUNC_RESIZE | MWM_FUNC_MAXIMIZE,
                            XmNdeleteResponse, XmDO_NOTHING, NULL);
    closing = XmInternAtom(XtDisplay(top), "WM_DELETE_WINDOW", False);
    XmAddWMProtocolCallback(top, closing, close_window, NULL);
    build();
    XtRealizeWidget(top);
    XtAppMainLoop(app);
    return 0;
}
