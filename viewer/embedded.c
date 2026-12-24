/* SPDX-License-Identifier: GPL-2.0-or-later
   Copyright (C) 2026 littlejackal */
/*
 * embedded.c - takes the place of dialogs.c, fullscreen.c and popup.c when the
 * viewer is part of bttf-client. Those use the Athena widgets, which can't be
 * in one program with Motif. The window around the picture has the menus, the
 * messages and the scrollbars, so nothing of them is needed.
 */

#include "vncviewer.h"

void
ServerDialogDone(Widget w, XEvent *event, String *params, Cardinal *num_params)
{
}

void
PasswordDialogDone(Widget w, XEvent *event, String *params, Cardinal *num_params)
{
}

/* bttf-client always gives the address and the password. */

char *
DoServerDialog()
{
  fprintf(stderr, "No server was given.\n");
  exit(1);
  return NULL;
}

char *
DoPasswordDialog()
{
  fprintf(stderr, "No password was given.\n");
  exit(1);
  return NULL;
}

void
CreatePopup()
{
}

/* F8 opens the viewer's own menu elsewhere. Here it goes to the browser. */

void
ShowPopup(Widget w, XEvent *event, String *params, Cardinal *num_params)
{
  SendRFBEvent(w, event, params, num_params);
}

void
HidePopup(Widget w, XEvent *event, String *params, Cardinal *num_params)
{
}

void
FullScreenOn()
{
}

void
SetFullScreenState(Widget w, XEvent *ev, String *params, Cardinal *num_params)
{
}

void
ToggleFullScreen(Widget w, XEvent *ev, String *params, Cardinal *num_params)
{
}

Bool
BumpScroll(XEvent *ev)
{
  return False;
}
