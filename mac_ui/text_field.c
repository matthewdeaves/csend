#include "text_field.h"

#include <Memory.h>
#include <Quickdraw.h>
#include <Scrap.h>
#include <string.h>

#define MARGIN   3
#define IS_ARROW(key) ((key) >= 0x1C && (key) <= 0x1F)
#define BACKSPACE 8

static GrafPtr Use(const TextField *f)
{
    GrafPtr old;

    GetPort(&old);
    SetPort((GrafPtr)f->window);
    return old;
}

Boolean TextFieldNew(TextField *f, WindowPtr window, const Rect *frame, short most)
{
    GrafPtr old;
    Rect    inside = *frame;

    memset(f, 0, sizeof(*f));
    f->window = window;
    f->most = most < TEXT_FIELD_MOST ? most : TEXT_FIELD_MOST;
    InsetRect(&inside, MARGIN, MARGIN);
    old = Use(f);
    f->text = TENew(&inside, &inside);
    SetPort(old);
    if (!f->text)
        return false;
    TEAutoView(true, f->text);
    TextFieldResize(f, frame);
    return true;
}

void TextFieldDispose(TextField *f)
{
    if (f->text) TEDispose(f->text);
    f->text = NULL;
}

/* ----------------------------------------------------------------- undo */

static void Remember(const TextField *f, FieldState *state)
{
    state->size = TextFieldGet(f, state->text);
    state->from = (*f->text)->selStart;
    state->to = (*f->text)->selEnd;
}

static void WillChange(TextField *f, Boolean typing)
{
    if (!(typing && f->typing))
        Remember(f, &f->before);
    f->typing = typing;
    f->canUndo = true;
}

static void Undo(TextField *f)
{
    static FieldState now;      /* too large for a small stack */

    if (!f->canUndo)
        return;
    Remember(f, &now);
    TESetSelect(0, 32767, f->text);
    TEDelete(f->text);
    TEInsert(f->before.text, f->before.size, f->text);
    TESetSelect(f->before.from, f->before.to, f->text);
    f->before = now;
    f->typing = false;
}

/* -------------------------------------------------------------- changing */

static short Selected(const TextField *f)
{
    return (*f->text)->selEnd - (*f->text)->selStart;
}

short TextFieldRoom(const TextField *f)
{
    return f->most - (*f->text)->teLength;
}

Boolean TextFieldHasSelection(const TextField *f)
{
    return Selected(f) > 0;
}

Boolean TextFieldKey(TextField *f, char key)
{
    GrafPtr old;

    if (IS_ARROW(key))
        f->typing = false;
    else if (key == BACKSPACE) {
        if (!Selected(f) && (*f->text)->selStart == 0)
            return true;
        WillChange(f, true);
    } else {
        if (TextFieldRoom(f) + Selected(f) < 1)
            return false;
        WillChange(f, true);
    }
    old = Use(f);
    TEKey(key, f->text);
    TESelView(f->text);
    SetPort(old);
    return true;
}

static void ToScrap(void)
{
    ZeroScrap();
    TEToScrap();
}

Boolean TextFieldDo(TextField *f, FieldCommand command)
{
    GrafPtr old = Use(f);
    Boolean fits = true;

    switch (command) {
    case kFieldUndo:
        Undo(f);
        break;
    case kFieldCut:
        if (!Selected(f)) break;
        WillChange(f, false);
        TECut(f->text);
        ToScrap();
        break;
    case kFieldCopy:
        if (!Selected(f)) break;
        TECopy(f->text);
        ToScrap();
        break;
    case kFieldPaste:
        if (TEFromScrap() != noErr || TEGetScrapLength() == 0) break;
        fits = TEGetScrapLength() <= TextFieldRoom(f) + Selected(f);
        if (!fits) break;
        WillChange(f, false);
        TEPaste(f->text);
        break;
    case kFieldClear:
        if (!Selected(f)) break;
        WillChange(f, false);
        TEDelete(f->text);
        break;
    case kFieldSelectAll:
        TESetSelect(0, 32767, f->text);
        break;
    }
    TESelView(f->text);
    SetPort(old);
    return fits;
}

short TextFieldGet(const TextField *f, char *text)
{
    short size = (*f->text)->teLength;

    BlockMoveData(*(Handle)TEGetText(f->text), text, size);
    return size;
}

void TextFieldDropFront(TextField *f, short size)
{
    GrafPtr old = Use(f);

    TESetSelect(0, size, f->text);
    TEDelete(f->text);
    TESetSelect(32767, 32767, f->text);
    TESelView(f->text);
    f->typing = f->canUndo = false;
    SetPort(old);
}

void TextFieldClear(TextField *f)
{
    TextFieldDropFront(f, 32767);
}

/* ------------------------------------------------------ window and mouse */

void TextFieldClick(TextField *f, Point where, Boolean extend)
{
    GrafPtr old = Use(f);

    f->typing = false;
    TEClick(where, extend, f->text);
    SetPort(old);
}

void TextFieldDraw(TextField *f)
{
    GrafPtr old = Use(f);
    Rect    view = (*f->text)->viewRect;

    FrameRect(&f->frame);
    EraseRect(&view);
    TEUpdate(&view, f->text);
    SetPort(old);
}

void TextFieldActivate(TextField *f, Boolean active)
{
    if (active)
        TEActivate(f->text);
    else
        TEDeactivate(f->text);
}

void TextFieldResize(TextField *f, const Rect *frame)
{
    GrafPtr old = Use(f);
    Rect    inside = *frame;
    TEPtr   te = *f->text;

    f->frame = *frame;
    InsetRect(&inside, MARGIN, MARGIN);
    inside.bottom = inside.top + (inside.bottom - inside.top) / te->lineHeight * te->lineHeight;
    te->viewRect = inside;
    te->destRect = inside;
    TECalText(f->text);
    TESelView(f->text);
    SetPort(old);
}
