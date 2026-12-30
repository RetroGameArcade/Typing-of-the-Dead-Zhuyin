# Network (menu entry 8): the NETWORK CONNECTION screen

Original: menu scene `0x12`, state machine `0x477260` (US `Todus.exe`; EU `Tod_e.exe` `0x476860`). Port: `todScreen` 12
(`kNetwork`), `src/game/world_tod_network.cpp`. This page covers the screen; the DirectPlay session behind it (what goes over the
wire, running the original under Wine) was analysed separately and is not ported (the port's own session layer is described in `docs/NETWORK.md`).

## What the player sees

Arcade / Original / ... / **Network** is the drum entry above Arcade. Enter shows three items: JOIN SESSION, CREATE SESSION, EXIT.
Up / Down move (sound `0x3E16A9`), Enter selects (`0x3416A9`), Escape or EXIT leaves (`0x500A9`).

| Item | Original | Port today |
|---|---|---|
| JOIN SESSION | INPUT IP ADDRESS (digits and `.`, 15 at most, Backspace; Enter on an empty field = error sound, Escape = back), then PLEASE WAIT while sessions are enumerated, then the lobby or FAILED!! | the same screens; no transport, so PLEASE WAIT runs 90 frames and ends in FAILED!! (`NetworkConnect`) |
| CREATE SESSION | opens a session, PLEASE WAIT until a second player arrives, Escape = CANCEL!! | PLEASE WAIT until Escape, then CANCEL!! (nobody ever joins) |
| EXIT | back to the main menu | same |

FAILED!! and CANCEL!! leave to the main menu on any key press (the port: any key down, or a pad key). The original
accepts any key of its keyboard report.

## The screen's assets

The text is baked into four 8-bit bitmaps of the English install, `tex/scr_etc000.bin` .. `003.bin` (plain BMP files, not the game's
tex format): 000/001 the titles, items and messages, 002 the briefcase (512x480), 003 the gold digit font for the address (11 digits
and `.` of 21x40, plus a 320x3 underline). The original loads them into four DirectDraw surfaces (`0x476AF0`) and blits rectangles of
a 27-record table at `0x5B37D0` (`0x4766B0`); a record is nine 32-bit ints: destination x0 y0 x1 y1, source x0 y0 x1 y1, surface.

| Record | What | Destination |
|---|---|---|
| 0 | NETWORK CONNECTION | 64,32 |
| 1 / 4 | CREATE SESSION plain / selected | 176,160 |
| 2 / 5 | JOIN SESSION plain / selected | 176,112 |
| 3 / 6 | EXIT plain / selected | 272,416 |
| 7, 8, 9, 10, 11 | PLEASE WAIT!, FAILED!!, INPUT IP ADDRESS, CANCEL!!, a blank panel | 160,192 |
| 12 | never drawn (its source leaves the bitmap) | - |
| 13 / 14 | the briefcase / the dark strip to its right (drawn every frame first) | 0,0 / 511,0 |
| 15..25 | digits 0-9 and `.` (character - `0x21`) | placed by `0x4771C0`: 21 px apart from 170,224 |
| 26 | the underline of the address | 170,264 |

The sprites are not part of the game's sprite tables, so `todi18n-setup mkbank` (`PrepareNetworkScreen`, mirrored by
`tools/typing_network_screen.py`) cuts each record into one ARGB1555 texture of the generated resource `typing_network.bin`
(file `0x10302`, texture ids `0x70000010 + record`) and appends 27 bank sprites, **`0xFD5 + record`**. Rows are stored bottom row
first like the other tex files, texels opaque (the original blits without a colour key). Only the English bitmaps are read.
A bank built before this change has no such sprites: the Network entry then does nothing, as it did.

## Frame order (`0x476860`)

Every frame after the init: records 13, 14, 0; then the state's drawing: menu = three items (selected one in the red record);
INPUT IP ADDRESS = 9, the underline 26, the typed text; PLEASE WAIT = 7; FAILED = 8; CANCEL = 10.

## Run it

`tod <game dir> --tod-front --network` opens the screen directly (like `--password`). Typed text reaches it through
`World::NetworkType` (play.cpp forwards digits, `.` and Backspace while `World::NetworkTextScreen()`).
