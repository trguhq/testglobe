/* PGC command module against simulated IBM PGC and Matrox PG-640A boards,
 * including the bus faults of fast PCs that PGCIMG found on real boards:
 * accesses too close together, failed accesses at any spacing, and the
 * rubbish a failed read returns. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "testglob.h"
#include "mtx_pgc.h"

#define KIND_ABSENT 0
#define KIND_RAM 1
#define KIND_PGC 2
#define LOG_BYTES 65536U
/* What port 61h reads as, and so what a failed read can return. */
#define PORT_VALUE 0x30U
/* Simulated time is counted in bus cycles of about a microsecond: each
 * port read and each access to the area. The board's processor runs
 * every BOARD_STEP cycles; with hold_model, only once the host has left
 * the bus alone for HOLD_QUIET cycles. A vertical interrupt comes every
 * VSYNC cycles while the board runs. */
#define BOARD_STEP 16UL
#define HOLD_QUIET 32UL
#define VSYNC 2000UL
#define RUBBISH_FF 0
#define RUBBISH_BUS 1
#define RUBBISH_RANDOM 2

/* One communication area per probed segment: C6000h and C6400h. */
static unsigned char areas[2][1024];
static int kinds[2];
static int selected = -1;
/* Matrox firmware (FLAGRD 30, LUTX, two-byte PROJCT) or IBM's, and the
 * screen RESETF's viewport reports through FLAGRD 21. */
static int pg640a_model;
static unsigned int screen_x2 = 639U, screen_y2 = 479U;
/* Firmware state: mode, the command being collected, the current color
 * (FLAGRD 4 reads it) and the commands run. */
static int hex_mode[2];
static unsigned char pending[128];
static unsigned int pending_count;
static unsigned char current_color;
static unsigned char logged[LOG_BYTES];
static unsigned int logged_count;
static unsigned long paused_runs;
static int overrun, overwritten, stall_errors;
static unsigned int queued_errors;
static unsigned char error_codes[8];
static unsigned long writes_to_area;
static unsigned long sim_time, last_access, last_run, last_vsync, port_reads;
/* Restarts: hold_model (above); warm_ignored, a board that leaves the warm
 * restart flag set; self_test_loop, PG-640A Self-test B5, which ends only
 * on a restart; cold_frames, vertical interrupts before a cold restart in
 * progress finishes. */
static int hold_model, warm_ignored, self_test_loop;
/* A compatible board without FLAGRD 21: no answer, and error 1. */
static int no_flag21;
static unsigned int cold_frames, warm_restarts, cold_restarts;
/* IBM display flags: the DISPLA being carried out (-1 for none), and a
 * board that ignores the next one. */
static int display_asked = -1, display_ignore_once;
/* Bus faults. race_cycles: an access within that many cycles of the last
 * one is cut short. fail_percent: each access fails at random.
 * flaky_every/burst_length: every so often, burst_length accesses in a
 * row fail. fail_from: faults only from that access on. A failed write is
 * lost; a failed read returns rubbish. target_*: reads of one offset
 * return target_value, target_left times. */
static unsigned long race_cycles, flaky_every, burst_length, burst_left, fail_from;
static unsigned long accesses, failed_accesses, seed = 1UL;
static unsigned int fail_percent;
static int rubbish_mode;
static unsigned int target_offset = 0xFFFFU;
static unsigned long target_left;
static unsigned char target_value;

static unsigned long random_next(void)
{
    seed = (seed * 1103515245UL + 12345UL) & 0xFFFFFFFFUL;
    return (seed >> 16) & 0x7FFFUL;
}

clock_t mtx_pgc_test_clock(void)
{
    return (clock_t)((double)sim_time * (double)CLOCKS_PER_SEC / 1000000.0);
}

static void run_board(int which);
static void maybe_run(void)
{
    if (selected < 0 || kinds[selected] != KIND_PGC) return;
    if (sim_time - last_run < BOARD_STEP) return;
    if (hold_model && sim_time - last_access < HOLD_QUIET) return;
    last_run = sim_time;
    run_board(selected);
}

unsigned char mtx_pgc_test_port(void)
{
    ++sim_time;
    ++port_reads;
    maybe_run();
    return PORT_VALUE;
}

static int access_fails(void)
{
    int fails = FALSE;
    ++accesses;
    if (race_cycles != 0UL && sim_time - last_access <= race_cycles) fails = TRUE;
    if (accesses >= fail_from)
    {
        if (fail_percent != 0U && random_next() % 100UL < fail_percent) fails = TRUE;
        if (burst_left != 0UL)
        {
            --burst_left;
            fails = TRUE;
        }
        else if (flaky_every != 0UL && accesses % flaky_every == 0UL)
        {
            burst_left = burst_length - 1UL;
            fails = TRUE;
        }
    }
    if (fails) ++failed_accesses;
    return fails;
}

static unsigned char rubbish(void)
{
    if (rubbish_mode == RUBBISH_BUS) return PORT_VALUE;
    if (rubbish_mode == RUBBISH_RANDOM) return (unsigned char)random_next();
    return 0xFFU;
}

/* Parameter bytes after each hex opcode, -1 for variable length. */
static int parameter_length(unsigned char opcode, const unsigned char *bytes,
                            unsigned int available)
{
    switch (opcode)
    {
        case 0x04: case 0x90: case 0xA0: case 0xED: return 0;
        case 0x51: case 0xD0: case 0x0F: case 0x06: case 0xE9: case 0xEC:
        case 0xAA: case 0xAB: return 1;
        case 0x95: case 0xA3: case 0x85: return 2;
        case 0xB0: return pg640a_model ? 2 : 1;
        case 0xB1: case 0x81: case 0xEE: return 4;
        case 0xE6: assert(pg640a_model); return 4;
        case 0xB2: case 0x10: return 8;
        case 0xE7: return 32;
        case 0xEA: return 2;
        case 0xEB: return 1;
        case 0xCA: assert(pg640a_model); return 1;
        case 0x91: case 0xA1: return 12;
        case 0xB3: return 16;
        case 0x32: return available < 2U ? -1 : 1 + 12 * bytes[1];
        case 0x30: return available < 2U ? -1 : 1 + 8 * bytes[1];
        case 0x43: return 2;
        case 0x80:
        {
            unsigned int i;
            for (i = 2; i < available; ++i) if (bytes[i] == 0x22) return (int)i;
            return -1;
        }
        default:
            assert(!"Unknown PGC opcode");
            return 0;
    }
}

