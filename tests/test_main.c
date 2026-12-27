/* Start-up, getters, bus spy, reset, RDY basics, fetch, run and step. */
#include <m6502.h>
#include <stdio.h>
#include <string.h>

#include "test_bus.h"
#include "test_common.h"

static uint8_t test_read(void* context, uint16_t address, m6502_access_kind_t kind) {
    (void)context;
    (void)address;
    (void)kind;
    return 0;
}

static void test_write(void* context, uint16_t address, uint8_t value, m6502_access_kind_t kind) {
    (void)context;
    (void)address;
    (void)value;
    (void)kind;
}

bool test_initialization_and_getters(void) {
    m6502_bus_t bus = { .read = test_read, .write = test_write };
    m6502_t first;
    m6502_t second;
    m6502_config_t config = { .unstable_magic = 0 };
    m6502_registers_t registers;
    uint64_t cycles = UINT64_MAX;
    uint8_t status = 0;
    bool jammed = true;

    CHECK(m6502_init(&first, &bus, NULL) == M6502_OK);
    CHECK(m6502_init(&second, &bus, &config) == M6502_OK);

    CHECK(first.config.unstable_magic == M6502_DEFAULT_UNSTABLE_MAGIC);
    CHECK(second.config.unstable_magic == 0);
    CHECK(first.bus.read == test_read && first.bus.write == test_write && first.bus.peek == NULL);
    CHECK(first.regs.a == 0 && first.regs.x == 0 && first.regs.y == 0);
    CHECK(first.regs.sp == 0 && first.regs.pc == 0 && first.regs.p == UINT8_C(0x24));
    CHECK(first.work_addr == 0 && first.unindexed_addr == 0 && first.opcode == 0 && first.step == 0);
    CHECK(first.carried_data == 0 && first.initialized);
    CHECK(first.cycles == 0 && !first.jammed && first.rdy);
    CHECK(!first.reset_pending && !first.irq && !first.nmi && !first.nmi_latched && !first.so);
    CHECK(m6502_get_registers(&first, &registers) == M6502_OK);
    CHECK(registers.a == 0 && registers.x == 0 && registers.y == 0);
    CHECK(registers.sp == 0 && registers.pc == 0 && registers.p == UINT8_C(0x24));
    CHECK(m6502_get_status(&first, &status) == M6502_OK);
    CHECK(status == UINT8_C(0x24));
    CHECK(m6502_get_cycle_count(&first, &cycles) == M6502_OK && cycles == 0);
    CHECK(m6502_is_jammed(&first, &jammed) == M6502_OK && !jammed);

    first.regs.p = UINT8_C(0xD5);
    CHECK(m6502_get_registers(&first, &registers) == M6502_OK);
    CHECK(registers.p == UINT8_C(0xE5) && first.regs.p == UINT8_C(0xD5));
    CHECK(m6502_get_status(&first, &status) == M6502_OK && status == UINT8_C(0xE5));
    first.regs.p = UINT8_C(0x24);

    CHECK(m6502_set_irq_line(&first, true) == M6502_OK);
    CHECK(m6502_set_nmi_line(&first, true) == M6502_OK);
    CHECK(m6502_set_rdy_line(&first, false) == M6502_OK);
    CHECK(m6502_set_so_line(&first, true) == M6502_OK);
    CHECK(first.irq && first.nmi && first.nmi_latched && !first.rdy && first.so);
    CHECK(!second.irq && !second.nmi && !second.nmi_latched && second.rdy && !second.so);

    first.nmi_latched = false;
    CHECK(m6502_set_nmi_line(&first, true) == M6502_OK);
    CHECK(!first.nmi_latched);
    CHECK(m6502_set_nmi_line(&first, false) == M6502_OK);
    CHECK(m6502_set_nmi_line(&first, true) == M6502_OK);
    CHECK(first.nmi_latched);
    return true;
}

