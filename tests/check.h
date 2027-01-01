#ifndef CHECK_H
#define CHECK_H

#include <stdio.h>
#include <stdlib.h>

/* Stops at the first thing that is not so; the seed makes it happen again. */
static unsigned long check_seed;
#define CHECK(so) \
    do { \
        if (!(so)) { \
            fprintf(stderr, "%s:%d: not so: %s (seed %lu)\n", __FILE__, __LINE__, #so, check_seed); \
            exit(1); \
        } \
    } while (0)

static unsigned long check_state;
static void check_begin(unsigned long seed)
{
    check_seed = seed;
    check_state = seed * 2654435761UL + 1;
}
static unsigned long any(unsigned long below)
{
    check_state = (check_state * 1103515245UL + 12345UL) & 0x7FFFFFFFUL;
    return (check_state >> 8) % below;
}

#endif
