/* Stores, read-modify-write, unofficial opcodes, masked stores, JAM and implied instructions. */
#include <m6502.h>
#include <stdio.h>
#include <string.h>

#include "test_bus.h"
#include "test_common.h"

/* Appends one expected bus cycle. */
static void expect_cycle(m6502_test_bus_event_t* trace, size_t* count, uint16_t addr, uint8_t data,
                         m6502_bus_direction_t rw, m6502_access_kind_t access) {
    trace[(*count)++] =
        (m6502_test_bus_event_t){ .addr = addr, .data = data, .rw = rw, .access = access };
}

/*
 * Runs one store or memory read-modify-write at $8000 and checks its whole trace. side 0 keeps an
 * indexed address just inside its page and side 1 steps over. old is what the target held and
 * written what must end up there. want names every register but PC.
 */
static bool check_write(uint8_t opcode, unsigned side, uint8_t old, uint8_t written,
                        m6502_registers_t start, m6502_registers_t want) {
    const m6502_opcode_info_t* info = m6502_get_opcode_info(opcode);
    const bool modify =
        info->op != M6502_OP_STA && info->op != M6502_OP_STX && info->op != M6502_OP_STY &&
        info->op != M6502_OP_SAX;
    const uint16_t far = (uint16_t)(0x12FFU + side);
    const uint8_t near = (uint8_t)(0xFFU + side);
    uint8_t operand[2] = { 0, 0 };
    uint8_t pointer_at = 0;
    uint16_t base = 0; /* The unindexed address of the abs,X, abs,Y and (zp),Y forms. */
    uint16_t effective = 0;
    uint16_t provisional;
    bool fixes_page = false;
    m6502_test_bus_event_t expected[8];
    m6502_test_bus_event_t trace[8];
    size_t cycles = 0;
    m6502_test_bus_t spy;
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_step_result_t step;
    size_t i;

    CHECK(m6502_test_bus_init(&spy, trace, 8));
    bus = m6502_test_bus_callbacks(&spy);

    switch (info->mode) {
        case M6502_ADDRESSING_ZERO_PAGE:
            operand[0] = UINT8_C(0x80);
            effective = UINT16_C(0x0080);
            break;
        case M6502_ADDRESSING_ZERO_PAGE_X:
            operand[0] = (uint8_t)(near - start.x);
            effective = near;
            break;
        case M6502_ADDRESSING_ZERO_PAGE_Y:
            operand[0] = (uint8_t)(near - start.y);
            effective = near;
            break;
        case M6502_ADDRESSING_ABSOLUTE:
            effective = UINT16_C(0x1234);
            base = effective;
            break;
        case M6502_ADDRESSING_ABSOLUTE_X:
        case M6502_ADDRESSING_ABSOLUTE_Y:
            effective = far;
            base =
                (uint16_t)(far - (info->mode == M6502_ADDRESSING_ABSOLUTE_X ? start.x : start.y));
            fixes_page = true;
            break;
        case M6502_ADDRESSING_INDEXED_INDIRECT:
            operand[0] = (uint8_t)(near - start.x);
            pointer_at = near;
            effective = UINT16_C(0x1234);
            spy.memory[pointer_at] = (uint8_t)effective;
            spy.memory[(uint8_t)(pointer_at + 1U)] = (uint8_t)(effective >> 8);
            break;
        case M6502_ADDRESSING_INDIRECT_INDEXED:
            operand[0] = UINT8_C(0x10);
            pointer_at = UINT8_C(0x10);
            effective = far;
            base = (uint16_t)(far - start.y);
            fixes_page = true;
            spy.memory[pointer_at] = (uint8_t)base;
            spy.memory[(uint8_t)(pointer_at + 1U)] = (uint8_t)(base >> 8);
            break;
        default:
            return false;
    }
    if (info->length == 3) {
        operand[0] = (uint8_t)base;
        operand[1] = (uint8_t)(base >> 8);
    }
    provisional = (uint16_t)((base & 0xFF00U) | (effective & 0x00FFU));

    spy.memory[UINT16_C(0x8000)] = opcode;
    for (i = 0; i + 1 < info->length; ++i) {
        spy.memory[0x8001 + i] = operand[i];
    }
    spy.memory[effective] = old;
    if (fixes_page && provisional != effective) {
        spy.memory[provisional] = (uint8_t)~old;
    }

    expect_cycle(expected, &cycles, UINT16_C(0x8000), opcode, M6502_BUS_READ,
                 M6502_ACCESS_OPCODE_FETCH);
    for (i = 0; i + 1 < info->length; ++i) {
        expect_cycle(expected, &cycles, (uint16_t)(0x8001 + i), operand[i], M6502_BUS_READ,
                     M6502_ACCESS_OPERAND_FETCH);
    }
    if (info->mode == M6502_ADDRESSING_ZERO_PAGE_X || info->mode == M6502_ADDRESSING_ZERO_PAGE_Y ||
        info->mode == M6502_ADDRESSING_INDEXED_INDIRECT) {
        expect_cycle(expected, &cycles, operand[0], spy.memory[operand[0]], M6502_BUS_READ,
                     M6502_ACCESS_DUMMY);
    }
    if (info->mode == M6502_ADDRESSING_INDEXED_INDIRECT ||
        info->mode == M6502_ADDRESSING_INDIRECT_INDEXED) {
        const uint8_t high_at = (uint8_t)(pointer_at + 1U);

        expect_cycle(expected, &cycles, pointer_at, spy.memory[pointer_at], M6502_BUS_READ,
                     M6502_ACCESS_DATA);
        expect_cycle(expected, &cycles, high_at, spy.memory[high_at], M6502_BUS_READ,
                     M6502_ACCESS_DATA);
    }
    /* A write never uses the uncorrected address, so this read happens with or without a carry. */
    if (fixes_page) {
        expect_cycle(expected, &cycles, provisional, spy.memory[provisional], M6502_BUS_READ,
                     M6502_ACCESS_DUMMY);
    }
    if (modify) {
        expect_cycle(expected, &cycles, effective, old, M6502_BUS_READ, M6502_ACCESS_DATA);
        expect_cycle(expected, &cycles, effective, old, M6502_BUS_WRITE, M6502_ACCESS_DUMMY);
    }
    expect_cycle(expected, &cycles, effective, written, M6502_BUS_WRITE, M6502_ACCESS_DATA);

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
    CHECK(spy.memory[effective] == written);
    CHECK(cpu.regs.a == want.a && cpu.regs.x == want.x && cpu.regs.y == want.y);
    CHECK(cpu.regs.sp == want.sp && cpu.regs.p == want.p);
    CHECK(cpu.regs.pc == 0x8000 + info->length);
    return true;
}

