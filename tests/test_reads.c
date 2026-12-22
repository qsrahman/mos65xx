/* Loads, logic, compares, BIT and branches, with RDY holding their reads. */
#include <m6502.h>
#include <stdio.h>
#include <string.h>

#include "test_bus.h"
#include "test_common.h"

bool test_immediate_loads(void) {
    /* Each value starts from the opposite N and Z so that both are seen to change. */
    const struct {
        uint8_t value, p_before, p_after;
    } cases[] = {
        { UINT8_C(0x00), UINT8_C(0xED), UINT8_C(0x6F) },
        { UINT8_C(0x80), UINT8_C(0x6F), UINT8_C(0xED) },
        { UINT8_C(0x01), UINT8_C(0xEF), UINT8_C(0x6D) },
        { UINT8_C(0xFF), UINT8_C(0x24), UINT8_C(0xA4) },
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        const m6502_registers_t start = immediate_start(cases[i].p_before);
        m6502_registers_t want = start;

        want.p = cases[i].p_after;
        want.a = cases[i].value;
        CHECK(check_immediate(UINT8_C(0xA9), cases[i].value, start, want));
        want.a = start.a;
        want.x = cases[i].value;
        CHECK(check_immediate(UINT8_C(0xA2), cases[i].value, start, want));
        want.x = start.x;
        want.y = cases[i].value;
        CHECK(check_immediate(UINT8_C(0xA0), cases[i].value, start, want));
    }
    return true;
}

bool test_rdy_holds_the_operand_fetch(void) {
    m6502_test_bus_t spy;
    m6502_test_bus_event_t trace[3];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_cycle_info_t cycle;
    m6502_tick_result_t result;

    CHECK(m6502_test_bus_init(&spy, trace, 3));
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[UINT16_C(0x8000)] = UINT8_C(0xA9);
    spy.memory[UINT16_C(0x8001)] = UINT8_C(0x80);
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs.pc = UINT16_C(0x8000);
    CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);

    CHECK(m6502_set_rdy_line(&cpu, false) == M6502_OK);
    CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
    CHECK(cycle.held && cycle.addr == UINT16_C(0x8001) && result == M6502_TICK_PROGRESS);
    CHECK(cpu.regs.a == 0 && cpu.regs.p == UINT8_C(0x24) && cpu.regs.pc == UINT16_C(0x8001));

    CHECK(m6502_set_rdy_line(&cpu, true) == M6502_OK);
    CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
    CHECK(!cycle.held && cycle.addr == UINT16_C(0x8001));
    CHECK(result == M6502_TICK_INSTRUCTION_COMPLETE);
    CHECK(cpu.regs.a == UINT8_C(0x80) && cpu.regs.pc == UINT16_C(0x8002));
    CHECK(spy.trace_count == 3 && !spy.overflow);
    return true;
}

bool test_memory_loads(void) {
    /* N and Z start opposite to the result. The absolute bytes differ, to catch a swap. */
    const struct {
        uint16_t addr;
        uint8_t value, p_before, p_after;
    } cases[] = {
        { UINT16_C(0x0000), UINT8_C(0x00), UINT8_C(0xED), UINT8_C(0x6F) },
        { UINT16_C(0x0080), UINT8_C(0x80), UINT8_C(0x6F), UINT8_C(0xED) },
        { UINT16_C(0x00FF), UINT8_C(0x01), UINT8_C(0xEF), UINT8_C(0x6D) },
        { UINT16_C(0x0012), UINT8_C(0x00), UINT8_C(0xED), UINT8_C(0x6F) },
        { UINT16_C(0x1234), UINT8_C(0x80), UINT8_C(0x6F), UINT8_C(0xED) },
        { UINT16_C(0xFFFF), UINT8_C(0x01), UINT8_C(0xEF), UINT8_C(0x6D) },
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        /* The first three addresses are in page zero and use the zero-page opcodes. */
        const bool zeropage = i < 3;
        const m6502_registers_t start = immediate_start(cases[i].p_before);
        m6502_registers_t want = start;

        want.p = cases[i].p_after;
        want.a = cases[i].value;
        CHECK(check_memory_read(zeropage ? UINT8_C(0xA5) : UINT8_C(0xAD), cases[i].addr,
                                cases[i].value, start, want));
        want.a = start.a;
        want.x = cases[i].value;
        CHECK(check_memory_read(zeropage ? UINT8_C(0xA6) : UINT8_C(0xAE), cases[i].addr,
                                cases[i].value, start, want));
        want.x = start.x;
        want.y = cases[i].value;
        CHECK(check_memory_read(zeropage ? UINT8_C(0xA4) : UINT8_C(0xAC), cases[i].addr,
                                cases[i].value, start, want));
    }
    return true;
}

