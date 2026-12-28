/* Changed for irix-bttf by littlejackal, since 2026-12-23. See ORIGINALS.md in client/viewer. */
/*
 *  Copyright (C) 1999 AT&T Laboratories Cambridge.  All Rights Reserved.
 *
 *  This is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This software is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this software; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307,
 *  USA.
 */

/*
 * desktop.c - functions to deal with "desktop" window.
 */

#include <vncviewer.h>
#ifndef BTTF_CLIENT
#include <X11/Xaw/Viewport.h>
#endif
#include <X11/Xmu/Converters.h>
#ifdef MITSHM
#include <X11/extensions/XShm.h>
#endif

GC gc;
GC srcGC, dstGC; /* used for debugging copyrect */
Window desktopWin;
Cursor dotCursor;
Widget form, viewport, desktop;

static Bool modifierPressed[256];

XImage *image = NULL;
static XImage *shown = NULL;
extern Bool convertPixels;
extern void ConvertRect();

/* See PutImageRect. */
#define MAX_DIRTY 4096
static XRectangle dirty[MAX_DIRTY];
static int nDirty = 0;

/* See CopyImageRect. */
#define MAX_COPIES 64
static struct { int sx, sy, x, y, width, height; } copies[MAX_COPIES];
static int nCopies = 0;
static Region stale, damaged;

/* See Freshen. */
Bool updateRunning = False;	/* the window image is being filled in */
Bool userActed = False;		/* a key or button went to the server */
static Bool scrolled = False;
static int visible = VisibilityFullyObscured;
static XtIntervalId freshenTimer = 0;
static void Freshen(XtPointer p, XtIntervalId *id);

static void Damage(int x, int y, int width, int height);
static Cursor CreateDotCursor();
static void ParkPointer();
static void CopyBGR233ToScreen(CARD8 *buf, int x, int y, int width,int height);
static void HandleBasicDesktopEvent(Widget w, XtPointer ptr, XEvent *ev,
				    Boolean *cont);

static XtResource desktopBackingStoreResources[] = {
  {
    XtNbackingStore, XtCBackingStore, XtRBackingStore, sizeof(int), 0,
    XtRImmediate, (XtPointer) Always,
  },
};


/*
 * CreatePictures makes the picture that we draw from, and a second one for the
 * decoders if the display has another format than theirs.
 */

static void
CreatePictures()
{
  image = shown = NULL;

#ifdef MITSHM
  if (appData.useShm) {
    shown = CreateShmImage();
    if (!shown)
      appData.useShm = False;
  }
#endif

  if (!shown) {
    shown = XCreateImage(dpy, vis, visdepth, ZPixmap, 0, NULL,
			 si.framebufferWidth, si.framebufferHeight,
			 BitmapPad(dpy), 0);

    shown->data = malloc(shown->bytes_per_line * shown->height);
    if (!shown->data) {
      fprintf(stderr,"malloc failed\n");
      exit(1);
    }
    {				/* we write whole pixels, in this machine's byte order */
      int one = 1;
      shown->byte_order = *(char *)&one ? LSBFirst : MSBFirst;
    }
  }
  if (!convertPixels)
    image = shown;
  else {
    static XImage picture;
    picture.width = si.framebufferWidth;
    picture.height = si.framebufferHeight;
    picture.bytes_per_line = si.framebufferWidth * 4;
    picture.bits_per_pixel = 32;
    picture.data = calloc(picture.height, picture.bytes_per_line);
    if (!picture.data) {
      fprintf(stderr,"malloc failed\n");
      exit(1);
    }
    image = &picture;
  }
}


/*
 * ResizeDesktop follows the server to another size. The server sends the whole
 * picture afterwards.
 */

