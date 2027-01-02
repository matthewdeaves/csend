#include "chat_window.h"

#include <ControlDefinitions.h>
#include <Controls.h>
#include <Dialogs.h>
#include <Files.h>
#include <Fonts.h>
#include <Memory.h>
#include <OSUtils.h>
#include <Quickdraw.h>
#include <Resources.h>
#include <Scrap.h>
#include <Sound.h>
#include <StandardFile.h>
#include <TextUtils.h>
#include <ToolUtils.h>
#include <stdio.h>
#include <string.h>

#include "chat.h"
#include "name_list.h"
#include "scroll_text.h"
#include "text.h"
#ifdef CSEND_PART
#include "part_mac.h"
#define PART_DID(what) PartDid(what)
#else
#define PART_DID(what) ((void)0)
#endif

#define kMessageAlert   128
#define kWaitAlert      129
#define kChooserName    (-16096)    /* the 'STR ' the Chooser keeps */

#define LINE_MOST       1000        /* MacRoman characters in one go */
#define WARN_ROOM       100         /* then say how many more fit */
#define TALK_TICKS      (10 * 60)   /* talk goes on so long after a line */
#define QUIT_TICKS      (4 * 60)
#define LOOK_TICKS      3           /* look at the network so often while there is much to do */
#define SHOW_TICKS      60          /* draw at least so often while lines keep coming */

#define EDGE            6
#define LIST_WIDTH      132
#define GROW_BOX        15

WindowPtr gChatWindow = NULL;

static ScrollText    sTalk;
static NameList      sPeople;
static TextField     sField;
static ControlHandle sSend;
static Rect          sLabel;        /* who gets it, over the field */
static char          sLabelText[160];
static Boolean       sOnline, sPeopleChanged, sTalkActive;
static short         sLinesCame;    /* at the last look at the network */
static unsigned long sTalked;       /* when somebody last said something */

static short Ask(short alert, const unsigned char *sentence);

static void Beep(void)
{
#ifndef CSEND_SILENT
    SysBeep(5);
#endif
}

/* ----------------------------------------------------------------- text */

/* Adds UTF-8 to the talk as MacRoman. */
static void Write(const char *utf8, size_t size)
{
    static unsigned char mac[PT_MAX_MESSAGE_SIZE];
    size_t               got = text_to_mac(utf8, size, mac, sizeof(mac));

    ScrollTextAdd(&sTalk, (const char *)mac, (long)got);
}

static void WriteWord(const char *utf8)
{
    Write(utf8, strlen(utf8));
}

static void EndLine(void)
{
    ScrollTextAdd(&sTalk, "\r", 1);
    sTalked = TickCount();
}

static const char *MacName(int number, char *mac)
{
    char   name[CHAT_NAME_SIZE];
    size_t size;

    chat_name(number, name);
    size = text_to_mac(name, strlen(name), (unsigned char *)mac, CHAT_NAME_SIZE - 1);
    mac[size] = '\0';
    return mac;
}

/* ------------------------------------------------- what the chat tells us */

/* Many lines may be read in one go. A letter that is typed meanwhile goes before
   them. Return stays for the main loop, as we are inside PeerTalk here. */
static void ServeLetters(void)
{
    EventRecord event;

    while (OSEventAvail(mDownMask | keyDownMask | autoKeyMask, &event) &&
           event.what != mouseDown && !(event.modifiers & cmdKey)) {
        char key = (char)(event.message & charCodeMask);

        if (key == '\r' || key == 3 || !(*sField.text)->active)
            return;
        GetOSEvent(keyDownMask | autoKeyMask, &event);
#ifdef CSEND_PART
        PartKeyCame(&event);
#endif
        ChatWindowKey(key);
    }
}

static void LineCame(int from, int only_you, const char *text, size_t size)
{
    char name[CHAT_NAME_SIZE];

    ServeLetters();
    sLinesCame++;
    WriteWord(chat_name(from, name));
    WriteWord(only_you ? " (to you only): " : ": ");
    Write(text, size);
    EndLine();
#ifdef CSEND_PART
    PartDid(PART_NETWORK);
    part_line(from, only_you, text, size);
    PartDid(PART_ITSELF);
#endif
}

static void Notice(const char *sentence)
{
    WriteWord("* ");
    WriteWord(sentence);
    EndLine();
#ifdef CSEND_PART
    part_notice(sentence);
#endif
}

static void PeopleChanged(void)
{
    sPeopleChanged = true;
}

