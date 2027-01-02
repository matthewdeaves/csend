#include "scroll_text.h"

#include <Memory.h>
#include <Quickdraw.h>
#include <string.h>

#include "text.h"

#define BAR_WIDTH  16
#define MARGIN     4
#define MOST_ROWS(rowHeight) (32000 / (rowHeight))
#define KEEP(most) ((most) - (most) / 4)    /* so that lines go seldom */

/* ------------------------------------------------------------- the port */

typedef struct { GrafPtr port; RgnHandle clip; } Saved;

/* With `hidden`, whatever TextEdit draws is not seen: for changes that leave
   the visible rows as they are, or that are drawn in one go afterwards. */
static void Begin(const ScrollText *st, Saved *saved, Boolean hidden)
{
    Rect nothing = { 0, 0, 0, 0 };

    GetPort(&saved->port);
    SetPort((GrafPtr)st->window);
    saved->clip = NULL;
    if (hidden) {
        saved->clip = NewRgn();
        GetClip(saved->clip);
        ClipRect(&nothing);
    }
}

static void End(const Saved *saved)
{
    if (saved->clip) {
        SetClip(saved->clip);
        DisposeRgn(saved->clip);
    }
    SetPort(saved->port);
}

/* ----------------------------------------------------------------- rows */

static short RowsInView(const ScrollText *st)
{
    const TEPtr te = *st->text;

    return (te->viewRect.bottom - te->viewRect.top) / te->lineHeight;
}

/* TextEdit counts no row behind a last carriage return: that is as wanted. */
static short LastTop(const ScrollText *st)
{
    short last = (*st->text)->nLines - RowsInView(st);

    return last > 0 ? last : 0;
}

static short Top(const ScrollText *st)
{
    const TEPtr te = *st->text;

    return (te->viewRect.top - te->destRect.top) / te->lineHeight;
}

/* Say which row is the first one seen, without drawing. */
static void SetTop(ScrollText *st, short top)
{
    TEPtr te = *st->text;
    short by = (Top(st) - top) * te->lineHeight;

    te->destRect.top += by;
    te->destRect.bottom += by;
}

static void ScrollTo(ScrollText *st, short top)
{
    short last = LastTop(st), by;

    if (top > last) top = last;
    if (top < 0) top = 0;
    by = Top(st) - top;
    if (by)
        TEScroll(0, by * (*st->text)->lineHeight, st->text);
    if (top == last)
        st->unread = false;
}

/* Drawing the bar takes a Mac SE 23 ms, as long as the line itself, so it is
   drawn at most once, and not at all while the box stays at the bottom. */
static void SetBar(ScrollText *st)
{
    short last = LastTop(st), top = Top(st);
    short oldLast = (*st->bar)->contrlMax, oldTop = (*st->bar)->contrlValue;

    (*st->bar)->contrlMax = last;
    (*st->bar)->contrlValue = top;
    if (oldLast > 0 && oldTop == oldLast && last > 0 && top == last)
        return;
    if (oldLast != last || oldTop != top)
        Draw1Control(st->bar);
}

static void DrawRows(ScrollText *st)
{
    Rect view = (*st->text)->viewRect;

    EraseRect(&view);
    TEUpdate(&view, st->text);
}

/* -------------------------------------------------------- adding, losing */

/* More rows than `size` characters can make: each return may end one, and the
   narrowest row still holds some. */
static short RowsFor(const ScrollText *st, const char *text, long size)
{
    const TEPtr te = *st->text;
    long        i, rows = 1 + size * 4 / (te->destRect.right - te->destRect.left) * 4;

    for (i = 0; i < size; i++)
        rows += text[i] == '\r';
    return (short)rows;
}

/* How much has to go from the front before `size` characters fit. */
static long Excess(const ScrollText *st, long size, short rows)
{
    const TEPtr te = *st->text;
    short       most = MOST_ROWS(te->lineHeight);
    long        least = 0;

    if ((long)te->teLength + size > SCROLL_TEXT_MOST)
        least = te->teLength + size - KEEP(SCROLL_TEXT_MOST);
    if (te->nLines + rows > most) {
        short row = te->nLines + rows - KEEP(most);

        if (row > te->nLines) row = te->nLines;
        if (te->lineStarts[row] > least) least = te->lineStarts[row];
    }
    return least;
}