bool test_indexed_loads(void) {
    /* immediate_start has X = $22 and Y = $33. Each form runs with and without a wrap or cross. */
    const struct {
        uint8_t opcode;
        uint16_t base, effective;
        uint8_t value, p_before, p_after;
    } cases[] = {
        { UINT8_C(0xB5), UINT16_C(0x0010), UINT16_C(0x0032), UINT8_C(0x80), UINT8_C(0x6F),
          UINT8_C(0xED) },
        { UINT8_C(0xB5), UINT16_C(0x00F0), UINT16_C(0x0012), UINT8_C(0x00), UINT8_C(0xED),
          UINT8_C(0x6F) },
        { UINT8_C(0xB5), UINT16_C(0x00FF), UINT16_C(0x0021), UINT8_C(0x01), UINT8_C(0xEF),
          UINT8_C(0x6D) },
        { UINT8_C(0xB6), UINT16_C(0x0010), UINT16_C(0x0043), UINT8_C(0x80), UINT8_C(0x6F),
          UINT8_C(0xED) },
        { UINT8_C(0xB6), UINT16_C(0x00F0), UINT16_C(0x0023), UINT8_C(0x00), UINT8_C(0xED),
          UINT8_C(0x6F) },
        { UINT8_C(0xB4), UINT16_C(0x0010), UINT16_C(0x0032), UINT8_C(0x80), UINT8_C(0x6F),
          UINT8_C(0xED) },
        { UINT8_C(0xB4), UINT16_C(0x00F0), UINT16_C(0x0012), UINT8_C(0x00), UINT8_C(0xED),
          UINT8_C(0x6F) },
        { UINT8_C(0xBD), UINT16_C(0x1210), UINT16_C(0x1232), UINT8_C(0x80), UINT8_C(0x6F),
          UINT8_C(0xED) },
        { UINT8_C(0xBD), UINT16_C(0x12DD), UINT16_C(0x12FF), UINT8_C(0x00), UINT8_C(0xED),
          UINT8_C(0x6F) },
        { UINT8_C(0xBD), UINT16_C(0x12DE), UINT16_C(0x1300), UINT8_C(0x01), UINT8_C(0xEF),
          UINT8_C(0x6D) },
        { UINT8_C(0xBD), UINT16_C(0x12F0), UINT16_C(0x1312), UINT8_C(0x80), UINT8_C(0x6F),
          UINT8_C(0xED) },
        { UINT8_C(0xBD), UINT16_C(0xFFF0), UINT16_C(0x0012), UINT8_C(0x00), UINT8_C(0xED),
          UINT8_C(0x6F) },
        { UINT8_C(0xB9), UINT16_C(0x1210), UINT16_C(0x1243), UINT8_C(0x80), UINT8_C(0x6F),
          UINT8_C(0xED) },
        { UINT8_C(0xB9), UINT16_C(0x12F0), UINT16_C(0x1323), UINT8_C(0x00), UINT8_C(0xED),
          UINT8_C(0x6F) },
        { UINT8_C(0xBE), UINT16_C(0x1210), UINT16_C(0x1243), UINT8_C(0x01), UINT8_C(0xEF),
          UINT8_C(0x6D) },
        { UINT8_C(0xBE), UINT16_C(0x12F0), UINT16_C(0x1323), UINT8_C(0x80), UINT8_C(0x6F),
          UINT8_C(0xED) },
        { UINT8_C(0xBC), UINT16_C(0x1210), UINT16_C(0x1232), UINT8_C(0x00), UINT8_C(0xED),
          UINT8_C(0x6F) },
        { UINT8_C(0xBC), UINT16_C(0x12F0), UINT16_C(0x1312), UINT8_C(0x01), UINT8_C(0xEF),
          UINT8_C(0x6D) },
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        const m6502_operation_t op = m6502_get_opcode_info(cases[i].opcode)->op;
        const m6502_registers_t start = immediate_start(cases[i].p_before);
        m6502_registers_t want = start;

        want.p = cases[i].p_after;
        if (op == M6502_OP_LDA) {
            want.a = cases[i].value;
        } else if (op == M6502_OP_LDX) {
            want.x = cases[i].value;
        } else {
            want.y = cases[i].value;
        }
        CHECK(check_read(cases[i].opcode, cases[i].base, cases[i].effective, cases[i].value, start,
                         want));
    }
    return true;
}

/*
 * Audit of every documented indexed read, taken from the opcode table: each runs on both sides of
 * its boundary, with its full trace (so no dummy read is missing or extra) and its result.
 */
