#include "text.h"

#include <string.h>

/* The upper half of MacRoman. $DB is the euro, as since Mac OS 8.5; an older
   font draws its currency sign there. */
static const unsigned short mac_high[128] = {
    0x00C4, 0x00C5, 0x00C7, 0x00C9, 0x00D1, 0x00D6, 0x00DC, 0x00E1,
    0x00E0, 0x00E2, 0x00E4, 0x00E3, 0x00E5, 0x00E7, 0x00E9, 0x00E8,
    0x00EA, 0x00EB, 0x00ED, 0x00EC, 0x00EE, 0x00EF, 0x00F1, 0x00F3,
    0x00F2, 0x00F4, 0x00F6, 0x00F5, 0x00FA, 0x00F9, 0x00FB, 0x00FC,
    0x2020, 0x00B0, 0x00A2, 0x00A3, 0x00A7, 0x2022, 0x00B6, 0x00DF,
    0x00AE, 0x00A9, 0x2122, 0x00B4, 0x00A8, 0x2260, 0x00C6, 0x00D8,
    0x221E, 0x00B1, 0x2264, 0x2265, 0x00A5, 0x00B5, 0x2202, 0x2211,
    0x220F, 0x03C0, 0x222B, 0x00AA, 0x00BA, 0x03A9, 0x00E6, 0x00F8,
    0x00BF, 0x00A1, 0x00AC, 0x221A, 0x0192, 0x2248, 0x2206, 0x00AB,
    0x00BB, 0x2026, 0x00A0, 0x00C0, 0x00C3, 0x00D5, 0x0152, 0x0153,
    0x2013, 0x2014, 0x201C, 0x201D, 0x2018, 0x2019, 0x00F7, 0x25CA,
    0x00FF, 0x0178, 0x2044, 0x20AC, 0x2039, 0x203A, 0xFB01, 0xFB02,
    0x2021, 0x00B7, 0x201A, 0x201E, 0x2030, 0x00C2, 0x00CA, 0x00C1,
    0x00CB, 0x00C8, 0x00CD, 0x00CE, 0x00CF, 0x00CC, 0x00D3, 0x00D4,
    0xF8FF, 0x00D2, 0x00DA, 0x00DB, 0x00D9, 0x0131, 0x02C6, 0x02DC,
    0x00AF, 0x02D8, 0x02D9, 0x02DA, 0x00B8, 0x02DD, 0x02DB, 0x02C7
};

/* The same signs in the order of their numbers, for looking one up: places in
   mac_high. */
static const unsigned char mac_order[128] = {
     74,  65,  34,  35,  52,  36,  44,  41,  59,  71,  66,  40, 120,  33,  49,  43,
     53,  38,  97, 124,  60,  72,  64,  75, 103, 101,  76,   0,   1,  46,   2, 105,
      3, 102, 104, 109, 106, 107, 108,   4, 113, 110, 111,  77,   5,  47, 116, 114,
    115,   6,  39,   8,   7,   9,  11,  10,  12,  62,  13,  15,  14,  16,  17,  19,
     18,  20,  21,  22,  24,  23,  25,  27,  26,  86,  63,  29,  28,  30,  31,  88,
    117,  78,  79,  89,  68, 118, 127, 121, 122, 123, 126, 119, 125,  61,  57,  80,
     81,  84,  85,  98,  82,  83,  99,  32,  96,  37,  73, 100,  92,  93,  90,  91,
     42,  54,  70,  56,  55,  67,  48,  58,  69,  45,  50,  51,  87, 112,  94,  95
};

/* Near equals of signs a Mac lacks but people paste. */
static const struct { unsigned short sign; unsigned char mac; } mac_near[] = {
    { 0x00A4, 0xDB },   /* currency: what $DB was before the euro */
    { 0x00AD, '-'  }, { 0x2010, '-' }, { 0x2011, '-' }, { 0x2212, '-' },
    { 0x2015, 0xD1 }, { 0x2003, ' ' }, { 0x2009, ' ' }, { 0x202F, 0xCA },
    { 0x2032, '\'' }, { 0x2033, '"' }, { 0x2126, 0xBD }, { 0x0394, 0xC6 },
    { 0x03BC, 0xB5 }
};

#define BAD_SIGN 0xFFFFFFFFUL

/* Most signs are: a Mac SE needs 130 us for any other way to treat one. */
static int is_plain(char c)
{
    return c >= 0x20 && c < 0x7F;
}

static int is_control(unsigned long sign)
{
    return sign < 0x20 || (sign >= 0x7F && sign < 0xA0);
}

/* Has no width of its own: belongs to the sign before it. */
static int is_mark(unsigned long sign)
{
    return (sign >= 0x0300 && sign <= 0x036F) ||
           (sign >= 0x200B && sign <= 0x200F) ||
           (sign >= 0xFE00 && sign <= 0xFE0F);
}

static int is_tail(const char *p)
{
    return ((unsigned char)*p & 0xC0) == 0x80;
}