static void Replace(ScrollText *st, long from, long to, const char *with, long size)
{
    TESetSelect(from, to, st->text);
    TEDelete(st->text);
    TEInsert(with, size, st->text);
}

/* Drop the oldest lines. The rows that are seen stay, if they are still there:
   true. Else the view has to be drawn again. Nothing is drawn here. */
static Boolean DropOldest(ScrollText *st, long least)
{
    Handle  chars = (Handle)TEGetText(st->text);
    short   before = (*st->text)->nLines, top = Top(st);
    long    cut = text_whole_lines(*chars, (*st->text)->teLength, least, '\r');
    char    note[256];
    size_t  size = strlen(st->goneNote);

    BlockMoveData(st->goneNote, note, (long)size);
    note[size] = '\r';
    Replace(st, 0, cut, note, (long)size + 1);
    top -= before - (*st->text)->nLines;
    SetTop(st, top > 0 ? top : 0);
    return top > 0;
}

/* First piece of showing lines: put them into the text. Rows that TextEdit has
   to move up are left for the second piece. */
static void Insert(ScrollText *st)
{
    Saved   saved;
    short   from = (*st->text)->selStart, to = (*st->text)->selEnd;
    long    size = st->pendingSize, least, length;
    Boolean following = st->catchingUp || Top(st) >= LastTop(st), redraw = false;
    short   rows;
    Boolean plain;
    Rect    nothing = { 0, 0, 0, 0 };

    st->pendingSize = 0;
    rows = RowsFor(st, st->pending, size);
    least = Excess(st, size, rows);

    Begin(st, &saved, true);
    if (least > 0) {
        length = (*st->text)->teLength;
        redraw = !DropOldest(st, least) || following;
        length -= (*st->text)->teLength;
        from = from > length ? from - (short)length : 0;
        to = to > length ? to - (short)length : 0;
    }
    /* In a view that is not full yet TextEdit draws the new rows by itself.
       With a selection it would also draw that anew, so then we do it. */
    plain = !(*st->text)->active;
    if (following && !plain && (*st->text)->nLines < RowsInView(st))
        redraw = true;
    TESetSelect(32767, 32767, st->text);
    if (plain && !redraw)
        SetClip(saved.clip);
    TEInsert(st->pending, size, st->text);
    ClipRect(&nothing);
    TESetSelect(from, to, st->text);
    if (following && LastTop(st) - Top(st) >= RowsInView(st))
        redraw = true;                  /* nothing that is seen stays */
    if (following && redraw)
        SetTop(st, LastTop(st));
    End(&saved);

    st->unread = !following;
    st->catchingUp = following && !redraw && Top(st) < LastTop(st);
    Begin(st, &saved, false);
    if (redraw)
        DrawRows(st);
    if (!st->catchingUp)
        SetBar(st);
    End(&saved);
}

Boolean ScrollTextStep(ScrollText *st)
{
    Saved saved;

    if (st->catchingUp) {
        st->catchingUp = false;
        Begin(st, &saved, false);
        ScrollTo(st, LastTop(st));
        SetBar(st);
        End(&saved);
    } else if (st->pendingSize)
        Insert(st);
    return st->catchingUp;
}

void ScrollTextShow(ScrollText *st)
{
    do
        ScrollTextStep(st);
    while (st->catchingUp || st->pendingSize);
}

void ScrollTextToEnd(ScrollText *st)
{
    Saved saved;

    ScrollTextShow(st);
    Begin(st, &saved, false);
    ScrollTo(st, LastTop(st));
    SetBar(st);
    End(&saved);
}

void ScrollTextAdd(ScrollText *st, const char *text, long size)
{
    while (size > 0) {
        long some = SCROLL_TEXT_PENDING - st->pendingSize;

        if (some > size) some = size;
        BlockMoveData(text, st->pending + st->pendingSize, some);
        st->pendingSize += some;
        text += some;
        size -= some;
        if (st->pendingSize == SCROLL_TEXT_PENDING)
            ScrollTextShow(st);
    }
}

/* ------------------------------------------------------ window and mouse */