bool test_stores(void) {
    /* Each register differs, and P has N and Z set so that a store touching flags shows. */
    const m6502_registers_t start = immediate_start(UINT8_C(0xE7));
    unsigned count = 0;
    unsigned opcode;
    unsigned side;

    for (opcode = 0; opcode <= 0xFF; ++opcode) {
        const m6502_opcode_info_t* info = m6502_get_opcode_info((uint8_t)opcode);
        uint8_t value;

        if (info->op == M6502_OP_STA) {
            value = start.a;
        } else if (info->op == M6502_OP_STX) {
            value = start.x;
        } else if (info->op == M6502_OP_STY) {
            value = start.y;
        } else if (info->op == M6502_OP_SAX) {
            value = (uint8_t)(start.a & start.x);
        } else {
            continue;
        }
        ++count;
        for (side = 0; side < 2; ++side) {
            CHECK(check_write((uint8_t)opcode, side, UINT8_C(0xEE), value, start, start));
        }
    }
    CHECK(count == 17);
    return true;
}

/* Two results per operation, chosen to move C both ways and to show that INC and DEC keep it. */
static const struct {
    m6502_operation_t op;
    uint8_t old, result, p_before, p_after;
} modify_cases[] = {
    { M6502_OP_ASL, 0x80, 0x00, 0x24, 0x27 }, { M6502_OP_ASL, 0x41, 0x82, 0x25, 0xA4 },
    { M6502_OP_LSR, 0x01, 0x00, 0xA4, 0x27 }, { M6502_OP_LSR, 0x82, 0x41, 0xA7, 0x24 },
    { M6502_OP_ROL, 0x80, 0x00, 0x24, 0x27 }, { M6502_OP_ROL, 0x40, 0x81, 0x25, 0xA4 },
    { M6502_OP_ROR, 0x01, 0x00, 0x24, 0x27 }, { M6502_OP_ROR, 0x02, 0x81, 0x25, 0xA4 },
    { M6502_OP_INC, 0xFF, 0x00, 0xA5, 0x27 }, { M6502_OP_INC, 0x7F, 0x80, 0x26, 0xA4 },
    { M6502_OP_DEC, 0x01, 0x00, 0xA4, 0x26 }, { M6502_OP_DEC, 0x00, 0xFF, 0x27, 0xA5 },
};

bool test_memory_modify(void) {
    unsigned count = 0;
    unsigned opcode;
    unsigned side;
    size_t i;

    for (opcode = 0; opcode <= 0xFF; ++opcode) {
        const m6502_opcode_info_t* info = m6502_get_opcode_info((uint8_t)opcode);

        if (info->undocumented || info->mode == M6502_ADDRESSING_ACCUMULATOR) {
            continue;
        }
        for (i = 0; i < sizeof modify_cases / sizeof modify_cases[0]; ++i) {
            const m6502_registers_t start = immediate_start(modify_cases[i].p_before);
            m6502_registers_t want = start;

            if (info->op != modify_cases[i].op) {
                continue;
            }
            want.p = modify_cases[i].p_after;
            ++count;
            for (side = 0; side < 2; ++side) {
                CHECK(check_write((uint8_t)opcode, side, modify_cases[i].old,
                                  modify_cases[i].result, start, want));
            }
        }
    }
    CHECK(count == 24 * 2); /* 24 memory encodings, two cases each */
    return true;
}

/* The combined read-modify-write operations in all seven modes, on both sides of a page: the new
 * byte is stored and then used with A. */
