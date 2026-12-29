/* IRQ, NMI, SO and reset, and how RDY changes them. */
#include <m6502.h>
#include <stdio.h>
#include <string.h>

#include "test_bus.h"
#include "test_common.h"

/* An NMI edge before reset's seventh cycle is dropped; one in the seventh is taken after the first
 * instruction. Both match the perfect6502 netlist. */
static bool test_nmi_edge_during_reset(void) {
    unsigned first;

    for (first = 0; first <= 8; ++first) {
        static m6502_test_bus_t spy;
        static m6502_test_bus_event_t trace[64];
        m6502_bus_t bus;
        m6502_t cpu;
        unsigned cycle;
        int vector_read = -1;
        size_t i;

        CHECK(m6502_test_bus_init(&spy, trace, 64));
        bus = m6502_test_bus_callbacks(&spy);
        memset(spy.memory, 0xEA, sizeof spy.memory);
        spy.memory[0xFFFA] = 0x00;
        spy.memory[0xFFFB] = 0x50;
        spy.memory[0xFFFC] = 0x00;
        spy.memory[0xFFFD] = 0x40;
        CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK && m6502_reset(&cpu) == M6502_OK);
        for (cycle = 0; cycle < 30; ++cycle) {
            m6502_tick_result_t result;

            CHECK(m6502_set_nmi_line(&cpu, cycle >= first) == M6502_OK);
            CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
        }
        for (i = 0; i < spy.trace_count; ++i) {
            if (trace[i].rw == M6502_BUS_READ && trace[i].addr == 0xFFFA && vector_read < 0) {
                vector_read = (int)i;
            }
        }
        if (first < 6) {
            CHECK(vector_read < 0);
        } else {
            /* The NMI sequence follows one NOP, or two if the edge came after it started. */
            CHECK(vector_read == (first < 8 ? 14 : 16));
        }
    }
    return true;
}

/* A line that is active, or for RDY low, in cycles from..to of a run, counted from 1. */
typedef struct {
    unsigned from, to;
} cycles_t;

typedef struct {
    cycles_t irq, nmi, nmi_again, rdy_low;
} lines_t;

static bool during(cycles_t span, unsigned cycle) {
    return cycle >= span.from && cycle <= span.to;
}

/*
 * Runs from start over NOPs with code poked at its PC, IRQ and BRK going to $9000 and NMI to $A000,
 * and checks the address of every cycle. The status byte the last interrupt pushed is at $01FD when
 * SP starts at $FF.
 */
static bool check_lines(const uint8_t* code, size_t length, m6502_registers_t start, lines_t lines,
                        const uint16_t* addresses, size_t count, uint8_t* pushed_p) {
    static m6502_test_bus_t spy;
    static m6502_test_bus_event_t trace[24];
    m6502_bus_t bus;
    m6502_t cpu;
    size_t i;

    CHECK(count <= 24 && m6502_test_bus_init(&spy, trace, 24));
    bus = m6502_test_bus_callbacks(&spy);
    memset(spy.memory, 0xEA, sizeof spy.memory);
    memcpy(&spy.memory[start.pc], code, length);
    spy.memory[0xFFFA] = 0x00;
    spy.memory[0xFFFB] = 0xA0;
    spy.memory[0xFFFE] = 0x00;
    spy.memory[0xFFFF] = 0x90;
    /* What PLP or RTI pull: P with I clear, then $8004. */
    spy.memory[0x01FD] = 0x20;
    spy.memory[0x01FE] = 0x04;
    spy.memory[0x01FF] = start.sp == 0xFE ? 0x20 : 0x80;
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs = start;

    for (i = 0; i < count; ++i) {
        const unsigned cycle = (unsigned)i + 1;
        m6502_tick_result_t result;

        CHECK(m6502_set_irq_line(&cpu, during(lines.irq, cycle)) == M6502_OK);
        CHECK(m6502_set_nmi_line(
                  &cpu, during(lines.nmi, cycle) || during(lines.nmi_again, cycle)) == M6502_OK);
        CHECK(m6502_set_rdy_line(&cpu, !during(lines.rdy_low, cycle)) == M6502_OK);
        CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
        CHECK(trace[i].addr == addresses[i]);
    }
    if (pushed_p != NULL) {
        *pushed_p = spy.memory[0x01FD];
    }
    return true;
}

