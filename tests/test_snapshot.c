/* Snapshots and quiet held reads. */
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <m6502.h>

#include "test_bus.h"
#include "test_common.h"

#define RUN_AFTER 40U /* cycles compared after each snapshot */
#define LAST_SNAPSHOT 500U

static uint32_t next_random(uint32_t* state) {
    *state = *state * 1664525U + 1013904223U;
    return *state >> 8;
}

/* The host's side of one cycle: the same for every run, as a function of the cycle number only. */
static void drive_inputs(m6502_t* cpu, uint32_t seed, unsigned cycle) {
    const uint32_t mix = (uint32_t)cycle * 2654435761U + seed * 40503U;

    if (cycle == 307) {
        (void)m6502_reset(cpu);
    }
    (void)m6502_set_irq_line(cpu, ((mix >> 7) % 23U) < 4U);
    (void)m6502_set_nmi_line(cpu, ((mix >> 11) % 97U) < 5U);
    (void)m6502_set_rdy_line(cpu, ((mix >> 5) % 11U) >= 3U);
    (void)m6502_set_so_line(cpu, ((mix >> 13) % 17U) == 0U);
}

typedef struct {
    uint16_t addr;
    uint8_t data;
    m6502_registers_t regs;
    uint64_t cycles;
} cycle_record_t;

/* The cycle itself, with the inputs already driven. */
static bool tick_cycle(m6502_t* cpu, cycle_record_t* out) {
    m6502_cycle_info_t info;
    m6502_tick_result_t result;

    CHECK(m6502_tick(cpu, &info, &result) == M6502_OK);
    out->addr = info.addr;
    out->data = info.data;
    out->cycles = info.cycle;
    CHECK(m6502_get_registers(cpu, &out->regs) == M6502_OK);
    return true;
}

static bool run_cycle(m6502_t* cpu, uint32_t seed, unsigned cycle, cycle_record_t* out) {
    drive_inputs(cpu, seed, cycle);
    return tick_cycle(cpu, out);
}

static bool same_record(const cycle_record_t* a, const cycle_record_t* b) {
    return a->addr == b->addr && a->data == b->data && a->cycles == b->cycles &&
           a->regs.a == b->regs.a && a->regs.x == b->regs.x && a->regs.y == b->regs.y &&
           a->regs.sp == b->regs.sp && a->regs.p == b->regs.p && a->regs.pc == b->regs.pc;
}

#define IRQ_LOOP_SEED 100U

/*
 * Random bytes, or for IRQ_LOOP_SEED NOPs whose interrupt handler is CLI, so that an interrupt is taken
 * again and again, with the CPU often at a boundary where one is due.
 */
static void fill_memory(m6502_test_bus_t* spy, uint32_t seed) {
    uint32_t state = seed;
    size_t i;

    for (i = 0; i < M6502_TEST_BUS_MEMORY_SIZE; ++i) {
        spy->memory[i] = seed == IRQ_LOOP_SEED ? 0xEA : (uint8_t)next_random(&state);
    }
    if (seed == IRQ_LOOP_SEED) {
        spy->memory[0xFFFA] = 0x00; /* NMI, IRQ and reset all go to the CLI at $9000 */
        spy->memory[0xFFFB] = 0x90;
        spy->memory[0xFFFC] = 0x00;
        spy->memory[0xFFFD] = 0x90;
        spy->memory[0xFFFE] = 0x00;
        spy->memory[0xFFFF] = 0x90;
        spy->memory[0x9000] = 0x58; /* CLI */
    }
}

/*
 * A snapshot taken at every cycle of a random program, JAM opcodes, interrupts, RDY holds, SO and a
 * reset included, and restored into a second CPU on a copy of the memory, continues exactly as the
 * first does. It is taken after the cycle's inputs are driven and before its tick, so the line
 * levels and a pending SO edge are in it. Odd seeds start with I clear, so IRQs are taken, and IRQ_LOOP_SEED never resets until cycle 307.
 */
