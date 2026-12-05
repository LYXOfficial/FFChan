/*
 * Minimal XDND source for automated drag-and-drop tests.
 *
 * Usage:
 *   xdnd_drop <display> <target-window-id> <x> <y> <file> [file...]
 *
 * Drops the given local files as text/uri-list onto the target X11 window at
 * the given root coordinates, emulating a real drag from a file manager. This
 * is what the Qt Quick DropArea sees; no window manager or desktop session is
 * required.
 *
 * Build:
 *   gcc -O2 -o xdnd_drop xdnd_drop.c -lX11
 */
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static Atom A_XDND_ENTER, A_XDND_POSITION, A_XDND_DROP, A_XDND_FINISHED;
static Atom A_XDND_SELECTION, A_XDND_AWARE, A_XDND_ACTION_COPY;
static Atom A_TARGETS, A_UTF8_STRING, A_TEXT_URI_LIST, A_TEXT_PLAIN;
static Window g_src;
static Display *g_dpy;
static char *g_payload;

static void send_client_message(Window target, Atom type, long l0, long l1, long l2, long l3, long l4) {
  XEvent ev;
  memset(&ev, 0, sizeof(ev));
  ev.xclient.type = ClientMessage;
  ev.xclient.window = target;
  ev.xclient.message_type = type;
  ev.xclient.format = 32;
  ev.xclient.data.l[0] = l0;
  ev.xclient.data.l[1] = l1;
  ev.xclient.data.l[2] = l2;
  ev.xclient.data.l[3] = l3;
  ev.xclient.data.l[4] = l4;
  XSendEvent(g_dpy, target, False, NoEventMask, &ev);
  XFlush(g_dpy);
}

static void handle_selection_request(XSelectionRequestEvent *req) {
  XSelectionEvent notify;
  memset(&notify, 0, sizeof(notify));
  notify.type = SelectionNotify;
  notify.display = req->display;
  notify.requestor = req->requestor;
  notify.selection = req->selection;
  notify.target = req->target;
  notify.property = None;
  notify.time = req->time;

  Atom prop = req->property != None ? req->property : req->target;
  Atom type = None;
  int format = 8;
  const void *data = NULL;
  unsigned long nitems = 0;
  static Atom targets[3];

  if (req->target == A_TARGETS) {
    targets[0] = A_TEXT_URI_LIST;
    targets[1] = A_UTF8_STRING;
    targets[2] = XA_STRING;
    data = targets;
    nitems = 3;
    type = XA_ATOM;
    format = 32;
  } else if (req->target == A_TEXT_URI_LIST || req->target == A_UTF8_STRING ||
             req->target == XA_STRING || req->target == A_TEXT_PLAIN) {
    data = g_payload;
    nitems = strlen(g_payload);
    type = (req->target == XA_STRING) ? XA_STRING : A_UTF8_STRING;
  }

  if (data != NULL) {
    XChangeProperty(g_dpy, req->requestor, prop, type, format, PropModeReplace,
                    (const unsigned char *)data, (int)nitems);
    notify.property = prop;
  }
  XSendEvent(g_dpy, req->requestor, False, NoEventMask, (XEvent *)&notify);
  XFlush(g_dpy);
}

int main(int argc, char **argv) {
  if (argc < 6) {
    fprintf(stderr, "usage: %s <display> <target-window> <x> <y> <file> [file...]\n", argv[0]);
    return 2;
  }
  g_dpy = XOpenDisplay(argv[1]);
  if (!g_dpy) {
    fprintf(stderr, "cannot open display %s\n", argv[1]);
    return 2;
  }
  Window target = (Window)strtoul(argv[2], NULL, 0);
  int root_x = atoi(argv[3]);
  int root_y = atoi(argv[4]);

  /* Build the text/uri-list payload (URL-encode only the characters that need it). */
  size_t cap = 1, len = 0;
  for (int i = 5; i < argc; ++i) cap += strlen(argv[i]) * 3 + 16;
  g_payload = malloc(cap);
  g_payload[0] = 0;
  for (int i = 5; i < argc; ++i) {
    char *escaped = malloc(strlen(argv[i]) * 3 + 1);
    size_t e = 0;
    for (const char *p = argv[i]; *p; ++p) {
      unsigned char c = (unsigned char)*p;
      if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
          c == '/' || c == '-' || c == '_' || c == '.' || c == '~' || c == '+') {
        escaped[e++] = (char)c;
      } else {
        snprintf(escaped + e, 4, "%%%02X", c);
        e += 3;
      }
    }
    escaped[e] = 0;
    len += (size_t)snprintf(g_payload + len, cap - len, "file://%s\r\n", escaped);
    free(escaped);
  }

  A_XDND_ENTER = XInternAtom(g_dpy, "XdndEnter", False);
  A_XDND_POSITION = XInternAtom(g_dpy, "XdndPosition", False);
  A_XDND_DROP = XInternAtom(g_dpy, "XdndDrop", False);
  A_XDND_FINISHED = XInternAtom(g_dpy, "XdndFinished", False);
  A_XDND_SELECTION = XInternAtom(g_dpy, "XdndSelection", False);
  A_XDND_AWARE = XInternAtom(g_dpy, "XdndAware", False);
  A_XDND_ACTION_COPY = XInternAtom(g_dpy, "XdndActionCopy", False);
  A_TARGETS = XInternAtom(g_dpy, "TARGETS", False);
  A_UTF8_STRING = XInternAtom(g_dpy, "UTF8_STRING", False);
  A_TEXT_URI_LIST = XInternAtom(g_dpy, "text/uri-list", False);
  A_TEXT_PLAIN = XInternAtom(g_dpy, "text/plain", False);

  g_src = XCreateSimpleWindow(g_dpy, DefaultRootWindow(g_dpy), 0, 0, 1, 1, 0, 0, 0);
  XMapWindow(g_dpy, g_src);
  XSetSelectionOwner(g_dpy, A_XDND_SELECTION, g_src, CurrentTime);
  XFlush(g_dpy);
  usleep(150000);

  /* XdndEnter: version 5 with the offered type list (Qt inspects it). */
  send_client_message(target, A_XDND_ENTER, (long)g_src, (long)(5UL << 24),
                      (long)A_TEXT_URI_LIST, (long)0, (long)0);
  usleep(120000);

  /* XdndPosition: root coordinates with the copy action. */
  send_client_message(target, A_XDND_POSITION, (long)g_src, 0,
                      (long)(((root_x & 0xFFFF) << 16) | (root_y & 0xFFFF)),
                      (long)CurrentTime, (long)A_XDND_ACTION_COPY);
  usleep(180000);

  /* XdndDrop. */
  send_client_message(target, A_XDND_DROP, (long)g_src, 0, (long)CurrentTime, 0, 0);

  /* Serve the selection conversion the target will request. */
  time_t deadline = time(NULL) + 5;
  while (time(NULL) < deadline) {
    while (XPending(g_dpy) > 0) {
      XEvent ev;
      XNextEvent(g_dpy, &ev);
      if (ev.type == ClientMessage && getenv("XDND_VERBOSE")) {
        fprintf(stderr, "client message %ld\n", ev.xclient.message_type);
      }
      if (ev.type == SelectionRequest) {
        handle_selection_request(&ev.xselectionrequest);
        deadline = time(NULL) + 1;
      } else if (ev.type == SelectionClear) {
        /* done */
      }
    }
    usleep(20000);
  }
  XDestroyWindow(g_dpy, g_src);
  XCloseDisplay(g_dpy);
  free(g_payload);
  return 0;
}
