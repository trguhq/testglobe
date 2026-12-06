# Matrox LibShell and PGC

The Matrox LibShell and PGC driver covers all 1980s era 3D cards (pre-TIGA) as they are
documented.

## Requirements

MS-DOS on an 8086 or later, Microsoft C 7.0 with its huge-model runtime and NMAKE,
and one of these boards with 256 colors, at 640 × 480 up to 2048 × 2048:

- a Matrox board running the LIB Shell: PG Series 1 (PG-1281 and PG2-1281 at
  1280 × 1024, PG-1024 at 1024 × 768, PG-641 at 640 × 480). Download the LIB Shell to
  the board and initialize it as the board's software describes; the driver checks
  that the board answers and does not load anything;
- a board compatible with the IBM Professional Graphics Controller (PGC), such as the
  IBM PGC itself or a Matrox PG-640A, with its communication area at C6000h or, for a
  PG-640A set to its alternate address, C6400h.

The driver uses the board's whole screen at the resolution the board reports.

Keep BIOS shadowing and caching (often labeled video BIOS shadow or cacheable) and
memory managers off every address the board decodes. For a PGC-compatible board that
is C6000h–C67FFh, which covers both of its addresses (for EMM386, `X=C600-C67F`). A
LIB Shell board decodes 8 KB or more from its segment, so exclude C6000h–C7FFFh, as
Matrox's own drivers require (for EMM386, `X=C600-C7FF`; for a board moved with
`PG1281`, 8 KB from its segment). `X=C600-C7FF` suits every board at C600h. Without
these exclusions the PC reads a copy of the communication area or its writes miss the
board, and the board is not found or misreads its commands.

