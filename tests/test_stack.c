/* Pushes, pulls, jumps, calls, returns, BRK and RTI, and RDY across them. */
#include <m6502.h>
#include <stdio.h>
#include <string.h>

#include "test_bus.h"
#include "test_common.h"

typedef struct {
    uint16_t addr;
    uint8_t value;
} poke_t;

#define R(address, byte, kind) \
    { .addr = (address), .data = (byte), .rw = M6502_BUS_READ, .access = M6502_ACCESS_##kind }

#define W(address, byte) \
    { .addr = (address), .data = (byte), .rw = M6502_BUS_WRITE, .access = M6502_ACCESS_STACK }

/*
 * Runs one instruction from start.pc over the poked memory and checks every bus cycle and then
 * every register, PC included.
 */
static bool check_sequence(const poke_t* pokes, size_t poke_count, m6502_registers_t start,
                           const m6502_test_bus_event_t* expected, size_t cycles,
                           m6502_registers_t want) {
    static m6502_test_bus_t spy;
    m6502_test_bus_event_t trace[8];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_step_result_t step;
    size_t i;

    CHECK(m6502_test_bus_init(&spy, trace, 8));
    bus = m6502_test_bus_callbacks(&spy);
    for (i = 0; i < poke_count; ++i) {
        spy.memory[pokes[i].addr] = pokes[i].value;
    }
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs = start;

    CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK);
    CHECK(step.outcome == M6502_STEP_INSTRUCTION_COMPLETE && step.cycles == cycles);
    CHECK(spy.trace_count == cycles && !spy.overflow);
    for (i = 0; i < cycles; ++i) {
        CHECK(trace[i].addr == expected[i].addr && trace[i].data == expected[i].data);
        CHECK(trace[i].rw == expected[i].rw && trace[i].access == expected[i].access);
        CHECK(trace[i].sync == (i == 0));
    }
    CHECK(cpu.regs.a == want.a && cpu.regs.x == want.x && cpu.regs.y == want.y);
    CHECK(cpu.regs.sp == want.sp && cpu.regs.p == want.p && cpu.regs.pc == want.pc);
    return true;
}

bool test_stack_push(void) {
    /* PHA from SP $00, which wraps to $FF. PHP shows B set in the pushed byte only. */
    const poke_t pha[] = { { 0x8000, 0x48 } };
    const poke_t php[] = { { 0x8000, 0x08 } };
    const m6502_test_bus_event_t pha_bus[] = { R(0x8000, 0x48, OPCODE_FETCH),
                                               R(0x8001, 0x00, DUMMY), W(0x0100, 0x55) };
    const m6502_test_bus_event_t php_bus[] = { R(0x8000, 0x08, OPCODE_FETCH),
                                               R(0x8001, 0x00, DUMMY), W(0x0144, 0xF5) };
    m6502_registers_t start = immediate_start(UINT8_C(0xE5));
    m6502_registers_t want;

    want = start;
    want.sp = 0x43;
    want.pc = 0x8001;
    CHECK(check_sequence(php, COUNT(php), start, php_bus, COUNT(php_bus), want));

    start.sp = 0x00;
    want = start;
    want.sp = 0xFF;
    want.pc = 0x8001;
    CHECK(check_sequence(pha, COUNT(pha), start, pha_bus, COUNT(pha_bus), want));
    return true;
}

