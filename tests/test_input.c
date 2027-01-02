/*
 * Typing at a terminal: random keys go through a real pseudo-terminal into
 * posix/input.c, and the lines that come out are those a simple model of the
 * same keys gives. Meanwhile other text is printed over the line being typed.
 */
#define _XOPEN_SOURCE 700
#include <fcntl.h>
#include <poll.h>
#include <string.h>
#include <unistd.h>

#include "check.h"
#include "input.h"

#define MOST 400

static char model[MOST][8];     /* one sign each */
static int  size, cursor;

static int type_key(char *keys)
{
    static const char *const sign[] = { "a", "b", " ", "\xC3\xA9", "\xE2\x82\xAC", "\xF0\x9F\x98\x80" };
    const char *k = "";
    int from;

    switch (any(14)) {
    case 0: k = "\x7F"; if (cursor) { memmove(model[cursor - 1], model[cursor], sizeof(model[0]) * (size_t)(size - cursor)); cursor--; size--; } break;
    case 1: k = "\033[D"; if (cursor) cursor--; break;
    case 2: k = "\033[C"; if (cursor < size) cursor++; break;
    case 3: k = any(2) ? "\033[H" : "\001"; cursor = 0; break;
    case 4: k = any(2) ? "\033OF" : "\005"; cursor = size; break;
    case 5: k = "\033[3~"; if (cursor < size) { memmove(model[cursor], model[cursor + 1], sizeof(model[0]) * (size_t)(size - cursor - 1)); size--; } break;
    case 6: k = any(2) ? "\033[1;5A" : "\033[5~"; break;     /* keys without a use here */
    case 7:
        if (any(4)) break;
        k = "\027";                                         /* the word before */
        from = cursor;
        while (from && model[from - 1][0] == ' ') from--;
        while (from && model[from - 1][0] != ' ') from--;
        memmove(model[from], model[cursor], sizeof(model[0]) * (size_t)(size - cursor));
        size -= cursor - from;
        cursor = from;
        break;
    default:
        k = sign[any(6)];
        memmove(model[cursor + 1], model[cursor], sizeof(model[0]) * (size_t)(size - cursor));
        strcpy(model[cursor++], k);
        size++;
    }
    strcpy(keys, k);
    return (int)strlen(k);
}

/* Waits for keys, as the program does in PT_Wait. */
static void typed(int ms)
{
    struct pollfd keys = { 0, POLLIN, 0 };

    if (poll(&keys, 1, ms) > 0)
        input_read();
}

int main(void)
{
    int far = posix_openpt(O_RDWR | O_NOCTTY), near, line, lines = 3000;
    char none[65536];

    CHECK(far >= 0 && grantpt(far) == 0 && unlockpt(far) == 0);
    near = open(ptsname(far), O_RDWR | O_NOCTTY);
    CHECK(near >= 0 && dup2(near, 0) == 0 && dup2(near, 1) == 1);
    fcntl(far, F_SETFL, O_NONBLOCK);
    input_start();
    input_prompt("to everyone> ");
    for (line = 1; line <= lines; line++) {
        char want[MOST * 8] = "", *got = NULL;
        size_t len = 0;
        int i, keys;
        check_begin((unsigned long)line);
        size = cursor = 0;
        for (keys = (int)any(120); keys > 0 && size < MOST - 1; keys--) {
            char k[16];
            int n = type_key(k), part = n > 1 && any(3) == 0 ? 1 : n;  /* in two pieces */
            CHECK(write(far, k, (size_t)part) == part);
            if (part < n) { typed(5); CHECK(write(far, k + part, (size_t)(n - part)) == n - part); }
            if (any(8) == 0) { typed(5); input_hide(); printf("somebody: a line\n"); input_show(); }
            while (read(far, none, sizeof(none)) > 0) { }
        }
        CHECK(write(far, "\r", 1) == 1);
        for (i = 0; i < 200 && !got; i++) {
            typed(20);
            while (read(far, none, sizeof(none)) > 0) { }
            got = input_line(&len);
        }
        for (i = 0; i < size; i++) strcat(want, model[i]);
        CHECK(got && len == strlen(want) && memcmp(got, want, len) == 0);
        free(got);
    }
    CHECK(!input_ended());
    CHECK(write(far, "\004", 1) == 1);
    typed(50);
    CHECK(input_ended());
    input_stop();
    fprintf(stderr, "typing: %d random lines\n", lines);
    return 0;
}
