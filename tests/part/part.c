#include "part.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "text.h"

#define MEET_MS     360000UL    /* then play with who is here */
#define LATE_MS     120000UL    /* for the others to reach a stage */
#define GRACE_MS    20000UL     /* to hear of everybody once another has begun */
#define WHOLE_MS    1200000UL    /* whatever happens, quit after this */
#define ASK_LINES   20          /* to each, one after the other */
#define MANY        1000        /* figures kept for one measurement */

enum { MEET, FIRST_ASKS };      /* one stage for each player who asks; then: */
enum { QUIET, BURST, TALK, SIGNS, FULL, LEAVE, LATER_STAGES };

/* How much is asked of the machines: what they can bear, or a lively evening
   among four friends, for an old one that is to be spared. */
typedef struct {
    int           burst, talk, full;            /* lines of one player */
    unsigned long talk_gap, ask_gap;            /* ms from one line to the next */
} Measure;

static const Measure kFull   = { 40, 200, 300, 1000, 100 };
static const Measure kGentle = { 10, 15, 0, 8000, 500 };

#define PIECES 64        /* of the past, to say where a long time went */

typedef struct {
    unsigned short ms[MANY];
    int            count;
} Times;

typedef struct {
    int           plays, stage, rank, told_stage;
    unsigned long id;
    int           burst, talk, talk_wrong, full, signs, longest, last, left;
    char          kind[24];
} Player;

static struct {
    const PartHost *host;
    int             others, stage, began, waiting, fresh, my_rank, players;
    unsigned long   id, now, start, since, next, first_full, last_full, begun_at;
    int             said, asking, asked;
    unsigned long   asked_at;
    Player          player[CHAT_PEOPLE + 1];
    const Measure  *m;
    Times           asks, keys, keys_late, keys_own;
    int             unanswered, keys_on, line_came;
    long            cpu;                    /* used when this stage began */
    unsigned long   looked_at, longest_look, longest_key;
    char            look_went[300], key_went[300];       /* what filled these times */
    struct { PartPiece what; unsigned long end; } piece[PIECES];
    unsigned long   pieces;
    unsigned char   sent_signs[256];
} g;

static void report(const char *line)
{
    g.host->report(line);
}

/* --------------------------------------------------------------- figures */

static int by_size(const void *a, const void *b)
{
    return (int)*(const unsigned short *)a - (int)*(const unsigned short *)b;
}

static void keep(Times *t, unsigned long ms)
{
    if (t->count < MANY)
        t->ms[t->count++] = (unsigned short)(ms < 65535UL ? ms : 65535UL);
}

static void report_times(const char *what, Times *t)
{
    char line[160];

    if (t->count == 0)
        sprintf(line, "%.80s: none", what);
    else {
        qsort(t->ms, (size_t)t->count, sizeof(t->ms[0]), by_size);
        sprintf(line, "%.80s: median %u ms, 9 of 10 within %u ms, longest %u ms, of %d", what,
                (unsigned)t->ms[t->count / 2], (unsigned)t->ms[(t->count * 9 - 1) / 10],
                (unsigned)t->ms[t->count - 1], t->count);
    }
    report(line);
    t->count = 0;
}

static void report_memory(const char *when)
{
    char line[100];
    long free_bytes = g.host->free_memory();

    if (free_bytes >= 0) {
        sprintf(line, "free memory %.50s: %ld KB", when, free_bytes / 1024);
        report(line);
    }
}

/* --------------------------------------------------------------- players */

static const char *name_of(int i, char *text)
{
    sprintf(text, "number %d, %.23s", i, g.player[i].kind);
    return text;
}

static void say_all(const char *text)
{
    g.host->say(CHAT_EVERYONE, text, strlen(text));
}

static void say_stage(void)
{
    char text[32];

    sprintf(text, "#at %d", g.stage);
    say_all(text);
}

static int is_here(int i)
{
    return g.player[i].plays && !g.player[i].left && chat_presence(i) == CHAT_HERE;
}

/* Everybody who was in MEET when it ended plays, ordered by his id. */
static void choose_players(void)
{
    char line[160], name[100];
    int  i, k;

    g.my_rank = 0;
    g.players = 1;
    for (i = 1; i <= CHAT_PEOPLE; i++) {
        Player *p = &g.player[i];

        p->plays = chat_is_present(i) && p->id != 0;
        if (!p->plays)
            continue;
        g.players++;
        g.my_rank += p->id < g.id;
        p->rank = p->id > g.id;
        for (k = 1; k <= CHAT_PEOPLE; k++)
            p->rank += chat_is_present(k) && g.player[k].id && g.player[k].id < p->id;
        sprintf(line, "plays too: %s", name_of(i, name));
        report(line);
    }
}

