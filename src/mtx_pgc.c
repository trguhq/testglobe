/*
 * testglobe - IBM Professional Graphics Controller commands.
 * Copyright (C) 2026 trguhq
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The communication area is 1 KB of shared memory: a 256-byte command
 * FIFO at offset 0, the read-back FIFO at 100h and the error FIFO at 200h,
 * then each FIFO's write and read pointer bytes at 300h-305h and the error
 * enable flag at 308h. A FIFO is empty when its pointers are equal and
 * full when the write pointer is one less than the read pointer (modulo
 * 256). The host owns the command write pointer and the other two read
 * pointers, and keeps its own copy of each. A board stops taking commands
 * while its error FIFO is full, so every wait here also drains that FIFO.
 *
 * Commands are hex mode: an opcode byte, Ints as two bytes (low first) and
 * Reals as 16.16 with the integer word first. Offset 3F8h holds a board
 * type: the PG-640A manual lists Matrox's 0 (PG-1280 family), 1 (PG-640),
 * 2 (PG-640A) and 4 (SM-640), and the IBM PGC's ROM writes 3 there at
 * power-up, after its self-test results A5 5A 55 AA at 3FBh. Matrox's
 * firmware has FLAGRD flags beyond the PGC's 25.
 *
 * The communication area is the board processor's own memory. For each
 * host access the board holds its 8088 off its bus (HOLD) and stretches
 * the host's cycle with I/O CH RDY until it may proceed (IBM Technical
 * Reference: system-bus interface and processor-card logic). A host that
 * polls back to back keeps the board's processor stopped, so every wait
 * pauses between polls for a time set by I/O bus cycles, not CPU speed.
 *
 * After each access the board takes a few hundred nanoseconds to give the
 * bus back to its 8088, and its host logic judges an access only by the
 * 8088's hold acknowledge. An access arriving within that time can end
 * without reaching the board's RAM: the write is lost, or the read returns
 * what is left on the PC's data bus (FFh, or the last port value read). An
 * XT never makes accesses that close together; a 386 does, and on one 386
 * with an IBM PGC some accesses failed at any spacing. These findings, and
 * the checks below, follow PGCIMG (github.com/trguhq/pgcimg), which was
 * tried on that 386 with an IBM PGC, a PG-640A and a PG-641:
 *   - port 61h is read before every access (PGCWAIT, or 2 reads, raised
 *     while one access keeps failing and lowered again later);
 *   - every byte written must read back, twice until 2,048 writes in a row
 *     have stuck at once and then once ("light" checking), and a byte whose
 *     value a failed read could return is checked again before the board is
 *     told about it;
 *   - every byte read must read the same three times; the board's pointers
 *     must agree with themselves, a pause apart for doubtful values, and
 *     may only move as the board can move them.
 * Every byte testglobe sends is interpreted by the board, so unlike
 * PGCIMG's picture bytes none is ever sent unchecked.
 */
#include "testglob.h"
#if defined(DRV_MTX)
#include <time.h>
#include "mtx_pgc.h"

#define PGC_OUT 0x000U
#define PGC_IN 0x100U
#define PGC_ERR 0x200U
#define PGC_OUT_WRITE 0x300U
#define PGC_OUT_READ 0x301U
#define PGC_IN_WRITE 0x302U
#define PGC_IN_READ 0x303U
#define PGC_ERR_WRITE 0x304U
#define PGC_ERR_READ 0x305U
#define PGC_COLD_RESTART 0x306U
#define PGC_WARM_RESTART 0x307U
#define PGC_ERROR_ENABLE 0x308U
/* IBM PGC: the display shown (1 emulator, 0 graphics), and the firmware's
 * own note of it once the switch is complete. */
#define PGC_DISPLAY 0x30CU
#define PGC_DISPLAY_DONE 0x30DU
#define PGC_BOARD 0x3F8U
#define PGC_SELF_TEST 0x3FBU
#define PGC_BOARD_IBM 3U

/* Deadlines in forward clock ticks: a reply or free FIFO space, and the
 * shorter wait when probing for a board or identifying it. */
#define PGC_WAIT_TICKS (10UL * (unsigned long)CLOCKS_PER_SEC)
#define PGC_PROBE_TICKS (2UL * (unsigned long)CLOCKS_PER_SEC)
#define PGC_SECOND_TICKS ((unsigned long)CLOCKS_PER_SEC)
/* A cold restart (a previous program's, or power-up on a fast machine)
 * runs the board's self-tests before it clears the flag. */
#define PGC_RESET_TICKS (15UL * (unsigned long)CLOCKS_PER_SEC)
/* The firmware finishes a display switch over the next frames. */
#define PGC_SWITCH_TICKS ((unsigned long)CLOCKS_PER_SEC / 6UL)
/* A search for a board that has taken this long is announced. */
#define PGC_NOTICE_TICKS (2UL * (unsigned long)CLOCKS_PER_SEC)
/* Port reads in a pause between polls: ISA I/O cycles of a microsecond or
 * more each, so the board's 8088 has the bus for all but a few percent of
 * a wait. */
#define PGC_PAUSE_READS 64U
/* Port reads before each access: the starting value, and the most it is
 * raised to while accesses keep failing. */
#define PGC_GAP_START 2U
#define PGC_GAP_MAX 16U
/* Writes in a row that stuck at once before checking lightly, tries for
 * one byte, and command FIFO bytes to wait for once it is full. */
#define PGC_LIGHT_AFTER 2048U
#define PGC_TRIES 64U
#define PGC_FREE_MINIMUM 16U
/* Replies due: any number while probing, when older ones may still come. */
#define PGC_ANY 0xFFFFU