bool test_indexed_reads_at_page_boundaries(void) {
    /* What each operation leaves after reading $C3 from A=$55 X=$22 Y=$33 P=$24. */
    const struct {
        m6502_operation_t op;
        uint8_t a, x, y, p;
    } outcomes[] = {
        { M6502_OP_LDA, 0xC3, 0x22, 0x33, 0xA4 }, { M6502_OP_LDX, 0x55, 0xC3, 0x33, 0xA4 },
        { M6502_OP_LDY, 0x55, 0x22, 0xC3, 0xA4 }, { M6502_OP_AND, 0x41, 0x22, 0x33, 0x24 },
        { M6502_OP_ORA, 0xD7, 0x22, 0x33, 0xA4 }, { M6502_OP_EOR, 0x96, 0x22, 0x33, 0xA4 },
        { M6502_OP_CMP, 0x55, 0x22, 0x33, 0xA4 }, { M6502_OP_LAX, 0xC3, 0xC3, 0x33, 0xA4 },
        { M6502_OP_NOP, 0x55, 0x22, 0x33, 0x24 },
    };
    const uint8_t value = UINT8_C(0xC3);
    const m6502_registers_t start = immediate_start(UINT8_C(0x24));
    unsigned count = 0;
    unsigned opcode;

    for (opcode = 0; opcode <= 0xFF; ++opcode) {
        const m6502_opcode_info_t* info = m6502_get_opcode_info((uint8_t)opcode);
        const uint8_t op8 = (uint8_t)opcode;
        m6502_registers_t want = start;
        unsigned side;
        size_t i;

        for (i = 0; i < sizeof outcomes / sizeof outcomes[0]; ++i) {
            if (info->op == outcomes[i].op) {
                break;
            }
        }
        if (i == sizeof outcomes / sizeof outcomes[0]) {
            continue;
        }
        want.a = outcomes[i].a;
        want.x = outcomes[i].x;
        want.y = outcomes[i].y;
        want.p = outcomes[i].p;

        /* side 0 stays just inside the boundary, side 1 steps over it. */
        for (side = 0; side < 2; ++side) {
            /* The last address of page $12 or the first of page $13. */
            const uint16_t far = (uint16_t)(0x12FFU + side);
            /* The last address of page zero, or the first after it wraps. */
            const uint8_t near = (uint8_t)(0xFFU + side);

            switch (info->mode) {
                case M6502_ADDRESSING_ZERO_PAGE_X:
                    CHECK(check_read(op8, (uint8_t)(near - start.x), near, value, start, want));
                    break;
                case M6502_ADDRESSING_ZERO_PAGE_Y:
                    CHECK(check_read(op8, (uint8_t)(near - start.y), near, value, start, want));
                    break;
                case M6502_ADDRESSING_ABSOLUTE_X:
                    CHECK(check_read(op8, (uint16_t)(far - start.x), far, value, start, want));
                    break;
                case M6502_ADDRESSING_ABSOLUTE_Y:
                    CHECK(check_read(op8, (uint16_t)(far - start.y), far, value, start, want));
                    break;
                case M6502_ADDRESSING_INDEXED_INDIRECT:
                    CHECK(check_indirect_read(op8, (uint8_t)(near - start.x), UINT16_C(0x1234),
                                              value, start, want));
                    break;
                case M6502_ADDRESSING_INDIRECT_INDEXED:
                    CHECK(check_indirect_read(op8, UINT8_C(0x10), (uint16_t)(far - start.y), value,
                                              start, want));
                    break;
                default:
                    continue;
            }
            count += side;
        }
    }
    CHECK(count == 45);
    return true;
}

bool test_indirect_lda(void) {
    /* immediate_start has X = $22 and Y = $33. */
    const struct {
        uint8_t opcode, operand;
        uint16_t pointer;
        uint8_t value, p_before, p_after;
    } cases[] = {
        /* (zp,X): no wrap, the pointer address wraps, and the pointer straddles $FF/$00. */
        { UINT8_C(0xA1), UINT8_C(0x10), UINT16_C(0x1234), UINT8_C(0x80), UINT8_C(0x6F),
          UINT8_C(0xED) },
        { UINT8_C(0xA1), UINT8_C(0xF0), UINT16_C(0x1234), UINT8_C(0x00), UINT8_C(0xED),
          UINT8_C(0x6F) },
        { UINT8_C(0xA1), UINT8_C(0xDD), UINT16_C(0x1234), UINT8_C(0x01), UINT8_C(0xEF),
          UINT8_C(0x6D) },
        /* (zp),Y: same page, crossing, wrap past $FFFF, and a pointer straddling $FF/$00. */
        { UINT8_C(0xB1), UINT8_C(0x10), UINT16_C(0x1210), UINT8_C(0x80), UINT8_C(0x6F),
          UINT8_C(0xED) },
        { UINT8_C(0xB1), UINT8_C(0x10), UINT16_C(0x12F0), UINT8_C(0x00), UINT8_C(0xED),
          UINT8_C(0x6F) },
        { UINT8_C(0xB1), UINT8_C(0x10), UINT16_C(0xFFF0), UINT8_C(0x01), UINT8_C(0xEF),
          UINT8_C(0x6D) },
        { UINT8_C(0xB1), UINT8_C(0xFF), UINT16_C(0x12F0), UINT8_C(0x80), UINT8_C(0x6F),
          UINT8_C(0xED) },
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        const m6502_registers_t start = immediate_start(cases[i].p_before);
        m6502_registers_t want = start;

        want.a = cases[i].value;
        want.p = cases[i].p_after;
        CHECK(check_indirect_read(cases[i].opcode, cases[i].operand, cases[i].pointer,
                                  cases[i].value, start, want));
    }
    return true;
}

