/* The CPU in a host that owns 64 KB of RAM and one peripheral, using only the public API. */
#include <m6502.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROGRAM UINT16_C(0x8000)
#define RESULT UINT16_C(0x0200)
#define HALT UINT16_C(0x800F) /* the JMP that jumps to itself */

typedef struct {
    uint8_t memory[65536];
    uint64_t timer; /* the peripheral: counts CPU cycles */
} machine_t;

/* Adds 10, 9 ... 1 and stores the sum. */
static const uint8_t program[] = {
    0xA9, 0x00,       /* 8000  LDA #$00  */
    0xA2, 0x0A,       /* 8002  LDX #$0A  */
    0x18,             /* 8004  CLC       */
    0x86, 0x10,       /* 8005  STX $10   */
    0x65, 0x10,       /* 8007  ADC $10   */
    0xCA,             /* 8009  DEX       */
    0xD0, 0xF9,       /* 800A  BNE $8005 */
    0x8D, 0x00, 0x02, /* 800C  STA $0200 */
    0x4C, 0x0F, 0x80  /* 800F  JMP $800F */
};

static uint8_t read_memory(void* context, uint16_t address, m6502_access_kind_t kind) {
    const machine_t* machine = context;

    (void)kind;
    return machine->memory[address];
}

static void write_memory(void* context, uint16_t address, uint8_t value, m6502_access_kind_t kind) {
    machine_t* machine = context;

    (void)kind;
    machine->memory[address] = value;
}

/* For the disassembler. A device register would have to be read here without side effects. */
static uint8_t peek_memory(void* context, uint16_t address) {
    const machine_t* machine = context;

    return machine->memory[address];
}

/* Stores a little-endian address at a vector. */
static void set_vector(machine_t* machine, uint16_t vector, uint16_t target) {
    machine->memory[vector] = (uint8_t)(target & 0xFFU);
    machine->memory[vector + 1U] = (uint8_t)(target >> 8);
}

int main(void) {
    static machine_t machine;
    const m6502_bus_t bus = {
        .context = &machine, .read = read_memory, .write = write_memory, .peek = peek_memory
    };
    m6502_t cpu;
    uint64_t cycles = 0;

    memcpy(&machine.memory[PROGRAM], program, sizeof program);
    set_vector(&machine, 0xFFFC, PROGRAM);
    if (m6502_init(&cpu, &bus, NULL) != M6502_OK || m6502_reset(&cpu) != M6502_OK) {
        fputs("cannot start the CPU\n", stderr);
        return EXIT_FAILURE;
    }

    /* The limit ends the run should the program never arrive. */
    while (machine.timer < 1000) {
        m6502_cycle_info_t cycle;
        m6502_tick_result_t result;

        if (m6502_tick(&cpu, &cycle, &result) != M6502_OK) {
            fputs("tick failed\n", stderr);
            return EXIT_FAILURE;
        }
        ++machine.timer; /* every peripheral advances once for each CPU cycle */

        if (cycle.sync) {
            char text[M6502_DISASSEMBLY_SIZE];
            uint8_t length;

            if (m6502_disassemble(&cpu, cycle.addr, text, sizeof text, &length) != M6502_OK) {
                fputs("cannot disassemble\n", stderr);
                return EXIT_FAILURE;
            }
            printf("cycle %3llu  $%04X  %s\n", (unsigned long long)machine.timer,
                   (unsigned)cycle.addr, text);
            if (cycle.addr == HALT) {
                break;
            }
        }
    }

    if (m6502_get_cycle_count(&cpu, &cycles) != M6502_OK || cycles != machine.timer ||
        machine.memory[RESULT] != 55) {
        fprintf(stderr, "wrong result: %u after %llu cycles\n", (unsigned)machine.memory[RESULT],
                (unsigned long long)machine.timer);
        return EXIT_FAILURE;
    }
    printf("sum %u, %llu cycles\n", (unsigned)machine.memory[RESULT],
           (unsigned long long)machine.timer);
    return EXIT_SUCCESS;
}
