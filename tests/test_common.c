/* Helpers the test files share. */
#include <m6502.h>
#include <stdio.h>
#include <string.h>

#include "test_bus.h"
#include "test_common.h"

bool same_trace(const m6502_test_bus_t* first, const m6502_test_bus_t* second) {
    size_t i;

    CHECK(!first->overflow && !second->overflow && first->trace_count == second->trace_count);
    for (i = 0; i < first->trace_count; ++i) {
        const m6502_test_bus_event_t* a = &first->trace[i];
        const m6502_test_bus_event_t* b = &second->trace[i];

        CHECK(a->cycle == b->cycle && a->addr == b->addr && a->data == b->data);
        CHECK(a->rw == b->rw && a->access == b->access && a->sync == b->sync);
    }
    return true;
}

/* The registers each immediate case starts from, at $8000. */
m6502_registers_t immediate_start(uint8_t p) {
    const m6502_registers_t regs = { .a = UINT8_C(0x55),
                                     .x = UINT8_C(0x22),
                                     .y = UINT8_C(0x33),
                                     .sp = UINT8_C(0x44),
                                     .pc = UINT16_C(0x8000),
                                     .p = p };

    return regs;
}

/* Runs one two-cycle immediate instruction; want names every register but PC. */
bool check_immediate(uint8_t opcode, uint8_t operand, m6502_registers_t start,
                            m6502_registers_t want) {
    m6502_test_bus_t spy;
    m6502_test_bus_event_t trace[2];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_tick_result_t result;

    CHECK(m6502_test_bus_init(&spy, trace, 2));
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[UINT16_C(0x8000)] = opcode;
    spy.memory[UINT16_C(0x8001)] = operand;
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs = start;

    CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
    CHECK(result == M6502_TICK_PROGRESS && cpu.regs.p == start.p);
    CHECK(cpu.regs.a == start.a && cpu.regs.x == start.x && cpu.regs.y == start.y);
    CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
    CHECK(result == M6502_TICK_INSTRUCTION_COMPLETE);

    CHECK(spy.trace_count == 2 && !spy.overflow && cpu.cycles == 2);
    CHECK(trace[0].addr == UINT16_C(0x8000) && trace[0].data == opcode);
    CHECK(trace[0].access == M6502_ACCESS_OPCODE_FETCH && trace[0].sync);
    CHECK(trace[0].rw == M6502_BUS_READ);
    CHECK(trace[1].addr == UINT16_C(0x8001) && trace[1].data == operand);
    CHECK(trace[1].access == M6502_ACCESS_OPERAND_FETCH && !trace[1].sync);
    CHECK(trace[1].rw == M6502_BUS_READ);

    CHECK(cpu.regs.a == want.a && cpu.regs.x == want.x && cpu.regs.y == want.y);
    CHECK(cpu.regs.sp == want.sp && cpu.regs.p == want.p);
    CHECK(cpu.regs.pc == UINT16_C(0x8002));
    return true;
}

/*
 * Runs one memory read at $8000. operand is the address in the instruction and effective the one
 * the data comes from; they differ only when indexed. want names every register but PC.
 */
