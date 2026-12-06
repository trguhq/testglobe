# Testing

These host checks compile the production code on a modern system and verify geometry,
software-rendered pixels, graphics API arguments, input, and resource cleanup.
Separate [WebGL checks](#webgl) cover the browser frontend's data, geometry, rendered
pixels, and controls. For application builds, see [Building](build.md). GitHub's source
archives leave out the `tests` and `downloads` folders, so clone the repository to run
the tests.

## Requirements and quick start

Run commands from the repository root. The native C runner requires:

- Python 3.8 or later.
- A C compiler accepting GCC/Clang-style options, with AddressSanitizer and
  UndefinedBehaviorSanitizer support. `CC` selects the compiler; the default is `cc`.
- A POSIX host and filesystem supporting FIFOs, symbolic links, and hard links.
- `nm` with `-S` output containing GNU-style address, size, type, and symbol fields.
  Other `nm` formats, including platform-specific variants, are not interchangeable.

These are host-test requirements; the runner is not intended for the historical
DOS, Windows, Macintosh, or Unix toolchains used to build the application.

```sh
python3 tests/run.py
```

Additional options may be combined:

| Option | Additional checks | Extra requirements |
| --- | --- | --- |
| [`--ogl-contract`](#opengl) | OpenGL/GLUT calls and software texture pixels | None |
| [`--amiga-ogl-contract`](#amiga-opengl) | MiniGL submissions and Amiga window/context lifecycle | None |
| [`--igl-contract`](#iris-gl) | IRIS GL calls and software texture pixels | None |
| [`--xgl-contract`](#sun-xgl) | XGL calls with real X11 windows and events | X11 development files, Xvfb, and an `xvfb-run` that keeps stderr separate |
| [`--tiga-contract`](#tiga) | TIGA calls, embedded-module loading, arithmetic, and recovery | None |
| [`--tiga-sdk /path/to/sdk`](#tiga) | TIGA checks plus compilation against original SDK declarations | TIGA host headers |
| [`--dos-cpu`](#tiga) | Shared Matrox/TIGA CPU-probe instruction and stack checks (`--tiga-cpu` remains an alias) | Python `unicorn`, GNU `as` and `objcopy` |
| [`--gdi-contract`](#windows-gdi) | Win16 startup, GDI calls, and messages | None |
| [`--qd-contract`](#quickdraw) | System 7 startup, Toolbox calls, and events | None |
| [`--ami-contract`](#amiga) | Amiga window/fullscreen lifecycle, native/RTG graphics calls, events, and executable resources | None |

With all prerequisites installed, run every native group with:

```sh
python3 tests/run.py --ogl-contract --igl-contract --xgl-contract \
  --gdi-contract --qd-contract --ami-contract --amiga-ogl-contract \
  --tiga-contract --dos-cpu --tiga-sdk /path/to/tiga
```

Exit status zero means all requested checks passed. `PASS` lines identify completed
checks; `SKIP` identifies an optional group that did not run. The baseline needs no
vendor graphics SDK. An intentionally injected application failure can be a passing
test when the runner verifies its expected exit status and diagnostics.

## Cross-built executable checks

The Linux cross-builds compile real target executables in addition to the host
contract tests. After building them, inspect their executable headers and embedded
data with:

```sh
python3 tests/cross_binary.py \
  --gdi build/cross/gdi/testglob.exe \
  --quickdraw build/cross/quickdraw/TestglobeQD.bin \
  --tiga build/cross/tiga/testglob.exe \
  --matrox build/cross/matrox/testglob.exe
```

Each argument is optional. The inspector checks DOS MZ loading and relocation
bounds, Windows 3.0 NE segments/imports and on-demand resources, Macintosh MacBinary
and resource-fork structure, all required Earth-map bytes, and the embedded TIGA
module's bounds and CRC. It does not execute graphics calls or establish CPU/ABI
compatibility. The GDI build also verifies its NE format and Earth resources before
reporting success.

## What the host checks establish

Compilation uses strict C89, warnings, ASan, and UBSan, with undefined behavior
handled as fatal. `NO_SINF` selects the C89 math path; the runner does not replay
every Makefile target's compiler options.

Each requested driver contract also compiles its production source files as separate
translation units. This catches dependencies accidentally supplied by a fixture that
includes a driver `.c` file. These checks use the same recorder declarations as the
behavior tests; they do not substitute for compiling with the native SDK and linker.

Most legacy API declarations come from test fixtures; the optional TIGA SDK check
uses supplied vendor headers. Call recorders check submitted arguments and
simulated outcomes. They do not implement the original graphics libraries, establish
native binary ABIs, or verify hardware rendering. Host integer and pointer widths,
byte order, and calling conventions remain those of the host, even when
segmented-driver keywords are removed for compilation. Platform-specific validation
requirements appear below.

OSD meanings are defined under [Status messages](usage.md#status-messages).
The tests check those states against actual submission, fallback, and failure paths,
rather than only checking the user's toggle settings.

## Baseline coverage

### Earth data

The runner builds `src/e_bin.c` and checks deterministic regeneration against the
supplied `src/e_saved.c`. Missing, truncated, and oversized chunks must preserve an
existing output. Input aliases, symbolic links, directories, FIFOs, and occupied
temporary or backup paths must fail promptly without changing files. Changing the
shared chunk size without updating the binary layout must reject generation; stale
generated readers must also fail compilation.

`tests/earth_data.c` compares every embedded byte with the binary maps and checks
invalid reads, 16 KiB chunk seams, and 64 KiB boundaries. It also runs from an empty
directory to verify that runtime map files are unnecessary. Object symbols verify
the 16 KiB per-array limit and inclusion of only `EARTH_32` and `EARTH_64` in Matrox
and TIGA builds.
`tests/earth_reference.h` reads the binaries for expected colors; the application
does not use that test-only file I/O.

`tests/ami_pack.py` checks the Amiga packer without an SDK. It compares all embedded
chunks and resource IDs with the canonical data, preserves loadable hunks and
unrelated debug records, and verifies that repacking does not duplicate maps.
Malformed hunks, Kickstart 2.0 relocation records (`HUNK_RELOC32SHORT` and
`HUNK_DREL32`), incorrect map lengths, and input/output aliases must fail without
replacing a valid output; ordinary 32-bit relocations still pack. These checks run in
the baseline suite and can also be run directly:

```sh
python3 tests/ami_pack.py
```

The generated classic Workbench tool icon is checked for its file structure and
32 KiB stack request.

### Geometry and shared interfaces

Shared palette helpers are checked in both the flat and segmented helper builds.
Tests compare small-palette mixtures with an exhaustive reference, require larger
palettes to improve on or equal the previous nearest-two method, and verify exact
colors, nearest solid entries, invalid inputs, and all ordered-pattern levels.

- OpenGL indexed strips and separate pole triangles, XGL RGB strips, IRIS GL indexed
  strips, and GDI/QuickDraw quad batches are checked at all five resolutions. Checks
  compare primitive tuples, palette bytes, outward winding, pole geometry, shared
  vertices, packet and UV seams, and texture dispatch where supported.
- `tests/quad_batches.c` checks individual and batched traversal for GDI and QuickDraw.
  At key 5 it verifies 2,048 packets and 131,072 quad patches, with at most 130 vertices
  per packet. Scoped sequence/row metadata must identify adjoining bands, disappear
  after the callback, and reset on a new tile or interrupted traversal. EARTH_32
  permits 561 new transforms instead of 1,056. Driver defaults are checked alongside
  resolution changes.
- The independent-triangle reference uses `tests/tri_mode.h`. Normal builds select
  `TRI`, `TRISTRIP`, or `QUAD` in driver headers, not through command-line defines.
- `tests/cull_bands.c` compares CPU band culling with an independent triangle-facing
  calculation for OpenGL strips/caps, retained TRI, IRIS GL, and XGL. It checks
  all five resolutions, seam and pole views, grazing boundaries, custom radii and
  latitudes, and exact winding, colors, and UVs.
- `tests/driver_api.c` checks supported declarations, rejects unsupported callbacks,
  and checks XGL's distinct RGB/UV signatures. Plural `globe_draw_*` traversal names
  and singular `drv_draw_*` callbacks are checked as separate interfaces.
- Custom latitude counts sample the full source map. Nonfinite radii must preserve
  an existing valid mesh and return a failure result. Native floating-point drivers
  accept radii above 1,000; bounded drivers reject requests above their own limits
  before replacing a valid mesh. Compiled paths borrow indexed
  map spans; resource-backed builds populate final color storage directly. Generated
  UVs and packet-local RGB expansion must match the original mesh reference.

### Shared utilities and configuration

`tests/driver_helpers.c` exercises flat OpenGL and segmented GDI configurations:
strip splitting with even overlap and odd limits, UV triangle parity, quad packet
bounds and packing, invalid inputs, key handling, FPS toggling, debug metadata,
bounded dragging, zero-sized windows, and large elapsed-time rotations. Shared-service
checks cover allocation bounds, handle release, bounded status messages, empty-scene
OSD, and completed-presentation timing that includes time between native events.
FPS checks cover prompt subsecond samples, bounded averaging windows, coarse clock
ticks, and slow-frame, reset, and failure transitions.
Elapsed-clock checks include backward adjustments without a long freeze. Quad stream
helpers validate consecutive successful packets and explicit resets; strip-range
checks preserve winding independently of native color/UV packing. The shared texture
size search must evict optional caches once, halve to 32 pixels, honor a capped
start, stop on non-memory failures, and announce only reduced sizes.
Configuration checks cover platform and architecture defaults, conflicting settings,
Amiga's FLAT/no-texture configuration, and explicit errors for unsupported legacy drivers.

`tests/recovery.c` injects failures into each scene-allocation stage in compiled-map
and resource-backed builds. It checks bounded retries, restoring or reducing the
resolution, empty-scene recovery, no-op revision handling, direct resource loading,
reduced-latitude compaction, exact retained allocation sizes, and aborted traversal.
Console diagnostics describe committed meshes only; GUI builds remain silent.

`tests/tex_take.c` verifies ownership transfer of the software texture base image,
all nine lower-mipmap allocation failures, invalid dimensions, and the retained
copying interface for borrowed input. Every adopted allocation must be released
exactly once, including partial-construction failures.

## WebGL

### Commands and requirements

Palette verification requires Python 3. The data and geometry checks require Node.js
18 or later, with no npm packages, browser, or server:

```sh
python3 web/gen_cmap.py --check
node tests/web.mjs
```

Browser checks require Python 3.10 or later, the Python Playwright package, and
Chromium. Install them in a suitable Python environment if needed:

```sh
python3 -m pip install playwright
python3 -m playwright install chromium
python3 tests/web_browser.py
```

The browser test starts its own HTTP server at the repository root. It selects
`CHROMIUM_BIN`, then `chromium` or `chromium-browser` on `PATH`, then Playwright's
installed Chromium. These checks run separately from `tests/run.py` and add no native
application build dependencies.

### Coverage

- **Canonical data:** the generated palette matches `src/e_cmap.h`; fetched bytes
  match every `data/*.bin` map. Tests reject unsupported widths, HTTP failures,
  incorrect chunk sizes, and partial or cancelled loads.
- **Geometry:** all five resolutions match the native triangle topology, including
  nondegenerate pole triangles, outward winding, strip-restart parity, index bounds,
  and UV coordinates. CPU band ranges are compared with a per-triangle reference;
  rendered comparisons permit bounded silhouette-only rounding differences.
  The frontend retains no global map-data cache.
- **Browser rendering and controls:** the browser checks exercise the production
  page, canvas output, resolution selection, texture/rotation/OSD/FPS/culling controls,
  resetting the view, dragging, resizing, and touch input.
  A mutation observer verifies that animation does not rewrite unchanged controls
  or status text when FPS updates are disabled, with the OSD visible or hidden.
- **Recovery:** browser checks cover unavailable WebGL, failed map requests,
  resolution fallback, competing requests, texture failure and reduction, resize
  retry, retained resources after failed GPU uploads, and context loss/restoration
  when `WEBGL_lose_context` is available.
  A failed base-level texture upload must be checked before mipmap generation so an
  out-of-memory error still selects a smaller image without changing globe detail.

### Validation limits

The browser checks exercise a real WebGL implementation, which may use a software
renderer in headless environments. They do not establish hardware acceleration,
cross-browser compatibility, mobile performance, or availability of the public demo.
Manual browser checks remain useful for graphics drivers, accessibility, and touch
behavior on physical devices. The frontend requires WebGL 2 and has no WebGL 1 path.

## OpenGL

### Command

```sh
python3 tests/run.py --ogl-contract
```

### Coverage

- **Formats and palette:** RGBA32, RGB24/RGB16, 3/3/2 RGB, and color-index8;
  precision before buffering; color index over RGB with fewer than 12 bits, and
  shallow RGB only without an index visual; unknown alpha queries; missing depth
  buffers; exact palette installation and index-byte facets. Classic GLUT's `rgba`
  alpha requirement and FreeGLUT's interpretation are modeled separately so both
  select RGB fallbacks correctly. Separate builds model four GLUT headers: API 4 with
  display strings, GLUT 3.7 (API 3 with Xlib implementation 15, display strings),
  GLUT 3.2 (API 3 with the availability query only), and FreeGLUT. Without display
  strings each distinct mode is probed once; FreeGLUT creates no probe windows, only
  the window it uses, replacing a shallow RGB window by color index.
- **Geometry and caching:** latitude strips and one polar-cap triangle batch are
  compared with the TRI reference at all resolutions, including provoking colors and
  UVs. Every strip and batch, including those compiled into lists, must set its first
  color before its first vertex and never repeat the current color. Display-list
  checks cover the enabled default, `d`/`D`, redraws, deletion, immediate drawing
  while disabled, lazy rebuilding, and resolution/texture changes. `c`/`C`
  temporarily disables lists while preserving the saved `d` preference; IRIS GL
  objects are also bypassed and reused when culling is turned off.
- **Synchronous queries and clears:** each steady frame makes exactly one
  `glGetError`, no `glIsList` (only after compiling), no texture-state queries (only
  after enabling), no matrix-mode query, and no GLUT glyph or width calls once glyph
  lists exist. It clears once, or not at all under the full-window software raster,
  including while a texture failure is latched.
- **Compatibility and failures:** OpenGL 1.1 declarations and object imports are
  checked. Display strings are imported only by the API 4 and GLUT 3.7 objects. GLUT
  headers without display-mode availability queries use one RGB, double-buffered
  window request, including old headers without display strings.
  Base-image uploads and bilinear minification require no later GL entry points.
  Allocation, compilation, validation, and execution failures must delete bad lists
  and draw complete immediate geometry without retrying failed caches every frame. A
  one-time list-call error, and a native texture draw error, must be caught by the
  frame's single error check and redrawn without the list or texture before
  presentation, with `d`/`t` retry. Texture creation, upload, and transfer failures
  must release failed state, draw flat colors, and allow off/on retry. A lost object,
  binding, or enable is injected when the texture is enabled, where it is checked.
  Native and software allocation-pressure profiles select smaller usable images;
  non-memory upload errors stop retries. Invalid or undersized texture limits fail
  without uploading. Both minification and magnification stay bilinear across toggles.
  Failed traversal with OSD disabled and autorotation enabled must show diagnostics
  without self-scheduling another failed frame; explicit input can retry.
- **Window lifecycle and controls:** early probe and window redraws verify a safe
  display callback before rendering is ready, including Apple's GLUT ordering.
  Checks also cover probe cleanup, final size, FPS toggling, right-button metadata,
  OSD status/help order, and omission of unavailable visibility counts.
  GLUT font tiers, measured wrapping, and full-glyph bounds are checked at small,
  normal, large, and tiny window sizes. Glyph lists must be built once per font
  size, and every `glCallLists` byte must name a glyph of the font used for
  measuring; cached help wrapping must follow width changes. Unavailable or failed
  glyph lists fall back to direct glyphs.
- **Software texturing:** OpenGL adopts only the base image and samples it bilinearly,
  including strongly minified triangles; IRIS GL retains trilinear mipmaps.
  OpenGL presents the rasterizer's index bytes directly;
  transferred bytes match every framebuffer index, including on 64-bit hosts.
  Nondefault unpack/transfer state must be restored.
  Software texturing bypasses display lists, and both raster-cache policies are
  exercised. Its internal CPU culling must produce the same bytes as the full
  traversal at every resolution and several views, while `c` keeps its setting.
  Numerical pixel checks are described under [Shared software pipelines](#shared-software-pipelines).

### Native validation

Actual OpenGL rendering and availability of color-index visuals require GUI checks
with the installed GL implementation. Apple SDK compilation and Cocoa/GLUT event-loop
behavior require macOS; the host recorder checks callback ordering without implementing
that event loop. Display-list bitmap glyphs, format selection without probe windows,
and the single per-frame error check were compared with the previous driver under
Mesa and FreeGLUT 3.4 on Xvfb; SGI GLUT 3.7 (IRIX, Solaris) and Apple's GLUT still
need native checks of glyph lists and format probing.

## Amiga OpenGL

### Command

```sh
python3 tests/run.py --amiga-ogl-contract
```

The host recorders need neither VBCC nor the MiniGL SDK. Native cross-compilation
uses the [Amiga OpenGL build instructions](opengl.md#amiga-opengl).

### Coverage

- **MiniGL geometry:** the recorder models one flat color per native submission.
  Tests compare facet colors, winding, and UVs across all five globe levels, the
  longest latitude strips, odd-start color runs, and pole triangles. Submissions
  must remain within the configured native vertex-buffer limit.
- **Material and caching:** texture creation and failure status, context recreation
  and reupload, textured display lists, and flat-colored list bypass. Native OSD
  text must follow presentation so it remains visible.
- **Amiga integration:** runtime library/dispatch validation, window creation,
  keyboard and mouse events, resize/recovery, the shared `timer.device` E-clock and
  its `CurrentTime` fallback, and context/bitmap/window/library/device ownership. Presentation bounds follow the allocated RTG bitmap even if the
  window dimensions change before resize handling.
  Resident-font selection, oversized/missing-font fallback, restoration, and
  status/help separation are checked across window sizes.

### Native validation

The recorder validates application logic and API arguments, including selected
PiStorm3D limitations; it does not implement MiniGL or a VideoCore GPU. Compile and
link with the matched V29/ABI 5 SDK using VBCC separately. Actual PiStorm3D execution
must verify shared-library calling conventions, rendering, RTG presentation,
window resize, and GPU resource recovery.

## IRIS GL

### Command

```sh
python3 tests/run.py --igl-contract
```

### Coverage

- **Geometry and transforms:** all resolutions and the key-3 default; triangle-mesh
  winding, centroid-derived provoking colors, UVs, matrix composition, and OSD state
  restoration. Key 5 submits 1,278 meshes and 263,676 vertices, with 1,026-vertex interior
  bands and separate pole triangles. The recorder models IRIS GL's implicit projection
  matrix behavior. Flat meshes must set a color before each first facet's last vertex
  and then exactly once per change of Earth index, never before the third vertex.
- **Frame state:** native frames clear once, software frames not at all (their
  `lrectwrite` replaces the window), and a failed software attempt clears once
  before its flat fallback. The default build never enables or clears a z-buffer; the
  `IGL_ZBUFFER=1` build uses one where present and clears it only with `czclear`.
  Only the software path reads matrices back. With native texturing, a frame binds
  the texture once and the OSD unbinds it once, with no rebind; without the OSD the
  binding persists.
- **OSD layout:** native font-height and string-width measurements bound complete
  glyphs, suppress text wider than the window, and prevent status/help overlap. The
  OSD must leave the model-view and projection matrices bit-identical without
  `getmatrix`, measure each glyph once per font height with one-character
  `strwidth` calls, and reuse the help-text wrap until the width or font changes.
- **Formats and textures:** RGBA32/RGB24/color-index8, double buffering at 12 or more
  RGB bits (5/5/5 and 4/4/4 against 8/8/8 single), precision below that (4/4/3, and
  an Entry's 1/2/1 against 3/3/2), unknown alpha, palette installation/restoration,
  absent depth buffers, packed texture words, missing capabilities, and native
  texturing on affine hardware and with older headers, where `scrsubdivide` must not
  be called. `GD_TEXTURE` is queried once; the `capabilitylost` profile changes the
  answer afterwards and requires native texturing to continue without another query.
  API and software-texture profiles cover all five resolutions and both raster-cache
  policies.
- **Input:** keyboard, tied mouse samples, focus, resize, overflow, Escape, and window
  quit. Missing or reversed mouse samples must neither block nor consume later
  keyboard/window events.
- **Process and signals:** `foreground()` precedes `winopen`. Under the host's
  strict-C89 `signal()`, which resets handlers on delivery like IRIX 4, repeated
  SIGTERMs must find the handler re-armed; SIGHUP ignored before startup stays ignored.
  A pending signal stops the loop before it reads queued input or renders; a signal
  raised inside a blocking `qread` ends the loop at the next `TIMER0` heartbeat. Both
  paths must restore the palette (color-index profile), window, and previous
  handlers before the signal is re-raised with its default action.
- **Recovery and status:** unavailable geometry objects fall back to complete direct
  drawing; both identifier-allocation and newly compiled-object validation failures
  are latched to avoid repeated failed work. Previously valid objects that disappear
  can be rebuilt. Failed traversal forces diagnostics with OSD disabled and suspends
  automatic retries until input requests another attempt.
  Recoverable texture failures invalidate incompatible caches, draw flat colors,
  preserve the requested toggle, and allow a retry. Status checks distinguish API
  submission from application software rendering.

### Native validation

The recorder's declarations are checked against the SGI guides and 1990 reference;
optional subdivision constants are test-local tags. Native IRIX 4.0 builds must
validate the 32-bit ABI, packed pixel transfer, fonts, window manager, and graphics
hardware. IRIS GL texture and pixel-transfer calls return no success value, so checks
of submission and observable failures cannot detect silent library or hardware errors.
Hardware checks still needed: limb pixels without a z-buffer (against an
`IGL_ZBUFFER=1` build), affine texturing at key 1 on a VGX, double-buffered 4/4/4
dithering, and whether `qread` returns on a signal and `TIMER0` reaches an unfocused
window.

## Sun XGL

### Command

```sh
python3 tests/run.py --xgl-contract
```

### Additional requirements

Install X11 development headers/libraries, Xvfb, and `xvfb-run`. Set
`XGL_TEST_CPPFLAGS` and `XGL_TEST_LDFLAGS` for nonstandard X11 locations. The driver
uses real X11 windows and events under Xvfb; XGL calls use a host recorder.

Several modes compare the program's standard error exactly. Debian's `xvfb-run` runs
the program with `2>&1`, which merges standard error into standard output, so those
comparisons fail (first at the `stagefail` mode) even though the program's own
checks pass. Use an `xvfb-run` that leaves standard error alone, for example a copy
with that redirection removed placed earlier on `PATH`.

### Coverage

- **Geometry and formats:** the key-3 default, all resolutions, RGB facet/strip
  packets, model/view transforms, clipping, and single/double buffering. Separate
  RGB and UV callbacks preserve flat colors and texture coordinates; textured facet
  metadata is white for XGL's REPLACE operation.
- **Textures:** packed pixels, mipmap settings, and the native three-row/two-column
  orientation matrix, including identity rotation and zero translation. Recoverable
  failures must release partial resources, draw flat colors, preserve the enabled
  request, and allow retry. Nonrecoverable and unrelated errors remain fatal.
- **Setup and submission:** one `xgl_inquire()` before the window raster, a viewable
  window with backing store refused before two buffers are requested, ASTI for the
  globe and ASAP for the overlay, and no clear, text, or buffer switch while globe
  strips may still be held. CPU culling starts on. Each pass writes one
  length-preserving model matrix, checked against XGL's documented row-vector
  rotations and against the culling oracle's eye position.
- **Sun ZX and diagnostics:** the `leo` profile reports `Sun:LEO`, point-samples both
  texture filters, and shows `texture on (software)` with its notice. Other profiles
  keep trilinear/bilinear filters. `TESTGLOBE_XGL_NOCHECK` turns argument checking
  off, and `0` keeps it on. Error diagnostics include the object, operands, type, and
  category, and stay readable with an empty error ID.
- **Input and cleanup:** X11 keyboard, mouse, resize, Escape, and window-manager close.
  Status checks track current-frame use; XGL's internal software rendering is not
  reported as application software texturing.
- **OSD layout:** native extent queries with proportional widths and negative bearings,
  wrapped status/help at small sizes, long unbroken words, and tiny-window guards.
  The help wrap is reused until the width, font size, or text changes.
  Resize selects 10/12/16-unit stroke text. A successful empty culled frame must
  retain valid texture resources for subsequent nonempty frames.

### Native validation

`tests/xgl_record/xgl/xgl.h` uses manual-derived declarations and test-local symbolic
values. The Sun SDK/runtime on Solaris is required to validate the real ABI, pipeline,
and graphics output; the real X11 activity in these tests does not exercise XGL itself.

## Matrox LibShell and PGC

### Commands

The driver recorder, the LibShell binding test and the PGC command test run with the
baseline checks. They need no Matrox library or headers: the driver's LibShell calls
are declared by `src/mtx_ls.h`, and DOS and board calls are recorded, with compiler
pointer keywords removed for host compilation.

### Coverage

- **LibShell binding:** `tests/mtx_ls.c` drives `src/mtx_ls.c` against a simulated
  host window and processor. Every call the driver uses must send the Command
  Reference's opcode and parameter words; FIXPT values are 16.16, truncated toward
  zero and saturated, and 200,000 vertex floats must decode without floating point
  to the same words. Counts go through the host interface with the third read kept,
  known FIFO room is reused, and no word enters a full FIFO. Waits must pause between
  polls and read the error register, keeping an error that stalls a full FIFO for
  `iogeterror()`; a shell that takes no word, or sends no reply, must be given up on
  after ten seconds, and a flush that makes no progress after two. Reads,
  non-blocking error reads that clear the ERROR register, the
  C600h/C640h/CE00h/CE40h segments and `PG1281` in hexadecimal with or without `0x`,
  the halted presence test with its restoration, and silence without a board are
  checked too. When the presence test fails on PGC memory, the four words it wrote
  must be restored, and memory with an IBM PGC's marks must not be written at all.
- **PGC commands:** `tests/mtx_pgc.c` drives `src/mtx_pgc.c` against simulated
  communication areas at C6000h and C6400h, with firmware that parses hexadecimal
  commands by the IBM reference's lengths, switches between ASCII and hexadecimal
  modes on `CX` and `CA`, answers `FLAGRD` (flag 4 with the current color), waits for
  room for a reply, and reports injected errors. Opcodes, parameters, Reals (integer
  word first, saturated), 4-bit `LUT` components, quoted `TEXT`, a solid `AREAPT`,
  `LINFUN` and `LINPAT` must match the reference, and Matrox boards' `COLMOD` the
  PG-640A manual. Writes must wait for room across the pointer wrap, a full error FIFO that
  stops the board must be drained, and a board that stops taking commands must end
  communication by the deadline without overrunning the FIFO. The probe must send
  `CX`, `COLOR 5Ah`/`FLAGRD 4` and `COLOR A5h`/`FLAGRD 4`, reject plain memory and an
  empty address, restoring the flag it tested, and find a board at C6400h. Simulated
  Matrox boards of types 2 and 0 that answer `FLAGRD 30` must get `LUTX` and the
  two-byte `PROJCT`; a board that does not answer must get `LUT` and the one-byte
  angle, and a board with IBM's self-test results must count as an IBM PGC, and not
  be asked, whatever its type byte reads. `FLAGRD 21` must return the viewport's four
  Ints, with the `FLAGRD 4` behind it read too; a board without flag 21, which
  answers only that `FLAGRD 4` and reports error 1, must be known within two seconds
  with its error dropped and its replies in step, and a silent board must fail. Closing must let queued commands run, restore ASCII mode and error reporting,
  and leave a sixth of a second for a display switch.
- **PGC timing and restarts:** simulated time counts port reads and accesses, and
  restart flags and display flags change only at vertical interrupts. In a fast-host
  model the board's processor runs only after the host has left the bus alone for a
  while, as HOLD stops it during host accesses; the probe, a FIFO wrap and a `FLAGRD`
  reply must still complete, so every wait must pause between polls. A board that
  answers must not be restarted. One that does not must get a warm restart, which
  ends a PG-640A's endless Self-test B5 and a command left unfinished, and then a cold
  restart, which frees one that ignores the warm restart flag (giving that flag its
  old value back). A cold restart in progress must be waited out, giving up on one
  that never ends and finding the next board, and a board waiting for room in a full
  read-back FIFO must go on once stale replies are discarded.
- **PGC bus faults:** the simulator can cut accesses short as a fast PC does: those
  within three cycles of the last one, a fifth of all accesses at random, or bursts of
  4, 16 and 32 in a row; a lost write never reaches the area, and a failed read
  returns FFh, the port value or a random byte. Under each model the board must run
  exactly the bytes sent, including those whose values a failed read returns, with no
  byte written over before the board ran it and no error reported. Close spacing must
  raise the number of port reads from 2 to 3; random failures must leave it at 2 and
  checking full. On a clean bus, writes must be checked lightly once 2,048 have stuck,
  and fully again after the first failure. A command read pointer read as FFh while
  the board is slow, or beyond what was sent, and a read-back write pointer claiming
  replies not asked for must not be believed; error codes a misread pointer claims
  must not be reported; and a host read pointer ahead of the board's must step back.
  `pgc_set_spacing()` (`PGCWAIT`) must hold its value whatever happens, and 0 must
  restore adaptive spacing.
- **PGC search:** with plain memory at C6000h, the caller's notice must come once,
  after two seconds, and its cancel hook must end the search within a second,
  restoring the flag the test changed; without the cancel, the whole search must run
  with one notice. A board that answers at once must be found without a notice, and
  the hooks must play no part in waits after the board is found.
- **PGC display switches:** an IBM PGC's display flags must confirm `DISPLA`, which
  must be sent again when the simulated board ignores it, and a board that stops
  answering while it shows graphics must get a cold restart back to its emulator
  display when communication ends.

- **Geometry and palette:** both resolutions, indexed colors, command arguments,
  triangle/quad statistics, and cleanup. Independent view-space facing tests check
  every expected fill and cap count at several noncardinal poses; caps must appear
  whenever a pole is in view. The native recorder requires the 3,000-unit viewing
  distance, a window with the viewport's aspect, and a projection angle whose screen
  scale under the PGC formula is within 0.5% of the host camera's. Without an x87, every facing the integer culling test decides,
  at 81 poses including cardinal ones, must equal the float test, and the integer eye
  must stay within its assumed error (2/16384 in direction, 7 Q4 units in position)
  at every integer-degree pose.
- **Software transforms:** LibShell is the default; `S`/`s` selects host transforms
  while keeping indexed LibShell polygon filling. An independent perspective camera
  checks orientation, integer-degree rotation, screen coordinates within 1.5 pixels
  and viewport bounds. Packet checks match every fill to its quad in order, verify
  the packet vertices against the mesh, and require each mesh vertex to be
  transformed and projected once per frame. CPU profiles exercise baseline, 386 and
  floating-point dispatch, including 8086/8087 and 286/287 combinations, each through
  the whole contract. The `absent` profile requires initialization to stop before any command
  when neither a LIB Shell nor a PGC-compatible board answers. The OSD reports actual
  selection and failed requests; the help keeps `S` visible.
- **Packets:** the recorder counts command bytes from the manual's formats since the
  last completed reply and requires at most 8,124 in flight with the default
  4,096-word FIFO, one checkpoint per group of 145 fills and per model/view group, and
  no repeated fill color while the board's color is known. The `fifo256` profile sets
  `MTXFIFO=256` and requires four fills and at most 228 bytes. `MTXFIFO` values from
  256 to 8192 must give groups of (bytes − 32) ÷ 56 fills, and others, including
  non-decimal ones, must be rejected.
- **Screen sizes:** the `1024x768` and `1280x1024` profiles run the whole LibShell
  contract with `LSINQSYS` reporting those sizes: viewport, world window, projection
  angle (whose PGC-formula scale must stay within 0.5% of the host camera's), raster
  font, OSD positions and host-transform screen bounds all follow the reported size.
  `bad-resolution` (800 × 400) must stop initialization naming the size. `pgc-1280`
  sizes a Matrox PG-1280-style board from two agreeing `RESETF` viewports;
  `pgc-badview` keeps 640 × 480 when the viewport does not start at 0,0, and
  `pgc-viewdiffer` when the two answers differ, and `pgc-noflag21` for a compatible
  board without flag 21, asked only once. An IBM PGC must never be asked. Each PGC
  profile also checks the board name in the startup report.
- **PGC driver:** the `pgc`, `pg640a`, `pgc-startup` and `pgc-timeout` profiles
  record the driver's PGC commands with no LIB Shell board present. The board's LUT
  must be saved before the palette changes and graphics shown, all 256 entries must
  receive `earth_cmap`'s 8-bit components, and the viewport, fill mode, text
  alignment and projection must be set. Native frames must send the 3D window and
  rotations and fill world vertices with `POLY3`; host-transform frames must fill in
  the pixel window with y counted from the bottom, matched to their quads like
  LibShell packets. The OSD must name the PGC. Range, overflow and area-fill errors
  must retry the frame with host transforms and `S` must restore PGC transforms,
  while memory errors and errors from host-projected fills must stop the program. A
  rejected projection at startup must keep graphics with host transforms, and a board
  that stops answering must be reported and only closed at exit. Every PGC profile
  requires a solid `AREAPT`, `LINFUN 0` and a solid `LINPAT` after `RESETF`, before
  the LUT is saved, and `COLMOD 1` on Matrox boards only. In `pgc-cancel` the search
  must announce itself, Escape and then Ctrl-Break (through the installed INT 23h
  routine) must each end it, and initialization must stop with `Stopped looking for a
  PGC` before any command. In `pgc-outofstep`
  a `FLAGRD 4` answer other than the current color must stop communication, and
  `pgc-wait` must pass `PGCWAIT=16` to the PGC module before it opens the board.
  `PGCWAIT` values from 1 to 1000 must be accepted and others rejected. Otherwise
  Escape must restore the saved LUT and the display shown at startup through
  `pgc_show()`.
- **Replies and errors:** `ioflush()` discards unread replies, so the recorder fails
  any flush while a reply is outstanding. `LSINQ` word counts and payload ordering;
  short malformed replies are drained before failure, while replies longer than 16
  words abandon the connection. Ready words read no clock; one deadline covers every
  wait of a reply, and a backward clock step neither adds time nor restarts it.
  Timeouts and oversized replies must prevent further board commands during cleanup.
  Reply waits must pause between polls, and a shell the binding has given up on must
  fail at once, without waiting out the driver's own deadline.
- **Startup:** the `stale` profile leaves two latched errors (the second reported
  only after the first is read) and old Read FIFO words; startup discards them with
  a stderr warning. Endless stale data is bounded by count and deadline.
- **Error policy and recovery:** initially enabled and disabled reporting policies;
  opcode, parameter, board-memory, and overflow diagnostics; multiple errors while
  awaiting completion; palette, LUT selection, plane mask (`LSINQ` 88, optional) and
  policy restoration while communication is usable. Recoverable native 3D-packet
  failures retry through host transforms. Shared 2D drawing errors and communication
  failures retain their failure handling.
- **Input and exit:** keyboard restrictions and toggles, INT 33h polling, relative
  motion, left-button dragging, and right-button redraws. The `ctrl-break` profile
  runs the installed INT 23h routine and requires the event loop to leave through
  the board cleanup.

### Native validation

A PG Series 1 board running the LIB Shell, with Microsoft C 7 or OpenWatcom, is
needed to validate huge pointers, DOS timing, the LibShell binding's register
accesses and presence test, asynchronous timing, and graphics output. An IBM PGC or
Matrox PG-640A is needed to validate the PGC path the same way.

## TIGA

### Commands

```sh
python3 tests/run.py --tiga-contract
# Or run only the executable packer checks:
python3 tests/tiga_pack.py
```

The driver recorder, executable packer, and module arithmetic tests require no
vendor SDK. To also compile production units against the original TIGA headers, use:

```sh
python3 tests/run.py --tiga-sdk /path/to/TIGA
# Or set TIGA_SDK=/path/to/TIGA with --tiga-contract.
```

The runner accepts headers directly or under `include`, `INCLUDE`, or `TIGA/INCLUDE`.
It normalizes filename case and DOS EOF bytes in a temporary copy and removes
segmented pointer keywords for host compilation. Vendor headers are not committed.
This checks declarations, not the native calling convention.

The separate CPU instruction check needs the optional Python `unicorn` package and
GNU `as` and `objcopy`:

```sh
python3 tests/run.py --dos-cpu
# Or run only the instruction check:
python3 tests/dos_cpu.py
```

### Coverage

- **Mode and palette:** query-based selection of 640 × 480, eight-bit programmable
  256-color modes, preference for two display pages, exact Earth palette uploads,
  and restoration of available prior state. Missing drivers, old TIGA versions,
  invalid or incompatible modes, tiny command buffers, and failed primitive-library
  initialization must clean up safely; the recorder requires the display and palette
  to be restored before the error message is printed. `set_config()` must precede
  every extension download, and it loads the mode's default palette, which cleanup
  then overwrites. An unreadable startup palette skips saving instead of failing.
- **Geometry:** both Earth resolutions, bounded shared-vertex packets, clockwise
  polygon submission, rounded-polygon fallback, and visibility counts. Host integer
  and TI-module paths must submit identical coordinates and colors. Small command
  buffers force bounded packet splitting rather than oversized transfers. TI frames
  must send exactly each band's new row (about 47% fewer packet words at key 2), and
  each packet resets only its status word. A malformed corner on a reused row must
  be rejected on the host, whose coordinate filter must match the module for every
  exponent, edge value, and random bit patterns. The early-exit convexity test must
  match the full test on random polygons, and repeated fill colors must not be
  resent, even with a stale cached color.
- **Transforms and controls:** software 3D is the default; `S`/`s` switches the
  actual transform path and OSD status. CPU/FPU profiles check dispatch, including
  8086/8087, 286/287 and 386/387 combinations, with mouse
  absence and DOS mouse/keyboard input covered independently. Missing embedded
  payloads, incorrect protocol versions, rejected packets, and invalid returned
  coordinates must restore usable host rendering.
- **Presentation and failure:** single-page fallback, queued page flips without a
  prior `synchronize()` (single pages synchronize each frame), safe page reuse,
  page-wait deadlines, communication errors, including a failed flip that must be
  reported by its own frame, and cleanup. The recorder rejects drawing into a page
  that is still displayed in double-buffered profiles. A persistent failure must
  present a cleared page with the notice and stop redraws and rotation in the event
  loop. The break and critical-error routines must be installed before TIGA opens.
  Calling the stored INT 23h routine during `kbhit()` must end the loop through
  `drv_close()` and the display cleanup.
- **OSD layout:** system-font widths from 8 to 32 pixels and heights from 8 to 64
  verify measured word wrapping, visible `S` help, and nonoverlapping screen bounds.
- **Executable packing:** `tests/tiga_pack.py` checks unchanged DOS headers and
  image bytes, exact module bytes and CRC, MZ header-size and last-page boundaries,
  64 KiB boundaries through the 1 MiB payload limit, software-only copying, and
  repeated builds. Invalid inputs, file
  aliases, and occupied `.tmp`/`.bak` paths must preserve existing output.
- **Embedded loading:** independent Python MZ/trailer fixtures feed real driver file
  I/O, including an MZ load image that overlaps the module. Only the executable remains in the distribution directory, which may be
  read-only; changing the working directory after startup must still load it. The
  TIGA recorder verifies exact extracted bytes and deletion after loading or failure.
  Missing, truncated, or corrupt payloads, invalid bounds, unavailable temporary
  storage, disk-full and close failures must retain software rendering. Short writes,
  exclusive-name collisions, and deferred-deletion retries are also covered. The
  temporary name must be seeded from the date, not from `clock()`.
  Loader arguments discard unused exports while preserving the plain extraction path.
  Checked `flush_module()` failure retains module ownership for reuse or retry; the
  recorder distinguishes it from the reserved internal deletion API and rejects
  further board calls after a communication failure.
- **TI arithmetic:** `tests/tiga_module.c` calls the production module entry and
  compares its fixed-point camera coordinates and projections with the host pipeline
  over varied poses, one- and 130-vertex packets, and viewport boundaries. Stale
  output words must be overwritten. Malformed packet fields, out-of-range matrices,
  and invalid coordinate bits must be rejected.

`tests/dos_cpu.py` assembles the shared `drv_cpu.c` inline probe instructions and executes 24
FLAGS/stack cases. Hooks supply the older processors' FLAGS restrictions, which
Unicorn does not model directly. Checks cover CPU classification, guarded 386
instructions, aligned stack accesses, and restoration of registers and flags. They
do not test the BIOS or x87 probe.

### Native validation

The downloadable module was separately compiled and linked with TI TMS340 tools 5.01
under DOSBox. This checks TI compilation and linking of the TMS34010 module, not
execution on a board. Host recorders execute the module as ordinary C;
they do not implement the TIGA TSR, GSP transport, polygon rasterizer, or display.
Microsoft C 7 host compilation, huge pointers, callback conventions, real CPU/x87
behavior, module loading, palette output, and page-flip synchronization still require
native validation. See the [TIGA build instructions](tiga.md#build).

## Windows GDI

### Command

```sh
python3 tests/run.py --gdi-contract
```

### Coverage

- **Geometry and resources:** all resolutions, binary resource contents, large global
  heaps, exact palette bytes, quad topology, independent double-precision projection
  references, clipping, and shared-vertex packets. `PolyPolygon` calls are bounded to
  64 polygons, run in ascending palette order, and must explicitly repeat the first
  point of each contour; lock/unlock/release ownership is checked. Individual and
  streamed submissions must produce the same polygon/color multiset across poses and
  resized viewports, including narrow windows that require clipping. The shared
  `soft3d` prepare helper must match a double-precision rotation and reject an
  unrepresentable angle.
- **CPU and display:** 80387 selection and fixed-point fallback, including a 286/287
  profile; small-screen defaults, explicit dimensions, foreground/background palettes,
  buffering, and wrapped OSD statistics. The recorder's `ShowWindow` activates the
  window: startup must match the palette exactly once, in the foreground, and an
  active window must keep its foreground mapping when another application changes
  the palette. Each paint or render realizes the palette once.
  Font tests cover size tiers under Small and Large Fonts, Windows 3.0 and scalable
  faces, requests only for sizes `EnumFonts` lists, substitution, allocation failure,
  restoration of selected objects, and bounded ownership across resize.
- **Palette dithering:** realized palette RGBs, exact solid brushes, two-color DIB
  patterns, cache refreshes after palette changes, and solid fallback when queries
  or pattern creation fail. Packed DIB layout, logical palette indices, pattern
  coverage, and GDI/global-memory ownership are checked.
- **Polygon coverage:** a realized palette with unavailable entries draws dithered
  colors through the monochrome mask and every other color with a solid brush and a
  same-index pen. Exact palettes never allocate or use the mask, and every mask blit
  must use a pattern brush. Checks cover fill and outline objects, pattern-preserving
  transfers, mask colors set and restored once per frame, one brush/pen selection per
  batch and one restoration per packet, solid-pen fallback, stock pens, and mask
  cleanup/retry. Same-index pens are reused, at most 64 are cached, and they are
  released with the brushes.
- **Updates and animation:** timer and drag frames must invalidate exactly the
  previous frame's globe and OSD rectangles, cover everything the new frame draws, and
  present any overflow from the buffer without drawing again; the overflow strips
  are checked against covered and drawn areas. Keys, OSD toggles, palette changes,
  failed frames, and direct drawing invalidate the whole client. The driver's own
  `PeekMessage` loop runs against a recorded queue: active auto-rotation draws a frame
  on each empty poll, the following timer tick is skipped and the next one animates,
  and inactive, iconic, or stopped windows call `WaitMessage`. Iconic timer messages
  do nothing, and a same-size restore keeps the buffer, mask, and brushes.
- **Input and lifecycle:** `WinMain`, common startup, keyboard/mouse/resize messages,
  timer rollover, Escape/window close, and heap/GDI-object ownership.
- **Recovery:** missing back buffers use direct paint; failed `PolyPolygon` calls
  fall back to individual polygons; brush allocation retries or uses a stock color.
  Failed normal and diagnostic clears cannot present stale buffers or count a
  successful frame; a successful diagnostic clear remains displayable.
  Resource failures return typed results, empty scenes still repaint, and timer
  failure leaves manual input available. With large allocations, the projection
  cache, and the back buffer failing, key 5 falls back to 64 × 32 in direct drawing.
  Paints in that scene revision must not allocate again, and once memory returns, key
  1 must restore the buffer, cache, mask, and brush modes. Allocation and drawing
  failure profiles verify recovery. Oversized windows follow the fatal guard: modal
  paint, timer, and input messages must not touch failed state, and cleanup releases
  ownership.

### Native validation

The Win16 fixture models 16-bit `POINT` fields and checks explicit polygon closure,
but does not implement Windows' native polygon rasterizer, clipping to update
regions, or task scheduling, and does not reproduce Microsoft C 7 segmented pointers
or callback code generation. Its `MakeProcInstance` casts suppress only GCC's
corresponding function-cast warning. Microsoft C 7, the Windows 3.1 SDK, and Windows
3.0 and 3.1 must validate loader format and version marking, segmentation,
FPU-emulator dispatch, palette mapping, cooperative yielding of the idle loop, and
rendered pixels.

## QuickDraw

### Command

```sh
python3 tests/run.py --qd-contract
```

### Coverage

- **Geometry and resources:** all resolutions and the key-1 default, binary resources,
  buffers larger than 64 KiB, palette bytes, quad topology, independent projection
  references, clipping, native polygon/text call arguments, and shared-vertex bounds.
  Individual and streamed submissions must preserve polygon coordinates/colors at
  multiple poses and window sizes, including clipped silhouettes and collapsed poles.
  The monochrome-68000 profiles reject Color QuickDraw and Palette Manager calls;
  System 7 basic QuickDraw draws through a 1-bit GWorld (`mono`), while System 6
  (`mono6`) and a failed GWorld (`monofail`) keep direct drawing. The recorder validates
  the reusable native polygon record, its bounds, closure, and point coordinates rather
  than simulating `OpenPoly()` recording.
- **CPU and display:** fixed-point/FPU paths and dispatch guards, through the
  production FPU entry points only; 1-bit dithering; 4/8/16/32-bit color; selection
  among currently configured display depths, then the deepest display under the window
  after a drag across the gray region; old Color QuickDraw and 32-bit QuickDraw 1.0
  (`qd32`, `portPixMap` without `GetGWorldPixMap`); small-screen and explicit-size
  cases; 1×1 viewports and the 32,767-coordinate limit. Invalid FPU angles must not
  leave a stale transformation usable.
- **Native color selection:** all 256 original Earth RGB values reach Color
  QuickDraw unchanged. Only 8-bit devices create the Earth palette, with
  `pmTolerant` and the 2/4-bit inhibit flags; 4-bit GWorlds keep the standard table.
  Indexed fills retain native pattern conversion after palette changes and
  palette-allocation failures. An Earth-table GWorld probes each index once and paints
  inverse-table-exact colors solid, with a simulated inverse table that hides every
  fifth index. Monochrome retains 64 luminance steps; the 65 cached patterns must match
  the per-pixel threshold bits exactly, with colors set once per pass. The recorder
  checks API inputs, not the Toolbox's internal dithered pixels.
- **Buffering and state:** GWorld allocation/locking failures, direct-rendering fallback,
  and recovery. `CopyBits` must receive both ports' `portBits` with locked pixels, use
  black/white destination colors and restore the previous colors; basic QuickDraw
  uses `srcCopy` without `ditherCopy`. The recorder gives a GWorld its own device when
  `noNewDevice` is absent and leaves `portPixMap` unset where it is invalid. Display
  changes rebuild palettes, patterns, and buffers; OSD state follows actual GWorld use.
  The recorder models update regions: a grow, drag, or activation must draw one frame
  and validate it, and an update with no scene change only copies the held frame.
- **Input and lifecycle:** startup, short drag-poll waits, long background sleeps,
  activation/suspend/resume, resize, `TickCount` rollover, animation, window close,
  Command-Q, the quit Apple event, and ownership. The Apple menu's About alert and desk
  accessories restore the port; Apple event handlers are installed only when Gestalt
  reports them, decline documents, and reject a quit with unread parameters.
  Resolution keys show the watch cursor during the rebuild. Early drawing and late
  teardown events must respect readiness guards. Controls are dispatched by the
  synchronous outer event loop. Font tests cover available Geneva bitmaps,
  system-font fallback, and measured glyph bounds; wrapping must measure each
  character a bounded number of times without `TextWidth`, and cached help breaks must
  match measured ones.
- **Recovery:** checked polygon allocation and bounded native-scratch preflight
  failures release optional resources before one retry, then pause without repeated
  allocations. Reduced pattern scratch permits nearest-color fallback. A subsequent
  key resumes drawing after the fault clears and takes the released resources back.
  Restoration happens once per scene revision and only when the simulated `MaxBlock`
  leaves headroom, palette and pattern before the GWorld. Native resource reads return
  typed failures and empty scenes remain interactive; attempts restore ports/devices
  and temporary ownership.
- **Memory reserve:** master pointers are made before the Toolbox starts. Under
  simulated pressure, checked allocations (probes, GWorld, mesh storage) get nothing
  from the grow zone, which must switch A5 before touching the reserve; an unchecked
  fill receives it. The next frame releases optional resources and takes the reserve
  back, or pauses when it cannot. The `fatal` run checks that a fatal alert finds the
  reserve freed and the arrow cursor restored, then exits with status 1.

### Native validation

The Toolbox fixture models 16-bit `Point`/`Rect` fields. MPW, the stated Apple
interfaces/libraries, and System 7 hardware or an appropriate emulator must validate
code resources, A5 globals, executable format, and SANE/68881 dispatch. The FPU helper
is compiled as ordinary host C for numerical checks; only MPW can verify its instruction
selection and separate code segment. Physical palette mapping and QuickDraw hardware
acceleration require the target runtime and display.
Native QuickDraw allocation wrappers can invoke system errors, and polygon filling
can silently skip work after internal allocation failure. The fixture tests checked
Memory Manager operations and preflight policy; it cannot establish recovery from
every opaque Toolbox allocation.

## Amiga

### Command

```sh
python3 tests/run.py --ami-contract
```

The host checks use test-local Amiga declarations and need no SDK or VBCC. A native
cross-build uses the [Amiga build instructions](amiga.md#build) separately.

### Coverage

- **Workbench and color:** OS library versions 34/36/39 with OCS/ECS/AGA profiles,
  window creation, actual client dimensions, native text, and palette-preserving
  drawing at all 1- through 8-bit indexed depths. Palette/display queries are version-guarded
  and HAM is rejected. Native area vertices must remain inside the drawable bitmap;
  patterns and pen indices must stay within their bounds. Small-palette mixtures
  are checked against an exhaustive RGB-error oracle; larger-palette matching must
  be at least as accurate as the previous nearest-two-pen method. Exact colors,
  duplicate pens, short palettes, complementary-color mixtures, and all 17 Bayer
  coverage levels are checked through the production palette and drawing paths.
  `D`/`d` switches between mixtures and independently verified nearest solid pens;
  the setting survives palette refreshes, resizing, and resolution changes. Tests
  check OSD/help, unchanged resource ownership, and unaffected truecolor RTG output.
  Skipping unchanged pens, draw modes, and patterns must leave every fill's RastPort
  state identical to setting all four per polygon, with fewer calls; a windowed
  present issues no `WaitBlit`.
- **OSD fonts:** resident Topaz sizes, open failure and oversized substitution,
  selection restoration, glyph bounds, and status/help separation are checked.
- **RTG:** optional CyberGraphX/Picasso96 detection, indexed and 15/16/24/32-bit
  screens, opaque bitmap attributes, RGB span bounds and colors, and native fallback
  when RTG libraries are absent. Picasso96 storage comes from bytes per pixel, and a
  depth larger than that storage is rejected. The native-only `AMI_RTG=0` build is checked separately.
  Display-compatible bitmap allocation, direct-drawing fallback, resizing, and cleanup
  must not depend on native chipset limits or planar bitmap fields.
- **Fullscreen:** V39 screen-buffer allocation and presentation, delayed safe/display
  notifications, failed swaps, allocation rollback, and cleanup with pending work.
  Drawing must target an inactive buffer and finish before a swap; fullscreen must
  not copy into the displayed bitmap or discard its buffers during cache recovery.
  `F`/`f` switches presentation and `P`/`p` toggles FPS. Tests cover retained scene
  settings, Workbench window restoration, private palettes, older-OS fallback and
  incompatible RTG buffers. Repeated toggles must not rebuild either screen's pen
  map, while a Workbench palette change made during fullscreen is detected. Native
  mode selection follows the Workbench monitor, including a 31 kHz monitor, then
  `BestModeIDA` and the default monitor, taking size and depth limits from
  `DimensionInfo`; with no available mode the window is kept.
- **CPU and geometry:** 68000 fixed-point, enhanced integer, and FPU dispatch of
  the transform, projection, and clipping/back-face stages, including a reported FPU
  without a supporting CPU. Cached and uncached drawing must retain polygon
  coordinates and colors, including projection-cache allocation failure; the default
  streamed globe requires 561 transforms and 512 projections. Randomized polygons,
  including near-plane crossings, must give identical results from both integer
  objects, and the cache's once-per-vertex pixel aspect must round like scaling each
  corner, including rejected overflow. Resizing and pixel-aspect changes rebuild
  projection state; all five resolution keys remain available.
- **Quad trimming:** the main recorder enables the optional `AMI_QUAD_TRIM` traversal
  (the native-only build keeps the default). On the 68000, 68020, FPU and RTG paths,
  every drawn polygon, corner and pen must match an untrimmed render at all five
  resolutions, eight poses and three window sizes, and fewer quads must be projected.
  Compiling `tests/amiga.c` with `-DTEST_TRIM_PROFILE` also prints per-level
  projection, transform and back-face counts with and without trimming.
- **Clock:** `timer.device` ownership, E-clock samples across the low-word carry on
  V36 and later, `TR_GETSYSTIME` with backward adjustment on 1.3, and `CurrentTime`
  fallback after each failed port, request, or device acquisition.
- **Lifecycle and recovery:** native event input, activation/refresh, close, Chip RAM
  allocation/release, the 32 KiB stack guard (measured below the caller's frame, or
  from `cli_DefaultStack` on a 1.3 CLI whose stack lies outside the task bounds),
  back-buffer failure selecting direct drawing, scratch-allocation pause/retry,
  bounded recovery from area-fill errors, and reacquisition of a released projection
  cache and back buffer only after the scene revision changes, with one allocation
  attempt per revision. Refresh drawing is deferred outside Intuition's
  damage-clipping scope; invalid display changes can recover when valid dimensions
  return.
- **Executable data:** the production reader opens a real packed Hunk file through
  CLI, Workbench, program-directory, and old CLI search-path cases. Tests compare
  selected chunks with canonical bytes, enforce bounded reads, reject malformed
  footers/directories, recover from short reads, and verify handle/library ownership.
  The separate baseline packer checks are described under [Earth data](#earth-data).

### Native validation

The recorders check production control flow and arguments, not AmigaOS graphics
implementation, RTG drivers, or the custom chips. Enhanced integer/FPU objects compile
as ordinary host C during these tests, so host results do not prove native opcode selection,
library-vector ABI, or 68000/FPU dispatch. VBCC/NDK cross-builds provide a separate
compiler/linker check. Actual Workbench startup, planar fills, palette patterns,
RTG pixel conversion and acceleration, fullscreen scanout synchronization,
screen-depth changes, pointer colors, blitter completion, Chip RAM pressure, and
performance still need hardware or a suitable emulator on OCS/ECS/AGA and
CyberGraphX/Picasso96 configurations.

## Shared software pipelines

### OpenGL and IRIS GL textures

Either `--ogl-contract` or `--igl-contract` runs the real shared `texsoft.c` renderer
against analytically predicted pixels. Cases cover row-vector transforms, six clipping
planes, depth and culling, perspective interpolation, wrapping, bilinear/trilinear
filtering, mipmap minification, indexed conversion, and cleanup. Invalid matrices,
vertices, and UVs must be rejected before integer conversion; very large finite
repeating UVs remain valid. Raster release retains mipmaps and the indexed lookup
table for re-enabling at a resized viewport.
Byte-index and native-word outputs must agree pixel for pixel. Tests cover ownership
and allocation when dimensions or output formats change, including same-size reuse.

The rasterizer clears a reused raster only within the previous frame's dirty
rectangle, and fully for a new buffer or a changed palette background; tests require
the result, depth included, to equal a full clear. Triangles inside all six planes
skip the clipper, and back faces that need clipping must still be culled. Wrapping
uses masks and a truncating floor; integral coordinates beyond the `long` range and
negative fractions must sample as their wrapped equivalents. The per-pixel
reciprocals are not identical by construction (an intermediate may differ by an ulp),
so the speedups were compared against the previous rasterizer: 4,608 hashed globe
frames (keys 1-5, three window sizes, two distances, both filters, all three
formats), 200,000 random perspective frames, and every software frame the IRIS GL and
OpenGL contract fixtures present were pixel-identical.

The same options run `tests/texture.c`, comparing every expanded RGB texel with the
Earth palette source at all five resolutions. Checks cover same-size allocation reuse,
transactional allocation failure, invalid sizes, idempotent cleanup, and dimensions
needed after the staging image is released. Native IRIS GL and XGL recorders verify
direct map-row conversion into packed images/rasters. Allocation-pressure profiles
check smaller texture selection and flat-color recovery after exhausting supported
sizes; retained OpenGL GLU staging remains covered by the OpenGL 1.1 checks.

### TIGA, GDI, QuickDraw, and Amiga geometry

The driver contracts link the real integer `soft3d.c` and floating `soft3fp.c` modules
and exercise quad batching. TIGA uses compiled Earth maps; the other three drivers
also exercise Earth-resource traversal. Packets contain at most
64 quads and 130 shared vertices, with four indices and one palette byte per quad.
`DRV_QUAD_BATCH` remains a capability of `QUAD`; individual quad submission is also
checked.

Independent projection cases cover exact coordinates, near/far rejection, collapsed
poles, triangle projection, and whole-polygon signed-area culling. A polygon whose
first rounded fan triangle has the opposite orientation must still be classified
correctly. Large accepted fixed-point rotation angles must match their equivalents
modulo 360 degrees.

Projection-cache checks compare cached and uncached results, validate adjoining-row
reuse, and invalidate coordinates after viewport changes. Depth and viewport fast
paths must retain the existing crossing-polygon fallback and rounded-area culling.
The optimization does not replace complete polygon orientation with the first fan
triangle's sign. Invalid indices and coordinates must still be rejected when caching
is enabled.

Boundary cases clip a triangle spanning 268 million coordinate units to exact
viewport corners, reject reversed winding, and check full 32,767-pixel viewports.
Indices are checked against the packet's actual point count; short-array rejection
must occur before any out-of-bounds read or output modification.