bool test_stack_pull(void) {
    /* The pulled byte, and A and P after PLA. PLA from SP $FF wraps to $0100. */
    const struct {
        uint8_t opcode, sp, byte, p_before, a_after, p_after;
    } cases[] = {
        { 0x68, 0x44, 0x80, 0x26, 0x80, 0xA4 },
        { 0x68, 0xFF, 0x00, 0xA4, 0x00, 0x26 },
        /* PLP keeps U set and drops B, whatever the stacked byte says. */
        { 0x28, 0x44, 0xFF, 0x24, 0x55, 0xEF },
        { 0x28, 0xFF, 0x00, 0xEF, 0x55, 0x20 },
    };
    size_t i;

    for (i = 0; i < COUNT(cases); ++i) {
        const uint16_t at = (uint16_t)(0x0100U | (uint8_t)(cases[i].sp + 1U));
        const poke_t pokes[] = { { 0x8000, cases[i].opcode },
                                 { (uint16_t)(0x0100U | cases[i].sp), 0x99 },
                                 { at, cases[i].byte } };
        const m6502_test_bus_event_t bus[] = { R(0x8000, cases[i].opcode, OPCODE_FETCH),
                                               R(0x8001, 0x00, DUMMY),
                                               R((uint16_t)(0x0100U | cases[i].sp), 0x99, STACK),
                                               R(at, cases[i].byte, STACK) };
        m6502_registers_t start = immediate_start(cases[i].p_before);
        m6502_registers_t want;

        start.sp = cases[i].sp;
        want = start;
        want.sp = (uint8_t)(cases[i].sp + 1U);
        want.a = cases[i].a_after;
        want.p = cases[i].p_after;
        want.pc = 0x8001;
        CHECK(check_sequence(pokes, COUNT(pokes), start, bus, COUNT(bus), want));
    }
    return true;
}

bool test_jumps(void) {
    const poke_t absolute[] = { { 0x8000, 0x4C }, { 0x8001, 0x34 }, { 0x8002, 0x12 } };
    const m6502_test_bus_event_t absolute_bus[] = { R(0x8000, 0x4C, OPCODE_FETCH),
                                                    R(0x8001, 0x34, OPERAND_FETCH),
                                                    R(0x8002, 0x12, OPERAND_FETCH) };
    const poke_t indirect[] = {
        { 0x8000, 0x6C }, { 0x8001, 0x20 }, { 0x8002, 0x10 }, { 0x1020, 0x78 }, { 0x1021, 0x56 }
    };
    const m6502_test_bus_event_t indirect_bus[] = { R(0x8000, 0x6C, OPCODE_FETCH),
                                                    R(0x8001, 0x20, OPERAND_FETCH),
                                                    R(0x8002, 0x10, OPERAND_FETCH),
                                                    R(0x1020, 0x78, DATA), R(0x1021, 0x56, DATA) };
    /* The NMOS page wrap: the high byte comes from $1000, not $1100. */
    const poke_t wrapped[] = { { 0x8000, 0x6C }, { 0x8001, 0xFF }, { 0x8002, 0x10 },
                               { 0x10FF, 0x78 }, { 0x1000, 0x56 }, { 0x1100, 0xEE } };
    const m6502_test_bus_event_t wrapped_bus[] = { R(0x8000, 0x6C, OPCODE_FETCH),
                                                   R(0x8001, 0xFF, OPERAND_FETCH),
                                                   R(0x8002, 0x10, OPERAND_FETCH),
                                                   R(0x10FF, 0x78, DATA), R(0x1000, 0x56, DATA) };
    const m6502_registers_t start = immediate_start(UINT8_C(0xE5));
    m6502_registers_t want = start;

    want.pc = 0x1234;
    CHECK(
        check_sequence(absolute, COUNT(absolute), start, absolute_bus, COUNT(absolute_bus), want));
    want.pc = 0x5678;
    CHECK(
        check_sequence(indirect, COUNT(indirect), start, indirect_bus, COUNT(indirect_bus), want));
    CHECK(check_sequence(wrapped, COUNT(wrapped), start, wrapped_bus, COUNT(wrapped_bus), want));
    return true;
}

