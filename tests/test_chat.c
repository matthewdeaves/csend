/*
 * Three machines chat over a made-up PeerTalk that cuts links, loses what was
 * on the way, fills queues and lets machines quit and start again, all at
 * random. Whatever happens:
 *   - nobody sees a line twice, cut, out of order, or meant for another;
 *   - a line that did not arrive was told to its writer.
 */
#include <string.h>

#include "chat_copies.h"
#include "check.h"

#define MACHINES 3
#define QUEUE    64
#define LINES    4000

/* ------------------------------------------------- a made-up PeerTalk */

typedef struct { unsigned char type; size_t len; unsigned char data[4096]; } Message;

typedef enum { DOWN, UP } LinkState;

/* One end of a link, seen from its machine */
struct PT_Peer {
    int           owner, other;
    LinkState     state;            /* as this end has been told */
    int           known;            /* PeerTalk knows the other */
    int           quit;             /* the other says he has left */
    void         *data;
    Message      *queue;            /* on the way to this end */
    int           first, count;
    size_t        taken;            /* bytes waiting, as the sender sees it */
};

struct PT_Context {
    int                   machine, running, leaving;
    PT_PeerCallback       connected, lost;
    PT_DisconnectCallback disconnected;
    PT_MessageCallback    message[4];
    char                  name[32];
};

static struct PT_Context net[MACHINES];
static struct PT_Peer    end[MACHINES][MACHINES];   /* [owner][other] */
static int               wire[MACHINES][MACHINES];  /* is the link whole? */
static size_t            queue_limit;
static int               now_starting;
static int               never_lost;     /* PeerTalk keeps who is cut off */

static void empty(struct PT_Peer *e) { e->first = e->count = 0; e->taken = 0; }

PT_Status (PT_Init)(PT_Context **ctx, const char *name)
{
    *ctx = &net[now_starting];
    memset(*ctx, 0, sizeof(**ctx));
    (*ctx)->machine = now_starting;
    (*ctx)->running = 1;
    (*ctx)->leaving = 0;
    strncpy((*ctx)->name, name, 31);
    return PT_OK;
}
int PT_Leave(PT_Context *ctx)
{
    return ctx->leaving++ < 2;
}

void PT_Shutdown(PT_Context *ctx)
{
    int i;
    if (!ctx) return;
    ctx->running = 0;
    for (i = 0; i < MACHINES; i++) {
        struct PT_Peer *mine = &end[ctx->machine][i], *his = &end[i][ctx->machine];
        Message *keep = mine->queue;
        CHECK(mine->state != UP || ctx->leaving > 2);   /* or the last words are lost */
        if (his->state == UP && wire[ctx->machine][i]) his->quit = 1;
        wire[ctx->machine][i] = wire[i][ctx->machine] = 0;
        memset(mine, 0, sizeof(*mine));
        mine->queue = keep;
        mine->owner = ctx->machine;
        mine->other = i;
    }
}
PT_Status PT_SetAppID(PT_Context *c, const char *id) { (void)c; CHECK(strlen(id) <= PT_APP_ID_MAX); return PT_OK; }
PT_Status PT_StartDiscovery(PT_Context *c) { (void)c; return PT_OK; }
int  PT_IsListening(const PT_Context *c) { (void)c; return 1; }
void PT_EnableAutoMesh(PT_Context *c, int on) { (void)c; CHECK(on); }
void PT_RegisterMessage(PT_Context *c, unsigned char t, PT_Transport how) { (void)c; (void)t; CHECK(how == PT_RELIABLE); }
void PT_OnConnected(PT_Context *c, PT_PeerCallback cb, void *u) { (void)u; c->connected = cb; }
void PT_OnPeerLost(PT_Context *c, PT_PeerCallback cb, void *u) { (void)u; c->lost = cb; }
void PT_OnDisconnected(PT_Context *c, PT_DisconnectCallback cb, void *u) { (void)u; c->disconnected = cb; }
void (PT_OnMessage)(PT_Context *c, unsigned char t, PT_MessageCallback cb, void *u) { (void)u; c->message[t] = cb; }
void PT_OnError(PT_Context *c, PT_ErrorCallback cb, void *u) { (void)c; (void)cb; (void)u; }
int  PT_GetPeerCount(const PT_Context *c) { (void)c; return 0; }
const char *PT_GetPeerName(const PT_Peer *p) { return net[p->other].name; }
const char *PT_GetPeerAddress(const PT_Peer *p) { (void)p; return "address"; }
unsigned long PT_GetPeerIP(const PT_Peer *p) { return 0x0A000001UL + (unsigned long)p->other; }
void  PT_SetPeerData(PT_Peer *p, void *d) { p->data = d; }
void *PT_GetPeerData(const PT_Peer *p) { return p->data; }
const char *PT_ErrorString(PT_Status s) { (void)s; return "an error"; }

