/*
 * input.h -- lines typed at a terminal, or read from a pipe or a file. At a
 * terminal the line being typed stays whole at the bottom while other text is
 * printed above it.
 */
#ifndef CSEND_INPUT_H
#define CSEND_INPUT_H

#include <stddef.h>

void  input_start(void);        /* input_stop puts the terminal back */
void  input_stop(void);

/* Wait up to `ms` for something to be typed, and take it in. With `reading` 0
   only wait: what is typed meanwhile is left where it is. */
void  input_wait(int ms, int reading);

/* The next whole line, without its end, or NULL. For the caller to free. */
char *input_line(size_t *len);

/* No more will come, and input_line has given everything. */
int   input_ended(void);

/* Around anything printed: take the typed line away, and put it back. */
void  input_hide(void);
void  input_show(void);
void  input_prompt(const char *prompt);

#endif
