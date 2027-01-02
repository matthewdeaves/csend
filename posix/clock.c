/* clock.c -- see clock.h. */
#include <time.h>
#ifdef __APPLE__
#include <mach/mach_time.h>
#endif

#include "clock.h"

unsigned long clock_ms(void)
{
#ifdef __APPLE__        /* clock_gettime came with Mac OS X 10.12 */
    mach_timebase_info_data_t base;

    mach_timebase_info(&base);
    return (unsigned long)(unsigned long long)((double)mach_absolute_time() * base.numer /
                                               base.denom / 1e6);
#else
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long)t.tv_sec * 1000UL + (unsigned long)t.tv_nsec / 1000000UL;
#endif
}