#ifdef MTX_PGC_TEST
extern unsigned char mtx_pgc_test_read(unsigned int offset);
extern void mtx_pgc_test_write(unsigned int offset, unsigned char value);
extern unsigned char mtx_pgc_test_port(void);
extern clock_t mtx_pgc_test_clock(void);
extern void mtx_pgc_test_select(unsigned int segment);
#define PGC_READ(offset) mtx_pgc_test_read(offset)
#define PGC_WRITE(offset, value) mtx_pgc_test_write((offset), (unsigned char)(value))
#define PGC_PORT() mtx_pgc_test_port()
#define PGC_CLOCK() mtx_pgc_test_clock()
#else
#include <conio.h>
static volatile unsigned char _far *pgc_area;
#define PGC_READ(offset) (pgc_area[offset])
#define PGC_WRITE(offset, value) (pgc_area[offset] = (unsigned char)(value))
/* System control port B (61h): reading it changes nothing. */
#define PGC_PORT() ((unsigned char)inp(0x61))
#define PGC_CLOCK() clock()
#endif

static const unsigned int pgc_segments[] = { 0xC600U, 0xC640U };
static unsigned int pgc_seg = 0xC600U;
static int pgc_found, pgc_is_matrox, pgc_stopped, pgc_showing, pgc_restarted;
static unsigned int pgc_board_type;
static unsigned int pgc_errors;
static unsigned char pgc_saved_enable;
static unsigned long pgc_limit = PGC_WAIT_TICKS;

/* Spacing: port reads before each access, where it started, the value for
 * full checking while checking lightly, and whether PGCWAIT fixed it. */
static unsigned int pgc_gap = PGC_GAP_START, pgc_gap_first = PGC_GAP_START;
static unsigned int pgc_gap_full = PGC_GAP_START;
static int pgc_gap_fixed;
static unsigned char pgc_port_value;
/* Writes so far, and when the spacing last rose or went back. */
static unsigned long pgc_writes, pgc_gap_since, pgc_gap_after = 256UL;
static int pgc_gap_back;
static int pgc_light, pgc_after_failure;
static unsigned int pgc_clean;
static unsigned long pgc_retries, pgc_misreads;
/* Whether the last careful read found a value it could believe. */
static int pgc_got;

/* The command FIFO: the host's write pointer, the one last given to the
 * board, the board's read pointer as last believed, bytes known free, the
 * bytes written (to check again before they are given to the board) and
 * the polls in a row at which the board's read pointer looked doubtful. */
static unsigned int pgc_write, pgc_sent, pgc_board_read, pgc_room, pgc_doubts;
static unsigned char pgc_ring[256];
static unsigned char pgc_recheck[32];
static unsigned int pgc_rechecks;
/* The error enable flag holds the 1 the probe wrote, which no failed read
 * returns (see pgc_bus_works). */
static int pgc_canary;
/* The host's read pointers, replies asked for and not read yet, and the
 * bytes the last pgc_read() got. */
static unsigned int pgc_reply_read, pgc_error_read, pgc_due, pgc_received;
/* Looking for a board (pgc_open): the caller's hooks, whether the notice
 * was given and the search given up, and the time it has taken. */
static void (*pgc_notice)(unsigned int segment);
static int (*pgc_cancel)(void);
static int pgc_searching, pgc_noticed, pgc_gave_up, pgc_search_started;
static unsigned long pgc_search_elapsed;
static clock_t pgc_search_previous;

typedef struct Pgc_wait
{
    clock_t previous;
    unsigned long elapsed;
    int started;
} Pgc_wait;

/* A failed read returns FFh or the port value read just before it, so a
 * byte with one of those values may not have come from the board. */
#define PGC_DOUBTFUL(value) ((unsigned char)(value) == 0xFFU || \
                             (unsigned char)(value) == pgc_port_value)

static void pgc_space(void)
{
    unsigned int i;
    for (i = 0; i < pgc_gap; ++i) pgc_port_value = PGC_PORT();
}

static unsigned char pgc_peek(unsigned int offset)
{
    pgc_space();
    return PGC_READ(offset);
}

static void pgc_poke(unsigned int offset, unsigned char value)
{
    pgc_space();
    PGC_WRITE(offset, value);
}

static void pgc_pause(void)
{
    unsigned int i;
    for (i = 0; i < PGC_PAUSE_READS; ++i) pgc_port_value = PGC_PORT();
}

static void pgc_wait_begin(Pgc_wait *wait)
{
    wait->elapsed = 0UL;
    wait->started = FALSE;
}

/* While looking for a board: once the search has taken PGC_NOTICE_TICKS,
 * the caller is told, since memory with no board behind it takes some
 * seconds to give up on; and the caller may end the search. TRUE once it
 * has been given up. */
static int pgc_search_step(clock_t now)
{
    if (pgc_search_started && now > pgc_search_previous)
        pgc_search_elapsed += (unsigned long)(now - pgc_search_previous);
    pgc_search_previous = now;
    pgc_search_started = TRUE;
    if (!pgc_noticed && pgc_search_elapsed >= PGC_NOTICE_TICKS && pgc_notice != NULL)
    {
        pgc_noticed = TRUE;
        pgc_notice(pgc_seg);
    }
    if (!pgc_gave_up && pgc_cancel != NULL && pgc_cancel()) pgc_gave_up = TRUE;
    return pgc_gave_up;
}

/* Pause, then TRUE once limit ticks of forward clock time have passed, or
 * the search for a board was given up; a clock step backward neither ends
 * the wait nor restarts it. */
static int pgc_wait_over(Pgc_wait *wait, unsigned long limit)
{
    clock_t now;
    pgc_pause();
    now = PGC_CLOCK();
    if (now == (clock_t)-1) return TRUE;
    if (pgc_searching && pgc_search_step(now)) return TRUE;
    if (wait->started && now > wait->previous)
    {
        if ((unsigned long)(now - wait->previous) >= limit - wait->elapsed)
            wait->elapsed = limit;
        else wait->elapsed += (unsigned long)(now - wait->previous);
    }
    wait->previous = now;
    wait->started = TRUE;
    return wait->elapsed >= limit;
}

int pgc_matrox(void) { return pgc_is_matrox; }
unsigned int pgc_board(void) { return pgc_board_type; }
int pgc_ibm(void) { return pgc_board_type == PGC_BOARD_IBM && !pgc_is_matrox; }
int pgc_failed(void) { return pgc_stopped; }
int pgc_was_restarted(void) { return pgc_restarted; }
int pgc_search_cancelled(void) { return pgc_gave_up; }