static bool test_snapshot_round_trip(void) {
    static m6502_test_bus_t live_bus;
    static m6502_test_bus_t copy_bus;
    static m6502_test_bus_event_t live_trace[1];
    static m6502_test_bus_event_t copy_trace[1];
    static const uint32_t seeds[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, IRQ_LOOP_SEED };
    size_t s;

    for (s = 0; s < sizeof seeds / sizeof seeds[0]; ++s) {
        unsigned snapshot_cycle;

        for (snapshot_cycle = 0; snapshot_cycle <= LAST_SNAPSHOT; ++snapshot_cycle) {
            m6502_bus_t live = m6502_test_bus_callbacks(&live_bus);
            m6502_bus_t copy = m6502_test_bus_callbacks(&copy_bus);
            m6502_t original;
            m6502_t restored;
            m6502_snapshot_t snapshot;
            cycle_record_t expected[RUN_AFTER];
            cycle_record_t actual;
            unsigned i;

            CHECK(m6502_test_bus_init(&live_bus, live_trace, 1));
            CHECK(m6502_test_bus_init(&copy_bus, copy_trace, 1));
            fill_memory(&live_bus, seeds[s]);
            CHECK(m6502_init(&original, &live, NULL) == M6502_OK);
            if (seeds[s] == IRQ_LOOP_SEED) {
                original.regs.pc = 0x8000; /* running, with I clear: no reset to set it */
                original.regs.p = 0x20;
            } else {
                CHECK(m6502_reset(&original) == M6502_OK);
                if ((seeds[s] & 1U) != 0) {
                    original.regs.p = 0x20;
                }
            }
            for (i = 0; i < snapshot_cycle; ++i) {
                CHECK(run_cycle(&original, seeds[s], i, &actual));
            }
            drive_inputs(&original, seeds[s], snapshot_cycle);

            CHECK(m6502_get_snapshot(&original, &snapshot) == M6502_OK);
            CHECK(m6502_check_snapshot(&snapshot) == M6502_OK);
            memcpy(copy_bus.memory, live_bus.memory, sizeof copy_bus.memory);
            CHECK(m6502_init(&restored, &copy, NULL) == M6502_OK);
            CHECK(m6502_set_snapshot(&restored, &snapshot) == M6502_OK);

            CHECK(tick_cycle(&original, &expected[0]));
            for (i = 1; i < RUN_AFTER; ++i) {
                CHECK(run_cycle(&original, seeds[s], snapshot_cycle + i, &expected[i]));
            }
            CHECK(tick_cycle(&restored, &actual));
            CHECK(same_record(&expected[0], &actual));
            for (i = 1; i < RUN_AFTER; ++i) {
                CHECK(run_cycle(&restored, seeds[s], snapshot_cycle + i, &actual));
                if (!same_record(&expected[i], &actual)) {
                    fprintf(stderr, "seed %u: snapshot at cycle %u differs %u cycles later\n",
                            (unsigned)seeds[s], snapshot_cycle, i);
                    return false;
                }
            }
            CHECK(memcmp(live_bus.memory, copy_bus.memory, sizeof live_bus.memory) == 0);
        }
    }
    return true;
}

static bool registers_equal(const m6502_registers_t* a, const m6502_registers_t* b) {
    return a->a == b->a && a->x == b->x && a->y == b->y && a->sp == b->sp && a->p == b->p &&
           a->pc == b->pc;
}

/*
 * The snapshot has no padding after its first member, so any new field changes these numbers. When
 * this fails, add the field to snapshots_equal and to test_snapshot_keeps_every_field, then update
 * the numbers.
 */
_Static_assert(sizeof(m6502_snapshot_t) == 40 && offsetof(m6502_snapshot_t, so) == 39,
               "m6502_snapshot_t changed: cover the new field in the snapshot tests");

static bool snapshots_equal(const m6502_snapshot_t* a, const m6502_snapshot_t* b) {
    return registers_equal(&a->regs, &b->regs) && a->cycles == b->cycles &&
           a->work_addr == b->work_addr && a->unindexed_addr == b->unindexed_addr &&
           a->opcode == b->opcode && a->step == b->step && a->carried_data == b->carried_data &&
           a->jammed == b->jammed && a->index_fixed == b->index_fixed &&
           a->store_unmasked == b->store_unmasked && a->rdy_held == b->rdy_held &&
           a->so_edge_pending == b->so_edge_pending && a->so_edge_blocked == b->so_edge_blocked &&
           a->interrupt_entry == b->interrupt_entry && a->irq_last_poll == b->irq_last_poll &&
           a->irq_prev_poll == b->irq_prev_poll && a->nmi_last_poll == b->nmi_last_poll &&
           a->nmi_prev_poll == b->nmi_prev_poll && a->reset_pending == b->reset_pending &&
           a->irq == b->irq && a->nmi == b->nmi && a->nmi_latched == b->nmi_latched &&
           a->rdy == b->rdy && a->so == b->so;
}

