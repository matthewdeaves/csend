/*
 * text.h -- the two kinds of text in csend. On the network and on Linux and
 * Mac OS X a line is UTF-8; a classic Mac writes and shows MacRoman. Nothing
 * here knows about the network or a screen.
 */
#ifndef CSEND_TEXT_H
#define CSEND_TEXT_H

#include <stddef.h>

/* Shown for a sign the other side has no equal for: always one, never none. */
#define TEXT_STAND_IN '?'

/* A MacRoman sign takes at most so many bytes in UTF-8. */
#define TEXT_UTF8_PER_MAC 3

/* Both write at most `room` bytes, whole signs only and no ending zero, and
   return how many. Control characters become spaces, so that no text can move
   the cursor or start a line of its own.

   text_from_mac needs TEXT_UTF8_PER_MAC times `len` to fit everything,
   text_to_mac never more than `len`. Marks that only change the sign before
   them (a combining accent, a joiner) are left out on a Mac. */
size_t text_from_mac(const unsigned char *mac, size_t len, char *utf8, size_t room);
size_t text_to_mac(const char *utf8, size_t len, unsigned char *mac, size_t room);

/* In place, for a screen that takes UTF-8: control characters become spaces
   and bytes that are not UTF-8 stand-ins. Returns the new length, never more
   than `len`. */
size_t text_clean(char *utf8, size_t len);

/* Where to cut a text that is longer than `most` bytes: behind a space if
   there is one in the last quarter, else between two signs. Gives `len` if it
   all fits, and at least 1 (for a `most` of 4 or more, and any text). */
size_t text_cut(const char *utf8, size_t len, size_t most);

/* For a text made of lines that each end with `end`: how many bytes to take
   off its front so that at least `least` are gone and a whole line comes
   first. All of it if no line starts behind there. */
long text_whole_lines(const char *text, long len, long least, char end);

#endif
