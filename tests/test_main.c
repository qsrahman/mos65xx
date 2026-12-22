#include <m6502.h>
#include <stdio.h>
#include <string.h>

#include "test_bus.h"

#define CHECK(expression)                                                    \
    do {                                                                     \
        if (!(expression)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); \
            return false;                                                    \
        }                                                                    \
    } while (0)

bool test_opcode_table(void); /* test_cpu.c */
bool test_snapshot_round_trip(void); /* test_snapshot.c */
bool test_snapshot_rejects_impossible_states(void);
bool test_accepted_random_snapshots_run_safely(void);
bool test_quiet_held_reads(void);
bool test_quiet_held_cpu_still_writes(void);
bool test_documented_opcodes(void);
bool test_disassembly(void);
bool test_trace_formatting(void);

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

static bool test_initialization_and_getters(void) {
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
    CHECK(first.addr == 0 && first.base == 0 && first.opcode == 0 && first.step == 0);
    CHECK(first.data == 0 && first.initialized);
    CHECK(first.cycles == 0 && !first.jammed && first.rdy);
    CHECK(!first.reset_pending && !first.irq && !first.nmi && !first.nmi_pending && !first.so);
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
    CHECK(first.irq && first.nmi && first.nmi_pending && !first.rdy && first.so);
    CHECK(!second.irq && !second.nmi && !second.nmi_pending && second.rdy && !second.so);

    first.nmi_pending = false;
    CHECK(m6502_set_nmi_line(&first, true) == M6502_OK);
    CHECK(!first.nmi_pending);
    CHECK(m6502_set_nmi_line(&first, false) == M6502_OK);
    CHECK(m6502_set_nmi_line(&first, true) == M6502_OK);
    CHECK(first.nmi_pending);
    return true;
}