bool test_logic(void) {
    /* As for the loads, N and Z start opposite to what the result must leave. */
    const struct {
        uint8_t opcode, a, operand, result, p_before, p_after;
    } cases[] = {
        { UINT8_C(0x29), UINT8_C(0xF0), UINT8_C(0x0F), UINT8_C(0x00), UINT8_C(0xED),
          UINT8_C(0x6F) },
        { UINT8_C(0x29), UINT8_C(0xC3), UINT8_C(0xA5), UINT8_C(0x81), UINT8_C(0x6F),
          UINT8_C(0xED) },
        { UINT8_C(0x09), UINT8_C(0x00), UINT8_C(0x00), UINT8_C(0x00), UINT8_C(0xED),
          UINT8_C(0x6F) },
        { UINT8_C(0x09), UINT8_C(0x41), UINT8_C(0x82), UINT8_C(0xC3), UINT8_C(0x6F),
          UINT8_C(0xED) },
        { UINT8_C(0x49), UINT8_C(0x5A), UINT8_C(0x5A), UINT8_C(0x00), UINT8_C(0xED),
          UINT8_C(0x6F) },
        { UINT8_C(0x49), UINT8_C(0xFF), UINT8_C(0xF0), UINT8_C(0x0F), UINT8_C(0xEF),
          UINT8_C(0x6D) },
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        m6502_registers_t start = immediate_start(cases[i].p_before);
        m6502_registers_t want;

        start.a = cases[i].a;
        want = start;
        want.a = cases[i].result;
        want.p = cases[i].p_after;
        CHECK(check_immediate(cases[i].opcode, cases[i].operand, start, want));
        /* In this opcode group zero page is 4 below the immediate opcode and absolute 4 above. */
        CHECK(check_memory_read((uint8_t)(cases[i].opcode - 4), UINT16_C(0x0010), cases[i].operand,
                                start, want));
        CHECK(check_memory_read((uint8_t)(cases[i].opcode + 4), UINT16_C(0x1234), cases[i].operand,
                                start, want));
        /* Zero page,X is 12 above immediate; $F0 + $22 wraps to $12. */
        CHECK(check_read((uint8_t)(cases[i].opcode + 12), UINT16_C(0x00F0), UINT16_C(0x0012),
                         cases[i].operand, start, want));
        CHECK(check_absolute_indexed(cases[i].opcode, cases[i].operand, start, want));
        CHECK(check_indirect(cases[i].opcode, cases[i].operand, start, want));
    }
    return true;
}

bool test_compares(void) {
    /* C, N and Z start opposite to the result; D and V stay set to show they play no part. */
    const struct {
        uint8_t reg, operand, p_before, p_after;
    } cases[] = {
        { UINT8_C(0x42), UINT8_C(0x42), UINT8_C(0xEC), UINT8_C(0x6F) }, /* equal */
        { UINT8_C(0x80), UINT8_C(0x01), UINT8_C(0xEE), UINT8_C(0x6D) }, /* greater */
        { UINT8_C(0x01), UINT8_C(0x02), UINT8_C(0x6F), UINT8_C(0xEC) }, /* less */
        { UINT8_C(0x00), UINT8_C(0xFF), UINT8_C(0xEF), UINT8_C(0x6C) }, /* less, wraps */
    };
    /* The immediate, zero-page and absolute opcodes of CMP, CPX and CPY. */
    const uint8_t opcodes[3][3] = {
        { UINT8_C(0xC9), UINT8_C(0xC5), UINT8_C(0xCD) },
        { UINT8_C(0xE0), UINT8_C(0xE4), UINT8_C(0xEC) },
        { UINT8_C(0xC0), UINT8_C(0xC4), UINT8_C(0xCC) },
    };
    size_t i;
    size_t j;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        for (j = 0; j < 3; ++j) {
            m6502_registers_t start = immediate_start(cases[i].p_before);
            m6502_registers_t want;

            /* The register under test gets the case's value. */
            if (j == 0) {
                start.a = cases[i].reg;
            } else if (j == 1) {
                start.x = cases[i].reg;
            } else {
                start.y = cases[i].reg;
            }
            want = start;
            want.p = cases[i].p_after;
            CHECK(check_immediate(opcodes[j][0], cases[i].operand, start, want));
            CHECK(
                check_memory_read(opcodes[j][1], UINT16_C(0x0010), cases[i].operand, start, want));
            CHECK(
                check_memory_read(opcodes[j][2], UINT16_C(0x1234), cases[i].operand, start, want));
            /* Only CMP has a zero page,X form. */
            if (j == 0) {
                CHECK(check_read(UINT8_C(0xD5), UINT16_C(0x00F0), UINT16_C(0x0012),
                                 cases[i].operand, start, want));
                CHECK(check_absolute_indexed(UINT8_C(0xC9), cases[i].operand, start, want));
                CHECK(check_indirect(UINT8_C(0xC9), cases[i].operand, start, want));
            }
        }
    }
    return true;
}