static int confirms;            /* sent by a copy in this turn */
PT_Status PT_Send(PT_Context *c, PT_Peer *p, unsigned char type, const void *data, size_t len)
{
    struct PT_Peer *his;
    Message *m;
    CHECK(p->owner == c->machine);
    if (p->state != UP) return PT_ERR_NOT_CONNECTED;
    CHECK(len <= PT_MAX_MESSAGE_SIZE);
    if (type == 2) confirms++;
    CHECK(confirms <= 1);               /* or a letter typed on an old Mac waits for all */
    his = &end[p->other][p->owner];
    if (!wire[p->owner][p->other]) return PT_OK;    /* goes nowhere, as in life */
    if (his->count == QUEUE || (his->count && his->taken + len > queue_limit)) return PT_ERR_QUEUE_FULL;
    m = &his->queue[(his->first + his->count++) % QUEUE];
    m->type = type;
    m->len = len;
    memcpy(m->data, data, len);
    his->taken += len;
    return PT_OK;
}

void PT_Poll(PT_Context *c)
{
    int i;
    for (i = 0; i < MACHINES; i++) {
        struct PT_Peer *e = &end[c->machine][i];
        int whole = wire[c->machine][i], most = (int)any(6);
        if (i == c->machine) continue;
        while (e->count && e->state == UP && most-- > 0) {
            Message *m = &e->queue[e->first];
            e->first = (e->first + 1) % QUEUE;
            e->count--;
            e->taken -= m->len;
            c->message[m->type](e, m->type, m->data, m->len, NULL);
        }
        if (e->state == UP && (e->quit || (!whole && any(3) == 0))) {
            e->state = DOWN;
            empty(e);               /* what had arrived unread is gone */
            c->disconnected(e, e->quit ? PT_QUIT : PT_TIMEOUT, NULL);
            if (e->quit) { c->lost(e, NULL); e->known = 0; e->data = NULL; }
            e->quit = 0;
        } else if (e->state == DOWN && e->known && !whole && !never_lost && any(20) == 0) {
            c->lost(e, NULL);
            e->known = 0;
            e->data = NULL;
        } else if (e->state == DOWN && whole) {
            e->state = UP;
            e->known = 1;
            c->connected(e, NULL);
        }
    }
}

/* ------------------------------------------------------------ the test */

static const ChatCopy *const copy[MACHINES] = { &chat_copy0, &chat_copy1, &chat_copy2 };

static struct { int from, to, arrived[MACHINES], before[MACHINES], wanted[MACHINES]; size_t len; } said[LINES];
static int  said_count, acting;
static int  newest[MACHINES][MACHINES];     /* [reader][writer]: last line seen */
static int  missing_told[MACHINES][MACHINES];   /* [writer][reader] */

static size_t write_line(char *text, int n)
{
    size_t len = (size_t)sprintf(text, "line %d ", n), more = any(8) ? any(60) : any(CHAT_TEXT_MAX - 20);
    while (more--) { text[len] = (char)('a' + (unsigned)(n + (int)len) % 26); len++; }
    return len;
}

