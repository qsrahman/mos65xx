#include <string.h>

#include "test_bus.h"

static void record_access(m6502_test_bus_t* spy, uint16_t addr, uint8_t data,
                          m6502_bus_direction_t rw, m6502_access_kind_t access) {
    m6502_test_bus_event_t* event;

    if (spy->cycles != UINT64_MAX) {
        spy->cycles += 1;
    } else {
        spy->overflow = true;
    }

    if (spy->trace_count >= spy->trace_capacity) {
        spy->overflow = true;
        return;
    }

    event = &spy->trace[spy->trace_count];
    event->cycle = spy->cycles;
    event->addr = addr;
    event->data = data;
    event->rw = rw;
    event->access = access;
    event->sync = access == M6502_ACCESS_OPCODE_FETCH;
    spy->trace_count += 1;
}

static uint8_t bus_read(void* context, uint16_t addr, m6502_access_kind_t access) {
    m6502_test_bus_t* spy = context;
    uint8_t data = spy->memory[addr];
    record_access(spy, addr, data, M6502_BUS_READ, access);
    return data;
}

static void bus_write(void* context, uint16_t addr, uint8_t data, m6502_access_kind_t access) {
    m6502_test_bus_t* spy = context;
    record_access(spy, addr, data, M6502_BUS_WRITE, access);
    spy->memory[addr] = data;
}

/* Not recorded: peek is a debugger access, not a bus cycle. */
static uint8_t bus_peek(void* context, uint16_t addr) {
    const m6502_test_bus_t* spy = context;
    return spy->memory[addr];
}

bool m6502_test_bus_init(m6502_test_bus_t* spy, m6502_test_bus_event_t* trace,
                         size_t trace_capacity) {
    if (spy == NULL || (trace_capacity != 0 && trace == NULL)) {
        return false;
    }

    memset(spy->memory, 0, sizeof(spy->memory));
    spy->trace = trace;
    spy->trace_capacity = trace_capacity;
    spy->trace_count = 0;
    spy->cycles = 0;
    spy->overflow = false;
    return true;
}

m6502_bus_t m6502_test_bus_callbacks(m6502_test_bus_t* spy) {
    m6502_bus_t bus;

    bus.context = spy;
    bus.read = bus_read;
    bus.write = bus_write;
    bus.peek = bus_peek;
    return bus;
}
