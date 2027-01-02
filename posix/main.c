/*
 * csend in a terminal, on Linux and macOS.
 *
 *   csend-posix [--machine-mode] [NAME]
 *
 * One loop does everything: what is typed, and what the network brings.
 */
#define _XOPEN_SOURCE 700
#include <locale.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach/mach_time.h>
#endif

#include "chat.h"
#include "clog.h"
#include "command.h"
#include "input.h"
#include "screen.h"
#include "text.h"

/* PeerTalk has to be asked whether something came. Often while people talk;
   seldom when nobody has for a while, to leave the machine alone. */
#define TALKING_MS   10
#define QUIET_MS     50
#define TALK_LASTS   10000UL
#define LAST_LINE_MS 5000UL     /* to wait for the last lines at the end */

static volatile sig_atomic_t g_stop;
static unsigned long         g_talked;  /* when something was last said */
static const Screen         *g_screen;

static void on_signal(int number)
{
    (void)number;
    g_stop = 1;
}

static unsigned long now_ms(void)
{
#ifdef __APPLE__        /* clock_gettime came with Mac OS X 10.12 */
    mach_timebase_info_data_t base;

    mach_timebase_info(&base);
    return (unsigned long)(unsigned long long)((double)mach_absolute_time() * base.numer /
                                               base.denom / 1e6);
#else
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long)t.tv_sec * 1000UL + (unsigned long)t.tv_nsec / 1000000UL;
#endif
}

static void line_came(int from, int only_you, const char *text, size_t len)
{
    g_talked = now_ms();
    g_screen->chat.line(from, only_you, text, len);
}

static void one_turn(int reading)
{
    unsigned long now = now_ms();

    input_wait(chat_waiting() || now - g_talked < TALK_LASTS ? TALKING_MS : QUIET_MS, reading);
    chat_poll(now_ms());
}

static void talk(void)
{
    while (!g_stop) {
        int busy = command_going_on();

        one_turn(!busy);
        while (!g_stop && !command_going_on()) {
            size_t len;
            char  *line = input_line(&len);

            if (!line)
                break;
            g_talked = now_ms();
            if (command_typed(line, len) == COMMAND_QUIT)
                return;
        }
        command_go_on();
        if (input_ended() && !command_going_on())
            return;
    }
}

/* What was said last has to arrive before we go. */
static void wait_for_last_lines(void)
{
    unsigned long began = now_ms();

    g_stop = 0;
    while (!g_stop && (command_going_on() || chat_waiting()) && now_ms() - began < LAST_LINE_MS) {
        one_turn(0);
        command_go_on();
    }
}

static const char *own_name(const char *given, char *name, size_t room)
{
    size_t len;

    if (!given)
        given = getenv("USER");
    if (!given || !given[0])
        given = "Somebody";
    len = text_cut(given, strlen(given), room - 1);
    memcpy(name, given, len);
    name[text_clean(name, len)] = '\0';
    return name;
}

int main(int argc, char **argv)
{
    const char *given = NULL, *log = getenv("CSEND_LOG");
    char        name[32];
    ChatScreen  chat;
    PT_Status   status;
    int         i;

    g_screen = &screen_words;
    for (i = 1; i < argc; i++)
        if (strcmp(argv[i], "--machine-mode") == 0)
            g_screen = &screen_json;
        else if (argv[i][0] == '-' || given) {
            fprintf(stderr, "usage: %s [--machine-mode] [NAME]\n", argv[0]);
            return 2;
        } else
            given = argv[i];

    setlocale(LC_CTYPE, "");
    if (log && log[0]) {
        clog_set_file(log);
        clog_init("csend", CLOG_LVL_INFO);
    }
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGHUP, on_signal);
    signal(SIGPIPE, SIG_IGN);

    chat = g_screen->chat;
    chat.line = line_came;
    g_talked = now_ms();
    input_start();
    g_screen->hello(own_name(given, name, sizeof(name)));
    command_start(g_screen);
    status = chat_start(name, (unsigned long)time(NULL) ^ ((unsigned long)getpid() << 16), &chat);
    if (status != PT_OK) {
        input_stop();
        g_screen->failed(chat_why(status));
        return 1;
    }
    talk();
    wait_for_last_lines();
    chat_stop();
    g_screen->goodbye();
    input_stop();
    clog_shutdown();
    return 0;
}