/* Reply bytes a complete command needs room for. */
static unsigned int reply_length(const unsigned char *command)
{
    if (command[0] != 0x51) return 0U;
    if (command[1] == 30 && !pg640a_model) return 0U;
    if (command[1] == 21 && no_flag21) return 0U;
    return command[1] == 21 ? 8U : 1U;
}

static void reply(unsigned char *area, unsigned char value)
{
    area[0x100 + area[0x302]] = value;
    area[0x302] = (unsigned char)(area[0x302] + 1);
}

static void execute(int which, const unsigned char *command, unsigned int length)
{
    unsigned char *area = areas[which];
    assert(logged_count + length < LOG_BYTES);
    memcpy(logged + logged_count, command, length);
    logged_count += length;
    if (command[0] == 0x43)
    {
        assert(command[2] == 0x20 && (command[1] == 'X' || command[1] == 'A'));
        hex_mode[which] = command[1] == 'X';
        return;
    }
    if (command[0] == 0x06) current_color = command[1];
    if (command[0] == 0xD0 && !pg640a_model)
    {
        assert(command[1] <= 1U);
        if (display_ignore_once) display_ignore_once = 0;
        else display_asked = command[1];
    }
    if (command[0] == 0x51)
    {
        if (command[1] == 30 && !pg640a_model) return; /* IBM: no such flag */
        if (command[1] == 21 && no_flag21)
        {
            /* Parameter out of range. */
            area[0x200 + area[0x304]] = 1;
            area[0x304] = (unsigned char)(area[0x304] + 1);
            return;
        }
        if (command[1] == 21)
        {
            reply(area, 0); reply(area, 0);
            reply(area, (unsigned char)screen_x2); reply(area, (unsigned char)(screen_x2 >> 8));
            reply(area, 0); reply(area, 0);
            reply(area, (unsigned char)screen_y2); reply(area, (unsigned char)(screen_y2 >> 8));
            return;
        }
        if (command[1] == 4) reply(area, current_color);
        else reply(area, (unsigned char)(command[1] + 100));
    }
}

/* The restart flags and the IBM display flags change at a vertical
 * interrupt. The IBM PGC's interrupt checks the cold restart flag even
 * while the board is stuck in a command. */
static void vertical_interrupt(int which)
{
    unsigned char *area = areas[which];
    if (area[0x306] == 1U)
    {
        if (cold_frames != 0U)
        {
            --cold_frames;
            return;
        }
        /* The ROM's power-up entry: emulator display, ASCII mode, and both
         * flags cleared when initialization ends. */
        memset(area + 0x300, 0, 6);
        pending_count = 0;
        hex_mode[which] = 0;
        self_test_loop = 0;
        paused_runs = 0UL;
        display_asked = -1;
        if (!pg640a_model) area[0x30C] = area[0x30D] = 1;
        area[0x306] = area[0x307] = 0;
        ++cold_restarts;
        return;
    }
    if (area[0x307] != 0U && !warm_ignored)
    {
        /* Halt, reset the FIFO pointers, then clear the flag. */
        memset(area + 0x300, 0, 6);
        pending_count = 0;
        self_test_loop = 0;
        area[0x307] = 0;
        ++warm_restarts;
    }
    if (display_asked >= 0)
    {
        if (area[0x30C] != (unsigned char)display_asked) area[0x30C] = (unsigned char)display_asked;
        else
        {
            area[0x30D] = (unsigned char)display_asked;
            display_asked = -1;
        }
    }
}

/* The board takes every published byte unless paused, stuck in a self
 * test, waiting for room for a reply, or stopped by a full error FIFO;
 * ASCII mode only looks for "CX ". */
static void run_board(int which)
{
    unsigned char *area = areas[which];
    unsigned int free_replies;
    int length;
    if (kinds[which] != KIND_PGC) return;
    if (sim_time - last_vsync >= VSYNC)
    {
        last_vsync = sim_time;
        vertical_interrupt(which);
    }
    if (area[0x306] == 1U || self_test_loop) return;
    if (paused_runs != 0UL)
    {
        --paused_runs;
        return;
    }
    while (queued_errors != 0U &&
           (unsigned char)(area[0x304] + 1) != area[0x305])
    {
        area[0x200 + area[0x304]] = error_codes[--queued_errors];
        area[0x304] = (unsigned char)(area[0x304] + 1);
    }
    if (stall_errors && (unsigned char)(area[0x304] + 1) == area[0x305]) return;
    while (area[0x301] != area[0x300])
    {
        pending[pending_count++] = area[area[0x301]];
        if (!hex_mode[which])
        {
            area[0x301] = (unsigned char)(area[0x301] + 1);
            if (pending_count == 3U)
            {
                if (memcmp(pending, "CX ", 3) == 0) execute(which, pending, 3);
                memmove(pending, pending + 1, 2);
                pending_count = 2;
                if (hex_mode[which]) pending_count = 0;
            }
            continue;
        }
        length = parameter_length(pending[0], pending, pending_count);
        if (length >= 0 && pending_count == (unsigned int)length + 1U)
        {
            /* A reply needs room in the read-back FIFO; until the host
             * makes it, the board waits in the middle of the command. */
            free_replies = (unsigned char)(area[0x303] - area[0x302] - 1);
            if (free_replies < reply_length(pending))
            {
                --pending_count;
                return;
            }
            area[0x301] = (unsigned char)(area[0x301] + 1);
            execute(which, pending, pending_count);
            pending_count = 0;
        }
        else area[0x301] = (unsigned char)(area[0x301] + 1);
        assert(pending_count < sizeof(pending));
    }
}

