#include "chat.h"

#include <stdio.h>
#include <string.h>

#include "clog.h"
#include "text.h"

/* csend of another generation is left alone: the wire has changed. */
#define APP_ID      "csend 1"

/* Messages. Numbers go highest byte first.
   LINES: one or more times: size of what follows (2), run (4), number (4), who
          it is for (1), the text in UTF-8. Together, as a message of its own
          for each of many lines costs an old Mac as much as the lines.
   GOT:   run (4), number (4): every line up to this one has been shown */
#define MSG_LINES   1
#define MSG_GOT     2
#define HEAD_SIZE   9
#define GOT_SIZE    8
#define FOR_ALL     0
#define FOR_YOU     1

#define ALONE_MS    10000UL     /* then say what to look at */
#define STUCK_MS    3000UL      /* for the store to stay full of the same lines */
#define QUOTE_BYTES 60

#ifdef CSEND_CLASSIC
#define STORE_BYTES 24576UL
#else
#define STORE_BYTES 1048576UL
#endif

typedef struct {
    PT_Peer      *peer;         /* NULL when PeerTalk does not know him */
    unsigned long ip;
    unsigned long run;          /* of his program */
    unsigned long heard;        /* the last line we have from that run */
    unsigned long left_order;   /* higher: left later */
    ChatPresence  presence;
    ChatPresence  told;         /* what the writer has been told */
    int           owes_got;     /* a GOT is to be sent */
    int           ahead;        /* so many lines may be on their way to him */
    char          name[32];
} Person;

/* A line that somebody has not confirmed. The message follows it. */
typedef struct {
    unsigned long number;
    unsigned long want;         /* a bit for each person who has not got it */
    unsigned long sent;         /* ... to whom it has gone on this link */
    unsigned long size;         /* of the message */
} Kept;

static struct {
    PT_Context   *ctx;
    ChatScreen    screen;
    char          name[32];
    unsigned long run;
    unsigned long number;       /* of the last line */
    unsigned long departures;
    unsigned long began;
    unsigned long stuck_line, stuck_since;  /* the oldest line, store full */
    int           clock_runs, met_somebody, somebody_near, hinted, listening;
    int           unsent, confirmed, changed;
    Person        person[CHAT_PEOPLE];
} g;

/* unsigned long, so that every Kept lies where the processor wants it */
static unsigned long g_store[STORE_BYTES / sizeof(unsigned long)];
static unsigned long g_stored;  /* bytes */

/* Only so many before his first answer: when several people paste at the same
   time, an old Mac has to read what all of them sent in one go. */
#define AHEAD_FIRST 4

#define STORE       ((char *)g_store)
#define BIT(i)      (1UL << (i))

/* ------------------------------------------------------------ the store */

static unsigned long span(unsigned long size)
{
    unsigned long unit = sizeof(unsigned long);

    return sizeof(Kept) + (size + unit - 1) / unit * unit;
}

static Kept *kept_at(unsigned long at)
{
    return at < g_stored ? (Kept *)(void *)(STORE + at) : NULL;
}

static unsigned char *message_of(Kept *kept)
{
    return (unsigned char *)(kept + 1);
}

#define EACH_KEPT(at, kept) \
    for ((at) = 0; ((kept) = kept_at(at)) != NULL; (at) += span((kept)->size))

/* Drop what everyone has. */
static void tidy_store(void)
{
    unsigned long at, to = 0, size;
    Kept         *kept;

    for (at = 0; (kept = kept_at(at)) != NULL; at += size) {
        size = span(kept->size);
        if (kept->want) {
            if (to != at)
                memmove(STORE + to, kept, (size_t)size);
            to += size;
        }
    }
    g_stored = to;
}

static int room_for(unsigned long size)
{
    return STORE_BYTES - g_stored >= span(size);
}

int chat_has_room(void)
{
    return room_for(HEAD_SIZE + CHAT_TEXT_MAX);
}

