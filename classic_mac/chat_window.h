/*
 * chat_window.h -- the one window of csend on a classic Mac: who is here on
 * the left, what was said on the right, what is being written below. It joins
 * the chat (shared/chat.h) to the parts in mac_ui/, which know nothing of it.
 */
#ifndef CHAT_WINDOW_H
#define CHAT_WINDOW_H

#include <Events.h>
#include <Windows.h>

#include "chat.h"
#include "text_field.h"

extern WindowPtr gChatWindow;

Boolean ChatWindowOpen(void);       /* false: not enough memory */
void    ChatWindowClose(void);

/* Look for others. What goes wrong is said in the window. */
void    ChatWindowGoOnline(void);
Boolean ChatWindowIsOnline(void);

/* Let the chat do a piece of its work, and say how soon to call again: at once,
   soon while people are talking, or later. */
typedef enum { kBusy, kTalking, kQuiet } ChatWindowPace;
ChatWindowPace ChatWindowWork(void);

/* Lines are still on their way: give them a few seconds. False if the user
   would rather stay. */
Boolean ChatWindowMayQuit(void);

/* Says a line of MacRoman, and shows it if the chat has taken it. */
ChatResult ChatWindowSay(short to, const char *mac, short size);

void    ChatWindowKey(char key);
void    ChatWindowClick(const EventRecord *event);  /* in its content */
void    ChatWindowDraw(void);                       /* in an update event */
void    ChatWindowActivate(Boolean active);
void    ChatWindowGrow(Point where);
void    ChatWindowIdle(void);                       /* the blinking caret */
void    ChatWindowDo(FieldCommand command);
void    ChatWindowSave(void);                       /* the talk, as a file */

/* One sentence, in an alert. */
void    TellUser(const char *sentence);

#endif
