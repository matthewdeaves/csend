# csend

Chat between old Macs and new machines on one network. Nobody needs a server or an account: open csend, and whoever else has it open is there.

<p align="center">
  <img src="docs/images/mac-se.png" alt="csend on a Mac SE with System 6" width="512"/>
</p>

It runs on a Mac SE with System 6, on later Macs up to Mac OS 9, on Linux, and on Mac OS X from 10.4 to the macOS of today. The network is the work of [PeerTalk](https://github.com/matthewdeaves/peertalk).

- A line goes to everyone, or to one person you choose, and before you press Return you see to whom.
- A line that did not arrive is never passed over in silence. If a cable comes out for a moment, the line arrives when it is back. If the other does not come back, csend names the line he may not have got.
- Accents, quotes and dashes arrive as they were typed. What an old Mac cannot show becomes a question mark.
- On the Mac the talk can go on all evening: the oldest lines make room, and the talk can be saved as a file.

## On the Mac

Open csend. Choose who gets your line on the left, type, and press Return. The name others see is the one in the Chooser.

csend needs MacTCP or Open Transport, and 4 MB of memory.

## In a terminal

```
csend-posix [--machine-mode] [NAME]
```

Type a line and press Return: everyone who is here gets it. These are the commands:

| Command | What it does |
|---|---|
| `/list` | Shows who is here, each with a number |
| `/to 2` | From now on your lines go to number 2 only; a name works too |
| `/to` | They go to everyone again |
| `/send 2 Hello` | Sends one line to number 2 only |
| `/all Hello` | Sends one line to everyone |
| `/help` | Shows this list |
| `/quit` | Leaves, once your last line has arrived |

With `--machine-mode` csend writes JSON, for a program that drives it; `posix/screen_json.c` says what it writes. With `CSEND_LOG=FILE` in the environment it keeps a log there.

One machine can run one csend, as PeerTalk uses fixed ports (7353 to 7356). A firewall has to let them in.

## Building

CMake fetches [clog](https://github.com/matthewdeaves/clog) and PeerTalk at the versions named in `CMakeLists.txt`. To use folders of your own instead, set `CLOG_DIR` and `PEERTALK_DIR`.

```bash
cmake -B build && cmake --build build       # Linux or macOS: build/csend-posix
ctest --test-dir build                      # the tests
```

The Mac programs need [Retro68](https://github.com/matthewdeaves/Retro68). `RETRO68` is its toolchain folder:

```bash
cmake -B build-68k -DPT_PLATFORM=MACTCP \
  -DCMAKE_TOOLCHAIN_FILE=$RETRO68/m68k-apple-macos/cmake/retro68.toolchain.cmake
cmake --build build-68k                     # build-68k/csend-mac.bin and .dsk
```

| For | Toolchain file | `PT_PLATFORM` |
|---|---|---|
| 68000 and up, System 6 and up | `m68k-apple-macos/cmake/retro68.toolchain.cmake` | `MACTCP` |
| 68030 and up with Open Transport | `m68k-apple-macos/cmake/retro68.toolchain.cmake` | `OT` |
| Power Mac with MacTCP | `powerpc-apple-macos/cmake/retroppc.toolchain.cmake` | `MACTCP` |
| Power Mac with Open Transport | `powerpc-apple-macos/cmake/retroppc.toolchain.cmake` | `OT` |

`-DCSEND_SILENT=ON` makes a Mac program that never beeps.

## How it is made

| Folder | What is in it |
|---|---|
| `shared/` | The chat itself and the conversion of text, the same for all |
| `posix/` | The terminal program |
| `classic_mac/` | The Mac program: menus, events and the one window |
| `mac_ui/` | Three window parts that know nothing of chat |
| `tests/` | Tests, and a lab that measures whole programs on a made-up network |

## Videos

- [Latest demo](https://m.youtube.com/watch?v=YHCS2WfRO2Y)
- [First demo](https://www.youtube.com/watch?v=_9iXCBZ_FjE)