bool test_invalid_initialization_and_outputs(void) {
    m6502_bus_t bus = { .read = test_read, .write = test_write };
    m6502_bus_t missing_read = bus;
    m6502_bus_t missing_write = bus;
    m6502_t cpu;
    m6502_t empty = { 0 };
    m6502_registers_t registers = { .a = 1, .x = 2, .y = 3, .sp = 4, .pc = 5, .p = 6 };
    m6502_cycle_info_t cycle = { .cycle = 91, .addr = UINT16_C(0x1234) };
    m6502_tick_result_t tick_result = M6502_TICK_JAMMED;
    uint8_t status = UINT8_C(0xA5);
    uint64_t cycles = UINT64_C(0x12345678);
    bool jammed = true;

    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.config.unstable_magic = UINT8_C(0x42);
    cpu.regs.a = UINT8_C(0x99);
    cpu.cycles = 7;
    missing_read.read = NULL;
    missing_write.write = NULL;

    CHECK(m6502_init(NULL, &bus, NULL) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_init(&cpu, NULL, NULL) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_init(&cpu, &missing_read, NULL) == M6502_ERROR_INVALID_BUS);
    CHECK(m6502_init(&cpu, &missing_write, NULL) == M6502_ERROR_INVALID_BUS);
    CHECK(cpu.initialized && cpu.config.unstable_magic == UINT8_C(0x42));
    CHECK(cpu.regs.a == UINT8_C(0x99) && cpu.cycles == 7);

    CHECK(m6502_get_registers(&empty, &registers) == M6502_ERROR_NOT_INITIALIZED);
    CHECK(registers.a == 1 && registers.x == 2 && registers.y == 3);
    CHECK(registers.sp == 4 && registers.pc == 5 && registers.p == 6);
    CHECK(m6502_get_status(&empty, &status) == M6502_ERROR_NOT_INITIALIZED);
    CHECK(status == UINT8_C(0xA5));
    CHECK(m6502_get_cycle_count(&empty, &cycles) == M6502_ERROR_NOT_INITIALIZED);
    CHECK(cycles == UINT64_C(0x12345678));
    CHECK(m6502_is_jammed(&empty, &jammed) == M6502_ERROR_NOT_INITIALIZED);
    CHECK(jammed);
    CHECK(m6502_set_irq_line(&empty, true) == M6502_ERROR_NOT_INITIALIZED);
    CHECK(m6502_reset(&empty) == M6502_ERROR_NOT_INITIALIZED);
    CHECK(m6502_tick(&empty, &cycle, &tick_result) == M6502_ERROR_NOT_INITIALIZED);
    CHECK(cycle.cycle == 91 && cycle.addr == UINT16_C(0x1234));
    CHECK(tick_result == M6502_TICK_JAMMED);

    CHECK(m6502_get_status(&cpu, NULL) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_get_cycle_count(NULL, &cycles) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(cycles == UINT64_C(0x12345678));
    CHECK(m6502_tick(&cpu, &cycle, NULL) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(cycle.cycle == 91 && cycle.addr == UINT16_C(0x1234));
    return true;
}

bool test_bus_spy_records_accesses(void) {
    m6502_test_bus_t spy;
    m6502_test_bus_event_t trace[2];
    m6502_bus_t bus;
    uint8_t data;

    CHECK(m6502_test_bus_init(&spy, trace, 2));
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[UINT16_C(0x8000)] = UINT8_C(0xA9);

    data = bus.read(bus.context, UINT16_C(0x8000), M6502_ACCESS_OPCODE_FETCH);
    CHECK(data == UINT8_C(0xA9));
    CHECK(spy.trace_count == 1 && spy.cycles == 1 && !spy.overflow);
    CHECK(trace[0].cycle == 1 && trace[0].addr == UINT16_C(0x8000));
    CHECK(trace[0].data == UINT8_C(0xA9) && trace[0].rw == M6502_BUS_READ);
    CHECK(trace[0].access == M6502_ACCESS_OPCODE_FETCH && trace[0].sync);

    bus.write(bus.context, UINT16_C(0x0002), UINT8_C(0x5A), M6502_ACCESS_DATA);
    CHECK(spy.trace_count == 2 && spy.cycles == 2 && !spy.overflow);
    CHECK(trace[1].cycle == 2 && trace[1].addr == UINT16_C(0x0002));
    CHECK(trace[1].data == UINT8_C(0x5A) && trace[1].rw == M6502_BUS_WRITE);
    CHECK(trace[1].access == M6502_ACCESS_DATA && !trace[1].sync);
    CHECK(spy.memory[UINT16_C(0x0002)] == UINT8_C(0x5A));

    CHECK(bus.peek(bus.context, UINT16_C(0x0002)) == UINT8_C(0x5A));
    CHECK(spy.trace_count == 2 && spy.cycles == 2);

    data = bus.read(bus.context, UINT16_C(0x8000), M6502_ACCESS_DUMMY);
    CHECK(data == UINT8_C(0xA9));
    CHECK(spy.overflow && spy.trace_count == 2 && spy.cycles == 3);
    return true;
}

bool test_reset_sequence(void) {
    const uint16_t reset_addrs[] = { UINT16_C(0x3456), UINT16_C(0x3456), UINT16_C(0x0100),
                                     UINT16_C(0x01FF), UINT16_C(0x01FE), UINT16_C(0xFFFC),
                                     UINT16_C(0xFFFD) };
    const uint8_t reset_data[] = { UINT8_C(0xAA), UINT8_C(0xAA), 0, 0, 0,
                                   UINT8_C(0x34), UINT8_C(0x12) };
    const m6502_access_kind_t reset_access[] = { M6502_ACCESS_DUMMY, M6502_ACCESS_DUMMY,
                                                 M6502_ACCESS_STACK, M6502_ACCESS_STACK,
                                                 M6502_ACCESS_STACK, M6502_ACCESS_VECTOR,
                                                 M6502_ACCESS_VECTOR };
    m6502_test_bus_t spy;
    m6502_test_bus_event_t trace[8];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_cycle_info_t cycle;
    m6502_registers_t registers;
    m6502_tick_result_t result;
    size_t i;

    CHECK(m6502_test_bus_init(&spy, trace, 8));
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[UINT16_C(0x3456)] = UINT8_C(0xAA);
    spy.memory[UINT16_C(0xFFFC)] = UINT8_C(0x34);
    spy.memory[UINT16_C(0xFFFD)] = UINT8_C(0x12);
    spy.memory[UINT16_C(0x1234)] = UINT8_C(0xA9);
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);

    cpu.regs.a = UINT8_C(0x11);
    cpu.regs.x = UINT8_C(0x22);
    cpu.regs.y = UINT8_C(0x33);
    cpu.regs.pc = UINT16_C(0x3456);
    cpu.regs.p = UINT8_C(0xEB);
    cpu.jammed = true;
    cpu.nmi_latched = true;
    CHECK(m6502_reset(&cpu) == M6502_OK);
    CHECK(cpu.reset_pending && !cpu.jammed && !cpu.nmi_latched);
    CHECK(cpu.cycles == 0 && spy.cycles == 0 && spy.trace_count == 0);

    for (i = 0; i < 7; ++i) {
        CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
        CHECK(cycle.cycle == i + 1);
        CHECK(cycle.addr == reset_addrs[i] && cycle.data == reset_data[i]);
        CHECK(cycle.rw == M6502_BUS_READ && cycle.access == reset_access[i]);
        CHECK(!cycle.sync && !cycle.held);
        CHECK(result == (i == 6 ? M6502_TICK_RESET_COMPLETE : M6502_TICK_PROGRESS));
        CHECK(trace[i].cycle == cycle.cycle && trace[i].addr == cycle.addr);
        CHECK(trace[i].data == cycle.data && trace[i].rw == cycle.rw);
        CHECK(trace[i].access == cycle.access && trace[i].sync == cycle.sync);
    }

    CHECK(!cpu.reset_pending && cpu.cycles == 7 && spy.trace_count == 7 && !spy.overflow);
    CHECK(m6502_get_registers(&cpu, &registers) == M6502_OK);
    CHECK(registers.a == UINT8_C(0x11) && registers.x == UINT8_C(0x22));
    CHECK(registers.y == UINT8_C(0x33) && registers.sp == UINT8_C(0xFD));
    CHECK(registers.pc == UINT16_C(0x1234) && registers.p == UINT8_C(0xEF));

    CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
    CHECK(cycle.cycle == 8 && cycle.addr == UINT16_C(0x1234));
    CHECK(cycle.data == UINT8_C(0xA9) && cycle.rw == M6502_BUS_READ);
    CHECK(cycle.access == M6502_ACCESS_OPCODE_FETCH && cycle.sync && !cycle.held);
    CHECK(result == M6502_TICK_PROGRESS && cpu.opcode == UINT8_C(0xA9));
    CHECK(cpu.regs.pc == UINT16_C(0x1235));
    CHECK(trace[7].cycle == 8 && trace[7].addr == UINT16_C(0x1234));
    CHECK(trace[7].sync && trace[7].access == M6502_ACCESS_OPCODE_FETCH);
    return true;
}

bool test_rdy_holds_reads(void) {
    m6502_test_bus_t spy;
    m6502_test_bus_event_t trace[24];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_cycle_info_t held;
    m6502_cycle_info_t cycle;
    m6502_tick_result_t result;
    int step;
    int i;

    CHECK(m6502_test_bus_init(&spy, trace, 24));
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[UINT16_C(0xFFFC)] = UINT8_C(0x34);
    spy.memory[UINT16_C(0xFFFD)] = UINT8_C(0x12);
    spy.memory[UINT16_C(0x1234)] = UINT8_C(0xA9);
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    CHECK(m6502_reset(&cpu) == M6502_OK);

    /* Hold each reset read for two ticks, then let it through. */
    for (step = 0; step < 7; ++step) {
        const m6502_registers_t before = cpu.regs;

        CHECK(m6502_set_rdy_line(&cpu, false) == M6502_OK);
        for (i = 0; i < 2; ++i) {
            CHECK(m6502_tick(&cpu, &held, &result) == M6502_OK);
            CHECK(held.held && result == M6502_TICK_PROGRESS);
            CHECK(cpu.regs.sp == before.sp && cpu.regs.pc == before.pc);
        }
        CHECK(m6502_set_rdy_line(&cpu, true) == M6502_OK);
        CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
        CHECK(!cycle.held && cycle.addr == held.addr && cycle.access == held.access);
        CHECK(result == (step == 6 ? M6502_TICK_RESET_COMPLETE : M6502_TICK_PROGRESS));
    }
    CHECK(cpu.regs.sp == UINT8_C(0xFD) && cpu.regs.pc == UINT16_C(0x1234));
    CHECK(cpu.cycles == 21);

    CHECK(m6502_set_rdy_line(&cpu, false) == M6502_OK);
    CHECK(m6502_tick(&cpu, &held, &result) == M6502_OK);
    CHECK(held.held && held.sync && held.addr == UINT16_C(0x1234));
    CHECK(cpu.regs.pc == UINT16_C(0x1234) && cpu.opcode == 0);
    CHECK(m6502_set_rdy_line(&cpu, true) == M6502_OK);
    CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);
    CHECK(cpu.regs.pc == UINT16_C(0x1235) && cpu.opcode == UINT8_C(0xA9));
    /* 21 reset ticks, then the held fetch and its repeat. */
    CHECK(spy.trace_count == 23 && !spy.overflow);
    return true;
}