void pgc_set_search_hooks(void (*notice)(unsigned int segment), int (*cancelled)(void))
{
    pgc_notice = notice;
    pgc_cancel = cancelled;
}
unsigned int pgc_segment(void) { return pgc_seg; }

void pgc_set_spacing(unsigned int reads)
{
    pgc_gap_fixed = reads != 0U;
    pgc_gap = pgc_gap_first = pgc_gap_full = pgc_gap_fixed ? reads : PGC_GAP_START;
}

void pgc_statistics(unsigned long *retries, unsigned long *misreads,
                    unsigned int *spacing, int *light)
{
    *retries = pgc_retries;
    *misreads = pgc_misreads;
    *spacing = pgc_light ? pgc_gap_full : pgc_gap;
    *light = pgc_light;
}

unsigned int pgc_take_errors(void)
{
    unsigned int errors = pgc_errors;
    pgc_errors = 0U;
    return errors;
}

/* One access kept failing: more spacing, by a quarter, up to PGC_GAP_MAX.
 * Single failures are normal on a fast PC at any spacing and are simply
 * repeated; only twelve in a row, and every four more, raise it. */
static void pgc_slower(void)
{
    if (pgc_gap_fixed || pgc_gap >= PGC_GAP_MAX) return;
    if (pgc_gap_back && pgc_gap_after < 0x100000UL) pgc_gap_after *= 2UL;
    pgc_gap_back = FALSE;
    pgc_gap_since = pgc_writes;
    pgc_gap += pgc_gap / 4U + 1U;
    if (pgc_gap > PGC_GAP_MAX) pgc_gap = PGC_GAP_MAX;
}

/* After pgc_gap_after writes with no rise, the spacing goes back to where
 * it started; if accesses then fail again at once, the PC needs it, and
 * the next return waits twice as long. */
static void pgc_steadier(void)
{
    unsigned int *gap = pgc_light ? &pgc_gap_full : &pgc_gap;
    if (pgc_gap_fixed || pgc_writes - pgc_gap_since < pgc_gap_after) return;
    if (pgc_gap_back)
    {
        pgc_gap_back = FALSE;
        pgc_gap_after = 256UL;
    }
    if (*gap > pgc_gap_first)
    {
        *gap = pgc_gap_first;
        pgc_gap_since = pgc_writes;
        pgc_gap_back = TRUE;
    }
}

/* Light checking: one read-back, after one port read (so that a failed
 * read returns the port value, not the byte just written). */
static void pgc_checking(int light)
{
    if (light == pgc_light) return;
    pgc_light = light;
    pgc_clean = 0U;
    if (pgc_gap_fixed) return;
    if (light)
    {
        pgc_gap_full = pgc_gap;
        pgc_gap = 1U;
    }
    else pgc_gap = pgc_gap_full;
}

/* The same value three reads in a row, since a failed read can return the
 * same rubbish twice; pgc_got says whether it did. */
static unsigned char pgc_get(unsigned int offset)
{
    unsigned char value = pgc_peek(offset), next;
    unsigned int i, same = 1U;
    for (i = 0; i < 16U && same < 3U; ++i)
    {
        next = pgc_peek(offset);
        if (next == value) ++same;
        else
        {
            value = next;
            same = 1U;
        }
    }
    pgc_got = same >= 3U;
    return value;
}

/* While the board is busy, failed reads can come in a long burst, every
 * one returning the same rubbish, so a doubtful value can read back as
 * expected however often it is read. The error enable flag holds 1, which
 * is neither FFh nor the port value: reading it as 1 shows that reads get
 * through now. */
static int pgc_bus_works(void)
{
    unsigned char value;
    if (!pgc_canary) return TRUE;
    value = pgc_get(PGC_ERROR_ENABLE);
    return pgc_got && value == 1U;
}

/* Pause until reads get through, a few pauses at most. */
static int pgc_await_bus(void)
{
    unsigned int i;
    for (i = 0; i < 16U; ++i)
    {
        pgc_pause();
        if (pgc_bus_works()) return TRUE;
    }
    return FALSE;
}

/* A byte the board writes (a pointer, reply or error code): pgc_get until
 * it agrees with itself; a doubtful value only once it reads the same
 * eight times, a pause apart and while reads get through. */
static unsigned char pgc_ptr(unsigned int offset)
{
    unsigned char value = pgc_get(offset), next;
    unsigned int i, same = pgc_got ? 1U : 0U;
    for (i = 0; i < 32U && (same == 0U || (PGC_DOUBTFUL(value) && same < 8U)); ++i)
    {
        pgc_pause();
        if (same != 0U && !pgc_bus_works()) continue;
        next = pgc_get(offset);
        if (!pgc_got) same = 0U;
        else if (same != 0U && next == value) ++same;
        else
        {
            value = next;
            same = 1U;
        }
    }
    pgc_got = same != 0U && (!PGC_DOUBTFUL(value) || same >= 8U);
    return value;
}

/* A byte the board is not changing now: the same twice, a pause apart
 * (eight times for a doubtful value). */
static unsigned char pgc_steady(unsigned int offset)
{
    unsigned char value = pgc_ptr(offset), next;
    unsigned int i, same = 1U;
    for (i = 0; i < 32U && same < (PGC_DOUBTFUL(value) ? 8U : 2U); ++i)
    {
        pgc_pause();
        next = pgc_ptr(offset);
        if (next == value) ++same;
        else
        {
            value = next;
            same = 1U;
        }
    }
    return value;
}

/* Write a byte until it reads back: 0 once it has, 1 if it should be
 * checked again later (it needed retries or its value is doubtful; with
 * now set, that check is made at once), -1 if it never stuck. */