No Matrox SDK is needed: `src/mtx_ls.c` implements the LibShell calls the driver
uses directly on the board, and `src/mtx_pgc.c` sends PGC commands, as described
under [Board interface](#board-interface). A Microsoft-compatible DOS mouse driver
enables dragging; the keyboard controls work without one. A
[cross-build](build.md#linux-hosted-cross-builds) with OpenWatcom is also available.

## Board detection

The driver looks for a LIB Shell board first, at segment C600h or at the first
segment listed in the `PG1281` environment variable, as Matrox's own binding does
(for example `set PG1281=0xCE00`, or `CE00`; the value is hexadecimal). If none
answers, it looks for a PGC-compatible board at C6000h and then C6400h. The LIB Shell
test goes first because it is the less intrusive one: it touches only four words at
offsets 318h–31Eh, which lie in the PGC communication area's unused bytes, and puts
them back if no board answers. Where an IBM PGC's marks are present (board type 3 at
3F8h and its self-test results at 3FCh–3FEh), it does not touch them at all: the
PGC's 8-bit bus splits each word access into two byte cycles back to back, which a
fast PC can lose, so the words might not be put back. The PGC test changes a flag in
the communication area and sends commands. If neither board answers, the driver names
both addresses and stops before drawing anything.

The byte at offset 3F8h of a PGC's communication area names the board. The PG-640A
manual lists Matrox's types: 0 for the PG-1280, PG-1280A and PG-1280A/8, 1 for the
PG-640, 2 for the PG-640A and 4 for the SM-640, with 3 "not used". The IBM PGC's ROM
writes 3 there (and 1 at 3F9h) when it finishes initializing, after its self-test
results A5 5A 55 AA at 3FBh–3FEh. Those results make a board an IBM PGC whatever its
type byte reads, so a misread type cannot send IBM's firmware Matrox's command forms;
both are read until they agree with themselves. A board other than type 3 that answers
`FLAGRD 30`, a flag only Matrox's firmware has, is treated as a Matrox board and gets
Matrox's command forms; anything else gets IBM's. An IBM PGC is not asked, and a
board without the flag answers only the request that follows it, so the test is safe
either way. The startup report names the board (for example
`IBM PGC` or `Matrox PG-640A (PGC)`), and the status line shows `LibShell` or `PGC`.

### Screen size

A LIB Shell board reports its visible width and height, and the number of colors it
can show at once, in the first three words of its `LSINQSYS` reply. The IBM PGC's
screen is 640 × 480, and its ROM range-checks the viewport against 639 × 479. Other
PGC-compatible boards are asked: the driver reads the viewport with `FLAGRD 21` after
`RESETF`, whose default viewport is the entire screen in both manuals, twice, since a
misread size would put the globe off the screen. Answers that differ, or do not start
at 0,0, keep 640 × 480. Sizes from 640 × 480 to 2048 × 2048 are accepted; a LIB Shell board
reporting anything else, or fewer than 256 colors, stops the program with the size
it reported.

Everything follows the detected size: the viewport, the projection, host transforms
and the OSD. The camera keeps its 45° field across the screen height, so the globe
covers the same share of the screen (a radius of about 205 pixels at 640 × 480, 328 at
1024 × 768 and 437 at 1280 × 1024). Text uses the raster font LibShell documents for
each height: 8 × 16 at 480 lines, 12 × 24 from 768 and 16 × 32 from 1024 (`LSSFONT`
−4, −3 and −2). On a PGC, `TSIZE` gives cells of the same width (8 × 12, 12 × 18,
16 × 24), and lines are a character height apart in both cases.

## Build

With the compiler and linker on `PATH`, run:

```text
nmake matrox
```

The output is `testglob.exe`, which drives either kind of board. It uses no Matrox
library or headers. Override `MTX_CC`, `MTX_CFLAGS`, `MTX_CPPFLAGS`, `MTX_386FLAGS`,
and `MTX_LDFLAGS` as needed, keeping `-AH -G0 -FPi` on the baseline objects; only the
guarded `m_386.obj` kernel uses `-G3`. `MTX_HOTFLAGS` (`-Gs`) removes stack probes
from the per-vertex, per-polygon and per-word objects, none of which recurse; the
OpenWatcom cross-build uses `-s` for the same files. The DOS rules use backslash
paths, 8.3 generated names, and response files to stay within command-line limits.

## Rendering and color

The default globe is key 1. Only keys 1 and 2 are available, and there is no texture
mapping. Patches are quads, with coincident pole vertices collapsed to triangles. All
256 LUT entries come from `earth_cmap`, and polygons use the original palette indices.
A LIB Shell board and a Matrox PGC-compatible board (through `LUTX`) keep all eight
bits of each component. The IBM PGC's `LUT` command takes four bits per component, so
it receives each component's high four bits: 16 levels of each primary.

Both modes use the other drivers' perspective camera: a 45° field of view across the
screen height, with the eye 3,000 units (three globe radii) from the globe's center.

By default, LibShell transforms, projects, clips, and fills world-coordinate polygons
through `v3arwplygn` (`V3ARWPLYGN`, winding-number fill), with the viewing distance
set by `v3gpsdist(3000)` and the angle by `v3gpsproj`; 0 would select an orthogonal
projection. The LibShell *Command Reference* gives no projection formula, but these
are the PGC's `DISTAN` and `PROJCT`, with the same defaults, and the IBM PGC and
Matrox PG-640A manuals define it: the viewing angle spans the window's diagonal, so
the screen scale is (window diagonal ÷ 2) ÷ tan(angle ÷ 2) × (viewport ÷ window), and
the window's size cancels. With a window of the viewport's aspect, the shared
camera's 45° vertical field needs 69.15° at 640 × 480, 69.18° at 1024 × 768 and
67.05° at 1280 × 1024. LibShell takes whole degrees, so the driver sends 69, 69 and
67, which draw the globe 0.27%, 0.34% and 0.09% larger than host transforms do,
about a pixel at each size.

Press `S` to switch to host software transforms. This path uses LibShell's
integer-degree rotations (its `ANGLE` type) and the same camera. The CPU transforms,
projects, clips, and culls bounded packets of up to 64 quads (two latitude rows of at
most 65 vertices) with the shared perspective pipeline that TIGA, GDI, and QuickDraw
use, then sends screen-coordinate polygons through `scarwplygn` (`SCARWPLYGN`).
LibShell still fills them with the same LUT. Each packet's lower row becomes the next
packet's upper row, and a projection cache projects each vertex once, so every mesh
vertex is transformed and projected once per frame (561 points at key 1 rather than
2,048 quad corners). The packets need about 4.8 KB of bounded buffers (2.1 KB from the
shared traversal, 2.7 KB of driver points and projection cache), not a second mesh.
Native LibShell 3D keeps sending each quad's world vertices. Press `S` again to return
to LibShell 3D.

A PGC-compatible board runs the same two modes with the PGC commands that LibShell's
follow. Native frames set the 3D window each frame, then `MDIDEN`, `MDORG`, `MDROTZ`,
`VWIDEN`, `VWRPT` and `VWROTX`, and fill world-coordinate polygons with `POLY3`, with
`PRMFIL 1` selecting filled primitives, `DISTAN 3000` and `PROJCT` with the angle
above. The IBM manual gives `PROJCT` a one-byte angle and the PG-640A manual a
two-byte integer; the driver sends the two-byte form only to a board it identified
as a Matrox board. With `S`, host-projected polygons go through `POLY` in a pixel
window, whose y axis counts up from the bottom of the screen. The OSD uses the same
pixel window, with `MOVE` and `TEXT`. `TEXT` delimits its string with
double quotes, so any in the OSD are sent as single quotes.

## Board interface

The LIB Shell runs on the board's TMS34010 graphics processor. The host reaches it
through a window at the board's segment; the board decodes 8 KB or more there
(Matrox's Windows 3.1 driver maps 12 KB, with a 4 KB window into video memory at
1000h), and the driver uses the first 1 KB. That kilobyte begins with the same
communication area as the IBM PGC; LibShell's registers follow it: the processor's
host-interface address, data and control words at offsets 318h–31Eh, the FIFO data
entry at 320h, and the 8-bit ERROR register at 3B0h. Matrox's library source gives
the command and reply FIFOs 4,096 words each. Their counts, and a status word whose
bit 9 marks an unread error, are read through the host interface. A command is its
opcode word and parameter words, in the formats the *LIB Shell Command Reference*
gives; a FIXPT value is sent as 16.16, fraction word first, and vertex coordinates
are converted from their IEEE bits without floating-point arithmetic. At startup the
binding halts the processor briefly to check that two of its scratch registers keep
test patterns, as Matrox's `lsinit` does; if they do not, the driver looks for a
PGC-compatible board instead. Matrox's `iogeterror()` first waits for the command
FIFO to drain, sending a no-op each time, so a shell stalled on two unread errors can
hang it; `src/mtx_ls.c` reads the error register without waiting. Command words go
into the FIFO back to back, as Matrox's library (`IOPUTBUF.ASM`) and Windows driver
send them, since the FIFO is the board's own hardware. Each read through the host
interface interrupts the board's processor, so every wait (for FIFO room, a reply
word or a flush) pauses between polls by reading port 61h, as on a PGC, and reads the
error register, since the shell stops while it holds an unread error; errors it finds
are kept for the next `iogeterror()`. A shell that takes no word, or sends no reply,
for ten seconds is given up on, and the driver reports a communication timeout.

