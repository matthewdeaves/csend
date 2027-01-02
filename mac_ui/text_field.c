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

/* The letter does not fit into its row any more: its word goes to the next one.
   `left` is where the letter would be. */
static void DrawWordBelow(TextField *f, char key, short left, Rect caret)
{
    TEPtr te = *f->text;
    short row = te->lineStarts[te->nLines - 1], end = te->teLength, word = end;
    short height = te->lineHeight, size;
    char  text[256];

    if (end - row >= (short)sizeof(text))
        return;
    BlockMoveData(*te->hText + row, text, end - row);
    while (word > row && text[word - 1 - row] != ' ')
        word--;
    if (word == row)
        word = end;                     /* one long word: only the letter goes */
    size = end - word;
    if (caret.bottom + height > te->viewRect.bottom) {
        TEScroll(0, -height, f->text);
        OffsetRect(&caret, 0, -height);
    }
    caret.right = caret.left;
    caret.left -= TextWidth(text, word - row, size);
    EraseRect(&caret);
    MoveTo(left - TextWidth(text, 0, end - row), caret.top + height + (*f->text)->fontAscent);
    text[end - row] = key;
    DrawText(text, word - row, size + 1);
}

Boolean TextFieldDrawAhead(TextField *f, char key)
{
    TEPtr     te = *f->text;
    short     end = te->teLength, left = te->selRect.right, width;
    Rect      caret = te->selRect;        /* a line, before the next letter */
    char      last = end ? (*te->hText)[end - 1] : ' ';
    Rect      view = te->viewRect;
    GrafPtr   old;
    RgnHandle clip;

    if (!te->active || te->selStart != end || te->selEnd != end || last == '\r' ||
        (end > 0 ? te->lineStarts[te->nLines - 1] == end : key == BACKSPACE) ||
        caret.bottom > te->viewRect.bottom || caret.top < te->viewRect.top)
        return false;
    if (key != BACKSPACE && ((unsigned char)key < 0x20 || TextFieldRoom(f) < 1))
        return false;
    old = Use(f);
    clip = NewRgn();
    if (clip) {                         /* some letters reach a dot to the left */
        GetClip(clip);
        ClipRect(&view);
    }
    width = CharWidth(key == BACKSPACE ? last : key);
    te = *f->text;
    if (key == BACKSPACE) {
        caret.right = caret.left;
        caret.left = left - width;
        EraseRect(&caret);
    } else if (left + width < te->destRect.right) {
        MoveTo(left, caret.top + te->fontAscent);
        DrawText(&key, 0, 1);
    } else if (key != ' ')
        DrawWordBelow(f, key, left, caret);
    if (clip) {
        SetClip(clip);
        DisposeRgn(clip);
    }
    SetPort(old);
    return true;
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