static void Places(const ScrollText *st, Rect *text, Rect *bar)
{
    *bar = st->frame;
    bar->left = bar->right - BAR_WIDTH;
    *text = st->frame;
    text->right = bar->left;
    InsetRect(text, MARGIN, MARGIN);
}

Boolean ScrollTextNew(ScrollText *st, WindowPtr window, const Rect *frame, const char *goneNote)
{
    Saved saved;
    Rect  text, bar;

    memset(st, 0, sizeof(*st));
    st->window = window;
    st->frame = *frame;
    st->goneNote = goneNote;
    Places(st, &text, &bar);
    Begin(st, &saved, false);
    st->text = TENew(&text, &text);
    if (st->text)
        st->bar = NewControl(window, &bar, "\p", true, 0, 0, 0, scrollBarProc, (long)st);
    End(&saved);
    if (!st->bar) {
        ScrollTextDispose(st);
        return false;
    }
    ScrollTextResize(st, frame);
    return true;
}

void ScrollTextDispose(ScrollText *st)
{
    if (st->text) TEDispose(st->text);
    if (st->bar) DisposeControl(st->bar);
    st->text = NULL;
    st->bar = NULL;
}

void ScrollTextResize(ScrollText *st, const Rect *frame)
{
    Saved   saved;
    Rect    text, bar;
    TEPtr   te;
    Boolean following;

    ScrollTextShow(st);
    following = Top(st) >= LastTop(st);

    st->frame = *frame;
    Places(st, &text, &bar);
    Begin(st, &saved, true);
    te = *st->text;
    text.bottom = text.top + (text.bottom - text.top) / te->lineHeight * te->lineHeight;
    te->viewRect = text;
    te->destRect = text;
    TECalText(st->text);
    SetTop(st, following ? LastTop(st) : 0);
    MoveControl(st->bar, bar.left, bar.top);
    SizeControl(st->bar, bar.right - bar.left, bar.bottom - bar.top);
    SetBar(st);
    End(&saved);
}

void ScrollTextDraw(ScrollText *st)
{
    Saved saved;

    Begin(st, &saved, false);
    FrameRect(&st->frame);
    DrawRows(st);
    End(&saved);
}

void ScrollTextActivate(ScrollText *st, Boolean active)
{
    st->active = active;
    HiliteControl(st->bar, active ? 0 : 255);
    if (!active)
        TEDeactivate(st->text);
}

static pascal void WhileHeld(ControlHandle bar, short part)
{
    ScrollText *st = (ScrollText *)GetControlReference(bar);
    short       by = RowsInView(st) - 1;

    switch (part) {
    case kControlUpButtonPart:   by = -1; break;
    case kControlDownButtonPart: by = 1; break;
    case kControlPageUpPart:     by = -by; break;
    case kControlPageDownPart:   break;
    default:                     return;
    }
    ScrollTo(st, Top(st) + by);
    SetBar(st);
}

static void ClickBar(ScrollText *st, Point where)
{
    static ControlActionUPP held = NULL;
    ControlHandle           bar;
    short                   part = FindControl(where, st->window, &bar);

    if (!held)
        held = NewControlActionUPP(WhileHeld);
    if (part == kControlIndicatorPart) {
        if (TrackControl(st->bar, where, NULL))
            ScrollTo(st, GetControlValue(st->bar));
        SetBar(st);
    } else if (part)
        TrackControl(st->bar, where, held);
}

void ScrollTextClick(ScrollText *st, Point where, Boolean extend)
{
    Saved saved;
    Rect  bar = (*st->bar)->contrlRect, view = (*st->text)->viewRect;

    ScrollTextShow(st);
    Begin(st, &saved, false);
    if (PtInRect(where, &bar))
        ClickBar(st, where);
    else if (PtInRect(where, &view)) {
        TEActivate(st->text);
        TEClick(where, extend, st->text);
    }
    End(&saved);
}

Boolean ScrollTextHasSelection(const ScrollText *st)
{
    return (*st->text)->selStart < (*st->text)->selEnd;
}

void ScrollTextDeselect(ScrollText *st)
{
    TESetSelect(32767, 32767, st->text);
    TEDeactivate(st->text);
}