static void screen_line(int from, int only_you, const char *text, size_t len)
{
    char name[CHAT_NAME_SIZE];
    int n = atoi(text + 5), writer;
    size_t i;
    CHECK(strncmp(text, "line ", 5) == 0 && n < said_count);
    copy[acting]->name(from, name);
    writer = name[1] - '0';
    CHECK(said[n].from == writer);
    CHECK(only_you == (said[n].to >= 0));
    CHECK(said[n].to < 0 || said[n].to == acting);
    CHECK(said[n].wanted[acting]);
    CHECK(said[n].arrived[acting]++ == 0);
    CHECK(n > newest[acting][writer]);
    newest[acting][writer] = n;
    CHECK(len == said[n].len);
    for (i = (size_t)(strchr(text + 5, ' ') - text) + 1; i < len; i++)
        CHECK(text[i] == (char)('a' + (unsigned)(n + (int)i) % 26));
}

static void screen_notice(const char *sentence)
{
    const char *p = strstr(sentence, " may not have got ");
    CHECK(strlen(sentence) < 320);
    if (p) {
        const char *of = strstr(p, "your last ");
        int reader = p[-1] - '0';
        CHECK(reader >= 0 && reader < MACHINES);
        missing_told[acting][reader] += of ? atoi(of + 10) : 1;
    }
}
static void screen_people(void) { }
static const ChatScreen screen = { screen_line, screen_notice, screen_people };

/* A program started again has an empty screen: what was on its way to the last
   one may be shown once more. */
static void begin(int m, unsigned long run)
{
    char name[4];
    int i;
    for (i = 0; i < said_count; i++) {
        said[i].before[m] += said[i].arrived[m];
        said[i].arrived[m] = 0;
    }
    for (i = 0; i < MACHINES; i++) newest[m][i] = -1;
    sprintf(name, "M%d", m);
    now_starting = acting = m;
    CHECK(copy[m]->start(name, run, &screen) == PT_OK);
}

static void poll_all(unsigned long now)
{
    for (acting = 0; acting < MACHINES; acting++) { confirms = 0; copy[acting]->poll(now); confirms = -9999; }
}

static void join(int a, int b, int whole)
{
    /* a new link only when both ends have let go of the old one */
    if (whole && (end[a][b].state == UP || end[b][a].state == UP)) return;
    wire[a][b] = wire[b][a] = whole;
    if (!whole) { empty(&end[a][b]); empty(&end[b][a]); }
}

/* A number another machine has for machine `to`, or 0 */
static int number_of(int m, int to)
{
    int i;
    char name[CHAT_NAME_SIZE];
    for (i = 1; i <= CHAT_PEOPLE; i++)
        if (copy[m]->is_present(i) && copy[m]->name(i, name)[1] - '0' == to) return i;
    return 0;
}

static void speak(int m)
{
    char text[CHAT_TEXT_MAX + 1];
    int to = any(4) == 0 ? (int)any(MACHINES) : -1, i, number = CHAT_EVERYONE;
    acting = m;
    if (to == m) to = -1;
    if (to >= 0) { number = number_of(m, to); if (!number) return; }
    memset(&said[said_count], 0, sizeof(said[0]));
    said[said_count].from = m;
    said[said_count].to = to;
    said[said_count].len = write_line(text, said_count);
    for (i = 0; i < MACHINES; i++)
        said[said_count].wanted[i] = i != m && number_of(m, i) && (to < 0 || to == i);
    said_count++;
    if (copy[m]->say(number, text, said[said_count - 1].len) != CHAT_OK) said_count--;
}

static void begin_evening(unsigned long seed)
{
    int i, k;
    check_begin(seed);
    for (i = 0; i < MACHINES; i++)
        for (k = 0; k < MACHINES; k++) {
            Message *queue = end[i][k].queue ? end[i][k].queue : malloc(QUEUE * sizeof(Message));
            memset(&end[i][k], 0, sizeof(end[i][k]));
            end[i][k].queue = queue;
            end[i][k].owner = i;
            end[i][k].other = k;
            newest[i][k] = -1;
            missing_told[i][k] = 0;
            wire[i][k] = 0;
        }
    said_count = 0;
}

