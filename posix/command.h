/* command.h -- what a typed line means: something to say, or a command. */
#ifndef CSEND_COMMAND_H
#define CSEND_COMMAND_H

#include <stddef.h>

#include "screen.h"

typedef enum { COMMAND_TAKEN, COMMAND_QUIT } CommandResult;

void          command_start(const Screen *screen);

/* Takes the line over, to free it. Not while command_going_on. */
CommandResult command_typed(char *line, size_t len);

/* A text too long for one line goes as several, as fast as the chat takes
   them: until then the next typed line has to wait. */
int           command_going_on(void);
void          command_go_on(void);

#endif
