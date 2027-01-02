# csend

Chat on a home network between classic Macs (System 6 to Mac OS 9), Linux and macOS. README.md says what it does and how it is built.

## Where things belong

- `shared/chat.c`: everything about the chat and the only file that calls PeerTalk. It draws nothing; it tells a `ChatScreen` what happened.
- `shared/text.c`: MacRoman and UTF-8, and where a text may be cut. Pure functions. Text is UTF-8 everywhere except in the Mac's windows.
- `posix/`: one loop, one thread. `screen_words.c` and `screen_json.c` are the two ways to speak; `input.c` is the line being typed.
- `classic_mac/chat_window.c` joins the chat to the parts in `mac_ui/`. Those must not know of chat or PeerTalk: they may become a library.

## What must stay true

- No line is lost in silence. A line stays in the store of `chat.c` until everyone it is for has confirmed it, and is sent again on a new link. Who leaves without confirming is named to the writer. `PT_OK` from `PT_Send` means "queued", not "arrived".
- People have numbers that stay the same all evening. Never address anybody by his place in a list.
- Typed text is read only while `chat_has_room()`.
- PeerTalk may say "found" once or many times for one machine: do not build on it.
- On System 6 there are no Apple events: ask Gestalt before calling for anything newer than System 6.
- A window has to fit 512 x 342. TextEdit holds 32,767 characters, and its rows have to fit a short in dots.
- No compatibility with older versions of csend. If the messages change, change `APP_ID` in `chat.c`.

## Tests

`ctest` runs what needs no network: text, chat (three machines over a made-up PeerTalk that cuts links and fills up), typing at a terminal. `tests/lab.sh` runs whole programs in a container and measures them; with `-m` the lab drives an emulated Mac. A fault is first shown by a test that fails. After mending, put the fault back once and see the test fail again.

C, CMake and shell only. The Mac code is C89 and builds without warnings for 68k and PowerPC, each with MacTCP and Open Transport.
