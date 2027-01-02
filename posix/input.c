#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE        /* struct winsize */
#include "input.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>
#include <wchar.h>

/* ------------------------------------------- a text that grows as needed */

typedef struct { char *at; size_t len, room; } Text;

static void insert(Text *t, size_t where, const char *bytes, size_t n)
{
    if (t->len + n + 1 > t->room) {
        char *more = (char *)realloc(t->at, (t->len + n + 1) * 2);

        if (!more) {
            perror("csend");
            exit(1);
        }
        t->at = more;
        t->room = (t->len + n + 1) * 2;
    }
    memmove(t->at + where + n, t->at + where, t->len - where);
    memcpy(t->at + where, bytes, n);
    t->len += n;
}

static void cut(Text *t, size_t where, size_t n)
{
    memmove(t->at + where, t->at + where + n, t->len - where - n);
    t->len -= n;
}

/* ----------------------------------------------------------------- state */

static Text           g_lines;      /* typed and finished, each with '\n' */
static Text           g_edit;       /* being typed */
static size_t         g_cursor;     /* in g_edit, between two signs */
static char           g_escape[16]; /* an arrow key that is arriving */
static size_t         g_escape_len;
static char           g_prompt[128];
static int            g_terminal, g_ended, g_shown;
static struct termios g_before;

/* -------------------------------------------------- the line on the screen */

static int is_tail(char c)
{
    return ((unsigned char)c & 0xC0) == 0x80;
}

static size_t sign_after(size_t at)
{
    while (++at < g_edit.len && is_tail(g_edit.at[at])) { }
    return at > g_edit.len ? g_edit.len : at;
}

static size_t sign_before(size_t at)
{
    while (at > 0 && is_tail(g_edit.at[--at])) { }
    return at;
}

static int width_of(size_t from, size_t to)
{
    int width = 0;

    while (from < to) {
        wchar_t   sign = 0;
        mbstate_t state;
        size_t    n;
        int       w = 1;

        memset(&state, 0, sizeof(state));
        n = mbrtowc(&sign, g_edit.at + from, to - from, &state);
        if (n == 0 || n > to - from)
            n = 1;
        else
            w = wcwidth(sign);
        width += w < 0 ? 1 : w;
        from += n;
    }
    return width;
}

static int columns(void)
{
    struct winsize size;

    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) != 0 || size.ws_col < 20)
        return 80;
    return size.ws_col;
}

/* One row: of a long line the part around the cursor. */
static void draw(void)
{
    int    room = columns() - (int)strlen(g_prompt) - 1;
    size_t from = 0, to = g_edit.len;

    while (width_of(from, g_cursor) > room)
        from = sign_after(from);
    while (to > g_cursor && width_of(from, to) > room)
        to = sign_before(to);
    printf("\r%s", g_prompt);
    if (g_edit.len)
        fwrite(g_edit.at + from, 1, to - from, stdout);
    printf("\033[K");
    if (width_of(g_cursor, to) > 0)
        printf("\033[%dD", width_of(g_cursor, to));
    fflush(stdout);
}

void input_hide(void)
{
    if (g_terminal && g_shown)
        printf("\r\033[K");
    g_shown = 0;
}

void input_show(void)
{
    g_shown = 1;
    if (g_terminal)
        draw();
    else
        fflush(stdout);
}

void input_prompt(const char *prompt)
{
    if (strncmp(g_prompt, prompt, sizeof(g_prompt)) == 0)
        return;
    input_hide();
    strncpy(g_prompt, prompt, sizeof(g_prompt) - 1);
    input_show();
}

/* ------------------------------------------------------------------ keys */

static void finish_line(void)
{
    g_cursor = g_edit.len;
    draw();                         /* what was sent stays on the screen */
    printf("\n");
    insert(&g_lines, g_lines.len, g_edit.at ? g_edit.at : "", g_edit.len);
    insert(&g_lines, g_lines.len, "\n", 1);
    g_edit.len = 0;
    g_cursor = 0;
}

static void erase(size_t from, size_t to)
{
    cut(&g_edit, from, to - from);
    g_cursor = from;
}

static void erase_word(void)
{
    size_t from = g_cursor;

    while (from > 0 && g_edit.at[from - 1] == ' ')
        from--;
    while (from > 0 && g_edit.at[from - 1] != ' ')
        from--;
    erase(from, g_cursor);
}