int chat_waiting(void)
{
    unsigned long at;
    Kept         *kept;
    int           n = 0;

    EACH_KEPT(at, kept)
        n += kept->want != 0;
    return n;
}

/* ------------------------------------------------------------- numbers */

static void put4(unsigned char *p, unsigned long n)
{
    p[0] = (unsigned char)(n >> 24);
    p[1] = (unsigned char)(n >> 16);
    p[2] = (unsigned char)(n >> 8);
    p[3] = (unsigned char)n;
}

static unsigned long get4(const unsigned char *p)
{
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) |
           ((unsigned long)p[2] << 8) | p[3];
}

/* -------------------------------------------------------------- people */

ChatPresence chat_presence(int number)
{
    if (number < 1 || number > CHAT_PEOPLE)
        return CHAT_NEVER;
    return g.person[number - 1].presence;
}

int chat_is_present(int number)
{
    ChatPresence presence = chat_presence(number);

    return presence == CHAT_HERE || presence == CHAT_CUT_OFF;
}

static int shares_name(int index)
{
    int i;

    if (strcmp(g.person[index].name, g.name) == 0)
        return 1;
    for (i = 0; i < CHAT_PEOPLE; i++)
        if (i != index && chat_is_present(i + 1) &&
            strcmp(g.person[index].name, g.person[i].name) == 0)
            return 1;
    return 0;
}

const char *chat_name(int number, char *name)
{
    const Person *p;
    char          address[20];

    name[0] = '\0';
    if (chat_presence(number) == CHAT_NEVER)
        return name;
    p = &g.person[number - 1];
    sprintf(address, "%lu.%lu.%lu.%lu", (p->ip >> 24) & 255, (p->ip >> 16) & 255,
            (p->ip >> 8) & 255, p->ip & 255);
    if (p->name[0] == '\0')
        strcpy(name, address);
    else if (shares_name(number - 1))
        sprintf(name, "%s (%s)", p->name, address);
    else
        strcpy(name, p->name);
    return name;
}

/* Who a link belongs to. A place may have gone to somebody else since. */
static Person *person_of(PT_Peer *peer)
{
    Person *p = (Person *)PT_GetPeerData(peer);

    return p && p->peer == peer ? p : NULL;
}

static int index_of(const Person *p)
{
    return (int)(p - g.person);
}

/* The person at this address, or a place for a new one: a free one, else that
   of whoever left first. There is one, as PeerTalk links no more people. */
static Person *person_at(unsigned long ip)
{
    Person *place = NULL;
    int     i;

    for (i = 0; i < CHAT_PEOPLE; i++) {
        Person *p = &g.person[i];

        if (p->presence != CHAT_NEVER && p->ip == ip)
            return p;
        if (chat_is_present(i + 1))
            continue;
        if (!place || (place->presence != CHAT_NEVER &&
                       (p->presence == CHAT_NEVER || p->left_order < place->left_order)))
            place = p;
    }
    if (place) {
        memset(place, 0, sizeof(*place));
        place->ip = ip;
    }
    return place;
}

/* Nothing that went on the old link counts as sent on a new one. */
static void forget_sent(Person *p)
{
    unsigned long at;
    Kept         *kept;

    EACH_KEPT(at, kept)
        kept->sent &= ~BIT(index_of(p));
    g.unsent = 1;
    p->ahead = AHEAD_FIRST;
}

/* ------------------------------------------------- what PeerTalk tells */

static void on_connected(PT_Peer *peer, void *user_data)
{
    Person *p = person_at(PT_GetPeerIP(peer));
    size_t  len;

    (void)user_data;
    if (!p) {
        CLOG_ERR("No place for %s", PT_GetPeerAddress(peer));
        return;
    }
    strncpy(p->name, PT_GetPeerName(peer), sizeof(p->name) - 1);
    p->name[sizeof(p->name) - 1] = '\0';
    len = text_clean(p->name, strlen(p->name));
    p->name[len] = '\0';
    p->peer = peer;
    p->presence = CHAT_HERE;
    p->owes_got = 0;
    PT_SetPeerData(peer, p);
    forget_sent(p);
    g.met_somebody = 1;
    g.changed = 1;
}

