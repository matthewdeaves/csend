/*
 * text_field.h -- a few rows to write in, edited as in every Mac program:
 * mouse, arrows, cut, copy, paste, undo. It takes no more than it was told,
 * and says so instead of dropping anything.
 */
#ifndef TEXT_FIELD_H
#define TEXT_FIELD_H

#include <TextEdit.h>
#include <Windows.h>

#define TEXT_FIELD_MOST 1000        /* no field takes more characters */

typedef enum {
    kFieldUndo, kFieldCut, kFieldCopy, kFieldPaste, kFieldClear, kFieldSelectAll
} FieldCommand;

typedef struct { short size, from, to; char text[TEXT_FIELD_MOST]; } FieldState;

typedef struct {
    WindowPtr  window;
    TEHandle   text;
    Rect       frame;
    short      most;
    Boolean    typing;              /* the same undo takes all of it back */
    Boolean    canUndo;
    FieldState before;
} TextField;

Boolean TextFieldNew(TextField *f, WindowPtr window, const Rect *frame, short most);
void    TextFieldDispose(TextField *f);

/* False: it does not fit, and nothing was changed. */
Boolean TextFieldKey(TextField *f, char key);

/* TextEdit takes a Mac SE 40 ms and more for a letter. At the end of the text it
   can be seen at once: call this first, then TextFieldKey, which draws the same.
   False: nothing was drawn. */
Boolean TextFieldDrawAhead(TextField *f, char key);
Boolean TextFieldDo(TextField *f, FieldCommand command);

/* Copies all of it, at most TEXT_FIELD_MOST characters, without an ending
   zero; gives how many. */
short   TextFieldGet(const TextField *f, char *text);
void    TextFieldClear(TextField *f);       /* not to be undone */
void    TextFieldDropFront(TextField *f, short size);
short   TextFieldRoom(const TextField *f);  /* characters that still fit */
Boolean TextFieldHasSelection(const TextField *f);

void    TextFieldClick(TextField *f, Point where, Boolean extend);
void    TextFieldDraw(TextField *f);
void    TextFieldActivate(TextField *f, Boolean active);
void    TextFieldResize(TextField *f, const Rect *frame);

#endif