static int pgc_put(unsigned int offset, unsigned char value, int now)
{
    unsigned char back;
    unsigned int i, pauses;
    int failed = pgc_after_failure;
    pgc_after_failure = FALSE;
    ++pgc_writes;
    for (i = 0; i < PGC_TRIES; ++i)
    {
        pgc_poke(offset, value);
        back = pgc_peek(offset);
        if (back == value && (pgc_light || pgc_peek(offset) == value))
        {
            if (i == 0U && !failed && !pgc_light && ++pgc_clean >= PGC_LIGHT_AFTER)
                pgc_checking(TRUE);
            if (i == 0U && !failed && !PGC_DOUBTFUL(value)) return 0;
            if (!now) return 1;
            if (pgc_await_bus() && pgc_get(offset) == value && pgc_got) return 0;
        }
        pgc_checking(FALSE);
        pgc_clean = 0U;
        ++pgc_retries;
        if (i >= 11U && (i - 11U) % 4U == 0U) pgc_slower();
        /* The board may be busy: leave it longer each time. */
        for (pauses = i < 5U ? 0U : i - 4U < 16U ? i - 4U : 16U; pauses != 0U; --pauses)
            pgc_pause();
    }
    return -1;
}

/* A byte the board only reads, checked at once. A board that never takes
 * it has stopped answering. */
static int pgc_set(unsigned int offset, unsigned char value)
{
    if (pgc_put(offset, value, TRUE) >= 0) return TRUE;
    if (pgc_found) pgc_stopped = TRUE;
    return FALSE;
}

/* The board's command read pointer only moves forward, and never past the
 * write pointer it was given; another value is a failed read, and
 * believing it would let new commands overwrite ones not run yet. With no
 * value to believe, the board has made no progress, which is always safe.
 * A doubtful value is believed only at the end of what was sent, once
 * eight polls in a row agree. */
static unsigned int pgc_command_read(void)
{
    unsigned int read, i;
    for (i = 0; i < 32U; ++i)
    {
        read = pgc_ptr(PGC_OUT_READ);
        if (!pgc_got) return pgc_board_read;
        if (PGC_DOUBTFUL(read))
        {
            if (read != pgc_sent)
            {
                pgc_doubts = 0U;
                return pgc_board_read;
            }
            if (++pgc_doubts < 8U) return pgc_board_read;
        }
        pgc_doubts = 0U;
        if (((read - pgc_board_read) & 255U) <= ((pgc_sent - pgc_board_read) & 255U))
            return pgc_board_read = read;
        ++pgc_misreads;
        pgc_checking(FALSE);
        if (i >= 11U && (i - 11U) % 4U == 0U) pgc_slower();
    }
    return pgc_board_read;
}

/* One of the host's read pointers (at offset; the board's write pointer is
 * just before it) must never pass the board's write pointer: to the board
 * that is a full FIFO, and it waits for ever. More than 16 bytes waiting
 * is not expected, so 1 to 16 ahead can only come from misreads; once a
 * steady read agrees, step back. FALSE when the pointers were out of step
 * or the board's could not be confirmed. */
static int pgc_in_step(unsigned int *read, unsigned int write, unsigned int offset)
{
    unsigned int ahead = (*read - write) & 255U;
    if (ahead == 0U || ahead > 16U) return TRUE;
    if (pgc_steady(offset - 1U) != write) return FALSE;
    ++pgc_misreads;
    pgc_checking(FALSE);
    *read = write;
    (void)pgc_set(offset, (unsigned char)write);
    return FALSE;
}

/* The board reports codes 1 to 11 in hex mode (PG-640A manual, table
 * 3.9); anything else, or more than 16 codes at once that a steady read
 * does not confirm, is a misread, and the rest waits for the next time. */
static void pgc_drain_errors(void)
{
    unsigned int write, code, count;
    write = pgc_ptr(PGC_ERR_WRITE);
    if (!pgc_got || !pgc_in_step(&pgc_error_read, write, PGC_ERR_READ)) return;
    if (((write - pgc_error_read) & 255U) > 16U && pgc_steady(PGC_ERR_WRITE) != write)
    {
        ++pgc_misreads;
        return;
    }
    for (count = 0; count < 256U && pgc_error_read != write; ++count)
    {
        code = pgc_ptr(PGC_ERR + pgc_error_read);
        if (!pgc_got || code == 0U || code > 11U)
        {
            ++pgc_misreads;
            return;
        }
        pgc_errors |= 1U << code;
        pgc_error_read = (pgc_error_read + 1U) & 255U;
        if (!pgc_set(PGC_ERR_READ, (unsigned char)pgc_error_read)) return;
    }
}

/* Give the board the bytes queued so far, once those that needed retries
 * or have doubtful values have been checked again: a doubtful one only
 * while reads get through. */
static void pgc_send(void)
{
    unsigned int i;
    int ready;
    if (!pgc_found || pgc_stopped || pgc_sent == pgc_write) return;
    for (i = pgc_sent; pgc_rechecks != 0U && i != pgc_write; i = (i + 1U) & 255U)
    {
        if ((pgc_recheck[i >> 3] & (1U << (i & 7U))) == 0U) continue;
        --pgc_rechecks;
        pgc_recheck[i >> 3] &= (unsigned char)~(1U << (i & 7U));
        ready = !PGC_DOUBTFUL(pgc_ring[i]) || pgc_await_bus();
        if (!ready || pgc_get(PGC_OUT + i) != pgc_ring[i] || !pgc_got)
        {
            ++pgc_retries;
            if (!pgc_set(PGC_OUT + i, pgc_ring[i])) return;
        }
    }
    if (!pgc_set(PGC_OUT_WRITE, (unsigned char)pgc_write)) return;
    pgc_sent = pgc_write;
}

/* The end of a command: give it to the board. */
static void pgc_publish(void)
{
    pgc_send();
    pgc_steadier();
}

/* Queue one command byte. The read pointer is polled only when the FIFO
 * looked full, and then until a useful amount is free, since every host
 * access stops the board's processor. */