/* What set then get returns for one snapshot: false if the CPU did not accept or keep it. */
static bool snapshot_survives(const m6502_snapshot_t* snapshot) {
    static m6502_test_bus_t spy;
    static m6502_test_bus_event_t trace[1];
    m6502_bus_t bus = m6502_test_bus_callbacks(&spy);
    m6502_t cpu;
    m6502_snapshot_t back;

    CHECK(m6502_test_bus_init(&spy, trace, 1));
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    CHECK(m6502_set_snapshot(&cpu, snapshot) == M6502_OK);
    CHECK(m6502_get_snapshot(&cpu, &back) == M6502_OK);
    CHECK(snapshots_equal(snapshot, &back));
    return true;
}

/*
 * Every member gets a value that differs from the zero of a fresh CPU, and from its neighbors
 * where the type allows, so a field that set or get leaves out or mixes up shows. reset_pending
 * and jammed cannot both be set, nor jammed with an interrupt entry, so there are three snapshots.
 */
static bool test_snapshot_keeps_every_field(void) {
    m6502_snapshot_t running = {
        .regs = { .a = 0x11, .x = 0x22, .y = 0x33, .sp = 0x44, .pc = 0x5566, .p = 0xE5 },
        .cycles = UINT64_C(0x0102030405060708),
        .work_addr = 0x7788,
        .unindexed_addr = 0x99AA,
        .opcode = 0x00 /* BRK */,
        .step = 3,
        .carried_data = 0xBB,
        .index_fixed = true,
        .store_unmasked = true,
        .rdy_held = true,
        .so_edge_pending = true,
        .so_edge_blocked = true,
        .interrupt_entry = true,
        .irq_last_poll = true,
        .irq_prev_poll = true,
        .nmi_last_poll = true,
        .nmi_prev_poll = true,
        .irq = true,
        .nmi = true,
        .nmi_latched = true,
        .rdy = true,
        .so = true,
    };
    m6502_snapshot_t resetting = running;
    m6502_snapshot_t jammed = running;

    CHECK(snapshot_survives(&running));

    resetting.reset_pending = true;
    resetting.interrupt_entry = false;
    resetting.opcode = 0x4C;
    resetting.step = 5;
    CHECK(snapshot_survives(&resetting));

    jammed.jammed = true;
    jammed.interrupt_entry = false;
    jammed.opcode = 0x02; /* a KIL */
    jammed.step = 4;
    CHECK(snapshot_survives(&jammed));
    return true;
}

static bool test_snapshot_rejects_impossible_states(void) {
    static m6502_test_bus_t spy;
    static m6502_test_bus_event_t trace[1];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_snapshot_t good;
    m6502_snapshot_t bad;
    m6502_snapshot_t after;

    CHECK(m6502_test_bus_init(&spy, trace, 1));
    bus = m6502_test_bus_callbacks(&spy);
    memset(spy.memory, 0xEA, sizeof spy.memory);
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    CHECK(m6502_get_snapshot(&cpu, &good) == M6502_OK);
    CHECK(m6502_check_snapshot(&good) == M6502_OK);

    bad = good;
    bad.regs.p = 0x00; /* U is always set */
    CHECK(m6502_check_snapshot(&bad) == M6502_ERROR_INVALID_SNAPSHOT);
    bad = good;
    bad.regs.p = 0x34; /* B exists only on the stack */
    CHECK(m6502_check_snapshot(&bad) == M6502_ERROR_INVALID_SNAPSHOT);
    bad = good;
    bad.opcode = 0xEA;
    bad.step = 2; /* NOP has two cycles: steps 0 and 1 */
    CHECK(m6502_check_snapshot(&bad) == M6502_ERROR_INVALID_SNAPSHOT);
    bad = good;
    bad.step = 255;
    CHECK(m6502_check_snapshot(&bad) == M6502_ERROR_INVALID_SNAPSHOT);
    bad = good;
    bad.reset_pending = true;
    bad.step = 7;
    CHECK(m6502_check_snapshot(&bad) == M6502_ERROR_INVALID_SNAPSHOT);
    bad = good;
    bad.reset_pending = true;
    bad.jammed = true;
    bad.step = 1;
    CHECK(m6502_check_snapshot(&bad) == M6502_ERROR_INVALID_SNAPSHOT);
    bad = good;
    bad.reset_pending = false;
    bad.jammed = true; /* with an opcode that is not a JAM */
    bad.opcode = 0xEA;
    bad.step = 1;
    CHECK(m6502_check_snapshot(&bad) == M6502_ERROR_INVALID_SNAPSHOT);
    bad = good;
    bad.reset_pending = false;
    bad.interrupt_entry = true;
    bad.opcode = 0xEA;
    CHECK(m6502_check_snapshot(&bad) == M6502_ERROR_INVALID_SNAPSHOT);

    /* A jammed CPU has steps 1 to 5: 5 repeats, and there is no 0 or 6. */
    bad = good;
    bad.jammed = true;
    bad.opcode = 0x02; /* a JAM */
    bad.step = 1;
    CHECK(m6502_check_snapshot(&bad) == M6502_OK);
    bad.step = 5;
    CHECK(m6502_check_snapshot(&bad) == M6502_OK);
    bad.step = 0;
    CHECK(m6502_check_snapshot(&bad) == M6502_ERROR_INVALID_SNAPSHOT);
    bad.step = 6;
    CHECK(m6502_check_snapshot(&bad) == M6502_ERROR_INVALID_SNAPSHOT);

    /* A refused snapshot changes nothing. */
    bad = good;
    bad.regs.a = 0x99;
    bad.regs.p = 0x00;
    CHECK(m6502_set_snapshot(&cpu, &bad) == M6502_ERROR_INVALID_SNAPSHOT);
    CHECK(m6502_get_snapshot(&cpu, &after) == M6502_OK);
    CHECK(registers_equal(&after.regs, &good.regs) && after.cycles == good.cycles);

    CHECK(m6502_check_snapshot(NULL) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_set_snapshot(&cpu, NULL) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_set_snapshot(NULL, &good) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_get_snapshot(&cpu, NULL) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_get_snapshot(NULL, &after) == M6502_ERROR_NULL_ARGUMENT);
    return true;
}