void mtx_pgc_test_select(unsigned int segment)
{
    assert(segment == 0xC600U || segment == 0xC640U);
    selected = segment == 0xC640U ? 1 : 0;
}

unsigned char mtx_pgc_test_read(unsigned int offset)
{
    int fails;
    assert(selected >= 0 && offset < 1024U);
    ++sim_time;
    fails = access_fails();
    last_access = sim_time;
    maybe_run();
    if (kinds[selected] == KIND_ABSENT) return 0xFFU;
    if (fails) return rubbish();
    if (offset == target_offset && target_left != 0UL)
    {
        --target_left;
        return target_value;
    }
    return areas[selected][offset];
}

void mtx_pgc_test_write(unsigned int offset, unsigned char value)
{
    unsigned char *area;
    int fails;
    assert(selected >= 0 && offset < 1024U);
    ++sim_time;
    fails = access_fails();
    last_access = sim_time;
    maybe_run();
    ++writes_to_area;
    if (kinds[selected] == KIND_ABSENT || fails) return;
    area = areas[selected];
    if (offset == 0x300U)
    {
        /* The new write pointer may never pass the board's read pointer. */
        unsigned int unread = (unsigned char)(area[0x300] - area[0x301]);
        unsigned int added = (unsigned char)(value - area[0x300]);
        if (unread + added > 255U) overrun = 1;
    }
    /* Nor may a byte the board has been given but not yet run change. */
    if (offset < 0x100U && kinds[selected] == KIND_PGC &&
        (unsigned char)(offset - area[0x301]) < (unsigned char)(area[0x300] - area[0x301]))
        overwritten = 1;
    area[offset] = value;
}

static void no_faults(void)
{
    race_cycles = flaky_every = burst_length = burst_left = fail_from = 0UL;
    fail_percent = 0U;
    rubbish_mode = RUBBISH_FF;
    target_offset = 0xFFFFU;
    target_left = 0UL;
}

static void reset(int kind0, int kind1, int model_640a)
{
    memset(areas, 0, sizeof(areas));
    kinds[0] = kind0; kinds[1] = kind1;
    hex_mode[0] = hex_mode[1] = 0;
    pending_count = 0; logged_count = 0; current_color = 0;
    paused_runs = 0UL; overrun = overwritten = 0; stall_errors = 0; queued_errors = 0;
    hold_model = warm_ignored = self_test_loop = no_flag21 = 0;
    cold_frames = warm_restarts = cold_restarts = 0U;
    display_asked = -1; display_ignore_once = 0;
    no_faults();
    accesses = failed_accesses = 0UL;
    pg640a_model = model_640a;
    screen_x2 = 639U; screen_y2 = 479U;
    /* The IBM ROM leaves its self-test results at 3FBh-3FEh, its board type
     * 3 at 3F8h and the emulator display in its display flags. */
    if (!model_640a)
    {
        int i;
        for (i = 0; i < 2; ++i)
        {
            if (kinds[i] != KIND_PGC) continue;
            areas[i][0x3F8] = 3;
            areas[i][0x3FB] = 0xA5; areas[i][0x3FC] = 0x5A;
            areas[i][0x3FD] = 0x55; areas[i][0x3FE] = 0xAA;
            areas[i][0x30C] = areas[i][0x30D] = 1;
        }
    }
    selected = 0;
}

/* Let the board run everything given to it. */
static void settle(void)
{
    unsigned int i;
    for (i = 0; i < 4U; ++i)
    {
        sim_time += VSYNC;
        run_board(selected);
    }
}

static void expect(const unsigned char *bytes, unsigned int count)
{
    unsigned int i;
    settle();
    assert(logged_count == count);
    for (i = 0; i < count; ++i) assert(logged[i] == bytes[i]);
    logged_count = 0;
}

/* "CX ", then COLOR 5Ah/FLAGRD 4 and COLOR A5h/FLAGRD 4; a board that is not
 * IBM's is asked for Matrox's flag 30. */
static void expect_probe(int asked_flag30)
{
    static const unsigned char probe[] = {
        0x43, 'X', ' ', 0x06, 0x5A, 0x51, 4, 0x06, 0xA5, 0x51, 4, 0x51, 30, 0x51, 4
    };
    expect(probe, asked_flag30 ? 15U : 11U);
}

static void statistics(unsigned long *retries, unsigned long *misreads,
                       unsigned int *spacing, int *light)
{
    pgc_statistics(retries, misreads, spacing, light);
}

/* Search hooks: the notice records when and where; the search is ended
 * cancel_after cycles after the notice (never with 0). */
static unsigned int notices, noticed_segment;
static unsigned long noticed_at, cancel_after;
static void search_notice(unsigned int segment)
{
    ++notices;
    noticed_segment = segment;
    noticed_at = sim_time;
}
static int search_cancelled(void)
{
    return cancel_after != 0UL && notices != 0U && sim_time >= noticed_at + cancel_after;
}

/* Commands whose bytes the board must run exactly: every value from 0 to
 * 255 as a color, LUT entries and two-dimensional polygons. */
static void send_workload(unsigned int rounds)
{
    Soft3d_screen_point screen[4];
    unsigned int i, round;
    for (round = 0; round < rounds; ++round)
    {
        for (i = 0; i < 256U; ++i) pgc_color((unsigned char)i);
        pgc_lut((unsigned char)round, 0xFF, 0x80, (unsigned char)round);
        screen[0].x = 0; screen[0].y = 479; screen[1].x = 639; screen[1].y = (long)round;
        screen[2].x = 320; screen[2].y = 240; screen[3].x = 255; screen[3].y = 48;
        pgc_poly(4, screen);
    }
}