bool test_modify_and_combine(void) {
    static const struct {
        m6502_operation_t op;
        uint8_t old, a, p_before, stored, a_after, p_after;
    } cases[] = {
        { M6502_OP_SLO, 0x80, 0x00, 0x24, 0x00, 0x00, 0x27 }, /* bit 7 to C, a zero result */
        { M6502_OP_SLO, 0x41, 0x11, 0x25, 0x82, 0x93, 0xA4 }, /* C is not shifted in */
        { M6502_OP_SLO, 0x00, 0x80, 0x66, 0x00, 0x80, 0xE4 }, /* N and Z follow A, V is kept */
        { M6502_OP_RLA, 0x80, 0xFF, 0x24, 0x00, 0x00, 0x27 }, /* bit 7 to C, a zero result */
        { M6502_OP_RLA, 0x41, 0x93, 0x25, 0x83, 0x83, 0xA4 }, /* C is rotated in */
        { M6502_OP_RLA, 0x40, 0x7F, 0x64, 0x80, 0x00, 0x66 }, /* N and Z follow A, V is kept */
        { M6502_OP_SRE, 0x01, 0x00, 0x24, 0x00, 0x00, 0x27 }, /* bit 0 to C, a zero result */
        { M6502_OP_SRE, 0x82, 0x81, 0x25, 0x41, 0xC0, 0xA4 }, /* C is not shifted in */
        { M6502_OP_SRE, 0x00, 0x80, 0x66, 0x00, 0x80, 0xE4 }, /* N and Z follow A, V is kept */
        { M6502_OP_RRA, 0x02, 0x10, 0x24, 0x01, 0x11, 0x24 }, /* plain */
        { M6502_OP_RRA, 0x01, 0x10, 0x25, 0x80, 0x91, 0xA4 }, /* C rotated in, bit 0 added */
        { M6502_OP_RRA, 0x13, 0x25, 0x2C, 0x09, 0x35, 0x2C }, /* decimal, with that carry */
        { M6502_OP_DCP, 0x43, 0x42, 0x24, 0x42, 0x42, 0x27 }, /* equal: Z and C */
        { M6502_OP_DCP, 0x00, 0x00, 0x25, 0xFF, 0x00, 0x24 }, /* wraps, and borrows */
        { M6502_OP_DCP, 0x01, 0x80, 0x64, 0x00, 0x80, 0xE5 }, /* N, V is kept */
        { M6502_OP_ISC, 0x0F, 0x20, 0x25, 0x10, 0x10, 0x25 }, /* plain */
        { M6502_OP_ISC, 0xFF, 0x80, 0x24, 0x00, 0x7F, 0x65 }, /* wraps, borrow in, sets V */
        { M6502_OP_ISC, 0x08, 0x42, 0x2D, 0x09, 0x33, 0x2D }, /* decimal */
    };
    unsigned count = 0;
    unsigned opcode;
    unsigned side;
    size_t i;

    for (opcode = 0; opcode <= 0xFF; ++opcode) {
        for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
            m6502_registers_t start = immediate_start(cases[i].p_before);
            m6502_registers_t want;

            if (m6502_get_opcode_info((uint8_t)opcode)->op != cases[i].op) {
                continue;
            }
            start.a = cases[i].a;
            want = start;
            want.a = cases[i].a_after;
            want.p = cases[i].p_after;
            ++count;
            for (side = 0; side < 2; ++side) {
                CHECK(check_write((uint8_t)opcode, side, cases[i].old, cases[i].stored, start, want));
            }
        }
    }
    CHECK(count == 42 * 3); /* seven encodings of each, three cases */
    return true;
}

/* The combined immediate opcodes and the SBC alias, then the unindexed forms of LAX. */
bool test_combined_register_opcodes(void) {
    static const struct {
        uint8_t opcode, operand, a, x, p_before, a_after, x_after, p_after;
    } cases[] = {
        { 0x0B, 0x90, 0xF0, 0x22, 0x24, 0x90, 0x22, 0xA5 }, /* ANC: C copies N */
        { 0x2B, 0xF0, 0x0F, 0x22, 0x25, 0x00, 0x22, 0x26 },
        { 0x4B, 0x03, 0xFF, 0x22, 0x24, 0x01, 0x22, 0x25 }, /* ALR: C from the shift */
        { 0x4B, 0xFF, 0x80, 0x22, 0x25, 0x40, 0x22, 0x24 },
        { 0x6B, 0xC0, 0xFF, 0x22, 0x24, 0x60, 0x22, 0x25 }, /* ARR: C is bit 6 */
        { 0x6B, 0x80, 0xFF, 0x22, 0x25, 0xC0, 0x22, 0xE5 }, /* V is bit 6 xor bit 5 */
        { 0x6B, 0x01, 0x0F, 0x22, 0x24, 0x00, 0x22, 0x26 },
        { 0x6B, 0xFF, 0xFF, 0x22, 0x2C, 0xD5, 0x22, 0x2D }, /* decimal, both digits corrected */
        { 0x6B, 0xFF, 0x99, 0x22, 0x2D, 0x22, 0x22, 0xED }, /* N is the old C */
        { 0x6B, 0xFF, 0x22, 0x22, 0x2C, 0x11, 0x22, 0x2C }, /* no correction */
        { 0xCB, 0x05, 0xFF, 0x0F, 0x24, 0xFF, 0x0A, 0x25 }, /* AXS */
        { 0xCB, 0x03, 0x0F, 0xF3, 0x64, 0x0F, 0x00, 0x67 }, /* equal, V is kept */
        { 0xCB, 0x20, 0xFF, 0x10, 0x2D, 0xFF, 0xF0, 0xAC }, /* ignores C and D, borrows */
        { 0xEB, 0xB0, 0x50, 0x22, 0x25, 0xA0, 0x22, 0xE4 }, /* SBC: overflow */
        { 0xEB, 0x09, 0x42, 0x22, 0x2D, 0x33, 0x22, 0x2D }, /* decimal */
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        m6502_registers_t start = immediate_start(cases[i].p_before);
        m6502_registers_t want;

        start.a = cases[i].a;
        start.x = cases[i].x;
        want = start;
        want.a = cases[i].a_after;
        want.x = cases[i].x_after;
        want.p = cases[i].p_after;
        CHECK(check_immediate(cases[i].opcode, cases[i].operand, start, want));
    }

    /* LAX zp and abs load both registers. */
    {
        const m6502_registers_t start = immediate_start(0xA4);
        m6502_registers_t want = start;

        want.a = 0;
        want.x = 0;
        want.p = 0x26;
        CHECK(check_memory_read(0xA7, 0x0080, 0x00, start, want));
        CHECK(check_memory_read(0xAF, 0x1234, 0x00, start, want));
    }
    return true;
}