static const ChatScreen sScreen = { LineCame, Notice, PeopleChanged };

/* ------------------------------------------------ the list and the label */

/* Everyone, whoever is here, and the chosen person also when he is not, so
   that nobody else slips into his place. */
static void ShowPeople(void)
{
    short chosen = NameListChosen(&sPeople);
    char  row[CHAT_NAME_SIZE + 16], name[CHAT_NAME_SIZE];
    int   i;

    sPeopleChanged = false;
    NameListAdd(&sPeople, CHAT_EVERYONE, "Everyone");
    for (i = 1; i <= CHAT_PEOPLE; i++)
        if (chat_is_present(i) || (i == chosen && chat_presence(i) != CHAT_NEVER)) {
            sprintf(row, "%s%s", MacName(i, name),
                    chat_presence(i) == CHAT_HERE ? "" :
                    chat_presence(i) == CHAT_CUT_OFF ? " (cut off)" : " (gone)");
            NameListAdd(&sPeople, (short)i, row);
        }
    NameListShow(&sPeople);
    if (NameListChosen(&sPeople) < 0)
        NameListChoose(&sPeople, CHAT_EVERYONE);
}

static void DrawLabel(void)
{
    EraseRect(&sLabel);
    MoveTo(sLabel.left, sLabel.bottom - 4);
    DrawText(sLabelText, 0, (short)strlen(sLabelText));
}

/* Before Return it has to be plain who will get the line. */
static void SetLabel(void)
{
    char  text[160], name[CHAT_NAME_SIZE];
    short to = NameListChosen(&sPeople), room = TextFieldRoom(&sField);

    if (to > 0)
        sprintf(text, "To %s only%s:", MacName(to, name), chat_is_present(to) ? "" : " (not here)");
    else
        strcpy(text, "To everyone:");
    if (room <= WARN_ROOM)
        sprintf(text + strlen(text), "   room for %d more", room);
    if (sTalk.unread)
        strcat(text, "   New lines below");
    if (strcmp(text, sLabelText) != 0) {
        strcpy(sLabelText, text);
        SetPort((GrafPtr)gChatWindow);
        DrawLabel();
    }
}

/* ------------------------------------------------------------- the window */

/* Where everything is in a window of this size. */
static void Places(Rect *people, Rect *talk, Rect *field, Rect *send)
{
    Rect  all = ((GrafPtr)gChatWindow)->portRect;
    short split = all.bottom - 76;

    SetRect(people, EDGE, EDGE, EDGE + LIST_WIDTH, split);
    SetRect(talk, EDGE + LIST_WIDTH + EDGE, EDGE, all.right - EDGE, split);
    SetRect(&sLabel, EDGE + 2, split + 2, all.right - EDGE, split + 18);
    SetRect(field, EDGE, split + 20, all.right - 88, all.bottom - EDGE);
    SetRect(send, all.right - 78, split + 22, all.right - 18, split + 42);
}

static void OwnName(char *utf8)
{
#ifdef CSEND_PART
    strcpy(utf8, PART_NAME);
#else
    StringHandle owner = GetString(kChooserName);
    unsigned char mac[256];
    size_t        size = 0;

    if (owner && (*owner)[0]) {
        size = (*owner)[0];
        BlockMoveData(*owner + 1, mac, (long)size);
    } else {
        size = 3;
        BlockMoveData("Mac", mac, 3);
    }
    utf8[text_from_mac(mac, size, utf8, 31)] = '\0';
#endif
}

Boolean ChatWindowOpen(void)
{
    Rect    screen = qd.screenBits.bounds, bounds, people, talk, field, send;
    Boolean small = screen.bottom - screen.top < 400;

    SetRect(&bounds, 4, 40, 4 + 504, 40 + 298);     /* all of a Mac SE */
    if (!small) {
        bounds.right = bounds.left + 600;
        bounds.bottom = bounds.top + 400;
        OffsetRect(&bounds, (screen.right - bounds.right) / 2, (screen.bottom - bounds.bottom) / 4);
    }
    gChatWindow = NewWindow(NULL, &bounds, "\pcsend", true, documentProc, (WindowPtr)-1L, true, 0);
    if (!gChatWindow)
        return false;
    SetPort((GrafPtr)gChatWindow);
    TextFont(kFontIDGeneva);
    TextSize(small ? 9 : 12);
    Places(&people, &talk, &field, &send);
    sSend = NewControl(gChatWindow, &send, "\pSend", true, 0, 0, 1, pushButProc, 0);
    if (!sSend ||
        !ScrollTextNew(&sTalk, gChatWindow, &talk,
                       "* Older lines are gone from here. Save Talk As keeps what you see.") ||
        !NameListNew(&sPeople, gChatWindow, &people) ||
        !TextFieldNew(&sField, gChatWindow, &field, LINE_MOST))
        return false;
    ShowPeople();
    SetLabel();
    return true;
}

