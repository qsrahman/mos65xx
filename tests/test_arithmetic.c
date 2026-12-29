/* ADC and SBC in binary and decimal. */
#include <m6502.h>
#include <stdio.h>
#include <string.h>

#include "test_bus.h"
#include "test_common.h"

static bool test_binary_arithmetic(void) {
    /*
     * ADC and SBC with D clear. Before each case N, V, Z are opposite to the result; I stays set
     * and D clear to show that they are left alone.
     */
    const struct {
        uint8_t opcode, a, operand, result, p_before, p_after;
    } cases[] = {
        { 0x69, 0x01, 0x01, 0x02, 0xE6, 0x24 }, /* plain */
        { 0x69, 0x01, 0x01, 0x03, 0xE7, 0x24 }, /* carry in */
        { 0x69, 0xFF, 0x01, 0x00, 0xE4, 0x27 }, /* carry out, zero */
        { 0x69, 0x7F, 0x01, 0x80, 0x26, 0xE4 }, /* positive overflow */
        { 0x69, 0x80, 0x80, 0x00, 0xA4, 0x67 }, /* negative overflow to zero */
        { 0x69, 0x80, 0xFF, 0x7F, 0xA6, 0x65 }, /* negative overflow */
        { 0x69, 0xFF, 0xFF, 0xFF, 0x67, 0xA5 }, /* carry without overflow */
        { 0xE9, 0x05, 0x03, 0x02, 0xE7, 0x25 }, /* no borrow */
        { 0xE9, 0x05, 0x03, 0x01, 0xE6, 0x25 }, /* borrow in */
        { 0xE9, 0x42, 0x42, 0x00, 0xE5, 0x27 }, /* zero */
        { 0xE9, 0x00, 0x01, 0xFF, 0x67, 0xA4 }, /* borrow out */
        { 0xE9, 0x00, 0x00, 0xFF, 0x66, 0xA4 }, /* borrow in wraps */
        { 0xE9, 0x80, 0x01, 0x7F, 0xA7, 0x65 }, /* negative minus positive overflows */
        { 0xE9, 0x7F, 0xFF, 0x80, 0x27, 0xE4 }, /* positive minus negative overflows */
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
        CHECK(check_memory_read((uint8_t)(cases[i].opcode - 4), UINT16_C(0x0010), cases[i].operand,
                                start, want));
        CHECK(check_memory_read((uint8_t)(cases[i].opcode + 4), UINT16_C(0x1234), cases[i].operand,
                                start, want));
        CHECK(check_read((uint8_t)(cases[i].opcode + 12), UINT16_C(0x00F0), UINT16_C(0x0012),
                         cases[i].operand, start, want));
        CHECK(check_absolute_indexed(cases[i].opcode, cases[i].operand, start, want));
        CHECK(check_indirect(cases[i].opcode, cases[i].operand, start, want));
    }
    return true;
}

static bool test_decimal_arithmetic(void) {
    /* D is set throughout. These are NMOS results, whose flags often disagree with A. */
    const struct {
        uint8_t opcode, a, operand, result, p_before, p_after;
    } cases[] = {
        { 0x69, 0x09, 0x01, 0x10, 0xEE, 0x2C }, /* low digit carries */
        { 0x69, 0x58, 0x46, 0x05, 0x2D, 0xED }, /* carry in and out; N and V set */
        { 0x69, 0x99, 0x01, 0x00, 0x2E, 0xAD }, /* A is 0 but Z is clear and N set */
        { 0x69, 0x80, 0x80, 0x60, 0xAC, 0x6F }, /* Z set from the binary sum */
        { 0x69, 0x0F, 0x01, 0x16, 0xEE, 0x2C }, /* invalid digit */
        { 0x69, 0xFF, 0xFF, 0x55, 0x2D, 0xAD }, /* invalid in both, with carry */
        { 0xE9, 0x10, 0x01, 0x09, 0xEF, 0x2D }, /* low digit borrows */
        { 0xE9, 0x42, 0x13, 0x29, 0xEF, 0x2D },
        { 0xE9, 0x32, 0x02, 0x29, 0x2C, 0x2D }, /* borrow in */
        { 0xE9, 0x50, 0x50, 0x00, 0xAD, 0x2F }, /* zero */
        { 0xE9, 0x00, 0x01, 0x99, 0x2F, 0xAC }, /* borrow out */
        { 0xE9, 0x0A, 0x0B, 0x99, 0x2F, 0xAC }, /* invalid digits */
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        m6502_registers_t start = immediate_start(cases[i].p_before);
        m6502_registers_t want;

        start.a = cases[i].a;
        want = start;
        want.a = cases[i].result;
        want.p = cases[i].p_after;
        /* Decimal mode adds no cycle on the NMOS part, unlike the 65C02. */
        CHECK(check_immediate(cases[i].opcode, cases[i].operand, start, want));
        CHECK(check_memory_read((uint8_t)(cases[i].opcode + 4), UINT16_C(0x1234), cases[i].operand,
                                start, want));
    }
    return true;
}

/* Runs one immediate instruction from $8000 and leaves the registers in cpu. */
static bool run_immediate(m6502_t* cpu, m6502_test_bus_t* spy, uint8_t opcode, unsigned a,
                          unsigned operand, unsigned p) {
    m6502_step_result_t step;

    spy->memory[UINT16_C(0x8000)] = opcode;
    spy->memory[UINT16_C(0x8001)] = (uint8_t)operand;
    cpu->regs.pc = UINT16_C(0x8000);
    cpu->regs.a = (uint8_t)a;
    cpu->regs.p = (uint8_t)p;
    CHECK(m6502_step_instruction(cpu, &step) == M6502_OK && step.cycles == 2);
    return true;
}