static m6502_registers_t at_8000(uint8_t p) {
    return (m6502_registers_t){ .sp = 0xFF, .p = p, .pc = 0x8000 };
}

#define CHECK_LINES(code, start, pushed, ...)                                                   \
    do {                                                                                        \
        const uint16_t expected[] = { __VA_ARGS__ };                                            \
        CHECK(check_lines(code, sizeof code, start, lines, expected, COUNT(expected), pushed)); \
    } while (false)

static bool test_irq_entry_and_polling(void) {
    const uint8_t nop[] = { 0xEA };
    const uint8_t cli[] = { 0x58 };
    const uint8_t sei[] = { 0x78 };
    const uint8_t plp[] = { 0x28 };
    const uint8_t rti[] = { 0x40 };
    m6502_registers_t start = at_8000(0x20);
    lines_t lines = { .irq = { 1, 99 } };
    uint8_t p = 0;

    CHECK_LINES(nop, at_8000(0x20), &p, 0x8000, 0x8001, 0x8001, 0x8001, 0x01FF, 0x01FE, 0x01FD,
                0xFFFE, 0xFFFF, 0x9000);
    CHECK(p == 0x20); /* B clear */
    CHECK_LINES(nop, at_8000(0x24), NULL, 0x8000, 0x8001, 0x8001, 0x8002, 0x8002, 0x8003);
    /* CLI lets the next instruction run first; SEI is too late to stop this one. */
    CHECK_LINES(cli, at_8000(0x24), NULL, 0x8000, 0x8001, 0x8001, 0x8002, 0x8002, 0x8002, 0x01FF);
    CHECK_LINES(sei, at_8000(0x20), &p, 0x8000, 0x8001, 0x8001, 0x8001, 0x01FF, 0x01FE, 0x01FD);
    CHECK(p == 0x24);
    start.p = 0x24;
    start.sp = 0xFE; /* PLP pulls $20 from $01FF. */
    CHECK_LINES(plp, start, NULL, 0x8000, 0x8001, 0x01FE, 0x01FF, 0x8001, 0x8002, 0x8002, 0x8002);
    start.sp = 0xFC; /* RTI restores I before the poll. */
    CHECK_LINES(rti, start, NULL, 0x8000, 0x8001, 0x01FC, 0x01FD, 0x01FE, 0x01FF, 0x8004, 0x8004,
                0x01FF);

    /* One cycle later is the last cycle of the NOP, after its poll. */
    lines.irq = (cycles_t){ 2, 99 };
    CHECK_LINES(nop, at_8000(0x20), NULL, 0x8000, 0x8001, 0x8001, 0x8002, 0x8002, 0x8002, 0x01FF);
    return true;
}

static bool test_nmi_entry(void) {
    const uint8_t nop[] = { 0xEA };
    lines_t lines = { .nmi = { 1, 1 } };

    CHECK_LINES(nop, at_8000(0x24), NULL, 0x8000, 0x8001, 0x8001, 0x8001, 0x01FF, 0x01FE, 0x01FD,
                0xFFFA, 0xFFFB, 0xA000, 0xA001, 0xA001, 0xA002);
    /* A line held active is still one NMI. */
    lines.nmi = (cycles_t){ 1, 99 };
    CHECK_LINES(nop, at_8000(0x24), NULL, 0x8000, 0x8001, 0x8001, 0x8001, 0x01FF, 0x01FE, 0x01FD,
                0xFFFA, 0xFFFB, 0xA000, 0xA001, 0xA001, 0xA002);
    /* NMI wins over an IRQ that is due at the same time. */
    lines.irq = (cycles_t){ 1, 99 };
    CHECK_LINES(nop, at_8000(0x20), NULL, 0x8000, 0x8001, 0x8001, 0x8001, 0x01FF, 0x01FE, 0x01FD,
                0xFFFA);
    return true;
}