void
ResizeDesktop(int width, int height)
{
  if (convertPixels)
    free(image->data);
#ifdef MITSHM
  if (appData.useShm)
    DestroyShmImage(shown);
  else
#endif
    XDestroyImage(shown);
  nDirty = 0;
  nCopies = 0;
  XSubtractRegion(stale, stale, stale);
  XSubtractRegion(damaged, damaged, damaged);
  si.framebufferWidth = width;
  si.framebufferHeight = height;
  CreatePictures();
  /* The window around ours resizes us once it has read this. */
  ReportSize();
  SendFirstPointer();
}


/*
 * DesktopInitBeforeRealization creates the "desktop" widget and the viewport
 * which controls it.
 */

void
DesktopInitBeforeRealization()
{
  int i;

#ifdef BTTF_CLIENT		/* the window around ours scrolls */
  form = viewport = toplevel;
#else
  form = XtVaCreateManagedWidget("form", formWidgetClass, toplevel,
				 XtNborderWidth, 0,
				 XtNdefaultDistance, 0, NULL);

  viewport = XtVaCreateManagedWidget("viewport", viewportWidgetClass, form,
				     XtNborderWidth, 0,
				     NULL);
#endif

  desktop = XtVaCreateManagedWidget("desktop", coreWidgetClass, viewport,
				    XtNborderWidth, 0,
				    NULL);

  XtVaSetValues(desktop, XtNwidth, si.framebufferWidth,
		XtNheight, si.framebufferHeight, NULL);

  XtAddEventHandler(desktop, LeaveWindowMask|ExposureMask|VisibilityChangeMask,
		    True, HandleBasicDesktopEvent, NULL);

  for (i = 0; i < 256; i++)
    modifierPressed[i] = False;

  stale = XCreateRegion();
  damaged = XCreateRegion();
  CreatePictures();
}


/*
 * DesktopInitAfterRealization does things which require the X windows to
 * exist.  It creates some GCs and sets the dot cursor.
 */

void
DesktopInitAfterRealization()
{
  XGCValues gcv;
  XSetWindowAttributes attr;
  unsigned long valuemask;

  desktopWin = XtWindow(desktop);

  gc = XCreateGC(dpy,desktopWin,0,NULL);

  gcv.function = GXxor;
  gcv.foreground = 0x0f0f0f0f;
  srcGC = XCreateGC(dpy,desktopWin,GCFunction|GCForeground,&gcv);
  gcv.foreground = 0xf0f0f0f0;
  dstGC = XCreateGC(dpy,desktopWin,GCFunction|GCForeground,&gcv);

  XtAddConverter(XtRString, XtRBackingStore, XmuCvtStringToBackingStore,
		 NULL, 0);

  XtVaGetApplicationResources(desktop, (XtPointer)&attr.backing_store,
			      desktopBackingStoreResources, 1, NULL);
  valuemask = CWBackingStore;

  if (!appData.useX11Cursor) {
    dotCursor = CreateDotCursor();
    attr.cursor = dotCursor;    
    valuemask |= CWCursor;
  }

  XChangeWindowAttributes(dpy, desktopWin, valuemask, &attr);
}


/*
 * HandleBasicDesktopEvent - deal with expose and leave events.
 */

static void
HandleBasicDesktopEvent(Widget w, XtPointer ptr, XEvent *ev, Boolean *cont)
{
  int i;

  switch (ev->type) {

  case Expose:
  case GraphicsExpose:
    Damage(ev->xexpose.x, ev->xexpose.y, ev->xexpose.width, ev->xexpose.height);
    break;

  case VisibilityNotify:
    visible = ev->xvisibility.state;
    break;

  case LeaveNotify:
    for (i = 0; i < 256; i++) {
      if (modifierPressed[i]) {
	SendKeyEvent(XKeycodeToKeysym(dpy, i, 0), False);
	modifierPressed[i] = False;
      }
    }
    /* Not while a button is down: that is a drag. NotifyGrab isn't the pointer leaving. */
    if (!(ev->xcrossing.state & 0x1f00) && ev->xcrossing.mode != NotifyGrab)
      ParkPointer();
    break;
  }
}