static void on_disconnected(PT_Peer *peer, PT_DisconnectReason reason, void *user_data)
{
    Person *p = person_of(peer);

    (void)user_data;
    if (!p)
        return;
    p->presence = reason == PT_QUIT ? CHAT_LEFT : CHAT_CUT_OFF;
    p->left_order = ++g.departures;
    forget_sent(p);
    g.changed = 1;
}

static void on_lost(PT_Peer *peer, void *user_data)
{
    Person *p = person_of(peer);

    (void)user_data;
    if (!p)
        return;
    p->peer = NULL;
    if (p->presence == CHAT_CUT_OFF) {
        p->presence = CHAT_GONE;
        g.changed = 1;
    }
}

static void one_line(Person *p, const unsigned char *bytes, size_t len)
{
    static char   text[PT_MAX_MESSAGE_SIZE];
    unsigned long run = get4(bytes), number = get4(bytes + 4);

    if (run != p->run) {
        p->run = run;
        p->heard = 0;
    }
    p->owes_got = 1;
    if (number <= p->heard)     /* sent again, as our GOT was lost */
        return;
    p->heard = number;
    len -= HEAD_SIZE;
    memcpy(text, bytes + HEAD_SIZE, len);
    len = text_clean(text, len);
    g.screen.line(index_of(p) + 1, bytes[8] == FOR_YOU, text, len);
}

static void on_lines(PT_Peer *peer, unsigned char type, const void *data, size_t len,
                     void *user_data)
{
    const unsigned char *bytes = (const unsigned char *)data;
    Person              *p = person_of(peer);

    (void)type;
    (void)user_data;
    while (p && len >= 2) {
        size_t size = (size_t)bytes[0] << 8 | bytes[1];

        if (size < HEAD_SIZE || size > len - 2)
            return;
        one_line(p, bytes + 2, size);
        bytes += 2 + size;
        len -= 2 + size;
    }
}

static void on_got(PT_Peer *peer, unsigned char type, const void *data, size_t len,
                   void *user_data)
{
    const unsigned char *bytes = (const unsigned char *)data;
    Person              *p = person_of(peer);
    unsigned long        at, number;
    Kept                *kept;

    (void)type;
    (void)user_data;
    if (!p || len < GOT_SIZE || get4(bytes) != g.run)
        return;
    number = get4(bytes + 4);
    p->ahead = AHEAD_FIRST;
    EACH_KEPT(at, kept)
        if (kept->number <= number)
            kept->want &= ~BIT(index_of(p));
        else if (kept->want & BIT(index_of(p)))
            p->ahead = CHAT_AHEAD;          /* many are waiting, and he keeps up */
    g.confirmed = 1;
}

static void on_error(PT_Peer *peer, PT_Status error, const char *description, void *user_data)
{
    (void)user_data;
    CLOG_WARN("PeerTalk, %s: %s (%d)", peer ? PT_GetPeerAddress(peer) : "here",
              description, (int)error);
    if (error == PT_ERR_NO_ROOM && !peer)
        g.screen.notice("There are more people on the network than this machine can hold.");
}

/* ------------------------------------------------------------- sending */

/* Offer each person what he has not been sent, in order. One whose queue is
   full holds up nobody else. */