A PGC-compatible board takes commands through its 1 KB communication area: a
256-byte command FIFO at offset 0, a readback FIFO at 100h and an error FIFO at 200h,
each with a one-byte write and read pointer from 300h, the reset flags at 306h–307h
and the error-reporting flag at 308h. The driver switches the board to hexadecimal
commands with `CX`, sends each command in the form the IBM *Technical Reference*
gives (a PG-640A gets its own form where its manual differs, as for `PROJCT` and
`LUTX`), and keeps track of the board's read pointer, so it waits only when the FIFO
is full, and then until 16 bytes are free. It keeps its own copy of each pointer the
host owns (the command write pointer and the read-back and error read pointers)
rather than reading them back. Coordinates are Reals, 16.16 with the integer word
first; vertices are converted from their IEEE bits without floating-point arithmetic.

To find a board, `src/mtx_pgc.c` checks that the error-reporting flag, which the
board itself only reads, holds two test values. If the cold restart flag (306h) is 1,
a restart is still running its self-tests, and the driver waits up to 15 seconds for
the board to clear it. It then discards replies and errors left by a previous
program (a board whose read-back FIFO is full waits in the middle of a command), waits
for the board's command pointers to agree, and starts there. It sends `CX`, then
`COLOR 5Ah` and `FLAGRD 4`, which must read back 5Ah, then `COLOR A5h` and `FLAGRD 4`,
which must read back A5h; older replies are skipped, and none can pass both. A board
that answers is not restarted: the firmware acts on a restart flag at its next
vertical interrupt, so a restart landing among the commands that follow would garble
them.

