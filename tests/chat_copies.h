/* shared/chat.c keeps one chat for each program. A test of several machines in
   one program compiles it once for each, under a name of its own. */
#ifndef CHAT_COPIES_H
#define CHAT_COPIES_H

#include "chat.h"

typedef struct {
    PT_Status    (*start)(const char *, unsigned long, const ChatScreen *);
    void         (*poll)(unsigned long);
    ChatResult   (*say)(int, const char *, size_t);
    int          (*waiting)(void);
    int          (*has_room)(void);
    void         (*stop)(void);
    int          (*is_present)(int);
    const char  *(*name)(int, char *);
} ChatCopy;

extern const ChatCopy chat_copy0, chat_copy1, chat_copy2;

#endif