bool test_subroutines(void) {
    /* JSR $1234 with SP $00: the pushes wrap, and the address pushed is that of its last byte. */
    const poke_t jsr[] = { { 0x8000, 0x20 }, { 0x8001, 0x34 }, { 0x8002, 0x12 } };
    const m6502_test_bus_event_t jsr_bus[] = { R(0x8000, 0x20, OPCODE_FETCH),
                                               R(0x8001, 0x34, OPERAND_FETCH),
                                               R(0x0100, 0x00, STACK),
                                               W(0x0100, 0x80),
                                               W(0x01FF, 0x02),
                                               R(0x8002, 0x12, OPERAND_FETCH) };
    /* RTS from there lands one past the pulled address. */
    const poke_t rts[] = { { 0x1234, 0x60 }, { 0x0100, 0x80 }, { 0x01FF, 0x02 } };
    const m6502_test_bus_event_t rts_bus[] = {
        R(0x1234, 0x60, OPCODE_FETCH), R(0x1235, 0x00, DUMMY), R(0x01FE, 0x00, STACK),
        R(0x01FF, 0x02, STACK),        R(0x0100, 0x80, STACK), R(0x8002, 0x00, DUMMY)
    };
    m6502_registers_t start = immediate_start(UINT8_C(0xE5));
    m6502_registers_t want;

    start.sp = 0x00;
    want = start;
    want.sp = 0xFE;
    want.pc = 0x1234;
    CHECK(check_sequence(jsr, COUNT(jsr), start, jsr_bus, COUNT(jsr_bus), want));

    start = want;
    want.sp = 0x00;
    want.pc = 0x8003;
    CHECK(check_sequence(rts, COUNT(rts), start, rts_bus, COUNT(rts_bus), want));
    return true;
}

bool test_brk_and_rti(void) {
    const poke_t brk[] = { { 0x8000, 0x00 }, { 0x8001, 0xEA }, { 0xFFFE, 0x00 }, { 0xFFFF, 0x90 } };
    /* D stays set; the pushed P has B set and still has I clear. */
    const m6502_test_bus_event_t brk_bus[] = { R(0x8000, 0x00, OPCODE_FETCH),
                                               R(0x8001, 0xEA, DUMMY),
                                               W(0x0144, 0x80),
                                               W(0x0143, 0x02),
                                               W(0x0142, 0xF9),
                                               R(0xFFFE, 0x00, VECTOR),
                                               R(0xFFFF, 0x90, VECTOR) };
    const poke_t rti[] = { { 0x9000, 0x40 }, { 0x0142, 0xF9 }, { 0x0143, 0x02 }, { 0x0144, 0x80 } };
    /* RTI does not add one to the pulled PC, and drops B from P. */
    const m6502_test_bus_event_t rti_bus[] = {
        R(0x9000, 0x40, OPCODE_FETCH), R(0x9001, 0x00, DUMMY), R(0x0141, 0x00, STACK),
        R(0x0142, 0xF9, STACK),        R(0x0143, 0x02, STACK), R(0x0144, 0x80, STACK)
    };
    m6502_registers_t start = immediate_start(UINT8_C(0xE9));
    m6502_registers_t want = start;

    want.sp = 0x41;
    want.p = 0xED;
    want.pc = 0x9000;
    CHECK(check_sequence(brk, COUNT(brk), start, brk_bus, COUNT(brk_bus), want));

    start = want;
    want.sp = 0x44;
    want.p = 0xE9;
    want.pc = 0x8002;
    CHECK(check_sequence(rti, COUNT(rti), start, rti_bus, COUNT(rti_bus), want));
    return true;
}

/* JSR, RTS, BRK and RTI with RDY low before every cycle: reads wait, writes go through. */
bool test_rdy_during_stack_sequences(void) {
    const uint8_t opcodes[] = { 0x20, 0x60, 0x00, 0x40 };
    const unsigned cycles[] = { 6, 6, 7, 6 };
    const unsigned writes[] = { 2, 0, 3, 0 };
    static m6502_test_bus_t spy;
    size_t i;

    for (i = 0; i < COUNT(opcodes); ++i) {
        m6502_bus_t bus;
        m6502_t cpu;
        m6502_cycle_info_t cycle;
        m6502_tick_result_t result = M6502_TICK_PROGRESS;
        unsigned held = 0;
        unsigned done = 0;

        CHECK(m6502_test_bus_init(&spy, NULL, 0));
        bus = m6502_test_bus_callbacks(&spy);
        spy.memory[UINT16_C(0x8000)] = opcodes[i];
        CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
        cpu.regs.pc = UINT16_C(0x8000);
        CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
        done = 1;

        while (result == M6502_TICK_PROGRESS) {
            const m6502_registers_t before = cpu.regs;

            CHECK(m6502_set_rdy_line(&cpu, false) == M6502_OK);
            CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
            if (cycle.held) {
                /* Nothing moves on a held read. */
                CHECK(result == M6502_TICK_PROGRESS && cpu.regs.sp == before.sp);
                CHECK(cpu.regs.pc == before.pc && cpu.regs.p == before.p);
                ++held;
                CHECK(m6502_set_rdy_line(&cpu, true) == M6502_OK);
                CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
                CHECK(!cycle.held && cycle.rw == M6502_BUS_READ);
            } else {
                CHECK(cycle.rw == M6502_BUS_WRITE);
            }
            ++done;
            CHECK(done <= cycles[i]);
        }
        CHECK(done == cycles[i] && held == cycles[i] - 1 - writes[i]);
    }
    return true;
}