static void one_evening(unsigned long seed)
{
    int i, k, steps;
    unsigned long run = 100, trouble;
    begin_evening(seed);
    steps = 400 + (int)any(1200);
    trouble = any(40) + 1;
    queue_limit = 200 + any(9000);
    for (i = 0; i < MACHINES; i++) begin(i, run++);
    for (i = 0; i < steps && said_count < LINES - 1; i++) {
        int a = (int)any(MACHINES), b = (int)any(MACHINES);
        if (any(2)) speak(a);
        if (any(3)) { acting = b; confirms = 0; copy[b]->poll(0); confirms = -9999; }
        if (a != b && any(trouble) == 0) join(a, b, 0);
        else if (a != b && any(4) == 0) join(a, b, 1);
        if (any(150) == 0) {
            acting = a;
            copy[a]->stop();
            CHECK(copy[a]->waiting() == 0);
            begin(a, run++);
        }
    }
    for (i = 0; i < 2000; i++) {        /* all is mended: now everything arrives */
        join(0, 1, 1); join(0, 2, 1); join(1, 2, 1);
        poll_all(0);
    }
    for (i = 0; i < MACHINES; i++) CHECK(copy[i]->waiting() == 0);
    for (i = 0; i < said_count; i++)
        for (k = 0; k < MACHINES; k++)
            if (said[i].wanted[k] && !said[i].arrived[k] && !said[i].before[k]) missing_told[said[i].from][k]--;
    for (i = 0; i < MACHINES; i++)
        for (k = 0; k < MACHINES; k++) CHECK(missing_told[i][k] >= 0);
    for (i = 0; i < MACHINES; i++) { acting = i; copy[i]->stop(); }
}

/* A store that is full says so, and takes lines again once they have gone. */
static void full_store(void)
{
    char text[CHAT_TEXT_MAX + 1];
    int i, n = 0;
    begin_evening(1);
    queue_limit = 5000;
    for (i = 0; i < MACHINES; i++) begin(i, 1);
    join(0, 1, 1);
    poll_all(0);
    poll_all(0);
    acting = 0;
    memset(text, 'x', sizeof(text));
    CHECK(copy[0]->say(0, text, CHAT_TEXT_MAX + 1) == CHAT_TOO_LONG);
    while (copy[0]->has_room()) {
        memset(&said[n], 0, sizeof(said[0]));
        said[n].to = -1;
        said[n].wanted[1] = 1;
        said_count = n + 1;
        said[n].len = write_line(text, n);
        CHECK(copy[0]->say(0, text, said[n].len) == CHAT_OK);
        n++;
        CHECK(n < LINES);
    }
    for (i = 0; i < 20; i++) copy[0]->say(0, text, CHAT_TEXT_MAX);
    CHECK(copy[0]->say(0, text, CHAT_TEXT_MAX) == CHAT_FULL);
    for (i = 0; i < MACHINES; i++) { acting = i; copy[i]->stop(); }
}

/* Many lines from two people go a few at a time, as they are confirmed, so that an
   old Mac has never much to read in one go. */
static void a_few_at_a_time(void)
{
    char text[32];
    int i, n, got = 0, most = 0;

    begin_evening(3);
    queue_limit = 100000;
    for (i = 0; i < MACHINES; i++) begin(i, 1);
    join(0, 1, 1);
    join(2, 1, 1);
    poll_all(0);
    poll_all(0);
    for (n = 0; n < 80; n++) {
        acting = n % 2 * 2;
        memset(&said[n], 0, sizeof(said[0]));
        said[n].from = acting;
        said[n].to = -1;
        said[n].wanted[1] = 1;
        said_count = n + 1;
        said[n].len = (size_t)sprintf(text, "line %d ", n);
        CHECK(copy[acting]->say(0, text, said[n].len) == CHAT_OK);
    }
    CHECK(end[1][0].count <= 4 && end[1][2].count <= 4);    /* to begin with */
    for (i = 0; i < 300; i++) {
        int before = got, k;

        poll_all(0);
        for (k = got = 0; k < n; k++) got += said[k].arrived[1];
        if (got - before > most) most = got - before;
    }
    CHECK(most > 8 && most <= 2 * CHAT_AHEAD);
    CHECK(got == n);
    for (i = 0; i < MACHINES; i++) { acting = i; copy[i]->stop(); }
}