static bool test_branch_polling(void) {
    const uint8_t bne[] = { 0xD0, 0x00 };
    const uint8_t across[] = { 0xD0, 0x10 };
    m6502_registers_t start = at_8000(0x20);
    lines_t lines = { .irq = { 1, 1 } };

    /* A branch that stays in its page polls in its first cycle, and that is enough... */
    CHECK_LINES(bne, at_8000(0x20), NULL, 0x8000, 0x8001, 0x8002, 0x8002, 0x8002, 0x01FF);
    /* ...and an IRQ from the operand fetch waits for the next instruction. */
    lines.irq = (cycles_t){ 2, 99 };
    CHECK_LINES(bne, at_8000(0x20), NULL, 0x8000, 0x8001, 0x8002, 0x8002, 0x8003, 0x8003, 0x8003,
                0x01FF);
    /* A branch into the next page polls again in its third cycle. */
    start.pc = 0x80FD;
    lines.irq = (cycles_t){ 3, 99 };
    CHECK_LINES(across, start, NULL, 0x80FD, 0x80FE, 0x80FF, 0x800F, 0x810F, 0x810F, 0x01FF);
    /*
     * An IRQ that is gone before the third cycle ends still counts: the fourth cycle polls again
     * and keeps what the first cycle saw. The netlist does the same (perfect6502 takes the
     * interrupt at the same fetch for each of these).
     */
    lines.irq = (cycles_t){ 1, 1 };
    CHECK_LINES(across, start, NULL, 0x80FD, 0x80FE, 0x80FF, 0x800F, 0x810F, 0x810F, 0x01FF);
    lines.irq = (cycles_t){ 1, 2 };
    CHECK_LINES(across, start, NULL, 0x80FD, 0x80FE, 0x80FF, 0x800F, 0x810F, 0x810F, 0x01FF);
    return true;
}

static bool test_nmi_during_an_interrupt_sequence(void) {
    const uint8_t brk[] = { 0x00 };
    lines_t lines = { .nmi = { 4, 4 } };
    uint8_t p = 0;

    /* In cycle 4 the NMI still takes over BRK, which keeps B set. */
    CHECK_LINES(brk, at_8000(0x24), &p, 0x8000, 0x8001, 0x01FF, 0x01FE, 0x01FD, 0xFFFA, 0xFFFB,
                0xA000);
    CHECK(p == 0x34);
    /* In cycle 5 it is too late. Still asserted in cycle 7, it follows one handler instruction. */
    lines.nmi = (cycles_t){ 5, 99 };
    CHECK_LINES(brk, at_8000(0x24), NULL, 0x8000, 0x8001, 0x01FF, 0x01FE, 0x01FD, 0xFFFE, 0xFFFF,
                0x9000, 0x9001, 0x9001, 0x9001, 0x01FC);
    /* Released before cycle 7, it is lost. */
    lines.nmi = (cycles_t){ 5, 6 };
    CHECK_LINES(brk, at_8000(0x24), NULL, 0x8000, 0x8001, 0x01FF, 0x01FE, 0x01FD, 0xFFFE, 0xFFFF,
                0x9000, 0x9001, 0x9001, 0x9002, 0x9002, 0x9003);
    /* A sequence already going to $FFFA loses a new edge through cycle 6, held or not. */
    lines.nmi = (cycles_t){ 2, 2 };
    lines.nmi_again = (cycles_t){ 6, 99 };
    CHECK_LINES(brk, at_8000(0x24), NULL, 0x8000, 0x8001, 0x01FF, 0x01FE, 0x01FD, 0xFFFA, 0xFFFB,
                0xA000, 0xA001, 0xA001, 0xA002, 0xA002, 0xA003);
    return true;
}