typedef struct {
    m6502_test_bus_t bus;
    m6502_test_bus_event_t trace[16];
    m6502_registers_t regs;
} rdy_run_t;

/*
 * Runs one instruction with RDY low for the given number of ticks before cycle hold_at. From $8000
 * the indexed addresses cross a page and a taken branch goes back over one; from $80F0 the indexed
 * addresses stay in their page and a taken branch goes forward over one.
 */
static bool run_held(rdy_run_t* run, uint8_t opcode, bool forward, uint8_t p, size_t hold_at,
                     unsigned holds) {
    const uint16_t pc = forward ? 0x80F0 : 0x8000;
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_tick_result_t result = M6502_TICK_PROGRESS;
    size_t cycle;
    unsigned held = 0;

    CHECK(m6502_test_bus_init(&run->bus, run->trace, 16));
    bus = m6502_test_bus_callbacks(&run->bus);
    run->bus.memory[pc] = opcode;
    run->bus.memory[pc + 1] = forward ? 0x20 : 0xF0;
    run->bus.memory[pc + 2] = 0x12;
    run->bus.memory[0x0012] = 0xF0;
    run->bus.memory[0x0013] = 0x12;
    run->bus.memory[0x00F0] = 0xF0;
    run->bus.memory[0x00F1] = 0x12;
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs = (m6502_registers_t){ .a = 0x55, .x = 0x22, .y = 0x22, .sp = 0x44, .p = p, .pc = pc };

    for (cycle = 0; result == M6502_TICK_PROGRESS && cycle < 16; ++cycle) {
        const bool hold = cycle >= hold_at && held < holds;

        held += hold ? 1U : 0U;
        CHECK(m6502_set_rdy_line(&cpu, !hold) == M6502_OK);
        CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
    }
    CHECK(result == M6502_TICK_INSTRUCTION_COMPLETE && !run->bus.overflow);
    run->regs = cpu.regs;
    return true;
}

/*
 * RDY low before each read cycle of every opcode but the JAMs, for one and two ticks. A held read is
 * repeated and nothing else changes. The exception is a read made before a carry reaches the high
 * byte of the address, whose repeats use the fixed address. RDY low in a write cycle changes
 * nothing.
 */
