/*
 * A host with a DMA engine that takes the bus from the CPU, using only the public API. The host
 * pulls RDY low, the CPU stops at its next read, and the engine copies 256 bytes one byte per two
 * cycles while the CPU's held reads go nowhere. It is modelled on the NES's OAM DMA (nesdev wiki
 * "DMA": the CPU is halted through RDY, and only on a read cycle), in the case with no alignment
 * cycle, so it takes 513 cycles where a real NES takes 513 or 514. It runs twice, to show what
 * m6502_config_t.quiet_held_reads changes.
 */
#include <m6502.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROGRAM UINT16_C(0x8000)
#define DMA_START UINT16_C(0xD000) /* a write starts the DMA; the value is the source page */
#define SOURCE_PAGE 0x02U
#define MARKER UINT16_C(0x0400)    /* written by the code after the instruction that starts it */
#define HALT UINT16_C(0x800A)      /* the JMP that jumps to itself */
#define DMA_CYCLES (1 + 2 * 256)   /* one halted cycle, then a read and a write per byte */

typedef struct {
    uint8_t memory[65536];
    uint8_t destination[256]; /* what the engine fills, like the NES's OAM */
    uint8_t latch;            /* the byte the engine has read and not yet written */
    bool dma_requested;
    bool dma_active;
    unsigned dma_step;
    unsigned reads_during_dma; /* calls of read_bus while the engine owned the bus */
    uint64_t start_cycle;      /* the cycle of the write that started the DMA */
    uint64_t marker_cycle;     /* the cycle of the write after it */
    uint64_t clock;
} machine_t;

static const uint8_t program[] = {
    0xA9, SOURCE_PAGE, /* 8000  LDA #$02  */
    0x8D, 0x00, 0xD0,  /* 8002  STA $D000 starts the DMA */
    0xA9, 0x77,        /* 8005  LDA #$77  the CPU gets here only after the DMA */
    0x8D, 0x00, 0x04,  /* 8007  STA $0400 */
    0x4C, 0x0A, 0x80   /* 800A  JMP $800A */
};

static uint8_t read_bus(void* context, uint16_t address, m6502_access_kind_t kind) {
    machine_t* machine = context;

    (void)kind;
    if (machine->dma_active) {
        ++machine->reads_during_dma;
    }
    return machine->memory[address];
}

static void write_bus(void* context, uint16_t address, uint8_t value, m6502_access_kind_t kind) {
    machine_t* machine = context;

    (void)kind;
    if (address == DMA_START) {
        machine->dma_requested = true;
        machine->start_cycle = machine->clock;
        return;
    }
    if (address == MARKER) {
        machine->marker_cycle = machine->clock;
    }
    machine->memory[address] = value;
}

/* One cycle that the engine owns: the halted cycle, then a read and a write per byte. */
static void dma_cycle(machine_t* machine) {
    const unsigned step = machine->dma_step++;
    const unsigned index = (step - 1) / 2;

    if (step == 0) {
        return;
    }
    if ((step - 1) % 2 == 0) {
        machine->latch = machine->memory[((unsigned)SOURCE_PAGE << 8) + index];
    } else {
        machine->destination[index] = machine->latch;
    }
}

static bool run(bool quiet, unsigned* reads_during_dma, unsigned* stalled_cycles) {
    static machine_t machine;
    const m6502_bus_t bus = {.context = &machine, .read = read_bus, .write = write_bus};
    const m6502_config_t config = {.unstable_magic = M6502_DEFAULT_UNSTABLE_MAGIC,
                                   .quiet_held_reads = quiet};
    m6502_t cpu;
    unsigned stalled = 0;

    memset(&machine, 0, sizeof machine);
    memcpy(&machine.memory[PROGRAM], program, sizeof program);
    machine.memory[0xFFFC] = (uint8_t)(PROGRAM & 0xFFU);
    machine.memory[0xFFFD] = (uint8_t)(PROGRAM >> 8);
    for (unsigned i = 0; i < 256; ++i) {
        machine.memory[((unsigned)SOURCE_PAGE << 8) + i] = (uint8_t)(i ^ 0x5AU);
    }
    if (m6502_init(&cpu, &bus, &config) != M6502_OK || m6502_reset(&cpu) != M6502_OK) {
        return false;
    }

    for (machine.clock = 1; machine.clock < 5000; ++machine.clock) {
        m6502_cycle_info_t cycle;
        m6502_tick_result_t result;

        if (m6502_tick(&cpu, &cycle, &result) != M6502_OK) {
            return false;
        }
        if (cycle.held) {
            ++stalled;
            dma_cycle(&machine);
            if (machine.dma_step == DMA_CYCLES) {
                machine.dma_active = false;
                (void)m6502_set_rdy_line(&cpu, true);
            }
        }
        /* The write that started the DMA has just happened: take the bus from the next cycle. */
        if (machine.dma_requested) {
            machine.dma_requested = false;
            machine.dma_active = true;
            machine.dma_step = 0;
            (void)m6502_set_rdy_line(&cpu, false);
        }
        if (cycle.sync && cycle.addr == HALT) {
            break;
        }
    }

    *reads_during_dma = machine.reads_during_dma;
    *stalled_cycles = stalled;
    for (unsigned i = 0; i < 256; ++i) {
        if (machine.destination[i] != (uint8_t)(i ^ 0x5AU)) {
            return false;
        }
    }
    /* After the DMA, LDA #$77 (2 cycles) and STA $0400 (4) run; the stall is exactly the DMA. */
    return machine.memory[MARKER] == 0x77 && stalled == DMA_CYCLES &&
           machine.marker_cycle - machine.start_cycle == DMA_CYCLES + 6;
}

int main(void) {
    unsigned loud_reads = 0;
    unsigned quiet_reads = 0;
    unsigned stalled = 0;

    if (!run(false, &loud_reads, &stalled) || !run(true, &quiet_reads, &stalled)) {
        fputs("wrong result\n", stderr);
        return EXIT_FAILURE;
    }
    printf("The CPU was stalled for %u cycles while 256 bytes were copied.\n"
           "Its held read reached the bus %u times by default and %u times with\n"
           "quiet_held_reads.\n",
           stalled, loud_reads, quiet_reads);
    if (loud_reads != DMA_CYCLES || quiet_reads != 0) {
        fputs("wrong read counts\n", stderr);
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