/*
 * Snapshots filled with random values and accepted run for a while without an error, whatever they
 * hold: the point of the check is that an accepted state is safe, which the sanitizers watch.
 */
static bool test_accepted_random_snapshots_run_safely(void) {
    static m6502_test_bus_t spy;
    static m6502_test_bus_event_t trace[1];
    uint32_t state = 12345;
    unsigned accepted = 0;
    unsigned round;

    CHECK(m6502_test_bus_init(&spy, trace, 1));
    for (round = 0; round < 20000; ++round) {
        m6502_bus_t bus = m6502_test_bus_callbacks(&spy);
        m6502_t cpu;
        m6502_snapshot_t snapshot;
        unsigned i;

        fill_memory(&spy, round);
        CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
        CHECK(m6502_get_snapshot(&cpu, &snapshot) == M6502_OK);
        snapshot.regs.a = (uint8_t)next_random(&state);
        snapshot.regs.x = (uint8_t)next_random(&state);
        snapshot.regs.y = (uint8_t)next_random(&state);
        snapshot.regs.sp = (uint8_t)next_random(&state);
        snapshot.regs.pc = (uint16_t)next_random(&state);
        snapshot.regs.p = (uint8_t)((next_random(&state) | 0x20U) & ~0x10U);
        snapshot.work_addr = (uint16_t)next_random(&state);
        snapshot.unindexed_addr = (uint16_t)next_random(&state);
        snapshot.opcode = (uint8_t)next_random(&state);
        snapshot.step = (uint8_t)(next_random(&state) % 10U);
        snapshot.carried_data = (uint8_t)next_random(&state);
        snapshot.jammed = next_random(&state) % 16U == 0U;
        snapshot.index_fixed = next_random(&state) % 2U != 0U;
        snapshot.store_unmasked = next_random(&state) % 2U != 0U;
        snapshot.rdy_held = next_random(&state) % 2U != 0U;
        snapshot.so_edge_pending = next_random(&state) % 2U != 0U;
        snapshot.so_edge_blocked = next_random(&state) % 2U != 0U;
        snapshot.interrupt_entry = next_random(&state) % 8U == 0U;
        snapshot.irq_last_poll = next_random(&state) % 2U != 0U;
        snapshot.irq_prev_poll = next_random(&state) % 2U != 0U;
        snapshot.nmi_last_poll = next_random(&state) % 2U != 0U;
        snapshot.nmi_prev_poll = next_random(&state) % 2U != 0U;
        snapshot.reset_pending = next_random(&state) % 8U == 0U;
        snapshot.nmi_latched = next_random(&state) % 2U != 0U;
        if (m6502_check_snapshot(&snapshot) != M6502_OK) {
            continue;
        }
        ++accepted;
        CHECK(m6502_set_snapshot(&cpu, &snapshot) == M6502_OK);
        for (i = 0; i < 24; ++i) {
            m6502_tick_result_t result;

            CHECK(m6502_set_rdy_line(&cpu, (next_random(&state) % 5U) != 0U) == M6502_OK);
            CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
        }
    }
    CHECK(accepted > 1000);
    return true;
}

