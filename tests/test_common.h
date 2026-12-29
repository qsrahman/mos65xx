/* What the test files share: the CHECK macro, the test runner, and common helpers. */
#ifndef TEST_COMMON_H
#define TEST_COMMON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <m6502.h>

#include "test_bus.h"

#define CHECK(expression)                                                    \
    do {                                                                     \
        if (!(expression)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); \
            return false;                                                    \
        }                                                                    \
    } while (0)

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

typedef bool (*test_fn)(void);

/* Runs the tests in order and stops at the first failure; true if all passed. */
bool run_tests(const test_fn* tests, size_t count);

/* Each test file runs its own tests; main in test_main.c runs them all. */
bool run_main_tests(void);
bool run_cpu_tests(void);
bool run_reads_tests(void);
bool run_writes_tests(void);
bool run_arithmetic_tests(void);
bool run_stack_tests(void);
bool run_interrupts_tests(void);
bool run_snapshot_tests(void);

/* Helpers in test_common.c. */
bool same_trace(const m6502_test_bus_t* first, const m6502_test_bus_t* second);
m6502_registers_t immediate_start(uint8_t p);
bool check_immediate(uint8_t opcode, uint8_t operand, m6502_registers_t start,
                     m6502_registers_t want);
bool check_read(uint8_t opcode, uint16_t operand, uint16_t effective, uint8_t value,
                m6502_registers_t start, m6502_registers_t want);
bool check_memory_read(uint8_t opcode, uint16_t addr, uint8_t value, m6502_registers_t start,
                       m6502_registers_t want);
bool check_indirect(uint8_t immediate_opcode, uint8_t value, m6502_registers_t start,
                    m6502_registers_t want);
bool check_absolute_indexed(uint8_t immediate_opcode, uint8_t value, m6502_registers_t start,
                            m6502_registers_t want);
bool check_indirect_read(uint8_t opcode, uint8_t operand, uint16_t pointer, uint8_t value,
                         m6502_registers_t start, m6502_registers_t want);

#endif