static void pgc_byte(unsigned char value)
{
    Pgc_wait wait;
    unsigned int offset;
    int result = 0;
    if (!pgc_found || pgc_stopped) return;
    if (pgc_room == 0U)
    {
        pgc_send();
        pgc_wait_begin(&wait);
        while ((pgc_room = (pgc_command_read() - pgc_write - 1U) & 255U) < PGC_FREE_MINIMUM)
        {
            pgc_drain_errors();
            if (pgc_stopped || pgc_wait_over(&wait, pgc_limit))
            {
                pgc_stopped = TRUE;
                return;
            }
        }
    }
    offset = PGC_OUT + pgc_write;
    pgc_ring[pgc_write] = value;
    /* The usual case while checking lightly: one write, one read-back. */
    if (pgc_light && !PGC_DOUBTFUL(value))
    {
        pgc_poke(offset, value);
        if (pgc_peek(offset) == value) ++pgc_writes;
        else
        {
            ++pgc_retries;
            pgc_checking(FALSE);
            pgc_after_failure = TRUE;
            result = pgc_put(offset, value, FALSE);
        }
    }
    else result = pgc_put(offset, value, FALSE);
    if (result < 0)
    {
        pgc_stopped = TRUE;
        return;
    }
    if (result > 0)
    {
        pgc_recheck[pgc_write >> 3] |= (unsigned char)(1U << (pgc_write & 7U));
        ++pgc_rechecks;
    }
    pgc_write = (pgc_write + 1U) & 255U;
    --pgc_room;
    /* Let the board start on long commands. */
    if ((pgc_write & 63U) == 0U) pgc_send();
}

static void pgc_int(int value)
{
    unsigned int bits = (unsigned int)value;
    pgc_byte((unsigned char)(bits & 0xFFU));
    pgc_byte((unsigned char)((bits >> 8) & 0xFFU));
}

/* 16.16 with the integer word first, each word low byte first. */
static void pgc_fixed(long value)
{
    unsigned long bits = (unsigned long)value;
    pgc_byte((unsigned char)((bits >> 16) & 0xFFUL));
    pgc_byte((unsigned char)((bits >> 24) & 0xFFUL));
    pgc_byte((unsigned char)(bits & 0xFFUL));
    pgc_byte((unsigned char)((bits >> 8) & 0xFFUL));
}

static void pgc_real(double value)
{
    long fixed;
    if (!(value == value)) fixed = 0L;
    else if (value >= 32767.0 + 65535.0 / 65536.0) fixed = 0x7FFFFFFFL;
    else if (value <= -32768.0) fixed = -0x7FFFFFFFL - 1L;
    else fixed = (long)(value * 65536.0);
    pgc_fixed(fixed);
}

/* Wait for count read-back bytes, of which asked are newly requested (a
 * request whose reply is read in pieces counts them all with the first). A
 * failed wait ends communication only when fail is set; probes and
 * identification just report it, and pgc_received says how many came. A board
 * write pointer claiming more replies than were asked for is a misread,
 * and is taken as no reply yet; the same claim eight times in a row means
 * the host's read pointer is wrong, and the newest replies are the ones
 * asked for. */
static int pgc_read(unsigned char *reply, unsigned int count, unsigned int asked,
                    unsigned long limit, int fail)
{
    Pgc_wait wait;
    unsigned int write, last = 256U, same = 0U;
    unsigned char value;
    pgc_received = 0U;
    if (!pgc_found || pgc_stopped) return FALSE;
    if (pgc_due != PGC_ANY) pgc_due += asked;
    pgc_publish();
    pgc_wait_begin(&wait);
    while (count != 0U && !pgc_stopped)
    {
        write = pgc_ptr(PGC_IN_WRITE);
        if (!pgc_got) write = pgc_reply_read;
        if (pgc_due != PGC_ANY && ((write - pgc_reply_read) & 255U) > pgc_due)
        {
            if (pgc_in_step(&pgc_reply_read, write, PGC_IN_READ)) ++pgc_misreads;
            same = write == last ? same + 1U : 0U;
            last = write;
            if (same >= 8U)
            {
                pgc_reply_read = (write - pgc_due) & 255U;
                (void)pgc_set(PGC_IN_READ, (unsigned char)pgc_reply_read);
                same = 0U;
            }
            write = pgc_reply_read;
        }
        if (write != pgc_reply_read)
        {
            value = pgc_ptr(PGC_IN + pgc_reply_read);
            if (pgc_got)
            {
                *reply++ = value;
                ++pgc_received;
                pgc_reply_read = (pgc_reply_read + 1U) & 255U;
                if (!pgc_set(PGC_IN_READ, (unsigned char)pgc_reply_read)) break;
                if (pgc_due != PGC_ANY && pgc_due != 0U) --pgc_due;
                --count;
                continue;
            }
        }
        pgc_drain_errors();
        if (pgc_wait_over(&wait, limit))
        {
            if (fail) pgc_stopped = TRUE;
            return FALSE;
        }
    }
    if (pgc_stopped) return FALSE;
    /* Commands run in order: errors from those before the request are
     * already in the error FIFO once its reply is. */
    pgc_drain_errors();
    return TRUE;
}

int pgc_flagrd(unsigned char flag, unsigned char *reply, unsigned int bytes)
{
    pgc_byte(0x51U);
    pgc_byte(flag);
    return pgc_read(reply, bytes, bytes, pgc_limit, TRUE);
}

static void pgc_discard(void);

/* FLAGRD 21: the viewport's x1, x2, y1 and y2 as hex-mode Ints. A FLAGRD 4
 * behind it tells a board without the flag, which answers only that one:
 * its single byte comes first, and no more follow within the probe's
 * deadline. Any error the board reports for the missing flag is dropped. */
int pgc_viewport(unsigned int *x1, unsigned int *x2, unsigned int *y1,
                 unsigned int *y2)
{
    unsigned char reply[9];
    unsigned int errors;
    pgc_drain_errors();
    errors = pgc_errors;
    pgc_byte(0x51U); pgc_byte(21U);
    pgc_byte(0x51U); pgc_byte(4U);
    if (!pgc_read(reply, 1U, 9U, pgc_limit, TRUE)) return -1;
    if (pgc_read(reply + 1, 8U, 0U, PGC_PROBE_TICKS, FALSE))
    {
        *x1 = reply[0] | ((unsigned int)reply[1] << 8);
        *x2 = reply[2] | ((unsigned int)reply[3] << 8);
        *y1 = reply[4] | ((unsigned int)reply[5] << 8);
        *y2 = reply[6] | ((unsigned int)reply[7] << 8);
        return 1;
    }
    if (pgc_stopped || pgc_received != 0U)
    {
        pgc_stopped = TRUE;
        return -1;
    }
    pgc_discard();
    pgc_errors = errors;
    return 0;
}

