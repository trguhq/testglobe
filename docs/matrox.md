# Matrox LibShell and PGC

The Matrox LibShell and PGC driver covers all 1980s era 3D cards (pre-TIGA) as they are
documented. Currently, it draws the globe on two kinds of graphics boards, from one DOS
program: Matrox's PG Series 1 boards running Matrox's LIB Shell software (shown as
`LibShell` on the status line), and boards compatible with the IBM Professional
Graphics Controller (PGC), such as the IBM PGC itself and the Matrox PG-640A. Both
draw with the board's own commands, and the driver needs no Matrox library or headers:
`src/mtx_ls.c` sends LIB Shell commands and `src/mtx_pgc.c` PGC commands, as
described under [LIB Shell boards](#lib-shell-boards) and
[PGC-compatible boards](#pgc-compatible-boards). Every command the manuals document
is listed under [Command reference](#command-reference).

## Requirements

One of these boards, with 256 colors at 640 × 480 up to 2048 × 2048:

- a Matrox board running the LIB Shell: PG Series 1 (PG-1281 and PG2-1281 at
  1280 × 1024, PG-1024 at 1024 × 768, PG-641 at 640 × 480). Download the LIB Shell to
  the board and initialize it as the board's software describes; the driver checks
  that the board answers and does not load anything;
- a board compatible with the IBM PGC, such as the IBM PGC itself or a Matrox
  PG-640A, with its communication area at C6000h or, for a PG-640A set to its
  alternate address, C6400h.

The driver uses the board's whole screen at the resolution the board reports. It runs
on MS-DOS on an 8086 or later; an x87 is used when present but not required. A
Microsoft-compatible DOS mouse driver enables dragging; the keyboard controls work
without one.

### Memory managers and shadowing

Keep BIOS shadowing and caching (often labeled video BIOS shadow or cacheable) and
memory managers off every address the board decodes:

| Board | Addresses decoded | EMM386 exclusion |
| --- | --- | --- |
| PGC-compatible, at C6000h or C6400h | C6000h–C67FFh, covering both addresses | `X=C600-C67F` |
| LIB Shell, at C600h | 8 KB or more from its segment: C6000h–C7FFFh, as Matrox's own drivers require | `X=C600-C7FF` |
| LIB Shell, moved with `PG1281` | 8 KB from its segment | that range |

`X=C600-C7FF` suits every board at C600h. Without these exclusions the PC reads a
copy of the communication area or its writes miss the board, and the board is not
found or misreads its commands.

## Build

With Microsoft C 7.0 (with its huge-model runtime and NMAKE), the compiler and linker
on `PATH`, run:

```text
nmake matrox
```

The output is `testglob.exe`, which drives either kind of board. Override `MTX_CC`,
`MTX_CFLAGS`, `MTX_CPPFLAGS`, `MTX_386FLAGS`, and `MTX_LDFLAGS` as needed, keeping
`-AH -G0 -FPi` on the baseline objects; only the guarded `m_386.obj` kernel uses
`-G3`. `MTX_HOTFLAGS` (`-Gs`) removes stack probes from the per-vertex, per-polygon
and per-word objects, none of which recurse; the OpenWatcom cross-build uses `-s` for
the same files. The DOS rules use backslash paths, 8.3 generated names, and response
files to stay within command-line limits. A
[cross-build](build.md#linux-hosted-cross-builds) with OpenWatcom is also available.

## Running

### Board detection

The driver looks for a LIB Shell board first, at segment C600h or at the first
segment listed in `PG1281` (see [Options](#options)), as Matrox's own binding does.
If none answers, it looks for a PGC-compatible board at C6000h and then C6400h.

The LIB Shell test goes first because it is the less intrusive one: it touches only
four words at offsets 318h–31Eh, which lie in the PGC communication area's unused
bytes, and puts them back if no board answers. Where an IBM PGC's marks are present
(board type 3 at 3F8h and its self-test results at 3FCh–3FEh), it does not touch them
at all: the PGC's 8-bit bus splits each word access into two byte cycles back to
back, which a fast PC can lose, so the words might not be put back. The PGC test
changes a flag in the communication area and sends commands (see
[Finding the board](#finding-the-board)). If neither board answers, the driver names
both addresses and stops before drawing anything.

Memory with no board behind it, which some other boards place at C6000h (see
[Other boards](#other-boards-and-testglobe)), keeps the PGC test going through both
of its restarts, about 16 seconds an address. Once the search has taken two seconds,
the driver prints `Waiting for a PGC at C600:0000 (Escape gives up)...` on stderr;
Escape, Ctrl-C or Ctrl-Break then ends it, and the program stops with
`Stopped looking for a PGC`.

The byte at offset 3F8h of a PGC's communication area names the board:

| Type byte | Board | Source |
| --- | --- | --- |
| 0 | Matrox PG-1280, PG-1280A, PG-1280A/8 | PG-640A manual |
| 1 | Matrox PG-640 | PG-640A manual |
| 2 | Matrox PG-640A | PG-640A manual |
| 3 | IBM PGC ("not used" in the PG-640A manual) | written by the IBM ROM, with 1 at 3F9h |
| 4 | Matrox SM-640 | PG-640A manual |

The IBM ROM writes its type when it finishes initializing, after its self-test
results A5 5A 55 AA at 3FBh–3FEh. Those results make a board an IBM PGC whatever its
type byte reads, so a misread type cannot send IBM's firmware Matrox's command forms;
both are read until they agree with themselves. A board other than type 3 that answers
`FLAGRD 30`, a flag only Matrox's firmware has, is treated as a Matrox board and gets
Matrox's command forms; anything else gets IBM's. An IBM PGC is not asked, and a
board without the flag answers only the request that follows it, so the test is safe
either way. The startup report names the board (for example `IBM PGC` or
`Matrox PG-640A (PGC)`), and the status line shows `LibShell` or `PGC`.

### Screen size

A LIB Shell board reports its visible width and height, and the number of colors it
can show at once, in the first three words of its `LSINQSYS` reply. The IBM PGC's
screen is 640 × 480, and its ROM range-checks the viewport against 639 × 479. Other
PGC-compatible boards are asked: the driver reads the viewport with `FLAGRD 21` after
`RESETF`, whose default viewport is the entire screen in both manuals, twice, since a
misread size would put the globe off the screen. Answers that differ, or do not start
at 0,0, keep 640 × 480. So does a board without flag 21: a `FLAGRD 4` follows each
`FLAGRD 21`, and a board that answers only that one is known within two seconds,
instead of stopping the program when its answer does not come. Any error it reports
for the missing flag is dropped. Sizes from 640 × 480 to 2048 × 2048 are accepted; a
LIB Shell board reporting anything else, or fewer than 256 colors, stops the program
with the size it reported.

Everything follows the detected size: the viewport, the projection, host transforms
and the OSD. The camera keeps its 45° field across the screen height, so the globe
covers the same share of the screen (a radius of about 205 pixels at 640 × 480, 328 at
1024 × 768 and 437 at 1280 × 1024). Text uses the raster font the LIB Shell documents
for each height: 8 × 16 at 480 lines, 12 × 24 from 768 and 16 × 32 from 1024
(`LSSFONT` −4, −3 and −2). On a PGC, `TSIZE` gives cells of the same width (8 × 12,
12 × 18, 16 × 24), and lines are a character height apart in both cases.

### Options

Set these in the environment before starting the program:

| Variable | Values | Effect |
| --- | --- | --- |
| `PG1281` | a segment in hexadecimal, with or without `0x` (`0xCE00` or `CE00`); several may be listed, separated by spaces, commas, semicolons or plus signs | where to look for a LIB Shell board instead of C600h, as in Matrox's binding; the first segment listed is used. C600h, CA00h, CE00h, D200h, D400h, D600h, DE00h, E200h, E400h and F600h are accepted, each also 40h higher |
| `MTXFIFO` | 256 to 8192, in bytes | the LIB Shell command FIFO size to assume; the default 8192 gives groups of 145 fills (see [Commands and replies](#commands-and-replies)) |
| `PGCWAIT` | 1 to 1000 | port 61h reads before each PGC access, instead of 2 and adapting (see [Accesses on fast machines](#accesses-on-fast-machines)) |
| `NO87` | 1 | integer host transforms even with an x87 |

Other values of `MTXFIFO` and `PGCWAIT` are rejected with a message. The keys are
listed in the [README](../README.md); `S` switches between board and host transforms
(see [Rendering](#rendering)).

### Interruption and exit

Ctrl-C and Ctrl-Break set a flag through INT 23h instead of ending the program inside
DOS; the event loop then exits through the same cleanup as Escape, so the board's
emulation and display are restored (see the cleanup of
[LIB Shell boards](#lib-shell-cleanup) and [PGC-compatible boards](#pgc-cleanup)).
From DOS 3.1, critical disk errors (INT 24h) fail the DOS call instead of prompting on
an invisible screen.

## Rendering

### Color

The default globe is key 1. Only keys 1 and 2 are available, and there is no texture
mapping. Patches are quads, with coincident pole vertices collapsed to triangles. All
256 LUT entries come from `earth_cmap`, and polygons use the original palette indices.
A LIB Shell board and a Matrox PGC-compatible board (through `LUTX`) keep all eight
bits of each component. The IBM PGC's `LUT` command takes four bits per component, so
it receives each component's high four bits: 16 levels of each primary.

### Board transforms

Both transform modes use the other drivers' perspective camera: a 45° field of view
across the screen height, with the eye 3,000 units (three globe radii) from the
globe's center.

By default, a LIB Shell board transforms, projects, clips, and fills world-coordinate
polygons through `v3arwplygn` (`V3ARWPLYGN`, winding-number fill), with the viewing
distance set by `v3gpsdist(3000)` and the angle by `v3gpsproj`; 0 would select an
orthogonal projection. The LIB Shell *Command Reference* gives no projection formula,
but these are the PGC's `DISTAN` and `PROJCT`, with the same defaults, and the IBM PGC
and Matrox PG-640A manuals define it: the viewing angle spans the window's diagonal,
so the screen scale is (window diagonal ÷ 2) ÷ tan(angle ÷ 2) × (viewport ÷ window),
and the window's size cancels. With a window of the viewport's aspect, the shared
camera's 45° vertical field needs 69.15° at 640 × 480, 69.18° at 1024 × 768 and
67.05° at 1280 × 1024. The LIB Shell takes whole degrees, so the driver sends 69, 69
and 67, which draw the globe 0.27%, 0.34% and 0.09% larger than host transforms do,
about a pixel at each size.

A PGC-compatible board does the same with the PGC commands that the LIB Shell's
follow. Native frames set the 3D window each frame, then `MDIDEN`, `MDORG`, `MDROTZ`,
`VWIDEN`, `VWRPT` and `VWROTX`, and fill world-coordinate polygons with `POLY3`, with
`PRMFIL 1` selecting filled primitives, `DISTAN 3000` and `PROJCT` with the angle
above. The IBM manual gives `PROJCT` a one-byte angle and the PG-640A manual a
two-byte integer; the driver sends the two-byte form only to a board it identified as
a Matrox board.

### Host transforms

Press `S` to switch to host software transforms, and again to return to board
transforms. This path uses the LIB Shell's integer-degree rotations (its `ANGLE` type)
and the same camera. The CPU transforms, projects, clips, and culls bounded packets of
up to 64 quads (two latitude rows of at most 65 vertices) with the shared perspective
pipeline that TIGA, GDI, and QuickDraw use. Each packet's lower row becomes the next
packet's upper row, and a projection cache projects each vertex once, so every mesh
vertex is transformed and projected once per frame (561 points at key 1 rather than
2,048 quad corners). The packets need about 4.8 KB of bounded buffers (2.1 KB from the
shared traversal, 2.7 KB of driver points and projection cache), not a second mesh.

A LIB Shell board fills the screen-coordinate polygons through `scarwplygn`
(`SCARWPLYGN`) with the same LUT; native frames keep sending each quad's world
vertices. A PGC-compatible board fills them with `POLY` in a pixel window, whose y
axis counts up from the bottom of the screen. The OSD uses the same pixel window on a
PGC, with `MOVE` and `TEXT`. `TEXT` delimits its string with double quotes, so any in
the OSD are sent as single quotes.

### Back faces and CPU kernels

The LIB Shell *Command Reference* documents no depth buffer or back-face control, so
the host rejects back-facing polygons itself: a polygon is drawn when its normal
points toward the eye's position, seen from one of its vertices. Without an x87,
native mode decides most facings with an integer object-space test instead of emulated
floating point (99.7% at key 1, 98.1% at key 2 in the recorder). A proven error bound
covers the fixed-point rounding and the float test's own rounding; facings within it,
near the silhouette or at thin pole caps, fall back to the float test, so the
submitted polygons are exactly those of the float test. Its speed on real hardware has
not been measured. DOS builds use normalized huge pointers, `_halloc`/`_hfree`, long
mesh counts, and DOS timing.

Matrox and TIGA share `drv_cpu.c` to detect 8086-class, 286, 386, and 486-or-later
CPUs, and one selection in `drv.c` (`drv_soft3d_select()`) picks their host kernel at
startup. A usable x87 selects floating-point host transforms; the presence probe works
with 8087/287/387-compatible instructions but does not identify the exact model.
Without an x87, 386-or-later CPUs use the separate 386 integer kernel and older CPUs
the baseline integer code. `NO87=1` forces integer transforms. `/FPi` keeps runtime
emulation for other floating-point work, including mesh generation.

## LIB Shell boards

### Host interface

The LIB Shell runs on the board's TMS34010 graphics processor. The host reaches it
through a window at the board's segment; the board decodes 8 KB or more there
(Matrox's Windows 3.1 driver maps 12 KB, with a 4 KB window into video memory at
1000h), and the driver uses the first 1 KB. That kilobyte begins with the same
communication area as the IBM PGC; the LIB Shell's registers follow it:

| Offset | What it is |
| --- | --- |
| 318h, 31Ah (words) | the processor's host-interface address, low and high word |
| 31Ch (word) | the processor's memory at that address |
| 31Eh (word) | host-interface control; bit 15 halts the processor |
| 320h (word) | FIFO data: writes go to the command FIFO, reads come from the reply FIFO |
| 3A4h (byte) | status clear |
| 3B0h (byte) | ERROR register |
| processor address 0018_0000h | command FIFO count, in words |
| processor address 0018_0010h | reply FIFO count, in words |
| processor address 0018_0020h | status; bit 9 marks an unread error |

Matrox's library source gives the command and reply FIFOs 4,096 words each. Their
counts and the status word are read through the host interface, three times after
the address is set, keeping the last, as Matrox's DOS library does. A command is its
opcode word and parameter words, in the formats the *LIB Shell Command Reference*
gives (see [LIB Shell commands](#lib-shell-commands)); a FIXPT value is sent as
16.16, fraction word first, and vertex coordinates are converted from their IEEE bits
without floating-point arithmetic.

At startup the binding halts the processor briefly to check that two of its scratch
registers (CONVSP and CONVDP, at processor addresses C000_0130h and C000_0140h) keep
test patterns, as Matrox's `lsinit` does; if they do not, the driver looks for a
PGC-compatible board instead. Command words go into the FIFO back to back, as
Matrox's library (`IOPUTBUF.ASM`) and Windows driver send them, since the FIFO is the
board's own hardware. Each read through the host interface interrupts the board's
processor, so every wait (for FIFO room, a reply word or a flush) pauses between
polls by reading port 61h, as on a PGC, and reads the error register, since the shell
stops while it holds an unread error; errors it finds are kept for the next
`iogeterror()`. Matrox's `iogeterror()` first waits for the command FIFO to drain,
sending a no-op each time, so a shell stalled on two unread errors can hang it;
`src/mtx_ls.c` reads the error register without waiting. A shell that takes no word,
or sends no reply, for ten seconds is given up on, and the driver reports a
communication timeout.

### Commands and replies

The LIB Shell reports each error as an 8-bit value in its error register and waits
until that value is read before reporting the next, so a shell with unread errors
appears to hang. The driver therefore services the register while waiting for `LSINQ`
replies between bounded command packets, so a stalled shell cannot fill its FIFO. One
reply confirms a group of polygon fills, and one the six per-frame model/view
commands. The driver resends `v3mdorg` and `v3vwrpt` each frame, because the manual
does not say that `v3mdid` and `v3vwid` preserve the origin and reference point. A
fill color equal to the previous one is not resent; the driver forgets the color after
a clear, the OSD and any error. Diagnostics name the operation and error bits.

The driver uses the whole 4,096-word (8,192-byte) command FIFO of the PG Series 1 and
PG2 boards: a group is 145 fills, and in the recorder a key-1 frame needs 8 replies
instead of about 270. The *Command Reference* does not state the size, but Matrox's
library source does (`FIFO_SIZE` in `IOLIB.H`, and the limit its `ioputw()` checks
against), and Matrox's own Windows 3.1 driver for these boards (`PGX1_8P.DRV`)
measures free space as 1000h words minus the FIFO count when it sends bulk data.
`set MTXFIFO=256` gives four fills a group, at most 228 bytes in flight and 58 replies
a frame. A larger group means that more fills are drawn before a recoverable error is
reported; the frame is retried either way.

`ioflush()` discards unread replies, so the driver uses it only at startup and after
its last command, never between a command and its reply. At startup the driver first
discards errors and reply words left by a previous program, waiting for a short quiet
interval in case a stalled shell resumes, and prints a warning on stderr if it
discarded anything. A board that keeps replying past a word limit or the deadline is
abandoned. Reply polling reads the board before the clock, so ready words cost no
clock call. A ten-second deadline covers all the waiting of one reply; only forward
`clock()` steps count, so a backward step (DOS midnight) neither ends a wait early nor
restarts it. Short malformed replies are drained, while oversized replies or timeouts
abandon communication.

A recoverable error (opcode, parameter, memory or overflow) during a native geometry
packet retries the frame with host transforms once a valid error reply has been
drained; this recovers only if the 2D color and fill commands work. Communication
failures and errors in that shared drawing path cannot be fixed by changing the
transform mode.

### LIB Shell cleanup

Cleanup restores the palette, its LUT selection, the plane mask read with `LSINQ` 88
(a shell without that index keeps its mask) and the error-reporting policy while
communication still works, then turns the board's adapter emulation back on with
`LSEMULEN 1`. It sends no more board commands after communication is abandoned.

## PGC-compatible boards

### Communication area

A PGC-compatible board takes commands through a 1 KB communication area, which on
the IBM PGC is its 8088's own memory:

| Offset | What it is | Written by |
| --- | --- | --- |
| 000h–0FFh | command FIFO | host |
| 100h–1FFh | read-back FIFO | board |
| 200h–2FFh | error FIFO | board |
| 300h, 301h | command FIFO write and read pointers | host, board |
| 302h, 303h | read-back FIFO write and read pointers | board, host |
| 304h, 305h | error FIFO write and read pointers | board, host |
| 306h | cold restart flag | host sets, board clears |
| 307h | warm restart flag | host sets, board clears |
| 308h | error-reporting flag | host |
| 30Ch | IBM PGC: the display shown (1 emulator, 0 graphics) | board |
| 30Dh | IBM PGC: the firmware's note of it, once a switch is complete | board |
| 3F8h | board type (see [Board detection](#board-detection)) | board |
| 3FBh–3FEh | IBM PGC: self-test results A5 5A 55 AA | board |

A FIFO is empty when its pointers are equal and full when the write pointer is one
less than the read pointer (modulo 256). The driver switches the board to hexadecimal
commands with `CX`, sends each command in the form the IBM *Technical Reference*
gives (a Matrox board gets its own form where the PG-640A manual differs, as for
`PROJCT` and `LUTX`; see [PGC commands](#ibm-pgc-commands)), and keeps track of the
board's read pointer, so it waits only when the FIFO is full, and then until 16 bytes
are free. It keeps its own copy of each pointer the host owns rather than reading
them back. Coordinates are Reals, 16.16 with the integer word first; vertices are
converted from their IEEE bits without floating-point arithmetic.

### Finding the board

To find a board, `src/mtx_pgc.c` checks that the error-reporting flag, which the board
itself only reads, holds two test values. If the cold restart flag is 1, a restart is
still running its self-tests, and the driver waits up to 15 seconds for the board to
clear it. It then discards replies and errors left by a previous program (a board
whose read-back FIFO is full waits in the middle of a command), waits for the board's
command pointers to agree, and starts there. It sends `CX`, then `COLOR 5Ah` and
`FLAGRD 4`, which must read back 5Ah, then `COLOR A5h` and `FLAGRD 4`, which must read
back A5h; older replies are skipped, and none can pass both. A board that answers is
not restarted: the firmware acts on a restart flag at its next vertical interrupt, so
a restart landing among the commands that follow would garble them.

A board that does not answer within two seconds gets a warm restart: the driver
writes 1 to the warm restart flag, which, in the PG-640A manual's words, halts command
lists, DMA transfers and Self-test B and resets the FIFO pointers; the board clears
the flag when done. That matters on a PG-640A with its self-test switch on: the last
test of Self-test B exercises the FIFOs until the host writes this flag, so the board
answers no commands until then. The IBM manual lists the flag without describing it,
but the IBM ROM does the same: an interrupt handler that finds 307h set resets all
six FIFO pointers to 0, clears the flag and restarts its command loop. A board that
leaves the flag set for two seconds gets its old value back. The driver then asks
again, for ten seconds after an acknowledged restart and two otherwise. A board that
still does not answer gets a cold restart, which makes the ROM restart from its
power-up entry and clear both flags when initialization ends; that also frees a board
stuck in the middle of a command. After either restart, error reporting is enabled
again. A board that fails all of this is left with its error-reporting flag restored,
and the next address is tried. Memory that holds values but has no board behind it
takes about 16 seconds to give up on.

### Startup

The driver reads the displayed screen with `FLAGRD 5` and resets the board's flags
with `RESETF`. Both manuals say `RESETF` sets a solid area pattern, replace mode and a
solid line pattern, but AutoCAD's PGC driver still sends a solid `AREAPT` after it,
and other compatible boards may need it, so the driver sends `AREAPT` (16 rows of
FFFFh), `LINFUN 0` and `LINPAT FFFFh` too. The PG-640A's `RESETF` leaves Matrox's
`COLMOD` alone; mode 0, which another program may have left, draws pattern and
character-cell backgrounds in the `BCOLOR` color, which would put boxes behind the
OSD's text, so a Matrox board also gets `COLMOD 1` (transparent backgrounds, the
power-up default). The driver then saves the board's LUT with `LUTSAV`, finds the
screen size, shows graphics with `DISPLA 0` and enables error reporting.

### Accesses on fast machines

The communication area is the PGC processor's own memory, not dual-ported RAM. The
IBM *Technical Reference* and its processor-card logic diagrams show each host access
raising HOLD on the board's 8088 and holding the host's bus cycle with I/O CH RDY
until the 8088 lets go of its bus; the host's address and data then go onto the
board's local bus. While the host reads or writes the area, the board's processor is
stopped. A host that polls a FIFO pointer in a tight loop therefore slows the board
in proportion to how little time it spends between accesses. On a 4.77 MHz PC the
loop's own instructions leave the board most of the bus; a fast CPU can keep it
stopped almost continuously, so the command being waited for never finishes. Every
wait in `src/mtx_pgc.c` (for FIFO room, replies, a restart flag, a display switch or
the final drain) therefore pauses between polls by reading port 61h, which changes
nothing, 64 times. ISA I/O cycles take about a microsecond whatever the CPU speed, so
the board gets the bus for all but a few percent of the wait, and the timing no longer
depends on the CPU. The deadlines use `clock()`, not loop counts.

Accesses must also not follow each other too closely. After each one the board takes
a few hundred nanoseconds to give the bus back to its 8088, and its host logic judges
an access only by the 8088's hold acknowledge, so an access arriving within that time
can end without reaching the board's RAM: the write is lost, or the read returns what
is left on the PC's data bus, FFh or the value of the last port read. An XT never
makes accesses that close together; a 386 does. These findings come from
[PGCIMG](https://github.com/trguhq/pgcimg), which shows pictures on the same boards
and was tried on a 386 with an IBM PGC, a PG-640A and a PG-641; on that 386, about one
write to the IBM PGC in twelve was still lost at a spacing of 64 port reads. The
driver handles both, as PGCIMG does:

- **Spacing.** Port 61h is read twice before every access. If one access fails twelve
  times in a row, the count rises by a quarter, up to 16, and again every four more
  failures; after 256 writes with no further rise it goes back to 2, and waits twice as
  long before going back again if accesses then fail at once. `PGCWAIT` fixes the
  count instead.
- **Checked writes.** Every byte written must read back correctly twice, or it is
  written again, pausing longer each time. Once 2,048 writes in a row have stuck at
  the first try, one read-back after one port read is enough; the first failure brings
  back full checking. A board that never fails, such as a Matrox board, runs lightly
  checked almost all the time. Every byte testglobe sends is a command or a parameter
  the board interprets, so none is ever sent unchecked.
- **Careful reads.** Every byte read must read the same three times in a row. A byte
  that reads as FFh or as the last port value may be rubbish; it is believed only once
  it reads the same eight times, a pause apart. While the board is busy, failed reads
  can come in a long burst that returns the same rubbish however often a byte is
  read, so these reads count only while the error-reporting flag reads as the 1 the
  driver wrote, which no failed read returns. A command byte with such a value, or one
  that needed retrying, is checked again in the same way just before the board is told
  about it.
- **Pointers that cannot be right.** The board's command read pointer only moves
  forward, and never past what it was given, so any other value counts as no
  progress; believing it would let new commands overwrite ones the board has not run
  yet. The read-back write pointer may not claim more replies than were asked for, and
  error codes outside 1 to 11 are misreads, not errors. If a host read pointer is ever
  found just ahead of the board's write pointer, which to the board is a full FIFO, it
  steps back.
- **Replies in step.** `FLAGRD 4` reads the current color, so each frame's
  confirmation also checks that the answer matches the color the driver last set. A
  different answer means communication can no longer be trusted, and the program
  stops with a "reply out of step" message.

When the program ends after a PGC board had to repeat accesses, it prints a line on
stderr such as `PGC: 12 writes repeated, 3 reads rejected; spacing 2 port reads`. To
find the fastest spacing for a PC, try a few `PGCWAIT` values and compare. If retries
are many at every spacing, the bus timing is the cause: an 8 MHz ISA clock, wait
states for 8-bit memory cycles, or turning off "fast" bus options in the BIOS setup
may help. The board stretches every host cycle through I/O CH RDY, which some fast ISA
bus settings handle poorly.

### Synchronization and errors

A PGC reports numbered errors through its error FIFO, which the driver drains
whenever it waits; a board whose error FIFO is full stops taking commands. The driver
confirms a frame with `FLAGRD 4` once after its fills and once after the OSD, since
the board answers only after running every earlier command; after the fills, the
answer must be the fill color last set. Range (1), overflow (4) and area-fill (10)
errors in a native frame retry it with host transforms, as on a LIB Shell board;
other errors, errors in host-projected frames, and a board that takes no command or
sends no answer for ten seconds stop the program. An error message gives the manual's
number for the error. `MTXFIFO` does not affect PGC boards, whose transfer waits for
room in their 256-byte FIFO.

### PGC cleanup

Cleanup restores the LUT saved at startup (`LUTINT 255`) and the screen shown then
(`DISPLA`), and waits up to two seconds for the board to take them; an IBM PGC must
also show the switch in its display flags at 30Ch–30Dh within a second, and is asked
once more if not. It then returns the board to ASCII commands (`CA`) with its earlier
error-reporting flag, and leaves the firmware a sixth of a second to finish the
display switch before returning to DOS. If the board stopped answering while it
showed graphics, the PC's text may be hidden behind them, so cleanup sets the cold
restart flag: the board starts afresh on its text display, without switching the PC
off, and the program says so on stderr.

## What other drivers show

Other programs' drivers for these boards, and for boards like them, show how their
makers drove them. The [hardware notes](https://github.com/trguhq/pgcimg/blob/develop/hardware.md)
of [PGCIMG](https://github.com/trguhq/pgcimg), a picture viewer for the same boards,
record two sets, examined by disassembly: Matrox's Windows 3.1 display drivers for
the PG Series 1 boards, and AutoCAD Release 10's drivers for the PGC and boards like
it. This section summarizes them and what testglobe takes from them. What PGCIMG
found on real boards about bus timing is under
[Accesses on fast machines](#accesses-on-fast-machines).

### What testglobe takes from them

| Finding | Source | In testglobe |
| --- | --- | --- |
| The LIB Shell command FIFO holds 4,096 words | Matrox's C binding source and Windows driver | groups of 145 fills; `MTXFIFO` |
| FIFO words go to the board back to back | `IOPUTBUF.ASM` and the Windows driver | no spacing for LIB Shell command words |
| A LIB Shell board decodes 8 KB or more from its segment | the Windows driver and its README | the [memory exclusions](#memory-managers-and-shadowing) |
| One PGC driver gives the IBM PGC, HP 82960 and Matrox PG-640 the same bytes | AutoCAD's `DSPGC.DRV` | IBM's command forms for every board that is not Matrox's |
| A solid area pattern follows `RESETF` | `DSPGC.DRV` | `AREAPT`, `LINFUN` and `LINPAT` (and Matrox's `COLMOD`) after `RESETF` |
| A 4-byte coordinate is an integer word, then a fraction word | `DSPGC.DRV`, checked on IBM's firmware | how Reals are sent |
| Some boards have plain memory at C6000h | Verticom's M-series | the search notice, and Escape ends the search |
| The compatible boards' drivers send 2D commands only | AutoCAD's drivers | a known limitation (see [Other boards](#other-boards-and-testglobe)) |

### Matrox's Windows 3.1 drivers

Matrox's PG-Series Windows 3.1 display drivers (No. 1434-100, rev 1.00, January 1993:
`PGX1_8P.DRV` for 8-bit boards, `PGX1_4P.DRV` for 4-bit ones) are built on Microsoft's
Video Seven sample driver. PGCIMG's notes describe the 8-bit driver; testglobe's own
disassembly of both, tracing every word they hand to the command FIFO, adds the
commands below to the shorter list in those notes and corrects how they read the FIFO
count.

- **Commands.** Both drivers send the same 42 LIB Shell commands, every one of them
  in the *Command Reference* and marked "Windows" under
  [LIB Shell commands](#lib-shell-commands):
  - drawing state: `KRHWSFCOL`, `KRHWSBCOL`, `KRHWSTDEF`, `KRHWSBOP`, `KRHWSCLIPR`,
    `KRHWSILS` (line style), `SCOLSW` (line width), `SCOLSMODE`, `KRHWSCLR` and
    `KRIOSSMODE` (byte and bit swapping of raster data);
  - lines and areas: `SCOLMVTO`, `SCOLLNTO`, `SCOLPLINE`, `SCARRECT` and `KRHWRCLR`,
    with area patterns from `LSDAPAT`, `LSSAFAPAT` and `LSSWLAPAT` (Windows brushes);
  - images and copies: `LSWRRST`, `KRHWCPSS`, the bit-map commands `LSCBM`, `LSSBM`,
    `LSFBM`, `LSCPBMMS` and `LSRBM`, and `LSCPBMZM`, a zoomed copy, for stretching;
  - text: `LSDFONT`, `LSSFONT`, and `SCTXSTRING` once for each character;
  - the cursor: `LSDGC`, `LSSGC`, `KRGCSDA`, `KRGCEN`, `KRGCDI` and `KRGCFR`;
  - colors: `LSLUTMD`;
  - the shell: `LSINQSYS`; `LSINQ` 79, 80, 81 and 83 (the current area pattern, bit
    map, font and wide-line pattern, which the driver then sets to −1); `LSINQMEM`;
    `LSEMULEN`; `LSNOOP`; and `KRHWSDIRECT` for the frame-buffer window below.
- **How commands are sent.** One routine writes a single word once the FIFO is not
  full; others write a word, or a block of up to 64 words with `REP MOVSW`, against
  their own count of free words. Most commands are templates in the driver's data
  segment: the code fills in their parameters and sends the block. Text is built in a
  buffer, one `SCTXSTRING` of x, y, 1 and the character for each character. The
  cursor's definition is a stored list of 154 words: `KRGCDI`, `KRGCSDA` with its 11
  attribute words, `KRIOSSMODE 3`, `LSDGC` defining cursor 1 as a 32 × 32 shape of two
  planes (filled in at run time), `LSSGC 1` and `KRGCEN`.
- **The cursor moves without a command.** The driver waits for bit 7 of the word at
  3A4h to clear, then writes the cursor's x to 3A8h and its y to 3AAh (see the table
  below).
- **The window.** The driver maps 12 KB from the board's segment. It finds the board
  by trying C600h, then every 1 KB up to D000h, checking that the host interface's
  address register steps after a read, and its README tells users to keep memory
  managers off everything below C800h.
- **The command FIFO** is mapped over 64 words, 320h–39Fh. The driver writes up to 64
  words at a time with `REP MOVSW` (Matrox's DOS library writes 56) and keeps its own
  count of free words. Only when that runs out does it read the FIFO count, through
  the host interface at processor address 0018_0000h, three times, keeping the last,
  as Matrox's DOS library does. For bulk transfers it takes 1000h words minus that
  count as the free space.
- **Color pictures go straight into the frame buffer**, not through the FIFO. The
  *Command Reference* describes this window under `KRHWSDIRECT` but leaves its
  registers to a board manual. The driver sends `KRHWSDIRECT 10h` (8 bits a pixel,
  planes 0 to 7) and `LSNOOP`, waits for the FIFO to empty and keeps the cursor
  disabled or frozen. For each row y it writes y × 8 to PAGE, since a row is 2,048
  bytes on these boards, and writes the row's pixels at 1000h + x.

The drivers use these parts of the board's window beyond the LIB Shell's registers
(see [Host interface](#host-interface)):

| Offset | What it is |
| --- | --- |
| 3A4h (word) | bit 7 set while the board takes a new cursor position |
| 3A8h, 3AAh (words) | the cursor's x and y |
| 3ACh (word) | PAGE: where the video memory window starts in the frame buffer, in 256-byte units |
| 3AEh (byte) | MODE: bit 6 clear enables the video memory window |
| 1000h–1FFFh | the 4 KB video memory window |

testglobe takes the FIFO size and sends words back to back, and reads FIFO counts
three times and keeps the last, as both Matrox programs do. It does not use the
frame-buffer window, which helps only to write pixels; the globe is filled by the
board.

### AutoCAD Release 10

AutoCAD Release 10 (Autodesk, 1989) came with display drivers for four boards like
the PGC. None of them reads anything back from its board except to find it or to
wait for it: no replies, errors, pixels or colors. None looks for an option ROM or
calls the BIOS to reach the board.

| Driver | Boards | Where the PC reaches the board | How a command is handed over | Commands |
| --- | --- | --- | --- | --- |
| `DSPGC.DRV` | IBM PGC, HP 82960, Matrox PG-640 | C6000h, 1 KB; no I/O ports | IBM's command FIFO, with pointers at 300h and 301h | IBM hex mode |
| `DS1024.DRV` | VMI Image Manager 1024 | C6000h or C6400h, 1 KB; no I/O ports | always written at offset 0, with a count at 331h | IBM hex mode with 2-byte coordinates, plus VMI's own |
| `DSVRTH.DRV` | Verticom H16, H256 | C6000h, 4 KB; no I/O ports | written at offset 0; a busy bit at FB0h, a request bit at FBFh | Verticom's own |
| `DSVERT.DRV` | Verticom M16, M256 | BC000h, and CGA ports 3D8h and 3DAh | written at BC000h; a busy bit in 3DAh, a request bit in 3D8h | Verticom's own |

#### IBM PGC, HP 82960 and Matrox PG-640 (`DSPGC.DRV`)

One driver serves all three boards, and nothing in it tells them apart: each gets the
same bytes. So the HP 82960 and the PG-640 take IBM's hex commands through the same
communication area.

- **The communication area is C600:0000, always.** The driver neither searches for it
  nor checks that a board is there. It uses only the command FIFO (0–FFh) and its two
  pointers, never the read-back or error FIFOs, and writes nothing else in the area.
- **Sending.** The free space is (read − write) mod 256, or 256 when they are equal.
  The driver waits until it is greater than the command's length, so a whole command
  goes in at once and one byte always stays empty, copies the command in (in two
  pieces if it wraps), then writes the new write pointer. testglobe keeps the same
  empty byte, but also gives the board long commands in pieces, as PGCIMG does on real
  boards.
- **Start.** `CX` in ASCII switches the board to hex mode. Then come `RESETF`, `LUT`
  for all 256 entries, `CLEARS`, the screen's areas (`VWPORT`, `AREAPT`, `FLOOD`),
  `WINDOW 0 639 0 479` and `DISPLA 0`. Its exit, presumably, is `CLEARS 0` and
  `DISPLA 1`.
- **Coordinates.** `WINDOW 0 639 0 479` makes one unit one pixel, with y up from the
  bottom of the screen. The board's power-up window puts 0,0 at the middle of the
  screen instead (−320 to 319 by −240 to 239); testglobe sets its own window before
  drawing anything. A 4-byte coordinate is a 16-bit integer, then a 16-bit fraction,
  each low byte first: `64 00 00 00` is 100, `00 00 64 00` is 0.0015. PGCIMG checked
  both on IBM's firmware, and testglobe sends Reals this way.
- **Colors.** AutoCAD's 256 colors are loaded with IBM's `LUT` at 4 bits a primary on
  all three boards, the PG-640 included.

Every command the driver sends, all in hex mode except the first (they are marked
"AutoCAD PGC" under [Command reference](#command-reference)):

| Opcode | Name | Parameters | Purpose |
| --- | --- | --- | --- |
| `43 58 20` | `CX` (ASCII) | – | switch to hex mode, at the start |
| 04 | `RESETF` | – | at the start |
| 06 | `COLOR` | color (1 byte) | the drawing color |
| 07 | `FLOOD` | color (1 byte) | fill the current viewport: clearing the drawing area, menu or status line |
| 08 | `POINT` | – | one pixel at the current point, with `LINFUN 1` |
| 0F | `CLEARS` | color (1 byte) | clear the screen |
| 10 | `MOVE` | x, y (4 bytes each) | set the current point |
| 28 | `DRAW` | x, y (4 bytes each) | line from the current point |
| 35 | `RECTR` | width, height (4 bytes each) | filled box from the current point (with `PRMFIL 1`): the menu highlight, drawn with `LINFUN 1` |
| 80 | `TEXT` | a string in `"` quotes | menu and status text, 8 pixels a character; a `"` in the text goes as `80 27 22 27`, in `'` quotes |
| B2 | `VWPORT` | x1, x2, y1, y2 (2 bytes each) | select the drawing area, the menu, the status line or the whole screen |
| B3 | `WINDOW` | x1, x2, y1, y2 (4 bytes each) | 0 639 0 479, once |
| D0 | `DISPLA` | 0 or 1 (1 byte) | 0 shows the graphics, 1 the CGA emulator (AutoCAD's text screen) |
| E7 | `AREAPT` | 32 bytes | the fill pattern, always solid (all FFh) |
| E9 | `PRMFIL` | 0 or 1 (1 byte) | 1 around `RECTR`, then 0 |
| EA | `LINPAT` | pattern (2 bytes) | FFFFh solid; CCCCh or 3333h for highlighted (dashed) lines |
| EB | `LINFUN` | 0 or 1 (1 byte) | 0 for drawing; 1 (complement) for rubber-band lines, cursor pixels and the menu highlight, which drawing again erases |
| EE | `LUT` | index, red, green, blue (1 byte each; 0–15) | AutoCAD's 256 colors |

#### VMI Image Manager 1024 (`DS1024.DRV`)

The Image Manager takes IBM's hex commands at C6000h, but they reach it another way,
and it has commands and screen sizes of its own.

- **Finding the board.** The driver writes 0Ah to C600:03DBh and reads it back, then
  does the same with A0h; if either fails, it tries C640:03DBh. It then reads a type
  byte at 3FAh: 02h is the 1024 × 800 mode, 06h the 640 × 480 mode. Anything else, or
  no RAM at either address, gives "VMI IMAGE MANAGER not present".
- **Start.** It writes FFh to 307h, IBM's warm restart flag, and waits for the board
  to set it back to 0. It then writes 01h to 330h, whose purpose is unknown; it is
  probably what makes the board take commands as described next.
- **Sending.** The driver never writes a write pointer. It reads the byte at 331h,
  the number of bytes still waiting, takes FFh minus that as the free space, and
  writes as much of the command as fits at offset 0, then the next piece at offset 0
  again. Offsets 0–FEh seem to be the input of a 255-byte queue. IBM's pointers are
  still there: before moving the hardware cursor, the driver waits until 300h and
  301h are equal.
- **Numbers are 2 bytes**, low byte first, even for `MOVE`, `DRAW`, `RECT`, `RECTR`,
  `POLY` and `WINDOW`, where the IBM PGC takes 4. Something in the start sequence may
  select that (`E4 01` or `4E`, perhaps).
- **Screens and colors.** With one screen, `DISPLA 1` shows AutoCAD's text screen (the
  board's CGA emulation) and `DISPLA 0` the graphics. 256 colors come from 8 bits a
  primary, loaded with `E6`, Matrox's `LUTX`.

The start sequence is `CX`, `RESETF`, `CLEARS 0`, 256 × `E6`, `E4 01`, `4E`, `TSIZE`,
`B4 2`, `CLEARS` with the background color, the screen's areas, then `DISPLA 0`.
Besides IBM's commands with 2-byte numbers (`WAIT`, `COLOR`, `FLOOD`, `POINT`,
`CLEARS`, `MOVE`, `DRAW`, `POLY`, `RECT`, `RECTR`, `TSIZE`, `VWPORT`, `WINDOW`,
`DISPLA`, `AREAPT`, `PRMFIL`, `LINPAT`, `LINFUN`) and `LUTX`, all marked "AutoCAD
VMI" under [Command reference](#command-reference), the driver sends VMI's own. Three
of their opcodes are Matrox's too: E2 has the form of Matrox's `XHAIR`, while 88 and
E4 are Matrox's `TSTYLE` and `SBLINK`, with other parameters:

| Opcode | Parameters | Purpose |
| --- | --- | --- |
| 1D | x, y (2 bytes each) | move the hardware cursor (crosshairs) |
| 4E | width, height (2 bytes each), then 08h and 01h | at the start, with 1024 × 800 or 640 × 480; perhaps the screen format, at 8 bits a pixel |
| 6C | 0 or 1 (1 byte) | 1 on entering the drawing area, 0 on leaving it, after the cursor is turned off; unknown |
| 88 | n (1 byte, at most 85), then n characters | text at the current point, in the current color; `"` is turned into `'` first |
| B4 | n (always 2), then x1, x2, y1, y2 (2 bytes each) | defines window n: the drawing area, and an area around the cursor for AutoCAD's hardware zoom |
| E2 | 0; or 1, then width, height (2 bytes each) | the hardware cursor: off, or crosshairs spanning the screen |
| E4 | 1 (1 byte) | at the start; unknown |

#### Verticom H-series and M-series (`DSVRTH.DRV`, `DSVERT.DRV`)

Verticom's boards are not PGCs at this level, although the H-series sits at C6000h
too: they have no FIFOs, a handshake of their own and their own commands. Both series
take the same commands, with 2-byte numbers and coordinates in pixels from the bottom
left, one command at a time, and the drivers have no timeouts and do not look for the
board.

| Series | Where | What it is |
| --- | --- | --- |
| H16, H256 (1024 × 768) | C6000h–C6EFFh | the command buffer, written only from offset 0, up to 3,840 bytes |
| | C6FB0h, bit 4 | the board's busy/acknowledge flag |
| | C6FBFh, bit 6 | "command ready", from the PC |
| M16, M256 (640 × 480) | BC000h | the command mailbox, up to 192 bytes; on a real CGA a mirror of B8000h |
| | port 3DAh, bit 4 (CGA status) | the board's busy/acknowledge flag |
| | port 3D8h, bit 6 (CGA mode control) | "command ready", from the PC, keeping the CGA mode's other bits |

To send a command, the driver waits until the busy bit is 0, copies the command in,
sets "command ready", waits until the busy bit is 1 and clears "command ready".
PGCIMG's notes list every Verticom command the drivers send.

### Other boards and testglobe

What these drivers mean for boards testglobe has not been tried on:

- **HP 82960 and Matrox PG-640.** AutoCAD gives both IBM's commands through IBM's
  FIFO, so testglobe should find them. A PG-640 (type 1) that answers `FLAGRD 30`
  gets Matrox's command forms, otherwise IBM's. An HP 82960 that leaves IBM's
  self-test results is driven as an IBM PGC; otherwise it is named
  `PGC-compatible`, gets IBM's forms and is asked for its viewport (a board without
  flag 21 keeps 640 × 480).
- **VMI Image Manager 1024.** testglobe drives it like any PGC-compatible board:
  through IBM's FIFO, with 330h left alone, 4-byte coordinates and IBM's 4-bit `LUT`.
  It does not use the type byte at 3FAh. (PGCIMG 0.1.20 uses that byte for the screen
  size and gives the board `LUTX` colors, but sends no 4-byte coordinates, so the
  2-byte question does not arise for it.) Whether the board takes commands through
  IBM's FIFO, and takes 4-byte coordinates there, is unknown; if not, testglobe does
  not find it or draws wrongly.
- **Verticom H-series and M-series.** Not PGC-compatible: testglobe finds no board.
  The PGC test's bytes land harmlessly in the H-series' command buffer, since the
  board acts only when bit 6 of FBFh is set, which testglobe never touches, or in the
  M-series' RAM at C6000h, which plays no part in its interface. Either way the memory
  keeps what is written, so the search takes about 16 seconds an address, with the
  notice after two seconds; Escape ends it.
- **The 3D commands.** testglobe's board transforms use `PROJCT`, `DISTAN`, `CLIPH`,
  `CLIPY`, `MDORG`, `MDROTZ`, `VWRPT`, `VWROTX` and `POLY3`, which the IBM and PG-640A
  manuals document, but none of AutoCAD's drivers sends them, so other compatible
  boards may not have them. Such a board reports error 6 (opcode not recognized),
  which stops the program at startup.

## Command reference

These tables list every command in IBM's *Professional Graphics Controller Technical
Reference* (1984), what Matrox's *PG-640A User's Manual* (1987) adds to it or changes,
and every command in Matrox's *LIB Shell Command Reference Manual* (No. 10131-MF-00,
revision 7, 1989). They were transcribed from scans of the manuals. The IBM PGC's
opcodes were also checked against the command table in IBM's firmware ROM, which
matches all of them, and the commands testglobe sends against its own encoders. The
other parameters, and the PG-640A's and LIB Shell's opcodes, rest on the manuals
alone; the notes under each table list the readings that are uncertain. The full
descriptions of each command are in the manuals.

### Conventions

The command tables have the same columns: the opcode in hexadecimal, the command's
name, its parameters in the order sent, its purpose, and which known programs send it.
The PG-640A's changes to IBM's commands give the difference instead of the purpose.

- **PGC-compatible boards.** In hex mode a command is its opcode byte, then its
  parameters. A parameter of 2 bytes is an integer, low byte first. One of 4 bytes is
  a Real: a signed 16.16 fixed-point value sent as its integer word, then its fraction
  word, each low byte first (−12.5 is `F3 FF 00 80`, 100 is `64 00 00 00`). A string is
  sent between quote bytes, 22h (`"`) or 27h (`'`), with no length. Replies go into the
  read-back FIFO, binary in hex mode and decimal text in ASCII mode.
- **LIB Shell boards.** Every value is a 16-bit word: the opcode word, then the
  parameter words. A short, ANGLE (degrees) or BOOL is 1 word; a long is 2 words, low
  word first; a FIXPT is a 16.16 value sent as 2 words, fraction word first (3.142 is
  `245A 0003`). A string is a count, then one word per character. A screen point is
  x, y (1 word each), a 2D world point two FIXPT and a 3D world point three. Colors
  (LUT values) are red, green, blue, 1 word each, of which an 8-bit DAC uses the low 8
  bits. Packed pixels hold 2 pixels a word at 8 bits a pixel or 4 at 4 bits, first
  pixel in the low bits; run-length words hold the color index in the low byte and the
  run length in the high byte. Where the C binding passes a pointer, the words it
  points to are sent inline, usually after a count. A reply is words in the reply
  FIFO; the manual does not give the order of 2-word replies, and the tables assume
  low word first.
- **Used by.** "AutoCAD PGC" is AutoCAD Release 10's `DSPGC.DRV` (IBM PGC, HP 82960,
  Matrox PG-640); "AutoCAD VMI" is its `DS1024.DRV` for the VMI Image Manager 1024,
  which sends 2-byte numbers where IBM's commands take 4 (see
  [AutoCAD Release 10](#autocad-release-10)); "Windows" is Matrox's Windows 3.1
  drivers for the PG Series 1 boards, whose 8-bit and 4-bit versions send the same
  commands (see [Matrox's Windows 3.1 drivers](#matroxs-windows-31-drivers));
  "testglobe" is this driver. "–" means none of them.

### IBM PGC commands

The 79 commands of IBM's manual, and two more in its ROM:

| Opcode | Name | Parameters | Purpose | Used by |
| --- | --- | --- | --- | --- |
| 04 | `RESETF` | – | reset all flags to their defaults | AutoCAD PGC, AutoCAD VMI, testglobe |
| 05 | `WAIT` | frames (2 bytes) | pause execution for a number of 1/60 s frames | AutoCAD VMI |
| 06 | `COLOR` | value (1 byte) | set the current drawing color | AutoCAD PGC, AutoCAD VMI, testglobe |
| 07 | `FLOOD` | color (1 byte) | fill the viewport with a color, subject to `MASK` | AutoCAD PGC, AutoCAD VMI |
| 08 | `POINT` | – | set the pixel at the 2D current point to the current color | AutoCAD PGC, AutoCAD VMI |
| 09 | `POINT3` | – | set the pixel at the 3D current point to the current color | – |
| 0F | `CLEARS` | color (1 byte) | clear the whole screen to a color, ignoring the mask | AutoCAD PGC, AutoCAD VMI, testglobe |
| 10 | `MOVE` | x, y (4 bytes each) | set the 2D current point | AutoCAD PGC, AutoCAD VMI, testglobe |
| 11 | `MOVER` | dx, dy (4 bytes each) | move the 2D current point by a relative offset | – |
| 12 | `MOVE3` | x, y, z (4 bytes each) | set the 3D current point | – |
| 13 | `MOVER3` | dx, dy, dz (4 bytes each) | move the 3D current point by a relative offset | – |
| 28 | `DRAW` | x, y (4 bytes each) | draw a 2D line to an absolute point | AutoCAD PGC, AutoCAD VMI |
| 29 | `DRAWR` | dx, dy (4 bytes each) | draw a 2D line by a relative offset | – |
| 2A | `DRAW3` | x, y, z (4 bytes each) | draw a 3D line to an absolute point | – |
| 2B | `DRAWR3` | dx, dy, dz (4 bytes each) | draw a 3D line by a relative offset | – |
| 30 | `POLY` | npts (1 byte), then npts × x, y (4 bytes each) | 2D polygon through absolute points, filled with `PRMFIL 1` | AutoCAD VMI, testglobe |
| 31 | `POLYR` | npts (1 byte), then npts × dx, dy (4 bytes each) | 2D polygon with vertices offset from the current point | – |
| 32 | `POLY3` | npts (1 byte), then npts × x, y, z (4 bytes each) | 3D polygon through absolute points, filled with `PRMFIL 1` | testglobe |
| 33 | `POLYR3` | npts (1 byte), then npts × dx, dy, dz (4 bytes each) | 3D polygon with vertices offset from the current point | – |
| 34 | `RECT` | x, y (4 bytes each) | rectangle from the current point to an opposite corner | AutoCAD VMI |
| 35 | `RECTR` | dx, dy (4 bytes each) | rectangle with opposite corner offset from the current point | AutoCAD PGC, AutoCAD VMI |
| 38 | `CIRCLE` | radius (4 bytes) | circle centered on the 2D current point | – |
| 39 | `ELIPSE` | xradius, yradius (4 bytes each) | ellipse centered on the 2D current point | – |
| 3C | `ARC` | radius (4 bytes), deg0, deg1 (2 bytes each) | circular arc around the current point, angles in degrees | – |
| 3D | `SECTOR` | radius (4 bytes), deg0, deg1 (2 bytes each) | pie-shaped sector around the current point | – |
| 43 41 20 | `CA` (ASCII) | – | switch to ASCII communication mode; the ROM's command table also gives it the 1-byte opcode D2 | testglobe |
| 43 58 20 | `CX` (ASCII) | – | switch to hexadecimal communication mode; the ROM's command table also gives it the 1-byte opcode D1 | AutoCAD PGC, AutoCAD VMI, testglobe |
| 4F | `BUFFER` | not documented | in the ROM's command table (short form `BU`), not in the manual | – |
| 50 | `LUTRD` | index (1 byte) | read back one LUT entry (red, green, blue) | – |
| 51 | `FLAGRD` | flag (1 byte) | read back the value of a flag (1–25) | testglobe |
| 52 | `MATXRD` | matrix (1 byte) | read back the modeling (1) or viewing (2) matrix | – |
| 5F | `SCAN` | not documented | in the ROM's command table, not in the manual | – |
| 70 | `CLBEG` | clist (1 byte) | begin defining a command list | – |
| 71 | `CLEND` | – | end the command-list definition | – |
| 72 | `CLRUN` | clist (1 byte) | execute a command list once | – |
| 73 | `CLOOP` | clist (1 byte), count (2 bytes) | execute a command list count times | – |
| 74 | `CLDEL` | clist (1 byte) | delete a command list and reclaim its memory | – |
| 75 | `CLRD` | clist (1 byte) | read back a command list (byte count, then bytes) | – |
| 80 | `TEXT` | a string in `"` or `'` quotes | draw a string in the hardware font at the current point | AutoCAD PGC, testglobe |
| 81 | `TSIZE` | size (4 bytes) | set the text size (virtual x distance per character) | AutoCAD VMI, testglobe |
| 82 | `TANGLE` | deg (2 bytes) | set the text drawing angle | – |
| 83 | `TEXTP` | a string in `"` or `'` quotes | draw a string in the user-programmed font | – |
| 84 | `TDEFIN` | N, x, y (1 byte each), then y lines × ⌈x/8⌉ bytes | define a character bitmap for the programmable font | – |
| 85 | `TJUST` | horiz, vert (1 byte each) | set text justification about the current point (1–3 each) | testglobe |
| 90 | `MDIDEN` | – | reset the modeling matrix to identity | testglobe |
| 91 | `MDORG` | ox, oy, oz (4 bytes each) | set the origin for modeling scale and rotation | testglobe |
| 92 | `MDSCAL` | sx, sy, sz (4 bytes each) | set the modeling scale factors | – |
| 93 | `MDROTX` | deg (2 bytes) | modeling rotation about the x axis | – |
| 94 | `MDROTY` | deg (2 bytes) | modeling rotation about the y axis | – |
| 95 | `MDROTZ` | deg (2 bytes) | modeling rotation about the z axis | testglobe |
| 96 | `MDTRAN` | tx, ty, tz (4 bytes each) | set the modeling translation | – |
| 97 | `MDMATX` | array: m11 … m44 (16 × 4 bytes, row by row) | load the 4×4 modeling matrix directly | – |
| A0 | `VWIDEN` | – | reset the viewing matrix to identity | testglobe |
| A1 | `VWRPT` | x, y, z (4 bytes each) | set the viewing reference point (the point looked at) | testglobe |
| A3 | `VWROTX` | deg (2 bytes) | viewing rotation about the x axis | testglobe |
| A4 | `VWROTY` | deg (2 bytes) | viewing rotation about the y axis | – |
| A5 | `VWROTZ` | deg (2 bytes) | viewing rotation about the z axis | – |
| A7 | `VWMATX` | array: m11 … m44 (16 × 4 bytes, row by row) | load the 4×4 viewing matrix directly | – |
| A8 | `DISTH` | dist (4 bytes) | set the hither clip plane distance | – |
| A9 | `DISTY` | dist (4 bytes) | set the yon clip plane distance | – |
| AA | `CLIPH` | flag (1 byte) | enable (odd) or disable (even) hither clipping | testglobe |
| AB | `CLIPY` | flag (1 byte) | enable (odd) or disable (even) yon clipping | testglobe |
| AF | `CONVRT` | – | convert the 3D current point to the 2D current point | – |
| B0 | `PROJCT` | angle (1 byte) | set projection: 0 orthographic, else perspective view angle | testglobe |
| B1 | `DISTAN` | dist (4 bytes) | set the eye distance to the viewing reference point | testglobe |
| B2 | `VWPORT` | x1, x2, y1, y2 (2 bytes each) | set the screen viewport in pixels | AutoCAD PGC, AutoCAD VMI, testglobe |
| B3 | `WINDOW` | x1, x2, y1, y2 (4 bytes each) | set the 2D window mapped onto the viewport | AutoCAD PGC, AutoCAD VMI, testglobe |
| C0 | `AREA` | – | fill the region around the current point with the current color | – |
| C1 | `AREABC` | bcolor (1 byte) | fill the region around the current point up to a boundary color | – |
| D0 | `DISPLA` | flag (1 byte) | show the graphics screen (0) or the emulator screen (1) | AutoCAD PGC, AutoCAD VMI, testglobe |
| D8 | `IMAGER` | line, x1, x2 (2 bytes each) | read a line of pixels (returned run-length encoded) | – |
| D9 | `IMAGEW` | line, x1, x2 (2 bytes each), then run-length data | write a line of pixels from run-length encoded data | – |
| E7 | `AREAPT` | pattern: p0 … p15 (2 bytes each) | set the area fill pattern (16 rows of 16 bits) | AutoCAD PGC, AutoCAD VMI, testglobe |
| E8 | `MASK` | planemask (1 byte) | set the bit-plane read/write mask | – |
| E9 | `PRMFIL` | flag (1 byte) | set primitive fill: 0 outline, 1 filled, 2 fast fill | AutoCAD PGC, AutoCAD VMI, testglobe |
| EA | `LINPAT` | pattern (2 bytes) | set the 16-bit line pattern | AutoCAD PGC, AutoCAD VMI, testglobe |
| EB | `LINFUN` | function (1 byte) | set the drawing function: 0 replace, 1 complement | AutoCAD PGC, AutoCAD VMI, testglobe |
| EC | `LUTINT` | state (1 byte) | load a preset LUT (states 0–5, 255 = saved copy) | testglobe |
| ED | `LUTSAV` | – | save all 256 LUT entries to the LUT storage area | testglobe |
| EE | `LUT` | index, r, g, b (1 byte each) | set one LUT entry's red, green, blue (0–15 each) | AutoCAD PGC, testglobe |
| EF | `FILMSK` | mask (1 byte) | set the 8-bit area fill mask | – |

Notes:

- **ASCII and hex forms.** Every command has an ASCII long form, an ASCII short form
  and the hex form above. A few differ in their data as well: `TDEFIN`'s bitmap is x × y
  separate 0/1 values in ASCII and ⌈x/8⌉ bytes a line in hex; `IMAGEW`'s pixels are
  one value each in ASCII and run-length packets in hex (a count byte 0–127, N − 1,
  then 1 color byte; or 128–255, N − 1 + 128, then N color bytes), and `IMAGER`'s
  reply is packed the same way. `FLAGRD`, `LUTRD` (3 bytes), `MATXRD` (64 bytes) and
  `CLRD` (a byte count word, then the list) reply in binary in hex mode.
- **The manual against the ROM.** The manual contradicts itself in places, and the
  ROM's command table decides: `DRAW`, `DRAWR`, `DRAW3` and `DRAWR3` are 28–2B as
  their pages say (the examples and the index say 20–23); `MASK` is E8 (the index says
  EB, which is `LINFUN`); `VWIDEN` is A0. AutoCAD's `DSPGC.DRV` also sends 28 for
  `DRAW`.
- **Undocumented entries.** The ROM's command table also has `BUFFER` (4F, short form
  `BU`) and `SCAN` (5F), whose parameters are unknown, and the 1-byte opcodes D1 and
  D2 for `CX` and `CA`, which the PG-640A manual documents.
- **Readings inferred from examples.** `TJUST` takes two 1-byte values, from its
  example and the flag table; `TDEFIN`'s N, x and y are 1 byte each, and its bitmap
  starts with the bottom line, leftmost pixel in bit x − 1, from its hex example.
  `CLRUN`'s page allows command lists 0–15, the other command-list pages 0–255.

### PG-640A commands

The PG-640A manual has a page for each of IBM's 79 commands, 40 more, and 8 that
differ from IBM's. Its command pages and opcode chart are a poor scan that often reads
a 5 as a 6, B, 0 or S; the opcodes below follow IBM's where they share them, and the
chart's order elsewhere.

#### Commands not on the IBM PGC

| Opcode | Name | Parameters | Purpose | Used by |
| --- | --- | --- | --- | --- |
| 01 | `NOOP` | – | do nothing; placeholder byte when patching command lists | – |
| 53 | `LUTXRD` | index (1 byte) | read back a LUT entry's 8-bit red, green, blue (3 bytes) | – |
| 64 | `RDEFIN` | font, height, width, size, start_char (1 byte each), then array (bitmap rows, bits left-justified) | define a whole user raster font (1–15), cells up to 16 × 16 | – |
| 65 | `RFONT` | font, h_aspect, w_aspect (1 byte each) | select user raster font 0–15, single or double height/width | – |
| 78 | `CLMOD` | clist (1 byte), offset, nbytes (2 bytes each), then nbytes × byte (1 byte each) | overwrite bytes inside a stored command list | – |
| 88 | `TSTYLE` | flag (1 byte: 0 or 1) | text style: 0 fat (default), 1 thin and rotatable | – |
| 89 | `GTDEF` | ch, n, width (1 byte each), then n × vector (1 byte each) | define a user-font vector character (pen, length, direction per byte) | – |
| 8A | `TCHROT` | angle (2 bytes) | rotate individual characters of style 1 text | – |
| 8B | `TASPCT` | ratio (4 bytes) | set character height-to-width ratio (default 1.5) | – |
| 8C | `TEXTC` | count (2 bytes), then count × char (1 byte each) | draw a counted string in the standard font (hex mode only) | – |
| 8D | `TEXTPC` | count (2 bytes), then count × char (1 byte each) | draw a counted string in the user font (hex mode only) | – |
| C8 | `BLINK` | index, red, green, blue, ontime, offtime (1 byte each) | blink a LUT index to a 4-bit RGB color, times in 1/60 s | – |
| C9 | `LUTSTO` | flag (1 byte: 0 or 1) | save the LUT to storage area 0 or 1 | – |
| CA | `COLMOD` | mode (1 byte: 0 or 1) | 0: pattern and text-cell backgrounds in `BCOLOR`'s color; 1: transparent (default) | testglobe |
| CB | `BCOLOR` | index (1 byte) | set the background color index used when `COLMOD` is 0 | – |
| D3 | `TWPOS` | x0, x1, y0, y1, e0, e1 (2 bytes each) | map an emulator text region onto the graphics screen | – |
| D4 | `TWVIS` | flag (1 byte: 0 or 1) | show (1) or hide (0) the emulator text window | – |
| D5 | `TWCOL` | r, g, b (1 byte each) | set the text window foreground color (8-bit RGB) | – |
| DA | `RASTOP` | oper, srcdir, destdir (1 byte each), then x0, x1, y0, y1, x'0, y'0 (2 bytes each) | copy a screen rectangle with copy, OR, AND or XOR | – |
| DB | `RASTRD` | dir (1 byte), then x0, x1, y0, y1 (2 bytes each) | DMA a screen rectangle to host memory | – |
| DC | `RASTWR` | oper, dir (1 byte each), then x0, x1, y0, y1 (2 bytes each) | DMA host memory into a screen rectangle (copy, OR, AND, XOR) | – |
| E1 | `RBAND` | flag (1 byte: 0–2) | rubber-band line (1) or rectangle (2) from the crosshair; 0 off | – |
| E2 | `XHAIR` | flag (1 byte: 0, 1 or 3), then x_size, y_size (2 bytes each) unless flag is 0 | show a complement-mode crosshair (1 screen-clipped, 3 viewport-clipped) or hide it | AutoCAD VMI |
| E3 | `XMOVE` | x, y (2 bytes each) | move the crosshair to screen coordinates | – |
| E4 | `SBLINK` | – | stop all blinking and restore the original colors | – |
| E5 | `BLINKX` | index, red, green, blue, ontime, offtime (1 byte each) | blink a LUT index to an 8-bit RGB color, times in 1/60 s | – |
| E6 | `LUTX` | index, r, g, b (1 byte each) | set a LUT entry with 8-bit red, green, blue | AutoCAD VMI, testglobe |
| F0 | `SRECT` | x, y (2 bytes each) | rectangle to an absolute point in screen pixels | – |
| F1 | `SRECTR` | Δx, Δy (2 bytes each) | rectangle with relative corner in screen pixels | – |
| F2 | `SCIRC` | radius (2 bytes) | circle around the current point in screen pixels | – |
| F3 | `SELIPS` | xradius, yradius (2 bytes each) | ellipse around the current point in screen pixels | – |
| F4 | `SARC` | radius, angle1, angle2 (2 bytes each) | circular arc in screen pixels | – |
| F5 | `SSECT` | radius, angle1, angle2 (2 bytes each) | pie-shaped sector in screen pixels | – |
| F8 | `SMOVE` | x, y (2 bytes each) | move the 2D current point in screen pixels | – |
| F9 | `SMOVER` | Δx, Δy (2 bytes each) | relative move of the 2D current point in screen pixels | – |
| FA | `SDRAW` | x, y (2 bytes each) | line to an absolute point in screen pixels, last pixel not drawn | – |
| FB | `SDRAWR` | Δx, Δy (2 bytes each) | relative line in screen pixels, last pixel not drawn | – |
| FC | `SPOLY` | n (1 byte), then n × x, y (2 bytes each) | polygon through absolute points in screen pixels | – |
| FD | `SPOLYR` | n (1 byte), then n × Δx, Δy (2 bytes each) | polygon with vertices offset from the current point, screen pixels | – |
| FF | `PDRAW` | x1, y1, … xn, yn (2 bytes each) | fast screen move/draw stream; y high bit = move, x high bit = end | – |

#### IBM commands with a different form

| Opcode | Name | PG-640A parameters | Difference from the IBM PGC | Used by |
| --- | --- | --- | --- | --- |
| 51 | `FLAGRD` | flag (1 byte) | adds flags 26–34, 41, 42 (table below); flag 17 (`PROJCT`) replies 2 bytes, IBM 1 byte | testglobe |
| 84 | `TDEFIN` | n, x, y (1 byte each), then y rows of x bits (left-justified bytes) | manual's example sends the top row first; IBM sends the bottom row first | – |
| B0 | `PROJCT` | angle (2 bytes) | IBM: 1 byte | testglobe |
| D1 | `CX` | – | also accepted as the 1-byte opcode D1 (used in command lists); IBM's manual gives only 43 58 20, but IBM's ROM has D1 too | – |
| D2 | `CA` | – | also accepted as the 1-byte opcode D2 (used in command lists); IBM's manual gives only 43 41 20, but IBM's ROM has D2 too | – |
| E9 | `PRMFIL` | flag (1 byte: 0 or 1) | IBM also has flag 2 (faster fill, degenerate polygons unpredictable); not on the PG-640A | AutoCAD PGC, AutoCAD VMI, testglobe |
| EB | `LINFUN` | function (1 byte: 0–4) | adds 2 XOR, 3 OR, 4 AND with the current color; IBM: 0 replace, 1 complement only | AutoCAD PGC, AutoCAD VMI, testglobe |
| EC | `LUTINT` | state (1 byte: 0–5, 253–255) | adds 253 (alternate between storage areas 0 and 1) and 254 (load area 1); IBM: 0–5, 255 | testglobe |

#### `FLAGRD` flags beyond the IBM PGC's

| Flag | Name | Reply |
| --- | --- | --- |
| 26 | current position of `XHAIR` (screen) | x, y (2 bytes each) |
| 27 | 2-D position of `XHAIR` | x, y (4 bytes each) |
| 28 | screen current point | x, y (2 bytes each) |
| 29 | free memory | 4 bytes (a Real "treated as a double precision integer") |
| 30 | `TWVIS` | 1 byte |
| 31 | `TWPOS` | x0, x1, y0, y1, e0, e1 (2 bytes each) |
| 32 | `TSTYLE` | 1 byte |
| 33 | `TASPCT` | 4 bytes |
| 34 | `TCHROT` | 2 bytes |
| 41 | `COLMOD` | 1 byte |
| 42 | `BCOLOR` | 1 byte |

#### Readings to confirm

- **Opcodes.** `LUTXRD` (53), `RDEFIN` (64) and `RFONT` (65; 54 and 55 are possible),
  `CLMOD` (78; 76 or 77 are possible), `BLINK` (C8), `LUTSTO` (C9), `TWCOL` (D5),
  `BLINKX` (E5), `SSECT` (F5) and `SMOVER` (F9) disagree between page, example and
  chart, or are legible in only one of them. `LUTX` (E6) is legible only in the chart,
  but AutoCAD's VMI driver and testglobe send it as E6.
- **`TDEFIN`.** The PG-640A's example sends the top row first, IBM's the bottom row,
  though the PG-640A calls its font "PGC compatible": one manual may be wrong.
- **`TWVIS`.** The description says 0 shows the window, the example uses 1.
- **`BLINK` and `BLINKX`.** The time unit is illegible; the example's 30 + 30 blinks
  once a second, so 1/60 s. The manual's chapters disagree on which time shows the
  blink color.
- **`PRMFIL`.** The manual allows 0 and 1, and does not say what IBM's 2 does.
- **`IMAGER`** has IBM's hex form, but in ASCII mode the PG-640A replies `IR,x,x,...`
  on one line, where IBM's replies one number a line.

### LIB Shell commands

The 216 commands of the LIB Shell manual's opcode appendix, by family. † marks a
command of the PG Series 1 and PG2 Series 1 only, ‡ one of the PG Series 1 only; the
manual has no page for these three, and their parameters are in the boards'
supplemental manuals.

#### Command lists

Lists of commands stored on the board and run, looped, read or edited later.

| Opcode | Name | Parameters | Purpose | Used by |
| --- | --- | --- | --- | --- |
| 0001 | `LSCLOPEN` | command_list_num, execute_flag (1 word each) | start defining a command list, optionally executing it as built | – |
| 0002 | `LSCLCLOSE` | – | close the command list being defined | – |
| 0003 | `LSCLEXEC` | command_list_num (1 word) | execute a command list | – |
| 0004 | `LSCLLOOP` | command_list_num, number_times (1 word each) | execute a command list a given number of times | – |
| 0005 | `LSCLDEL` | command_list_num (1 word; -1 = all) | delete a command list and free its memory | – |
| 0006 | `LSCLREAD` | command_list_num (1 word); reply: count (2 words, long), then count words of list data | read a command list back to the host | – |
| 0007 | `LSCLAPPEND` | command_list_num, execute_flag (1 word each) | append commands to an existing command list | – |
| 0008 | `LSCLMODIFY` | command_list_num (1 word), word_offset, num_words (2 words each, long), then num_words replacement words | overwrite words inside an existing command list | – |
| 0009 | `LSCLSBLKSZ` | blk_size (2 words, long) | set the command list memory block size | – |
| 000A | `LSCLREALLOC` | realloc_flag (1 word) | choose whether unused block memory is freed on close | – |
| 000C | `LSCLPOS` | –; reply: offset (2 words, long; -1 if no list is open) | report the current word offset while building a list | – |
| 0148 | `LSCLCOMPR` | cl_id (1 word) | compress a command list, reclaiming deleted objects and layers | – |

#### Kernel: hardware and raster

The kernel's direct drawing state (colors, raster operations, masks, line styles), pixels, rectangles and raster images.

| Opcode | Name | Parameters | Purpose | Used by |
| --- | --- | --- | --- | --- |
| 000F | `KRHWDIAG` | not given in this manual (no command page) | hardware diagnostic (name only; see Uncertain) | – |
| 0010 | `KRHWSFCM` | mode (1 word: low byte disables plane groups, high byte picks frame buffer half) | set the flash clear mode used by KRHWFCLR | – |
| 0011 | `KRHWSZP` | zoomx, zoomy, panx, pany, finepanx, finepany (1 word each) | zoom and pan the displayed frame buffer | – |
| 0012 | `KRIOSSMODE` | swapmode (1 word: low byte raster data, high byte other data) | set byte and bit swapping of Write FIFO data | Windows |
| 0014 | `KRHWGCLS` | –; reply: line style (2 words, long) | get the current 32-bit line style | – |
| 0015 | `KRHWSCLS` | line_style (2 words, long) | set the current line style | – |
| 0016 | `KRHWRCLS` | – | reset the current line style to the initial one | – |
| 0017 | `KRHWSDIRECT` | mode (1 word) | set the access mode of the video memory windows | Windows |
| 0018 | `KRHWSTDEF` | mode (1 word) | set the transparency mode | testglobe, Windows |
| 0019 | `KRHWSFCOL` | color_index (1 word) | set the foreground color | testglobe, Windows |
| 001A | `KRHWSBCOL` | color_index (1 word) | set the background color | Windows |
| 001B | `KRHWSBOP` | bool_operator (1 word) | set the boolean drawing operator | testglobe, Windows |
| 001C | `KRHWSMSK` | mask (1 word) | set the plane mask | testglobe |
| 001D | `KRHWSSMSK` | mask (1 word) | set the pixel-seek mask | – |
| 001E | `KRHWSCLIPR` | left, top, right, bottom (1 word each) | set the clipping rectangle | Windows |
| 001F | `LSWRRST` | left, top, right, bottom (1 word each), then the pixels (2 a word at 8 bits a pixel, 4 at 4 bits) | write a raster image into a screen rectangle | Windows |
| 0020 | `LSRDRST` | left, top, right, bottom (1 word each); reply: the pixels (2 a word at 8 bits a pixel, 4 at 4 bits) | read a screen rectangle back as a raster image | – |
| 0021 | `KRHWFCLR` | color_index (1 word) | clear the whole frame buffer to a color | – |
| 0022 | `KRHWSCLR` | color_index (1 word) | clear the visible screen to a color | Windows |
| 0023 | `KRHWCCLR` | color_index (1 word) | clear the clipping rectangle to a color | testglobe |
| 0024 | `KRHWRCLR` | left, top, right, bottom, color_index (1 word each) | clear a screen rectangle to a color | Windows |
| 0027 | `KRHWCPSS` | spx, spy, dpx, dpy, sizex, sizey (1 word each) | copy a screen rectangle to another screen position | Windows |
| 0028 | `KRHWGPIX` | x, y (1 word each); reply: pixel value (1 word) | read one pixel | – |
| 0029 | `KRHWSPIX` | x, y, color_index (1 word each) | set one pixel to a color | – |
| 002A | `KRHWWFPS` | sy, xstart, xend (1 word each); reply: x (1 word) | seek rightward while pixels match the seek color | – |
| 002B | `KRHWWBPS` | sy, xstart, xend (1 word each); reply: x (1 word) | seek leftward while pixels match the seek color | – |
| 002C | `KRHWUFPS` | sy, xstart, xend (1 word each); reply: x (1 word) | seek rightward until a pixel matches the seek color | – |
| 002D | `KRHWUBPS` | sy, xstart, xend (1 word each); reply: x (1 word) | seek leftward until a pixel matches the seek color | – |
| 002E | `KRHWSSCOL` | color_index (1 word) | set the pixel-seek color | – |
| 002F | `KRHWCPRSS` | spx, spy, dpx, dpy, sizex, sizey, theta (1 word each) | copy a screen rectangle rotated in 90° steps | – |
| 0030 | `KRHWCPXMSS` | spx, spy, dpx, dpy, sizex, sizey (1 word each) | copy a screen rectangle mirrored about the x axis | – |
| 0031 | `KRHWCPYMSS` | spx, spy, dpx, dpy, sizex, sizey (1 word each) | copy a screen rectangle mirrored about the y axis | – |
| 0036 | `LSRLWRRST` | left, top, right, bottom (1 word each), then run-length words (color index in low byte, run length in high byte) | write a run-length-encoded image into a screen rectangle | – |
| 0037 | `LSRLRDRST` | left, top, right, bottom (1 word each); reply: count (2 words, long), then count run-length words | read a screen rectangle as a run-length-encoded image | – |
| 0038 | `KRHWSILS` | new_style (2 words, long) | set the initial line style | Windows |

#### Kernel: graphics cursor

The graphics cursor; `LSDGC`, `LSSGC` and `LSRGC`, which define its shapes, are listed here as the manual's Appendix C.4 groups them.

| Opcode | Name | Parameters | Purpose | Used by |
| --- | --- | --- | --- | --- |
| 007E | `KRGCFR` | – | freeze the cursor: stop drawing it but leave it shown | Windows |
| 007F | `LSDGC` | cursor_id, xhot, yhot (1 word each), then a BITMAP: w, h, ptch, fmt (1 word each; fmt 0x0101), then 2 × h × ptch data words (first-pass image, then second-pass image) | define a graphics cursor shape | Windows |
| 0080 | `LSSGC` | cursor_id (1 word) | select the graphics cursor shape | Windows |
| 0081 | `LSRGC` | cursor_id (1 word; negative = all) | remove a graphics cursor definition | – |
| 0082 | `KRGCSDA` | gcspec: GCATTR, 11 words (tdef1, mask1, fcol1, bcol1, bop1, tdef2, mask2, fcol2, bcol2, bop2, full_screen); in display mode 2 an HGCATTR instead | set the cursor drawing attributes | Windows |
| 0083 | `KRGCEN` | – | enable the graphics cursor and draw it | Windows |
| 0084 | `KRGCDI` | – | disable the graphics cursor and remove it | testglobe, Windows |
| 0085 | `KRGCMV` | x, y (1 word each) | move the graphics cursor hot spot | – |
| 0086 | `KRGCSDM` | disp_mode (1 word) | set the cursor display mode | – |

#### Look-up tables

Logical LUTs: selecting, modifying, reading, plane masks and blinking.

| Opcode | Name | Parameters | Purpose | Used by |
| --- | --- | --- | --- | --- |
| 0032 | `LSLUTSL` | log_lut, phy_lut (1 word each) | load a logical LUT into a physical LUT | testglobe |
| 0033 | `LSLUTMD` | log_lut, first_entry, nentries (1 word each), then nentries × red, green, blue (1 word each) | modify entries of a logical LUT | testglobe, Windows |
| 0034 | `LSLUTRD` | log_lut, first_entry, nentries (1 word each); reply: nentries × red, green, blue (1 word each) | read entries of a logical LUT | testglobe |
| 0035 | `LSLUTRS` | def_lut, log_lut (1 word each) | reset a logical LUT from the default LUT | – |
| 0125 | `LSLUTPM` | phy_lut, bitmask (1 word each) | set the LUT output plane mask | testglobe |
| 0126 | `LSLUTBLINK` | phy_lut, index, r, g, b, offtime, ontime (1 word each) | make one color index blink to another color | – |
| 0127 | `LSLUTSBLINK` | – | stop all LUT blinking | – |

#### Screen coordinates: outlines

Outline primitives in screen pixels, with `SCSORG` (the screen origin) and `SCSTHINCR` (the angle step of curves).

| Opcode | Name | Parameters | Purpose | Used by |
| --- | --- | --- | --- | --- |
| 0025 | `SCOLMVTO` | x, y (1 word each) | set the lineto-moveto position | Windows |
| 0026 | `SCOLLNTO` | x, y (1 word each) | draw a line from the lineto-moveto position | Windows |
| 0039 | `SCOLSW` | new_width (1 word) | set the screen outline width | Windows |
| 003A | `SCOLSESHP` | begin_sh, middle_sh, end_sh (1 word each) | set line end and joint shapes | – |
| 003C | `SCOLPLINE` | nvert (1 word), then nvert × x, y (1 word each) | draw a poly-line | Windows |
| 003D | `SCOLRECT` | x0, y0, x1, y1 (1 word each) | draw a rectangle outline | – |
| 003E | `SCOLRRECT` | x0, y0, x1, y1, a, b (1 word each) | draw a rounded rectangle outline | – |
| 003F | `SCOLELLIPSE` | a, b, cx, cy (1 word each) | draw an ellipse outline | – |
| 0040 | `SCOLEARC` | sth, eth, a, b, cx, cy (1 word each) | draw an elliptic arc | – |
| 0041 | `SCOLEPIE` | sth, eth, a, b, cx, cy (1 word each) | draw an elliptic pie-section outline | – |
| 0042 | `SCOLESEG` | sth, eth, a, b, cx, cy (1 word each) | draw an elliptic segment outline | – |
| 0043 | `SCOLHSPLINE` | x0, y0, x1, y1, x2, y2, x3, y3, nsteps (1 word each) | draw a pseudo-Hermite spline from control points | – |
| 0044 | `SCSTHINCR` | theta (1 word) | set the angle step used to draw curves | – |
| 0045 | `SCOLPLYGN` | nvert (1 word), then nvert × x, y (1 word each) | draw a closed polygon outline | – |
| 0046 | `SCOLSMODE` | mode (1 word: low byte line-style continuity, high byte draw last point) | set the outline mode | Windows |
| 0047 | `SCOLHPEARC` | sth, eth (2 words each, FIXPT), a, b, cx, cy (1 word each) | draw a high-precision elliptic arc | – |
| 0048 | `SCSORG` | x, y (1 word each) | set the screen origin | testglobe |

#### Screen coordinates: areas

Filled primitives in screen pixels.

| Opcode | Name | Parameters | Purpose | Used by |
| --- | --- | --- | --- | --- |
| 004F | `SCARRECT` | x0, y0, x1, y1 (1 word each) | fill a rectangle | Windows |
| 0050 | `SCARRRECT` | x0, y0, x1, y1, a, b (1 word each) | fill a rounded rectangle | – |
| 0051 | `SCARAPLYGN` | nvert (1 word), then nvert × x, y (1 word each) | fill a polygon using the alternate (even-odd) rule | – |
| 0052 | `SCARWPLYGN` | nvert (1 word), then nvert × x, y (1 word each) | fill a polygon using the winding-number rule | testglobe |
| 0053 | `SCARELLIPSE` | a, b, cx, cy (1 word each) | fill an ellipse | – |
| 0054 | `SCAREPIE` | sth, eth, a, b, cx, cy (1 word each) | fill an elliptic pie section | – |
| 0055 | `SCARESEG` | sth, eth, cx, cy, a, b (1 word each; order as on the format line, see Uncertain) | fill an elliptic segment | – |
| 0056 | `SCARFFILL` | x, y (1 word each) | flood-fill the area of the seed pixel's color | – |
| 0057 | `SCARBFILL` | x, y, color_index (1 word each) | seed-fill out to a boundary color | – |
| 005B | `SCARTRI` | x1, y1, x2, y2, x3, y3 (1 word each) | fill a triangle | – |
| 005C | `SCARSPIN` | pin_flag (1 word) | pin fill patterns to the screen origin, or not | – |

#### Patterns, fonts and text

Area and wide-line patterns, fonts, and text in screen coordinates.

| Opcode | Name | Parameters | Purpose | Used by |
| --- | --- | --- | --- | --- |
| 003B | `LSSWLAPAT` | apat_id (1 word) | select the wide-line fill pattern | Windows |
| 0058 | `LSDAPAT` | fillpat_id (1 word), then a BITMAP: w, h, ptch, fmt (1 word each), then h × ptch pattern words (monochrome) or x, y of a screen area (1 word each; polychrome, ptch = 0) | define a fill pattern | Windows |
| 0059 | `LSSAFAPAT` | apat_id (1 word) | select the area fill pattern | testglobe, Windows |
| 005A | `LSRAPAT` | apat_id (1 word; negative = all) | remove a fill pattern definition | – |
| 0065 | `LSDFONT` | font_id (1 word), then a FONT (13 header words, offset/width table, kerned pairs, font data; see Types) | define a raster or stroke font | Windows |
| 0066 | `LSSFONT` | font_id (1 word) | select the current font | testglobe, Windows |
| 0067 | `LSRFONT` | font_id (1 word; negative = all) | remove a font definition | – |
| 0068 | `SCTXSSF` | xscale, yscale (2 words each, FIXPT) | set text scaling factors | testglobe |
| 0069 | `SCTXSBLROT` | baseline_angle (1 word) | set the text baseline rotation angle | – |
| 006A | `SCTXSCHROT` | rot_angle (1 word) | set the character cell rotation angle | – |
| 006B | `SCTXSALIGN` | halign, valign (1 word each) | set string alignment | testglobe |
| 006C | `SCTXSUW` | underline_thick (1 word) | set underline thickness | – |
| 006D | `SCTXSSOW` | strike_out_thick (1 word) | set strike-out thickness | – |
| 006E | `SCTXSIM` | ital_mask (1 word) | set the italic mask | – |
| 006F | `SCTXSLM` | lightmask (1 word) | set the lightening (dimming) mask | – |
| 0070 | `SCTXSBF` | bolding_factor (1 word) | set the bolding factor | – |
| 0071 | `SCTXSWPW` | width (1 word) | set the word placement (justification) width | – |
| 0072 | `SCTXSTRING` | x, y, length (1 word each), then length character codes (1 word each); reply depends on SCTXSDMODE: bit 1 gives each character's top-left corner, bit 2 the string's 4 extent corners (x, y, 1 word each) | draw a text string in screen coordinates | testglobe, Windows |
| 0073 | `SCTXSINCS` | inter_char (1 word) | set intercharacter spacing | – |
| 0074 | `SCTXEXTENT` | x, y, length (1 word each), then length character codes (1 word each); reply: 4 corners as x, y (1 word each) | compute a string's corner points without drawing it | – |
| 0075 | `SCTXSBX` | extra_space (2 words, FIXPT) | set extra space between words | – |
| 0076 | `LSSWPVAR` | tot_space, no_words (1 word each) | compute interword spacing from total space and break count | – |
| 0077 | `SCTXSSW` | stroke_width (1 word) | set the stroke width for stroke fonts | – |
| 0079 | `SCTXSDMODE` | mode (1 word) | set string drawing mode (draw, report character or extent points) | testglobe |

#### 2D world coordinates

The 2D window, viewport and mapping, and 2D primitives in world coordinates.

| Opcode | Name | Parameters | Purpose | Used by |
| --- | --- | --- | --- | --- |
| 008E | `V2TXSTRING` | x, y (2 words each, FIXPT), length (1 word), then length character codes (1 word each); reply as for SCTXSTRING | draw a text string at a 2D world point | – |
| 008F | `V2GPSWDW` | xmin, xmax, ymin, ymax (2 words each, FIXPT) | set the 2D window | testglobe |
| 0090 | `V2GPSVWP` | xmin, xmax, ymin, ymax (1 word each, screen coordinates) | set the viewport and reset the clipping rectangle to it | testglobe |
| 0091 | `V2GPMAP` | x, y (2 words each, FIXPT); reply: x, y (1 word each) | map a 2D point to screen coordinates | – |
| 0092 | `V2GPMAPX` | x (2 words, FIXPT); reply: x (1 word) | map a 2D x coordinate to screen | – |
| 0093 | `V2GPMAPY` | y (2 words, FIXPT); reply: y (1 word) | map a 2D y coordinate to screen | – |
| 0094 | `V2GPUNMP` | x, y (1 word each); reply: x, y (2 words each, FIXPT) | map a screen point to 2D world coordinates | – |
| 0095 | `V2OLSW` | new_width (2 words, FIXPT) | set the 2D outline width | – |
| 009F | `V2OLMVTO` | x, y (2 words each, FIXPT) | move the 2D current point | – |
| 00A0 | `V2OLRMVTO` | deltx, delty (2 words each, FIXPT) | move the 2D current point by an offset | – |
| 00A1 | `V2OLPT` | – | set the pixel at the 2D current point | – |
| 00A2 | `V2OLLNTO` | x, y (2 words each, FIXPT) | draw a line from the 2D current point | – |
| 00A3 | `V2OLRLNTO` | deltx, delty (2 words each, FIXPT) | draw a line from the 2D current point by an offset | – |
| 00A4 | `V2OLPLINE` | nvert (1 word), then nvert × x, y (2 words each, FIXPT) | draw a 2D poly-line | – |
| 00A5 | `V2OLRPLINE` | ndelt (1 word), then ndelt × dx, dy (2 words each, FIXPT) | draw a 2D poly-line from relative offsets | – |
| 00A6 | `V2OLELLIPSE` | a, b (2 words each, FIXPT) | draw an ellipse outline around the 2D current point | – |
| 00A7 | `V2OLEARC` | sth, eth (1 word each), a, b (2 words each, FIXPT) | draw a 2D elliptic arc | – |
| 00A8 | `V2OLEPIE` | sth, eth (1 word each), a, b (2 words each, FIXPT) | draw a 2D elliptic pie-section outline | – |
| 00A9 | `V2OLESEG` | sth, eth (1 word each), a, b (2 words each, FIXPT) | draw a 2D elliptic segment outline | – |
| 00AA | `V2OLRECT` | x, y (2 words each, FIXPT) | draw a rectangle from the current point to a corner | – |
| 00AB | `V2OLRRECT` | deltx, delty (2 words each, FIXPT) | draw a rectangle from the current point by an offset | – |
| 00AC | `V2OLPLYGN` | nvert (1 word), then nvert × x, y (2 words each, FIXPT) | draw a closed 2D polygon outline | – |
| 00AD | `V2OLRPLYGN` | ndelt (1 word), then ndelt × dx, dy (2 words each, FIXPT) | draw a closed 2D polygon from relative offsets | – |
| 00AE | `V2OLHPEARC` | sth, eth, a, b (2 words each, FIXPT) | draw a high-precision 2D elliptic arc | – |
| 00B8 | `V2ARRECT` | x, y (2 words each, FIXPT) | fill a rectangle from the current point to a corner | – |
| 00B9 | `V2ARRRECT` | deltx, delty (2 words each, FIXPT) | fill a rectangle from the current point by an offset | – |
| 00BA | `V2ARAPLYGN` | nvert (1 word), then nvert × x, y (2 words each, FIXPT) | fill a 2D polygon using the alternate rule | – |
| 00BB | `V2ARARPLYGN` | ndelt (1 word), then ndelt × dx, dy (2 words each, FIXPT) | fill a relative 2D polygon using the alternate rule | – |
| 00BC | `V2ARWPLYGN` | nvert (1 word), then nvert × x, y (2 words each, FIXPT) | fill a 2D polygon using the winding-number rule | – |
| 00BD | `V2ARWRPLYGN` | ndelt (1 word), then ndelt × dx, dy (2 words each, FIXPT) | fill a relative 2D polygon using the winding-number rule | – |
| 00BE | `V2ARELLIPSE` | a, b (2 words each, FIXPT) | fill an ellipse around the 2D current point | – |
| 00BF | `V2AREPIE` | sth, eth (1 word each), a, b (2 words each, FIXPT) | fill a 2D elliptic pie section | – |
| 00C0 | `V2ARESEG` | sth, eth (1 word each), a, b (2 words each, FIXPT) | fill a 2D elliptic segment | – |
| 00C1 | `V2ARFFILL` | – | flood-fill around the 2D current point | – |
| 00C2 | `V2ARBFILL` | color_index (1 word) | boundary-fill around the 2D current point | – |

#### 3D

Projection and clipping, the modeling and viewing matrices, and 3D primitives.

| Opcode | Name | Parameters | Purpose | Used by |
| --- | --- | --- | --- | --- |
| 00CD | `V3GPSHCLIP` | flag (1 word) | enable or disable hither-plane clipping | testglobe |
| 00CE | `V3GPSYCLIP` | flag (1 word) | enable or disable yon-plane clipping | testglobe |
| 00CF | `V3GPSPROJ` | theta (1 word) | set the viewing angle (0 = orthographic) | testglobe |
| 00D0 | `V3GPSDIST` | dist (2 words, FIXPT) | set the eye-to-reference-point viewing distance | testglobe |
| 00D1 | `V3GPSDISTH` | dist (2 words, FIXPT) | set the hither clipping plane distance | – |
| 00D2 | `V3GPSDISTY` | dist (2 words, FIXPT) | set the yon clipping plane distance | – |
| 00DE | `V3MDID` | – | reset the modeling matrix to identity | testglobe |
| 00DF | `V3MDSET` | m1,1 … m4,4 (16 values, 2 words each, FIXPT, row by row) | load the modeling matrix | – |
| 00E0 | `V3MDORG` | x, y, z (2 words each, FIXPT) | set the modeling origin | testglobe |
| 00E1 | `V3MDSC` | sx, sy, sz (2 words each, FIXPT) | apply a scale to the modeling matrix | – |
| 00E2 | `V3MDTRAN` | tx, ty, tz (2 words each, FIXPT) | apply a translation to the modeling matrix | – |
| 00E3 | `V3MDROTX` | theta (1 word) | rotate the model about the x axis | – |
| 00E4 | `V3MDROTY` | theta (1 word) | rotate the model about the y axis | – |
| 00E5 | `V3MDROTZ` | theta (1 word) | rotate the model about the z axis | testglobe |
| 00F0 | `V3VWID` | – | reset the viewing matrix to identity | testglobe |
| 00F1 | `V3VWSET` | v1,1 … v4,4 (16 values, 2 words each, FIXPT, row by row) | load the viewing matrix | – |
| 00F2 | `V3VWRPT` | x, y, z (2 words each, FIXPT) | set the viewing reference point | testglobe |
| 00F3 | `V3VWROTX` | theta (1 word) | rotate the viewer about the x axis | testglobe |
| 00F4 | `V3VWROTY` | theta (1 word) | rotate the viewer about the y axis | – |
| 00F5 | `V3VWROTZ` | theta (1 word) | rotate the viewer about the z axis | – |
| 0100 | `V3OLMVTO` | x, y, z (2 words each, FIXPT) | move the 3D current point | – |
| 0101 | `V3OLRMVTO` | deltx, delty, deltz (2 words each, FIXPT) | move the 3D current point by an offset | – |
| 0102 | `V3OLPT` | – | set the pixel at the 3D current point | – |
| 0103 | `V3OLLNTO` | x, y, z (2 words each, FIXPT) | draw a line from the 3D current point | – |
| 0104 | `V3OLRLNTO` | deltx, delty, deltz (2 words each, FIXPT) | draw a line from the 3D current point by an offset | – |
| 0105 | `V3OLPLINE` | nvert (1 word), then nvert × x, y, z (2 words each, FIXPT) | draw a 3D poly-line | – |
| 0106 | `V3OLRPLINE` | ndelt (1 word), then ndelt × dx, dy, dz (2 words each, FIXPT) | draw a 3D poly-line from relative offsets | – |
| 0107 | `V3OLPLYGN` | nvert (1 word), then nvert × x, y, z (2 words each, FIXPT) | draw a closed 3D polygon outline | – |
| 0108 | `V3OLRPLYGN` | ndelt (1 word), then ndelt × dx, dy, dz (2 words each, FIXPT) | draw a closed 3D polygon from relative offsets | – |
| 0113 | `V3ARAPLYGN` | nvert (1 word), then nvert × x, y, z (2 words each, FIXPT) | fill a 3D polygon using the alternate rule | – |
| 0114 | `V3ARARPLYGN` | ndelt (1 word), then ndelt × dx, dy, dz (2 words each, FIXPT) | fill a relative 3D polygon using the alternate rule | – |
| 0115 | `V3ARWPLYGN` | nvert (1 word), then nvert × x, y, z (2 words each, FIXPT) | fill a 3D polygon using the winding-number rule | testglobe |
| 0116 | `V3ARWRPLYGN` | ndelt (1 word), then ndelt × dx, dy, dz (2 words each, FIXPT) | fill a relative 3D polygon using the winding-number rule | – |

#### Bit maps

Bit maps kept on the board, and copies between them and the screen.

| Opcode | Name | Parameters | Purpose | Used by |
| --- | --- | --- | --- | --- |
| 011E | `LSCPBMZM` | spx, spy, dpx, dpy, sizex, sizey (1 word each), zoomx, zoomy (2 words each, FIXPT) | copy from the current bit map to the screen with zoom | Windows |
| 011F | `LSBMARMSK` | spx, spy, dpx, dpy, sizex, sizey (1 word each) | paint the area fill pattern through the current bit map mask | – |
| 0128 | `LSCBM` | bm_id (1 word), then w, h, ptch, fmt (1 word each) | create a bit map storage area in local RAM | Windows |
| 0129 | `LSSBM` | bm_id (1 word) | select the current bit map storage area | testglobe, Windows |
| 012A | `LSFBM` | bm_data (enough words to fill the current storage area; pixels packed as for LSWRRST) | fill the current bit map storage area with data | Windows |
| 012B | `LSCPBMSM` | spx, spy, dpx, dpy, sizex, sizey (1 word each) | copy a screen area into the current bit map | – |
| 012C | `LSCPBMMS` | spx, spy, dpx, dpy, sizex, sizey (1 word each) | copy from the current bit map to the screen | Windows |
| 012D | `LSRBM` | bm_id (1 word; negative = all) | remove a bit map storage area | Windows |

#### Shell and system

Errors, inquiries, timing, emulation, picking, clipping planes and object tables.

| Opcode | Name | Parameters | Purpose | Used by |
| --- | --- | --- | --- | --- |
| 000B | `LSINQMEM` | –; reply: free words (2 words, long) | report the free local RAM | Windows |
| 0013 | `LSERROR` | flag (1 word) | enable or disable error reporting in the ERROR register | testglobe |
| 0087 | `LSINQGCP` | –; reply: x, y (1 word each) | report the graphics cursor position | – |
| 0120 | `LSSKIP` | num_words (1 word) | skip the next words of FIFO or command list data | – |
| 0121 | `LSWAIT` | frames (1 word) | pause command execution for a number of frames | – |
| 0122 | `LSNOOP` | – | do nothing (padding and FIFO synchronization) | Windows |
| 0124 | `LSEMULEN`† | restore_flag (1 word): no page in this manual; Matrox's binding, PGCIMG and testglobe send 1 | turn the board's graphics adapter emulation back on | testglobe, Windows |
| 012F | `LSINQSYS` | –; reply: 10 words (screen width and height, colors, LUTs and DAC size, frame buffer width, height, pitch and format, board type, version) | report system parameters | testglobe, Windows |
| 0130 | `LSINQ` | inq_index (1 word); reply: count (1 word), then count words (count 0 for an unknown index) | report one shell parameter | testglobe, Windows |
| 0131 | `LSPKEN` | x, y, half_xsize, half_ysize (1 word each); the shell then reports the 32-bit pick ID (2 words) to the host when drawing touches the aperture | enable pick mode with a pick aperture | – |
| 0132 | `LSPKDI` | – | disable pick mode | – |
| 0133 | `LSPKSIDL` | low_id (1 word) | set the low word of the pick ID | – |
| 0134 | `LSPKSIDH` | high_id (1 word) | set the high word of the pick ID | – |
| 0135 | `LSVSINT` | interval (1 word) | interrupt the host every interval frames (on VSYNC) | – |
| 0136 | `LSDCLPL` | id, num_clipr (1 word each), then num_clipr × left, top, right, bottom (1 word each) | define a list of clipping rectangles | – |
| 0137 | `LSSCLPL` | id (1 word; -1 = multi-rectangle clipping off) | select a clipping list | testglobe |
| 0138 | `LSRCLPL` | id (1 word; negative = all) | remove a clipping list | – |
| 0139 | `LSEGASW`‡ | not given in this manual (see the board's supplemental manual) | select the input to the EGA switch | – |
| 013B | `LSVGASW`‡ | not given in this manual (see the board's supplemental manual) | select the input to the VGA switch | – |
| 0140 | `LSTGOBJ` | obj_id (2 words, long) | start an object definition in a command list | – |
| 0141 | `LSTGLAY` | layer_id (1 word) | start a layer definition in a command list | – |
| 0142 | `LSTGROBJ` | cl_id (1 word), obj_id (2 words, long) | delete an object from a command list | – |
| 0143 | `LSTGRLAY` | cl_id (1 word), obj_id (2 words, long; named so by the manual, see Uncertain) | delete a layer from a command list | – |
| 0144 | `LSTGSLVIS` | layer_id, vis_flag (1 word each) | show or hide one layer (layers 0–255) | – |
| 0145 | `LSTGSVTBL` | word_0 … word_15 (16 words, one bit per layer) | set the visibility of layers 0–255 at once | – |

#### Notes

- **Names.** `SCTXSTRING` and `SCTXEXTENT` take word-valued characters; the C
  binding's `sctxbstring` and `sctxbextent` take byte strings and send these opcodes
  (testglobe's `sctxbstring` sends 0072h). `LSRFONT`'s binding is `sctxrfont`. The
  manual's appendix gives `SCOLPLYGN` for 003C and `SCOEPLYGN` for 0045; its pages and
  its list by name give `SCOLPLINE` and `SCOLPLYGN`, as above.
- **Misprints on the pages.** `LSPKSIDH` is 0134, as the appendix gives (its page says
  0133, `LSPKSIDL`'s); its binding and that of `LSTGROBJ` are misprinted.
- **Readings to confirm.** `KRHWDIAG` (000F) appears only in the appendix, with no
  page. `KRHWSFCM`'s page shows no parameter, though its binding takes a mode.
  `SCARESEG`'s format line orders its parameters sth, eth, cx, cy, a, b, its binding
  sth, eth, a, b, cx, cy; `LSLUTBLINK`'s format line ends offtime, ontime, its
  parameter list the other way round; the tables follow the format lines.
  `LSTGRLAY`'s object may be a 1-word layer number rather than 2 words. `LSFBM` is
  assumed to send only the data, and the manual does not say whether a mono-spaced
  raster font's offset/width table is sent with `LSDFONT`. The replies of
  `SCTXSTRING` and `V2TXSTRING` are partly illegible.

## Validation

See the [Matrox checks](testing.md#matrox-libshell-and-pgc). Native validation
requires the board and Microsoft C 7 or OpenWatcom.

The LIB Shell binding follows Matrox's binding source and the *Command Reference*'s
formats, but its register accesses, the presence test and the startup quiet interval
still need a board to confirm, as do the INT 23h exit path and the speed of grouped
checkpoints and integer culling. So does the board's perspective: if the globe's size
or position changes by more than a pixel when `S` switches modes, the LIB Shell's
projection differs from the PGC formula under [Board transforms](#board-transforms).
The 4,096-word FIFO default still needs a LIB Shell board to confirm it;
`set MTXFIFO=256` restores four-fill groups if it misbehaves.

The PGC path follows the IBM *Technical Reference*, the IBM ROM and the PG-640A
manual, and its access methods follow PGCIMG, which works on a real IBM PGC in a 386
and a PG-640A; testglobe itself is tested against simulated boards and a command
recorder only. Hardware still needs to confirm the communication-area probe and the
switch to hexadecimal commands, the spacing and checking on a fast machine and what
they cost per frame, the IBM display flags and the cold restart after lost contact,
the Matrox identification and its `LUTX`, two-byte `PROJCT` and `COLMOD`, the search
notice and Escape on a machine with memory but no board at C6000h, whether a
PG-1280's `RESETF` viewport is its whole screen, the frame synchronization's speed,
and the 3D projection, which `S` should leave unchanged in size and position. Screens
above 640 × 480 are tested only in the recorder.

The [Command reference](#command-reference) is transcribed from the manuals; only the
commands testglobe sends have been checked against working code.