/* Who has stopped answering does not keep the others waiting for ever: after a
   while his lines are given up, he alone goes without, and the writer hears it. */
static void one_does_not_answer(void)
{
    char text[CHAT_TEXT_MAX + 1];
    int i, n, got = 0;
    unsigned long now;

    begin_evening(2);
    queue_limit = 5000;
    for (i = 0; i < MACHINES; i++) begin(i, 1);
    join(0, 1, 1);
    join(0, 2, 1);
    for (i = 0; i < 9; i++) poll_all(0);
    never_lost = 1;
    join(0, 2, 0);
    for (n = 0, now = 0; n < 60 && now < 60000; now += 100) {
        acting = 0;
        if (copy[0]->has_room()) {
            memset(&said[n], 0, sizeof(said[0]));
            said[n].to = -1;
            said[n].wanted[1] = said[n].wanted[2] = 1;
            said_count = n + 1;
            do said[n].len = write_line(text, n); while (said[n].len < 1000);
            CHECK(copy[0]->say(0, text, said[n].len) == CHAT_OK);
            n++;
        }
        poll_all(now);
    }
    CHECK(n == 60);
    never_lost = 0;
    for (i = 0; i < 500; i++) poll_all(now);
    for (i = 0; i < n; i++) got += said[i].arrived[1];
    CHECK(got == n);
    CHECK(missing_told[0][1] == 0 && missing_told[0][2] == n);
    for (i = 0; i < MACHINES; i++) { acting = i; copy[i]->stop(); }
}

/* A line goes at once and does not wait for others to go with it. */
static void at_once(void)
{
    int i;

    begin_evening(3);
    queue_limit = 100000;
    for (i = 0; i < 2; i++) begin(i, 1);
    join(0, 1, 1);
    for (i = 0; i < 20; i++) poll_all(0);
    memset(&said[0], 0, sizeof(said[0]));
    said[0].to = -1;
    said[0].wanted[1] = 1;
    said[0].len = 7;
    said_count = 1;
    acting = 0;
    CHECK(end[1][0].count == 0);
    CHECK(copy[0]->say(0, "line 0 ", 7) == CHAT_OK);
    CHECK(end[1][0].count == 1);
    for (i = 0; i < 20; i++) poll_all(0);
    CHECK(said[0].arrived[1] == 1);
    for (i = 0; i < 2; i++) { acting = i; copy[i]->stop(); }
}

/* A damaged message shows nothing and reads nothing that is not in it. */
static void damaged(void)
{
    static const unsigned char more[] = { 0x01, 0xF4, 0, 0, 0, 9, 0, 0, 0, 1, 0, 'x', 'x' };
    static const unsigned char less[] = { 0, 8, 0, 0, 0, 9, 0, 0, 0, 1, 0, 'x', 'x' };
    int i;

    begin_evening(3);
    queue_limit = 100000;
    for (i = 0; i < 2; i++) begin(i, 1);
    join(0, 1, 1);
    poll_all(0);
    CHECK(PT_Send(&net[0], &end[0][1], 1, more, sizeof(more)) == PT_OK);
    CHECK(PT_Send(&net[0], &end[0][1], 1, less, sizeof(less)) == PT_OK);
    CHECK(PT_Send(&net[0], &end[0][1], 1, more, 1) == PT_OK);
    for (i = 0; i < 20; i++) poll_all(0);
    CHECK(end[1][0].count == 0);
    for (i = 0; i < 2; i++) { acting = i; copy[i]->stop(); }
}

int main(int argc, char **argv)
{
    unsigned long seed, evenings = argc > 1 ? strtoul(argv[1], NULL, 10) : 2000;
    for (seed = 1; seed <= evenings; seed++) one_evening(seed);
    full_store();
    a_few_at_a_time();
    at_once();
    damaged();
    one_does_not_answer();
    printf("%lu evenings: every line arrived once, or its writer was told\n", evenings);
    return 0;
}
