/*
 * csend for the classic Mac, System 6 to Mac OS 9: menus and events. The
 * window is in chat_window.c, the chat in shared/chat.c.
 */
#include <AppleEvents.h>
#include <Devices.h>
#include <Dialogs.h>
#include <Events.h>
#include <Fonts.h>
#include <Gestalt.h>
#include <Menus.h>
#include <Quickdraw.h>
#include <TextEdit.h>
#include <ToolUtils.h>
#include <Windows.h>

#include "chat_window.h"
#include "clog.h"
#ifdef CSEND_PART       /* it plays by itself: tests/part/part.h */
#include "part_mac.h"
#define PART_DID(what) PartDid(what)
#else
#define PART_DID(what) ((void)0)
#endif

enum { mApple = 128, mFile, mEdit };
enum { iAbout = 1 };
enum { iSave = 1, iLookAgain = 3, iQuit = 5 };
enum { iUndo = 1, iCut = 3, iCopy, iPaste, iClear, iSelectAll };

/* PeerTalk has no way to wake a program, so it has to be asked. These are
   ticks between two looks: while people talk, and when nobody has for a
   while and other programs should have the Mac; none with work half done. */
static const long sSleep[] = { 0, 2, 10 };     /* by ChatWindowPace */

static Boolean sQuit, sInFront = true;

/* ---------------------------------------------------------------- start */

static pascal OSErr QuitAsked(const AppleEvent *event, AppleEvent *reply, long refcon)
{
    sQuit = ChatWindowMayQuit();
    return sQuit ? noErr : userCanceledErr;
}

/* System 6 has no Apple events: to call for them there is a system error. */
static Boolean HasAppleEvents(void)
{
    long answer;

    return Gestalt(gestaltAppleEventsAttr, &answer) == noErr && (answer & (1L << gestaltAppleEventsPresent));
}

static void StartToolbox(void)
{
    Handle bar;

    MaxApplZone();
    MoreMasters();
    MoreMasters();
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    bar = GetNewMBar(128);
    if (bar) {
        SetMenuBar(bar);
        AppendResMenu(GetMenuHandle(mApple), 'DRVR');
        DrawMenuBar();
    }
    if (HasAppleEvents())
        AEInstallEventHandler(kCoreEventClass, kAEQuitApplication,
                              NewAEEventHandlerUPP(QuitAsked), 0, false);
}

/* A log for whoever looks for a fault: hold Option while csend starts. */
static void StartLog(void)
{
    KeyMap         keys;
    unsigned char *map = (unsigned char *)keys;

    GetKeys(keys);
    if (!(map[7] & 4))
        return;
    clog_set_file("csend Log");
    clog_init("csend", CLOG_LVL_INFO);
}

/* ---------------------------------------------------------------- menus */

static void SetMenuItems(void)
{
    MenuHandle file = GetMenuHandle(mFile);

    if (ChatWindowIsOnline())
        DisableItem(file, iLookAgain);
    else
        EnableItem(file, iLookAgain);
}

static void DoMenu(long choice)
{
    short  item = LoWord(choice);
    Str255 name;

    switch (HiWord(choice)) {
    case mApple:
        if (item == iAbout)
            TellUser("csend lets people on the same network write to each other: old Macs and new "
                     "ones, and Linux. Choose who gets your line on the left, type it, and press "
                     "Return.");
        else {
            GetMenuItemText(GetMenuHandle(mApple), item, name);
            OpenDeskAcc(name);
        }
        break;
    case mFile:
        if (item == iSave) ChatWindowSave();
        else if (item == iLookAgain) ChatWindowGoOnline();
        else if (item == iQuit) sQuit = ChatWindowMayQuit();
        break;
    case mEdit:
        if (SystemEdit(item - 1)) break;
        switch (item) {
        case iUndo:      ChatWindowDo(kFieldUndo); break;
        case iCut:       ChatWindowDo(kFieldCut); break;
        case iCopy:      ChatWindowDo(kFieldCopy); break;
        case iPaste:     ChatWindowDo(kFieldPaste); break;
        case iClear:     ChatWindowDo(kFieldClear); break;
        case iSelectAll: ChatWindowDo(kFieldSelectAll); break;
        }
        break;
    }
    HiliteMenu(0);
}

/* --------------------------------------------------------------- events */

static void DoMouse(const EventRecord *event)
{
    WindowPtr window;
    short     part = FindWindow(event->where, &window);
    Rect      screen = qd.screenBits.bounds;

    switch (part) {
    case inMenuBar:
        SetMenuItems();
        DoMenu(MenuSelect(event->where));
        break;
    case inSysWindow:
        SystemClick(event, window);
        break;
    case inContent:
        if (window != FrontWindow()) SelectWindow(window);
        else if (window == gChatWindow) ChatWindowClick(event);
        break;
    case inDrag:
        DragWindow(window, event->where, &screen);
        break;
    case inGrow:
        if (window == gChatWindow) ChatWindowGrow(event->where);
        break;
    case inGoAway:
        if (TrackGoAway(window, event->where)) sQuit = ChatWindowMayQuit();
        break;
    }
}

static void DoKey(const EventRecord *event)
{
    char key = (char)(event->message & charCodeMask);

    if (event->modifiers & cmdKey) {
        if (event->what == keyDown) {
            SetMenuItems();
            DoMenu(MenuKey(key));
        }
    } else
        ChatWindowKey(key);
}

static void DoEvent(const EventRecord *event)
{
    WindowPtr window = (WindowPtr)event->message;

    switch (event->what) {
    case mouseDown:
        DoMouse(event);
        break;
    case keyDown:
    case autoKey:
#ifdef CSEND_PART
        PartKeyCame(event);
#endif
        DoKey(event);
        break;
    case updateEvt:
        BeginUpdate(window);
        if (window == gChatWindow) ChatWindowDraw();
        EndUpdate(window);
        break;
    case activateEvt:
        if (window == gChatWindow) ChatWindowActivate((event->modifiers & activeFlag) != 0);
        break;
    case osEvt:
        if (((unsigned long)event->message >> 24) == suspendResumeMessage) {
            sInFront = (event->message & resumeFlag) != 0;
            ChatWindowActivate(sInFront);
            if (sInFront) InitCursor();
        }
        break;
    case kHighLevelEvent:
        AEProcessAppleEvent(event);
        break;
    }
}

int main(void)
{
    EventRecord event;
    ChatWindowPace pace = kTalking;

    StartToolbox();
    StartLog();
    if (!ChatWindowOpen()) {
        TellUser("There is not enough memory for csend. Quit other programs and try again.");
        return 1;
    }
    /* draw the window before the network holds the Mac for a second */
    while (WaitNextEvent(everyEvent, &event, 0, NULL))
        DoEvent(&event);
#ifdef CSEND_PART
    PartBegin();
#endif
    ChatWindowGoOnline();

    while (!sQuit) {
        Boolean some = WaitNextEvent(everyEvent, &event, sSleep[pace], NULL);

        PART_DID(PART_SYSTEM);
        if (some)
            DoEvent(&event);
        else if (sInFront)
            ChatWindowIdle();
        PART_DID(PART_EVENTS);
        pace = ChatWindowWork();
#ifdef CSEND_PART
        if (!sQuit && (!ChatWindowIsOnline() || !PartTurn())) {
            sQuit = ChatWindowMayQuit();
            PartEnd();
        }
#endif
    }
    ChatWindowClose();
    clog_shutdown();
    return 0;
}