static void expect_workload(unsigned int rounds)
{
    unsigned int i, round, at = 0;
    settle();
    for (round = 0; round < rounds; ++round)
    {
        for (i = 0; i < 256U; ++i)
        {
            assert(logged[at] == 0x06 && logged[at + 1U] == (unsigned char)i);
            at += 2U;
        }
        assert(logged[at] == 0xEE && logged[at + 1U] == (unsigned char)round);
        assert(logged[at + 2U] == 15 && logged[at + 3U] == 8 && logged[at + 4U] == (round >> 4));
        at += 5U;
        assert(logged[at] == 0x30 && logged[at + 1U] == 4);
        assert(logged[at + 2U] == 0 && logged[at + 4U] == 0 && logged[at + 6U] == 0xDF);
        assert(logged[at + 10U] == 0x7F && logged[at + 14U] == (unsigned char)round);
        assert(logged[at + 18U] == 0x40 && logged[at + 22U] == 0xF0);
        assert(logged[at + 26U] == 0xFF && logged[at + 30U] == 48);
        at += 34U;
    }
    assert(logged_count == at);
    logged_count = 0;
}

/* Under each fault model, the board runs exactly the bytes sent, never
 * gets bytes written over before it runs them, answers in step and
 * reports no errors. */
static unsigned int spacing_after_open;
static void check_faulty_bus(unsigned int rounds)
{
    unsigned char value;
    unsigned long retries, misreads;
    int light;
    assert(pgc_open() && !pgc_failed());
    pgc_statistics(&retries, &misreads, &spacing_after_open, &light);
    logged_count = 0;
    send_workload(rounds);
    assert(pgc_flagrd(4, &value, 1) && value == 255U && !pgc_failed());
    assert(logged_count >= 2U && logged[logged_count - 2U] == 0x51);
    logged_count -= 2U;
    expect_workload(rounds);
    assert(!overrun && !overwritten && pgc_take_errors() == 0U);
    pgc_close();
}