/* TRUE once the board clears a restart flag within limit ticks. */
static int pgc_flag_clears(unsigned int offset, unsigned long limit)
{
    Pgc_wait wait;
    pgc_wait_begin(&wait);
    for (;;)
    {
        if (pgc_get(offset) == 0U && pgc_got) return TRUE;
        if (pgc_wait_over(&wait, limit)) return FALSE;
    }
}

/* Error reports on, and the flag's 1 known for pgc_bus_works(). */
static void pgc_enable_errors(void)
{
    unsigned char value;
    pgc_canary = FALSE;
    (void)pgc_put(PGC_ERROR_ENABLE, 1U, TRUE);
    value = pgc_get(PGC_ERROR_ENABLE);
    pgc_canary = pgc_got && value == 1U;
}

/* Set a restart flag and wait for the board to clear it, which it does at
 * a vertical interrupt; put the old value back if it does not. A restart
 * may also clear the communication area, so error reports are enabled
 * again after one. */
static int pgc_restart(unsigned int offset, unsigned long limit)
{
    unsigned char old = pgc_get(offset);
    int done;
    (void)pgc_set(offset, 1U);
    done = pgc_flag_clears(offset, limit);
    if (!done) (void)pgc_set(offset, old);
    else pgc_enable_errors();
    return done;
}

/* Discard replies and errors left by an earlier program: a board whose
 * read-back FIFO is full waits, mid-command, for the host to read. */
static void pgc_discard(void)
{
    pgc_reply_read = pgc_steady(PGC_IN_WRITE);
    (void)pgc_set(PGC_IN_READ, (unsigned char)pgc_reply_read);
    pgc_due = 0U;
    pgc_error_read = pgc_steady(PGC_ERR_WRITE);
    (void)pgc_set(PGC_ERR_READ, (unsigned char)pgc_error_read);
}

/* Start where the board is, once it has run what it was given, which also
 * shows that its pointers were read right. "CX " selects hex mode from
 * either mode. Then COLOR 5Ah and FLAGRD 4 must read back 5Ah: only then is
 * the board running these commands, not answering older ones (whose
 * replies are skipped), and the next reply must answer COLOR A5h. */
static int pgc_hello(unsigned long limit)
{
    Pgc_wait wait;
    unsigned int write, read, n;
    unsigned char value;
    pgc_stopped = FALSE;
    if (pgc_gave_up) return FALSE;
    pgc_wait_begin(&wait);
    do
    {
        write = pgc_steady(PGC_OUT_WRITE);
        read = pgc_steady(PGC_OUT_READ);
    } while (write != read && !pgc_wait_over(&wait, PGC_SECOND_TICKS));
    pgc_write = pgc_sent = write;
    pgc_board_read = read;
    pgc_room = 0U;
    pgc_doubts = 0U;
    for (n = 0; n < sizeof(pgc_recheck); ++n) pgc_recheck[n] = 0U;
    pgc_rechecks = 0U;
    pgc_due = PGC_ANY;
    pgc_byte('C'); pgc_byte('X'); pgc_byte(' ');
    pgc_byte(0x06U); pgc_byte(0x5AU);
    pgc_byte(0x51U); pgc_byte(4U);
    for (n = 0; n < 1024U; ++n)
    {
        if (!pgc_read(&value, 1U, 1U, limit, FALSE)) return FALSE;
        if (value != 0x5AU) continue;
        /* Old replies could hold 5Ah by chance. */
        pgc_byte(0x06U); pgc_byte(0xA5U);
        pgc_byte(0x51U); pgc_byte(4U);
        if (!pgc_read(&value, 1U, 1U, limit, FALSE) || value != 0xA5U) return FALSE;
        pgc_due = 0U;
        return TRUE;
    }
    return FALSE;
}

/* Shared memory must keep the error enable flag's 0 and 1, which the
 * board itself only reads; then the board must answer (pgc_hello).
 *   A cold restart in progress (flag 1) is waited out first. A board that
 * answers is not restarted: the firmware acts on a restart flag at its
 * next vertical interrupt, and a restart landing among the commands that
 * follow would garble them. One that does not answer gets a warm restart,
 * which stops a command list or DMA left by another program and resets
 * the FIFO pointers; on a PG-640A it also ends Self-test B, whose last test
 * exercises the FIFOs until the host writes this flag. The board clears
 * the flag when done; one that leaves it set gets its old value back.
 * Still no answer: a cold restart starts the board afresh, as at
 * power-up, which also frees one stuck in the middle of a command. A
 * board that fails is left with its error enable flag restored. */