static int all_have_reached(int stage)
{
    int i;

    for (i = 1; i <= CHAT_PEOPLE; i++)
        if (is_here(i) && g.player[i].stage < stage)
            return 0;
    return 1;
}

static int later(void)          /* which of the later stages this is */
{
    return g.stage - FIRST_ASKS - g.players;
}

/* ---------------------------------------------------------------- stages */

static void end_stage(void)
{
    char line[100];

    if (g.stage > MEET) {
        sprintf(line, "longest time between two looks at the network: %lu ms", g.longest_look);
        report(line);
        if (g.look_went[0])
            report(g.look_went);
    }
    g.longest_look = 0;
    g.look_went[0] = '\0';
    g.stage++;
    g.waiting = 1;
    g.since = g.now;
    say_stage();
}

static void begin_stage(void)
{
    static const char *const title[] = { "nobody writes", "all write at once",
        "all write a line a second", "every sign of MacRoman, and a long line", "many lines from one", "leaving" };
    char line[100];

    g.waiting = 0;
    g.fresh = 1;
    g.said = g.asks.count = g.asking = g.unanswered = 0;
    g.asked = -1;
    g.cpu = g.host->cpu_us();
    if (later() < 0)
        sprintf(line, "-- player %d asks, one line at a time", g.stage - FIRST_ASKS + 1);
    else
        sprintf(line, "-- %s", title[later()]);
    report(line);
}

static int next_to_ask(int after)
{
    int i;

    for (i = after + 1; i <= CHAT_PEOPLE; i++)
        if (is_here(i))
            return i;
    return 0;
}

/* From saying a line to hearing that it is on the other's screen. */
static void ask(void)
{
    char text[64], name[100];

    if (g.stage - FIRST_ASKS != g.my_rank) {
        end_stage();
        return;
    }
    if (g.asked < 0)
        g.asked = next_to_ask(0);
    if (!g.asked) {
        end_stage();
        return;
    }
    if (g.asking) {
        if (chat_waiting() && g.now - g.asked_at < 10000)
            return;
        if (chat_waiting())
            g.unanswered++;
        else
            keep(&g.asks, g.now - g.asked_at);
        g.asking = 0;
        g.next = g.now + g.m->ask_gap + (unsigned long)(g.said * 37 % 130);
        if (++g.said == ASK_LINES) {
            char what[140];

            sprintf(what, "to %s and back", name_of(g.asked, name));
            report_times(what, &g.asks);
            if (g.unanswered) {
                sprintf(what, "FAULT: %d lines without an answer in 10 s", g.unanswered);
                report(what);
            }
            g.unanswered = g.said = 0;
            g.asked = next_to_ask(g.asked);
            if (!g.asked)
                end_stage();
        }
        return;
    }
    if (g.now < g.next || chat_waiting())
        return;
    sprintf(text, "how long does line %d take", g.said);
    g.asked_at = g.now;
    g.asking = g.host->say(g.asked, text, strlen(text)) == CHAT_OK;
}

static void quiet(void)
{
    char line[120];
    long cost;

    if (g.now - g.since < 12000)
        return;                 /* csend itself calms down after ten seconds */
    cost = g.host->turn_cost();
    if (cost >= 0) {
        sprintf(line, "a turn of the main loop with nothing to do: %ld.%ld ms; six a second "
                "are %ld.%ld %% of the time", cost / 1000, cost % 1000 / 100,
                cost * 6 / 10000, cost * 6 / 1000 % 10);
        report(line);
    }
    if (g.cpu >= 0) {
        cost = (long)((g.host->cpu_us() - g.cpu) / ((g.now - g.since) / 1000));
        sprintf(line, "processor time while nobody writes: %ld.%02ld ms a second", cost / 1000,
                cost % 1000 / 10);
        report(line);
    }
    report_memory("while nobody writes");
    end_stage();
}

/* All have so many lines of everybody, by the field of Player. */
static int have_all(size_t field, int wanted)
{
    int i;

    for (i = 1; i <= CHAT_PEOPLE; i++)
        if (is_here(i) && *(int *)((char *)&g.player[i] + field) < wanted)
            return 0;
    return 1;
}