bool check_read(uint8_t opcode, uint16_t operand, uint16_t effective, uint8_t value,
                       m6502_registers_t start, m6502_registers_t want) {
    const m6502_opcode_info_t* info = m6502_get_opcode_info(opcode);
    const size_t length = info->length;
    /*
     * Indexed modes may spend a cycle on a discarded read: zero page always, at the unindexed
     * address; absolute only across a page, at the address with the carry still missing.
     */
    const bool zeropage_indexed =
        info->mode == M6502_ADDRESSING_ZERO_PAGE_X || info->mode == M6502_ADDRESSING_ZERO_PAGE_Y;
    const bool page_crossed =
        (info->mode == M6502_ADDRESSING_ABSOLUTE_X || info->mode == M6502_ADDRESSING_ABSOLUTE_Y) &&
        (operand >> 8) != (effective >> 8);
    const bool has_dummy = zeropage_indexed || page_crossed;
    const uint16_t dummy =
        page_crossed ? (uint16_t)((operand & 0xFF00U) | (effective & 0x00FFU)) : operand;
    const size_t cycles = length + 1 + has_dummy;
    const uint8_t bytes[] = { opcode, (uint8_t)operand, (uint8_t)(operand >> 8) };
    m6502_test_bus_t spy;
    m6502_test_bus_event_t trace[5];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_tick_result_t result;
    size_t i;

    CHECK(m6502_test_bus_init(&spy, trace, 5));
    bus = m6502_test_bus_callbacks(&spy);
    for (i = 0; i < length; ++i) {
        spy.memory[0x8000 + i] = bytes[i];
    }
    /* The dummy read must see something else, so that using its byte would fail. */
    if (has_dummy) {
        spy.memory[dummy] = (uint8_t)~value;
    }
    spy.memory[effective] = value;
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs = start;

    /* Nothing but PC changes until the data arrives. */
    for (i = 0; i + 1 < cycles; ++i) {
        CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK && result == M6502_TICK_PROGRESS);
        CHECK(cpu.regs.a == start.a && cpu.regs.x == start.x && cpu.regs.y == start.y);
        CHECK(cpu.regs.p == start.p);
    }
    CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
    CHECK(result == M6502_TICK_INSTRUCTION_COMPLETE);

    CHECK(spy.trace_count == cycles && !spy.overflow && cpu.cycles == cycles);
    for (i = 0; i < length; ++i) {
        CHECK(trace[i].addr == 0x8000 + i && trace[i].data == bytes[i]);
        CHECK(trace[i].access == (i == 0 ? M6502_ACCESS_OPCODE_FETCH : M6502_ACCESS_OPERAND_FETCH));
        CHECK(trace[i].sync == (i == 0) && trace[i].rw == M6502_BUS_READ);
    }
    if (has_dummy) {
        CHECK(trace[length].addr == dummy && trace[length].access == M6502_ACCESS_DUMMY);
        CHECK(!trace[length].sync && trace[length].rw == M6502_BUS_READ);
    }
    CHECK(trace[cycles - 1].addr == effective && trace[cycles - 1].data == value);
    CHECK(trace[cycles - 1].access == M6502_ACCESS_DATA && !trace[cycles - 1].sync);
    CHECK(trace[cycles - 1].rw == M6502_BUS_READ);

    CHECK(cpu.regs.a == want.a && cpu.regs.x == want.x && cpu.regs.y == want.y);
    CHECK(cpu.regs.sp == want.sp && cpu.regs.p == want.p);
    CHECK(cpu.regs.pc == 0x8000 + length);
    return true;
}

/* The unindexed modes, where the instruction holds the effective address. */
bool check_memory_read(uint8_t opcode, uint16_t addr, uint8_t value, m6502_registers_t start,
                              m6502_registers_t want) {
    return check_read(opcode, addr, addr, value, start, want);
}

/* The indirect forms of AND, ORA, EOR and CMP, including a page crossing for (zp),Y. */
bool check_indirect(uint8_t immediate_opcode, uint8_t value, m6502_registers_t start,
                           m6502_registers_t want) {
    /* In these groups (zp,X) is 8 below the immediate opcode and (zp),Y is 8 above. */
    const uint8_t zp_x = (uint8_t)(immediate_opcode - 8);
    const uint8_t zp_y = (uint8_t)(immediate_opcode + 8);

    CHECK(check_indirect_read(zp_x, UINT8_C(0x10), UINT16_C(0x1234), value, start, want));
    CHECK(check_indirect_read(zp_y, UINT8_C(0x10), UINT16_C(0x1210), value, start, want));
    CHECK(check_indirect_read(zp_y, UINT8_C(0x10), UINT16_C(0x12F0), value, start, want));
    return true;
}

/* The absolute indexed forms of AND, ORA, EOR and CMP, without and with a page crossing. */
bool check_absolute_indexed(uint8_t immediate_opcode, uint8_t value, m6502_registers_t start,
                                   m6502_registers_t want) {
    /* In these groups absolute,Y is $10 above immediate and absolute,X is $14 above. */
    const uint8_t abs_y = (uint8_t)(immediate_opcode + 0x10);
    const uint8_t abs_x = (uint8_t)(immediate_opcode + 0x14);

    CHECK(check_read(abs_x, UINT16_C(0x1210), UINT16_C(0x1232), value, start, want));
    CHECK(check_read(abs_x, UINT16_C(0x12F0), UINT16_C(0x1312), value, start, want));
    CHECK(check_read(abs_y, UINT16_C(0x1210), UINT16_C(0x1243), value, start, want));
    CHECK(check_read(abs_y, UINT16_C(0x12F0), UINT16_C(0x1323), value, start, want));
    return true;
}