void ChatWindowClose(void)
{
    chat_stop();
    sOnline = false;
    if (!gChatWindow)
        return;
    ScrollTextDispose(&sTalk);
    NameListDispose(&sPeople);
    TextFieldDispose(&sField);
    DisposeWindow(gChatWindow);
    gChatWindow = NULL;
}

void ChatWindowDraw(void)
{
    Rect     corner = ((GrafPtr)gChatWindow)->portRect;
    RgnHandle clip = NewRgn();

    SetPort((GrafPtr)gChatWindow);
    EraseRect(&corner);
    DrawControls(gChatWindow);
    ScrollTextDraw(&sTalk);
    NameListDraw(&sPeople);
    TextFieldDraw(&sField);
    DrawLabel();
    GetClip(clip);                  /* the corner only, without its lines */
    corner.left = corner.right - GROW_BOX;
    corner.top = corner.bottom - GROW_BOX;
    ClipRect(&corner);
    DrawGrowIcon(gChatWindow);
    SetClip(clip);
    DisposeRgn(clip);
}

void ChatWindowActivate(Boolean active)
{
    SetPort((GrafPtr)gChatWindow);
    sTalkActive = false;
    ScrollTextActivate(&sTalk, active);
    NameListActivate(&sPeople, active);
    TextFieldActivate(&sField, active);
    HiliteControl(sSend, active ? 0 : 255);
    InvalRect(&((GrafPtr)gChatWindow)->portRect);
}

void ChatWindowGrow(Point where)
{
    Rect limits, people, talk, field, send;
    long size;

    SetRect(&limits, 380, 220, 2000, 2000);
    size = GrowWindow(gChatWindow, where, &limits);
    if (!size)
        return;
    SetPort((GrafPtr)gChatWindow);
    SizeWindow(gChatWindow, LoWord(size), HiWord(size), true);
    Places(&people, &talk, &field, &send);
    ScrollTextResize(&sTalk, &talk);
    NameListResize(&sPeople, &people);
    TextFieldResize(&sField, &field);
    MoveControl(sSend, send.left, send.top);
    InvalRect(&((GrafPtr)gChatWindow)->portRect);
}

/* --------------------------------------------------------------- writing */

ChatResult ChatWindowSay(short to, const char *mac, short size)
{
    static char utf8[CHAT_TEXT_MAX];
    size_t      got = text_from_mac((const unsigned char *)mac, (size_t)size, utf8, sizeof(utf8));
    ChatResult  result = chat_say(to, utf8, got);
    char        name[CHAT_NAME_SIZE];

    if (result == CHAT_OK) {
        WriteWord("You");
        if (to > 0) {
            WriteWord(" to ");
            WriteWord(chat_name(to, name));
            WriteWord(" only");
        }
        WriteWord(": ");
        ScrollTextAdd(&sTalk, mac, size);
        EndLine();
    }
    return result;
}

/* A line leaves the field only when the chat has taken it. */
static void Send(void)
{
    static char text[TEXT_FIELD_MOST];
    short       size = TextFieldGet(&sField, text), at = 0, to = NameListChosen(&sPeople);

    while (at < size) {             /* a pasted text may have several lines */
        short end = at;

        while (end < size && text[end] != '\r')
            end++;
        if (end > at) {
            ChatResult result = ChatWindowSay(to, text + at, end - at);

            if (result != CHAT_OK) {
                Notice(chat_result(result));
                Beep();
                break;
            }
        }
        at = end < size ? end + 1 : end;
    }
    if (at == size)
        TextFieldClear(&sField);
    else if (at > 0)
        TextFieldDropFront(&sField, at);
    ScrollTextToEnd(&sTalk);        /* he wants to see what he wrote */
    SetLabel();
}

/* Typing goes to the field, whatever was clicked last. */
static void FocusField(void)
{
    if (!sTalkActive)
        return;
    sTalkActive = false;
    SetPort((GrafPtr)gChatWindow);
    ScrollTextDeselect(&sTalk);
    TextFieldActivate(&sField, true);
}