bool test_fetch_starts_an_instruction(void) {
    m6502_test_bus_t spy;
    m6502_test_bus_event_t trace[16];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_cycle_info_t cycle;
    m6502_tick_result_t result;
    int i;

    CHECK(m6502_test_bus_init(&spy, trace, 16));
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[UINT16_C(0x8000)] = UINT8_C(0x8B);
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs.pc = UINT16_C(0x8000);

    CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
    CHECK(spy.trace_count == 1 && spy.cycles == 1 && cpu.cycles == 1);
    CHECK(trace[0].addr == UINT16_C(0x8000) && trace[0].data == UINT8_C(0x8B));
    CHECK(trace[0].rw == M6502_BUS_READ && trace[0].sync);
    CHECK(trace[0].access == M6502_ACCESS_OPCODE_FETCH && cycle.sync);
    CHECK(result == M6502_TICK_PROGRESS);
    CHECK(cpu.regs.pc == UINT16_C(0x8001) && cpu.opcode == UINT8_C(0x8B) && cpu.step == 1);

    /* Reset abandons the instruction, and a fetch follows the seven reset cycles. */
    CHECK(m6502_reset(&cpu) == M6502_OK);
    for (i = 0; i < 8; ++i) {
        CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
    }
    CHECK(cycle.sync && cpu.step == 1 && spy.trace_count == 9 && !spy.overflow);
    return true;
}

