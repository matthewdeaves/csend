/*
 * part_linux.c -- a Linux machine plays its part (part.h).
 *
 *   csend-part NAME OTHERS        the report goes to the standard output
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "part.h"

static unsigned long now_ms(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long)t.tv_sec * 1000UL + (unsigned long)t.tv_nsec / 1000000UL;
}

static void report(const char *line) { puts(line); fflush(stdout); }
static void people(void) { }
static long free_memory(void) { return -1; }
static void type(int on) { (void)on; }

static long turn_cost(void)
{
    struct timespec a, b;
    int             i;

    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &a);
    for (i = 0; i < 1000; i++)
        chat_poll(now_ms());
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &b);
    return (long)((b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000);
}

int main(int argc, char **argv)
{
    static const ChatScreen screen = { part_line, part_notice, people };
    static const PartHost   host = { "Linux", 1, chat_say, report, free_memory, turn_cost, type };
    unsigned long           began;
    PT_Status               status;

    if (argc != 3) {
        fprintf(stderr, "usage: %s NAME OTHERS\n", argv[0]);
        return 2;
    }
    part_start(&host, atoi(argv[2]), (unsigned long)getpid() % 1000 + 1);
    status = chat_start(argv[1], (unsigned long)time(NULL) ^ ((unsigned long)getpid() << 16),
                        &screen);
    if (status != PT_OK) {
        report(chat_why(status));
        return 1;
    }
    while (part_turn(now_ms())) {
        usleep(5000);
        chat_poll(now_ms());
    }
    for (began = now_ms(); chat_waiting() && now_ms() - began < 5000; usleep(5000))
        chat_poll(now_ms());
    chat_stop();
    report("done");
    return 0;
}