bool test_bit(void) {
    /* N, V and Z start opposite to the result; C and D stay set to show they play no part. */
    const struct {
        uint8_t a, value, p_before, p_after;
    } cases[] = {
        { UINT8_C(0xFF), UINT8_C(0x00), UINT8_C(0xED), UINT8_C(0x2F) },
        { UINT8_C(0x01), UINT8_C(0xC1), UINT8_C(0x2F), UINT8_C(0xED) },
        /* N and V come from the value even when A masks those bits out. */
        { UINT8_C(0x00), UINT8_C(0xC0), UINT8_C(0x2D), UINT8_C(0xEF) },
        { UINT8_C(0xFF), UINT8_C(0x80), UINT8_C(0x6F), UINT8_C(0xAD) },
        { UINT8_C(0xFF), UINT8_C(0x40), UINT8_C(0xAF), UINT8_C(0x6D) },
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        m6502_registers_t start = immediate_start(cases[i].p_before);
        m6502_registers_t want;

        start.a = cases[i].a;
        want = start;
        want.p = cases[i].p_after;
        CHECK(check_memory_read(UINT8_C(0x24), UINT16_C(0x0010), cases[i].value, start, want));
        CHECK(check_memory_read(UINT8_C(0x2C), UINT16_C(0x1234), cases[i].value, start, want));
    }
    return true;
}

/*
 * Every documented load, store, logic, bit-test, compare, shift, increment and decrement encoding
 * must run, in the table's minimum cycles with no page crossing and its maximum with one.
 */
bool test_documented_memory_operations_are_complete(void) {
    /*
     * With zero memory and X = Y = 0 no index can cross a page. With $FF memory and X = Y = $FF
     * every absolute and pointer base ends in $FF, so every indexed address crosses.
     */
    const uint8_t fills[] = { UINT8_C(0x00), UINT8_C(0xFF) };
    unsigned count = 0;
    unsigned opcode;
    size_t i;

    for (opcode = 0; opcode <= 0xFF; ++opcode) {
        const m6502_opcode_info_t* info = m6502_get_opcode_info((uint8_t)opcode);

        if (info->undocumented) {
            continue;
        }
        switch (info->op) {
            case M6502_OP_LDA:
            case M6502_OP_LDX:
            case M6502_OP_LDY:
            case M6502_OP_AND:
            case M6502_OP_ORA:
            case M6502_OP_EOR:
            case M6502_OP_BIT:
            case M6502_OP_CMP:
            case M6502_OP_CPX:
            case M6502_OP_CPY:
            case M6502_OP_STA:
            case M6502_OP_STX:
            case M6502_OP_STY:
            case M6502_OP_ASL:
            case M6502_OP_LSR:
            case M6502_OP_ROL:
            case M6502_OP_ROR:
            case M6502_OP_INC:
            case M6502_OP_DEC:
                break;
            default:
                continue;
        }
        ++count;

        for (i = 0; i < 2; ++i) {
            m6502_test_bus_t spy;
            m6502_test_bus_event_t trace[7];
            m6502_bus_t bus;
            m6502_t cpu;
            m6502_step_result_t step;

            CHECK(m6502_test_bus_init(&spy, trace, 7));
            bus = m6502_test_bus_callbacks(&spy);
            memset(spy.memory, fills[i], sizeof spy.memory);
            spy.memory[UINT16_C(0x8000)] = (uint8_t)opcode;
            CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
            cpu.regs.pc = UINT16_C(0x8000);
            cpu.regs.x = fills[i];
            cpu.regs.y = fills[i];

            CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK);
            CHECK(step.outcome == M6502_STEP_INSTRUCTION_COMPLETE);
            CHECK(step.cycles == (i == 0 ? info->min_cycles : info->max_cycles));
            CHECK(cpu.regs.pc == 0x8000 + info->length && !spy.overflow);
        }
    }
    CHECK(count == 99);
    return true;
}