bool test_nop_completes_in_two_cycles(void) {
    /* The first NOP sits at $FFFF so that its second cycle wraps to $0000. */
    const uint16_t addrs[] = { UINT16_C(0xFFFF), UINT16_C(0x0000), UINT16_C(0x0000),
                               UINT16_C(0x0001) };
    const uint8_t data[] = { UINT8_C(0xEA), UINT8_C(0xEA), UINT8_C(0xEA), UINT8_C(0x55) };
    const m6502_access_kind_t access[] = { M6502_ACCESS_OPCODE_FETCH, M6502_ACCESS_DUMMY,
                                           M6502_ACCESS_OPCODE_FETCH, M6502_ACCESS_DUMMY };
    m6502_test_bus_t spy;
    m6502_test_bus_event_t trace[4];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_cycle_info_t cycle;
    m6502_registers_t before;
    m6502_registers_t after;
    m6502_tick_result_t result;
    size_t i;

    CHECK(m6502_test_bus_init(&spy, trace, 4));
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[UINT16_C(0xFFFF)] = UINT8_C(0xEA);
    spy.memory[UINT16_C(0x0000)] = UINT8_C(0xEA);
    spy.memory[UINT16_C(0x0001)] = UINT8_C(0x55);
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs.a = UINT8_C(0x11);
    cpu.regs.x = UINT8_C(0x22);
    cpu.regs.y = UINT8_C(0x33);
    cpu.regs.sp = UINT8_C(0x44);
    cpu.regs.pc = UINT16_C(0xFFFF);
    CHECK(m6502_get_registers(&cpu, &before) == M6502_OK);

    for (i = 0; i < 4; ++i) {
        CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
        CHECK(cycle.cycle == i + 1 && cycle.addr == addrs[i] && cycle.data == data[i]);
        CHECK(cycle.rw == M6502_BUS_READ && cycle.access == access[i] && !cycle.held);
        CHECK(cycle.sync == (access[i] == M6502_ACCESS_OPCODE_FETCH));
        CHECK(result == (i % 2 == 1 ? M6502_TICK_INSTRUCTION_COMPLETE : M6502_TICK_PROGRESS));
        CHECK(trace[i].cycle == cycle.cycle && trace[i].addr == cycle.addr);
        CHECK(trace[i].data == cycle.data && trace[i].rw == cycle.rw);
        CHECK(trace[i].access == cycle.access && trace[i].sync == cycle.sync);
    }

    CHECK(spy.trace_count == 4 && !spy.overflow && cpu.cycles == 4);
    CHECK(m6502_get_registers(&cpu, &after) == M6502_OK);
    CHECK(after.a == before.a && after.x == before.x && after.y == before.y);
    CHECK(after.sp == before.sp && after.p == before.p && after.pc == UINT16_C(0x0001));
    return true;
}