A board that does not answer within two seconds gets a warm restart: the driver
writes 1 to the warm restart flag (307h), which, in the PG-640A manual's words, halts
command lists, DMA transfers and Self-test B and resets the FIFO pointers; the board
clears the flag when done. That matters on a PG-640A with its self-test switch on:
the last test of Self-test B exercises the FIFOs until the host writes this flag, so
the board answers no commands until then. The IBM manual lists the flag without
describing it, but the IBM ROM does the same: an interrupt handler that finds 307h
set resets all six FIFO pointers to 0, clears the flag and restarts its command loop.
A board that leaves the flag set for two seconds gets its old value back. The driver
then asks again, for ten seconds after an acknowledged restart and two otherwise. A
board that still does not answer gets a cold restart, which makes the ROM restart
from its power-up entry and clear both flags when initialization ends; that also
frees a board stuck in the middle of a command. After either restart, error reporting
is enabled again. A board that fails all of this is left with its error-reporting
flag restored, and the next address is tried. Memory that holds values but has no
board behind it takes about 16 seconds to give up on. At startup the driver reads the
displayed screen with `FLAGRD 5`, saves the board's LUT with `LUTSAV`, finds the
screen size, shows graphics with `DISPLA 0` and enables error reporting.

### IBM PGC on fast machines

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
is left on the PC's data bus, FFh or the value of the last port read. An XT never makes
accesses that close together; a 386 does. These findings come from
[PGCIMG](https://github.com/trguhq/pgcimg), which shows pictures on the same boards
and was tried on a 386 with an IBM PGC, a PG-640A and a PG-641; on that 386, about one
write to the IBM PGC in twelve was still lost at a spacing of 64 port reads. The
driver handles both, as PGCIMG does:

- **Spacing.** Port 61h is read twice before every access. If one access fails twelve
  times in a row, the count rises by a quarter, up to 16, and again every four more
  failures; after 256 writes with no further rise it goes back to 2, and waits twice as
  long before going back again if accesses then fail at once. `set PGCWAIT=n` (1 to
  1000) fixes the count instead.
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

## Platform notes

The *LIB Shell Command Reference Manual* documents no depth buffer or back-face
control, so the host rejects back-facing polygons itself: a polygon is drawn when its
normal points toward the eye's position, seen from one of its vertices. Without an
x87, native mode decides most facings with an integer object-space test instead of
emulated floating point (99.7% at key 1, 98.1% at key 2 in the recorder). A proven
error bound covers the fixed-point rounding and the float test's own rounding; facings
within it, near the silhouette or at thin pole caps, fall back to the float test, so
the submitted polygons are exactly those of the float test. Its speed on real hardware
has not been measured. DOS builds use normalized huge pointers, `_halloc`/`_hfree`,
long mesh counts, and DOS timing.

Matrox and TIGA share `drv_cpu.c` to detect 8086-class, 286, 386, and 486-or-later
CPUs, and one selection in `drv.c` (`drv_soft3d_select()`) picks their host kernel at
startup. A usable x87 selects floating-point host transforms; the presence probe works
with 8087/287/387-compatible instructions but does not identify the exact model.
Without an x87, 386-or-later CPUs use the separate 386 integer kernel and older CPUs
the baseline integer code. `NO87=1` forces integer transforms. `/FPi` keeps runtime
emulation for other floating-point work, including mesh generation.

LibShell reports each error as an 8-bit value in its error register and waits until
that value is read before reporting the next, so a shell with unread errors appears
to hang. The driver therefore services the register while waiting for `LSINQ`
replies between bounded command packets, so a stalled shell cannot fill its FIFO.
`ioflush()` discards unread replies, so the driver uses it only at startup and after
its last command, never between a command and its reply. One reply confirms a group
of polygon fills, and one the six per-frame model/view commands. The driver resends
`v3mdorg` and `v3vwrpt` each frame, because the manual does not say that `v3mdid`
and `v3vwid` preserve the origin and reference point. A fill color equal to the
previous one is not resent; the driver forgets the color after a clear, the OSD and
any error. Diagnostics name the operation and error bits.

The driver uses the whole 4,096-word (8,192-byte) command FIFO of the PG Series 1
and PG2 boards: a group is 145 fills, and in the recorder a key-1 frame needs 8
replies instead of about 270. The *Command Reference* does not state the size, but
Matrox's library source does (`FIFO_SIZE` in `IOLIB.H`, and the limit its `ioputw()`
checks against), and Matrox's own Windows 3.1 driver for these boards (`PGX1_8P.DRV`)
measures free space as 1000h words minus the FIFO count when it sends bulk data.
To use smaller groups, set `MTXFIFO` to a command FIFO size in bytes, from 256 to
8192, before starting the program: `set MTXFIFO=256` gives four fills a group, at
most 228 bytes in flight and 58 replies a frame. Other values are rejected. A larger
group means that more fills are drawn before a recoverable error is reported; the
frame is retried either way. `MTXFIFO` does not affect PGC boards, whose transfer
waits for room in their 256-byte FIFO.

