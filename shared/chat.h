/*
 * chat.h -- the chat itself, the same on every machine: who is here, what was
 * said, and what has not reached somebody yet. It talks to the network through
 * PeerTalk and to a person through a ChatScreen; it draws nothing.
 *
 * A line is kept until everyone it is for has confirmed it. If a link breaks,
 * the line is sent again when the link is back; if the person does not come
 * back, the writer is told which line may be missing. Nobody gets a line twice.
 *
 * All text here is UTF-8. One thread only.
 */
#ifndef CSEND_CHAT_H
#define CSEND_CHAT_H

#include <stddef.h>

#include "peertalk.h"

/* The longest line, in bytes. Longer text is for the caller to divide. */
#define CHAT_TEXT_MAX  3000

/* So many lines may be on their way to one person before he confirms the first. Few
   enough that an old Mac is not silent for long while it reads them, many enough
   that the sender does not wait most of the time. */
#define CHAT_AHEAD     10

/* Room for chat_name, its ending zero counted. */
#define CHAT_NAME_SIZE 56

/* Numbers of people run from 1 to this. */
#ifdef CSEND_CLASSIC
#define CHAT_PEOPLE    16
#else
#define CHAT_PEOPLE    PT_MAX_PEERS
#endif

#define CHAT_EVERYONE  0

typedef enum {
    CHAT_NEVER,     /* nobody has this number */
    CHAT_HERE,
    CHAT_CUT_OFF,   /* the link broke a moment ago; lines wait for him */
    CHAT_GONE,      /* was cut off and did not come back */
    CHAT_LEFT       /* quit csend */
} ChatPresence;

typedef enum {
    CHAT_OK = 0,        /* taken: it arrives, or the writer hears that not */
    CHAT_NOBODY,        /* for everyone, and nobody is here */
    CHAT_AWAY,          /* that person is not here */
    CHAT_FULL,          /* too much is waiting: try again after chat_poll */
    CHAT_TOO_LONG       /* over CHAT_TEXT_MAX */
} ChatResult;

/* What the chat tells a person. Called from chat_start, chat_poll, chat_say
   and chat_stop; the text is good until the call returns. None may be NULL. */
typedef struct {
    /* Somebody said something, to everyone or to this person only. */
    void (*line)(int from, int only_you, const char *text, size_t len);
    /* A plain sentence about the chat. */
    void (*notice)(const char *sentence);
    /* The list of people is not what it was. */
    void (*people)(void);
} ChatScreen;

/* `name` is what others see, at most 31 bytes. `run` has to differ from the
   last time the program ran here: a clock will do. Anything but PT_OK: the
   chat has not begun, and chat_why says why in plain words. */
PT_Status   chat_start(const char *name, unsigned long run, const ChatScreen *screen);
const char *chat_why(PT_Status status);

/* Call it all the time. `now` is any clock that counts milliseconds. 1:
   call again at once. What came is confirmed in turns of its own, as all in one
   would keep a typed letter waiting on a Mac SE. */
int         chat_poll(unsigned long now);
/* Not on a classic Mac: sleeps until the network has something, `input` can be
   read (then 1) or `ms` are over. chat_poll comes next in any case. */
int         chat_wait(int input, int ms);

/* Say something to CHAT_EVERYONE or to one person. */
ChatResult  chat_say(int to, const char *text, size_t len);

/* One plain sentence for what chat_say gave; "" for CHAT_OK. */
const char *chat_result(ChatResult result);

/* How many lines are still on their way to somebody. */
int         chat_waiting(void);

/* Would a line of CHAT_TEXT_MAX be taken now, or is too much waiting? */
int         chat_has_room(void);

/* Leave. Tells the writer of every line that is still waiting: to wait for
   them, call chat_poll until chat_waiting is 0. */
void        chat_stop(void);

/* A number stays with a person, also through a broken link or a restart of his
   program, until CHAT_PEOPLE others have come. */
ChatPresence chat_presence(int number);

/* Somebody to write to: here, or cut off a moment ago. */
int         chat_is_present(int number);

/* His name, with his address behind it if another person here, or this
   machine, has the same. Writes at most CHAT_NAME_SIZE bytes. */
const char *chat_name(int number, char *name);

#endif