static bool test_interrupts_with_rdy(void) {
    const uint8_t cli[] = { 0x58 };
    const uint8_t lda[] = { 0xA5, 0x10 };
    /* CLI changes I while RDY holds its second cycle, so it is not late here. */
    lines_t lines = { .irq = { 1, 99 }, .rdy_low = { 2, 2 } };

    CHECK_LINES(cli, at_8000(0x24), NULL, 0x8000, 0x8001, 0x8001, 0x8001, 0x8001, 0x01FF);
    /* An IRQ already polled survives a held last cycle in which the line is released. */
    lines.irq = (cycles_t){ 1, 2 };
    lines.rdy_low = (cycles_t){ 3, 3 };
    CHECK_LINES(lda, at_8000(0x20), NULL, 0x8000, 0x8001, 0x0010, 0x0010, 0x8002, 0x8002, 0x01FF);
    /* RDY low while IRQ entry pushes PC and P stops nothing. */
    lines.irq = (cycles_t){ 1, 99 };
    lines.rdy_low = (cycles_t){ 6, 8 };
    CHECK_LINES(lda, at_8000(0x20), NULL, 0x8000, 0x8001, 0x0010, 0x8002, 0x8002, 0x01FF, 0x01FE,
                0x01FD, 0xFFFE);
    return true;
}

/* Runs code at $8000 from P = start_p with SO asserted from cycle edge on; returns V afterwards. */
static bool v_after_so(const uint8_t* code, size_t length, uint8_t start_p, unsigned edge,
                       unsigned cycles, unsigned held_from, unsigned held_to, bool* v) {
    static m6502_test_bus_t spy;
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_tick_result_t result;
    unsigned cycle;

    CHECK(m6502_test_bus_init(&spy, NULL, 0));
    bus = m6502_test_bus_callbacks(&spy);
    memset(spy.memory, 0xEA, sizeof spy.memory);
    memcpy(&spy.memory[0x8000], code, length);
    memset(&spy.memory[0x0100], 0, 0x100); /* PLP and RTI pull V clear */
    spy.memory[0x0010] = 0;
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs = at_8000(start_p);
    for (cycle = 1; cycle <= cycles; ++cycle) {
        CHECK(m6502_set_so_line(&cpu, cycle >= edge) == M6502_OK);
        CHECK(m6502_set_rdy_line(&cpu, cycle < held_from || cycle > held_to) == M6502_OK);
        CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
    }
    *v = (cpu.regs.p & 0x40U) != 0;
    return true;
}

static bool test_so_sets_v(void) {
    /* first is the earliest cycle whose edge leaves V set; each instruction starts in cycle 1. */
    const struct {
        uint8_t code[3];
        unsigned first;
    } cases[] = {
        { { 0xEA }, 1 },             /* NOP */
        { { 0xB8 }, 4 },             /* CLV writes V in cycle 2 */
        { { 0x69, 0x00 }, 4 },       /* ADC # */
        { { 0xE9, 0x00 }, 4 },       /* SBC # */
        { { 0x6D, 0x00, 0x20 }, 6 }, /* ADC abs */
        { { 0x24, 0x10 }, 4 },       /* BIT zp writes V in cycle 3 */
        { { 0x67, 0x10 }, 7 },       /* RRA zp adds late: edges from its first write are lost */
        { { 0xE7, 0x10 }, 7 },       /* ISC zp likewise */
        { { 0x6B, 0xFF }, 4 },       /* ARR # */
        { { 0xEB, 0x00 }, 4 },       /* the SBC alias */
        { { 0x28 }, 5 },             /* PLP, cycle 4 */
        { { 0x40 }, 5 },             /* RTI, cycle 4 of 6 */
    };
    const uint8_t clv[] = { 0xB8 };
    const uint8_t adc[] = { 0x69, 0x00 };
    bool v = false;
    unsigned edge;
    size_t i;

    for (i = 0; i < COUNT(cases); ++i) {
        for (edge = 1; edge <= 8; ++edge) {
            CHECK(v_after_so(cases[i].code, sizeof cases[i].code, 0x24, edge, 8, 0, 0, &v));
            CHECK(v == (edge >= cases[i].first));
        }
    }
    /* RDY holds the fetch after CLV in cycles 3 to 6: edges are lost up to the one completing it. */
    CHECK(v_after_so(clv, sizeof clv, 0x24, 7, 8, 3, 6, &v) && !v);
    CHECK(v_after_so(clv, sizeof clv, 0x24, 8, 9, 3, 6, &v) && v);
    /* After ADC only the first held cycle loses one. */
    CHECK(v_after_so(adc, sizeof adc, 0x24, 3, 8, 3, 6, &v) && !v);
    CHECK(v_after_so(adc, sizeof adc, 0x24, 4, 8, 3, 6, &v) && v);
    return true;
}

