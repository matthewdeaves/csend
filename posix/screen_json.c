/*
 * csend for a program: one JSON object to a line.
 *
 *   {"type":"start","name":...}                     first
 *   {"type":"message","from":{person},"only_you":false,"text":...}
 *   {"type":"notice","text":...}                    a sentence for a person
 *   {"type":"people","people":[{person},...]}       at every change, and for /list
 *   {"type":"done","id":...}                        a command was taken
 *   {"type":"refused","id":...,"why":...}           it was not
 *   {"type":"end"}                                  last
 *
 * A person is {"number":1,"name":...,"here":true}. A command may end with
 * " --id=WORD", which comes back in its answer.
 */
#include <stdio.h>

#include "screen.h"

static void string(const char *text, size_t len)
{
    size_t i;

    putchar('"');
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)text[i];

        if (c == '"' || c == '\\')
            printf("\\%c", c);
        else if (c < 0x20)
            printf("\\u%04x", c);
        else
            putchar(c);
    }
    putchar('"');
}

static void word(const char *text)
{
    size_t len = 0;

    while (text[len])
        len++;
    string(text, len);
}

static void finish(void)
{
    printf("}\n");
    fflush(stdout);
}

static void person(int number)
{
    char name[CHAT_NAME_SIZE];

    printf("{\"number\":%d,\"name\":", number);
    word(chat_name(number, name));
    printf(",\"here\":%s}", chat_presence(number) == CHAT_HERE ? "true" : "false");
}

static void line(int from, int only_you, const char *text, size_t len)
{
    printf("{\"type\":\"message\",\"from\":");
    person(from);
    printf(",\"only_you\":%s,\"text\":", only_you ? "true" : "false");
    string(text, len);
    finish();
}

static void notice(const char *sentence)
{
    printf("{\"type\":\"notice\",\"text\":");
    word(sentence);
    finish();
}

static void people(void)
{
    int         i;
    const char *comma = "";

    printf("{\"type\":\"people\",\"people\":[");
    for (i = 1; i <= CHAT_PEOPLE; i++)
        if (chat_is_present(i)) {
            printf("%s", comma);
            person(i);
            comma = ",";
        }
    printf("]");
    finish();
}

static void hello(const char *name)
{
    printf("{\"type\":\"start\",\"name\":");
    word(name);
    finish();
}

static void failed(const char *why)
{
    notice(why);
}

static void help(void)
{
    notice("Commands: /list, /to WHO, /send WHO TEXT, /all TEXT, /quit. Any other line goes to "
           "everyone, or to whom /to named. A command may end with --id=WORD.");
}

static void target(int to)
{
    (void)to;
}

static void done(const char *id)
{
    printf("{\"type\":\"done\",\"id\":");
    word(id);
    finish();
}

static void refused(const char *id, const char *why)
{
    printf("{\"type\":\"refused\",\"id\":");
    word(id);
    printf(",\"why\":");
    word(why);
    finish();
}

static void goodbye(void)
{
    printf("{\"type\":\"end\"");
    finish();
}

const Screen screen_json = {
    { line, notice, people }, hello, failed, people, help, target, done, refused, goodbye
};