static int pgc_try(unsigned int segment)
{
    unsigned char saved, first, second;
    int restarted;
    pgc_seg = segment;
#ifdef MTX_PGC_TEST
    mtx_pgc_test_select(segment);
#else
    pgc_area = (volatile unsigned char _far *)((unsigned long)segment << 16);
#endif
    pgc_found = pgc_stopped = pgc_canary = FALSE;
    pgc_checking(FALSE);
    pgc_clean = 0U;
    pgc_retries = pgc_misreads = 0UL;
    pgc_gap = pgc_gap_full = pgc_gap_first;
    pgc_gap_back = FALSE;
    pgc_gap_after = 256UL;
    pgc_gap_since = pgc_writes;
    /* How much spacing this PC needs is not known yet, so the first read
     * has the most. */
    if (!pgc_gap_fixed) pgc_gap = PGC_GAP_MAX;
    saved = pgc_get(PGC_ERROR_ENABLE);
    pgc_gap = pgc_gap_first;
    (void)pgc_put(PGC_ERROR_ENABLE, 0U, TRUE);
    first = pgc_get(PGC_ERROR_ENABLE);
    (void)pgc_put(PGC_ERROR_ENABLE, 1U, TRUE);
    second = pgc_get(PGC_ERROR_ENABLE);
    if (first == 0U && second == 1U)
    {
        pgc_found = pgc_canary = TRUE;
        pgc_errors = 0U;
        pgc_limit = PGC_PROBE_TICKS;
        pgc_discard();
        if (pgc_get(PGC_COLD_RESTART) != 1U ||
            pgc_flag_clears(PGC_COLD_RESTART, PGC_RESET_TICKS))
        {
            if (pgc_hello(PGC_PROBE_TICKS)) goto found;
            if (!pgc_gave_up)
            {
                restarted = pgc_restart(PGC_WARM_RESTART, PGC_PROBE_TICKS);
                pgc_discard();
                if (pgc_hello(restarted ? PGC_WAIT_TICKS : PGC_PROBE_TICKS)) goto found;
            }
            if (!pgc_gave_up && pgc_restart(PGC_COLD_RESTART, PGC_WAIT_TICKS))
            {
                pgc_discard();
                if (pgc_hello(PGC_WAIT_TICKS)) goto found;
            }
        }
    }
    pgc_found = pgc_stopped = pgc_canary = FALSE;
    (void)pgc_put(PGC_ERROR_ENABLE, saved, TRUE);
    return FALSE;
found:
    pgc_saved_enable = saved;
    return TRUE;
}

int pgc_open(void)
{
    unsigned char replies[2];
    unsigned int i;
    pgc_is_matrox = pgc_showing = pgc_restarted = FALSE;
    pgc_searching = TRUE;
    pgc_noticed = pgc_gave_up = pgc_search_started = FALSE;
    pgc_search_elapsed = 0UL;
    for (i = 0; i < sizeof(pgc_segments) / sizeof(pgc_segments[0]) && !pgc_gave_up; ++i)
        if (pgc_try(pgc_segments[i])) break;
    if (!pgc_found)
    {
        pgc_searching = FALSE;
        return FALSE;
    }
    /* IBM's self-test results mark an IBM PGC whatever its type byte reads,
     * so a misread type cannot send it Matrox's command forms. Both
     * manuals' FLAGRD takes one byte. Matrox's firmware answers flag 30
     * (text window); any board without it answers only the request that
     * follows. */
    pgc_board_type = pgc_steady(PGC_BOARD);
    if (pgc_steady(PGC_SELF_TEST) == 0xA5U && pgc_steady(PGC_SELF_TEST + 1U) == 0x5AU &&
        pgc_steady(PGC_SELF_TEST + 2U) == 0x55U && pgc_steady(PGC_SELF_TEST + 3U) == 0xAAU)
        pgc_board_type = PGC_BOARD_IBM;
    if (pgc_board_type != PGC_BOARD_IBM)
    {
        pgc_byte(0x51U); pgc_byte(30U);
        pgc_byte(0x51U); pgc_byte(4U);
        if (pgc_read(replies, 2U, 2U, PGC_PROBE_TICKS, FALSE)) pgc_is_matrox = TRUE;
        else if (!pgc_stopped) pgc_discard();
    }
    pgc_limit = PGC_WAIT_TICKS;
    (void)pgc_take_errors();
    if (!pgc_stopped && !pgc_gave_up)
    {
        pgc_searching = FALSE;
        return TRUE;
    }
    pgc_close();
    pgc_searching = FALSE;
    return FALSE;
}

/* Wait for the board to take every command given to it. */
static int pgc_drained(void)
{
    Pgc_wait wait;
    pgc_send();
    pgc_wait_begin(&wait);
    while (!pgc_stopped && pgc_command_read() != pgc_sent)
    {
        pgc_drain_errors();
        if (pgc_wait_over(&wait, PGC_PROBE_TICKS)) pgc_stopped = TRUE;
    }
    return !pgc_stopped;
}

/* An IBM PGC's display flags show a completed switch to display. */
static int pgc_shows(unsigned char display)
{
    Pgc_wait wait;
    unsigned char shown, done;
    pgc_wait_begin(&wait);
    for (;;)
    {
        shown = pgc_ptr(PGC_DISPLAY);
        if (pgc_got && shown == display)
        {
            done = pgc_ptr(PGC_DISPLAY_DONE);
            if (pgc_got && done == display) return TRUE;
        }
        if (pgc_wait_over(&wait, PGC_SECOND_TICKS)) return FALSE;
    }
}

int pgc_show(unsigned char display)
{
    unsigned int i;
    for (i = 0; i < 2U && !pgc_stopped; ++i)
    {
        pgc_displa(display);
        if (!pgc_drained()) return FALSE;
        if (!pgc_ibm() || pgc_shows(display))
        {
            pgc_showing = display == 0U;
            return TRUE;
        }
    }
    /* Still not switched: treated as lost contact, so that pgc_close()
     * restarts the board onto its text display. */
    pgc_stopped = TRUE;
    return FALSE;
}

/* ASCII mode and the error enable flag again. If contact was lost while
 * the board showed graphics, the PC's text may be hidden: a cold restart
 * makes the board start afresh on its emulator display. */
void pgc_close(void)
{
    Pgc_wait wait;
    if (!pgc_found) return;
    if (!pgc_stopped)
    {
        pgc_byte('C'); pgc_byte('A'); pgc_byte(' ');
        if (pgc_drained())
        {
            pgc_wait_begin(&wait);
            while (!pgc_wait_over(&wait, PGC_SWITCH_TICKS))
                ;
        }
    }
    pgc_canary = FALSE;
    if (pgc_stopped && pgc_showing)
    {
        (void)pgc_put(PGC_COLD_RESTART, 1U, TRUE);
        pgc_restarted = pgc_flag_clears(PGC_COLD_RESTART, PGC_WAIT_TICKS);
    }
    (void)pgc_put(PGC_ERROR_ENABLE, pgc_saved_enable, TRUE);
    pgc_found = FALSE;
}