static bool test_so_edge_only_and_no_extra_cycle(void) {
    static m6502_test_bus_t spy;
    static m6502_test_bus_event_t trace[8];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_tick_result_t result;
    uint64_t cycles = 0;

    CHECK(m6502_test_bus_init(&spy, trace, 8));
    bus = m6502_test_bus_callbacks(&spy);
    memset(spy.memory, 0xEA, sizeof spy.memory);
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    CHECK(m6502_set_so_line(&cpu, true) == M6502_OK);
    CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
    CHECK((cpu.regs.p & 0x40U) != 0 && spy.trace_count == 1);
    /* Staying asserted and being released set nothing. */
    cpu.regs.p = (uint8_t)(cpu.regs.p & ~0x40U);
    CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
    CHECK(m6502_set_so_line(&cpu, false) == M6502_OK);
    CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
    CHECK((cpu.regs.p & 0x40U) == 0);
    CHECK(m6502_get_cycle_count(&cpu, &cycles) == M6502_OK && cycles == 3 && spy.trace_count == 3);
    return true;
}

static bool test_interrupt_results_and_reset(void) {
    static m6502_test_bus_t spy;
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_step_result_t step;
    m6502_cycle_info_t cycle;
    m6502_tick_result_t result;
    int i;

    CHECK(m6502_test_bus_init(&spy, NULL, 0));
    bus = m6502_test_bus_callbacks(&spy);
    memset(spy.memory, 0xEA, sizeof spy.memory);
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs.pc = 0x8000;
    CHECK(m6502_set_nmi_line(&cpu, true) == M6502_OK);
    CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK && step.cycles == 2);
    /* The discarded opcode fetch of the entry still raises SYNC. */
    CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK && cycle.sync && cycle.addr == 0x8001);
    CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK && step.cycles == 6);
    CHECK(step.outcome == M6502_STEP_INTERRUPT_COMPLETE);

    /* Reset drops a latched NMI, and an edge during the sequence. */
    CHECK(m6502_set_nmi_line(&cpu, false) == M6502_OK);
    CHECK(m6502_set_nmi_line(&cpu, true) == M6502_OK);
    CHECK(m6502_reset(&cpu) == M6502_OK);
    CHECK(m6502_set_nmi_line(&cpu, false) == M6502_OK);
    CHECK(m6502_set_nmi_line(&cpu, true) == M6502_OK);
    CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK && step.cycles == 7);
    for (i = 0; i < 3; ++i) {
        CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK && step.cycles == 2);
        CHECK(step.outcome == M6502_STEP_INSTRUCTION_COMPLETE);
    }
    return true;
}

bool run_interrupts_tests(void) {
    static const test_fn tests[] = {
        test_irq_entry_and_polling,
        test_nmi_entry,
        test_branch_polling,
        test_nmi_during_an_interrupt_sequence,
        test_interrupts_with_rdy,
        test_so_sets_v,
        test_so_edge_only_and_no_extra_cycle,
        test_interrupt_results_and_reset,
        test_nmi_edge_during_reset,
    };

    return run_tests(tests, COUNT(tests));
}