/*
 * Registers can be set where an instruction ends, and only there: the next instruction then runs
 * from the new values, P comes back normalized, and a refusal changes nothing.
 */
bool test_set_registers(void) {
    static m6502_test_bus_t spy;
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_registers_t set = { .a = 0x55, .x = 0x66, .y = 0x77, .sp = 0xF0, .pc = 0x8000, .p = 0x1F };
    m6502_registers_t got;
    m6502_registers_t before;
    m6502_step_result_t step;
    m6502_cycle_info_t cycle;
    m6502_tick_result_t result;

    CHECK(m6502_test_bus_init(&spy, NULL, 0));
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[UINT16_C(0x8000)] = 0xA9; /* LDA #$22 */
    spy.memory[UINT16_C(0x8001)] = 0x22;
    spy.memory[UINT16_C(0x8002)] = 0x02; /* JAM */
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);

    CHECK(m6502_set_registers(NULL, &set) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_set_registers(&cpu, NULL) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_set_registers(&(m6502_t){ 0 }, &set) == M6502_ERROR_NOT_INITIALIZED);

    CHECK(m6502_set_registers(&cpu, &set) == M6502_OK);
    CHECK(m6502_get_registers(&cpu, &got) == M6502_OK);
    CHECK(got.a == 0x55 && got.x == 0x66 && got.y == 0x77 && got.sp == 0xF0 && got.pc == 0x8000);
    CHECK(got.p == 0x2F); /* B is dropped and U is set */

    /* In the middle of an instruction nothing changes, and the instruction goes on. */
    CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK && cycle.sync && cycle.addr == 0x8000);
    CHECK(m6502_get_registers(&cpu, &before) == M6502_OK);
    set.a = 0x99;
    CHECK(m6502_set_registers(&cpu, &set) == M6502_ERROR_NOT_BETWEEN_INSTRUCTIONS);
    CHECK(m6502_get_registers(&cpu, &got) == M6502_OK);
    CHECK(memcmp(&got, &before, sizeof got) == 0);
    CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
    CHECK(result == M6502_TICK_INSTRUCTION_COMPLETE);
    CHECK(m6502_get_registers(&cpu, &got) == M6502_OK);
    CHECK(got.a == 0x22 && got.x == 0x66 && got.pc == 0x8002);

    /* A pending reset and a jam refuse too. */
    CHECK(m6502_reset(&cpu) == M6502_OK);
    CHECK(m6502_set_registers(&cpu, &set) == M6502_ERROR_NOT_BETWEEN_INSTRUCTIONS);
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs.pc = 0x8002;
    CHECK(m6502_step_instruction(&cpu, &step) == M6502_OK && step.outcome == M6502_STEP_JAMMED);
    CHECK(m6502_set_registers(&cpu, &set) == M6502_ERROR_NOT_BETWEEN_INSTRUCTIONS);
    return true;
}