static void KeySeen(void)
{
#ifdef CSEND_PART
    PartKeyDrawn();
#endif
}

void ChatWindowKey(char key)
{
    Boolean ahead;

    FocusField();
    if (key == '\r' || key == 3) {      /* Return, Enter */
        Send();
        return;
    }
    if ((unsigned char)key < 0x20 && key != 8 && (key < 0x1C || key > 0x1F))
        return;
    ahead = TextFieldDrawAhead(&sField, key);
    if (ahead)
        KeySeen();
    if (!TextFieldKey(&sField, key))
        Beep();
    if (!ahead)
        KeySeen();
    SetLabel();
}

void ChatWindowDo(FieldCommand command)
{
    if (sTalkActive && command == kFieldCopy) {
        TECopy(sTalk.text);
        ZeroScrap();
        TEToScrap();
        return;
    }
    FocusField();
    if (!TextFieldDo(&sField, command)) {
        Beep();
        TellUser("The text you want to paste does not fit into one message. Paste it in smaller "
                 "parts.");
    }
    SetLabel();
}

void ChatWindowClick(const EventRecord *event)
{
    Point         where = event->where;
    Boolean       extend = (event->modifiers & shiftKey) != 0;
    ControlHandle control;

    SetPort((GrafPtr)gChatWindow);
    GlobalToLocal(&where);
    if (FindControl(where, gChatWindow, &control) && control == sSend) {
        if (TrackControl(sSend, where, NULL))
            Send();
    } else if (PtInRect(where, &sTalk.frame)) {
        ScrollTextClick(&sTalk, where, extend);
        if (ScrollTextHasSelection(&sTalk)) {
            sTalkActive = true;
            TextFieldActivate(&sField, false);
        } else if (!sTalkActive)
            ScrollTextDeselect(&sTalk);
        else
            FocusField();
    } else if (PtInRect(where, &sPeople.frame)) {
        NameListClick(&sPeople, where, event->modifiers);
        if (NameListChosen(&sPeople) < 0)
            NameListChoose(&sPeople, CHAT_EVERYONE);
        ShowPeople();
    } else if (PtInRect(where, &sField.frame)) {
        FocusField();
        TextFieldClick(&sField, where, extend);
    }
    SetLabel();
}

void ChatWindowIdle(void)
{
    SetPort((GrafPtr)gChatWindow);
    if (!sTalkActive)
        TEIdle(sField.text);
}

/* ------------------------------------------------------------ the network */

Boolean ChatWindowIsOnline(void)
{
    return sOnline;
}

void ChatWindowGoOnline(void)
{
    char          name[32];
    unsigned long seconds;
    PT_Status     status;

    if (sOnline)
        return;
    OwnName(name);
    GetDateTime(&seconds);
    WriteWord("The others see you as \"");
    WriteWord(name);
    WriteWord("\" (the name in the Chooser). Looking for others on this network...");
    EndLine();
    ScrollTextShow(&sTalk);             /* PeerTalk takes a second to start */
    status = chat_start(name, seconds, &sScreen);
    sOnline = status == PT_OK;
    if (!sOnline) {
        Notice(chat_why(status));
        Notice("Then choose Look for People Again from the File menu.");
    }
    ScrollTextShow(&sTalk);
}

/* A line takes a Mac SE about 150 ms in all. It is done in small pieces, and the
   main loop looks for keys between them: a waiting letter goes first. Between
   the pieces we also look at the network, as the others only go on when we have
   confirmed what they sent. Of many lines that come together most have run off
   the top before anybody could read them: so all go into the text first, and
   then what can be seen is drawn, once. */
ChatWindowPace ChatWindowWork(void)
{
    static unsigned long looked = 0, shown = 0;
    static Boolean       again = false;     /* the chat has more to do at once */
    static Boolean       alone = false;     /* and it was one line, when nothing else was going on */
    unsigned long        now = TickCount();
    Boolean              busy = ScrollTextBusy(&sTalk);

    if (busy && (again ? alone : now - looked < LOOK_TICKS)) {
        if (ScrollTextStep(&sTalk, now - shown >= SHOW_TICKS))
            shown = now;
        SetLabel();
        PART_DID(PART_DRAWING);
    } else {
#ifdef CSEND_PART
        if (!again)
            part_looked(now * 50 / 3);
#endif
        looked = now;
        sLinesCame = 0;
        again = chat_poll(now * 50 / 3) != 0;
        alone = !busy && sLinesCame == 1;
        PART_DID(PART_NETWORK);
        if (sPeopleChanged)
            ShowPeople();
        PART_DID(PART_DRAWING);
    }
    if (again || ScrollTextBusy(&sTalk))
        return kBusy;
    return chat_waiting() || TickCount() - sTalked < TALK_TICKS ? kTalking : kQuiet;
}