/*
 * SendRFBEvent is an action which sends an RFB event.  It can be used in two
 * ways.  Without any parameters it simply sends an RFB event corresponding to
 * the X event which caused it to be called.  With parameters, it generates a
 * "fake" RFB event based on those parameters.  The first parameter is the
 * event type, either "fbupdate", "ptr", "keydown", "keyup" or "key"
 * (down&up).  The "fbupdate" event requests full framebuffer update. For a
 * "key" event the second parameter is simply a keysym string as understood by
 * XStringToKeysym().  For a "ptr" event, the following three parameters are
 * just X, Y and the button mask (0 for all up, 1 for button1 down, 2 for
 * button2 down, 3 for both, etc).
 */

void
SendRFBEvent(Widget w, XEvent *ev, String *params, Cardinal *num_params)
{
  KeySym ks;
  char keyname[256];
  int buttonMask, x, y;

  if (appData.fullScreen && ev->type == MotionNotify) {
    if (BumpScroll(ev))
      return;
  }

  if (appData.viewOnly) return;

  if (*num_params != 0) {
    if (strncasecmp(params[0],"key",3) == 0) {
      if (*num_params != 2) {
	fprintf(stderr,
		"Invalid params: SendRFBEvent(key|keydown|keyup,<keysym>)\n");
	return;
      }
      ks = XStringToKeysym(params[1]);
      if (ks == NoSymbol) {
	fprintf(stderr,"Invalid keysym '%s' passed to SendRFBEvent\n",
		params[1]);
	return;
      }
      if (strcasecmp(params[0],"keydown") == 0) {
	SendKeyEvent(ks, 1);
      } else if (strcasecmp(params[0],"keyup") == 0) {
	SendKeyEvent(ks, 0);
      } else if (strcasecmp(params[0],"key") == 0) {
	SendKeyEvent(ks, 1);
	SendKeyEvent(ks, 0);
      } else {
	fprintf(stderr,"Invalid event '%s' passed to SendRFBEvent\n",
		params[0]);
	return;
      }
    } else if (strcasecmp(params[0],"fbupdate") == 0) {
      if (*num_params != 1) {
	fprintf(stderr, "Invalid params: SendRFBEvent(fbupdate)\n");
	return;
      }
      SendFramebufferUpdateRequest(0, 0, si.framebufferWidth,
				   si.framebufferHeight, False);
    } else if (strcasecmp(params[0],"ptr") == 0) {
      if (*num_params == 4) {
	x = atoi(params[1]);
	y = atoi(params[2]);
	buttonMask = atoi(params[3]);
	SendPointerEvent(x, y, buttonMask);
      } else if (*num_params == 2) {
	switch (ev->type) {
	case ButtonPress:
	case ButtonRelease:
	  x = ev->xbutton.x;
	  y = ev->xbutton.y;
	  break;
	case KeyPress:
	case KeyRelease:
	  x = ev->xkey.x;
	  y = ev->xkey.y;
	  break;
	default:
	  fprintf(stderr,
		  "Invalid event caused SendRFBEvent(ptr,<buttonMask>)\n");
	  return;
	}
	buttonMask = atoi(params[1]);
	SendPointerEvent(x, y, buttonMask);
      } else {
	fprintf(stderr,
		"Invalid params: SendRFBEvent(ptr,<x>,<y>,<buttonMask>)\n"
		"             or SendRFBEvent(ptr,<buttonMask>)\n");
	return;
      }

    } else {
      fprintf(stderr,"Invalid event '%s' passed to SendRFBEvent\n", params[0]);
    }
    return;
  }

  switch (ev->type) {

  case MotionNotify:
    while (XCheckTypedWindowEvent(dpy, desktopWin, MotionNotify, ev))
      ;	/* discard all queued motion notify events */

    SendPointerEvent(ev->xmotion.x, ev->xmotion.y,
		     (ev->xmotion.state & 0x1f00) >> 8);
    return;

  case ButtonPress:
    SendPointerEvent(ev->xbutton.x, ev->xbutton.y,
		     (((ev->xbutton.state & 0x1f00) >> 8) |
		      (1 << (ev->xbutton.button - 1))));
    return;

  case ButtonRelease:
    SendPointerEvent(ev->xbutton.x, ev->xbutton.y,
		     (((ev->xbutton.state & 0x1f00) >> 8) &
		      ~(1 << (ev->xbutton.button - 1))));
    return;

  case KeyPress:
  case KeyRelease:
    XLookupString(&ev->xkey, keyname, 256, &ks, NULL);

    if (IsModifierKey(ks)) {
      ks = XKeycodeToKeysym(dpy, ev->xkey.keycode, 0);
      modifierPressed[ev->xkey.keycode] = (ev->type == KeyPress);
    }

    SendKeyEvent(ks, (ev->type == KeyPress));
    return;

  default:
    fprintf(stderr,"Invalid event passed to SendRFBEvent\n");
  }
}