static void report_counts(size_t field, int wanted, const char *what)
{
    char line[200], name[100];
    int  i;

    for (i = 1; i <= CHAT_PEOPLE; i++) {
        int got = *(int *)((char *)&g.player[i] + field);

        if (!g.player[i].plays)
            continue;
        sprintf(line, "%s%s: %d of %d from %s", got == wanted ? "" : "FAULT: ", what, got, wanted,
                name_of(i, name));
        report(line);
    }
}

#define FIELD(name) ((size_t)((char *)&g.player[0].name - (char *)&g.player[0]))

static void burst(void)
{
    char text[64];

    while (g.said < g.m->burst && chat_has_room()) {
        sprintf(text, "burst %d of some lines sent at once", g.said);
        if (g.host->say(CHAT_EVERYONE, text, strlen(text)) != CHAT_OK)
            break;
        g.said++;
        if (!g.host->fast)
            return;             /* a Mac goes on with its other work between */
    }
    if (g.said == g.m->burst && have_all(FIELD(burst), g.m->burst) && !chat_waiting()) {
        sprintf(text, "all had everything after %lu ms", g.now - g.since);
        report(text);
    } else if (g.now - g.since < 60000)
        return;
    report_counts(FIELD(burst), g.m->burst, "lines");
    end_stage();
}

static void talk(void)
{
    unsigned long talk_ms = (unsigned long)g.m->talk * g.m->talk_gap + 40000UL;
    char          text[80];

    if (g.said == 0 && !g.keys_on) {
        g.keys_on = 1;
        g.host->type(1);
    }
    if (g.said < g.m->talk && g.now >= g.next + 1000 + (unsigned long)g.my_rank * g.m->talk_gap / 4) {
        sprintf(text, "talk %d and a few words more to read", g.said);
        if (g.host->say(CHAT_EVERYONE, text, strlen(text)) == CHAT_OK)
            g.said++;
        g.next += g.m->talk_gap;
    }
    if (g.said < g.m->talk && g.now - g.since < talk_ms)
        return;
    if (!have_all(FIELD(talk), g.m->talk) && g.now - g.since < talk_ms)
        return;
    g.host->type(0);
    g.keys_on = 0;
    if (g.keys.count) {
        report_times("from a key to its letter on the screen", &g.keys);
        if (g.key_went[0])
            report(g.key_went);
        if (g.keys_own.count)
            report_times("the same without the time that the system and other programs took", &g.keys_own);
        report_times("the same, when a line came just then", &g.keys_late);
    }
    report_counts(FIELD(talk), g.m->talk, "lines in order");
    end_stage();
}

static size_t every_sign(char *text)
{
    unsigned char mac[224];
    size_t        i, n = 0;

    for (i = 0x21; i < 256; i++)
        if (i != 0x7F)
            mac[n++] = (unsigned char)i;
    strcpy(text, "signs ");
    return 6 + text_from_mac(mac, n, text + 6, 3 * sizeof(mac));
}

/* As many signs as a person can type in one go on a Mac, with accents. */
static size_t longest(char *text)
{
    static const char words[] = "gr\303\266\303\237er \303\240 c\303\264t\303\251, ma\303\261ana \303\245 \303\246 \303\270; ";
    size_t            i, signs = 0;

    strcpy(text, "long ");
    for (i = 0; signs < 1000 - 5; i++) {
        text[5 + i] = words[i % (sizeof(words) - 1)];
        signs += (words[(i + 1) % (sizeof(words) - 1)] & 0xC0) != 0x80;
    }
    return 5 + i;
}

static void signs(void)
{
    static char text[CHAT_TEXT_MAX];

    if (!g.said) {
        size_t len = every_sign(text);

        g.said = g.host->say(CHAT_EVERYONE, text, len) == CHAT_OK;
    } else if (g.said == 1) {
        size_t len = longest(text);

        g.said += g.host->say(CHAT_EVERYONE, text, len) == CHAT_OK;
    }
    if (!(have_all(FIELD(signs), 1) && have_all(FIELD(longest), 1)) && g.now - g.since < 30000)
        return;
    report_counts(FIELD(signs), 1, "every sign as it was sent");
    report_counts(FIELD(longest), 1, "a line of 1000 signs as it was sent");
    end_stage();
}