bool test_rdy_on_every_read_cycle(void) {
    static rdy_run_t plain;
    static rdy_run_t held;
    const uint8_t statuses[] = { 0x24, 0xEF };
    unsigned fixed = 0;
    unsigned written = 0;
    unsigned opcode;

    for (opcode = 0; opcode < 256; ++opcode) {
        size_t s;

        if (m6502_get_opcode_info((uint8_t)opcode)->op == M6502_OP_KIL) {
            continue;
        }
        for (s = 0; s < 4; ++s) {
            const bool forward = s >= 2;
            const uint8_t p = statuses[s % 2];
            size_t cycles;
            size_t k;

            CHECK(run_held(&plain, (uint8_t)opcode, forward, p, 0, 0));
            cycles = plain.bus.trace_count;
            for (k = 0; k < cycles; ++k) {
                const m6502_test_bus_event_t* at = &plain.trace[k];
                uint16_t next = k + 1 < cycles ? plain.trace[k + 1].addr : plain.regs.pc;
                bool unfixed;
                unsigned holds;

                /*
                 * The one write of a masked store goes to a corrupted address, and a held read
                 * before it moves straight to that address: next is the write's.
                 */
                unfixed = at->access == M6502_ACCESS_DUMMY &&
                          ((uint16_t)(next - at->addr) == 0x100U ||
                           (m6502_get_opcode_info((uint8_t)opcode)->unstable && k + 2 == cycles &&
                            next != at->addr));

                if (at->rw != M6502_BUS_READ) {
                    size_t i;

                    /* RDY cannot stop a write: the run is the same, cycle for cycle. */
                    CHECK(run_held(&held, (uint8_t)opcode, forward, p, k, 1));
                    CHECK(held.bus.trace_count == cycles);
                    for (i = 0; i < cycles; ++i) {
                        CHECK(held.trace[i].addr == plain.trace[i].addr);
                        CHECK(held.trace[i].rw == plain.trace[i].rw);
                        CHECK(held.trace[i].data == plain.trace[i].data);
                    }
                    CHECK(memcmp(held.bus.memory, plain.bus.memory, sizeof plain.bus.memory) == 0);
                    ++written;
                    continue;
                }
                for (holds = 1; holds <= 2; ++holds) {
                    size_t i;

                    CHECK(run_held(&held, (uint8_t)opcode, forward, p, k, holds));
                    CHECK(held.bus.trace_count == cycles + holds);
                    for (i = 0; i < cycles + holds; ++i) {
                        const size_t from = i <= k ? i : i <= k + holds ? k : i - holds;
                        const bool moved = unfixed && i > k && i <= k + holds;

                        CHECK(held.trace[i].addr == (moved ? next : plain.trace[from].addr));
                        CHECK(held.trace[i].rw == plain.trace[from].rw);
                        CHECK(held.trace[i].access == plain.trace[from].access);
                    }
                    CHECK(held.regs.a == plain.regs.a && held.regs.x == plain.regs.x);
                    CHECK(held.regs.y == plain.regs.y && held.regs.sp == plain.regs.sp);
                    CHECK(held.regs.p == plain.regs.p && held.regs.pc == plain.regs.pc);
                    /* A stall before a masked store's write unmasks its value (tested above). */
                    if (!(m6502_get_opcode_info((uint8_t)opcode)->unstable && k + 2 == cycles &&
                          at->access == M6502_ACCESS_DUMMY)) {
                        CHECK(memcmp(held.bus.memory, plain.bus.memory, sizeof plain.bus.memory) ==
                              0);
                    }
                    fixed += unfixed ? 1U : 0U;
                }
            }
        }
    }
    CHECK(fixed != 0 && written != 0);
    return true;
}

/* One bus cycle of a trace: data is the byte written, or ANY_READ for a read. */
typedef struct {
    uint16_t addr;
    int data;
} access_t;

#define ANY_READ (-1)

static bool check_accesses(const m6502_test_bus_t* spy, size_t from, const access_t* expected,
                           size_t count) {
    size_t i;

    CHECK(spy->trace_count == from + count);
    for (i = 0; i < count; ++i) {
        const m6502_test_bus_event_t* got = &spy->trace[from + i];

        CHECK(got->addr == expected[i].addr);
        CHECK(got->rw == (expected[i].data == ANY_READ ? M6502_BUS_READ : M6502_BUS_WRITE));
        CHECK(expected[i].data == ANY_READ || got->data == expected[i].data);
    }
    return true;
}

/*
 * Reset, stack, control flow and interrupts back to back in one program, one instruction or entry per
 * step, so that each sequence starts in the state the one before it left.
 */
