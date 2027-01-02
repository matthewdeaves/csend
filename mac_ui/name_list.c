#include "name_list.h"

#include <Fonts.h>
#include <Quickdraw.h>
#include <string.h>

static GrafPtr Use(const NameList *nl)
{
    GrafPtr old;

    GetPort(&old);
    SetPort((GrafPtr)nl->window);
    return old;
}

Boolean NameListNew(NameList *nl, WindowPtr window, const Rect *frame)
{
    Rect     inside = *frame, cells = { 0, 0, 0, 1 };
    Point    cell;
    FontInfo font;
    GrafPtr  old;

    memset(nl, 0, sizeof(*nl));
    nl->window = window;
    nl->frame = *frame;
    InsetRect(&inside, 1, 1);
    old = Use(nl);
    GetFontInfo(&font);
    cell.h = inside.right - inside.left;
    cell.v = font.ascent + font.descent + font.leading;
    nl->list = LNew(&inside, &cells, cell, 0, window, true, false, false, false);
    SetPort(old);
    if (!nl->list)
        return false;
    (*nl->list)->selFlags = lOnlyOne | lNoNilHilite;
    return true;
}

void NameListDispose(NameList *nl)
{
    if (nl->list) LDispose(nl->list);
    nl->list = NULL;
}

void NameListAdd(NameList *nl, short id, const char *text)
{
    NameRow *row;
    size_t   size = strlen(text);

    if (nl->newRows == NAME_LIST_ROWS)
        return;
    row = &nl->newRow[nl->newRows++];
    row->id = id;
    row->size = (short)(size < NAME_LIST_TEXT ? size : NAME_LIST_TEXT);
    memcpy(row->text, text, (size_t)row->size);
}

short NameListChosen(const NameList *nl)
{
    Cell cell = { 0, 0 };

    return LGetSelect(true, &cell, nl->list) && cell.v < nl->rows ? nl->row[cell.v].id : -1;
}

void NameListChoose(NameList *nl, short id)
{
    GrafPtr old = Use(nl);
    Cell    cell = { 0, 0 };

    for (cell.v = 0; cell.v < nl->rows; cell.v++)
        LSetSelect(nl->row[cell.v].id == id, cell, nl->list);
    SetPort(old);
}

static Boolean SameRow(const NameRow *a, const NameRow *b)
{
    return a->id == b->id && a->size == b->size && memcmp(a->text, b->text, (size_t)a->size) == 0;
}

void NameListShow(NameList *nl)
{
    short   chosen = NameListChosen(nl);
    GrafPtr old = Use(nl);
    Cell    cell = { 0, 0 };

    if (nl->newRows > nl->rows)
        LAddRow(nl->newRows - nl->rows, nl->rows, nl->list);
    else if (nl->newRows < nl->rows)
        LDelRow(nl->rows - nl->newRows, nl->newRows, nl->list);
    for (cell.v = 0; cell.v < nl->newRows; cell.v++) {
        const NameRow *row = &nl->newRow[cell.v];

        if (cell.v >= nl->rows || !SameRow(row, &nl->row[cell.v]))
            LSetCell(row->text, row->size, cell, nl->list);
        nl->row[cell.v] = *row;
    }
    nl->rows = nl->newRows;
    nl->newRows = 0;
    if (NameListChosen(nl) != chosen)
        NameListChoose(nl, chosen);
    SetPort(old);
}

void NameListClick(NameList *nl, Point where, short modifiers)
{
    GrafPtr old = Use(nl);

    LClick(where, modifiers, nl->list);
    SetPort(old);
}

void NameListDraw(NameList *nl)
{
    GrafPtr old = Use(nl);

    FrameRect(&nl->frame);
    LUpdate(nl->window->visRgn, nl->list);
    SetPort(old);
}

void NameListActivate(NameList *nl, Boolean active)
{
    LActivate(active, nl->list);
}

void NameListResize(NameList *nl, const Rect *frame)
{
    GrafPtr old = Use(nl);

    nl->frame = *frame;
    LSize(frame->right - frame->left - 2, frame->bottom - frame->top - 2, nl->list);
    SetPort(old);
}