/* The signed value of a byte's high digit, for the model's N and V. */
static int signed_high(unsigned value) {
    const int high = (int)(value & 0xF0U);

    return high < 128 ? high : high - 256;
}

/*
 * With decimal_disabled, as on the Ricoh 2A03, D changes nothing: ADC, SBC and ARR give the binary
 * results of the NMOS part with D clear, for every A, operand and carry. D itself is still a flag,
 * and a zero-initialized config keeps decimal mode.
 */
static bool test_decimal_disabled(void) {
    static m6502_test_bus_t spy;
    const m6502_config_t no_decimal = { .unstable_magic = 0xEE, .decimal_disabled = true };
    const m6502_config_t zeroed = { 0 };
    const uint8_t opcodes[] = { 0x69, 0xE9, 0x6B };
    m6502_bus_t bus;
    m6502_t chip, nmos, defaults;
    m6502_step_result_t step;
    size_t k;
    unsigned i;

    CHECK(m6502_test_bus_init(&spy, NULL, 0));
    bus = m6502_test_bus_callbacks(&spy);
    CHECK(m6502_init(&chip, &bus, &no_decimal) == M6502_OK);
    CHECK(m6502_init(&nmos, &bus, NULL) == M6502_OK);
    CHECK(m6502_init(&defaults, &bus, &zeroed) == M6502_OK);

    for (k = 0; k < sizeof opcodes; ++k) {
        for (i = 0; i < 2U * 256U * 256U; ++i) {
            const unsigned a = i & 0xFFU;
            const unsigned m = (i >> 8) & 0xFFU;
            const unsigned carry = i >> 16;

            CHECK(run_immediate(&nmos, &spy, opcodes[k], a, m, 0x24U | carry));
            CHECK(run_immediate(&chip, &spy, opcodes[k], a, m, 0x2CU | carry));
            CHECK(chip.regs.a == nmos.regs.a);
            CHECK(chip.regs.p == (nmos.regs.p | 0x08U));
        }
    }

    spy.memory[UINT16_C(0x8000)] = 0xF8; /* SED */
    chip.regs.pc = UINT16_C(0x8000);
    chip.regs.p = 0x24U;
    CHECK(m6502_step_instruction(&chip, &step) == M6502_OK && (chip.regs.p & 0x08U) != 0);

    CHECK(run_immediate(&defaults, &spy, 0x69, 0x09, 0x01, 0x2CU));
    CHECK(defaults.regs.a == 0x10U);
    return true;
}

/*
 * Every A, operand and carry, invalid BCD included, against Bruce Clark's "Decimal Mode",
 * Appendix A (http://www.6502.org/tutorials/decimal_mode.html). Ported from emu-c64. Z of ADC and
 * all of SBC's flags must equal those of the same operation in binary mode.
 */
static bool test_decimal_arithmetic_exhaustively(void) {
    static m6502_test_bus_t spy;
    m6502_bus_t bus;
    m6502_t cpu;
    unsigned i;

    /* No trace: a zero capacity only sets the spy's overflow flag, which is not read here. */
    CHECK(m6502_test_bus_init(&spy, NULL, 0));
    bus = m6502_test_bus_callbacks(&spy);
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);

    for (i = 0; i < 2U * 256U * 256U; ++i) {
        const unsigned a = i & 0xFFU;
        const unsigned m = (i >> 8) & 0xFFU;
        const unsigned carry = i >> 16;
        int low = (int)((a & 0x0FU) + (m & 0x0FU) + carry);
        int sum;
        int signed_sum;
        unsigned nv;
        uint8_t binary_adc;
        uint8_t binary_sbc;

        CHECK(run_immediate(&cpu, &spy, 0x69, a, m, 0x24U | carry));
        binary_adc = cpu.regs.p;
        CHECK(run_immediate(&cpu, &spy, 0xE9, a, m, 0x24U | carry));
        binary_sbc = cpu.regs.p;

        if (low >= 0x0A) {
            low = ((low + 6) & 0x0F) + 0x10;
        }
        sum = (int)((a & 0xF0U) + (m & 0xF0U)) + low;
        if (sum >= 0xA0) {
            sum += 0x60;
        }
        signed_sum = signed_high(a) + signed_high(m) + low;
        nv = ((unsigned)signed_sum & 0x80U) | (signed_sum < -128 || signed_sum > 127 ? 0x40U : 0U);

        CHECK(run_immediate(&cpu, &spy, 0x69, a, m, 0x2CU | carry));
        CHECK(cpu.regs.a == (sum & 0xFF));
        CHECK((cpu.regs.p & 0xC0U) == nv);
        CHECK((cpu.regs.p & 0x01U) == (unsigned)(sum >= 0x100));
        CHECK((cpu.regs.p & 0x02U) == (binary_adc & 0x02U));

        low = (int)(a & 0x0FU) - (int)(m & 0x0FU) + (int)carry - 1;
        if (low < 0) {
            low = ((low - 6 + 32) % 16) - 16;
        }
        sum = (int)(a & 0xF0U) - (int)(m & 0xF0U) + low;
        if (sum < 0) {
            sum -= 0x60;
        }

        CHECK(run_immediate(&cpu, &spy, 0xE9, a, m, 0x2CU | carry));
        CHECK(cpu.regs.a == (sum + 512) % 256);
        CHECK((cpu.regs.p & 0xC3U) == (binary_sbc & 0xC3U));
    }
    return true;
}

bool run_arithmetic_tests(void) {
    static const test_fn tests[] = {
        test_binary_arithmetic,
        test_decimal_arithmetic,
        test_decimal_arithmetic_exhaustively,
        test_decimal_disabled,
    };

    return run_tests(tests, COUNT(tests));
}
