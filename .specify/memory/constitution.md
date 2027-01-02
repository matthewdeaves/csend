# The rules csend is made by

## 1. Chat is the only feature
csend lets people on one home network write to each other. No files, no games, no accounts, no server.

## 2. The network belongs to PeerTalk
Finding others, links and messages are PeerTalk's work. csend opens no socket. Only `shared/chat.c` calls PeerTalk. PeerTalk does not say whether a message arrived, so `chat.c` keeps its own confirmations.

## 3. No line is lost in silence
A line arrives once, whole and in order, or its writer is told.

## 4. The classic Mac counts as much as Linux
It has to work well on a Mac SE with 4 MB, System 6 and a screen of 512 x 342. The code in `shared/`, `mac_ui/` and `classic_mac/` is C89.

## 5. Chat and windows are separate
`shared/` draws nothing and includes nothing of one system. `mac_ui/` knows nothing of chat.

## 6. Keep it simple
One loop and one thread on every machine. No memory is taken while a line is sent or received on the Mac. An abstraction comes only when the code cannot do without it.

## 7. The log is not for the user
Logging is clog's work and off unless asked for. What people read is whole sentences that say what happened and what to do.

## Done means
1. The Linux program and all four Mac programs build without warnings.
2. `ctest` passes, and a mended fault has a test that was seen to fail.
3. A change that can be felt was measured with `tests/lab.sh`.
4. Before a release it ran on real Macs, with MacTCP and with Open Transport, against Linux.

Where things are and how to build: `CLAUDE.md` and `README.md`.
