/*
 * scroll_text.h -- a text that only grows at its end, in a window, with a
 * scroll bar: a talk, a log. Nothing here knows what the text is about.
 *
 * It never fills up. TextEdit holds 32,767 characters and no more rows than
 * fit a short in pixels, so the oldest whole lines go in time, and a line
 * saying so takes their place. Who has scrolled up keeps the rows he reads.
 *
 * Text is MacRoman; a line ends with a carriage return. Call it with any port
 * set: each call sets its own and puts yours back.
 */
#ifndef SCROLL_TEXT_H
#define SCROLL_TEXT_H

#include <ControlDefinitions.h>
#include <Controls.h>
#include <TextEdit.h>
#include <Windows.h>

#define SCROLL_TEXT_MOST    30000       /* characters */
#define SCROLL_TEXT_PENDING 4096

typedef struct {
    WindowPtr     window;
    TEHandle      text;
    ControlHandle bar;
    Rect          frame;        /* drawn around text and bar */
    const char   *goneNote;     /* stands for the lines that went */
    Boolean       active;
    Boolean       unread;       /* lines came below while he read further up */
    Boolean       catchingUp;   /* the last lines are in, but not in view yet */
    short         drawFrom, drawTo;     /* rows that are not drawn yet */
    long          pendingSize;
    char          pending[SCROLL_TEXT_PENDING];
} ScrollText;

/* The window's font is used. goneNote has no line end; it is not copied. */
Boolean ScrollTextNew(ScrollText *st, WindowPtr window, const Rect *frame, const char *goneNote);
void    ScrollTextDispose(ScrollText *st);

/* Add at the end. Nothing is shown before ScrollTextShow, so that lines that
   come together are drawn once. */
void    ScrollTextAdd(ScrollText *st, const char *text, long size);
void    ScrollTextShow(ScrollText *st);

/* The same in small pieces, for who has keys to answer meanwhile: lines go into
   the text, then the picture moves up once for all of them, then each new row
   is drawn. */
Boolean ScrollTextBusy(const ScrollText *st);   /* there is a piece to do */
/* One piece of the work. It puts all text in before it draws, or the other way
   round with paintFirst. True: what is in the text is on the screen. */
Boolean ScrollTextStep(ScrollText *st, Boolean paintFirst);

void    ScrollTextToEnd(ScrollText *st);        /* the next steps go to the last row */

void    ScrollTextDraw(ScrollText *st);                 /* in an update event */
void    ScrollTextActivate(ScrollText *st, Boolean active);
void    ScrollTextResize(ScrollText *st, const Rect *frame);

/* A click in the frame, in the window's coordinates. */
void    ScrollTextClick(ScrollText *st, Point where, Boolean extend);

/* Selected text, to copy it: select nothing when another text is clicked. */
Boolean ScrollTextHasSelection(const ScrollText *st);
void    ScrollTextDeselect(ScrollText *st);

#endif
