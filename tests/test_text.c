/* Properties of shared/text.c, for every sign of MacRoman and for random text. */
#include <string.h>

#include "check.h"
#include "text.h"

/* As strict as the standard, written another way than the code under test */
static size_t sign_length(const unsigned char *p, size_t left)
{
    unsigned char a = left > 1 ? p[1] : 0, b = left > 2 ? p[2] : 0, c = left > 3 ? p[3] : 0;
    int ta = a >= 0x80 && a < 0xC0, tb = b >= 0x80 && b < 0xC0, tc = c >= 0x80 && c < 0xC0;
    if (p[0] < 0x80) return 1;
    if (p[0] >= 0xC2 && p[0] <= 0xDF) return ta ? 2 : 0;
    if (p[0] == 0xE0) return ta && a >= 0xA0 && tb ? 3 : 0;
    if (p[0] == 0xED) return ta && a < 0xA0 && tb ? 3 : 0;
    if (p[0] > 0xE0 && p[0] <= 0xEF) return ta && tb ? 3 : 0;
    if (p[0] == 0xF0) return ta && a >= 0x90 && tb && tc ? 4 : 0;
    if (p[0] == 0xF4) return ta && a < 0x90 && tb && tc ? 4 : 0;
    if (p[0] > 0xF0 && p[0] < 0xF4) return ta && tb && tc ? 4 : 0;
    return 0;
}

static int is_utf8(const char *s, size_t len)
{
    size_t at = 0;
    while (at < len) {
        size_t n = sign_length((const unsigned char *)s + at, len - at);
        if (n == 0) return 0;
        at += n;
    }
    return 1;
}

static int has_control(const char *s, size_t len)
{
    size_t i;
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c == 0x7F) return 1;
        if (c == 0xC2 && i + 1 < len && (unsigned char)s[i + 1] < 0xA0) return 1;
    }
    return 0;
}

static size_t random_text(char *s, size_t most)
{
    static const char *const sign[] = {
        "a", "b", " ", "z", "\xC3\xA9", "\xE2\x80\x94", "\xE2\x82\xAC", "\xF0\x9F\x98\x80",
        "\xD0\x96", "e\xCC\x81", "\x1B[2J", "\r", "\n", "\xC2\x85", "\xFF", "\xC3", "\xE2\x82",
        "\xED\xA0\x80", "\xC0\x80", "\xF5\x80\x80\x80"
    };
    size_t len = 0, want = any((unsigned long)most);
    unsigned long kinds = any(2) ? 9 : sizeof(sign) / sizeof(sign[0]);
    for (;;) {
        const char *p = sign[any(kinds)];
        if (len + strlen(p) > want) return len;
        memcpy(s + len, p, strlen(p));
        len += strlen(p);
    }
}

static void there_and_back(void)
{
    static const struct { unsigned char mac; const char *utf8; } known[] = {
        { 0x8E, "\xC3\xA9" }, { 0xD2, "\xE2\x80\x9C" }, { 0xD3, "\xE2\x80\x9D" }, { 0xD1, "\xE2\x80\x94" },
        { 0xD5, "\xE2\x80\x99" }, { 0x8A, "\xC3\xA4" }, { 0xA7, "\xC3\x9F" }, { 0xDB, "\xE2\x82\xAC" },
        { 0xC9, "\xE2\x80\xA6" }, { 0xA5, "\xE2\x80\xA2" }, { 0xCA, "\xC2\xA0" }, { 0xFF, "\xCB\x87" }
    };
    unsigned i, k;
    for (i = 0x20; i < 256; i++) {
        unsigned char mac = (unsigned char)i, back[4];
        char utf8[8];
        size_t n = text_from_mac(&mac, 1, utf8, sizeof(utf8));
        if (i == 0x7F) continue;
        CHECK(n >= 1 && n <= TEXT_UTF8_PER_MAC && is_utf8(utf8, n));
        CHECK(text_to_mac(utf8, n, back, 4) == 1 && back[0] == mac);
        for (k = 0; k < i; k++) {       /* no two signs become one */
            unsigned char other = (unsigned char)k;
            char o[8];
            size_t m = text_from_mac(&other, 1, o, sizeof(o));
            CHECK(k < 0x20 || k == 0x7F || m != n || memcmp(o, utf8, n) != 0);
        }
    }
    for (i = 0; i < sizeof(known) / sizeof(known[0]); i++) {
        char utf8[8];
        size_t n = text_from_mac(&known[i].mac, 1, utf8, 8);
        CHECK(n == strlen(known[i].utf8) && memcmp(utf8, known[i].utf8, n) == 0);
    }
}