/*
 * CreateDotCursor.
 */

static Cursor
CreateDotCursor()
{
  Cursor cursor;
  Pixmap src, msk;
  static char srcBits[] = { 0, 14,14,14, 0 };
  static char mskBits[] = { 14,31,31,31,14 };
  XColor fg, bg;

  src = XCreateBitmapFromData(dpy, DefaultRootWindow(dpy), srcBits, 5, 5);
  msk = XCreateBitmapFromData(dpy, DefaultRootWindow(dpy), mskBits, 5, 5);
  XAllocNamedColor(dpy, DefaultColormap(dpy,DefaultScreen(dpy)), "black",
		   &fg, &fg);
  XAllocNamedColor(dpy, DefaultColormap(dpy,DefaultScreen(dpy)), "white",
		   &bg, &bg);
  cursor = XCreatePixmapCursor(dpy, src, msk, &fg, &bg, 2, 2);
  XFreePixmap(dpy, src);
  XFreePixmap(dpy, msk);

  return cursor;
}


/*
 * CopyDataToScreen.
 */

void
CopyDataToScreen(char *buf, int x, int y, int width, int height)
{
  if (appData.rawDelay != 0) {
    XFillRectangle(dpy, desktopWin, gc, x, y, width, height);

    XSync(dpy,False);

    SleepMs(appData.rawDelay);
  }

  if (!appData.useBGR233) {
    int h;
    int widthInBytes = width * myFormat.bitsPerPixel / 8;
    int scrWidthInBytes = si.framebufferWidth * myFormat.bitsPerPixel / 8;

    char *scr = (image->data + y * scrWidthInBytes
		 + x * myFormat.bitsPerPixel / 8);

    for (h = 0; h < height; h++) {
      memcpy(scr, buf, widthInBytes);
      buf += widthInBytes;
      scr += scrWidthInBytes;
    }
  } else {
    CopyBGR233ToScreen((CARD8 *)buf, x, y, width, height);
  }

  PutImageRect(x, y, width, height);
}


/*
 * CopyBGR233ToScreen.
 */

static void
CopyBGR233ToScreen(CARD8 *buf, int x, int y, int width, int height)
{
  int p, q;
  int xoff = 7 - (x & 7);
  int xcur;
  int fbwb = si.framebufferWidth / 8;
  CARD8 *scr1 = ((CARD8 *)image->data) + y * fbwb + x / 8;
  CARD8 *scrt;
  CARD8 *scr8 = ((CARD8 *)image->data) + y * si.framebufferWidth + x;
  CARD16 *scr16 = ((CARD16 *)image->data) + y * si.framebufferWidth + x;
  CARD32 *scr32 = ((CARD32 *)image->data) + y * si.framebufferWidth + x;

  switch (32) {
  case 32:
    for (q = 0; q < height; q++) {
      for (p = 0; p < width; p++) {
	*(scr32++) = BGR233ToPixel[*(buf++)];
      }
      scr32 += si.framebufferWidth - width;
    }
    break;
  }
}