/* Runs one branch placed at pc; target is where a taken branch must land. */
static bool check_branch(uint8_t opcode, uint8_t p, uint16_t pc, uint8_t offset, bool taken,
                         uint16_t target) {
    const uint16_t next = (uint16_t)(pc + 2U);
    const bool crossed = taken && (target >> 8) != (next >> 8);
    const size_t cycles = taken ? 3 + crossed : 2;
    m6502_test_bus_t spy;
    m6502_test_bus_event_t trace[4];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_registers_t start = immediate_start(p);
    m6502_step_result_t step;

    CHECK(m6502_test_bus_init(&spy, trace, 4));
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[pc] = opcode;
    spy.memory[(uint16_t)(pc + 1U)] = offset;
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    start.pc = pc;
    cpu.regs = start;

    CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK);
    CHECK(step.outcome == M6502_STEP_INSTRUCTION_COMPLETE && step.cycles == cycles);
    CHECK(spy.trace_count == cycles && !spy.overflow);
    CHECK(trace[0].addr == pc && trace[0].access == M6502_ACCESS_OPCODE_FETCH && trace[0].sync);
    CHECK(trace[1].addr == (uint16_t)(pc + 1U) && trace[1].data == offset);
    CHECK(trace[1].access == M6502_ACCESS_OPERAND_FETCH && !trace[1].sync);
    CHECK(trace[0].rw == M6502_BUS_READ && trace[1].rw == M6502_BUS_READ);
    if (taken) {
        CHECK(trace[2].addr == next && trace[2].access == M6502_ACCESS_DUMMY);
        CHECK(!trace[2].sync && trace[2].rw == M6502_BUS_READ);
    }
    if (crossed) {
        /* The low byte has moved to the target's but the page has not. */
        CHECK(trace[3].addr == (uint16_t)((next & 0xFF00U) | (target & 0x00FFU)));
        CHECK(trace[3].access == M6502_ACCESS_DUMMY && !trace[3].sync);
        CHECK(trace[3].rw == M6502_BUS_READ);
    }
    CHECK(cpu.regs.pc == (taken ? target : next));
    CHECK(cpu.regs.a == start.a && cpu.regs.x == start.x && cpu.regs.y == start.y);
    CHECK(cpu.regs.sp == start.sp && cpu.regs.p == start.p);
    return true;
}

bool test_branch_conditions(void) {
    /* Each branch with its flag, and whether it is taken when that flag is set. */
    const struct {
        uint8_t opcode, flag;
        bool on_set;
    } cases[] = {
        { UINT8_C(0x10), UINT8_C(0x80), false }, { UINT8_C(0x30), UINT8_C(0x80), true },
        { UINT8_C(0x50), UINT8_C(0x40), false }, { UINT8_C(0x70), UINT8_C(0x40), true },
        { UINT8_C(0x90), UINT8_C(0x01), false }, { UINT8_C(0xB0), UINT8_C(0x01), true },
        { UINT8_C(0xD0), UINT8_C(0x02), false }, { UINT8_C(0xF0), UINT8_C(0x02), true },
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        /* Every other flag takes the opposite value, so testing the wrong one fails. */
        const uint8_t only = (uint8_t)(cases[i].flag | 0x20U);
        const uint8_t others = (uint8_t)(0xEFU & ~(unsigned)cases[i].flag);

        CHECK(check_branch(cases[i].opcode, only, UINT16_C(0x8000), UINT8_C(0x10), cases[i].on_set,
                           UINT16_C(0x8012)));
        CHECK(check_branch(cases[i].opcode, others, UINT16_C(0x8000), UINT8_C(0x10),
                           !cases[i].on_set, UINT16_C(0x8012)));
    }
    return true;
}

bool test_branch_offsets(void) {
    /* BNE with Z clear. Targets reach both ends of the page holding the next instruction. */
    const struct {
        uint16_t pc;
        uint8_t offset;
        uint16_t target;
    } cases[] = {
        { UINT16_C(0x8090), UINT8_C(0x00), UINT16_C(0x8092) },
        { UINT16_C(0x8090), UINT8_C(0x6D), UINT16_C(0x80FF) },
        { UINT16_C(0x807E), UINT8_C(0x80), UINT16_C(0x8000) },
        { UINT16_C(0x8090), UINT8_C(0xFF), UINT16_C(0x8091) },
        { UINT16_C(0x8090), UINT8_C(0xFE), UINT16_C(0x8090) }, /* branch to itself */
        { UINT16_C(0xFFFE), UINT8_C(0x05), UINT16_C(0x0005) }, /* PC wraps at the operand */
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        CHECK(check_branch(UINT8_C(0xD0), UINT8_C(0x24), cases[i].pc, cases[i].offset, true,
                           cases[i].target));
    }
    return true;
}

bool test_branch_page_crossing(void) {
    /* BNE with Z clear. The page is judged from the next instruction, not from the branch. */
    const struct {
        uint16_t pc;
        uint8_t offset;
        uint16_t target;
    } cases[] = {
        { UINT16_C(0x80F0), UINT8_C(0x0E), UINT16_C(0x8100) }, /* first byte of the next page */
        { UINT16_C(0x8090), UINT8_C(0x7F), UINT16_C(0x8111) },
        { UINT16_C(0x807D), UINT8_C(0x80), UINT16_C(0x7FFF) }, /* last byte of the previous one */
        { UINT16_C(0x8000), UINT8_C(0x80), UINT16_C(0x7F82) },
        { UINT16_C(0xFFF0), UINT8_C(0x20), UINT16_C(0x0012) }, /* forward past $FFFF */
        { UINT16_C(0x0000), UINT8_C(0x80), UINT16_C(0xFF82) }, /* backward past $0000 */
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        CHECK(check_branch(UINT8_C(0xD0), UINT8_C(0x24), cases[i].pc, cases[i].offset, true,
                           cases[i].target));
    }
    /* The branch itself straddles a page, but its target shares a page with the next one. */
    CHECK(check_branch(UINT8_C(0xD0), UINT8_C(0x24), UINT16_C(0x80FE), UINT8_C(0x10), true,
                       UINT16_C(0x8110)));
    return true;
}