/*
 * The unofficial NOPs that do not index: each makes the reads of its addressing mode and changes
 * nothing. The indexed ones are with the other indexed reads.
 */
bool test_unofficial_nops(void) {
    const m6502_registers_t start = immediate_start(0xE7);
    unsigned count = 0;
    unsigned opcode;

    for (opcode = 0; opcode <= 0xFF; ++opcode) {
        const m6502_opcode_info_t* info = m6502_get_opcode_info((uint8_t)opcode);
        const uint8_t op8 = (uint8_t)opcode;

        if (!info->undocumented || info->op != M6502_OP_NOP) {
            continue;
        }
        ++count;
        if (info->mode == M6502_ADDRESSING_IMMEDIATE) {
            CHECK(check_immediate(op8, 0x80, start, start));
        } else if (info->mode == M6502_ADDRESSING_ZERO_PAGE) {
            CHECK(check_memory_read(op8, 0x0080, 0x80, start, start));
        } else if (info->mode == M6502_ADDRESSING_ABSOLUTE) {
            CHECK(check_memory_read(op8, 0x1234, 0x80, start, start));
        } else if (info->mode == M6502_ADDRESSING_IMPLIED) {
            /* The byte after the opcode is read and thrown away; PC stays on it. */
            m6502_test_bus_t spy;
            m6502_test_bus_event_t trace[2];
            m6502_bus_t bus;
            m6502_t cpu;
            m6502_step_result_t step;

            CHECK(m6502_test_bus_init(&spy, trace, 2));
            bus = m6502_test_bus_callbacks(&spy);
            spy.memory[0x8000] = op8;
            CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
            cpu.regs = start;
            CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK && step.cycles == 2);
            CHECK(spy.trace_count == 2 && trace[1].addr == 0x8001);
            CHECK(trace[1].access == M6502_ACCESS_DUMMY && trace[1].rw == M6502_BUS_READ);
            CHECK(cpu.regs.a == start.a && cpu.regs.x == start.x && cpu.regs.y == start.y);
            CHECK(cpu.regs.p == start.p && cpu.regs.sp == start.sp && cpu.regs.pc == 0x8001);
        }
    }
    CHECK(count == 27);
    return true;
}

/* XAA and LXA under several magic values, and LAS on both sides of a page. */
bool test_unstable_reads(void) {
    static const uint8_t magics[] = { 0xEE, 0x00, 0xFF, 0x11 };
    static const struct {
        uint8_t a, x, operand;
    } inputs[] = { { 0x00, 0xFF, 0xFF }, { 0x55, 0x3C, 0xF0 }, { 0x80, 0x81, 0x00 } };
    size_t m;
    size_t i;
    unsigned opcode;
    unsigned side;

    for (m = 0; m < sizeof magics / sizeof magics[0]; ++m) {
        for (i = 0; i < sizeof inputs / sizeof inputs[0]; ++i) {
            for (opcode = 0x8B; opcode <= 0xAB; opcode += 0x20) { /* XAA, then LXA */
                const m6502_config_t config = { .unstable_magic = magics[m] };
                const m6502_registers_t start = { .a = inputs[i].a, .x = inputs[i].x, .y = 0x33,
                                                  .sp = 0x44, .p = 0x65, .pc = 0x8000 };
                uint8_t want = (uint8_t)((inputs[i].a | magics[m]) & inputs[i].operand);
                static m6502_test_bus_t spy;
                m6502_bus_t bus;
                m6502_t cpu;
                m6502_step_result_t step;

                if (opcode == 0x8B) {
                    want &= inputs[i].x;
                }
                CHECK(m6502_test_bus_init(&spy, NULL, 0));
                bus = m6502_test_bus_callbacks(&spy);
                spy.memory[0x8000] = (uint8_t)opcode;
                spy.memory[0x8001] = inputs[i].operand;
                CHECK(m6502_init(&cpu, &bus, &config) == M6502_OK);
                cpu.regs = start;
                CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK && step.cycles == 2);
                CHECK(cpu.regs.a == want);
                CHECK(cpu.regs.x == (opcode == 0x8B ? inputs[i].x : want));
                CHECK(cpu.regs.y == start.y && cpu.regs.sp == start.sp && cpu.regs.pc == 0x8002);
                /* N and Z from the result; C, V, D and I kept. */
                CHECK(cpu.regs.p == (uint8_t)(0x65 | (want & 0x80) | (want == 0 ? 0x02 : 0)));
            }
        }
    }

    for (side = 0; side < 2; ++side) {
        const uint16_t far = (uint16_t)(0x12FFU + side);
        const m6502_registers_t start = immediate_start(0x65);
        m6502_registers_t want = start;

        want.a = want.x = want.sp = 0x40; /* $C3 & SP ($44) */
        want.p = 0x65;
        CHECK(check_read(0xBB, (uint16_t)(far - start.y), far, 0xC3, start, want));
        want.a = want.x = want.sp = 0x00;
        want.p = 0x67;
        CHECK(check_read(0xBB, (uint16_t)(far - start.y), far, 0x22, start, want));
    }
    return true;
}

/*
 * One SHX, SHY, AHX or TAS: the whole bus trace and the registers. With hold, RDY is low for one
 * extra tick of the read before the write, so the write is one cycle later and its value is not
 * masked.
 */