At startup the driver first discards errors and Read FIFO words left by a previous
program, waiting for a short quiet interval in case a stalled shell resumes, and
prints a warning on stderr if it discarded anything. A board that keeps replying past
a word limit or the deadline is abandoned.

Reply polling reads the board before the clock, so ready words cost no clock call. A
ten-second deadline covers all the waiting of one reply; only forward `clock()` steps
count, so a backward step (DOS midnight) neither ends a wait early nor restarts it.
Short malformed replies are drained, while oversized replies or timeouts abandon
communication.

A recoverable error during a native geometry packet can retry the frame with host
transforms once a valid error reply has been drained; this recovers only if the 2D
color and fill commands work. Communication failures and errors in that shared
drawing path cannot be fixed by changing the transform mode.

A PGC reports numbered errors through its error FIFO, which the driver drains
whenever it waits; a board whose error FIFO is full stops taking commands. The driver
confirms a PGC frame with `FLAGRD 4` once after its fills and once after the OSD,
since the board answers only after running every earlier command; after the fills,
the answer must be the fill color last set. Range (1),
overflow (4) and area-fill (10) errors in a native frame retry it with host
transforms, as for LibShell; other errors, errors in host-projected frames, and a
board that takes no command or sends no answer for ten seconds stop the program; an
error message gives the manual's number for the error.

Cleanup restores the palette, its LUT selection, the plane mask read with `LSINQ` 88
(a shell without that index keeps its mask) and the error-reporting policy while
communication still works, and sends no more board commands after communication is
abandoned. On a PGC, cleanup restores the LUT saved at startup (`LUTINT 255`) and
the screen shown then (`DISPLA`), and waits up to two seconds for the board to take
them; an IBM PGC must also show the switch in its display flags at 30Ch–30Dh within a
second, and is asked once more if not. It then returns the board to ASCII commands
(`CA`) with its earlier error-reporting flag, and leaves the firmware a sixth of a
second to finish the display switch before returning to DOS. If the board stopped
answering while it showed graphics, the PC's text may be hidden behind them, so
cleanup sets the cold restart flag: the board starts afresh on its text display,
without switching the PC off, and the program says so on stderr.
Ctrl-C and Ctrl-Break set a flag through INT 23h instead of ending the program inside
DOS; the event loop then exits through the same cleanup as Escape, so board emulation
is restored. From DOS 3.1, critical disk errors (INT 24h) fail the
DOS call instead of prompting on an invisible screen.

## Validation

See the [Matrox checks](testing.md#matrox-libshell-and-pgc). Native validation
requires the board and Microsoft C 7 or OpenWatcom. The LibShell binding follows
Matrox's binding source and the Command Reference's formats, but its register
accesses, the presence test and the startup quiet interval still need the board to
confirm, as do the INT 23h exit path and the speed of grouped checkpoints and integer
culling. So does the native perspective: if the globe's size or position changes by
more than a pixel when `S` switches modes, LibShell's projection differs from the PGC
formula above.

The PGC path follows the IBM *Technical Reference*, the IBM ROM and the PG-640A
manual, and its access methods follow PGCIMG, which works on a real IBM PGC in a 386
and a PG-640A; testglobe itself is tested against simulated boards and a command
recorder only. Hardware still needs to confirm the communication-area probe and the
switch to hexadecimal commands, the spacing and checking on a fast machine and what
they cost per frame, the IBM display flags and the cold restart after lost contact,
the Matrox identification and its `LUTX` and two-byte `PROJCT`, whether a PG-1280's
`RESETF` viewport is its whole screen, the frame synchronization's speed, and the 3D
projection, which `S` should leave unchanged in size and position. Screens above
640 × 480 are tested only in the recorder. The 4,096-word FIFO default still needs a
LIB Shell board to confirm it; `set MTXFIFO=256` restores four-fill groups if it
misbehaves.
