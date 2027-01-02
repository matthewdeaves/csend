/*
 * name_list.h -- a short list to choose one from. Each row has a number of
 * yours, and the choice stays with that number when rows come and go. Only
 * rows that changed are drawn.
 */
#ifndef NAME_LIST_H
#define NAME_LIST_H

#include <Lists.h>
#include <Windows.h>

#define NAME_LIST_ROWS 20
#define NAME_LIST_TEXT 64

typedef struct { short id; short size; char text[NAME_LIST_TEXT]; } NameRow;

typedef struct {
    WindowPtr  window;
    ListHandle list;
    Rect       frame;
    short      rows, newRows;
    NameRow    row[NAME_LIST_ROWS], newRow[NAME_LIST_ROWS];
} NameList;

Boolean NameListNew(NameList *nl, WindowPtr window, const Rect *frame);
void    NameListDispose(NameList *nl);

/* To say what it holds: NameListAdd for every row, then NameListShow. */
void    NameListAdd(NameList *nl, short id, const char *text);
void    NameListShow(NameList *nl);

/* The number of the chosen row, or -1. */
short   NameListChosen(const NameList *nl);
void    NameListChoose(NameList *nl, short id);

void    NameListClick(NameList *nl, Point where, short modifiers);
void    NameListDraw(NameList *nl);
void    NameListActivate(NameList *nl, Boolean active);
void    NameListResize(NameList *nl, const Rect *frame);

#endif