static bool check_masked_run(uint8_t opcode, uint16_t base, uint8_t index, uint8_t a, uint8_t x,
                             uint8_t y, uint16_t address, uint8_t stored, bool hold) {
    const m6502_opcode_info_t* info = m6502_get_opcode_info(opcode);
    const bool indirect = info->mode == M6502_ADDRESSING_INDIRECT_INDEXED;
    const uint16_t effective = (uint16_t)(base + index);
    const uint16_t provisional = (uint16_t)((base & 0xFF00U) | (effective & 0x00FFU));
    m6502_registers_t start = { .a = a, .x = x, .y = y, .sp = 0x44, .p = 0xE7, .pc = 0x8000 };
    static m6502_test_bus_t spy;
    static m6502_test_bus_event_t trace[8];
    uint16_t reads[5] = { 0x8000, 0x8001, 0x8002 };
    const size_t count = indirect ? 5 : 4; /* reads before the write */
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_step_result_t step;
    size_t i;

    CHECK(m6502_test_bus_init(&spy, trace, 8));
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[0x8000] = opcode;
    if (indirect) {
        spy.memory[0x8001] = 0x40;
        spy.memory[0x0040] = (uint8_t)base;
        spy.memory[0x0041] = (uint8_t)(base >> 8);
        reads[2] = 0x0040;
        reads[3] = 0x0041;
    } else {
        spy.memory[0x8001] = (uint8_t)base;
        spy.memory[0x8002] = (uint8_t)(base >> 8);
    }
    reads[count - 1] = provisional;
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs = start;
    if (hold) {
        m6502_tick_result_t result;

        for (i = 0; i < count - 1; ++i) {
            CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
        }
        CHECK(m6502_set_rdy_line(&cpu, false) == M6502_OK);
        CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
        CHECK(m6502_set_rdy_line(&cpu, true) == M6502_OK);
        CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK && step.cycles == 2);
    } else {
        CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK && step.cycles == count + 1);
    }
    CHECK(spy.trace_count == count + 1 + (hold ? 1U : 0U) && !spy.overflow);
    for (i = 0; i < count; ++i) {
        CHECK(trace[i].addr == reads[i] && trace[i].rw == M6502_BUS_READ);
    }
    CHECK(trace[count - 1].access == M6502_ACCESS_DUMMY);
    if (hold) {
        /* The read repeated after the hold is already at the address the write goes to. */
        CHECK(trace[count].rw == M6502_BUS_READ && trace[count].access == M6502_ACCESS_DUMMY);
        CHECK(trace[count].addr == address);
    }
    CHECK(trace[spy.trace_count - 1].addr == address && trace[spy.trace_count - 1].data == stored);
    CHECK(trace[spy.trace_count - 1].rw == M6502_BUS_WRITE &&
          trace[spy.trace_count - 1].access == M6502_ACCESS_DATA);
    CHECK(cpu.regs.a == a && cpu.regs.x == x && cpu.regs.y == y && cpu.regs.p == start.p);
    CHECK(cpu.regs.sp == (info->op == M6502_OP_TAS ? (uint8_t)(a & x) : start.sp));
    return true;
}

static bool check_masked(uint8_t opcode, uint16_t base, uint8_t index, uint8_t a, uint8_t x,
                         uint8_t y, uint16_t address, uint8_t stored) {
    return check_masked_run(opcode, base, index, a, x, y, address, stored, false);
}

/* RDY held on the read before the write: the value goes out whole, and the address is as before. */
bool test_masked_stores_after_an_rdy_stall(void) {
    CHECK(check_masked_run(0x9E, 0x1210, 0x05, 0x00, 0xF5, 0x05, 0x1215, 0xF5, true)); /* SHX */
    CHECK(check_masked_run(0x9C, 0x1210, 0x05, 0x00, 0x05, 0x37, 0x1215, 0x37, true)); /* SHY */
    CHECK(check_masked_run(0x9F, 0x1210, 0x05, 0x57, 0xF5, 0x05, 0x1215, 0x55, true)); /* AHX */
    CHECK(check_masked_run(0x93, 0x1210, 0x05, 0x57, 0xF5, 0x05, 0x1215, 0x55, true)); /* (zp),Y */
    CHECK(check_masked_run(0x9B, 0x1210, 0x05, 0x57, 0xF5, 0x05, 0x1215, 0x55, true)); /* TAS */
    /* Across a page, the masked value still replaces the address's high byte. */
    CHECK(check_masked_run(0x9E, 0x12F0, 0x20, 0x00, 0xF5, 0x20, 0x1110, 0xF5, true));
    CHECK(check_masked_run(0x93, 0x12F0, 0x20, 0x57, 0xF5, 0x20, 0x1110, 0x55, true));
    return true;
}

bool test_masked_stores(void) {
    /* Inside a page: the value is the register AND the base's high byte plus one. */
    CHECK(check_masked(0x9E, 0x1210, 0x05, 0x00, 0xF5, 0x05, 0x1215, 0x11)); /* SHX abs,Y */
    CHECK(check_masked(0x9C, 0x1210, 0x05, 0x00, 0x05, 0x37, 0x1215, 0x13)); /* SHY abs,X */
    CHECK(check_masked(0x9F, 0x1210, 0x05, 0x57, 0xF5, 0x05, 0x1215, 0x11)); /* AHX abs,Y */
    CHECK(check_masked(0x93, 0x1210, 0x05, 0x57, 0xF5, 0x05, 0x1215, 0x11)); /* AHX (zp),Y */
    CHECK(check_masked(0x9B, 0x1210, 0x05, 0x57, 0xF5, 0x05, 0x1215, 0x11)); /* TAS abs,Y */
    /* Across a page: the value also becomes the address's high byte. */
    CHECK(check_masked(0x9E, 0x12F0, 0x20, 0x00, 0xF5, 0x20, 0x1110, 0x11));
    CHECK(check_masked(0x9C, 0x12F0, 0x20, 0x00, 0x20, 0x25, 0x0110, 0x01));
    CHECK(check_masked(0x9F, 0x12F0, 0x20, 0x57, 0xF5, 0x20, 0x1110, 0x11));
    CHECK(check_masked(0x93, 0x12F0, 0x20, 0x57, 0xF5, 0x20, 0x1110, 0x11));
    CHECK(check_masked(0x9B, 0x12F0, 0x20, 0x57, 0xF5, 0x20, 0x1110, 0x11));
    /* A high byte of $FF leaves a mask of zero. */
    CHECK(check_masked(0x9E, 0xFF10, 0x05, 0x00, 0xFF, 0x05, 0xFF15, 0x00));
    return true;
}

