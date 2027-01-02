/*
 * part.h -- csend plays its part by itself, for machines that nobody sits at.
 *
 * Several machines start a lab build of csend at about the same time. They
 * find each other, go through the same stages together, each writes what it
 * measured, and all quit. The same code runs on Linux and on the Mac; what
 * only the machine knows comes through a PartHost.
 */
#ifndef PART_H
#define PART_H

#include <stddef.h>

#include "chat.h"

typedef struct {
    const char *kind;                       /* of machine, for the report */
    int         fast;                       /* it may write hundreds of lines */
    ChatResult (*say)(int to, const char *text, size_t len);    /* and show it */
    void      (*report)(const char *line);
    long      (*free_memory)(void);         /* bytes, or -1 */
    long      (*turn_cost)(void);           /* of a turn with nothing to do: microseconds, or -1 */
    long      (*cpu_us)(void);              /* processor time used so far: microseconds, or -1 */
    void      (*type)(int on);              /* keys come by themselves */
} PartHost;

/* What the program does, piece after piece. */
typedef enum {
    PART_SYSTEM, PART_EVENTS, PART_NETWORK, PART_DRAWING, PART_SENDING, PART_REPORT, PART_ITSELF,
    PART_PIECES
} PartPiece;

/* `others`: go on as soon as so many are here. All have to be gentle, or none. */
void part_start(const PartHost *host, int others, int gentle, unsigned long id);
void part_line(int from, int only_you, const char *text, size_t len);
void part_notice(const char *sentence);
void part_key(unsigned long came, unsigned long now);    /* a typed letter was drawn */
void part_looked(unsigned long now);         /* PT_Poll was called */
void part_did(PartPiece what, unsigned long now);   /* since the last call; it ends now */
int  part_turn(unsigned long now);          /* 0: played to the end, quit */

#endif