static void full(void)
{
    char text[100];
    int  i;

    if (g.m->full == 0) {
        report_memory("after the talk");
        end_stage();
        return;
    }
    if (g.my_rank == 0) {
        while (g.said < g.m->full && chat_has_room()) {
            sprintf(text, "full %d: the quick brown fox jumps over the lazy dog, and back", g.said);
            if (g.host->say(CHAT_EVERYONE, text, strlen(text)) != CHAT_OK)
                break;
            g.said++;
            if (!g.host->fast)
                break;
        }
        if ((g.said < g.m->full || chat_waiting()) && g.now - g.since < 300000UL)
            return;
        sprintf(text, "%d lines had arrived everywhere after %lu ms", g.said, g.now - g.since);
        report(text);
        end_stage();
        return;
    }
    for (i = 1; i <= CHAT_PEOPLE && !(g.player[i].plays && g.player[i].rank == 0); i++) { }
    if (i <= CHAT_PEOPLE && is_here(i) && g.player[i].full < g.m->full &&
        g.now - g.since < 300000UL)
        return;
    if (i <= CHAT_PEOPLE) {
        sprintf(text, "%s%d of %d lines came in order, in %lu ms",
                g.player[i].full == g.m->full ? "" : "FAULT: ", g.player[i].full, g.m->full,
                g.last_full - g.first_full);
        report(text);
    }
    report_memory("after the many lines");
    end_stage();
}

/* The last in the order leaves first, three seconds apart, each with a last
   line. So the first one sees all of them go. */
static int leave(void)
{
    char line[200], name[100];
    int  i, here = 0;

    for (i = 1; i <= CHAT_PEOPLE; i++)
        here += is_here(i) && g.player[i].rank > g.my_rank;
    if (here && g.now - g.since < 60000)
        return 1;
    for (i = 1; i <= CHAT_PEOPLE; i++) {
        if (!g.player[i].plays || g.player[i].rank < g.my_rank)
            continue;
        sprintf(line, "%slast line %s, and it %s: %s",
                g.player[i].last && chat_presence(i) == CHAT_LEFT ? "" : "FAULT: ",
                g.player[i].last ? "came" : "is missing",
                chat_presence(i) == CHAT_LEFT ? "has left" : "was not seen leaving",
                name_of(i, name));
        report(line);
    }
    say_all("#last");
    return 0;
}

/* --------------------------------------------------------------- outside */

void part_start(const PartHost *host, int others, int gentle, unsigned long id)
{
    memset(&g, 0, sizeof(g));
    g.host = host;
    g.others = others;
    g.m = gentle ? &kGentle : &kFull;
    g.id = id ? id : 1;
}

void part_did(PartPiece what, unsigned long now)
{
    g.piece[g.pieces % PIECES].what = what;
    g.piece[g.pieces++ % PIECES].end = now;
}

/* What the time from `from` to `to` was spent on. */
static void where_it_went(char *line, unsigned long from, unsigned long to,
                          unsigned long *system)
{
    static const char *const name[PART_PIECES] = { "sleep, the system and other programs",
        "keys and windows", "the network", "putting lines into the window", "sending",
        "the report on the disk", "the test itself" };
    unsigned long ms[PART_PIECES] = { 0 }, end, begun;
    unsigned long i = g.pieces;
    int           k;

    while (i > 0 && g.pieces - i + 1 < PIECES && to > from) {
        i--;
        end = g.piece[i % PIECES].end < to ? g.piece[i % PIECES].end : to;
        begun = i > 0 ? g.piece[(i - 1) % PIECES].end : from;
        if (begun < from)
            begun = from;
        if (end > begun)
            ms[g.piece[i % PIECES].what] += end - begun;
        if (begun <= from)
            break;
    }
    if (system)
        *system = ms[PART_SYSTEM];
    strcpy(line, "  that time went to:");
    for (k = 0; k < PART_PIECES; k++)
        if (ms[k])
            sprintf(line + strlen(line), " %s %lu ms,", name[k], ms[k]);
    line[strlen(line) - 1] = '\0';
}

void part_key(unsigned long came, unsigned long now)
{
    unsigned long ms = now - came;

    if (g.keys_on) {
        if (g.pieces) {
            char          line[sizeof(g.key_went)];
            unsigned long system;

            part_did(PART_EVENTS, now);
            where_it_went(line, came, now, &system);
            keep(&g.keys_own, ms - system);
            if (ms > g.longest_key) {
                g.longest_key = ms;
                strcpy(g.key_went, line);
            }
        }
        keep(&g.keys, ms);
        if (g.line_came)
            keep(&g.keys_late, ms);
    }
    g.line_came = 0;
}

void part_looked(unsigned long now)
{
    if (g.looked_at && now - g.looked_at > g.longest_look) {
        g.longest_look = now - g.looked_at;
        if (g.pieces)
            where_it_went(g.look_went, g.looked_at, now, NULL);
    }
    g.looked_at = now;
}