bool test_rdy_holds_the_nop_dummy_read(void) {
    m6502_test_bus_t spy;
    m6502_test_bus_event_t trace[4];
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_cycle_info_t cycle;
    m6502_tick_result_t result;
    int i;

    CHECK(m6502_test_bus_init(&spy, trace, 4));
    bus = m6502_test_bus_callbacks(&spy);
    spy.memory[UINT16_C(0x8000)] = UINT8_C(0xEA);
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    cpu.regs.pc = UINT16_C(0x8000);
    CHECK(m6502_tick(&cpu, NULL, &result) == M6502_OK);

    CHECK(m6502_set_rdy_line(&cpu, false) == M6502_OK);
    for (i = 0; i < 2; ++i) {
        CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
        CHECK(cycle.held && !cycle.sync && cycle.addr == UINT16_C(0x8001));
        CHECK(cycle.access == M6502_ACCESS_DUMMY && result == M6502_TICK_PROGRESS);
    }
    CHECK(m6502_set_rdy_line(&cpu, true) == M6502_OK);
    CHECK(m6502_tick(&cpu, &cycle, &result) == M6502_OK);
    CHECK(!cycle.held && cycle.addr == UINT16_C(0x8001));
    CHECK(result == M6502_TICK_INSTRUCTION_COMPLETE);
    CHECK(cpu.regs.pc == UINT16_C(0x8001) && cpu.cycles == 4);
    CHECK(spy.trace_count == 4 && !spy.overflow);
    return true;
}

/* Two identical machines about to reset into a run of NOPs at $8000. */
static bool init_nop_machine(m6502_t* cpu, m6502_test_bus_t* spy, m6502_test_bus_event_t* trace,
                             size_t capacity) {
    m6502_bus_t bus;

    CHECK(m6502_test_bus_init(spy, trace, capacity));
    bus = m6502_test_bus_callbacks(spy);
    spy->memory[UINT16_C(0xFFFD)] = UINT8_C(0x80);
    spy->memory[UINT16_C(0x8000)] = UINT8_C(0xEA);
    spy->memory[UINT16_C(0x8001)] = UINT8_C(0xEA);
    spy->memory[UINT16_C(0x8002)] = UINT8_C(0xEA);
    CHECK(m6502_init(cpu, &bus, NULL) == M6502_OK);
    CHECK(m6502_reset(cpu) == M6502_OK);
    return true;
}

typedef struct {
    uint64_t calls;
    uint64_t stop_at; /* the call, counting from 1, that returns true */
    bool saw_sync_at_8001;
} stop_probe_t;

static bool stop_at_call(void* context, const m6502_cycle_info_t* cycle,
                         m6502_tick_result_t result) {
    stop_probe_t* probe = context;

    (void)result;
    ++probe->calls;
    if (cycle->sync && cycle->addr == UINT16_C(0x8001)) {
        probe->saw_sync_at_8001 = true;
    }
    return probe->calls == probe->stop_at;
}

bool test_run_until_ends_after_the_stopping_cycle(void) {
    static m6502_test_bus_t spy;
    static m6502_test_bus_t ticked_spy;
    m6502_test_bus_event_t trace[16];
    m6502_test_bus_event_t ticked_trace[16];
    m6502_t cpu;
    m6502_t ticked;
    m6502_tick_result_t result;
    stop_probe_t probe = {0};
    uint64_t cycles = 99;
    bool stopped = true;
    int i;

    /* Never stopping is the same as m6502_run: the whole budget, not stopped, one call a cycle. */
    CHECK(init_nop_machine(&cpu, &spy, trace, 16));
    CHECK(m6502_run_until(&cpu, 0, stop_at_call, &probe, &cycles, &stopped) == M6502_OK);
    CHECK(cycles == 0 && !stopped && probe.calls == 0 && cpu.cycles == 0);
    CHECK(m6502_run_until(&cpu, 9, stop_at_call, &probe, &cycles, &stopped) == M6502_OK);
    CHECK(cycles == 9 && !stopped && probe.calls == 9 && cpu.cycles == 9);

    /* The stopping cycle is run and counted, and the next call carries on. The reset takes seven
       cycles, so the opcode fetch at $8001 is the tenth. */
    CHECK(init_nop_machine(&cpu, &spy, trace, 16));
    CHECK(init_nop_machine(&ticked, &ticked_spy, ticked_trace, 16));
    probe = (stop_probe_t){.stop_at = 4};
    CHECK(m6502_run_until(&cpu, 100, stop_at_call, &probe, &cycles, &stopped) == M6502_OK);
    CHECK(cycles == 4 && stopped && probe.calls == 4 && cpu.cycles == 4);
    probe = (stop_probe_t){.stop_at = 100};
    CHECK(m6502_run_until(&cpu, 6, stop_at_call, &probe, &cycles, &stopped) == M6502_OK);
    CHECK(cycles == 6 && !stopped && probe.saw_sync_at_8001 && cpu.cycles == 10);
    for (i = 0; i < 10; ++i) {
        CHECK(m6502_tick(&ticked, NULL, &result) == M6502_OK);
    }
    CHECK(same_trace(&spy, &ticked_spy) && cpu.step == ticked.step);

    /* Stopping on the last cycle of the budget counts as stopped. */
    probe = (stop_probe_t){.stop_at = 3};
    CHECK(m6502_run_until(&cpu, 3, stop_at_call, &probe, &cycles, &stopped) == M6502_OK);
    CHECK(cycles == 3 && stopped);

    /* Bad arguments change nothing. */
    cycles = 99;
    stopped = true;
    CHECK(m6502_run_until(NULL, 1, stop_at_call, &probe, &cycles, &stopped) ==
          M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_run_until(&cpu, 1, NULL, &probe, &cycles, &stopped) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_run_until(&cpu, 1, stop_at_call, &probe, NULL, &stopped) ==
          M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_run_until(&cpu, 1, stop_at_call, &probe, &cycles, NULL) ==
          M6502_ERROR_NULL_ARGUMENT);
    CHECK(cycles == 99 && stopped);
    return true;
}

