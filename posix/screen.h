/*
 * screen.h -- how csend speaks to whoever runs it in a terminal: in words, or
 * as JSON for a program that drives it. Both take the same calls.
 */
#ifndef CSEND_SCREEN_H
#define CSEND_SCREEN_H

#include "chat.h"

typedef struct {
    ChatScreen chat;                        /* what the chat itself tells */
    void (*hello)(const char *name);        /* the first thing said */
    void (*failed)(const char *why);        /* csend cannot go on */
    void (*list)(void);                     /* the people, asked for */
    void (*help)(void);
    void (*target)(int to);                 /* who typed lines go to now */
    /* An answer to what was typed: done, or why not. `id` is what a program
       gave with its command, "" without one. */
    void (*done)(const char *id);
    void (*refused)(const char *id, const char *why);
    void (*goodbye)(void);
} Screen;

extern const Screen screen_words, screen_json;

#endif