int main(void)
{
    unsigned char value;
    unsigned int i, spacing;
    unsigned long retries, misreads, before;
    int light;
    Vertex quad[3];
    const Vertex *corners[3];
    Soft3d_screen_point screen[3];

    setvbuf(stdout, NULL, _IONBF, 0);
    /* IBM PGC at C6000h, with stale replies and errors and an ASCII-mode
     * board: hex mode, error reports on, stale data discarded, and a board
     * that answers is not restarted. */
    reset(KIND_PGC, KIND_ABSENT, 0);
    areas[0][0x302] = 3; areas[0][0x304] = 2; areas[0][0x308] = 0;
    assert(pgc_open());
    assert(pgc_segment() == 0xC600U && !pgc_matrox() && pgc_ibm() && !pgc_failed());
    assert(pgc_board() == 3U && hex_mode[0] && areas[0][0x308] == 1);
    assert(warm_restarts == 0U && cold_restarts == 0U);
    assert(areas[0][0x303] == areas[0][0x302] && areas[0][0x305] == areas[0][0x304]);
    expect_probe(FALSE);
    assert(pgc_take_errors() == 0U);
    statistics(&retries, &misreads, &spacing, &light);
    assert(retries == 0UL && misreads == 0UL && spacing == 2U && !light);
    puts("PASS PGC probe: shared-memory flag test, hex mode from ASCII, COLOR 5Ah/A5h answers through FLAGRD 4, stale replies and errors discarded, and no restart of a board that answers");

    /* Commands, as the IBM Technical Reference encodes them. */
    pgc_resetf(); pgc_displa(0); pgc_clears(7); pgc_color(200); pgc_prmfil(1);
    pgc_lutsav(); pgc_lutint(255); pgc_lut(5, 0xFF, 0x80, 0x1F);
    pgc_vwport(0, 639, 0, 479); pgc_projct(69); pgc_cliph(0); pgc_clipy(0);
    pgc_mdiden(); pgc_mdrotz(-1); pgc_vwiden(); pgc_vwrotx(359); pgc_tjust(1, 3);
    pgc_linfun(0); pgc_linpat(0xFFFFU);
    {
        static const unsigned char simple[] = {
            0x04, 0xD0, 0, 0x0F, 7, 0x06, 200, 0xE9, 1, 0xED, 0xEC, 255,
            0xEE, 5, 15, 8, 1, 0xB2, 0, 0, 0x7F, 2, 0, 0, 0xDF, 1, 0xB0, 69,
            0xAA, 0, 0xAB, 0, 0x90, 0x95, 0xFF, 0xFF, 0xA0, 0xA3, 0x67, 1,
            0x85, 1, 3, 0xEB, 0, 0xEA, 0xFF, 0xFF
        };
        expect(simple, sizeof(simple));
    }
    /* Reals: integer word first, each word low byte first. */
    pgc_distan(3000.0);
    {
        static const unsigned char real[] = { 0xB1, 0xB8, 0x0B, 0, 0 };
        expect(real, sizeof(real));
    }
    pgc_window(-3.142, 3.142, -0.5, 1657.25);
    {
        static const unsigned char window[] = {
            0xB3, 0xFC, 0xFF, 0xA6, 0xDB, 0x03, 0x00, 0x5A, 0x24,
            0xFF, 0xFF, 0x00, 0x80, 0x79, 0x06, 0x00, 0x40
        };
        expect(window, sizeof(window));
    }
    pgc_mdorg(0.0, 0.0, 40000.0); pgc_vwrpt(0.0, -40000.0, sqrt(-1.0));
    settle();
    assert(logged_count == 26U && logged[0] == 0x91 && logged[13] == 0xA1);
    assert(logged[9] == 0xFF && logged[10] == 0x7F && logged[11] == 0xFF && logged[12] == 0xFF);
    assert(logged[18] == 0x00 && logged[19] == 0x80 && logged[20] == 0 && logged[21] == 0);
    assert(logged[22] == 0 && logged[23] == 0 && logged[24] == 0 && logged[25] == 0);
    logged_count = 0;
    quad[0].x = 1000.0f; quad[0].y = -0.5f; quad[0].z = 0.0f;
    quad[1].x = -999.25f; quad[1].y = 1.0f / 131072.0f; quad[1].z = 12.0f;
    quad[2].x = 0.0f; quad[2].y = 0.0f; quad[2].z = -1000.0f;
    for (i = 0; i < 3U; ++i) corners[i] = quad + i;
    pgc_poly3(3, corners);
    {
        static const unsigned char poly3[] = {
            0x32, 3,
            0xE8, 0x03, 0, 0, 0xFF, 0xFF, 0x00, 0x80, 0, 0, 0, 0,
            0x18, 0xFC, 0x00, 0xC0, 0, 0, 0, 0, 0x0C, 0, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0, 0x18, 0xFC, 0, 0
        };
        expect(poly3, sizeof(poly3));
    }
    screen[0].x = 0; screen[0].y = 479; screen[1].x = 639; screen[1].y = 0;
    screen[2].x = 320; screen[2].y = 240;
    pgc_poly(3, screen);
    {
        static const unsigned char poly[] = {
            0x30, 3, 0, 0, 0, 0, 0xDF, 1, 0, 0, 0x7F, 2, 0, 0, 0, 0, 0, 0,
            0x40, 1, 0, 0, 0xF0, 0, 0, 0
        };
        expect(poly, sizeof(poly));
    }
    /* AREAPT: 16 Ints, all FFFFh for a solid pattern. */
    pgc_areapt(0xFFFFU);
    settle();
    assert(logged_count == 33U && logged[0] == 0xE7);
    for (i = 1; i < 33U; ++i) assert(logged[i] == 0xFF);
    logged_count = 0;
    pgc_move(8.0, 471.0); pgc_tsize(8.0); pgc_text("FPS \"7\"");
    {
        static const unsigned char text[] = {
            0x10, 8, 0, 0, 0, 0xD7, 1, 0, 0, 0x81, 8, 0, 0, 0,
            0x80, 0x22, 'F', 'P', 'S', ' ', '\'', '7', '\'', 0x22
        };
        expect(text, sizeof(text));
    }
    assert(pgc_flagrd(4, &value, 1) && value == 200);
    settle();
    logged_count = 0;
    puts("PASS PGC commands: opcodes and parameters as the IBM reference gives them, Reals integer word first with saturation, 4-bit LUT components, quoted text, and FLAGRD 4 reading the current color");

    /* Flow control: the board pauses; more than a FIFO's worth waits for
     * room instead of overrunning, across the pointer wrap. */
    paused_runs = 40;
    for (i = 0; i < 300U; ++i) pgc_color((unsigned char)i);
    settle();
    assert(!overrun && !overwritten && !pgc_failed() && logged_count == 600U);
    for (i = 0; i < 300U; ++i) assert(logged[2U * i] == 0x06 && logged[2U * i + 1U] == (unsigned char)i);
    logged_count = 0;
    /* A full error FIFO stops the board; waits drain it. */
    stall_errors = 1;
    areas[0][0x304] = (unsigned char)(areas[0][0x305] - 1);
    for (i = 0; i < 300U; ++i) pgc_color(9);
    settle();
    assert(!pgc_failed() && logged_count == 600U && !overrun && !overwritten);
    stall_errors = 0;
    logged_count = 0;
    (void)pgc_take_errors();
    error_codes[0] = 4; error_codes[1] = 1; queued_errors = 2;
    assert(pgc_flagrd(4, &value, 1) && value == 9);
    assert(pgc_take_errors() == ((1U << 4) | (1U << 1)));
    assert(pgc_take_errors() == 0U);
    /* A misread error write pointer claims codes the board never wrote:
     * those slots hold no code from 1 to 11, so nothing is reported. */
    statistics(&retries, &before, &spacing, &light);
    target_offset = 0x304U; target_left = 3UL;
    target_value = (unsigned char)(areas[0][0x305] + 5U);
    assert(pgc_flagrd(4, &value, 1) && value == 9);
    assert(pgc_take_errors() == 0U && areas[0][0x305] == areas[0][0x304]);
    statistics(&retries, &misreads, &spacing, &light);
    assert(misreads > before);
    no_faults();
    logged_count = 0;
    puts("PASS PGC flow control: waits for FIFO room across the pointer wrap, drains a full error FIFO that stops the board, reports error codes as bits, and ignores codes a misread pointer claims");

    /* A board that stops: the deadline ends communication; later commands
     * are dropped and reads fail. */
    paused_runs = 0xFFFFFFFFUL;
    for (i = 0; i < 300U; ++i) pgc_color(1);
    assert(pgc_failed() && !overrun && !overwritten);
    writes_to_area = 0;
    pgc_color(2);
    assert(!pgc_flagrd(4, &value, 1) && writes_to_area == 0UL);
    paused_runs = 0;
    pgc_close();
    /* DISPLA 0 above left graphics on show: the board starts afresh. */
    assert(pgc_was_restarted() && cold_restarts == 1U && hex_mode[0] == 0);
    puts("PASS PGC deadline: a board that stops taking commands ends communication without overrun or further writes, and is restarted since it was showing graphics");

    /* close: ASCII mode again, error reports restored, and time for a
     * display switch to finish before returning to DOS. */
    reset(KIND_PGC, KIND_ABSENT, 0);
    areas[0][0x308] = 0;
    assert(pgc_open());
    logged_count = 0;
    before = sim_time;
    pgc_close();
    {
        static const unsigned char ascii[] = { 0x43, 'A', ' ' };
        expect(ascii, sizeof(ascii));
    }
    assert(sim_time - before >= 1000000UL / 6UL);
    assert(areas[0][0x308] == 0 && areas[0][0x301] == areas[0][0x300]);
    puts("PASS PGC close: queued commands run, ASCII mode is restored, error reporting returns to its saved state, and the board has a sixth of a second before DOS");

    /* PG-640A: board type 2 and FLAGRD 30 select LUTX and the Int angle. */
    reset(KIND_PGC, KIND_ABSENT, 1);
    areas[0][0x3F8] = 2;
    assert(pgc_open() && pgc_matrox() && pgc_board() == 2U && !pgc_ibm());
    expect_probe(TRUE);
    pgc_lut(5, 0xFF, 0x80, 0x1F); pgc_projct(69); pgc_colmod(1);
    {
        static const unsigned char matrox[] = { 0xE6, 5, 0xFF, 0x80, 0x1F, 0xB0, 69, 0, 0xCA, 1 };
        expect(matrox, sizeof(matrox));
    }
    pgc_close();
    /* Any other Matrox board that answers flag 30, such as a PG-1280
     * (type 0), gets the same forms. */
    reset(KIND_PGC, KIND_ABSENT, 1);
    areas[0][0x3F8] = 0;
    assert(pgc_open() && pgc_matrox() && pgc_board() == 0U);
    pgc_close();
    /* A board that does not answer flag 30 keeps the IBM forms, whatever
     * its type byte reads. */
    reset(KIND_PGC, KIND_ABSENT, 0);
    areas[0][0x3F8] = 2; areas[0][0x3FB] = 0;
    assert(pgc_open() && !pgc_matrox() && !pgc_ibm() && !pgc_failed());
    expect_probe(TRUE);
    pgc_projct(60);
    {
        static const unsigned char ibm[] = { 0xB0, 60 };
        expect(ibm, sizeof(ibm));
    }
    pgc_close();
    /* The IBM PGC is not asked for flag 30 at all, and its self-test results
     * make it an IBM PGC even when its type byte reads otherwise, or reads
     * wrong for a moment. */
    reset(KIND_PGC, KIND_ABSENT, 0);
    areas[0][0x3F8] = 2;
    assert(pgc_open() && !pgc_matrox() && pgc_ibm() && pgc_board() == 3U);
    expect_probe(FALSE);
    pgc_close();
    reset(KIND_PGC, KIND_ABSENT, 0);
    target_offset = 0x3F8U; target_left = 4UL; target_value = 0;
    assert(pgc_open() && pgc_ibm() && pgc_board() == 3U);
    expect_probe(FALSE);
    pgc_close();
    puts("PASS PGC identification: Matrox boards answering FLAGRD 30 get 8-bit LUTX, the two-byte PROJCT and COLMOD; IBM's self-test results mark an IBM PGC whatever its type byte reads, and it is not asked for flag 30");

    /* FLAGRD 21 reads the viewport as four hex-mode Ints. */
    reset(KIND_PGC, KIND_ABSENT, 1);
    screen_x2 = 1279U; screen_y2 = 1023U;
    assert(pgc_open());
    {
        unsigned int x1 = 9U, x2 = 9U, y1 = 9U, y2 = 9U;
        assert(pgc_viewport(&x1, &x2, &y1, &y2) == 1);
        assert(x1 == 0U && x2 == 1279U && y1 == 0U && y2 == 1023U);
        /* The FLAGRD 4 behind it was answered and read too. */
        pgc_color(33);
        assert(pgc_flagrd(4, &value, 1) && value == 33 && pgc_take_errors() == 0U);
    }
    pgc_close();
    /* A compatible board without flag 21 answers only the FLAGRD 4 behind
     * it: that is known within two seconds, its error is dropped, and the
     * replies stay in step. */
    reset(KIND_PGC, KIND_ABSENT, 0);
    areas[0][0x3F8] = 2; areas[0][0x3FB] = 0;
    no_flag21 = 1;
    assert(pgc_open() && !pgc_ibm() && !pgc_matrox());
    {
        unsigned int x1 = 9U, x2 = 9U, y1 = 9U, y2 = 9U;
        before = sim_time;
        assert(pgc_viewport(&x1, &x2, &y1, &y2) == 0 && !pgc_failed());
        assert(sim_time - before < 2500000UL && pgc_take_errors() == 0U);
        pgc_color(44);
        assert(pgc_flagrd(4, &value, 1) && value == 44 && pgc_take_errors() == 0U);
        /* A board that stops answering is a communication failure. */
        paused_runs = 0xFFFFFFFFUL;
        assert(pgc_viewport(&x1, &x2, &y1, &y2) == -1 && pgc_failed());
        paused_runs = 0;
    }
    pgc_close();
    puts("PASS PGC viewport: FLAGRD 21 returns x1, x2, y1 and y2 as two-byte Ints; a board without the flag is told by the FLAGRD 4 behind it within two seconds, with its error dropped, and a silent board fails");

    /* No board at C6000h: shared memory without a processor gets no
     * answer, even after both restarts, and gets its flag back; nothing
     * answers at C6400h either. */
    reset(KIND_RAM, KIND_ABSENT, 0);
    areas[0][0x308] = 0x5C;
    assert(!pgc_open());
    assert(areas[0][0x308] == 0x5C);
    reset(KIND_ABSENT, KIND_ABSENT, 0);
    assert(!pgc_open());
    /* A board strapped at C6400h is found after C6000h fails. */
    reset(KIND_ABSENT, KIND_PGC, 0);
    assert(pgc_open() && pgc_segment() == 0xC640U && hex_mode[1]);
    pgc_close();
    puts("PASS PGC absence: memory without a board processor and an empty address both fail the probe, restoring the flag they touched; a board at C6400h is found next");

    /* Memory with no board behind it takes some seconds to give up on: the
     * caller is told once two seconds have passed, and can end the search. */
    reset(KIND_RAM, KIND_ABSENT, 0);
    areas[0][0x308] = 0x5C;
    pgc_set_search_hooks(search_notice, search_cancelled);
    notices = 0U; cancel_after = 500000UL;
    assert(!pgc_open() && pgc_search_cancelled());
    assert(notices == 1U && noticed_segment == 0xC600U);
    assert(noticed_at >= 2000000UL && sim_time < noticed_at + 1000000UL);
    assert(areas[0][0x308] == 0x5C);
    /* Not ended: the whole search runs, with one notice. */
    reset(KIND_RAM, KIND_ABSENT, 0);
    notices = 0U; cancel_after = 0UL;
    assert(!pgc_open() && !pgc_search_cancelled() && notices == 1U);
    assert(sim_time > 10000000UL);
    /* A board that answers at once is found without a notice. */
    reset(KIND_PGC, KIND_ABSENT, 0);
    notices = 0U; cancel_after = 500000UL;
    assert(pgc_open() && !pgc_search_cancelled() && notices == 0U);
    /* The search's hooks play no part once the board is found: a wait of
     * over two seconds gives no notice. */
    paused_runs = 160000UL;
    for (i = 0; i < 300U; ++i) pgc_color(1);
    assert(!pgc_failed() && notices == 0U);
    paused_runs = 0;
    pgc_close();
    pgc_set_search_hooks(NULL, NULL);
    puts("PASS PGC search: memory with no board behind it is announced after two seconds and the caller can end the search, restoring the flag; a board that answers is found without a notice, and the hooks play no part afterwards");

    /* A fast host: the board's processor runs only between host accesses,
     * so every wait must leave the bus alone between polls. */
    reset(KIND_PGC, KIND_ABSENT, 0);
    hold_model = 1;
    assert(pgc_open() && !pgc_failed());
    logged_count = 0;
    before = port_reads;
    for (i = 0; i < 300U; ++i) pgc_color((unsigned char)i);
    assert(pgc_flagrd(4, &value, 1) && value == (unsigned char)299 && !pgc_failed());
    assert(!overrun && !overwritten && port_reads - before > 64UL);
    settle();
    assert(logged_count == 602U);
    pgc_close();
    puts("PASS PGC fast host: waits pause between polls, so a board stopped by every host access still runs and answers");

    /* Restarts, only for a board that does not answer. A PG-640A with its
     * self-test switch on loops in Self-test B5 until a warm restart. */
    reset(KIND_PGC, KIND_ABSENT, 1);
    areas[0][0x3F8] = 2;
    self_test_loop = 1;
    assert(pgc_open() && pgc_matrox() && warm_restarts == 1U && cold_restarts == 0U);
    pgc_close();
    /* A cold restart in progress is waited out, and the board then answers
     * without another restart; one that never ends is given up on. */
    reset(KIND_PGC, KIND_ABSENT, 0);
    areas[0][0x306] = 1;
    cold_frames = 50;
    assert(pgc_open() && areas[0][0x306] == 0 && warm_restarts == 0U && cold_restarts == 1U);
    pgc_close();
    reset(KIND_PGC, KIND_PGC, 0);
    areas[0][0x306] = 1; areas[0][0x308] = 0x21;
    cold_frames = 0xFFFFFFFFU;
    assert(pgc_open() && pgc_segment() == 0xC640U && areas[0][0x308] == 0x21);
    pgc_close();
    /* A board that ignores the warm restart flag gets it back; a cold
     * restart then frees it. */
    reset(KIND_PGC, KIND_ABSENT, 0);
    warm_ignored = 1; self_test_loop = 1;
    areas[0][0x307] = 0x40; areas[0][0x302] = 3; areas[0][0x304] = 2;
    assert(pgc_open() && warm_restarts == 0U && cold_restarts == 1U && pgc_ibm());
    assert(areas[0][0x303] == areas[0][0x302] && areas[0][0x305] == areas[0][0x304]);
    pgc_close();
    /* A board left in the middle of a command swallows the probe; a warm
     * restart starts it on a fresh command. */
    reset(KIND_PGC, KIND_ABSENT, 0);
    hex_mode[0] = 1; pending[0] = 0x32; pending[1] = 4; pending_count = 2;
    assert(pgc_open() && warm_restarts == 1U && !pgc_failed());
    pgc_close();
    /* A board waiting for room in a full read-back FIFO goes on once the
     * stale replies are discarded, without a restart. */
    reset(KIND_PGC, KIND_ABSENT, 0);
    hex_mode[0] = 1;
    areas[0][0x302] = 0x80; areas[0][0x303] = 0x81;
    areas[0][0] = 0x51; areas[0][1] = 4; areas[0][0x300] = 2;
    assert(pgc_open() && warm_restarts == 0U && cold_restarts == 0U);
    pgc_close();
    puts("PASS PGC restarts: only a board that does not answer is restarted; a warm restart ends the PG-640A's endless self-test and an unfinished command, a cold restart in progress is waited out within a limit, one that ignores the warm flag gets it back and a cold restart, and a full read-back FIFO is emptied");

    /* Accesses too close together are cut short: the spacing rises until
     * they get through. */
    reset(KIND_PGC, KIND_ABSENT, 0);
    race_cycles = 3UL;
    check_faulty_bus(4U);
    statistics(&retries, &misreads, &spacing, &light);
    assert(retries > 0UL && spacing_after_open == 3U && spacing <= 16U);
    /* A fifth of all accesses failing at random, returning rubbish: every
     * byte still arrives, and the spacing stays where it was. */
    reset(KIND_PGC, KIND_ABSENT, 0);
    fail_percent = 20U; rubbish_mode = RUBBISH_RANDOM;
    check_faulty_bus(4U);
    statistics(&retries, &misreads, &spacing, &light);
    assert(retries > 100UL && spacing == 2U && !light);
    /* Bursts of 4, 16 and 32 failed accesses, returning FFh, the port
     * value or random bytes. A byte whose value a failed read returns is
     * checked again before the board is given it. */
    for (i = 0; i < 3U; ++i)
    {
        reset(KIND_PGC, KIND_ABSENT, 0);
        flaky_every = 200UL; burst_length = i == 0U ? 4UL : i == 1U ? 16UL : 32UL;
        rubbish_mode = (int)i;
        check_faulty_bus(3U);
    }
    puts("PASS PGC bus faults: accesses cut short by close spacing raise it; random failures and bursts returning FFh, the port value or rubbish still deliver every byte exactly, with no byte overwritten before the board ran it");

    /* Light checking: once 2,048 writes in a row stick, one read-back
     * each; the first failure brings back full checking. */
    reset(KIND_PGC, KIND_ABSENT, 0);
    assert(pgc_open());
    send_workload(6U);
    statistics(&retries, &misreads, &spacing, &light);
    assert(light && retries == 0UL);
    fail_from = accesses + 1000UL; fail_percent = 10U;
    send_workload(2U);
    assert(pgc_flagrd(4, &value, 1) && value == 255U);
    statistics(&retries, &misreads, &spacing, &light);
    assert(retries > 0UL && !light);
    settle();
    logged_count = 0;
    pgc_close();
    puts("PASS PGC light checking: after 2,048 clean writes one read-back each, back to full checking at the first failure");

    /* Misread pointers. While the board is slow, bursts of failed reads
     * return FFh for its command read pointer: that is no progress, so no
     * command is written over. (Failures hit every address, so the error
     * enable flag reads wrong too while they last.) */
    reset(KIND_PGC, KIND_ABSENT, 0);
    assert(pgc_open());
    logged_count = 0;
    paused_runs = 3000UL;
    flaky_every = 100UL; burst_length = 64UL; fail_from = accesses;
    for (i = 0; i < 600U; ++i) pgc_color((unsigned char)i);
    assert(pgc_flagrd(4, &value, 1) && value == (unsigned char)599);
    settle();
    assert(!overrun && !overwritten && logged_count == 1202U);
    no_faults();
    logged_count = 0;
    /* A value beyond what the board was given is not believed either. */
    pgc_color(5);
    assert(pgc_show(1));
    target_offset = 0x301U; target_left = 12UL;
    target_value = (unsigned char)(areas[0][0x300] + 0x40U);
    if (target_value == 0xFFU || target_value == PORT_VALUE) ++target_value;
    statistics(&retries, &before, &spacing, &light);
    assert(pgc_flagrd(4, &value, 1) && value == 5);
    pgc_color(77); pgc_resetf();
    pgc_show(1);
    statistics(&retries, &misreads, &spacing, &light);
    assert(misreads > before && !overrun && !overwritten);
    no_faults();
    /* A reply write pointer that claims more replies than were asked for is
     * a misread; the reply that comes is the one read. */
    pgc_color(77);
    target_offset = 0x302U; target_left = 6UL;
    target_value = (unsigned char)(areas[0][0x303] + 5U);
    assert(pgc_flagrd(4, &value, 1) && value == 77);
    assert(areas[0][0x303] == areas[0][0x302]);
    no_faults();
    /* Pointers out of step, as after a restart behind the driver's back:
     * a host read pointer ahead of the board's write pointer steps back. */
    areas[0][0x304] = (unsigned char)(areas[0][0x305] - 3U);
    assert(pgc_flagrd(4, &value, 1) && value == 77);
    assert(areas[0][0x305] == areas[0][0x304] && pgc_take_errors() == 0U);
    settle();
    logged_count = 0;
    pgc_close();
    puts("PASS PGC misread pointers: a command read pointer read as FFh while the board is slow, or beyond what was sent, and replies beyond those asked for are not believed, and a host read pointer ahead of the board's steps back");

    /* Display switches. An IBM PGC's display flags must show the switch;
     * one that ignores the first DISPLA is asked again. */
    reset(KIND_PGC, KIND_ABSENT, 0);
    assert(pgc_open());
    pgc_displa(0);
    assert(pgc_show(1) && areas[0][0x30C] == 1 && areas[0][0x30D] == 1);
    settle();
    logged_count = 0;
    pgc_displa(0);
    settle();
    display_ignore_once = 1;
    assert(pgc_show(1) && areas[0][0x30D] == 1);
    {
        static const unsigned char twice[] = { 0xD0, 0, 0xD0, 1, 0xD0, 1 };
        expect(twice, sizeof(twice));
    }
    pgc_close();
    assert(!pgc_was_restarted() && cold_restarts == 0U);
    /* A board that stops answering while it shows graphics is restarted
     * onto its emulator display when communication ends. */
    reset(KIND_PGC, KIND_ABSENT, 0);
    assert(pgc_open());
    pgc_displa(0);
    settle();
    assert(areas[0][0x30D] == 0);
    paused_runs = 0xFFFFFFFFUL;
    assert(!pgc_show(1) && pgc_failed());
    pgc_close();
    assert(pgc_was_restarted() && cold_restarts == 1U);
    assert(areas[0][0x30C] == 1 && areas[0][0x30D] == 1 && areas[0][0x306] == 0);
    puts("PASS PGC display switches: an IBM PGC's display flags confirm DISPLA, which is sent again if the board ignored it, and a board lost while showing graphics gets a cold restart back to its text");

    /* PGCWAIT fixes the spacing, failures or not; 0 adapts again. */
    reset(KIND_PGC, KIND_ABSENT, 0);
    pgc_set_spacing(8U);
    race_cycles = 3UL;
    check_faulty_bus(1U);
    statistics(&retries, &misreads, &spacing, &light);
    assert(spacing == 8U && retries == 0UL);
    pgc_set_spacing(0U);
    reset(KIND_PGC, KIND_ABSENT, 0);
    assert(pgc_open());
    statistics(&retries, &misreads, &spacing, &light);
    assert(spacing == 2U);
    pgc_close();
    puts("PASS PGC spacing option: a fixed number of port reads before each access stays as set, and 0 returns to adaptive spacing");
    return 0;
}