void pgc_resetf(void) { pgc_byte(0x04U); pgc_publish(); }
void pgc_displa(unsigned char flag)
{
    pgc_byte(0xD0U); pgc_byte(flag); pgc_publish();
    /* Graphics may be on show from now until pgc_show() confirms a switch
     * back. */
    if (flag == 0U) pgc_showing = TRUE;
}
void pgc_clears(unsigned char color) { pgc_byte(0x0FU); pgc_byte(color); pgc_publish(); }
void pgc_color(unsigned char color) { pgc_byte(0x06U); pgc_byte(color); pgc_publish(); }
void pgc_prmfil(unsigned char flag) { pgc_byte(0xE9U); pgc_byte(flag); pgc_publish(); }
void pgc_lutsav(void) { pgc_byte(0xEDU); pgc_publish(); }

/* AREAPT: every one of the 16 rows of the area pattern mask is row. */
void pgc_areapt(unsigned int row)
{
    unsigned int i;
    pgc_byte(0xE7U);
    for (i = 0; i < 16U; ++i) pgc_int((int)row);
    pgc_publish();
}

void pgc_linfun(unsigned char function) { pgc_byte(0xEBU); pgc_byte(function); pgc_publish(); }
void pgc_linpat(unsigned int pattern) { pgc_byte(0xEAU); pgc_int((int)pattern); pgc_publish(); }
/* Matrox firmware only (PG-640A manual): 0 draws pattern and text-cell
 * backgrounds in the BCOLOR color, 1 leaves them transparent. */
void pgc_colmod(unsigned char mode) { pgc_byte(0xCAU); pgc_byte(mode); pgc_publish(); }
void pgc_lutint(unsigned char state) { pgc_byte(0xECU); pgc_byte(state); pgc_publish(); }

/* LUTX (E6h) takes 8-bit components on Matrox boards; LUT (EEh) takes
 * values modulo 16, so an IBM PGC gets each component's high four bits. */
void pgc_lut(unsigned char index, unsigned char red, unsigned char green,
             unsigned char blue)
{
    if (pgc_is_matrox)
    {
        pgc_byte(0xE6U); pgc_byte(index);
        pgc_byte(red); pgc_byte(green); pgc_byte(blue);
    }
    else
    {
        pgc_byte(0xEEU); pgc_byte(index);
        pgc_byte((unsigned char)(red >> 4));
        pgc_byte((unsigned char)(green >> 4));
        pgc_byte((unsigned char)(blue >> 4));
    }
    pgc_publish();
}

void pgc_vwport(int x1, int x2, int y1, int y2)
{
    pgc_byte(0xB2U);
    pgc_int(x1); pgc_int(x2); pgc_int(y1); pgc_int(y2);
    pgc_publish();
}

void pgc_window(double x1, double x2, double y1, double y2)
{
    pgc_byte(0xB3U);
    pgc_real(x1); pgc_real(x2); pgc_real(y1); pgc_real(y2);
    pgc_publish();
}

/* The IBM manual gives PROJCT a one-byte angle; the PG-640A manual an Int. */
void pgc_projct(int angle)
{
    pgc_byte(0xB0U);
    if (pgc_is_matrox) pgc_int(angle);
    else pgc_byte((unsigned char)angle);
    pgc_publish();
}

void pgc_distan(double distance) { pgc_byte(0xB1U); pgc_real(distance); pgc_publish(); }
void pgc_cliph(unsigned char flag) { pgc_byte(0xAAU); pgc_byte(flag); pgc_publish(); }
void pgc_clipy(unsigned char flag) { pgc_byte(0xABU); pgc_byte(flag); pgc_publish(); }
void pgc_mdiden(void) { pgc_byte(0x90U); pgc_publish(); }

void pgc_mdorg(double x, double y, double z)
{
    pgc_byte(0x91U);
    pgc_real(x); pgc_real(y); pgc_real(z);
    pgc_publish();
}

void pgc_mdrotz(int degrees) { pgc_byte(0x95U); pgc_int(degrees); pgc_publish(); }
void pgc_vwiden(void) { pgc_byte(0xA0U); pgc_publish(); }

void pgc_vwrpt(double x, double y, double z)
{
    pgc_byte(0xA1U);
    pgc_real(x); pgc_real(y); pgc_real(z);
    pgc_publish();
}

void pgc_vwrotx(int degrees) { pgc_byte(0xA3U); pgc_int(degrees); pgc_publish(); }

void pgc_poly3(unsigned int count, const Vertex TG_HUGE *const *vertices)
{
    unsigned int i;
    pgc_byte(0x32U);
    pgc_byte((unsigned char)count);
    for (i = 0; i < count; ++i)
    {
        pgc_fixed(soft3d_fixed16(&vertices[i]->x));
        pgc_fixed(soft3d_fixed16(&vertices[i]->y));
        pgc_fixed(soft3d_fixed16(&vertices[i]->z));
    }
    pgc_publish();
}

void pgc_poly(unsigned int count, const Soft3d_screen_point *points)
{
    unsigned int i;
    pgc_byte(0x30U);
    pgc_byte((unsigned char)count);
    for (i = 0; i < count; ++i)
    {
        pgc_fixed((long)((unsigned long)points[i].x << 16));
        pgc_fixed((long)((unsigned long)points[i].y << 16));
    }
    pgc_publish();
}

void pgc_move(double x, double y) { pgc_byte(0x10U); pgc_real(x); pgc_real(y); pgc_publish(); }
void pgc_tsize(double size) { pgc_byte(0x81U); pgc_real(size); pgc_publish(); }

void pgc_tjust(unsigned char horizontal, unsigned char vertical)
{
    pgc_byte(0x85U); pgc_byte(horizontal); pgc_byte(vertical);
    pgc_publish();
}

void pgc_text(const char *text)
{
    pgc_byte(0x80U);
    pgc_byte(0x22U);
    for (; *text != '\0'; ++text)
        pgc_byte(*text == '"' ? (unsigned char)'\'' : (unsigned char)*text);
    pgc_byte(0x22U);
    pgc_publish();
}
#endif