/* The twelve JAM bytes: the locked reads, what cannot end them, and reset, which can. */
bool test_jam(void) {
    static const uint16_t reads[] = { 0x8001, 0xFFFF, 0xFFFE, 0xFFFE, 0xFFFF, 0xFFFF, 0xFFFF };
    unsigned count = 0;
    unsigned opcode;

    for (opcode = 0; opcode <= 0xFF; ++opcode) {
        static m6502_test_bus_t spy;
        static m6502_test_bus_event_t trace[32];
        m6502_bus_t bus;
        m6502_t cpu;
        m6502_registers_t locked;
        m6502_step_result_t step;
        m6502_tick_result_t result;
        uint64_t cycles = 0;
        bool jammed = false;
        size_t i;

        if (m6502_get_opcode_info((uint8_t)opcode)->op != M6502_OP_KIL) {
            continue;
        }
        ++count;
        CHECK(m6502_test_bus_init(&spy, trace, 32));
        bus = m6502_test_bus_callbacks(&spy);
        spy.memory[0x8000] = (uint8_t)opcode;
        spy.memory[0x9000] = 0xEA;
        spy.memory[0xFFFD] = 0x90;
        CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
        cpu.regs = immediate_start(0x20); /* I clear, so that IRQ would otherwise be taken */

        /* The fetch already reports the jam. */
        CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK);
        CHECK(step.cycles == 1 && step.outcome == M6502_STEP_JAMMED);
        CHECK(m6502_is_jammed(&cpu, &jammed) == M6502_OK && jammed);
        locked = cpu.regs;
        CHECK(locked.pc == 0x8001);
        CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK);
        CHECK(step.cycles == 0 && step.outcome == M6502_STEP_JAMMED && spy.trace_count == 1);

        CHECK(m6502_set_irq_line(&cpu, true) == M6502_OK);
        CHECK(m6502_set_nmi_line(&cpu, true) == M6502_OK);
        /* RDY holds the third read once, which repeats it. */
        for (i = 0; i < sizeof reads / sizeof reads[0]; ++i) {
            const int times = i == 2 ? 2 : 1;
            int time;

            for (time = 0; time < times; ++time) {
                CHECK(m6502_set_rdy_line(&cpu, time + 1 == times) == M6502_OK);
                CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
                CHECK(result == M6502_TICK_JAMMED);
                CHECK(trace[spy.trace_count - 1].addr == reads[i]);
                CHECK(trace[spy.trace_count - 1].access == M6502_ACCESS_JAM);
                CHECK(trace[spy.trace_count - 1].rw == M6502_BUS_READ);
                CHECK(!trace[spy.trace_count - 1].sync);
            }
        }
        CHECK(spy.trace_count == 9 && memcmp(&cpu.regs, &locked, sizeof locked) == 0);
        CHECK(m6502_run(&cpu, 5, &cycles) == M6502_OK && cycles == 5 && spy.trace_count == 14);

        /* Reset frees the CPU, and the NMI latched meanwhile is gone. */
        CHECK(m6502_set_irq_line(&cpu, false) == M6502_OK);
        CHECK(m6502_reset(&cpu) == M6502_OK);
        CHECK(m6502_is_jammed(&cpu, &jammed) == M6502_OK && !jammed);
        CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK && step.cycles == 7);
        CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK && step.cycles == 2);
        CHECK(step.outcome == M6502_STEP_INSTRUCTION_COMPLETE && cpu.regs.pc == 0x9001);
    }
    CHECK(count == 12);
    return true;
}

/*
 * RES can arrive in any cycle. Whatever the CPU was doing, it must then run like a freshly
 * initialized one with the same registers and memory. Case 1 also has IRQ and NMI arriving, so that
 * reset can cut an interrupt entry short, and it resets into a BRK, which must not be taken for the
 * rest of that entry. Case 2 has RDY holding the last cycle before reset.
 */