static void random_signs(void)
{
    char text[300], clean[300], again[900], small[300];
    unsigned char mac[300], tight[300];
    size_t len = random_text(text, sizeof(text)), n, i, signs = 0, m, room;

    memcpy(clean, text, len);
    n = text_clean(clean, len);
    CHECK(n <= len && is_utf8(clean, n) && !has_control(clean, n));
    if (is_utf8(text, len) && !has_control(text, len)) CHECK(n == len && memcmp(text, clean, n) == 0);

    m = text_to_mac(clean, n, mac, sizeof(mac));
    CHECK(m <= n);
    for (i = 0; i < m; i++) CHECK(mac[i] >= 0x20 && mac[i] != 0x7F);
    for (i = 0; i < n; i++)         /* one sign for each, but for marks */
        signs += ((unsigned char)clean[i] & 0xC0) != 0x80 && (unsigned char)clean[i] != 0xCC;
    CHECK(m == signs);
    CHECK(text_to_mac(text, len, tight, sizeof(tight)) == m && memcmp(tight, mac, m) == 0);

    n = text_from_mac(mac, m, again, sizeof(again));    /* what a Mac has, stays */
    CHECK(text_to_mac(again, n, tight, sizeof(tight)) == m && memcmp(tight, mac, m) == 0);

    room = any(40);                 /* little room: whole signs, and the same */
    i = text_from_mac(mac, m, small, room);
    CHECK(i <= room && is_utf8(small, i) && memcmp(small, again, i) == 0);
    CHECK(i == n || room - i < TEXT_UTF8_PER_MAC);
    i = text_to_mac(text, len, tight, room);
    CHECK(i == (m < room ? m : room) && memcmp(tight, mac, i) == 0);
}

static void random_cuts(void)
{
    char text[300];
    size_t len = random_text(text, sizeof(text)), at = 0, most = 4 + any(80);
    int whole = is_utf8(text, len);
    while (at < len) {              /* the pieces make the text again */
        size_t n = text_cut(text + at, len - at, most);
        CHECK(n >= 1 && n <= most && n <= len - at);
        if (whole) CHECK(is_utf8(text + at, n));
        if (n < len - at && text[at + n - 1] != ' ') {
            size_t i;               /* then there was no space to take */
            for (i = most - most / 4 + 1; i <= most; i++) CHECK(text[at + i - 1] != ' ');
            CHECK(n + 4 > most);
        }
        at += n;
    }
}

static void random_lines(void)
{
    char text[400];
    long len = 0, least, cut, i;
    int lines = (int)any(12);
    while (lines--) {
        long n = (long)any(30);
        while (n--) text[len++] = 'x';
        text[len++] = '\r';
    }
    if (any(4) == 0) text[len++] = 'y';     /* a last line without an end */
    least = (long)any((unsigned long)len + 20) - 5;
    cut = text_whole_lines(text, len, least, '\r');
    CHECK(cut >= 0 && cut <= len);
    CHECK(cut >= (least < len ? least : len));
    CHECK(cut == 0 || cut == len || text[cut - 1] == '\r');
    for (i = least > 0 ? least : 0; i < cut; i++)   /* not one line too many */
        CHECK(!(i == 0 || text[i - 1] == '\r'));
}

int main(void)
{
    unsigned long seed;
    there_and_back();
    for (seed = 1; seed <= 200000; seed++) {
        check_begin(seed);
        random_signs();
        random_cuts();
        random_lines();
    }
    printf("text: all of MacRoman and 200000 random texts\n");
    return 0;
}
