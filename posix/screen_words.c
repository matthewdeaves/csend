/* csend for a person at a terminal. */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "input.h"
#include "screen.h"

static int g_to = CHAT_EVERYONE;

static void begin_line(void)
{
    char   clock[16];
    time_t now = time(NULL);

    input_hide();
    strftime(clock, sizeof(clock), "%H:%M", localtime(&now));
    printf("[%s] ", clock);
}

static void end_line(void)
{
    putchar('\n');
    input_show();
}

static void line(int from, int only_you, const char *text, size_t len)
{
    char name[CHAT_NAME_SIZE];

    begin_line();
    printf("%s%s: %.*s", chat_name(from, name), only_you ? " (to you only)" : "", (int)len, text);
    end_line();
}

static void notice(const char *sentence)
{
    begin_line();
    printf("* %s", sentence);
    end_line();
}

static void show_prompt(void)
{
    char prompt[CHAT_NAME_SIZE + 32], name[CHAT_NAME_SIZE];

    if (g_to == CHAT_EVERYONE)
        strcpy(prompt, "to everyone> ");
    else
        sprintf(prompt, "to %s only%s> ", chat_name(g_to, name),
                chat_is_present(g_to) ? "" : " (not here)");
    input_prompt(prompt);
}

static void target(int to)
{
    g_to = to;
    show_prompt();
}

static void hello(const char *name)
{
    printf("This is csend. The others see you as \"%s\".\n"
           "Type a line and press Return: everyone who is here gets it. /help shows what else "
           "there is.\nLooking for others on this network...\n", name);
    target(CHAT_EVERYONE);
}

static void failed(const char *why)
{
    fprintf(stderr, "csend cannot start. %s\n", why);
}

static void list(void)
{
    char name[CHAT_NAME_SIZE];
    int  i, n = 0;

    input_hide();
    for (i = 1; i <= CHAT_PEOPLE; i++)
        if (chat_is_present(i)) {
            n++;
            printf("%d. %s%s\n", i, chat_name(i, name),
                   chat_presence(i) == CHAT_CUT_OFF ? " (cut off)" : "");
        }
    if (n == 0)
        printf("Nobody else is here yet.\n");
    input_show();
}

static void help(void)
{
    input_hide();
    printf("What you type goes to everyone who is here. Lines that start with / are commands:\n"
           "  /list              show who is here, each with a number\n"
           "  /to 2              from now on write to number 2 only (a name works too)\n"
           "  /to                write to everyone again\n"
           "  /send 2 Hello      send one line to number 2 only\n"
           "  /all Hello         send one line to everyone\n"
           "  /quit              leave\n"
           "To send a line that starts with /, type // in its place.\n");
    input_show();
}

static void done(const char *id)
{
    (void)id;       /* the prompt coming back says it */
}

static void refused(const char *id, const char *why)
{
    (void)id;
    notice(why);
}

static void goodbye(void)
{
    input_hide();
}

const Screen screen_words = {
    { line, notice, show_prompt }, hello, failed, list, help, target, done, refused, goodbye
};
