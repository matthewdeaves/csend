/*
 * lab.c -- runs several csend-posix on a made-up network inside one container
 * and measures what a person would notice: how long a line takes, whether one
 * is lost, doubled or cut, who gets it, and what the program uses while nobody
 * types.
 *
 *   lab PROGRAM [-s FORMAT] CHECK...    each program in a network of its own
 *   lab PROGRAM -m SOCKET -b BRIDGE -n NET -c PORT CHECK...   beside an emulated Mac: SOCKET
 *                                       is the emulator's control, BRIDGE the
 *                                       Mac's network, NET its first three numbers,
 *                                       PORT the Mac's own port at the bridge
 *
 * Needs the right to make networks (root in a container with SYS_ADMIN and
 * NET_ADMIN) and the `ip` program. tests/lab.sh starts it that way.
 * FORMAT says how a line for everyone is typed: "%s" or "/broadcast %s".
 *
 * Every check prints figures; one that finds a fault says FAULT and makes the
 * program end with 1.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MAX_CHATS 8

typedef struct { double at; char *text; } Line;
typedef struct {
    pid_t pid, holder;          /* holder keeps the network alive */
    int   in, out, number;
    Line *line;
    int   lines, room;
    char *part;
    size_t have, size;
} Chat;

static const char *g_program, *g_say = "%s", *g_mac, *g_bridge = "lab", *g_net = "10.99.0", *g_cable;
static Chat g_chat[MAX_CHATS];
static int  g_chats, g_faults;
static double g_began;                  /* this check */

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

static void die(const char *what) { perror(what); exit(2); }

static void *room_for(size_t size)
{
    void *room = calloc(1, size);
    if (!room) die("lab");
    return room;
}

static void fault(const char *format, ...)
{
    va_list args;
    printf("FAULT: ");
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    printf("\n");
    g_faults++;
}

static void shell(const char *format, ...)
{
    char command[512];
    va_list args;
    va_start(args, format);
    vsnprintf(command, sizeof(command), format, args);
    va_end(args);
    if (system(command) != 0) fprintf(stderr, "failed: %s\n", command);
}

/* ---------------------------------------------------------------- chats */

static void keep(Chat *c, const char *data, size_t len)
{
    if (c->have + len + 1 > c->size) {
        c->size = (c->have + len + 1) * 2;
        c->part = realloc(c->part, c->size);
    }
    memcpy(c->part + c->have, data, len);
    c->have += len;
    for (;;) {
        char *end = memchr(c->part, '\n', c->have);
        size_t n;
        if (!end) return;
        n = (size_t)(end - c->part);
        if (c->lines == c->room) {
            c->room = c->room ? c->room * 2 : 256;
            c->line = realloc(c->line, (size_t)c->room * sizeof(Line));
        }
        c->line[c->lines].at = now_ms();
        c->line[c->lines].text = strndup(c->part, n);
        c->lines++;
        memmove(c->part, end + 1, c->have - n - 1);
        c->have -= n + 1;
    }
}

/* Read what the programs say for so long, or until `who` has said `text`
   after line `from`: then the number of that line, else -1. */
static int listen_for(Chat *who, int from, const char *text, double ms)
{
    double end = now_ms() + ms;
    for (;;) {
        struct pollfd p[MAX_CHATS];
        int i;
        double left = end - now_ms();
        if (who)
            for (i = from; i < who->lines; i++)
                if (strstr(who->line[i].text, text)) return i;
        if (left <= 0) return -1;
        for (i = 0; i < g_chats; i++) {
            p[i].fd = g_chat[i].out;
            p[i].events = POLLIN;
            p[i].revents = 0;
        }
        if (poll(p, (nfds_t)g_chats, left > 20 ? 20 : (int)left + 1) <= 0) continue;
        for (i = 0; i < g_chats; i++)
            if (p[i].revents) {
                char data[65536];
                ssize_t n = read(p[i].fd, data, sizeof(data));
                if (n > 0) keep(&g_chat[i], data, (size_t)n);
                else if (n == 0) { close(g_chat[i].out); g_chat[i].out = -1; }
            }
    }
}

static void quiet(double ms) { listen_for(NULL, 0, "", ms); }

static void typed(Chat *c, const char *data, size_t len)
{
    while (len > 0) {
        ssize_t n = write(c->in, data, len);
        if (n > 0) { data += n; len -= (size_t)n; }
        else if (errno == EAGAIN) quiet(1);
        else return;
    }
}

static void say(Chat *c, const char *format, ...)
{
    static char text[200000];
    va_list args;
    int n;
    va_start(args, format);
    n = vsnprintf(text, sizeof(text) - 1, format, args);
    va_end(args);
    text[n++] = '\n';
    typed(c, text, (size_t)n);
}

/* A line for everyone */
static void tell(Chat *c, const char *text) { say(c, g_say, text); }

static void new_network(Chat *c)
{
    int ready[2];
    char byte;
    if (pipe(ready) != 0) die("pipe");
    c->holder = fork();
    if (c->holder == 0) {
        if (unshare(CLONE_NEWNET) != 0) die("unshare");
        if (write(ready[1], "x", 1) != 1) _exit(2);
        for (;;) pause();
    }
    if (read(ready[0], &byte, 1) != 1) die("network");
    close(ready[0]);
    close(ready[1]);
    shell("ip link add v%d type veth peer name eth0 netns %d && ip link set v%d master %s up",
          c->number, (int)c->holder, c->number, g_bridge);
    shell("nsenter -t %d -n sh -c 'ip addr add %s.%d/24 brd + dev eth0; ip link set lo up; "
          "ip link set eth0 up; ip route add 255.255.255.255/32 dev eth0'",
          (int)c->holder, g_net, c->number + 100);
}

static void run(Chat *c, const char *name)
{
    int to[2], from[2];
    if (pipe2(to, O_CLOEXEC) != 0 || pipe2(from, O_CLOEXEC) != 0) die("pipe");
    c->pid = fork();
    if (c->pid == 0) {
        char path[64];
        dup2(to[0], 0);
        dup2(from[1], 1);
        dup2(from[1], 2);
        if (c->holder > 0) {
            int net;
            snprintf(path, sizeof(path), "/proc/%d/ns/net", (int)c->holder);
            net = open(path, O_RDONLY | O_CLOEXEC);
            if (net < 0 || setns(net, CLONE_NEWNET) != 0) _exit(3);
        }
        snprintf(path, sizeof(path), "/tmp/chat%d", c->number);
        shell("mkdir -p %s", path);
        if (chdir(path) != 0) _exit(3);
        execl(g_program, g_program, name, (char *)NULL);
        _exit(4);
    }
    close(to[0]);
    close(from[1]);
    c->in = to[1];
    c->out = from[0];
    fcntl(c->in, F_SETFL, O_NONBLOCK);
    fcntl(c->in, F_SETPIPE_SZ, 1 << 20);
}

static Chat *start(const char *name)
{
    Chat *c = &g_chat[g_chats];
    memset(c, 0, sizeof(*c));
    c->number = g_chats;
    new_network(c);
    run(c, name);
    g_chats++;
    return c;
}

static int gone(const Chat *c, double ms);

/* Asked first, so that it says goodbye and writes its log to the end */
static void end_last(void)
{
    Chat *c = &g_chat[g_chats - 1];
    int k;
    kill(c->pid, SIGTERM);
    kill(c->pid, SIGCONT);
    if (!gone(c, 3000)) {
        kill(c->pid, SIGKILL);
        waitpid(c->pid, NULL, 0);
    }
    g_chats--;
    if (c->holder > 0) {
        kill(c->holder, SIGKILL);
        waitpid(c->holder, NULL, 0);
    }
    close(c->in);
    if (c->out >= 0) close(c->out);
    for (k = 0; k < c->lines; k++) free(c->line[k].text);
    free(c->line);
    free(c->part);
    shell("ip link del v%d 2>/dev/null; true", c->number);
}

static void end_all(void) { while (g_chats > 0) end_last(); }

static void cable(const Chat *c, int in) { shell("ip link set v%d %s", c->number, in ? "up" : "down"); }