/* ESC [ C and its like; what csend has no use for is swallowed whole. */
static void escape_key(char c)
{
    if (g_escape_len < sizeof(g_escape))
        g_escape[g_escape_len++] = c;
    if (g_escape_len == 2 && (c == '[' || c == 'O'))
        return;
    if (g_escape_len > 2 && (c < '@' || c > '~'))
        return;
    if (c == 'C' && g_cursor < g_edit.len)
        g_cursor = sign_after(g_cursor);
    else if (c == 'D')
        g_cursor = sign_before(g_cursor);
    else if (c == 'H' || (c == '~' && (g_escape[2] == '1' || g_escape[2] == '7')))
        g_cursor = 0;
    else if (c == 'F' || (c == '~' && (g_escape[2] == '4' || g_escape[2] == '8')))
        g_cursor = g_edit.len;
    else if (c == '~' && g_escape[2] == '3' && g_cursor < g_edit.len)
        cut(&g_edit, g_cursor, sign_after(g_cursor) - g_cursor);
    g_escape_len = 0;
}

static void key(char c)
{
    if (g_escape_len) {
        escape_key(c);
        return;
    }
    switch (c) {
    case '\r':
    case '\n':   finish_line(); break;
    case 0x1B:   g_escape[g_escape_len++] = c; break;
    case 0x7F:
    case '\b':   erase(sign_before(g_cursor), g_cursor); break;
    case 'A' - 64: g_cursor = 0; break;
    case 'E' - 64: g_cursor = g_edit.len; break;
    case 'U' - 64: erase(0, g_cursor); break;
    case 'W' - 64: erase_word(); break;
    case 'D' - 64: g_ended |= g_edit.len == 0; break;
    default:
        if ((unsigned char)c < 0x20)
            break;
        insert(&g_edit, g_cursor++, &c, 1);
    }
}

static void take(const char *bytes, size_t n)
{
    size_t i;

    if (!g_terminal) {
        insert(&g_lines, g_lines.len, bytes, n);
        return;
    }
    for (i = 0; i < n; i++)
        key(bytes[i]);
    input_show();
}

/* --------------------------------------------------------------- outside */

void input_start(void)
{
    struct termios raw;

    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO) || tcgetattr(STDIN_FILENO, &g_before) != 0)
        return;
    raw = g_before;
    raw.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    raw.c_cc[VSUSP] = _POSIX_VDISABLE;  /* stopped, we would be cut off anyway */
    g_terminal = tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0;
}

void input_stop(void)
{
    input_hide();
    fflush(stdout);
    if (g_terminal)
        tcsetattr(STDIN_FILENO, TCSANOW, &g_before);
    g_terminal = 0;
}

void input_wait(int ms, int reading)
{
    fd_set         typed;
    struct timeval wait;
    int            look = reading && !g_ended;
    char           bytes[4096];
    ssize_t        n;

    /* not poll: that cannot wait for a terminal on old versions of Mac OS X */
    FD_ZERO(&typed);
    FD_SET(STDIN_FILENO, &typed);
    wait.tv_sec = ms / 1000;
    wait.tv_usec = ms % 1000 * 1000;
    if (select(STDIN_FILENO + 1, look ? &typed : NULL, NULL, NULL, &wait) <= 0)
        return;
    n = read(STDIN_FILENO, bytes, sizeof(bytes));
    if (n > 0)
        take(bytes, (size_t)n);
    else if (n == 0 || (errno != EINTR && errno != EAGAIN)) {
        g_ended = 1;
        if (!g_terminal && g_lines.len && g_lines.at[g_lines.len - 1] != '\n')
            insert(&g_lines, g_lines.len, "\n", 1);
    }
}

char *input_line(size_t *len)
{
    char *end = g_lines.len ? (char *)memchr(g_lines.at, '\n', g_lines.len) : NULL;
    char *line;

    if (!end)
        return NULL;
    *len = (size_t)(end - g_lines.at);
    line = (char *)malloc(*len + 1);
    if (!line) {
        perror("csend");
        exit(1);
    }
    memcpy(line, g_lines.at, *len);
    line[*len] = '\0';
    cut(&g_lines, 0, *len + 1);
    return line;
}

int input_ended(void)
{
    return g_ended && !g_lines.len;
}