/* Our pointer is elsewhere, so take the browser's off the page, or it keeps hovering
   there. server/announce-title keeps a pixel in this corner that isn't the browser's. */
static void
ParkPointer()
{
  if (!appData.viewOnly)
    SendPointerEvent(si.framebufferWidth - 1, 0, 0);
}

/* Tell the server where our pointer is, or park it if it's elsewhere. */
void
SendFirstPointer()
{
  Window w;
  int rx, ry, x, y;
  unsigned int mask;

  if (appData.viewOnly) return;
  if (!XQueryPointer(dpy, desktopWin, &w, &w, &rx, &ry, &x, &y, &mask) || x < 0 || y < 0 ||
      x >= si.framebufferWidth || y >= si.framebufferHeight) {
    ParkPointer();
    return;
  }
  SendPointerEvent(x, y, 0);
}

/*
 * After scrolling, "stale" parts of the window image keep EndUpdate() from drawing everything
 * around the changes at once. So when the page has stopped, read them back from the window, a few
 * rows at a time: on an O2 that takes six times as long as drawing them. Only while
 * all of the window can be seen, or we would read what covers it.
 */
#define FRESHEN_DELAY 100	/* ms without scrolling, keys or buttons */
#define FRESHEN_ROWS 24

#ifdef MITSHM
static Bool freshenError;
static int FreshenError(Display *d, XErrorEvent *e) { freshenError = True; return 0; }

static Bool
IsCovering(Display *d, XEvent *ev, XPointer arg)
{
  if ((ev->type == VisibilityNotify || ev->type == Expose || ev->type == GraphicsExpose)
      && ev->xany.window == desktopWin) *(Bool *)arg = True;
  return False;			/* leave it for its handler */
}

static void
Freshen(XtPointer p, XtIntervalId *id)
{
  unsigned long wait = 4;
  freshenTimer = 0;
  if (XEmptyRegion(stale)) return;
  if (scrolled || userActed) {	/* what the user waits for goes first */
    scrolled = userActed = False;
    wait = FRESHEN_DELAY;
  } else if (updateRunning || visible != VisibilityUnobscured || !XEmptyRegion(damaged)) {
    wait = updateRunning ? 20 : 500;
  } else {
    XRectangle box;
    XImage part;
    XErrorHandler old;
    XEvent ev;
    Bool covered = False;

    XClipBox(stale, &box);
    box.x = 0; box.width = si.framebufferWidth;
    if (box.height > FRESHEN_ROWS) box.height = FRESHEN_ROWS;
    part = *shown;
    part.height = box.height;
    part.data = shown->data + box.y * shown->bytes_per_line;
    XSync(dpy, False);
    freshenError = False;
    old = XSetErrorHandler(FreshenError);
    if (!XShmGetImage(dpy, desktopWin, &part, 0, box.y, AllPlanes)) freshenError = True;
    XSetErrorHandler(old);
    XCheckIfEvent(dpy, &ev, IsCovering, (XPointer)&covered);
    {
      Region rows = XCreateRegion();
      XUnionRectWithRegion(&box, rows, rows);
      if (freshenError || covered) {
	XUnionRegion(stale, rows, stale);
	wait = 500;
      } else
	XSubtractRegion(stale, rows, stale);
      XDestroyRegion(rows);
    }
    if (XEmptyRegion(stale)) return;
  }
  freshenTimer = XtAppAddTimeOut(appContext, wait, Freshen, NULL);
}
#endif

/* A part of the window lost its picture. Ask for it again, and remember it until it has come. */
static void
Damage(int x, int y, int width, int height)
{
  XRectangle r;

  if (x + width > si.framebufferWidth) width = si.framebufferWidth - x;
  if (y + height > si.framebufferHeight) height = si.framebufferHeight - y;
  if (width <= 0 || height <= 0) return;
  r.x = x; r.y = y; r.width = width; r.height = height;
  XUnionRectWithRegion(&r, damaged, damaged);
  SendFramebufferUpdateRequest(x, y, width, height, False);
}