typedef struct {
    unsigned reads;
    unsigned writes;
    uint16_t read_addresses[64];
} counting_bus_t;

static uint8_t counting_read(void* context, uint16_t address, m6502_access_kind_t kind) {
    counting_bus_t* bus = context;

    (void)kind;
    if (bus->reads < 64) {
        bus->read_addresses[bus->reads] = address;
    }
    ++bus->reads;
    return 0xEA; /* NOP */
}

static void counting_write(void* context, uint16_t address, uint8_t value,
                           m6502_access_kind_t kind) {
    (void)address;
    (void)value;
    (void)kind;
    ++((counting_bus_t*)context)->writes;
}

/* RDY low on the real chip repeats a read; a quiet CPU makes no access in those cycles. */
static bool test_quiet_held_reads(void) {
    unsigned quiet;

    for (quiet = 0; quiet <= 1; ++quiet) {
        counting_bus_t counts = { 0 };
        const m6502_bus_t bus = { .context = &counts,
                                  .read = counting_read,
                                  .write = counting_write };
        const m6502_config_t config = { .unstable_magic = M6502_DEFAULT_UNSTABLE_MAGIC,
                                        .quiet_held_reads = quiet != 0 };
        m6502_t cpu;
        unsigned held_ticks = 0;
        unsigned i;

        CHECK(m6502_init(&cpu, &bus, &config) == M6502_OK);
        cpu.regs.pc = 0x8000;
        for (i = 0; i < 20; ++i) {
            m6502_cycle_info_t info;
            m6502_tick_result_t result;
            const bool hold = i >= 5 && i < 9;

            CHECK(m6502_set_rdy_line(&cpu, !hold) == M6502_OK);
            CHECK(m6502_tick(&cpu, &info, &result) == M6502_OK);
            CHECK(info.held == hold);
            if (hold) {
                ++held_ticks;
                CHECK(quiet == 0 || info.data == 0);
            }
        }
        CHECK(held_ticks == 4);
        CHECK(counts.reads == (quiet != 0 ? 20U - held_ticks : 20U));
        CHECK(counts.writes == 0);
        /* The program is the same either way: NOPs, two cycles each, and the held cycles repeat. */
        CHECK(cpu.regs.pc == 0x8000 + (20 - held_ticks) / 2);
    }
    return true;
}

/* A write is never stalled, so a quiet CPU still makes it. */
static bool test_quiet_held_cpu_still_writes(void) {
    static m6502_test_bus_t spy;
    static m6502_test_bus_event_t trace[16];
    const m6502_config_t config = { .unstable_magic = M6502_DEFAULT_UNSTABLE_MAGIC,
                                    .quiet_held_reads = true };
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_tick_result_t result;
    unsigned i;

    CHECK(m6502_test_bus_init(&spy, trace, 16));
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[0x8000] = 0x85; /* STA $10 */
    spy.memory[0x8001] = 0x10;
    CHECK(m6502_init(&cpu, &bus, &config) == M6502_OK);
    cpu.regs.pc = 0x8000;
    cpu.regs.a = 0x42;
    CHECK(m6502_set_rdy_line(&cpu, false) == M6502_OK);
    for (i = 0; i < 6; ++i) {
        CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
    }
    /* The fetch is held every time, and nothing reached the bus. */
    CHECK(spy.trace_count == 0 && cpu.regs.pc == 0x8000);
    CHECK(m6502_set_rdy_line(&cpu, true) == M6502_OK);
    for (i = 0; i < 3; ++i) {
        CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
    }
    CHECK(spy.memory[0x10] == 0x42);
    return true;
}

bool run_snapshot_tests(void) {
    static const test_fn tests[] = {
        test_snapshot_keeps_every_field,
        test_snapshot_round_trip,
        test_snapshot_rejects_impossible_states,
        test_accepted_random_snapshots_run_safely,
        test_quiet_held_reads,
        test_quiet_held_cpu_still_writes,
    };

    return run_tests(tests, COUNT(tests));
}
