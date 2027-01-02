/* The resources of csend for the classic Mac. Text: whole sentences, and
   everything fits the 512 x 342 screen of a Mac SE. */
#include "Types.r"
#include "SysTypes.r"

resource 'vers' (1) {
    0x01, 0x00, development, 0x00, verUS,
    "1.0d", "csend 1.0d"
};

resource 'MBAR' (128) { { 128, 129, 130 } };

resource 'MENU' (128) {
    128, textMenuProc, 0x7FFFFFFD, enabled, apple,
    {
        "About csend...", noIcon, noKey, noMark, plain;
        "-", noIcon, noKey, noMark, plain
    }
};

resource 'MENU' (129) {
    129, textMenuProc, 0x7FFFFFF5, enabled, "File",
    {
        "Save Talk As...", noIcon, "S", noMark, plain;
        "-", noIcon, noKey, noMark, plain;
        "Look for People Again", noIcon, noKey, noMark, plain;
        "-", noIcon, noKey, noMark, plain;
        "Quit", noIcon, "Q", noMark, plain
    }
};

resource 'MENU' (130) {
    130, textMenuProc, 0x7FFFFFFD, enabled, "Edit",
    {
        "Undo", noIcon, "Z", noMark, plain;
        "-", noIcon, noKey, noMark, plain;
        "Cut", noIcon, "X", noMark, plain;
        "Copy", noIcon, "C", noMark, plain;
        "Paste", noIcon, "V", noMark, plain;
        "Clear", noIcon, noKey, noMark, plain;
        "Select All", noIcon, "A", noMark, plain
    }
};

/* One sentence and a button; ^0 is the sentence. */
resource 'ALRT' (128) {
    { 60, 76, 180, 436 }, 128,
    { OK, visible, silent; OK, visible, silent; OK, visible, silent; OK, visible, silent },
    alertPositionMainScreen
};
resource 'DITL' (128) {
    {
        { 90, 290, 110, 350 }, Button { enabled, "OK" };
        { 10, 70, 82, 350 }, StaticText { disabled, "^0" }
    }
};

resource 'ALRT' (129) {
    { 60, 76, 180, 436 }, 129,
    { OK, visible, silent; OK, visible, silent; OK, visible, silent; OK, visible, silent },
    alertPositionMainScreen
};
resource 'DITL' (129) {
    {
        { 90, 280, 110, 350 }, Button { enabled, "Wait" };
        { 90, 190, 110, 260 }, Button { enabled, "Quit" };
        { 10, 70, 82, 350 }, StaticText { disabled, "^0" }
    }
};

/* PeerTalk takes 151 to 323 KB, the talk up to 50, csend itself the rest. */
resource 'SIZE' (-1) {
    reserved, acceptSuspendResumeEvents, reserved, canBackground,
    doesActivateOnFGSwitch, backgroundAndForeground, dontGetFrontClicks,
    ignoreChildDiedEvents, is32BitCompatible, isHighLevelEventAware,
    onlyLocalHLEvents, notStationeryAware, dontUseTextEditServices,
    reserved, reserved, reserved,
    1024 * 1024,
    768 * 1024
};