Boolean ChatWindowMayQuit(void)
{
    unsigned long began = TickCount();
    CursHandle    watch = GetCursor(watchCursor);

    if (chat_waiting() && watch)
        SetCursor(*watch);
    while (chat_waiting()) {
        unsigned long ticks;

        ChatWindowWork();
        Delay(2, &ticks);
        if (TickCount() - began > QUIT_TICKS) {
            if (Ask(kWaitAlert, "\pYour last lines have not reached everyone yet. If you quit now, somebody "
                      "may miss them.") == 1)
                return false;
            break;
        }
    }
    InitCursor();
    return true;
}

/* ------------------------------------------------------- alerts and files */

/* A dialog may stand for minutes. The chat goes on behind it, or the others
   would see us cut off after eight seconds. */
static pascal Boolean WhileSaving(DialogPtr dialog, EventRecord *event, short *item)
{
    if (gChatWindow) {
        ChatWindowWork();
        if (event->what == updateEvt && (WindowPtr)event->message == gChatWindow) {
            BeginUpdate(gChatWindow);
            ChatWindowDraw();
            EndUpdate(gChatWindow);
        }
    }
    SetPort((GrafPtr)dialog);
    return false;
}

#ifdef CSEND_PART              /* nobody is there to answer */
static short Ask(short alert, const unsigned char *sentence)
{
    char line[257];

    BlockMoveData(sentence + 1, line, sentence[0]);
    line[sentence[0]] = '\0';
    PartReport(line);
    return 2;
}
#else
static pascal Boolean WhileAsking(DialogPtr dialog, EventRecord *event, short *item)
{
    char key = (char)(event->message & charCodeMask);

    WhileSaving(dialog, event, item);
    if (event->what != keyDown || (key != '\r' && key != 3))
        return false;
    *item = 1;
    return true;
}

static short Ask(short alert, const unsigned char *sentence)
{
    static ModalFilterUPP filter = NULL;

    if (!filter)
        filter = NewModalFilterUPP(WhileAsking);
    InitCursor();
    ParamText(sentence, "\p", "\p", "\p");
    return alert == kWaitAlert ? CautionAlert(alert, filter) : NoteAlert(alert, filter);
}
#endif

void TellUser(const char *sentence)
{
    Str255 text;
    size_t size = strlen(sentence);

    if (size > 255) size = 255;
    text[0] = (unsigned char)size;
    BlockMoveData(sentence, text + 1, (long)size);
    Ask(kMessageAlert, text);
}

static OSErr SaveTalk(const SFReply *reply)
{
    short  file;
    long   size;
    Handle text = (Handle)TEGetText(sTalk.text);
    OSErr  err, closed;

    ScrollTextShow(&sTalk);         /* the last lines may wait to be drawn */
    size = (*sTalk.text)->teLength;
    err = Create(reply->fName, reply->vRefNum, 'ttxt', 'TEXT');
    if (err != noErr && err != dupFNErr)
        return err;
    err = FSOpen(reply->fName, reply->vRefNum, &file);
    if (err != noErr)
        return err;
    HLock(text);
    err = FSWrite(file, &size, *text);
    HUnlock(text);
    if (err == noErr)
        err = SetEOF(file, size);
    closed = FSClose(file);
    FlushVol(NULL, reply->vRefNum);
    return err != noErr ? err : closed;
}

void ChatWindowSave(void)
{
    static ModalFilterUPP filter = NULL;
    SFReply reply;
    Point   where;

    where.h = (qd.screenBits.bounds.right - 304) / 2;
    where.v = 80;
    if (!filter)
        filter = NewModalFilterUPP(WhileSaving);
    SFPPutFile(where, "\pSave the talk as:", "\pTalk", NULL, &reply, putDlgID, filter);
    if (!reply.good)
        return;
    switch (SaveTalk(&reply)) {
    case noErr:
        break;
    case dskFulErr:
        TellUser("The talk was not saved whole: the disk is full.");
        break;
    case wPrErr:
    case vLckdErr:
    case fLckdErr:
        TellUser("The talk was not saved: the disk or the file is locked.");
        break;
    default:
        TellUser("The talk was not saved: the disk could not be written.");
    }
}