bool test_reset_at_every_cycle(void) {
    unsigned opcode, mode, cut, i;

    for (opcode = 0; opcode <= 0xFF; ++opcode) {
        for (mode = 0; mode < 3; ++mode) {
            for (cut = 1; cut <= 16; ++cut) {
                static m6502_test_bus_t old_spy, new_spy;
                static m6502_test_bus_event_t old_trace[64], new_trace[64];
                m6502_bus_t old_bus, new_bus;
                m6502_t old, fresh;
                m6502_tick_result_t old_result, new_result;

                CHECK(m6502_test_bus_init(&old_spy, old_trace, 64));
                CHECK(m6502_test_bus_init(&new_spy, new_trace, 64));
                old_bus = m6502_test_bus_callbacks(&old_spy);
                new_bus = m6502_test_bus_callbacks(&new_spy);
                for (i = 0; i < M6502_TEST_BUS_MEMORY_SIZE; ++i) {
                    old_spy.memory[i] = (uint8_t)(i * 37U + (i >> 8));
                }
                old_spy.memory[0x8000] = (uint8_t)opcode;
                old_spy.memory[0xFFFC] = 0x00;
                old_spy.memory[0xFFFD] = 0x80;
                CHECK(m6502_init(&old, &old_bus, NULL) == M6502_OK);
                old.regs = immediate_start(0x20);
                old.regs.x = 0xF0; /* for indexed addresses that cross a page */
                old.regs.y = 0xF0;

                for (i = 0; i < cut; ++i) {
                    if (mode == 1 && i == 1) {
                        CHECK(m6502_set_irq_line(&old, true) == M6502_OK);
                        CHECK(m6502_set_nmi_line(&old, true) == M6502_OK);
                    }
                    CHECK(m6502_set_rdy_line(&old, mode != 2 || i + 1 != cut) == M6502_OK);
                    CHECK(m6502_tick(&old, NULL, &old_result) == M6502_OK);
                }
                CHECK(m6502_set_irq_line(&old, false) == M6502_OK);
                CHECK(m6502_set_nmi_line(&old, false) == M6502_OK);
                CHECK(m6502_set_rdy_line(&old, true) == M6502_OK);

                if (mode == 1) {
                    old_spy.memory[0xFFFD] = 0x90;
                    old_spy.memory[0x9000] = 0x00;
                }
                memcpy(new_spy.memory, old_spy.memory, sizeof new_spy.memory);
                CHECK(m6502_init(&fresh, &new_bus, NULL) == M6502_OK);
                fresh.regs = old.regs;
                old_spy.trace_count = 0;
                old_spy.cycles = 0;
                CHECK(m6502_reset(&old) == M6502_OK);
                CHECK(m6502_reset(&fresh) == M6502_OK);
                for (i = 0; i < 24; ++i) {
                    CHECK(m6502_tick(&old, NULL, &old_result) == M6502_OK);
                    CHECK(m6502_tick(&fresh, NULL, &new_result) == M6502_OK);
                    CHECK(old_result == new_result);
                }
                CHECK(same_trace(&old_spy, &new_spy));
                CHECK(memcmp(&old.regs, &fresh.regs, sizeof old.regs) == 0);
            }
        }
    }
    return true;
}

bool test_accumulator_modify(void) {
    size_t i;

    for (i = 0; i < sizeof modify_cases / sizeof modify_cases[0]; ++i) {
        const m6502_operation_t op = modify_cases[i].op;
        m6502_registers_t start = immediate_start(modify_cases[i].p_before);
        m6502_test_bus_t spy;
        m6502_test_bus_event_t trace[2];
        m6502_bus_t bus;
        m6502_t cpu;
        m6502_step_result_t step;
        uint8_t opcode;

        if (op == M6502_OP_INC || op == M6502_OP_DEC) {
            continue;
        }
        opcode = op == M6502_OP_ASL   ? UINT8_C(0x0A)
                 : op == M6502_OP_ROL ? UINT8_C(0x2A)
                 : op == M6502_OP_LSR ? UINT8_C(0x4A)
                                      : UINT8_C(0x6A);
        CHECK(m6502_test_bus_init(&spy, trace, 2));
        bus = m6502_test_bus_callbacks(&spy);
        spy.memory[UINT16_C(0x8000)] = opcode;
        CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
        start.a = modify_cases[i].old;
        cpu.regs = start;

        CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK && step.cycles == 2);
        CHECK(spy.trace_count == 2 && !spy.overflow);
        CHECK(trace[1].addr == UINT16_C(0x8001) && trace[1].access == M6502_ACCESS_DUMMY);
        CHECK(trace[1].rw == M6502_BUS_READ);
        CHECK(cpu.regs.a == modify_cases[i].result && cpu.regs.p == modify_cases[i].p_after);
        CHECK(cpu.regs.x == start.x && cpu.regs.y == start.y && cpu.regs.sp == start.sp);
        CHECK(cpu.regs.pc == UINT16_C(0x8001));
    }
    return true;
}

/* ASL $12F0,X: RDY holds each of the reads and neither of the writes. */
bool test_rdy_holds_reads_but_not_writes(void) {
    const uint16_t reads[] = { UINT16_C(0x8001), UINT16_C(0x8002), UINT16_C(0x1212),
                               UINT16_C(0x1312) };
    m6502_test_bus_t spy;
    m6502_test_bus_event_t trace[11];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_cycle_info_t cycle;
    m6502_tick_result_t result;
    size_t i;

    CHECK(m6502_test_bus_init(&spy, trace, 11));
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[UINT16_C(0x8000)] = UINT8_C(0x1E);
    spy.memory[UINT16_C(0x8001)] = UINT8_C(0xF0);
    spy.memory[UINT16_C(0x8002)] = UINT8_C(0x12);
    spy.memory[UINT16_C(0x1312)] = UINT8_C(0x41);
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs.pc = UINT16_C(0x8000);
    cpu.regs.x = UINT8_C(0x22);
    CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);

    for (i = 0; i < 4; ++i) {
        CHECK(m6502_set_rdy_line(&cpu, false) == M6502_OK);
        CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
        CHECK(cycle.held && cycle.addr == reads[i] && result == M6502_TICK_PROGRESS);
        CHECK(m6502_set_rdy_line(&cpu, true) == M6502_OK);
        CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
        /* The held read at $1212 is one page short, so it is repeated at $1312. */
        CHECK(!cycle.held && cycle.addr == reads[i == 2 ? 3 : i] && cycle.rw == M6502_BUS_READ);
    }
    CHECK(m6502_set_rdy_line(&cpu, false) == M6502_OK);
    CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
    CHECK(!cycle.held && cycle.rw == M6502_BUS_WRITE && cycle.data == UINT8_C(0x41));
    CHECK(result == M6502_TICK_PROGRESS);
    CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
    CHECK(!cycle.held && cycle.rw == M6502_BUS_WRITE && cycle.data == UINT8_C(0x82));
    CHECK(result == M6502_TICK_INSTRUCTION_COMPLETE);
    CHECK(spy.memory[UINT16_C(0x1312)] == UINT8_C(0x82));
    CHECK(spy.trace_count == 11 && !spy.overflow);
    return true;
}