static void send_kept(void)
{
    static unsigned char message[PT_MAX_MESSAGE_SIZE];
    int                  i;

    g.unsent = 0;
    for (i = 0; i < CHAT_PEOPLE; i++) {
        Person       *p = &g.person[i];
        unsigned long at, last = 0;
        Kept         *kept;
        size_t        size = 0;
        int           ahead = 0;

        if (p->presence != CHAT_HERE)
            continue;
        EACH_KEPT(at, kept) {
            if (!(kept->want & BIT(i)))
                continue;
            if (ahead++ == p->ahead || size + 2 + kept->size > sizeof(message)) {
                g.unsent = 1;       /* the rest when he has confirmed some */
                break;
            }
            if (kept->sent & BIT(i))
                continue;
            message[size] = (unsigned char)(kept->size >> 8);
            message[size + 1] = (unsigned char)kept->size;
            memcpy(message + size + 2, message_of(kept), (size_t)kept->size);
            size += 2 + (size_t)kept->size;
            last = kept->number;
        }
        if (!size)
            continue;
        if (PT_Send(g.ctx, p->peer, MSG_LINES, message, size) != PT_OK) {
            g.unsent = 1;           /* his queue is full, or the link just went */
            continue;
        }
        EACH_KEPT(at, kept)
            if (kept->number <= last && (kept->want & BIT(i)))
                kept->sent |= BIT(i);
    }
}

static int owes_got(void)
{
    int i;

    for (i = 0; i < CHAT_PEOPLE; i++)
        if (g.person[i].owes_got && g.person[i].presence == CHAT_HERE)
            return 1;
    return 0;
}

/* To one person in a turn: it takes a Mac SE 18 ms for each, and a typed letter
   would have to wait for all. 0: nobody, or his queue is full. */
static int send_got(void)
{
    static int    last;
    unsigned char message[GOT_SIZE];
    int           k;

    for (k = 1; k <= CHAT_PEOPLE; k++) {
        int     i = (last + k) % CHAT_PEOPLE;
        Person *p = &g.person[i];

        if (!p->owes_got || p->presence != CHAT_HERE)
            continue;
        put4(message, p->run);
        put4(message + 4, p->heard);
        last = i;
        if (PT_Send(g.ctx, p->peer, MSG_GOT, message, GOT_SIZE) != PT_OK)
            return 0;
        p->owes_got = 0;
        return 1;
    }
    return 0;
}

ChatResult chat_say(int to, const char *text, size_t len)
{
    unsigned long  want = 0;
    unsigned char *message;
    Kept          *kept;
    int            i;

    if (len > CHAT_TEXT_MAX)
        return CHAT_TOO_LONG;
    for (i = 0; i < CHAT_PEOPLE; i++)
        if (chat_is_present(i + 1) && (to == CHAT_EVERYONE || to == i + 1))
            want |= BIT(i);
    if (!g.ctx || !want)
        return to == CHAT_EVERYONE ? CHAT_NOBODY : CHAT_AWAY;
    if (!room_for(HEAD_SIZE + len))
        return CHAT_FULL;

    kept = (Kept *)(void *)(STORE + g_stored);
    kept->number = ++g.number;
    kept->want = want;
    kept->sent = 0;
    message = message_of(kept);
    put4(message, g.run);
    put4(message + 4, kept->number);
    message[8] = to == CHAT_EVERYONE ? FOR_ALL : FOR_YOU;
    memcpy(message + HEAD_SIZE, text, len);
    kept->size = HEAD_SIZE + text_clean((char *)message + HEAD_SIZE, len);
    g_stored += span(kept->size);
    send_kept();
    return CHAT_OK;
}

const char *chat_result(ChatResult result)
{
    switch (result) {
    case CHAT_OK:       return "";
    case CHAT_NOBODY:   return "Not sent: nobody else is here yet.";
    case CHAT_AWAY:     return "Not sent: that person is not here.";
    case CHAT_FULL:     return "Not sent yet: too many lines are waiting. Try again in a moment.";
    case CHAT_TOO_LONG: return "Not sent: the line is too long.";
    }
    return "Not sent.";
}

/* ------------------------------------------------- telling the writer */

static int waiting_for(int index, const Kept **first)
{
    unsigned long at;
    Kept         *kept;
    int           n = 0;

    *first = NULL;
    EACH_KEPT(at, kept)
        if (kept->want & BIT(index)) {
            if (n++ == 0)
                *first = kept;
        }
    return n;
}

