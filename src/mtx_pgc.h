/*
 * testglobe - IBM Professional Graphics Controller commands.
 * Copyright (C) 2026 trguhq
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Hexadecimal-mode commands for the IBM PGC and compatible boards, such as
 * the Matrox PG-640A, through the 1 KB communication area at C6000h or
 * C6400h. Each command is written into the 256-byte command FIFO as the
 * IBM PGC Technical Reference gives it; where the PG-640A manual gives a
 * different form, a Matrox board receives that form instead.
 */
#ifndef mtx_pgc_h
#define mtx_pgc_h

#include "types.h"
#include "soft3d.h"

/* Find a board that answers at C6000h, then C6400h: switch it to hex
 * mode, enable error reports and discard stale replies and errors. A
 * board that answers is not restarted; one that does not gets a warm,
 * then a cold restart. */
extern int pgc_open(void);
extern unsigned int pgc_segment(void);
/* While pgc_open() looks for a board, notice (if not NULL) is called once
 * when the search has taken two seconds, since memory with no board behind
 * it takes some seconds to give up on, and cancelled (if not NULL) at each
 * wait; once it returns TRUE the search ends and pgc_open() fails, and
 * pgc_search_cancelled() says so. */
extern void pgc_set_search_hooks(void (*notice)(unsigned int segment),
                                 int (*cancelled)(void));
extern int pgc_search_cancelled(void);
/* Fix the port 61h reads made before each access (PGCWAIT), instead of
 * starting at 2 and adapting; 0 adapts again. Call before pgc_open(). */
extern void pgc_set_spacing(unsigned int reads);
/* Writes repeated and reads rejected since pgc_open(), the spacing now,
 * and whether writes are being checked lightly. */
extern void pgc_statistics(unsigned long *retries, unsigned long *misreads,
                           unsigned int *spacing, int *light);
/* A Matrox board: a board type other than the IBM PGC's 3 at 3F8h, and an
 * answer to Matrox's FLAGRD 30. It takes 8-bit LUTX entries and a
 * two-byte PROJCT angle. */
extern int pgc_matrox(void);
/* The board-type byte at 3F8h: 0 PG-1280 family, 1 PG-640, 2 PG-640A,
 * 3 IBM PGC, 4 SM-640 (PG-640A manual, IBM ROM); others are unknown. IBM's
 * self-test results at 3FBh make it 3 whatever the byte reads. */
extern unsigned int pgc_board(void);
/* An IBM PGC: type 3, which is not asked for Matrox's flag 30. Its screen
 * is 640 x 480 and its display flags at 30Ch-30Dh show a DISPLA switch. */
extern int pgc_ibm(void);
/* The board stopped taking commands or answering within the deadline;
 * later commands are dropped. */
extern int pgc_failed(void);
/* Error codes reported since the last call: bit n for code n (1 range,
 * 3 memory, 4 overflow, 6 opcode, 10 area fill). The board reports codes
 * 1 to 11; anything else is a misread and is not reported. */
extern unsigned int pgc_take_errors(void);
/* Send FLAGRD flag and read its reply bytes; FALSE on timeout. */
extern int pgc_flagrd(unsigned char flag, unsigned char *reply,
                      unsigned int bytes);
/* FLAGRD 21: the viewport, whose RESETF default is the whole screen.
 * Returns 1 with it, 0 for a board that has no flag 21 (it answers only
 * the FLAGRD 4 sent behind it), or -1 if communication failed. */
extern int pgc_viewport(unsigned int *x1, unsigned int *x2,
                        unsigned int *y1, unsigned int *y2);
/* DISPLA, then wait for the board to take it; an IBM PGC must also show
 * the switch in its display flags, and is asked once more if not. FALSE
 * if the board stopped answering or did not switch. */
extern int pgc_show(unsigned char display);
/* Let queued commands run, restore error reporting and ASCII mode. If the
 * board stopped answering while it showed graphics, set its cold restart
 * flag so that it starts afresh on its text display. */
extern void pgc_close(void);
/* pgc_close() restarted a board that had stopped answering. */
extern int pgc_was_restarted(void);

extern void pgc_resetf(void);
extern void pgc_displa(unsigned char flag);
extern void pgc_clears(unsigned char color);
extern void pgc_color(unsigned char color);
extern void pgc_prmfil(unsigned char flag);
/* 8-bit components; an IBM PGC keeps their high four bits. */
extern void pgc_lut(unsigned char index, unsigned char red,
                    unsigned char green, unsigned char blue);
extern void pgc_lutsav(void);
extern void pgc_lutint(unsigned char state);
/* Drawing state that RESETF resets on the IBM PGC and PG-640A, set
 * explicitly for boards that may not: AREAPT with every row the same,
 * LINFUN (0 replace) and LINPAT. COLMOD (Matrox only; RESETF leaves it):
 * 1 leaves pattern and text-cell backgrounds transparent. */
extern void pgc_areapt(unsigned int row);
extern void pgc_linfun(unsigned char function);
extern void pgc_linpat(unsigned int pattern);
extern void pgc_colmod(unsigned char mode);

extern void pgc_vwport(int x1, int x2, int y1, int y2);
extern void pgc_window(double x1, double x2, double y1, double y2);
extern void pgc_projct(int angle);
extern void pgc_distan(double distance);
extern void pgc_cliph(unsigned char flag);
extern void pgc_clipy(unsigned char flag);
extern void pgc_mdiden(void);
extern void pgc_mdorg(double x, double y, double z);
extern void pgc_mdrotz(int degrees);
extern void pgc_vwiden(void);
extern void pgc_vwrpt(double x, double y, double z);
extern void pgc_vwrotx(int degrees);

/* 3D polygon from mesh vertices; 2D polygon in window coordinates. */
extern void pgc_poly3(unsigned int count,
                      const Vertex TG_HUGE *const *vertices);
extern void pgc_poly(unsigned int count, const Soft3d_screen_point *points);
extern void pgc_move(double x, double y);
extern void pgc_tsize(double size);
extern void pgc_tjust(unsigned char horizontal, unsigned char vertical);
/* Double quotes in the text are sent as single quotes. */
extern void pgc_text(const char *text);

#endif /* mtx_pgc_h */
