#ifndef TEST_BUS_H
#define TEST_BUS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <m6502.h>

#define M6502_TEST_BUS_MEMORY_SIZE 65536U

typedef struct {
    /* One-based callback count; SYNC is derived from opcode-fetch access. */
    uint64_t cycle;
    uint16_t addr;
    uint8_t data;
    m6502_bus_direction_t rw;
    m6502_access_kind_t access;
    bool sync;
} m6502_test_bus_event_t;

typedef struct {
    uint8_t memory[M6502_TEST_BUS_MEMORY_SIZE];
    m6502_test_bus_event_t* trace;
    size_t trace_capacity;
    size_t trace_count;
    uint64_t cycles;
    bool overflow; /* Trace capacity or cycle count exhausted. */
} m6502_test_bus_t;

bool m6502_test_bus_init(m6502_test_bus_t* spy, m6502_test_bus_event_t* trace,
                         size_t trace_capacity);
m6502_bus_t m6502_test_bus_callbacks(m6502_test_bus_t* spy);

/* The documented opcodes and, of the others, those the core runs so far. */
static inline bool m6502_test_implemented(uint8_t opcode) {
    const m6502_opcode_info_t* info = m6502_get_opcode_info(opcode);

    if (!info->undocumented) {
        return true;
    }
    switch (info->op) {
        case M6502_OP_SLO:
        case M6502_OP_RLA:
        case M6502_OP_SRE:
        case M6502_OP_RRA:
        case M6502_OP_DCP:
        case M6502_OP_ISC:
            return true;
        default:
            return false;
    }
}

#endif