/* He will not get what is still waiting for him: say so, and let go of it. */
static void give_up(int index, char *sentence)
{
    const Kept   *first;
    unsigned long at;
    Kept         *kept;
    char          name[CHAT_NAME_SIZE];
    int           n = waiting_for(index, &first);

    if (n > 0) {
        const char *text = (const char *)(first + 1) + HEAD_SIZE;
        size_t      len = (size_t)first->size - HEAD_SIZE;
        size_t      some = text_cut(text, len, QUOTE_BYTES);

        sentence += strlen(sentence);
        sentence += sprintf(sentence, " %s may not have got ", chat_name(index + 1, name));
        if (n == 1)
            sentence += sprintf(sentence, "your line: ");
        else
            sentence += sprintf(sentence, "your last %d lines, from this one on: ", n);
        memcpy(sentence, text, some);
        strcpy(sentence + some, some < len ? "..." : "");
    }
    EACH_KEPT(at, kept)
        kept->want &= ~BIT(index);
    g.confirmed = 1;
}

static void tell_about(int index)
{
    Person     *p = &g.person[index];
    const Kept *first;
    char        sentence[320], name[CHAT_NAME_SIZE];
    int         n;

    chat_name(index + 1, name);
    sentence[0] = '\0';
    switch (p->presence) {
    case CHAT_HERE:
        sprintf(sentence, "%s is %s.", name, p->told == CHAT_NEVER ? "here" : "back");
        break;
    case CHAT_CUT_OFF:
        n = waiting_for(index, &first);
        sprintf(sentence, "The link to %s is cut.", name);
        if (n == 1)
            strcat(sentence, " Your last line will go when it is back.");
        else if (n > 1)
            sprintf(sentence + strlen(sentence),
                    " Your last %d lines will go when it is back.", n);
        break;
    case CHAT_GONE:
    case CHAT_LEFT:
        sprintf(sentence, p->presence == CHAT_LEFT ? "%s has left." : "%s has not come back.",
                name);
        give_up(index, sentence);
        break;
    case CHAT_NEVER:
        return;
    }
    p->told = p->presence;
    g.screen.notice(sentence);
}

static void tell_changes(void)
{
    int i;

    g.changed = 0;
    for (i = 0; i < CHAT_PEOPLE; i++)
        if (g.person[i].told != g.person[i].presence)
            tell_about(i);
    g.screen.people();
}

static void tell_if_alone(unsigned long now)
{
    if (!g.clock_runs) {
        g.clock_runs = 1;
        g.began = now;
    }
    if (!g.somebody_near && PT_GetPeerCount(g.ctx) > 0) {
        g.somebody_near = 1;        /* give the link its time */
        g.began = now;
    }
    if (g.hinted || g.met_somebody || now - g.began < ALONE_MS)
        return;
    g.hinted = 1;
    if (PT_GetPeerCount(g.ctx) > 0)
        g.screen.notice("Somebody is on the network, but the link to them does not come about. "
                        "Does a firewall on one of the machines block csend?");
    else
        g.screen.notice("Nobody found so far. Is csend open on the other machine, and are both "
                        "on the same network? They will be found as soon as they are.");
}

/* The store is full and its oldest line does not move: who keeps it there goes
   without, so that the others can go on. PeerTalk cuts off who is silent for
   eight seconds; until then a slow one gets his time. */
static void let_go_of_silent(unsigned long now)
{
    const Kept *oldest = kept_at(0);
    int         i;

    if (chat_has_room() || oldest->number != g.stuck_line) {
        g.stuck_line = oldest ? oldest->number : 0;
        g.stuck_since = now;
        return;
    }
    if (now - g.stuck_since < STUCK_MS)
        return;
    for (i = 0; i < CHAT_PEOPLE; i++)
        if ((oldest->want & BIT(i)) && g.person[i].presence != CHAT_HERE) {
            char sentence[320], name[CHAT_NAME_SIZE];

            sprintf(sentence, "%s is still cut off.", chat_name(i + 1, name));
            give_up(i, sentence);
            g.screen.notice(sentence);
        }
}