static bool test_invalid_initialization_and_outputs(void) {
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

static bool test_bus_spy_records_accesses(void) {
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

static bool test_reset_sequence(void) {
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
    cpu.nmi_pending = true;
    CHECK(m6502_reset(&cpu) == M6502_OK);
    CHECK(cpu.reset_pending && !cpu.jammed && !cpu.nmi_pending);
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

static bool test_rdy_holds_reads(void) {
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

static bool test_fetch_starts_an_instruction(void) {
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

static bool test_nop_completes_in_two_cycles(void) {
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
static bool test_set_registers(void) {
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

static bool test_rdy_holds_the_nop_dummy_read(void) {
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

static bool same_trace(const m6502_test_bus_t* first, const m6502_test_bus_t* second) {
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

static bool test_run_consumes_exactly_the_budget(void) {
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

static bool test_step_stops_at_boundaries(void) {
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

static bool test_wrapper_errors_leave_outputs(void) {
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

/* The registers each immediate case starts from, at $8000. */
static m6502_registers_t immediate_start(uint8_t p) {
    const m6502_registers_t regs = { .a = UINT8_C(0x55),
                                     .x = UINT8_C(0x22),
                                     .y = UINT8_C(0x33),
                                     .sp = UINT8_C(0x44),
                                     .pc = UINT16_C(0x8000),
                                     .p = p };

    return regs;
}

/* Runs one two-cycle immediate instruction; want names every register but PC. */
static bool check_immediate(uint8_t opcode, uint8_t operand, m6502_registers_t start,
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

static bool test_immediate_loads(void) {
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

static bool test_rdy_holds_the_operand_fetch(void) {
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

/*
 * Runs one memory read at $8000. operand is the address in the instruction and effective the one
 * the data comes from; they differ only when indexed. want names every register but PC.
 */
static bool check_read(uint8_t opcode, uint16_t operand, uint16_t effective, uint8_t value,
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
static bool check_memory_read(uint8_t opcode, uint16_t addr, uint8_t value, m6502_registers_t start,
                              m6502_registers_t want) {
    return check_read(opcode, addr, addr, value, start, want);
}

static bool test_memory_loads(void) {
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

static bool test_indexed_loads(void) {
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
 * Runs one (zp,X) or (zp),Y read at $8000. pointer is the address stored in page zero: the data
 * address itself for (zp,X), and the base that Y is added to for (zp),Y.
 */
static bool check_indirect_read(uint8_t opcode, uint8_t operand, uint16_t pointer, uint8_t value,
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

/*
 * Audit of every documented indexed read, taken from the opcode table: each runs on both sides of
 * its boundary, with its full trace (so no dummy read is missing or extra) and its result.
 */
static bool test_indexed_reads_at_page_boundaries(void) {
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

/* The indirect forms of AND, ORA, EOR and CMP, including a page crossing for (zp),Y. */
static bool check_indirect(uint8_t immediate_opcode, uint8_t value, m6502_registers_t start,
                           m6502_registers_t want) {
    /* In these groups (zp,X) is 8 below the immediate opcode and (zp),Y is 8 above. */
    const uint8_t zp_x = (uint8_t)(immediate_opcode - 8);
    const uint8_t zp_y = (uint8_t)(immediate_opcode + 8);

    CHECK(check_indirect_read(zp_x, UINT8_C(0x10), UINT16_C(0x1234), value, start, want));
    CHECK(check_indirect_read(zp_y, UINT8_C(0x10), UINT16_C(0x1210), value, start, want));
    CHECK(check_indirect_read(zp_y, UINT8_C(0x10), UINT16_C(0x12F0), value, start, want));
    return true;
}

static bool test_indirect_lda(void) {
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

/* The absolute indexed forms of AND, ORA, EOR and CMP, without and with a page crossing. */
static bool check_absolute_indexed(uint8_t immediate_opcode, uint8_t value, m6502_registers_t start,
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

static bool test_logic(void) {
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

static bool test_compares(void) {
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

static bool test_bit(void) {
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
static bool test_documented_memory_operations_are_complete(void) {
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

static bool test_branch_conditions(void) {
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

static bool test_branch_offsets(void) {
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

static bool test_branch_page_crossing(void) {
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

static bool test_rdy_holds_the_branch_reads(void) {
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

static bool test_stores(void) {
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

static bool test_memory_modify(void) {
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
static bool test_modify_and_combine(void) {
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
static bool test_combined_register_opcodes(void) {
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
static bool test_unofficial_nops(void) {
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
static bool test_unstable_reads(void) {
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
static bool test_masked_stores_after_an_rdy_stall(void) {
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

static bool test_masked_stores(void) {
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
static bool test_jam(void) {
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
static bool test_reset_at_every_cycle(void) {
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

static bool test_accumulator_modify(void) {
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
static bool test_rdy_holds_reads_but_not_writes(void) {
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

static bool test_implied_instructions(void) {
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
        CHECK((cpu.regs.p & 0x01U) == (sum >= 0x100));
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

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static bool test_stack_push(void) {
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

static bool test_stack_pull(void) {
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

static bool test_jumps(void) {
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

static bool test_subroutines(void) {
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

static bool test_brk_and_rti(void) {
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
static bool test_rdy_during_stack_sequences(void) {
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
static bool test_rdy_on_every_read_cycle(void) {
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
    cpu.regs.p &= (uint8_t)~0x40U;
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
static bool test_control_sequences_together(void) {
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

static bool test_rdy_holds_the_zeropage_reads(void) {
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

static bool test_rdy_holds_the_indexed_reads(void) {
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

static bool test_rdy_holds_the_absolute_reads(void) {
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

int main(void) {
    if (!test_initialization_and_getters() || !test_invalid_initialization_and_outputs() ||
        !test_bus_spy_records_accesses() || !test_reset_sequence() || !test_rdy_holds_reads() ||
        !test_opcode_table() || !test_documented_opcodes() || !test_disassembly() ||
        !test_trace_formatting() || !test_fetch_starts_an_instruction() ||
        !test_nop_completes_in_two_cycles() || !test_rdy_holds_the_nop_dummy_read() ||
        !test_run_consumes_exactly_the_budget() || !test_step_stops_at_boundaries() ||
        !test_wrapper_errors_leave_outputs() || !test_immediate_loads() ||
        !test_rdy_holds_the_operand_fetch() || !test_memory_loads() || !test_logic() ||
        !test_compares() || !test_stack_push() || !test_stack_pull() || !test_jumps() ||
        !test_subroutines() || !test_brk_and_rti() || !test_rdy_during_stack_sequences() ||
        !test_rdy_on_every_read_cycle() || !test_irq_entry_and_polling() || !test_nmi_entry() ||
        !test_branch_polling() || !test_nmi_during_an_interrupt_sequence() ||
        !test_interrupts_with_rdy() || !test_so_sets_v() || !test_control_sequences_together() ||
        !test_so_edge_only_and_no_extra_cycle() || !test_interrupt_results_and_reset() ||
        !test_binary_arithmetic() || !test_decimal_arithmetic() ||
        !test_decimal_arithmetic_exhaustively() || !test_decimal_disabled() || !test_set_registers() || !test_implied_instructions() || !test_stores() ||
        !test_memory_modify() || !test_modify_and_combine() || !test_combined_register_opcodes() || !test_unofficial_nops() || !test_unstable_reads() || !test_masked_stores() || !test_masked_stores_after_an_rdy_stall() ||
        !test_nmi_edge_during_reset() || !test_snapshot_round_trip() ||
        !test_snapshot_rejects_impossible_states() || !test_accepted_random_snapshots_run_safely() ||
        !test_quiet_held_reads() || !test_quiet_held_cpu_still_writes() ||
        !test_jam() || !test_reset_at_every_cycle() || !test_accumulator_modify() ||
        !test_rdy_holds_reads_but_not_writes() || !test_branch_conditions() ||
        !test_branch_offsets() || !test_rdy_holds_the_branch_reads() ||
        !test_branch_page_crossing() || !test_documented_memory_operations_are_complete() ||
        !test_bit() || !test_rdy_holds_the_zeropage_reads() ||
        !test_rdy_holds_the_absolute_reads() || !test_indexed_loads() || !test_indirect_lda() ||
        !test_indexed_reads_at_page_boundaries() || !test_rdy_holds_the_indexed_reads()) {
        return 1;
    }
    return 0;
}
