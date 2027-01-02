#include "part_mac.h"

#include <Files.h>
#include <Memory.h>
#include <OSUtils.h>
#include <Retrace.h>
#include <stdio.h>
#include <string.h>

#include "chat_window.h"
#include "text.h"

#define REPORT_BYTES 16000
#define KEY_TICKS    13         /* nearly five letters a second */

static char  sReport[REPORT_BYTES];
static long  sSize, sWritten;

/* --------------------------------------------------------------- report */

/* The disk would spoil the figures, so the lines go there between stages. */
static void WriteReport(void)
{
    short file;
    long  size = sSize - sWritten;

    if (size == 0 || FSOpen("\pcsend Report", 0, &file) != noErr)
        return;
    SetFPos(file, fsFromLEOF, 0);
    if (FSWrite(file, &size, sReport + sWritten) == noErr)
        sWritten = sSize;
    FSClose(file);
    FlushVol(NULL, 0);
}

void PartReport(const char *line)
{
    long size = (long)strlen(line);

    if (sSize + size + 1 > REPORT_BYTES)
        return;
    BlockMoveData(line, sReport + sSize, size);
    sSize += size;
    sReport[sSize++] = '\r';
    if (line[0] == '-') {
        PartDid(PART_ITSELF);
        WriteReport();
        PartDid(PART_REPORT);
    }
}

/* ---------------------------------------------------- letters by themselves */

static VBLTask sTyping;
static Boolean sTypes;

/* Typed at interrupt time, like a real key, so that a letter also has to wait
   while a line is being drawn. */
static pascal void TypeLetter(void)
{
    static Boolean back = false;        /* typed, and taken away again */

    PostEvent(keyDown, back ? 0x3308 : 0x0700 | 'x');
    back = !back;
    sTyping.vblCount = KEY_TICKS;
}

static void Type(int on)
{
    if (on && !sTypes) {
        sTyping.qType = vType;
        sTyping.vblAddr = NewVBLUPP(TypeLetter);
        sTyping.vblCount = KEY_TICKS;
        sTyping.vblPhase = 0;
        sTypes = VInstall((QElemPtr)&sTyping) == noErr;
    } else if (!on && sTypes) {
        VRemove((QElemPtr)&sTyping);
        sTypes = false;
        FlushEvents(keyDownMask, 0);
        ChatWindowDo(kFieldSelectAll);
        ChatWindowDo(kFieldClear);
    }
}

static unsigned long sKeyCame;

void PartKeyCame(const EventRecord *event)
{
    sKeyCame = event->when;
}

void PartKeyDrawn(void)
{
    part_key(sKeyCame * 50 / 3, TickCount() * 50 / 3);
}

void PartDid(PartPiece what)
{
    part_did(what, TickCount() * 50 / 3);
}

/* ------------------------------------------------------------- the host */

static ChatResult Say(int to, const char *text, size_t len)
{
    static unsigned char mac[CHAT_TEXT_MAX];
    short                size = (short)text_to_mac(text, len, mac, sizeof(mac));
    ChatResult           result;

    PartDid(PART_ITSELF);
    result = ChatWindowSay((short)to, (const char *)mac, size);
    PartDid(PART_SENDING);
    return result;
}

static long FreeMemory(void)
{
    return FreeMem();
}

static long NoCpu(void)
{
    return -1;                          /* a classic Mac does not count it */
}

static long TurnCost(void)
{
    unsigned long began = TickCount();
    int           i;

    for (i = 0; i < 300; i++) {
        ChatWindowIdle();
        ChatWindowWork();
    }
    return (long)((TickCount() - began) * 16625UL / 300);
}

void PartBegin(void)
{
    static const PartHost host = { PART_KIND, 0, Say, PartReport, FreeMemory, TurnCost, NoCpu, Type };
    unsigned long         seconds;

    FSDelete("\pcsend Report", 0);
    Create("\pcsend Report", 0, 'ttxt', 'TEXT');
    GetDateTime(&seconds);
    part_start(&host, PART_OTHERS, PART_GENTLE, 1000 + (seconds & 0xFFFFF) * 64 + (TickCount() & 63));
    PartReport("-- csend " PART_COMMIT " on " PART_KIND);
}

Boolean PartTurn(void)
{
    Boolean more = part_turn(TickCount() * 50 / 3) != 0;

    PartDid(PART_ITSELF);
    return more;
}

void PartEnd(void)
{
    Type(0);
    PartReport("-- done");
}
