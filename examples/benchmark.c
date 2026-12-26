/*
 * How fast the CPU runs, in millions of CPU cycles per second, for each way of driving it. The
 * program loops through a mix of zero-page, absolute-indexed and indirect-indexed accesses, a
 * read-modify-write, the stack, a subroutine and a branch, on a flat 64 KB. Build it in Release:
 * a Debug build says little. The numbers are for comparing builds of this library on one machine,
 * not machines, and they leave out a real host's bus and devices.
 */
#include <m6502.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PROGRAM UINT16_C(0x8000)
#define BUDGET UINT64_C(100000000) /* cycles each mode runs */
#define CHUNK UINT64_C(1000000)    /* cycles per m6502_run call */

static const uint8_t program[] = {
    0xA2, 0x00,       /* 8000  LDX #$00     */
    0x8A,             /* 8002  TXA          */
    0x18,             /* 8003  CLC          */
    0x65, 0x10,       /* 8004  ADC $10      */
    0x9D, 0x00, 0x02, /* 8006  STA $0200,X  */
    0xBD, 0x00, 0x02, /* 8009  LDA $0200,X  */
    0x49, 0x55,       /* 800C  EOR #$55     */
    0x85, 0x11,       /* 800E  STA $11      */
    0xE6, 0x11,       /* 8010  INC $11      */
    0x20, 0x20, 0x80, /* 8012  JSR $8020    */
    0xE8,             /* 8015  INX          */
    0xD0, 0xEA,       /* 8016  BNE $8002    */
    0xE6, 0x10,       /* 8018  INC $10      */
    0x4C, 0x00, 0x80, /* 801A  JMP $8000    */
    0xEA, 0xEA, 0xEA, /* 801D  padding      */
    0x08,             /* 8020  PHP          */
    0x48,             /* 8021  PHA          */
    0xB1, 0x12,       /* 8022  LDA ($12),Y  */
    0x68,             /* 8024  PLA          */
    0x28,             /* 8025  PLP          */
    0x60              /* 8026  RTS          */
};

static uint8_t memory[65536];

static uint8_t read_bus(void* context, uint16_t address, m6502_access_kind_t kind) {
    (void)context;
    (void)kind;
    return memory[address];
}

static void write_bus(void* context, uint16_t address, uint8_t value, m6502_access_kind_t kind) {
    (void)context;
    (void)kind;
    memory[address] = value;
}

static double seconds_now(void) {
    struct timespec now;

    timespec_get(&now, TIME_UTC);
    return (double)now.tv_sec + (double)now.tv_nsec * 1e-9;
}

typedef enum { MODE_RUN, MODE_TICK, MODE_TICK_INFO, MODE_STEP, MODE_COUNT } bench_mode_t;

static const char* const mode_names[MODE_COUNT] = {
    "m6502_run (1M-cycle calls)", "m6502_tick, no cycle info", "m6502_tick, with cycle info",
    "m6502_step_instruction"
};

/* Runs at least budget cycles in the given mode; returns the cycles run and the final state. */
static bool run_mode(bench_mode_t mode, uint64_t budget, uint64_t* cycles, m6502_registers_t* regs,
                     double* seconds) {
    const m6502_bus_t bus = {.read = read_bus, .write = write_bus};
    m6502_t cpu;
    uint64_t done = 0;
    double start;
    bool jammed = true;

    memset(memory, 0, sizeof memory);
    memcpy(&memory[PROGRAM], program, sizeof program);
    memory[0x12] = 0x00;
    memory[0x13] = 0x03;
    memory[0xFFFC] = (uint8_t)(PROGRAM & 0xFFU);
    memory[0xFFFD] = (uint8_t)(PROGRAM >> 8);
    if (m6502_init(&cpu, &bus, NULL) != M6502_OK || m6502_reset(&cpu) != M6502_OK) {
        return false;
    }

    start = seconds_now();
    while (done < budget) {
        m6502_tick_result_t result;
        m6502_cycle_info_t info;
        m6502_step_result_t step;
        uint64_t ran = 0;

        switch (mode) {
            case MODE_RUN:
                if (m6502_run(&cpu, budget - done < CHUNK ? budget - done : CHUNK, &ran) !=
                    M6502_OK) {
                    return false;
                }
                break;
            case MODE_TICK:
                if (m6502_tick(&cpu, NULL, &result) != M6502_OK) {
                    return false;
                }
                ran = 1;
                break;
            case MODE_TICK_INFO:
                if (m6502_tick(&cpu, &info, &result) != M6502_OK) {
                    return false;
                }
                ran = 1;
                break;
            case MODE_STEP:
                if (m6502_step_instruction(&cpu, &step) != M6502_OK) {
                    return false;
                }
                ran = step.cycles;
                break;
            case MODE_COUNT:
                return false;
        }
        done += ran;
    }
    *seconds = seconds_now() - start;
    *cycles = done;
    return m6502_is_jammed(&cpu, &jammed) == M6502_OK && !jammed &&
           m6502_get_registers(&cpu, regs) == M6502_OK;
}

/* The same cycles through run and through tick must end in the same state, memory included. */
static bool modes_agree(void) {
    m6502_registers_t by_run;
    m6502_registers_t by_tick;
    uint64_t cycles;
    double seconds;
    unsigned sum_run = 0;
    unsigned sum_tick = 0;

    /* A budget that ends inside an instruction, so the stop is not at a boundary. */
    if (!run_mode(MODE_RUN, 1000003, &cycles, &by_run, &seconds)) {
        return false;
    }
    for (unsigned i = 0; i < sizeof memory; ++i) {
        sum_run = sum_run * 31U + memory[i];
    }
    if (!run_mode(MODE_TICK, 1000003, &cycles, &by_tick, &seconds)) {
        return false;
    }
    for (unsigned i = 0; i < sizeof memory; ++i) {
        sum_tick = sum_tick * 31U + memory[i];
    }
    return by_run.a == by_tick.a && by_run.x == by_tick.x && by_run.y == by_tick.y &&
           by_run.sp == by_tick.sp && by_run.pc == by_tick.pc && by_run.p == by_tick.p &&
           sum_run == sum_tick && memory[0x10] != 0;
}

int main(void) {
    double rates[MODE_COUNT];

    if (!modes_agree()) {
        fputs("run and tick disagree, or the program is not running\n", stderr);
        return EXIT_FAILURE;
    }
    printf("%-30s %12s %10s\n", "mode", "Mcycles/s", "ns/cycle");
    for (int mode = 0; mode < MODE_COUNT; ++mode) {
        m6502_registers_t regs;
        uint64_t cycles = 0;
        double seconds = 0;

        if (!run_mode((bench_mode_t)mode, BUDGET, &cycles, &regs, &seconds)) {
            fputs("run failed\n", stderr);
            return EXIT_FAILURE;
        }
        rates[mode] = (double)cycles / seconds / 1e6;
        printf("%-30s %12.1f %10.2f\n", mode_names[mode], rates[mode], 1e3 / rates[mode]);
    }
    return EXIT_SUCCESS;
}