void part_notice(const char *sentence)
{
    char line[200];

    sprintf(line, "csend says at %lu s: %.150s", (g.now - g.start) / 1000, sentence);
    report(line);
}

static int numbered(const char *text, const char *word, int *number)
{
    size_t len = strlen(word);

    if (strncmp(text, word, len) != 0)
        return 0;
    *number = atoi(text + len);
    return 1;
}

static void in_order(int *have, int number, const char *what)
{
    char line[80];

    if (number == *have)
        ++*have;
    else {
        sprintf(line, "FAULT: %s %d came, but %d was next", what, number, *have);
        report(line);
    }
}

void part_line(int from, int only_you, const char *said, size_t len)
{
    static char text[CHAT_TEXT_MAX + 1], sent[CHAT_TEXT_MAX];
    Player     *p = &g.player[from];
    int         n;

    memcpy(text, said, len);
    text[len] = '\0';
    (void)only_you;
    g.line_came = 1;
    if (strncmp(text, "#here ", 6) == 0) {
        p->id = strtoul(text + 6, NULL, 10);
        strncpy(p->kind, strchr(text + 6, ' ') ? strchr(text + 6, ' ') + 1 : "",
                sizeof(p->kind) - 1);
        if (g.stage > MEET && !p->plays)
            g.host->say(from, "#late", 5);
    } else if (strcmp(text, "#late") == 0) {
        report("FAULT: too late, the others have begun");
        g.stage = -1;
    } else if (numbered(text, "#at ", &n))
        p->stage = n;
    else if (strcmp(text, "#last") == 0)
        p->last = 1;
    else if (numbered(text, "burst ", &n))
        in_order(&p->burst, n, "burst");
    else if (numbered(text, "talk ", &n))
        in_order(&p->talk, n, "talk");
    else if (numbered(text, "full ", &n)) {
        if (n == 0)
            g.first_full = g.now;
        g.last_full = g.now;
        in_order(&p->full, n, "full");
    } else if (strncmp(text, "signs ", 6) == 0)
        p->signs = len == every_sign(sent) && memcmp(text, sent, len) == 0;
    else if (strncmp(text, "long ", 5) == 0)
        p->longest = len == longest(sent) && memcmp(text, sent, len) == 0;
}

static void meet(void)
{
    char line[80];
    int  i, here = 0, begun;

    for (i = 1; i <= CHAT_PEOPLE; i++) {
        Player *p = &g.player[i];

        if (chat_presence(i) == CHAT_HERE && !p->told_stage) {
            sprintf(line, "#here %lu %.23s", g.id, g.host->kind);
            p->told_stage = g.host->say(i, line, strlen(line)) == CHAT_OK;
        }
        here += chat_presence(i) == CHAT_HERE && p->id;
        if (p->stage > MEET && !g.begun_at)
            g.begun_at = g.now;
    }
    begun = g.begun_at && g.now - g.begun_at > GRACE_MS;
    if (here == 0 && g.now - g.start > MEET_MS) {
        report("FAULT: nobody came");
        g.stage = -1;
    }
    if (here == 0 || (here < g.others && !begun && g.now - g.start < MEET_MS))
        return;
    sprintf(line, "met %d after %lu s", here, (g.now - g.start) / 1000);
    report(line);
    choose_players();
    end_stage();
}

int part_turn(unsigned long now)
{
    g.now = now;
    if (!g.began) {
        g.began = 1;
        g.start = now;
        report_memory("at the start");
    }
    if (g.stage < 0)
        return 0;
    if (now - g.start > WHOLE_MS) {
        report("FAULT: not done after twenty minutes");
        return 0;
    }
    if (g.stage == MEET) {
        meet();
        return 1;
    }
    if (g.waiting) {
        if (!all_have_reached(g.stage) && now - g.since < LATE_MS)
            return 1;
        if (!all_have_reached(g.stage))
            report("FAULT: somebody did not get this far");
        begin_stage();
        return 1;               /* a Mac has written its report meanwhile */
    }
    if (g.fresh) {
        g.fresh = 0;
        g.since = g.next = now;
    }
    switch (later()) {
    case QUIET: quiet(); break;
    case BURST: burst(); break;
    case TALK:  talk(); break;
    case SIGNS: signs(); break;
    case FULL:  full(); break;
    case LEAVE: return leave();
    default:    ask();
    }
    return 1;
}
