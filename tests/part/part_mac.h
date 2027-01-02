/* part_mac.h -- where the lab build of the Mac program hooks in (part.h). */
#ifndef PART_MAC_H
#define PART_MAC_H

#include <Events.h>

#include "part.h"

#define PART_NAME   "Lab " PART_KIND        /* not the name in the Chooser */

void    PartBegin(void);
void    PartReport(const char *line);
Boolean PartTurn(void);                     /* false: quit */
void    PartKeyDrawn(const EventRecord *event);
void    PartEnd(void);

#endif
