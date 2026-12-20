/*
 * Runs one of Klaus Dormann's 64 KB test images. Each test reports its result by looping on one
 * instruction: at the success address if it passed, at the failed check otherwise.
 *
 * usage: m6502_klaus IMAGE START SUCCESS [--feedback] [--zero ADDRESS]
 *   --feedback  $BFFC drives the interrupt lines: bit 0 IRQ, bit 1 NMI (the interrupt test)
 *   --zero      this byte must also hold 0 at the end (the decimal test's ERROR)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "m6502.h"

#define FEEDBACK_PORT 0xBFFCu
#define CYCLE_LIMIT 500000000u
/* A pending interrupt leaves a jump-to-self within a few steps; a real trap never does. */
#define TRAP_REPEATS 16

typedef struct {
    uint8_t memory[65536];
    m6502_t cpu;
    uint16_t start;
    bool starting;
    bool feedback;
} machine_t;

static uint8_t bus_read(void* context, uint16_t address, m6502_access_kind_t kind) {
    machine_t* m = context;

    /* The tests are entered at a fixed address, so reset is given that one. */
    if (m->starting && kind == M6502_ACCESS_VECTOR) {
        return (uint8_t)(address == 0xFFFCu ? m->start : m->start >> 8);
    }
    return m->memory[address];
}

static void bus_write(void* context, uint16_t address, uint8_t value, m6502_access_kind_t kind) {
    machine_t* m = context;

    (void)kind;
    m->memory[address] = value;
    if (m->feedback && address == FEEDBACK_PORT) {
        (void)m6502_set_irq_line(&m->cpu, (value & 0x01u) != 0);
        (void)m6502_set_nmi_line(&m->cpu, (value & 0x02u) != 0);
    }
}

int main(int argc, char** argv) {
    static machine_t machine;
    const m6502_bus_t bus = {&machine, bus_read, bus_write, NULL};
    long zero = -1;

    if (argc < 4) {
        (void)fprintf(stderr, "usage: %s image start success [--feedback] [--zero address]\n",
                      argv[0]);
        return EXIT_FAILURE;
    }
    machine.start = (uint16_t)strtoul(argv[2], NULL, 0);
    const uint16_t success = (uint16_t)strtoul(argv[3], NULL, 0);
    for (int i = 4; i < argc; i++) {
        if (strcmp(argv[i], "--feedback") == 0) {
            machine.feedback = true;
        } else if (strcmp(argv[i], "--zero") == 0 && i + 1 < argc) {
            zero = (uint16_t)strtoul(argv[++i], NULL, 0);
        } else {
            (void)fprintf(stderr, "unknown option %s\n", argv[i]);
            return EXIT_FAILURE;
        }
    }

    FILE* file = fopen(argv[1], "rb");
    if (file == NULL) {
        perror(argv[1]);
        return EXIT_FAILURE;
    }
    const size_t length = fread(machine.memory, 1, sizeof machine.memory, file);
    (void)fclose(file);
    if (length != sizeof machine.memory) {
        (void)fprintf(stderr, "%s: expected 64 KB, got %zu bytes\n", argv[1], length);
        return EXIT_FAILURE;
    }

    m6502_step_result_t step;
    machine.starting = true;
    if (m6502_init(&machine.cpu, &bus, NULL) != M6502_OK || m6502_reset(&machine.cpu) != M6502_OK ||
        m6502_step_instruction(&machine.cpu, &step) != M6502_OK) {
        (void)fprintf(stderr, "could not reset the CPU\n");
        return EXIT_FAILURE;
    }
    machine.starting = false;

    m6502_registers_t regs = {0};
    m6502_error_t error = M6502_OK;
    uint64_t cycles = 0;
    int repeats = 0;
    while (repeats < TRAP_REPEATS && cycles < CYCLE_LIMIT) {
        (void)m6502_get_registers(&machine.cpu, &regs);
        const uint16_t before = regs.pc;
        error = m6502_step_instruction(&machine.cpu, &step);
        (void)m6502_get_registers(&machine.cpu, &regs);
        if (error != M6502_OK) {
            break;
        }
        cycles += step.cycles;
        repeats = regs.pc == before ? repeats + 1 : 0;
    }

    const bool passed = repeats == TRAP_REPEATS && regs.pc == success &&
                        (zero < 0 || machine.memory[zero] == 0);
    (void)printf("%s at $%04X after %llu cycles (error %d, A=%02X X=%02X Y=%02X SP=%02X P=%02X)\n",
                 passed ? "passed" : "FAILED", regs.pc, (unsigned long long)cycles, (int)error,
                 regs.a, regs.x, regs.y, regs.sp, regs.p);
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