bool test_rdy_holds_the_branch_reads(void) {
    /* A backward branch into the previous page: cycle 4 reads with the old page still in PC. */
    const uint16_t addresses[] = { UINT16_C(0x8001), UINT16_C(0x8002), UINT16_C(0x8082) };
    m6502_test_bus_t spy;
    m6502_test_bus_event_t trace[7];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_cycle_info_t cycle;
    m6502_tick_result_t result;
    size_t i;

    CHECK(m6502_test_bus_init(&spy, trace, 7));
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[UINT16_C(0x8000)] = UINT8_C(0xD0);
    spy.memory[UINT16_C(0x8001)] = UINT8_C(0x80);
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs.pc = UINT16_C(0x8000);
    CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);

    for (i = 0; i < 3; ++i) {
        const uint16_t pc = cpu.regs.pc;

        CHECK(m6502_set_rdy_line(&cpu, false) == M6502_OK);
        CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
        CHECK(cycle.held && cycle.addr == addresses[i] && result == M6502_TICK_PROGRESS);
        CHECK(cpu.regs.pc == pc);
        CHECK(m6502_set_rdy_line(&cpu, true) == M6502_OK);
        CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
        CHECK(!cycle.held && cycle.addr == addresses[i]);
    }
    CHECK(result == M6502_TICK_INSTRUCTION_COMPLETE && cpu.regs.pc == UINT16_C(0x7F82));
    CHECK(spy.trace_count == 7 && !spy.overflow);
    return true;
}

bool test_rdy_holds_the_zeropage_reads(void) {
    m6502_test_bus_t spy;
    m6502_test_bus_event_t trace[5];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_cycle_info_t cycle;
    m6502_tick_result_t result;

    CHECK(m6502_test_bus_init(&spy, trace, 5));
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[UINT16_C(0x8000)] = UINT8_C(0xA5);
    spy.memory[UINT16_C(0x8001)] = UINT8_C(0x10);
    spy.memory[UINT16_C(0x0010)] = UINT8_C(0x80);
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs.pc = UINT16_C(0x8000);
    CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);

    /* Cycle 2: the address byte. */
    CHECK(m6502_set_rdy_line(&cpu, false) == M6502_OK);
    CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
    CHECK(cycle.held && cycle.addr == UINT16_C(0x8001) && result == M6502_TICK_PROGRESS);
    CHECK(cpu.regs.pc == UINT16_C(0x8001));
    CHECK(m6502_set_rdy_line(&cpu, true) == M6502_OK);
    CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
    CHECK(!cycle.held && cycle.addr == UINT16_C(0x8001) && cpu.regs.pc == UINT16_C(0x8002));

    /* Cycle 3: the data. */
    CHECK(m6502_set_rdy_line(&cpu, false) == M6502_OK);
    CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
    CHECK(cycle.held && cycle.addr == UINT16_C(0x0010) && result == M6502_TICK_PROGRESS);
    CHECK(cpu.regs.a == 0 && cpu.regs.p == UINT8_C(0x24));
    CHECK(m6502_set_rdy_line(&cpu, true) == M6502_OK);
    CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
    CHECK(!cycle.held && cycle.addr == UINT16_C(0x0010));
    CHECK(result == M6502_TICK_INSTRUCTION_COMPLETE);
    CHECK(cpu.regs.a == UINT8_C(0x80) && cpu.regs.pc == UINT16_C(0x8002));
    CHECK(spy.trace_count == 5 && !spy.overflow);
    return true;
}

/*
 * Runs an indexed LDA from $8000 with X = Y = $22, holding every cycle after the fetch once before
 * letting it through. The data at effective is $80 and addresses lists those cycles in order. The
 * indirect modes also get effective's base, $12F0 or $1312, stored at pointer_at; 0 means none.
 */