static void tell_if_listening(void)
{
    if (g.listening || !PT_IsListening(g.ctx))
        return;
    g.listening = 1;
    g.screen.notice("The network port is free now.");
}

/* ------------------------------------------------------- start and end */

const char *chat_why(PT_Status status)
{
    switch (status) {
    case PT_ERR_NO_NETWORK:
        return "This Mac has no network yet. Look at the MacTCP or TCP/IP control panel: "
               "it needs a connection and an address.";
    case PT_ERR_PORT_TAKEN:
        return "Another program uses csend's network port. Is csend open twice?";
    case PT_ERR_NO_MEMORY:
        return "There is not enough memory. Quit other programs, or give csend more in the "
               "Finder (Get Info).";
    default:
        return PT_ErrorString(status);
    }
}

PT_Status chat_start(const char *name, unsigned long run, const ChatScreen *screen)
{
    PT_Status status;

    memset(&g, 0, sizeof(g));
    g_stored = 0;
    g.screen = *screen;
    g.run = run;
    strncpy(g.name, name, sizeof(g.name) - 1);

    status = PT_Init(&g.ctx, g.name);
    if (status == PT_OK)
        status = PT_SetAppID(g.ctx, APP_ID);
    if (status != PT_OK) {
        PT_Shutdown(g.ctx);
        g.ctx = NULL;
        return status;
    }
    PT_RegisterMessage(g.ctx, MSG_LINES, PT_RELIABLE);
    PT_RegisterMessage(g.ctx, MSG_GOT, PT_RELIABLE);
    PT_OnConnected(g.ctx, on_connected, NULL);
    PT_OnDisconnected(g.ctx, on_disconnected, NULL);
    PT_OnPeerLost(g.ctx, on_lost, NULL);
    PT_OnMessage(g.ctx, MSG_LINES, on_lines, NULL);
    PT_OnMessage(g.ctx, MSG_GOT, on_got, NULL);
    PT_OnError(g.ctx, on_error, NULL);

    status = PT_StartDiscovery(g.ctx);
    g.listening = status == PT_OK;
    if (status == PT_ERR_PORT_TAKEN) {  /* PeerTalk asks again by itself */
        g.screen.notice(chat_why(status));
        g.screen.notice("csend tries again every few seconds.");
    } else if (status != PT_OK) {
        PT_Shutdown(g.ctx);
        g.ctx = NULL;
        return status;
    }
    PT_EnableAutoMesh(g.ctx, 1);
    return PT_OK;
}

#ifndef CSEND_CLASSIC
int chat_wait(int input, int ms)
{
    return PT_Wait(g.ctx, input, ms);
}
#endif

int chat_poll(unsigned long now)
{
    if (!g.ctx)
        return 0;
    if (send_got())
        return 1;
    PT_Poll(g.ctx);
    if (g.unsent)
        send_kept();
    if (g.changed)
        tell_changes();
    let_go_of_silent(now);
    if (g.confirmed) {
        g.confirmed = 0;
        tidy_store();
    }
    tell_if_alone(now);
    tell_if_listening();
    return owes_got();
}

void chat_stop(void)
{
    const Kept *first;
    int         i;

    if (!g.ctx)
        return;
    for (i = 0; i < CHAT_PEOPLE; i++)
        send_got();
    for (i = 0; i < CHAT_PEOPLE; i++)
        if (waiting_for(i, &first) > 0) {
            char sentence[320] = "";

            give_up(i, sentence);
            g.screen.notice(sentence + 1);
        }
    while (PT_Leave(g.ctx)) {           /* what was sent last still goes out */
#ifndef CSEND_CLASSIC
        PT_Wait(g.ctx, -1, 100);
#endif
        PT_Poll(g.ctx);
    }
    PT_Shutdown(g.ctx);
    g.ctx = NULL;
}