/* How many others c lists */
static int others(Chat *c)
{
    int from = c->lines, i, n = 0;
    say(c, "/list");
    quiet(150);
    for (i = from; i < c->lines; i++) {
        const char *p = c->line[i].text + strspn(c->line[i].text, " >");
        if (*p >= '1' && *p <= '9' && strchr(p, '.') && strstr(p, ". ") && !strstr(p, "(cut off)")) n++;
    }
    return n;
}

static void meet(int each)
{
    double from = now_ms();
    int i;
    for (i = 0; i < g_chats; i++)
        while (others(&g_chat[i]) < each)
            if (now_ms() - from > 40000) { fault("program %d never met the others", i); return; }
}

static void said_since(const Chat *c, int from, int most)
{
    int i;
    for (i = from; i < c->lines && i < from + most; i++)
        printf("    it says, at %.1f s: %.160s\n", (c->line[i].at - g_began) / 1000, c->line[i].text);
    if (i == from) printf("    it says nothing\n");
}

/* A line that is a message and has this in it */
static int count(const Chat *c, int from, const char *text)
{
    int i, n = 0;
    for (i = from; i < c->lines; i++)
        if (strstr(c->line[i].text, text)) n++;
    return n;
}

static int order(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static void show_times(const char *what, double *t, int n)
{
    if (n == 0) { fault("%s: none arrived", what); return; }
    qsort(t, (size_t)n, sizeof(*t), order);
    printf("%s: median %.1f ms, 9 of 10 within %.1f ms, longest %.1f ms, of %d lines\n",
           what, t[n / 2], t[n * 9 / 10], t[n - 1], n);
}

static double cpu_ms(const Chat *c)
{
    clockid_t id;
    struct timespec t = {0, 0};
    if (clock_getcpuclockid(c->pid, &id) == 0) clock_gettime(id, &t);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

static long resident_kb(const Chat *c)
{
    char path[64], line[256];
    long kb = -1;
    FILE *f;
    snprintf(path, sizeof(path), "/proc/%d/status", (int)c->pid);
    f = fopen(path, "r");
    while (f && fgets(line, sizeof(line), f)) sscanf(line, "VmRSS: %ld", &kb);
    if (f) fclose(f);
    return kb;
}

/* --------------------------------------------------------------- checks */

static void check_latency(void)
{
    double t[50];
    int i, n = 0;
    Chat *a = start("Anna"), *b = start("Bert");
    meet(1);
    for (i = 0; i < 50; i++) {
        char text[32];
        double sent;
        int from = b->lines, at;
        snprintf(text, sizeof(text), "tick-%d-tock", i);
        sent = now_ms();
        tell(a, text);
        at = listen_for(b, from, text, 2000);
        if (at >= 0) t[n++] = b->line[at].at - sent;
        quiet(60 + i % 7 * 3);
    }
    show_times("from Return to the other screen", t, n);
    if (n < 50) fault("%d of 50 lines did not arrive", 50 - n);
}

static void check_idle(int people)
{
    double used[MAX_CHATS];
    int i;
    for (i = 0; i < people; i++) { char n[16]; snprintf(n, sizeof(n), "P%d", i); start(n); }
    meet(people - 1);
    quiet(12000);           /* until talk has died down */
    for (i = 0; i < people; i++) used[i] = cpu_ms(&g_chat[i]);
    quiet(30000);
    printf("nobody types, %d people: processor used %.2f ms a second (%.3f %% of one)\n", people,
           (cpu_ms(&g_chat[0]) - used[0]) / 30.0, (cpu_ms(&g_chat[0]) - used[0]) / 300.0);
}
static void check_idle2(void) { check_idle(2); }
static void check_idle8(void) { check_idle(8); }

/* Lines tag-0 ... tag-(n-1) at c: lost, doubled, out of order */
/* A writer, if given, may have been told from which line on they did not arrive */
static void judge_told(const Chat *c, const Chat *writer, const char *tag, int n, const char *what)
{
    int i, next = 0, lost = 0, untold = 0, told = n, twice = 0, mixed = 0, got = 0;
    char *seen = room_for((size_t)n);
    size_t len = strlen(tag);
    for (i = 0; i < c->lines; i++) {
        const char *p = strstr(c->line[i].text, tag);
        int k;
        if (!p || p[len] != '-') continue;
        k = atoi(p + len + 1);
        if (k < 0 || k >= n) continue;
        if (seen[k]++) { twice++; continue; }
        got++;
        if (k < next) mixed++;
        else next = k + 1;
    }
    for (i = 0; writer && i < writer->lines; i++) {
        const char *p = strstr(writer->line[i].text, "may not have got"), *q = p ? strstr(p, tag) : NULL;
        if (q && atoi(q + len + 1) < told) told = atoi(q + len + 1);
    }
    for (i = 0; i < n; i++) { lost += !seen[i]; if (!seen[i] && i < told) untold++; }
    printf("%s: %d of %d arrived, %d twice, %d out of order\n", what, got, n, twice, mixed);
    if (lost && !untold)
        printf("%s: the writer was told that what follows line %d may be missing\n", what, told);
    if (untold || twice || mixed)
        fault("%s: %d lost without a word to the writer, %d twice, %d out of order", what, untold, twice, mixed);
    free(seen);
}

static void judge_series(const Chat *c, const char *tag, int n, const char *what)
{
    judge_told(c, NULL, tag, n, what);
}

static void check_paste(void)
{
    char *all = room_for(300 * 64), *p = all;
    int i, from;
    double began;
    Chat *a = start("Anna"), *b = start("Bert");
    meet(1);
    from = a->lines;
    for (i = 0; i < 300; i++) {
        char text[32];
        snprintf(text, sizeof(text), "paste-%d-", i);
        p += sprintf(p, g_say, text);
        *p++ = '\n';
    }
    began = now_ms();
    typed(a, all, (size_t)(p - all));
    i = listen_for(b, 0, "paste-299-", 5000);
    quiet(500);
    if (i >= 0) printf("300 pasted lines took %.0f ms\n", b->line[i].at - began);
    judge_series(b, "paste", 300, "300 lines pasted at once");
    printf("    the writer was told %d times\n", count(a, from, "not ") + count(a, from, "ailed"));
    free(all);
}

/* Has it ended within so many ms? */
static int gone(const Chat *c, double ms)
{
    double end = now_ms() + ms;
    while (waitpid(c->pid, NULL, WNOHANG) == 0) {
        if (now_ms() > end) return 0;
        quiet(20);
    }
    return 1;
}

static void check_quit(void)
{
    int k, arrived = 0;
    Chat *a = start("Anna"), *b = start("Bert");
    for (k = 0; k < 5; k++) {
        char text[32];
        meet(1);
        snprintf(text, sizeof(text), "last-word-%d-", k);
        tell(a, text);
        usleep((unsigned)k * 3000);     /* in one read, or right behind */
        say(a, "/quit");
        if (listen_for(b, 0, text, 3000) >= 0) arrived++;
        quiet(1500);
        if (!gone(a, 1500)) {
            say(a, "");
            if (!gone(a, 5000)) { fault("/quit does not quit"); kill(a->pid, SIGKILL); waitpid(a->pid, NULL, 0); }
        }
        close(a->in);
        if (a->out >= 0) close(a->out);
        run(a, "Anna");
        quiet(1000);
    }
    printf("a line and /quit at once: %d of 5 lines arrived\n", arrived);
    if (arrived < 5) { fault("%d last lines lost", 5 - arrived); said_since(a, a->lines - 6, 6); }
}

static void check_long(void)
{
    static const int size[] = { 255, 900, 1000, 1100, 2000, 3900, 5000, 20000 };
    unsigned i;
    Chat *a = start("Anna"), *b = start("Bert");
    meet(1);
    for (i = 0; i < sizeof(size) / sizeof(size[0]); i++) {
        char *text = room_for((size_t)size[i] + 1);
        int from = b->lines, mine = a->lines, k, got = 0, whole;
        for (k = 0; k < size[i]; k++) text[k] = (char)(k % 9 == 8 ? ' ' : 'a' + k / 9 % 26);
        text[size[i] - 1] = '#';
        text[size[i]] = '\0';
        tell(a, text);
        whole = listen_for(b, from, "#", 1500) >= 0;
        for (k = from; k < b->lines; k++) {
            const char *p = strstr(b->line[k].text, ": ");
            got += p ? (int)strlen(p + 2) : 0;
        }
        printf("a line of %d bytes: %d came in %d lines, %s\n", size[i], got, b->lines - from,
               whole ? "to its end" : "without its end");
        if (!whole) {
            fault("a line of %d bytes lost its end", size[i]);
            quiet(200);
            said_since(a, mine, 3);
        }
        free(text);
    }
}

static void check_cable(void)
{
    static const int away[] = { 3, 12, 30 };
    unsigned i;
    Chat *a = start("Anna"), *b = start("Bert");
    meet(1);
    for (i = 0; i < 3; i++) {
        int mine = a->lines, from = b->lines, at, told;
        double back;
        char text[32], probe[32];
        cable(b, 0);
        quiet(300);
        snprintf(text, sizeof(text), "in-the-gap-%u-", i);
        tell(a, text);
        quiet(away[i] * 1000 - 300);
        cable(b, 1);
        back = now_ms();
        for (;;) {
            snprintf(probe, sizeof(probe), "probe-%u-", i);
            tell(a, probe);
            at = listen_for(b, from, probe, 250);
            if (at >= 0 || now_ms() - back > 60000) break;
        }
        printf("cable out for %d s: lines arrive again %.1f s after it is back\n", away[i],
               (now_ms() - back) / 1000);
        quiet(3000);
        at = count(b, from, text);
        told = count(a, mine, "ot sent") + count(a, mine, "ailed") + count(a, mine, "did not get")
            + count(a, mine, "may not");
        printf("  the line typed in the gap arrived %d times; the writer was told of trouble %d times\n",
               at, told);
        if (at != 1 && !told) fault("a line lost in silence, cable out for %d s", away[i]);
        if (at > 1) fault("a line arrived %d times", at);
        said_since(a, mine, 4);
        printf("  the other:\n");
        said_since(b, from, 4);
    }
}

/* Until a line of a's is on b's screen again: seconds */
static double flows_again(Chat *a, Chat *b, const char *probe)
{
    double back = now_ms();
    int from = b->lines;
    do tell(a, probe);
    while (listen_for(b, from, probe, 250) < 0 && now_ms() - back < 60000);
    return (now_ms() - back) / 1000;
}

/* A computer sleeps, and its address changes, while csend is open */
static void check_sleep(void)
{
    Chat *a = start("Anna"), *b = start("Bert");
    int mine, from, i, told;
    double s, typed_at;
    meet(1);
    for (i = 0; i < 2; i++) {
        mine = a->lines;
        from = b->lines;
        if (i == 0) {
            kill(b->pid, SIGSTOP);
            quiet(1000);
            tell(a, "while-away-0");
            quiet(59000);
            kill(b->pid, SIGCONT);
        } else {
            shell("nsenter -t %d -n sh -c 'ip addr flush dev eth0; ip addr add %s.%d/24 brd + dev eth0; "
                  "ip route add 255.255.255.255/32 dev eth0'", (int)b->holder, g_net, 150);
            tell(a, "while-away-1");
        }
        typed_at = now_ms();
        s = flows_again(a, b, i ? "probe-1" : "probe-0");
        printf("%s: lines arrive again after %.1f s\n", i ? "another address" : "60 s of sleep", s);
        if (s > 15) fault("they do not find each other again within 15 s");
        quiet(5000);
        told = -1;
        if (count(b, from, i ? "while-away-1" : "while-away-0") != 1) {
            told = listen_for(a, mine, "may not have got", 90000);
            if (told < 0) fault("a line lost in silence");
        }
        if (told >= 0) printf("  the writer hears after %.0f s that the line typed meanwhile may not have arrived\n",
                              (a->line[told].at - typed_at) / 1000);
        said_since(a, mine, 5);
        printf("  the other:\n");
        said_since(b, from, 5);
        from = a->lines;
        tell(b, i ? "answer-1" : "answer-0");
        if (listen_for(a, from, i ? "answer-1" : "answer-0", 5000) < 0) fault("no answer comes");
    }
}

static void check_leave(void)
{
    int from;
    double t;
    Chat *a = start("Anna"), *b = start("Bert"), *c = start("Cleo");
    meet(2);
    from = a->lines;
    say(b, "/quit");
    quiet(4000);
    printf("somebody quits; Anna's screen:\n");
    said_since(a, from, 4);
    if (count(a, from, "Bert") == 0) fault("nobody is told that Bert left");
    from = a->lines;
    t = now_ms();
    cable(c, 0);
    while (others(a) > 0 && now_ms() - t < 30000) { }
    printf("somebody's cable is pulled: no longer listed as here after %.1f s; Anna's screen:\n", (now_ms() - t) / 1000);
    said_since(a, from, 3);
    if (count(a, from, "Cleo") == 0) fault("nobody is told that Cleo was cut off");
}

static void check_wrong_person(void)
{
    int from, i;
    char name[16] = "";
    Chat *a = start("Anna");
    start("Bert"); start("Cleo"); start("Dora");
    meet(3);
    from = a->lines;
    say(a, "/list");
    quiet(200);
    for (i = from; i < a->lines; i++) {     /* who is number 2, and who is 1 */
        const char *p = strstr(a->line[i].text, "2. "), *q = strstr(a->line[i].text, "1. ");
        if (p) snprintf(name, sizeof(name), "%.4s", p + 3);
        if (q) {
            int k;
            for (k = 1; k < 4; k++) {
                static const char *const who[] = { "", "Bert", "Cleo", "Dora" };
                if (strncmp(q + 3, who[k], 4) == 0) say(&g_chat[k], "/quit");
            }
        }
    }
    quiet(3000);
    say(a, "/send 2 for-number-two-only");
    quiet(1500);
    for (i = 1; i < 4; i++) {
        static const char *const who[] = { "", "Bert", "Cleo", "Dora" };
        if (count(&g_chat[i], 0, "for-number-two-only")) {
            printf("number 2 on the screen was %s; the line went to %s\n", name, who[i]);
            if (strcmp(name, who[i]) != 0) fault("a private line went to the wrong person");
            return;
        }
    }
    printf("the line for %s went to nobody\n", name);
    fault("a private line was lost");
    said_since(a, a->lines - 2, 2);
}

static void check_same_name(void)
{
    int from;
    Chat *a = start("Anna");
    start("Mac"); start("Mac");
    meet(2);
    from = a->lines;
    say(a, "/list");
    quiet(200);
    printf("two people with one name:\n");
    said_since(a, from, 6);
}

static void check_accents(void)
{
    static const char text[] = "caf\xC3\xA9 \xE2\x80\x9Cna\xC3\xAFve\xE2\x80\x9D \xE2\x80\x94 \xE2\x82\xAC";
    Chat *a = start("Anna"), *b = start("Bert");
    meet(1);
    tell(a, text);
    if (listen_for(b, 0, text, 2000) < 0) fault("accents do not arrive between two Linux machines");
    else printf("accents arrive between two Linux machines\n");
    tell(a, "a word --id=7 and more#");
    if (listen_for(b, 0, "and more#", 1000) < 0) fault("a line with --id= in it is cut");
}

static void check_evening(void)
{
    int i;
    long before, after;
    Chat *a = start("Anna"), *b = start("Bert");
    meet(1);
    quiet(500);
    before = resident_kb(b);
    for (i = 0; i < 5000; i++) {
        char text[64];
        snprintf(text, sizeof(text), "evening-%d- a line of some length", i);
        tell(a, text);
        listen_for(b, b->lines > 50 ? b->lines - 50 : 0, text, 500);
    }
    quiet(1000);
    after = resident_kb(b);
    judge_series(b, "evening", 5000, "5000 lines");
    printf("memory of the reader: %ld KB before, %ld KB after; of the writer now %ld KB\n", before, after,
           resident_kb(a));
    if (after > before + 1024) fault("memory grows");
}

static void check_eight(void)
{
    int i, k;
    double began, used[MAX_CHATS];
    for (i = 0; i < 8; i++) { char n[16]; snprintf(n, sizeof(n), "P%d", i); start(n); }
    meet(7);
    began = now_ms();
    for (i = 0; i < 8; i++) used[i] = cpu_ms(&g_chat[i]);
    for (k = 0; k < 100; k++) {
        for (i = 0; i < 8; i++) {
            char text[64];
            snprintf(text, sizeof(text), "from%d-%d- hello to all of you", i, k);
            tell(&g_chat[i], text);
        }
        quiet(200);
    }
    printf("eight people, five lines a second each for 20 s: %.1f ms of processor a second\n",
           (cpu_ms(&g_chat[0]) - used[0]) / (now_ms() - began) * 1000);
    quiet(2000);
    for (i = 0; i < 8; i++)
        for (k = 0; k < 8; k++) {
            char tag[16], what[48];
            if (k == i) continue;
            snprintf(tag, sizeof(tag), "from%d", k);
            snprintf(what, sizeof(what), "P%d hears P%d", i, k);
            if (i < 2 && k < 3) judge_series(&g_chat[i], tag, 100, what);
            else {
                int before = g_faults;
                FILE *real = stdout;
                stdout = fopen("/dev/null", "w");
                judge_series(&g_chat[i], tag, 100, what);
                fclose(stdout);
                stdout = real;
                if (g_faults > before) printf("FAULT: %s: lines lost, doubled or mixed up\n", what);
            }
        }
}

/* One of three stops reading, as a Mac does while a menu is held down. What he
   should have had must not keep the third from getting it. */
static void check_frozen(void)
{
    int i, mine;
    double t[40], last = 0, gap = 0;
    int n = 0;
    Chat *a = start("Anna"), *b = start("Bert"), *c = start("Cleo");
    char *text = room_for(1000);
    meet(2);
    mine = a->lines;
    printf("frozen at %.1f s\n", (now_ms() - g_began) / 1000);
    kill(c->pid, SIGSTOP);
    for (i = 0; i < 3000; i++) {     /* fill the way to Cleo: a pipe holds some */
        memset(text, 'x', 900);
        sprintf(text, "fill-%d-", i);
        text[strlen(text)] = 'x';
        text[900] = '\0';
        tell(a, text);
        if (i % 10 == 9) quiet(20);
    }
    for (i = 0; i < 20; i++) {
        char probe[32];
        double sent = now_ms();
        int from = b->lines, at;
        snprintf(probe, sizeof(probe), "probe-%d-", i);
        tell(a, probe);
        at = listen_for(b, from, probe, 10000);
        if (at >= 0) t[n++] = b->line[at].at - sent;
    }
    printf("one of three is frozen, 3000 lines of 900 bytes, then 20 short ones to the third\n");
    show_times("  the short ones", t, n);
    for (i = 0; i < n; i++)
        if (t[i] > 5000) fault("a line to a healthy person was held up for %.0f ms by a frozen one", t[i]);
    if (n < 20) fault("%d of 20 lines never reached a healthy person", 20 - n);
    judge_series(b, "fill", 3000, "  the long ones");
    for (i = 0; i < b->lines; i++) {
        if (!strstr(b->line[i].text, "fill-")) continue;
        if (last > 0 && b->line[i].at - last > gap) gap = b->line[i].at - last;
        last = b->line[i].at;
    }
    printf("  the longest time in which none of them came: %.0f ms\n", gap);
    if (gap > 10000) fault("a frozen person held up a healthy one for %.0f ms", gap);
    quiet(3000);
    kill(c->pid, SIGCONT);
    quiet(6000);
    judge_told(c, a, "fill", 3000, "  the frozen one, after he wakes");
    said_since(a, a->lines > mine + 4 ? a->lines - 4 : mine, 4);
    free(text);
}

static void check_alone(void)
{
    Chat *a = start("Anna");
    quiet(12000);
    printf("alone for 12 s:\n");
    said_since(a, 0, 20);
    tell(a, "is anybody there");
    quiet(500);
    printf("a line with nobody there:\n");
    said_since(a, a->lines - 1, 2);
}

/* Two csends on one machine: the second says what is wrong */
static void check_port(void)
{
    Chat *a = start("Anna"), *b = &g_chat[g_chats++];
    quiet(2000);
    memset(b, 0, sizeof(*b));
    b->number = g_chats - 1;
    b->holder = a->holder;
    run(b, "Bert");
    b->holder = 0;
    quiet(3000);
    printf("csend is open twice; the second says:\n");
    said_since(b, 0, 5);
    if (!count(b, 0, "Is csend open twice?")) fault("it does not say what is wrong");
}

/* ------------------------------------------------------ beside a Mac SE */

/* One command for the emulator: ask, then read the answer. The emulated Mac
   stands still only from one command to the next that is already waiting, so
   what belongs to one moment is asked all at once. */
static int ask_mac(const char *command, const char *rest)
{
    struct sockaddr_un to;
    char line[1024], *p = line;
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    memset(&to, 0, sizeof(to));
    to.sun_family = AF_UNIX;
    snprintf(to.sun_path, sizeof(to.sun_path), "%s", g_mac);
    if (connect(s, (struct sockaddr *)&to, sizeof(to)) != 0) die(g_mac);
    p += sprintf(p, "[\"%s\", \"", command);
    for (; *rest; rest++) { if (*rest == '"' || *rest == '\\') *p++ = '\\'; *p++ = *rest; }
    p += sprintf(p, "\"]\n");
    if (write(s, line, (size_t)(p - line)) < 0) die("mac");
    return s;
}

static const char *answer(int s)
{
    static char reply[65536];
    size_t have = 0;
    ssize_t n;
    while ((n = read(s, reply + have, sizeof(reply) - 1 - have)) > 0) have += (size_t)n;
    reply[have] = '\0';
    close(s);
    return reply;
}

static const char *mac(const char *command, const char *rest) { return answer(ask_mac(command, rest)); }

/* The emulator ends when it has waited in vain, and may say so, or only that it
   has ended, or nothing. */
static int gave_up(const char *reply)
{
    return !*reply || strstr(reply, "TIMEOUT") || strstr(reply, "powered off") || strstr(reply, "Error");
}

/* Ticks, out of "$0000016A: 0012 3456" */
static unsigned ticks_in(const char *reply)
{
    unsigned high, low;
    const char *p = strchr(reply, ':');
    return p && sscanf(p + 1, "%x %x", &high, &low) == 2 ? high << 16 | low : 0;
}

/* The emulated Mac's clock in ms. On a busy computer it runs slower than a real
   one, so what belongs to the Mac is timed and paced by it. */
static double mac_ms(const char *reply) { return ticks_in(reply) * 1000.0 / 60.15; }
static double mac_now(void) { return mac_ms(mac("raw", "x/2w 0x16A")); }

static void mac_quiet(double ms)
{
    double until = mac_now() + ms;
    do quiet(5); while (mac_now() < until);
}

static void mac_until(double when) { while (mac_now() < when) quiet(5); }

/* Sends `text`; from then until the Mac draws `sign`: ms of the Mac, or -1. The
   window has to be full (fill_window): TextEdit draws a line that it puts into a
   half empty one too early, before it can be seen. */
static double drawn_after(Chat *a, const char *text, const char *sign, int seconds)
{
    char wait[64];
    double sent, drawn;
    int s[3];
    snprintf(wait, sizeof(wait), "wait text \"%s\" %ds", sign, seconds);
    s[0] = ask_mac("raw", "x/2w 0x16A");
    s[1] = ask_mac("raw", wait);
    s[2] = ask_mac("raw", "x/2w 0x16A");
    sent = mac_ms(answer(s[0]));
    tell(a, text);
    if (gave_up(answer(s[1]))) { close(s[2]); return -1; }
    drawn = mac_ms(answer(s[2]));
    return drawn - sent;
}

static void fill_window(Chat *a)
{
    int i;
    for (i = 0; i < 20; i++) { tell(a, "a line to fill the window"); mac_quiet(200); }
    mac_quiet(1500);
}

/* The Mac shows a line: from our Return to its being drawn */
static void check_to_mac(void)
{
    double t[50];
    int i, n = 0;
    Chat *a = start("Linux");
    meet(1);
    fill_window(a);
    for (i = 0; i < 50; i++) {
        char text[32];
        quiet(170 + i % 11 * 23);
        snprintf(text, sizeof(text), "zz%dq", i);
        t[n] = drawn_after(a, text, text, 4);
        if (t[n] < 0) { fault("line %d not drawn within 4 s", i); break; }
        n++;
    }
    if (n) show_times("from Return on Linux to the line drawn on the Mac SE", t, n);
}

/* Forty lines at once, three times */
static void check_mac_burst(void)
{
    double ms;
    int i, k;
    Chat *a = start("Linux");
    meet(1);
    for (k = 0; k < 3; k++) {
        ms = -1;
        for (i = 0; i < 40; i++) {
            char text[64];
            snprintf(text, sizeof(text), "burst %d of forty lines sent at once", i);
            if (i < 39) { tell(a, text); quiet(12); }
            else { snprintf(text, sizeof(text), "zzburst%dq", k); ms = drawn_after(a, text, text, 60); }
        }
        printf("the last of 40 lines sent in half a second is drawn on the Mac SE after %.0f ms\n", ms);
        if (ms < 0 || ms > 2500) fault("more than 2.5 s");
        quiet(3000);
    }
}

/* A text that is long full */
static void check_mac_full(void)
{
    double ms = -1, t[20];
    int i, n = 0;
    Chat *a = start("Linux");
    meet(1);
    for (i = 0; i < 700; i++) {
        char text[96];
        snprintf(text, sizeof(text), "%d: the quick brown fox jumps over the lazy dog, and back", i);
        tell(a, text);
        mac_quiet(350);
    }
    quiet(15000);
    for (i = 0; i < 20; i++) {
        char text[32];
        snprintf(text, sizeof(text), "zf%dq", i);
        ms = drawn_after(a, text, text, 10);
        if (ms < 0) { fault("after 740 lines the Mac shows no new one"); break; }
        t[n++] = ms;
        quiet(50);
    }
    if (n) show_times("with a full text, from Return on Linux to drawn on the Mac SE", t, n);
}

/* The text is full and loses its oldest quarter: the line that brings it about
   must not take seconds, as nobody can type meanwhile */
static void check_mac_drop(void)
{
    enum { LINES = 150 };
    double t[LINES];
    char text[128];
    int i, n = 0;
    Chat *a = start("Linux");
    meet(1);
    for (i = 0; i < 230; i++) {
        snprintf(text, sizeof(text), "%d: the quick brown fox jumps over the lazy dog, and back, and then again and again and once more", i);
        tell(a, text);
        mac_quiet(330);
    }
    quiet(8000);
    for (i = 0; i < LINES; i++) {
        char sign[16];
        snprintf(sign, sizeof(sign), "zd%dq", i);
        snprintf(text, sizeof(text), "%s quick brown fox jumps over the lazy dog, and back, and then again and again", sign);
        t[n] = drawn_after(a, text, sign, 15);
        if (t[n] < 0) { fault("line %d not drawn within 15 s", i); break; }
        n++;
    }
    if (n) show_times("while the oldest quarter of a full text goes, from Return on Linux to drawn on the Mac SE", t, n);
    for (i = 0; i < n; i++) if (t[i] > 1000) { fault("line %d took %.0f ms", i, t[i]); break; }
}

/* The Mac sends a line: its field gets a word and Return */
static void check_from_mac(void)
{
    double t[50];
    int i, n = 0;
    Chat *a = start("Linux");
    meet(1);
    for (i = 0; i < 50; i++) {
        char text[32];
        double sent;
        int from, at;
        snprintf(text, sizeof(text), "zq%dz", i);
        mac("type", text);
        quiet(400 + i % 11 * 23);
        from = a->lines;
        mac("raw", "key return");
        sent = now_ms();
        at = listen_for(a, from, text, 4000);
        if (at >= 0) t[n++] = a->line[at].at - sent;
        else fault("line %d from the Mac did not arrive", i);
    }
    show_times("from Return on the Mac SE to Linux", t, n);
}

/* The same for the first line after a silence, when the Mac looks less often */
static void check_to_mac_quiet(void)
{
    double t[12];
    int i, n = 0;
    Chat *a = start("Linux");
    meet(1);
    fill_window(a);
    for (i = 0; i < 12; i++) {
        char text[32];
        mac_quiet(11000 + i % 11 * 93);
        snprintf(text, sizeof(text), "zs%dq", i);
        t[n] = drawn_after(a, text, text, 8);
        if (t[n] < 0) { fault("line %d not drawn within 8 s", i); break; }
        n++;
    }
    show_times("the first line after 11 s of silence, from Return on Linux to drawn on the Mac SE", t, n);
}

/* A letter typed while lines come in: from the key to its being drawn. Many of
   them, as it is the longest that counts. */
#define LETTERS     200
#define LETTER_MS   100
static void type_letters(Chat *a, int with_lines)
{
    static const char letters[] = "qxzvkj";
    double t[LETTERS];
    double last = mac_now();
    int i, n = 0, late = 0;
    for (i = 0; i < LETTERS; i++) {
        char key[16], wait[32];
        unsigned before = 0, after = 0;     /* by the Mac's own clock, in ticks */
        int s[4];
        if (i % 6 == 0) mac("type", " ");        /* words, and a new message now and then */
        if (i % 90 == 89) { mac("raw", "key cmd-a"); quiet(200); mac("raw", "key cmd-x"); quiet(300); }
        mac_until(last + 40 + i % 11 * 15);     /* a line comes at any moment between two letters */
        if (with_lines && i % 2 == 0) tell(a, "one more line to read");
        mac_until(last + 190 + i % 3 * 10);     /* five letters a second */
        last = mac_now();
        snprintf(key, sizeof(key), "key %c", letters[i % 6]);
        snprintf(wait, sizeof(wait), "wait text \"%c\" 3s", letters[i % 6]);
        mac("raw", "clear");
        s[0] = ask_mac("raw", "x/2w 0x16A");
        s[1] = ask_mac("raw", key);
        s[2] = ask_mac("raw", wait);
        s[3] = ask_mac("raw", "x/2w 0x16A");
        before = ticks_in(answer(s[0]));
        answer(s[1]);
        if (!gave_up(answer(s[2]))) after = ticks_in(answer(s[3]));
        if (!after) { fault("letter %d was not drawn", i); break; }
        t[n++] = (after - before) * 1000.0 / 60.15;
        late += t[n - 1] > LETTER_MS;
        if (t[n - 1] > LETTER_MS) printf("  letter %d, number %d of its message: %.0f ms\n", i, (i + 1) % 90, t[n - 1]);
    }
    if (n) show_times(with_lines ? "from a key to its letter on the Mac SE, while lines come in" :
                      "from a key to its letter on the Mac SE, while nobody writes", t, n);
    if (late) fault("%d of %d letters came later than after %d ms", late, n, LETTER_MS);
}

static void check_mac_typing(void)
{
    Chat *a = start("Linux");
    meet(1);
    type_letters(a, 0);
    type_letters(a, 1);
}

/* Ten lines come at once and a key is pressed while they are being drawn: the
   letter waits for a piece of that work, not for all of it */
static void check_mac_order(void)
{
    enum { TIMES = 20 };
    Chat  *a = start("Linux");
    double t[TIMES];
    char   text[40];
    int    i, k, n = 0, late = 0;
    meet(1);
    for (k = 0; k < TIMES; k++) {
        unsigned before = 0, after = 0;
        int s[5];
        s[0] = ask_mac("raw", "wait text \"zfirstz\" 10s");
        s[1] = ask_mac("raw", "x/2w 0x16A");
        s[2] = ask_mac("raw", "key q");
        s[3] = ask_mac("raw", "wait text \"q\" 5s");
        s[4] = ask_mac("raw", "x/2w 0x16A");
        tell(a, "zfirstz");
        for (i = 0; i < 9; i++) { snprintf(text, sizeof(text), "line %d of many", i); tell(a, text); }
        if (gave_up(answer(s[0]))) { fault("no line is drawn"); return; }
        before = ticks_in(answer(s[1]));
        answer(s[2]);
        if (!gave_up(answer(s[3]))) after = ticks_in(answer(s[4]));
        if (!after) { fault("the letter was not drawn"); return; }
        t[n++] = (after - before) * 1000.0 / 60.15;
        late += t[n - 1] > LETTER_MS;
        mac_quiet(2500);
    }
    show_times("from a key, pressed while ten lines are being drawn, to its letter", t, n);
    if (late) fault("%d of %d letters came later than after %d ms", late, n, LETTER_MS);
}

/* While the Save dialog stands on the Mac, the others hear that their lines
   arrive, and nobody is cut off */
static void check_mac_save(void)
{
    Chat  *a = start("Linux");
    int    i, from, others = 0, opened[2];
    double ms;

    meet(1);
    fill_window(a);
    opened[0] = ask_mac("raw", "key cmd-s");
    opened[1] = ask_mac("raw", "wait text \"Save\" 10s");
    answer(opened[0]);
    if (gave_up(answer(opened[1]))) fault("no Save dialog came");
    from = a->lines;
    for (i = 0; i < 20; i++) {          /* longer than it takes to be cut off */
        quiet(1000);
        if (i % 5 == 0) tell(a, "a line while the dialog is open");
    }
    ms = drawn_after(a, "zzbehindq", "zzbehindq", 10);
    for (i = from; i < a->lines; i++)
        others += strstr(a->line[i].text, " is cut") || strstr(a->line[i].text, "not arrive");
    printf("20 s with the Save dialog open: %d warnings on Linux, a line is drawn behind it after %.0f ms\n",
           others, ms);
    if (others || ms < 0) fault("the chat stands still behind the Save dialog");
    mac("raw", "key cmd-.");
}

/* ": " and the sign, as only the text in the window has it */
static int mac_has(const char *sign)
{
    char find[200], *p = find;
    p += sprintf(p, "find 0x10000 0x3f0000 0x3A 0x20");
    for (; *sign; sign++) p += sprintf(p, " 0x%02X", (unsigned char)*sign);
    return !strstr(mac("raw", find), "not found");
}

/* Seven others write to the Mac, and somebody writes there too: a minute of
   lively talk, then everybody pastes six lines at once */
static void check_mac_eight(void)
{
    enum { OTHERS = MAX_CHATS - 1, MINUTE = 20, PASTE = 6 };
    Chat  *who[OTHERS];
    char   text[200], sign[OTHERS][16], name[16];
    int    i, k, from[OTHERS], arrived = 0, typed_lines = 0;
    double began, ms, longest;

    for (i = 0; i < OTHERS; i++) {
        snprintf(name, sizeof(name), "Person %d", i + 1);
        who[i] = start(name);
    }
    meet(OTHERS);                       /* six programs and the Mac */
    for (i = 0; i < OTHERS; i++) from[i] = who[i]->lines;
    for (k = 0; k < MINUTE; k++) {      /* each a line every three seconds */
        began = mac_now();
        if (k % 4 == 0) { snprintf(text, sizeof(text), "mz%dz", typed_lines++); mac("type", text); mac("raw", "key return"); }
        for (i = 0; i < OTHERS; i++) {
            snprintf(text, sizeof(text), "line %d of a lively talk, as people write", k);
            tell(who[i], text);
            mac_quiet(350);
        }
        if (mac_now() - began < 3000) mac_quiet(3000 - (mac_now() - began));
    }
    ms = drawn_after(who[0], "zzlivelyq", "zzlivelyq", 15);
    printf("after a minute of eight people talking, 2.3 lines a second: the next line is drawn on the Mac SE after %.0f ms\n", ms);
    if (ms < 0) fault("the Mac fell behind");
    for (i = 0; i < OTHERS; i++)
        for (k = 0; k < typed_lines; k++) { snprintf(text, sizeof(text), "mz%dz", k); arrived += count(who[i], from[i], text) == 1; }
    printf("lines typed on the Mac meanwhile that arrived once at each of %d: %d of %d\n", OTHERS, arrived, OTHERS * typed_lines);
    if (arrived != OTHERS * typed_lines) fault("a line from the Mac is missing or double");
    began = mac_now();
    for (i = 0; i < OTHERS; i++) {
        for (k = 0; k < PASTE - 1; k++) { snprintf(text, sizeof(text), "paste %d of six", k); tell(who[i], text); }
        snprintf(sign[i], sizeof(sign[i]), "ze%dq", i);
        tell(who[i], sign[i]);
    }
    for (i = 0; i < OTHERS; i++)        /* lines that are pushed up at once are never drawn */
        while (!mac_has(sign[i])) {
            if (mac_now() - began > 60000) { fault("the last line of person %d is not in the Mac's text", i + 1); return; }
            mac_quiet(500);
        }
    if (drawn_after(who[0], "zzafterq", "zzafterq", 20) < 0) fault("the next line is not drawn");
    longest = mac_now() - began;
    printf("seven people paste six lines each at once: all 42 and one more are shown on the Mac SE after %.0f ms\n", longest);
    if (longest > 2800) fault("more than 2.8 s");
}

/* The Mac's cable is out for a while (g_cable, its port at the bridge) */
static void check_mac_cable(void)
{
    static const int away[] = { 3, 12, 30 };
    Chat *a = start("Linux");
    int i, from;
    meet(1);
    for (i = 0; i < 3; i++) {
        char wait[64], probe[16];
        struct pollfd reply;
        double back;
        from = a->lines;
        shell("ip link set %s down", g_cable);
        quiet(1000);
        tell(a, "sent while the cable is out");
        quiet(away[i] * 1000 - 1000);
        snprintf(probe, sizeof(probe), "zc%dq", i);
        snprintf(wait, sizeof(wait), "wait text \"%s\" 60s", probe);
        reply.fd = ask_mac("raw", wait);
        reply.events = POLLIN;
        shell("ip link set %s up", g_cable);
        back = now_ms();
        do { tell(a, probe); quiet(1); } while (poll(&reply, 1, 1000) == 0);
        if (gave_up(answer(reply.fd))) { fault("no line reaches the Mac any more"); return; }
        printf("the Mac's cable out for %d s: lines are on its screen again %.1f s after it is back\n",
               away[i], (now_ms() - back) / 1000);
        if (now_ms() - back > 15000) fault("more than 15 s");
        quiet(8000);
        said_since(a, from, 4);
    }
}

/* "$000002AA: 1234 5678" */
static unsigned long_at(unsigned address)
{
    char look[32];
    snprintf(look, sizeof(look), "x/2w 0x%X", address);
    return ticks_in(mac("raw", look));
}

/* An evening in a few minutes: many lines and many comings and goings, and how
   much of the program's heap is free (ApplZone, zcbFree) */
static void check_mac_evening(void)
{
    /* A full text loses a quarter at a time, so free memory goes up and down by
       7500 bytes: the most that is free in a round is what has to stay. */
    enum { ROUNDS = 6, LINES = 500 };
    unsigned room[ROUNDS + 1] = {0}, least = 0, now;
    char text[120];
    int i, k;
    Chat *a = start("Linux");
    meet(1);
    for (k = 1; k <= ROUNDS; k++) {
        for (i = 0; i < 2; i++) {
            Chat *b = start("Visitor");
            quiet(8000);
            say(b, "/quit");
            quiet(2000);
            end_last();
        }
        for (i = 0; i < LINES; i++) {
            snprintf(text, sizeof(text), "%d: what people write to each other on an evening", (k - 1) * LINES + i);
            tell(a, text);
            mac_quiet(200);
            now = long_at(long_at(0x2AA) + 12);
            if (now > room[k]) room[k] = now;
            if (i == 0 || now < least) least = now;
        }
        quiet(5000);
        printf("free in the Mac's heap up to line %d and visit %d: %u to %u bytes\n", k * LINES, k * 2, least, room[k]);
    }
    if (room[ROUNDS] + 1024 < room[2]) fault("free memory falls: %u bytes less", room[2] - room[ROUNDS]);
    if (drawn_after(a, "zzeveningq", "zzeveningq", 15) < 0) fault("no line is drawn any more");
}

/* Was this drawn on the Mac a short while ago? */
static int mac_drew(const char *text) { return strstr(mac("raw", "info text"), text) != NULL; }

static void mac_key(const char *key)
{
    char line[32];
    snprintf(line, sizeof(line), "key %s", key);
    mac("raw", line);
    quiet(300);
}

static void mac_click(int x, int y)
{
    char line[48];
    snprintf(line, sizeof(line), "click %d %d hold 100ms", x, y);
    mac("raw", line);
    quiet(200);
}

/* Three people send 100 lines each as fast as they can. A letter may have to wait for the lines
   that one look at the network brings, but not for the drawing of all. */
static void check_mac_flood(void)
{
    enum { TIMES = 20, MOST_MS = 250 };
    Chat  *who[3] = { start("Anna"), start("Ben"), start("Carla") };
    double t[TIMES];
    char   text[80];
    int    i, n;
    meet(3);
    fill_window(who[0]);
    for (i = 0; i < 300; i++) {
        snprintf(text, sizeof(text), "line %d of very many that come faster than a Mac SE can draw", i);
        tell(who[i % 3], text);
    }
    for (n = 0; n < TIMES; n++) {
        unsigned before, after;
        int s[4];
        mac("raw", "clear");
        s[0] = ask_mac("raw", "x/2w 0x16A");
        s[1] = ask_mac("raw", "key q");
        s[2] = ask_mac("raw", "wait text \"q\" 15s");
        s[3] = ask_mac("raw", "x/2w 0x16A");
        before = ticks_in(answer(s[0]));
        answer(s[1]);
        if (gave_up(answer(s[2]))) { fault("the letter was not drawn within 15 s"); return; }
        after = ticks_in(answer(s[3]));
        t[n] = (after - before) * 1000.0 / 60.15;
        mac_quiet(310 + n % 7 * 45);
    }
    show_times("from a key to its letter while 300 lines come at once", t, n);
    for (i = 0; i < n; i++)
        if (t[i] > MOST_MS) { fault("a letter waited for %.0f ms", t[i]); break; }
}

/* What csend draws in pieces and ahead of TextEdit is the same picture as the
   whole window drawn anew, which an alert that is closed brings about. The caret
   blinks, so the two are compared until they are equal */
static void check_mac_redraw(void)
{
    static const char words[] = "qxzvkj qxzvkj qxzvkj qxzvkj qxzvkj qxzvkj qxzvkj qxzvkj qxzvkj qxzvkj "
                                "qxzvkj qxzvkj then they took the averyveryveryveryveryveryveryveryveryverylongone ";
    Chat *a = start("Linux");
    size_t i;
    int    k, same = 0;
    meet(1);
    for (k = 0; k < 3; k++) {
        char key[2] = "", text[200], drawn[100];
        for (i = 0; words[i]; i++) {
            key[0] = words[i];
            mac("type", key);
            if (i % 25 == 24) { mac("raw", "key delete"); mac("type", key); }
            if (i % 30 == 7) { snprintf(text, sizeof(text), "line %d.%d meanwhile", k, (int)i); tell(a, text); }
        }
        mac_quiet(3000);
        mac("raw", "move 300 30"); mac_quiet(200); mac("raw", "move 250 20"); mac_quiet(500);
        snprintf(text, sizeof(text), "drawn%d", k);
        snprintf(drawn, sizeof(drawn), "%.99s", mac("shot", text));      /* answers where it is */
        drawn[strcspn(drawn, "\n")] = '\0';
        mac("raw", "mousedown 22 9");
        quiet(1000);
        mac("raw", "move 60 26");
        quiet(1000);
        mac("raw", "mouseup");
        quiet(2000);
        mac_key("return");
        mac("raw", "move 300 30"); mac_quiet(200); mac("raw", "move 250 20"); mac_quiet(500);
        mac_quiet(3000);
        snprintf(text, sizeof(text), "redrawn%d", k);
        mac("shot", text);
        snprintf(text, sizeof(text), "wait screen \"%s\" 5s 100", drawn);
        if (gave_up(mac("raw", text))) {
            fault("what is on the screen after typing is not what is drawn anew, in round %d", k + 1);
            return;
        }
        same++;
    }
    printf("the window after typing 150 signs with lines between them is the same as drawn anew: %d of 3 times\n", same);
}

/* What the Mac has in its field is sent, and has to arrive like this */
static void sends(Chat *a, const char *what, const char *text)
{
    int from = a->lines, at;
    mac_key("return");
    at = listen_for(a, from, text, 5000);
    printf("%s: Linux gets \"%s\"\n", what, at < 0 ? "" : strstr(a->line[at].text, text));
    if (at < 0 || strcmp(strstr(a->line[at].text, text), text) != 0) {
        fault("%s: not \"%s\"", what, text);
        said_since(a, from, 3);
    }
}

/* Cut, copy, paste, undo, select all and the arrow keys */
static void check_mac_edit(void)
{
    Chat *a = start("Linux");
    meet(1);
    mac("type", "one two");
    mac_key("cmd-a"); mac_key("cmd-c"); mac_key("right"); mac_key("cmd-v");
    sends(a, "copy and paste", "Mac: one twoone two");
    mac("type", "three");
    mac_key("cmd-a"); mac_key("cmd-x"); mac_key("cmd-v"); mac_key("cmd-v");
    sends(a, "cut and paste twice", "Mac: threethree");
    mac("type", "keep");
    mac_key("cmd-a"); mac_key("cmd-x"); mac_key("cmd-z");
    sends(a, "cut and undo", "Mac: keep");
    mac("type", "ac");
    mac_key("left");
    mac("type", "b");
    mac_key("right");
    mac("type", "d");
    sends(a, "arrow keys", "Mac: abcd");
    mac("type", "first");
    mac_key("cmd-a");
    mac("type", "second");
    sends(a, "typing over what is selected", "Mac: second");
}

static void tell_long(Chat *a, const char *begin, int size)
{
    char text[200];
    int  n = snprintf(text, sizeof(text), "%s", begin);

    while (n < size) n += snprintf(text + n, sizeof(text) - (size_t)n, "and more ");
    tell(a, text);
}

/* Somebody reads further up while lines come: the text stays, and he is told */
static void check_mac_reading(void)
{
    char text[32];
    int i;
    Chat *a = start("Linux");
    meet(1);
    for (i = 0; i < 40; i++) { snprintf(text, sizeof(text), "to read, line %d", i); tell(a, text); mac_quiet(150); }
    quiet(2000);
    for (i = 0; i < 6; i++) mac_click(493, 54);
    mac("raw", "clear text");
    for (i = 0; i < 5; i++) { tell(a, "zhiddenq"); mac_quiet(300); }
    quiet(1500);
    printf("further up in the text, five lines come: %s, %s\n",
           mac_drew("zhiddenq") ? "the text moves" : "the text stays where it is",
           mac_drew("New lines below") ? "\"New lines below\" appears" : "nothing says so");
    if (mac_drew("zhiddenq") || !mac_drew("New lines below")) fault("reading further up is disturbed, or nobody is told");
    mac("shot", "below");
    for (i = 0; i < 60; i++) tell(a, "zhiddenq, and sixty come at once");
    mac_quiet(8000);
    if (mac_drew("zhiddenq")) fault("sixty lines at once disturb who reads further up");
    else printf("sixty more at once: the text stays where it is\n");
    for (i = 0; i < 20; i++) mac_click(493, 253);
    if (!mac_drew("zhiddenq")) fault("the new lines cannot be reached");
    /* a full text loses its oldest quarter; what is read has to stay all the same */
    mac("type", "to the end");
    mac_key("return");
    for (i = 0; i < 220; i++) { snprintf(text, sizeof(text), "zoldq %d ", i); tell_long(a, text, 150); mac_quiet(400); }
    mac_quiet(5000);
    for (i = 0; i < 6; i++) mac_click(493, 54);
    mac_quiet(2000);
    mac("shot", "place");
    mac("raw", "clear text");
    for (i = 0; i < 60; i++) { tell_long(a, "zlateq ", 150); mac_quiet(400); }
    mac_quiet(5000);
    mac("shot", "place-after");
    if (mac_drew("zlateq") || mac_drew("zoldq")) fault("who reads further up loses his place when the oldest lines go");
    else printf("the oldest lines of a full text go meanwhile: what is read stays where it is\n");
}

/* A line, and Command-Q at once: the last check, the program ends */
static void check_mac_quit(void)
{
    int at;
    Chat *a;
    quiet(25000);                       /* whoever an earlier check left behind is given up */
    a = start("Linux");
    meet(1);
    mac("type", "zlastq");
    answer(ask_mac("raw", "key return"));
    answer(ask_mac("raw", "key cmd-q"));
    at = listen_for(a, 0, "zlastq", 10000);
    printf("Return and Command-Q right after it: the line %s\n", at < 0 ? "is lost" : "arrives");
    if (at < 0) fault("the last line is lost");
    if (listen_for(a, 0, "has left", 10000) < 0) fault("nobody hears that the Mac has left");
}

/* The window as a person sees it; csend has just been started on the Mac */
static void check_mac_pictures(void)
{
    int i;
    Chat *a, *b;
    quiet(8000);
    mac("shot", "alone");
    a = start("Anna");
    b = start("Bert");
    meet(2);
    tell(a, "Hello Mac! Is your sister there, too?");
    quiet(600);
    tell(b, "Caf\xC3\xA9 at four \xE2\x80\x94 \xE2\x80\x9Cno later\xE2\x80\x9D, says M\xC3\xBCller");
    quiet(600);
    mac("type", "I will come.");
    mac_key("return");
    quiet(1500);
    mac("shot", "talk");
    mac_click(40, 80);
    mac("type", "only for you");
    quiet(1000);
    mac("shot", "private-before");
    mac_key("return");
    quiet(1500);
    mac("shot", "private");
    mac_click(40, 54);
    mac("type", "fifteen letters");
    for (i = 0; i < 7; i++) {           /* twice as much each time: the last does not fit */
        mac_key("cmd-a"); mac_key("cmd-c"); mac_key("right");
        if (i == 6) { quiet(1000); mac("shot", "limit"); }
        mac_key("cmd-v");
        quiet(1000);
    }
    mac("shot", "refused");
    mac_key("return");
    mac_key("cmd-a");
    mac_key("delete");
    mac_key("cmd-s");
    quiet(2500);
    mac("shot", "save");
    mac_key("cmd-.");
    mac("raw", "mousedown 22 9");
    quiet(1000);
    mac("raw", "move 60 26");
    quiet(1000);
    mac("raw", "mouseup");
    quiet(2000);
    mac("shot", "about");
    mac_key("return");
    (void)b;
}

/* csend has just been started: what it takes until a line is sent */
static void check_mac_first(void)
{
    int at;
    Chat *a = start("Linux");
    meet(1);
    mac("type", "zfirstq");
    mac_key("return");
    at = listen_for(a, 0, "zfirstq", 5000);
    printf("actions: 1 start csend, 2 type a line, 3 press Return; the line %s\n", at < 0 ? "does not arrive" : "arrives");
    if (at < 0) fault("no line arrives");
}

/* After mac-full: the top of the text says that older lines are gone, and the
   talk is saved (the disk is looked at when the Mac is off) */
static void check_mac_saved(void)
{
    int i;
    start("Linux");
    meet(1);
    for (i = 0; i < 60 && !mac_drew("Older lines are gone"); i++) mac_click(493, 70);
    /* the last rows with the arrow: the box of the bar is under the pointer now */
    mac("raw", "click 493 54 hold 6000ms");
    quiet(9000);
    printf("the oldest lines: %s\n", mac_drew("Older lines are gone") ? "a sentence at the top says that they are gone" : "nothing says so");
    if (!mac_drew("Older lines are gone")) fault("old lines vanish without a word");
    mac("shot", "older");
    mac_key("cmd-s");
    quiet(3000);
    mac_key("return");
    quiet(8000);
}

/* How much of the Mac's time is spent outside WaitNextEvent while nobody types.
   It is looked at 1000 times; it is waiting when the stack holds the address
   behind the WaitNextEvent trap. */
static void check_mac_idle(void)
{
    unsigned site[64], hits[64] = {0}, best = 0;
    int i, k, sites = 0, n = 1000;
    const char *p;
    start("Linux");
    meet(1);
    quiet(12000);
    for (p = mac("raw", "find 0x10000 0x3f0000 0xA8 0x60"); (p = strchr(p, '$')) != NULL && sites < 64; p++) {
        unsigned at;
        if (sscanf(p, "$%8X", &at) == 1) site[sites++] = at + 2;
    }
    for (i = 0; i < n; i++) {
        char wait[48];
        unsigned short word[300];
        int words = 0, s[2];
        snprintf(wait, sizeof(wait), "wait for %d", 20000000 + i * 7919 % 9000000);
        s[0] = ask_mac("raw", wait);
        s[1] = ask_mac("raw", "x/256w a7");
        answer(s[0]);
        for (p = strtok((char *)answer(s[1]), "\n"); p; p = strtok(NULL, "\n")) {
            unsigned w;
            int used;
            const char *q = strchr(p, ':');
            if (*p != '$' || !q) continue;
            if (words >= 256) break;
            for (q++; words < 256 && sscanf(q, " %4x%n", &w, &used) == 1; q += used) word[words++] = (unsigned short)w;
        }
        for (k = 0; k < sites; k++) {
            int j;
            for (j = 0; j + 1 < words; j++)
                if (((unsigned)word[j] << 16 | word[j + 1]) == site[k]) { hits[k]++; break; }
        }
    }
    for (k = 1; k < sites; k++) if (hits[k] > hits[best]) best = (unsigned)k;
    if (!sites || !hits[best]) { fault("no WaitNextEvent found at work (%d places)", sites); return; }
    printf("nobody types: %.1f %% of the Mac SE's time is spent outside WaitNextEvent\n",
           100.0 * (n - (int)hits[best]) / n);
}

/* -------------------------------------------------------------------- */

static const struct { const char *name; void (*run)(void); } checks[] = {
    { "latency", check_latency }, { "idle", check_idle2 }, { "idle8", check_idle8 },
    { "paste", check_paste }, { "quit", check_quit }, { "long", check_long },
    { "cable", check_cable }, { "sleep", check_sleep }, { "leave", check_leave }, { "person", check_wrong_person },
    { "names", check_same_name }, { "accents", check_accents }, { "evening", check_evening },
    { "eight", check_eight }, { "frozen", check_frozen }, { "alone", check_alone },
    { "to-mac", check_to_mac }, { "to-mac-quiet", check_to_mac_quiet }, { "from-mac", check_from_mac }, { "mac-idle", check_mac_idle }, { "mac-full", check_mac_full },
    { "mac-typing", check_mac_typing }, { "mac-save", check_mac_save }, { "mac-eight", check_mac_eight },
    { "mac-cable", check_mac_cable }, { "mac-evening", check_mac_evening },
    { "mac-edit", check_mac_edit }, { "mac-reading", check_mac_reading }, { "mac-quit", check_mac_quit },
    { "mac-burst", check_mac_burst }, { "mac-drop", check_mac_drop }, { "mac-pictures", check_mac_pictures }, { "mac-order", check_mac_order }, { "mac-flood", check_mac_flood }, { "mac-redraw", check_mac_redraw }, { "mac-first", check_mac_first }, { "mac-saved", check_mac_saved }, { "port", check_port },
};

/* A figure from the emulated Mac means something only if its clock kept up */
static void mac_clock(int end)
{
    static double real;
    static unsigned ticks;
    unsigned now = ticks_in(mac("raw", "x/2w 0x16A"));
    if (now == 0) return;               /* the emulator has ended */
    if (end) printf("  the Mac's clock meanwhile: %.0f %% of a real one\n",
                    100.0 * (now - ticks) / 60.15 / ((now_ms() - real) / 1000));
    ticks = now;
    real = now_ms();
}

int main(int argc, char **argv)
{
    unsigned k;
    int i;
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    if (argc < 3) { fprintf(stderr, "usage: lab PROGRAM [-s FORMAT] [-m SOCKET -b BRIDGE -n NET -c PORT] CHECK...\n"); return 2; }
    g_program = argv[1];
    for (i = 2; i + 1 < argc && argv[i][0] == '-'; i += 2) {
        if (argv[i][1] == 's') g_say = argv[i + 1];
        else if (argv[i][1] == 'b') g_bridge = argv[i + 1];
        else if (argv[i][1] == 'c') g_cable = argv[i + 1];
        else if (argv[i][1] == 'n') g_net = argv[i + 1];
        else g_mac = argv[i + 1];
    }
    if (!g_mac) shell("ip link add lab type bridge mcast_snooping 0 && ip link set lab up");
    for (; i < argc; i++) {
        for (k = 0; k < sizeof(checks) / sizeof(checks[0]); k++)
            if (strcmp(argv[i], checks[k].name) == 0) {
                g_began = now_ms();
                printf("== %s\n", argv[i]);
                if (g_mac) mac_clock(0);
                checks[k].run();
                if (g_mac) mac_clock(1);
                end_all();
                break;
            }
        if (k == sizeof(checks) / sizeof(checks[0])) { fprintf(stderr, "no check %s\n", argv[i]); return 2; }
    }
    printf("%d faults\n", g_faults);
    return g_faults != 0;
}
