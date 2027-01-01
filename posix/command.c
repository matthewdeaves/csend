#include "command.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "chat.h"
#include "text.h"

static const Screen *g_screen;
static int           g_to = CHAT_EVERYONE;  /* where plain lines go */
static char          g_id[64];

/* What is being said: the rest of a typed line. */
static struct { char *line; const char *text; size_t len; int to; } g_speech;

void command_start(const Screen *screen)
{
    g_screen = screen;
}

int command_going_on(void)
{
    return g_speech.line != NULL;
}

static void end_speech(void)
{
    free(g_speech.line);
    memset(&g_speech, 0, sizeof(g_speech));
}

void command_go_on(void)
{
    while (g_speech.line && chat_has_room()) {
        size_t     len = text_cut(g_speech.text, g_speech.len, CHAT_TEXT_MAX);
        ChatResult result = chat_say(g_speech.to, g_speech.text, len);

        if (result != CHAT_OK) {
            g_screen->refused(g_id, chat_result(result));
            end_speech();
            return;
        }
        g_speech.text += len;
        g_speech.len -= len;
        if (g_speech.len == 0) {
            g_screen->done(g_id);
            end_speech();
        }
    }
}

/* Says `text`, a part of `line`; keeps `line` until all of it is said. */
static void speak(int to, char *line, const char *text, size_t len)
{
    g_speech.line = line;
    g_speech.text = text;
    g_speech.len = len;
    g_speech.to = to;
    command_go_on();
}

static int same_start(const char *name, const char *word, size_t len)
{
    size_t i;

    for (i = 0; i < len; i++)
        if (tolower((unsigned char)name[i]) != tolower((unsigned char)word[i]))
            return 0;
    return 1;
}

/* A person by his number, or by his name or the start of it if only one fits.
   0: nobody, or more than one. */
static int find_person(const char *word, size_t len)
{
    char name[CHAT_NAME_SIZE];
    int  i, found = 0;

    if (len == 0)
        return 0;
    if (strspn(word, "0123456789") >= len) {
        i = atoi(word);
        return chat_presence(i) == CHAT_NEVER ? 0 : i;
    }
    for (i = 1; i <= CHAT_PEOPLE; i++) {
        if (!chat_is_present(i))
            continue;
        chat_name(i, name);
        if (strlen(name) < len || !same_start(name, word, len))
            continue;
        if (found)
            return 0;
        found = i;
    }
    return found;
}

static const char no_such_person[] =
    "Not done: no single person here has that number or name. /list shows who is here.";

/* The program that drives csend may name its command: TEXT --id=WORD */
static size_t take_id(char *line, size_t len)
{
    char  *mark = NULL, *next = line;

    g_id[0] = '\0';
    if (g_screen != &screen_json)
        return len;
    while ((next = strstr(next, " --id=")) != NULL)
        mark = next++;
    if (!mark || strlen(mark + 6) >= sizeof(g_id) || strchr(mark + 6, ' '))
        return len;
    strcpy(g_id, mark + 6);
    *mark = '\0';
    return (size_t)(mark - line);
}

static int is_command(const char *line, const char *name)
{
    size_t len = strlen(name);

    return strncmp(line, name, len) == 0 && (line[len] == '\0' || line[len] == ' ');
}

/* Behind the first word, and the spaces behind it. */
static const char *rest_of(const char *line)
{
    line += strcspn(line, " ");
    return line + strspn(line, " ");
}

static void command_to(const char *who)
{
    size_t len = strlen(who);
    int    to = CHAT_EVERYONE;

    if (len > 0 && strcmp(who, "everyone") != 0) {
        to = find_person(who, len);
        if (to == 0) {
            g_screen->refused(g_id, no_such_person);
            return;
        }
    }
    g_to = to;
    g_screen->target(to);
    g_screen->done(g_id);
}

CommandResult command_typed(char *line, size_t len)
{
    const char *rest;
    int         to;

    len = take_id(line, len);
    if (line[0] != '/' || line[1] == '/') {
        rest = line[0] == '/' ? line + 1 : line;
        if (strspn(rest, " ") < len - (size_t)(rest - line)) {
            speak(g_to, line, rest, len - (size_t)(rest - line));
            return COMMAND_TAKEN;
        }
        free(line);     /* nothing in it */
        return COMMAND_TAKEN;
    }
    rest = rest_of(line);
    if (is_command(line, "/all") && *rest) {
        speak(CHAT_EVERYONE, line, rest, len - (size_t)(rest - line));
        return COMMAND_TAKEN;
    }
    if (is_command(line, "/send") && *rest_of(rest)) {
        to = find_person(rest, strcspn(rest, " "));
        rest = rest_of(rest);
        if (to) {
            speak(to, line, rest, len - (size_t)(rest - line));
            return COMMAND_TAKEN;
        }
        g_screen->refused(g_id, no_such_person);
    } else if (is_command(line, "/to")) {
        command_to(rest);
    } else if (is_command(line, "/list")) {
        g_screen->list();
        g_screen->done(g_id);
    } else if (is_command(line, "/help")) {
        g_screen->help();
        g_screen->done(g_id);
    } else if (is_command(line, "/quit")) {
        g_screen->done(g_id);
        free(line);
        return COMMAND_QUIT;
    } else {
        g_screen->refused(g_id, "Not done: there is no such command, or something is missing. "
                                "/help shows what there is.");
    }
    free(line);
    return COMMAND_TAKEN;
}