static bool check_rdy_on_indexed_lda(uint8_t opcode, uint16_t operand, uint16_t effective,
                                     uint16_t pointer_at, uint16_t pointer,
                                     const uint16_t* addresses, size_t count) {
    m6502_test_bus_t spy;
    m6502_test_bus_event_t trace[11];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_cycle_info_t cycle;
    m6502_tick_result_t result;
    size_t i;

    CHECK(m6502_test_bus_init(&spy, trace, 11));
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[UINT16_C(0x8000)] = opcode;
    spy.memory[UINT16_C(0x8001)] = (uint8_t)operand;
    spy.memory[UINT16_C(0x8002)] = (uint8_t)(operand >> 8);
    spy.memory[effective] = UINT8_C(0x80);
    if (pointer_at != 0) {
        spy.memory[pointer_at] = (uint8_t)pointer;
        spy.memory[pointer_at + 1] = (uint8_t)(pointer >> 8);
    }
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs.pc = UINT16_C(0x8000);
    cpu.regs.x = UINT8_C(0x22);
    cpu.regs.y = UINT8_C(0x22);
    CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);

    for (i = 0; i < count; ++i) {
        CHECK(m6502_set_rdy_line(&cpu, false) == M6502_OK);
        CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
        CHECK(cycle.held && cycle.addr == addresses[i] && result == M6502_TICK_PROGRESS);
        CHECK(cpu.regs.a == 0 && cpu.regs.p == UINT8_C(0x24));
        CHECK(m6502_set_rdy_line(&cpu, true) == M6502_OK);
        CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
        /* A held read one page short of the effective address is repeated at the fixed one. */
        CHECK(!cycle.held &&
              cycle.addr ==
                  (addresses[i] == (uint16_t)(effective - 0x100) ? effective : addresses[i]));
    }
    CHECK(result == M6502_TICK_INSTRUCTION_COMPLETE && cpu.regs.a == UINT8_C(0x80));
    CHECK(spy.trace_count == 1 + 2 * count && !spy.overflow);
    return true;
}

bool test_rdy_holds_the_indexed_reads(void) {
    /* A held dummy read must neither add an index nor skip the page correction. */
    const uint16_t zeropage[] = { UINT16_C(0x8001), UINT16_C(0x00F0), UINT16_C(0x0012) };
    const uint16_t absolute[] = { UINT16_C(0x8001), UINT16_C(0x8002), UINT16_C(0x1212),
                                  UINT16_C(0x1312) };
    const uint16_t indexed_indirect[] = { UINT16_C(0x8001), UINT16_C(0x00F0), UINT16_C(0x0012),
                                          UINT16_C(0x0013), UINT16_C(0x1312) };
    const uint16_t indirect_indexed[] = { UINT16_C(0x8001), UINT16_C(0x00F0), UINT16_C(0x00F1),
                                          UINT16_C(0x1212), UINT16_C(0x1312) };

    CHECK(check_rdy_on_indexed_lda(UINT8_C(0xB5), UINT16_C(0x00F0), UINT16_C(0x0012), 0, 0,
                                   zeropage, 3));
    CHECK(check_rdy_on_indexed_lda(UINT8_C(0xBD), UINT16_C(0x12F0), UINT16_C(0x1312), 0, 0,
                                   absolute, 4));
    CHECK(check_rdy_on_indexed_lda(UINT8_C(0xA1), UINT16_C(0x00F0), UINT16_C(0x1312),
                                   UINT16_C(0x0012), UINT16_C(0x1312), indexed_indirect, 5));
    CHECK(check_rdy_on_indexed_lda(UINT8_C(0xB1), UINT16_C(0x00F0), UINT16_C(0x1312),
                                   UINT16_C(0x00F0), UINT16_C(0x12F0), indirect_indexed, 5));
    return true;
}

bool test_rdy_holds_the_absolute_reads(void) {
    const uint16_t addresses[] = { UINT16_C(0x8001), UINT16_C(0x8002), UINT16_C(0x1234) };
    m6502_test_bus_t spy;
    m6502_test_bus_event_t trace[7];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_cycle_info_t cycle;
    m6502_tick_result_t result;
    size_t i;

    CHECK(m6502_test_bus_init(&spy, trace, 7));
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[UINT16_C(0x8000)] = UINT8_C(0xAD);
    spy.memory[UINT16_C(0x8001)] = UINT8_C(0x34);
    spy.memory[UINT16_C(0x8002)] = UINT8_C(0x12);
    spy.memory[UINT16_C(0x1234)] = UINT8_C(0x80);
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs.pc = UINT16_C(0x8000);
    CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);

    /* Cycles 2 to 4, each held once and then repeated. */
    for (i = 0; i < 3; ++i) {
        const uint16_t pc = cpu.regs.pc;

        CHECK(m6502_set_rdy_line(&cpu, false) == M6502_OK);
        CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
        CHECK(cycle.held && cycle.addr == addresses[i] && result == M6502_TICK_PROGRESS);
        CHECK(cpu.regs.pc == pc && cpu.regs.a == 0 && cpu.regs.p == UINT8_C(0x24));
        CHECK(m6502_set_rdy_line(&cpu, true) == M6502_OK);
        CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
        CHECK(!cycle.held && cycle.addr == addresses[i]);
    }
    CHECK(result == M6502_TICK_INSTRUCTION_COMPLETE);
    CHECK(cpu.regs.a == UINT8_C(0x80) && cpu.regs.pc == UINT16_C(0x8003));
    CHECK(spy.trace_count == 7 && !spy.overflow);
    return true;
}