/*
 * Runs one (zp,X) or (zp),Y read at $8000. pointer is the address stored in page zero: the data
 * address itself for (zp,X), and the base that Y is added to for (zp),Y.
 */
bool check_indirect_read(uint8_t opcode, uint8_t operand, uint16_t pointer, uint8_t value,
                                m6502_registers_t start, m6502_registers_t want) {
    const bool x_mode = m6502_get_opcode_info(opcode)->mode == M6502_ADDRESSING_INDEXED_INDIRECT;
    const uint8_t pointer_at = x_mode ? (uint8_t)(operand + start.x) : operand;
    const uint8_t pointer_high_at = (uint8_t)(pointer_at + 1U);
    const uint16_t effective = x_mode ? pointer : (uint16_t)(pointer + start.y);
    const uint16_t provisional = (uint16_t)((pointer & 0xFF00U) | (effective & 0x00FFU));
    m6502_test_bus_event_t expected[6] = {
        { .addr = UINT16_C(0x8000), .data = opcode, .access = M6502_ACCESS_OPCODE_FETCH },
        { .addr = UINT16_C(0x8001), .data = operand, .access = M6502_ACCESS_OPERAND_FETCH },
    };
    size_t cycles = 2;
    m6502_test_bus_t spy;
    m6502_test_bus_event_t trace[6];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_tick_result_t result;
    size_t i;

    CHECK(m6502_test_bus_init(&spy, trace, 6));
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[UINT16_C(0x8000)] = opcode;
    spy.memory[UINT16_C(0x8001)] = operand;
    spy.memory[pointer_at] = (uint8_t)pointer;
    spy.memory[pointer_high_at] = (uint8_t)(pointer >> 8);

    if (x_mode) {
        expected[cycles++] = (m6502_test_bus_event_t){ .addr = operand,
                                                       .data = spy.memory[operand],
                                                       .access = M6502_ACCESS_DUMMY };
    }
    expected[cycles++] = (m6502_test_bus_event_t){ .addr = pointer_at,
                                                   .data = (uint8_t)pointer,
                                                   .access = M6502_ACCESS_DATA };
    expected[cycles++] = (m6502_test_bus_event_t){ .addr = pointer_high_at,
                                                   .data = (uint8_t)(pointer >> 8),
                                                   .access = M6502_ACCESS_DATA };
    if (!x_mode && provisional != effective) {
        spy.memory[provisional] = (uint8_t)~value;
        expected[cycles++] = (m6502_test_bus_event_t){ .addr = provisional,
                                                       .data = (uint8_t)~value,
                                                       .access = M6502_ACCESS_DUMMY };
    }
    spy.memory[effective] = value;
    expected[cycles++] =
        (m6502_test_bus_event_t){ .addr = effective, .data = value, .access = M6502_ACCESS_DATA };

    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs = start;

    /* Nothing but PC changes until the data arrives. */
    for (i = 0; i + 1 < cycles; ++i) {
        CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK && result == M6502_TICK_PROGRESS);
        CHECK(cpu.regs.a == start.a && cpu.regs.p == start.p);
    }
    CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
    CHECK(result == M6502_TICK_INSTRUCTION_COMPLETE);

    CHECK(spy.trace_count == cycles && !spy.overflow && cpu.cycles == cycles);
    for (i = 0; i < cycles; ++i) {
        CHECK(trace[i].addr == expected[i].addr && trace[i].data == expected[i].data);
        CHECK(trace[i].access == expected[i].access);
        CHECK(trace[i].sync == (i == 0) && trace[i].rw == M6502_BUS_READ);
    }
    CHECK(cpu.regs.a == want.a && cpu.regs.x == want.x && cpu.regs.y == want.y);
    CHECK(cpu.regs.sp == want.sp && cpu.regs.p == want.p);
    CHECK(cpu.regs.pc == UINT16_C(0x8002));
    return true;
}

bool run_tests(const test_fn* tests, size_t count) {
    size_t i;

    for (i = 0; i < count; ++i) {
        if (!tests[i]()) {
            return false;
        }
    }
    return true;
}