static Bool
IsExposure(Display *d, XEvent *ev, XPointer arg)
{
  return (ev->type == Expose || ev->type == GraphicsExpose || ev->type == NoExpose)
    && ev->xany.window == desktopWin;
}

/*
 * Move a part of the picture on the screen. X says at once which parts of the source were
 * covered by other windows. What was lost before moves along, or it would stay on the screen
 * when the server sends the part that we asked for.
 */

static void
CopyNow(int sx, int sy, int x, int y, int width, int height)
{
  Region from = XCreateRegion(), to = XCreateRegion();
  XRectangle r, box;
  XEvent ev;

  XCopyArea(dpy, desktopWin, desktopWin, gc, sx, sy, width, height, x, y);
  r.width = width; r.height = height;
  r.x = sx; r.y = sy;
  XUnionRectWithRegion(&r, from, from);
  r.x = x; r.y = y;
  XUnionRectWithRegion(&r, to, to);
  XUnionRegion(stale, to, stale);
  scrolled = True;
#ifdef MITSHM
  if (!freshenTimer && !convertPixels && appData.useShm)
    freshenTimer = XtAppAddTimeOut(appContext, FRESHEN_DELAY, Freshen, NULL);
#endif

  /* What comes before the answer to our copy happened before it. */
  for (;;) {
    XIfEvent(dpy, &ev, IsExposure, NULL);
    if (ev.type != Expose) break;
    Damage(ev.xexpose.x, ev.xexpose.y, ev.xexpose.width, ev.xexpose.height);
  }
  XIntersectRegion(from, damaged, from);
  XOffsetRegion(from, x - sx, y - sy);
  XSubtractRegion(damaged, to, damaged);
  XClipBox(from, &box);
  XUnionRegion(damaged, from, damaged);
  if (!XEmptyRegion(from))
    SendFramebufferUpdateRequest(box.x, box.y, box.width, box.height, False);
  while (ev.type != NoExpose) {
    if (ev.type == Expose)
      Damage(ev.xexpose.x, ev.xexpose.y, ev.xexpose.width, ev.xexpose.height);
    else {
      Damage(ev.xgraphicsexpose.x, ev.xgraphicsexpose.y,
	     ev.xgraphicsexpose.width, ev.xgraphicsexpose.height);
      if (ev.xgraphicsexpose.count == 0) break;
    }
    XIfEvent(dpy, &ev, IsExposure, NULL);
  }
  XDestroyRegion(from);
  XDestroyRegion(to);
}

/* Whole updates at once: decoders write to the window image and only note what
   changed; EndUpdate() draws it when the update is complete, so half-finished
   updates never show. Needs 32-bit pixels, and -x11cursor or -nocursorshape, as the
   viewer's own cursor is drawn straight on the window. */

static void
PutNow(int x, int y, int width, int height)
{
  if (convertPixels) ConvertRect(image, shown, x, y, width, height);
#ifdef MITSHM
  if (appData.useShm) {
    XShmPutImage(dpy, desktopWin, gc, shown, x, y, x, y, width, height, False);
    return;
  }
#endif
  XPutImage(dpy, desktopWin, gc, shown, x, y, x, y, width, height);
}

/*
 * What one XShmPutImage takes, in ms on an R10000 O2: mostly for the call and for each row, and
 * little for the width.
 */
#define COST(w, h) (.3 + (h) * (.027 + .00001 * (w)))

