/* What the test files share: the CHECK macro, the tests main runs, and common helpers. */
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

/* Tests in test_cpu.c and test_snapshot.c. */
bool test_opcode_table(void);
bool test_snapshot_round_trip(void);
bool test_snapshot_rejects_impossible_states(void);
bool test_accepted_random_snapshots_run_safely(void);
bool test_quiet_held_reads(void);
bool test_quiet_held_cpu_still_writes(void);
bool test_documented_opcodes(void);
bool test_disassembly(void);
bool test_trace_formatting(void);

/* test_main.c */
bool test_initialization_and_getters(void);
bool test_invalid_initialization_and_outputs(void);
bool test_bus_spy_records_accesses(void);
bool test_reset_sequence(void);
bool test_rdy_holds_reads(void);
bool test_fetch_starts_an_instruction(void);
bool test_nop_completes_in_two_cycles(void);
bool test_set_registers(void);
bool test_rdy_holds_the_nop_dummy_read(void);
bool test_run_consumes_exactly_the_budget(void);
bool test_step_stops_at_boundaries(void);
bool test_wrapper_errors_leave_outputs(void);

/* test_reads.c */
bool test_immediate_loads(void);
bool test_rdy_holds_the_operand_fetch(void);
bool test_memory_loads(void);
bool test_indexed_loads(void);
bool test_indexed_reads_at_page_boundaries(void);
bool test_indirect_lda(void);
bool test_logic(void);
bool test_compares(void);
bool test_bit(void);
bool test_documented_memory_operations_are_complete(void);
bool test_branch_conditions(void);
bool test_branch_offsets(void);
bool test_branch_page_crossing(void);
bool test_rdy_holds_the_branch_reads(void);
bool test_rdy_holds_the_zeropage_reads(void);
bool test_rdy_holds_the_indexed_reads(void);
bool test_rdy_holds_the_absolute_reads(void);

/* test_writes.c */
bool test_stores(void);
bool test_memory_modify(void);
bool test_modify_and_combine(void);
bool test_combined_register_opcodes(void);
bool test_unofficial_nops(void);
bool test_unstable_reads(void);
bool test_masked_stores_after_an_rdy_stall(void);
bool test_masked_stores(void);
bool test_jam(void);
bool test_reset_at_every_cycle(void);
bool test_accumulator_modify(void);
bool test_rdy_holds_reads_but_not_writes(void);
bool test_implied_instructions(void);

/* test_arithmetic.c */
bool test_binary_arithmetic(void);
bool test_decimal_arithmetic(void);
bool test_decimal_disabled(void);
bool test_decimal_arithmetic_exhaustively(void);

/* test_stack.c */
bool test_stack_push(void);
bool test_stack_pull(void);
bool test_jumps(void);
bool test_subroutines(void);
bool test_brk_and_rti(void);
bool test_rdy_during_stack_sequences(void);
bool test_rdy_on_every_read_cycle(void);
bool test_control_sequences_together(void);

/* test_interrupts.c */
bool test_nmi_edge_during_reset(void);
bool test_irq_entry_and_polling(void);
bool test_nmi_entry(void);
bool test_branch_polling(void);
bool test_nmi_during_an_interrupt_sequence(void);
bool test_interrupts_with_rdy(void);
bool test_so_sets_v(void);
bool test_so_edge_only_and_no_extra_cycle(void);
bool test_interrupt_results_and_reset(void);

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
