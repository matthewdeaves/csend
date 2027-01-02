/*
 * part_posix.c -- a Linux machine or a Mac with Mac OS X plays its part (part.h).
 *
 *   csend-part NAME OTHERS [gentle]      the report goes to the standard output,
 *                                       PeerTalk's log to the file $CSEND_LOG
 *
 * It sits at a terminal of its own making, with the real input.c and
 * screen_words.c. A second process presses the keys there, so that a letter
 * also has to wait while this one is at work.
 */
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE        /* cfmakeraw and the like on a Mac */
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "clock.h"
#include "clog.h"
#include "input.h"
#include "part.h"
#include "screen.h"

#ifdef __APPLE__
#define KIND    "Mac OS X"
#else
#define KIND    "Linux"
#endif
#define KEY     'z'             /* in no line that is sent while letters are typed */
#define KEY_MS  150

static FILE *g_report;
static int   g_far = -1, g_pressed[2];  /* the terminal's other end; when a key was pressed */
static pid_t g_typist;
static unsigned long g_came;            /* the key that is not on the screen yet */

static void report(const char *line)
{
    fprintf(g_report, "%s\n", line);
    fflush(g_report);
}

static long free_memory(void) { return -1; }
static long turn_cost(void) { return -1; }

static long cpu_us(void)
{
    struct rusage u;

    getrusage(RUSAGE_SELF, &u);
    return (long)(u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1000000L +
           (long)(u.ru_utime.tv_usec + u.ru_stime.tv_usec);
}

/* ---------------------------------------------------------- the terminal */

static int terminal(void)
{
    int near;

    g_report = fdopen(dup(1), "w");
    g_far = posix_openpt(O_RDWR | O_NOCTTY);
    if (!g_report || g_far < 0 || grantpt(g_far) != 0 || unlockpt(g_far) != 0 || pipe(g_pressed) != 0)
        return 0;
    near = open(ptsname(g_far), O_RDWR | O_NOCTTY);
    if (near < 0 || dup2(near, 0) != 0 || dup2(near, 1) != 1)
        return 0;
    close(near);
    fcntl(g_far, F_SETFL, O_NONBLOCK);
    fcntl(g_pressed[0], F_SETFL, O_NONBLOCK);
    return 1;
}

static void typist(void)
{
    static const char      key[2] = { KEY, 0x7F };  /* and taken away again */
    const struct timespec  pause = { 0, KEY_MS * 1000000L };
    unsigned long     now;
    int               i;

    for (i = 0; getppid() != 1; i = !i) {
        nanosleep(&pause, NULL);
        now = clock_ms();
        if (i == 0 && write(g_pressed[1], &now, sizeof(now)) != (ssize_t)sizeof(now))
            break;
        if (write(g_far, key + i, 1) != 1)
            break;
    }
    _exit(0);
}

static void type(int on)
{
    if (on && !g_typist) {
        g_typist = fork();
        if (g_typist == 0)
            typist();
    } else if (!on && g_typist > 0) {
        kill(g_typist, SIGKILL);
        waitpid(g_typist, NULL, 0);
        g_typist = 0;
    }
}

/* What the person would see now. */
static void look_at_screen(void)
{
    char    seen[4096];
    ssize_t n;

    fflush(stdout);
    if (!g_came && read(g_pressed[0], &g_came, sizeof(g_came)) != (ssize_t)sizeof(g_came))
        g_came = 0;
    while ((n = read(g_far, seen, sizeof(seen))) > 0)
        if (g_came && memchr(seen, KEY, (size_t)n)) {
            part_key(g_came, clock_ms());
            g_came = 0;
        }
}

/* -------------------------------------------------------------- the chat */

static void line(int from, int only_you, const char *text, size_t len)
{
    screen_words.chat.line(from, only_you, text, len);
    part_line(from, only_you, text, len);
}

static void notice(const char *sentence)
{
    screen_words.chat.notice(sentence);
    part_notice(sentence);
}

static void turn(void)
{
    int again = 2 * CHAT_PEOPLE;

    if (chat_wait(input_wanted(1), chat_waiting() ? 10 : 100))
        input_read();
    part_did(PART_SYSTEM, clock_ms());
    look_at_screen();
    part_did(PART_EVENTS, clock_ms());
    while (chat_poll(clock_ms()) && again-- > 0)
        ;
    part_did(PART_NETWORK, clock_ms());
    part_looked(clock_ms());
}

int main(int argc, char **argv)
{
    static const PartHost host = { KIND, 1, chat_say, report, free_memory, turn_cost, cpu_us, type };
    ChatScreen            screen = screen_words.chat;
    unsigned long         began;
    PT_Status             status;

    if (argc < 3) {
        fprintf(stderr, "usage: %s NAME OTHERS [gentle]\n", argv[0]);
        return 2;
    }
    if (getenv("CSEND_LOG")) {
        clog_set_file(getenv("CSEND_LOG"));
        clog_init("csend", CLOG_LVL_INFO);
    }
    if (!terminal()) {
        fprintf(stderr, "no terminal\n");
        return 1;
    }
    input_start();
    input_prompt("to everyone> ");
    screen.line = line;
    screen.notice = notice;
    part_start(&host, atoi(argv[2]), argc > 3, (unsigned long)getpid() % 1000 + 1);
    status = chat_start(argv[1], (unsigned long)time(NULL) ^ ((unsigned long)getpid() << 16), &screen);
    if (status != PT_OK) {
        report(chat_why(status));
        return 1;
    }
    while (part_turn(clock_ms())) {
        part_did(PART_ITSELF, clock_ms());
        turn();
    }
    for (began = clock_ms(); chat_waiting() && clock_ms() - began < 5000;)
        turn();
    type(0);
    chat_stop();
    input_stop();
    report("done");
    return 0;
}