/* One sign at p. Sets *used (1 or more). BAD_SIGN for a byte that starts
   none: cut short, too long a form, half a surrogate pair, past the end. */
static unsigned long read_sign(const char *p, size_t left, size_t *used)
{
    unsigned char first = (unsigned char)*p;
    unsigned long sign;
    size_t        need, i;
    static const unsigned long least[5] = { 0, 0, 0x80, 0x800, 0x10000UL };

    *used = 1;
    if (first < 0x80)
        return first;
    if (first >= 0xC2 && first < 0xE0)
        need = 2;
    else if (first >= 0xE0 && first < 0xF0)
        need = 3;
    else if (first >= 0xF0 && first < 0xF5)
        need = 4;
    else
        return BAD_SIGN;
    if (left < need)
        return BAD_SIGN;
    sign = first & (0x7F >> need);
    for (i = 1; i < need; i++) {
        if (!is_tail(p + i))
            return BAD_SIGN;
        sign = (sign << 6) | ((unsigned char)p[i] & 0x3F);
    }
    if (sign < least[need] || sign > 0x10FFFFUL ||
        (sign >= 0xD800 && sign < 0xE000))
        return BAD_SIGN;
    *used = need;
    return sign;
}

size_t text_from_mac(const unsigned char *mac, size_t len, char *utf8, size_t room)
{
    size_t i, out = 0;

    for (i = 0; i < len; i++) {
        unsigned short sign = mac[i] < 0x80 ? mac[i] : mac_high[mac[i] - 0x80];
        size_t         need = sign < 0x80 ? 1 : sign < 0x800 ? 2 : 3;

        if (room - out < need)
            break;
        if (need == 1) {
            utf8[out] = (char)(is_control(sign) ? ' ' : sign);
        } else if (need == 2) {
            utf8[out] = (char)(0xC0 | (sign >> 6));
            utf8[out + 1] = (char)(0x80 | (sign & 0x3F));
        } else {
            utf8[out] = (char)(0xE0 | (sign >> 12));
            utf8[out + 1] = (char)(0x80 | ((sign >> 6) & 0x3F));
            utf8[out + 2] = (char)(0x80 | (sign & 0x3F));
        }
        out += need;
    }
    return out;
}

static unsigned char mac_for(unsigned long sign)
{
    size_t i, low = 0, high = 128;

    if (is_control(sign))
        return ' ';
    if (sign < 0x80)
        return (unsigned char)sign;
    while (low < high) {                /* by halves: a Mac SE needs 1 ms for 128 steps */
        i = (low + high) / 2;
        if (mac_high[mac_order[i]] == sign)
            return (unsigned char)(0x80 + mac_order[i]);
        if (mac_high[mac_order[i]] < sign)
            low = i + 1;
        else
            high = i;
    }
    for (i = 0; i < sizeof(mac_near) / sizeof(mac_near[0]); i++)
        if (mac_near[i].sign == sign)
            return mac_near[i].mac;
    return TEXT_STAND_IN;
}

size_t text_to_mac(const char *utf8, size_t len, unsigned char *mac, size_t room)
{
    size_t at = 0, used, out = 0;

    while (at < len && out < room) {
        unsigned long sign;

        if (is_plain(utf8[at])) {
            mac[out++] = (unsigned char)utf8[at++];
            continue;
        }
        sign = read_sign(utf8 + at, len - at, &used);
        at += used;
        if (!is_mark(sign))
            mac[out++] = mac_for(sign);
    }
    return out;
}

size_t text_clean(char *utf8, size_t len)
{
    size_t at = 0, used, out = 0;

    while (at < len) {
        unsigned long sign;

        if (is_plain(utf8[at])) {
            utf8[out++] = utf8[at++];
            continue;
        }
        sign = read_sign(utf8 + at, len - at, &used);
        if (sign == BAD_SIGN)
            utf8[out++] = TEXT_STAND_IN;
        else if (is_control(sign))
            utf8[out++] = ' ';
        else {
            memmove(utf8 + out, utf8 + at, used);
            out += used;
        }
        at += used;
    }
    return out;
}

size_t text_cut(const char *utf8, size_t len, size_t most)
{
    size_t cut, back;

    if (len <= most)
        return len;
    for (cut = most; cut > most - most / 4; cut--)
        if (utf8[cut - 1] == ' ')
            return cut;
    /* A sign has at most three tail bytes; with more it is no UTF-8 and may
       be cut anywhere. */
    for (back = 0; back < 4 && back < most; back++)
        if (!is_tail(utf8 + most - back))
            return most - back;
    return most;
}

long text_whole_lines(const char *text, long len, long least, char end)
{
    const char *p;

    if (least <= 0)
        return 0;
    if (least >= len)
        return len;
    /* from the byte before, as a line may start at `least` itself */
    p = (const char *)memchr(text + least - 1, end, (size_t)(len - least + 1));
    return p ? (long)(p - text) + 1 : len;
}