bool test_run_consumes_exactly_the_budget(void) {
    static m6502_test_bus_t ticked_spy;
    static m6502_test_bus_t run_spy;
    m6502_test_bus_event_t ticked_trace[16];
    m6502_test_bus_event_t run_trace[16];
    m6502_t ticked;
    m6502_t run;
    m6502_tick_result_t result;
    uint64_t cycles = 99;
    int i;

    CHECK(init_nop_machine(&ticked, &ticked_spy, ticked_trace, 16));
    CHECK(init_nop_machine(&run, &run_spy, run_trace, 16));
    for (i = 0; i < 13; ++i) {
        CHECK(m6502_tick(&ticked, NULL, &result) == M6502_OK);
    }

    CHECK(m6502_run(&run, 0, &cycles) == M6502_OK && cycles == 0);
    CHECK(run_spy.trace_count == 0 && run.cycles == 0 && run.reset_pending);
    /* Budgets that stop inside the reset sequence and then inside a NOP. */
    CHECK(m6502_run(&run, 3, &cycles) == M6502_OK && cycles == 3 && run.cycles == 3);
    CHECK(m6502_run(&run, 5, &cycles) == M6502_OK && cycles == 5 && run.step == 1);
    CHECK(m6502_run(&run, 5, &cycles) == M6502_OK && cycles == 5 && run.cycles == 13);
    CHECK(same_trace(&ticked_spy, &run_spy));
    CHECK(run.regs.pc == ticked.regs.pc && run.step == ticked.step);

    /* RDY-held reads count against the budget like any other cycle. */
    CHECK(m6502_set_rdy_line(&run, false) == M6502_OK);
    CHECK(m6502_run(&run, 3, &cycles) == M6502_OK && cycles == 3 && run.cycles == 16);
    CHECK(run_spy.trace_count == 16 && !run_spy.overflow && run.regs.pc == ticked.regs.pc);
    return true;
}

bool test_step_stops_at_boundaries(void) {
    static m6502_test_bus_t ticked_spy;
    static m6502_test_bus_t step_spy;
    m6502_test_bus_event_t ticked_trace[12];
    m6502_test_bus_event_t step_trace[12];
    m6502_t ticked;
    m6502_t stepped;
    m6502_tick_result_t result;
    m6502_step_result_t step;
    int i;

    CHECK(init_nop_machine(&ticked, &ticked_spy, ticked_trace, 12));
    CHECK(init_nop_machine(&stepped, &step_spy, step_trace, 12));
    for (i = 0; i < 11; ++i) {
        CHECK(m6502_tick(&ticked, NULL, &result) == M6502_OK);
    }

    CHECK(m6502_step_instruction(&stepped, &step) == M6502_OK);
    CHECK(step.cycles == 7 && step.outcome == M6502_STEP_INTERRUPT_COMPLETE);
    CHECK(m6502_step_instruction(&stepped, &step) == M6502_OK);
    CHECK(step.cycles == 2 && step.outcome == M6502_STEP_INSTRUCTION_COMPLETE);
    /* A step that starts mid-instruction counts only the remaining cycles. */
    CHECK(m6502_tick(&stepped, NULL, &result) == M6502_OK);
    CHECK(m6502_step_instruction(&stepped, &step) == M6502_OK);
    CHECK(step.cycles == 1 && step.outcome == M6502_STEP_INSTRUCTION_COMPLETE);
    CHECK(same_trace(&ticked_spy, &step_spy));
    CHECK(stepped.regs.pc == UINT16_C(0x8002) && stepped.cycles == 11);

    /* Nothing sets JAM yet (plan step 9.4), so force it: no cycle may be consumed. */
    stepped.jammed = true;
    CHECK(m6502_step_instruction(&stepped, &step) == M6502_OK);
    CHECK(step.cycles == 0 && step.outcome == M6502_STEP_JAMMED);
    CHECK(step_spy.trace_count == 11 && stepped.cycles == 11);
    return true;
}