bool test_implied_instructions(void) {
    /*
     * Registers before and after. N and Z start opposite to the result where an instruction sets
     * them, and the flag instructions start with every other flag set.
     */
    const struct {
        uint8_t opcode;
        uint8_t a, x, y, sp, p;
        uint8_t a_after, x_after, y_after, sp_after, p_after;
    } cases[] = {
        /* TAX, TAY, TXA, TYA */
        { 0xAA, 0x80, 0x22, 0x33, 0x44, 0x26, 0x80, 0x80, 0x33, 0x44, 0xA4 },
        { 0xA8, 0x00, 0x22, 0x33, 0x44, 0xA4, 0x00, 0x22, 0x00, 0x44, 0x26 },
        { 0x8A, 0x55, 0x00, 0x33, 0x44, 0xA4, 0x00, 0x00, 0x33, 0x44, 0x26 },
        { 0x98, 0x55, 0x22, 0x80, 0x44, 0x26, 0x80, 0x22, 0x80, 0x44, 0xA4 },
        /* TSX sets N and Z; TXS does not */
        { 0xBA, 0x55, 0x22, 0x33, 0x80, 0x26, 0x55, 0x80, 0x33, 0x80, 0xA4 },
        { 0x9A, 0x55, 0x00, 0x33, 0x44, 0xA4, 0x55, 0x00, 0x33, 0x00, 0xA4 },
        /* INX, INY, DEX, DEY, with wraps; C stays set */
        { 0xE8, 0x55, 0xFF, 0x33, 0x44, 0xA5, 0x55, 0x00, 0x33, 0x44, 0x27 },
        { 0xC8, 0x55, 0x22, 0x7F, 0x44, 0x27, 0x55, 0x22, 0x80, 0x44, 0xA5 },
        { 0xCA, 0x55, 0x00, 0x33, 0x44, 0x27, 0x55, 0xFF, 0x33, 0x44, 0xA5 },
        { 0x88, 0x55, 0x22, 0x01, 0x44, 0xA5, 0x55, 0x22, 0x00, 0x44, 0x27 },
        /* CLC, SEC, CLI, SEI, CLD, SED, CLV */
        { 0x18, 0x55, 0x22, 0x33, 0x44, 0xEF, 0x55, 0x22, 0x33, 0x44, 0xEE },
        { 0x38, 0x55, 0x22, 0x33, 0x44, 0xEE, 0x55, 0x22, 0x33, 0x44, 0xEF },
        { 0x58, 0x55, 0x22, 0x33, 0x44, 0xEF, 0x55, 0x22, 0x33, 0x44, 0xEB },
        { 0x78, 0x55, 0x22, 0x33, 0x44, 0xEB, 0x55, 0x22, 0x33, 0x44, 0xEF },
        { 0xD8, 0x55, 0x22, 0x33, 0x44, 0xEF, 0x55, 0x22, 0x33, 0x44, 0xE7 },
        { 0xF8, 0x55, 0x22, 0x33, 0x44, 0xE7, 0x55, 0x22, 0x33, 0x44, 0xEF },
        { 0xB8, 0x55, 0x22, 0x33, 0x44, 0xEF, 0x55, 0x22, 0x33, 0x44, 0xAF },
        /* NOP */
        { 0xEA, 0x55, 0x22, 0x33, 0x44, 0xEF, 0x55, 0x22, 0x33, 0x44, 0xEF },
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        m6502_test_bus_t spy;
        m6502_test_bus_event_t trace[2];
        m6502_bus_t bus;
        m6502_t cpu;
        m6502_step_result_t step;

        CHECK(m6502_test_bus_init(&spy, trace, 2));
        bus = m6502_test_bus_callbacks(&spy);
        spy.memory[UINT16_C(0x8000)] = cases[i].opcode;
        CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
        cpu.regs = immediate_start(cases[i].p);
        cpu.regs.a = cases[i].a;
        cpu.regs.x = cases[i].x;
        cpu.regs.y = cases[i].y;
        cpu.regs.sp = cases[i].sp;

        CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK && step.cycles == 2);
        CHECK(spy.trace_count == 2 && !spy.overflow);
        CHECK(trace[0].access == M6502_ACCESS_OPCODE_FETCH && trace[0].sync);
        CHECK(trace[1].addr == UINT16_C(0x8001) && trace[1].access == M6502_ACCESS_DUMMY);
        CHECK(trace[1].rw == M6502_BUS_READ && !trace[1].sync);
        CHECK(cpu.regs.a == cases[i].a_after && cpu.regs.x == cases[i].x_after);
        CHECK(cpu.regs.y == cases[i].y_after && cpu.regs.sp == cases[i].sp_after);
        CHECK(cpu.regs.p == cases[i].p_after && cpu.regs.pc == UINT16_C(0x8001));
    }
    return true;
}
