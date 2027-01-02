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

#include "chat.h"
#include "clock.h"
#include "clog.h"
#include "command.h"
#include "input.h"
#include "screen.h"
#include "text.h"

#define BUSY_MS      10         /* a turn while something is still on its way out */
#define REST_MS      1000       /* the longest a turn sleeps when nothing happens */
#define LAST_LINE_MS 5000UL     /* to wait for the last lines at the end */

static volatile sig_atomic_t g_stop;
static const Screen         *g_screen;

static void on_signal(int number)
{
    (void)number;
    g_stop = 1;
}

static void one_turn(int reading)
{
    int again = 2 * CHAT_PEOPLE;

    if (chat_wait(input_wanted(reading), chat_waiting() ? BUSY_MS : REST_MS))
        input_read();
    while (chat_poll(clock_ms()) && again-- > 0)
        ;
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
    unsigned long began = clock_ms();

    g_stop = 0;
    while (!g_stop && (command_going_on() || chat_waiting()) && clock_ms() - began < LAST_LINE_MS) {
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

    input_start();
    g_screen->hello(own_name(given, name, sizeof(name)));
    command_start(g_screen);
    status = chat_start(name, (unsigned long)time(NULL) ^ ((unsigned long)getpid() << 16),
                        &g_screen->chat);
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