/* Draw parts that are close to each other as one when that is cheaper than one more call. */
#define JOIN_BACK 24
static void
Join()
{
  int i, j, n = 0;

  for (i = 0; i < nDirty; i++) {
    XRectangle r = dirty[i];
    for (j = n - 1; j >= 0 && j >= n - JOIN_BACK; j--) {
      XRectangle *p = &dirty[j];
      int l = p->x < r.x ? p->x : r.x, t = p->y < r.y ? p->y : r.y;
      int e = p->x + p->width > r.x + r.width ? p->x + p->width : r.x + r.width;
      int b = p->y + p->height > r.y + r.height ? p->y + p->height : r.y + r.height;
      if (COST(e - l, b - t) <= COST(p->width, p->height) + COST(r.width, r.height)
	  && XRectInRegion(stale, l, t, e - l, b - t) == RectangleOut) {
	r.x = l; r.y = t; r.width = e - l; r.height = b - t;
	*p = dirty[--n];	/* look again with the bigger one */
	j = n;
      }
    }
    dirty[n++] = r;
  }
  nDirty = n;
}

void
EndUpdate()
{
  int i, x1 = 65535, y1 = 65535, x2 = 0, y2 = 0;
  double sum = 0;

  for (i = 0; i < nCopies; i++)
    CopyNow(copies[i].sx, copies[i].sy, copies[i].x, copies[i].y,
	    copies[i].width, copies[i].height);
  nCopies = 0;
  if (nDirty == 0) return;
  for (i = 0; i < nDirty; i++) {
    XRectangle *r = &dirty[i];
    if (r->x < x1) x1 = r->x;
    if (r->y < y1) y1 = r->y;
    if (r->x + r->width > x2) x2 = r->x + r->width;
    if (r->y + r->height > y2) y2 = r->y + r->height;
  }
  if (!XEmptyRegion(stale) || !XEmptyRegion(damaged)) {
    Region drawn = XCreateRegion();
    for (i = 0; i < nDirty; i++)
      XUnionRectWithRegion(&dirty[i], drawn, drawn);
    XSubtractRegion(stale, drawn, stale);
    XSubtractRegion(damaged, drawn, damaged);
    XDestroyRegion(drawn);
  }
  Join();
  for (i = 0; i < nDirty; i++)
    sum += COST(dirty[i].width, dirty[i].height);
  if (COST(x2 - x1, y2 - y1) <= sum
      && XRectInRegion(stale, x1, y1, x2 - x1, y2 - y1) == RectangleOut) {
    PutNow(x1, y1, x2 - x1, y2 - y1);
  } else {
    for (i = 0; i < nDirty; i++)
      PutNow(dirty[i].x, dirty[i].y, dirty[i].width, dirty[i].height);
  }
  nDirty = 0;
}

/* Note a part of the window image that has been filled in. */
void
PutImageRect(int x, int y, int width, int height)
{
  XRectangle *r;

  if (width <= 0 || height <= 0) return;
  if (nDirty > 0) {		/* next strip of the same block */
    r = &dirty[nDirty - 1];
    if (r->x == x && r->width == width && r->y + r->height == y) {
      r->height += height;
      return;
    }
  }
  if (nDirty == MAX_DIRTY) EndUpdate();
  r = &dirty[nDirty++];
  r->x = x; r->y = y; r->width = width; r->height = height;
}

void
FillImageRect(CARD32 pixel, int x, int y, int width, int height)
{
  int i, j;
  for (j = 0; j < height; j++) {
    CARD32 *p = (CARD32 *)(image->data + (y + j) * image->bytes_per_line) + x;
    for (i = 0; i < width; i++) p[i] = pixel;
  }
  PutImageRect(x, y, width, height);
}

/*
 * Let X move a part of the picture: on an O2 that takes a fifth of the time that moving it in
 * memory does. The window image then no longer has what the window shows there. That is "stale",
 * and never drawn.
 * With few colours, the dots move with the page and new parts may not quite meet them, until the
 * server's exact picture comes when the page stops.
 */

void
CopyImageRect(int sx, int sy, int x, int y, int width, int height)
{
  if (width <= 0 || height <= 0) return;
  if (nDirty > 0 || nCopies == MAX_COPIES) EndUpdate();
  copies[nCopies].sx = sx; copies[nCopies].sy = sy;
  copies[nCopies].x = x; copies[nCopies].y = y;
  copies[nCopies].width = width; copies[nCopies].height = height;
  nCopies++;
}