bool test_control_sequences_together(void) {
    static const uint8_t program[] = {
        0xA2, 0xFF,       /* $8000 LDX #$FF */
        0x9A,             /* TXS */
        0x58,             /* CLI */
        0x20, 0x10, 0x80, /* $8004 JSR $8010 */
        0x08,             /* $8007 PHP */
        0x28,             /* PLP */
        0x00, 0xEA,       /* $8009 BRK */
        0x4C, 0x0B, 0x80, /* $800B JMP $800B */
        0xEA, 0xEA,       /*       padding */
        0x48,             /* $8010 PHA */
        0x68,             /* PLA */
        0xF0, 0x00,       /* BEQ, taken */
        0x60,             /* $8014 RTS */
    };
    static const struct {
        bool irq, nmi;
        unsigned cycles;
        m6502_step_outcome_t outcome;
        uint16_t pc;
        uint8_t sp;
    } steps[] = {
#define DONE M6502_STEP_INSTRUCTION_COMPLETE
#define ENTRY M6502_STEP_INTERRUPT_COMPLETE
        { false, false, 7, ENTRY, 0x8000, 0xFD }, /* reset */
        { false, false, 2, DONE, 0x8002, 0xFD },  /* LDX */
        { false, false, 2, DONE, 0x8003, 0xFF },  /* TXS */
        { false, false, 2, DONE, 0x8004, 0xFF },  /* CLI */
        { false, false, 6, DONE, 0x8010, 0xFD },  /* JSR */
        { false, false, 3, DONE, 0x8011, 0xFC },  /* PHA */
        { false, false, 4, DONE, 0x8012, 0xFD },  /* PLA */
        { false, false, 3, DONE, 0x8014, 0xFD },  /* BEQ */
        { false, false, 6, DONE, 0x8007, 0xFF },  /* RTS */
        { false, true, 3, DONE, 0x8008, 0xFE },   /* PHP, which sees the NMI */
        { false, true, 7, ENTRY, 0xA000, 0xFB },  /* NMI */
        { false, false, 6, DONE, 0x8008, 0xFE },  /* RTI */
        { false, false, 4, DONE, 0x8009, 0xFF },  /* PLP */
        { true, false, 7, DONE, 0x9000, 0xFC },   /* BRK, with IRQ arriving too late for it */
        { true, false, 6, DONE, 0x800B, 0xFF },   /* RTI clears I */
        { true, false, 7, ENTRY, 0x9000, 0xFC },  /* IRQ at once */
        { false, false, 6, DONE, 0x800B, 0xFF },  /* RTI */
        { false, false, 3, DONE, 0x800B, 0xFF },  /* JMP */
#undef DONE
#undef ENTRY
    };
    static const access_t expected[] = {
        /* reset */
        { 0x0000, ANY_READ },
        { 0x0000, ANY_READ },
        { 0x0100, ANY_READ },
        { 0x01FF, ANY_READ },
        { 0x01FE, ANY_READ },
        { 0xFFFC, ANY_READ },
        { 0xFFFD, ANY_READ },
        /* LDX, TXS, CLI */
        { 0x8000, ANY_READ },
        { 0x8001, ANY_READ },
        { 0x8002, ANY_READ },
        { 0x8003, ANY_READ },
        { 0x8003, ANY_READ },
        { 0x8004, ANY_READ },
        /* JSR */
        { 0x8004, ANY_READ },
        { 0x8005, ANY_READ },
        { 0x01FF, ANY_READ },
        { 0x01FF, 0x80 },
        { 0x01FE, 0x06 },
        { 0x8006, ANY_READ },
        /* PHA, PLA, BEQ */
        { 0x8010, ANY_READ },
        { 0x8011, ANY_READ },
        { 0x01FD, 0x00 },
        { 0x8011, ANY_READ },
        { 0x8012, ANY_READ },
        { 0x01FC, ANY_READ },
        { 0x01FD, ANY_READ },
        { 0x8012, ANY_READ },
        { 0x8013, ANY_READ },
        { 0x8014, ANY_READ },
        /* RTS */
        { 0x8014, ANY_READ },
        { 0x8015, ANY_READ },
        { 0x01FD, ANY_READ },
        { 0x01FE, ANY_READ },
        { 0x01FF, ANY_READ },
        { 0x8006, ANY_READ },
        /* PHP */
        { 0x8007, ANY_READ },
        { 0x8008, ANY_READ },
        { 0x01FF, 0x32 },
        /* NMI */
        { 0x8008, ANY_READ },
        { 0x8008, ANY_READ },
        { 0x01FE, 0x80 },
        { 0x01FD, 0x08 },
        { 0x01FC, 0x22 },
        { 0xFFFA, ANY_READ },
        { 0xFFFB, ANY_READ },
        /* RTI */
        { 0xA000, ANY_READ },
        { 0xA001, ANY_READ },
        { 0x01FB, ANY_READ },
        { 0x01FC, ANY_READ },
        { 0x01FD, ANY_READ },
        { 0x01FE, ANY_READ },
        /* PLP */
        { 0x8008, ANY_READ },
        { 0x8009, ANY_READ },
        { 0x01FE, ANY_READ },
        { 0x01FF, ANY_READ },
        /* BRK */
        { 0x8009, ANY_READ },
        { 0x800A, ANY_READ },
        { 0x01FF, 0x80 },
        { 0x01FE, 0x0B },
        { 0x01FD, 0x32 },
        { 0xFFFE, ANY_READ },
        { 0xFFFF, ANY_READ },
        /* RTI */
        { 0x9000, ANY_READ },
        { 0x9001, ANY_READ },
        { 0x01FC, ANY_READ },
        { 0x01FD, ANY_READ },
        { 0x01FE, ANY_READ },
        { 0x01FF, ANY_READ },
        /* IRQ */
        { 0x800B, ANY_READ },
        { 0x800B, ANY_READ },
        { 0x01FF, 0x80 },
        { 0x01FE, 0x0B },
        { 0x01FD, 0x22 },
        { 0xFFFE, ANY_READ },
        { 0xFFFF, ANY_READ },
        /* RTI, JMP */
        { 0x9000, ANY_READ },
        { 0x9001, ANY_READ },
        { 0x01FC, ANY_READ },
        { 0x01FD, ANY_READ },
        { 0x01FE, ANY_READ },
        { 0x01FF, ANY_READ },
        { 0x800B, ANY_READ },
        { 0x800C, ANY_READ },
        { 0x800D, ANY_READ },
    };
    /* A reset in the middle of JSR, after its first push: three stack reads, no writes. */
    static const access_t interrupted[] = {
        { 0x8004, ANY_READ }, { 0x8005, ANY_READ }, { 0x01FF, ANY_READ }, { 0x01FF, 0x80 },
        { 0x8006, ANY_READ }, { 0x8006, ANY_READ }, { 0x01FE, ANY_READ }, { 0x01FD, ANY_READ },
        { 0x01FC, ANY_READ }, { 0xFFFC, ANY_READ }, { 0xFFFD, ANY_READ }, { 0x8000, ANY_READ },
    };
    static m6502_test_bus_t spy;
    static m6502_test_bus_event_t trace[128];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_step_result_t step;
    m6502_tick_result_t result;
    size_t before;
    size_t i;

    CHECK(m6502_test_bus_init(&spy, trace, COUNT(trace)));
    bus = m6502_test_bus_callbacks(&spy);
    memcpy(&spy.memory[0x8000], program, sizeof program);
    spy.memory[0x9000] = 0x40; /* RTI */
    spy.memory[0xA000] = 0x40;
    spy.memory[0xFFFB] = 0xA0;
    spy.memory[0xFFFD] = 0x80;
    spy.memory[0xFFFF] = 0x90;
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    CHECK(m6502_reset(&cpu) == M6502_OK);
    for (i = 0; i < COUNT(steps); ++i) {
        CHECK(m6502_set_irq_line(&cpu, steps[i].irq) == M6502_OK);
        CHECK(m6502_set_nmi_line(&cpu, steps[i].nmi) == M6502_OK);
        CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK);
        CHECK(step.cycles == steps[i].cycles && step.outcome == steps[i].outcome);
        CHECK(cpu.regs.pc == steps[i].pc && cpu.regs.sp == steps[i].sp);
    }
    CHECK(check_accesses(&spy, 0, expected, COUNT(expected)));

    before = spy.trace_count;
    cpu.regs.pc = 0x8004;
    for (i = 0; i < 4; ++i) {
        CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
    }
    CHECK(m6502_reset(&cpu) == M6502_OK);
    CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK && step.cycles == 7);
    CHECK(cpu.regs.pc == 0x8000 && cpu.regs.sp == 0xFB);
    CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
    CHECK(check_accesses(&spy, before, interrupted, COUNT(interrupted)));
    return true;
}

#undef ANY_READ