bool test_wrapper_errors_leave_outputs(void) {
    static m6502_test_bus_t spy;
    m6502_bus_t bus;
    m6502_t cpu;
    m6502_t empty = { 0 };
    m6502_step_result_t step = { .cycles = 91, .outcome = M6502_STEP_JAMMED };
    uint64_t cycles = 91;

    CHECK(m6502_test_bus_init(&spy, NULL, 0));
    bus = m6502_test_bus_callbacks(&spy);
    CHECK(m6502_init(&cpu, &bus, NULL) == M6502_OK);
    CHECK(m6502_step_instruction(NULL, &step) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_step_instruction(&cpu, NULL) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_step_instruction(&empty, &step) == M6502_ERROR_NOT_INITIALIZED);
    CHECK(m6502_run(NULL, 1, &cycles) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_run(&cpu, 1, NULL) == M6502_ERROR_NULL_ARGUMENT);
    CHECK(m6502_run(&empty, 0, &cycles) == M6502_ERROR_NOT_INITIALIZED);
    CHECK(cpu.cycles == 0);

    /* A corrupted step is the one failure inside a tick; the wrappers pass it through. */
    cpu.reset_pending = true;
    cpu.step = 7;
    CHECK(m6502_step_instruction(&cpu, &step) == M6502_ERROR_INVALID_STATE);
    CHECK(m6502_run(&cpu, 1, &cycles) == M6502_ERROR_INVALID_STATE);
    CHECK(step.cycles == 91 && step.outcome == M6502_STEP_JAMMED && cycles == 91);
    CHECK(cpu.cycles == 0);
    return true;
}

static bool (*const tests[])(void) = {
    test_initialization_and_getters,
    test_invalid_initialization_and_outputs,
    test_bus_spy_records_accesses,
    test_reset_sequence,
    test_rdy_holds_reads,
    test_opcode_table,
    test_disassembly,
    test_trace_formatting,
    test_fetch_starts_an_instruction,
    test_nop_completes_in_two_cycles,
    test_rdy_holds_the_nop_dummy_read,
    test_run_consumes_exactly_the_budget,
    test_run_until_ends_after_the_stopping_cycle,
    test_step_stops_at_boundaries,
    test_wrapper_errors_leave_outputs,
    test_immediate_loads,
    test_memory_loads,
    test_logic,
    test_compares,
    test_stack_push,
    test_stack_pull,
    test_jumps,
    test_subroutines,
    test_brk_and_rti,
    test_rdy_on_every_read_cycle,
    test_irq_entry_and_polling,
    test_nmi_entry,
    test_branch_polling,
    test_nmi_during_an_interrupt_sequence,
    test_interrupts_with_rdy,
    test_so_sets_v,
    test_control_sequences_together,
    test_so_edge_only_and_no_extra_cycle,
    test_interrupt_results_and_reset,
    test_binary_arithmetic,
    test_decimal_arithmetic,
    test_decimal_arithmetic_exhaustively,
    test_decimal_disabled,
    test_set_registers,
    test_implied_instructions,
    test_stores,
    test_memory_modify,
    test_modify_and_combine,
    test_combined_register_opcodes,
    test_unofficial_nops,
    test_unstable_reads,
    test_masked_stores,
    test_masked_stores_after_an_rdy_stall,
    test_nmi_edge_during_reset,
    test_snapshot_round_trip,
    test_snapshot_rejects_impossible_states,
    test_accepted_random_snapshots_run_safely,
    test_quiet_held_reads,
    test_quiet_held_cpu_still_writes,
    test_jam,
    test_reset_at_every_cycle,
    test_accumulator_modify,
    test_branch_conditions,
    test_branch_offsets,
    test_branch_page_crossing,
    test_documented_memory_operations_are_complete,
    test_bit,
    test_indexed_loads,
    test_indirect_lda,
    test_indexed_reads_at_page_boundaries,
};

int main(void) {
    size_t i;

    for (i = 0; i < sizeof tests / sizeof tests[0]; ++i) {
        if (!tests[i]()) {
            return 1;
        }
    }
    return 0;
}
