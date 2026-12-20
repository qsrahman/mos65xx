/*
 * Opt-in comparison with the perfect6502 netlist simulation. Both run the same program with the
 * same input-line changes, and every bus cycle must match: address, data and direction. Registers
 * are compared through the bus, by pushing them after the instruction under test.
 */
#include <m6502.h>
#include <stdio.h>
#include <string.h>

#include "perfect6502_chip.h"

#define RUNS_PER_OPCODE 16
#define INTERRUPT_RUNS 1000
#define MAX_CYCLES 256
#define PROGRAM UINT16_C(0x8000)
/*
 * PHP, then PHA of A, X and Y, then NOPs. The pushes show P, A, X, Y and, by address, SP. The NOPs
 * leave room for an interrupt before the random bytes beyond are reached.
 */
static const uint8_t DUMP[] = { 0x08, 0x48, 0x8A, 0x48, 0x98, 0x48, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA,
                                0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA, 0xEA };
/* Where build_case points IRQ and NMI: an RTI at each. */
#define IRQ_HANDLER UINT16_C(0x0400)
#define NMI_HANDLER UINT16_C(0x0500)

typedef struct {
    uint8_t memory[65536];
    chip_bus_t last;
} machine_t;

/* An input line that is active (or, for RDY, not ready) from one cycle until another. */
typedef struct {
    unsigned from, to;
} span_t;

typedef struct {
    span_t irq, nmi, so, rdy;
    /* Cycles with RDY low, picked pseudo-randomly from this seed; 0 keeps RDY high. */
    uint32_t rdy_seed;
    /* IRQ, NMI and SO rising and falling pseudo-randomly from this seed; 0 leaves them to the spans. */
    uint32_t interrupt_seed;
} inputs_t;

static uint8_t read_memory(void* context, uint16_t addr, m6502_access_kind_t kind) {
    machine_t* machine = context;

    machine->last = (chip_bus_t){ .addr = addr,
                                  .data = machine->memory[addr],
                                  .sync = kind == M6502_ACCESS_OPCODE_FETCH };
    return machine->last.data;
}

static void write_memory(void* context, uint16_t addr, uint8_t value, m6502_access_kind_t kind) {
    machine_t* machine = context;

    (void)kind;
    machine->memory[addr] = value;
    machine->last = (chip_bus_t){ .addr = addr, .data = value, .write = true };
}

/* xorshift32: the same programs on every run and every platform. */
static uint32_t random_state = UINT32_C(0x6502);

static uint32_t next_random(uint32_t* state) {
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return *state;
}

static uint8_t random_byte(void) {
    return (uint8_t)(next_random(&random_state) >> 8);
}

static bool active(span_t span, unsigned cycle) {
    return cycle >= span.from && cycle < span.to;
}

static void put(uint8_t* memory, uint16_t at, const uint8_t* bytes, size_t count) {
    size_t i;

    for (i = 0; i < count; ++i) {
        memory[(uint16_t)(at + i)] = bytes[i];
    }
}

/*
 * The chip is left just after its own power-on reset, at PC $00FF with SP $C0. Its second cycle
 * from here is the first of the seven that m6502_reset describes.
 */
static bool start_core(m6502_t* cpu, machine_t* machine) {
    const m6502_bus_t bus = { .context = machine, .read = read_memory, .write = write_memory };

    /* The netlist's XAA and LXA behave as if the magic value were zero. */
    const m6502_config_t config = { .unstable_magic = 0x00 };

    if (m6502_init(cpu, &bus, &config) != M6502_OK) {
        return false;
    }
    cpu->regs.pc = UINT16_C(0x00FF);
    cpu->regs.sp = 0xC0;
    return m6502_reset(cpu) == M6502_OK;
}

static void print_access(const char* who, chip_bus_t bus) {
    printf("    %-11s %04X %02X %c\n", who, (unsigned)bus.addr, (unsigned)bus.data,
           bus.write ? 'W' : 'R');
}

/* Runs the program in image on both for the given cycles. */
static bool compare(const uint8_t* image, unsigned cycles, inputs_t inputs, bool report) {
    static machine_t machine;
    m6502_t cpu;
    uint8_t* chip_memory = chip_start();
    uint32_t rdy_state = inputs.rdy_seed;
    uint32_t interrupt_state = inputs.interrupt_seed;
    bool irq = false;
    bool nmi = false;
    bool so = false;
    unsigned cycle;
    bool same = true;

    /* The startup cycle runs on the cleared memory, as its reads steer the address that follows. */
    (void)chip_cycle((chip_pins_t){ .rdy = true });
    memcpy(chip_memory, image, 65536);
    memcpy(machine.memory, image, 65536);
    if (!start_core(&cpu, &machine)) {
        chip_stop();
        return false;
    }
    for (cycle = 0; cycle < cycles && same; ++cycle) {
        chip_pins_t pins = { .irq = active(inputs.irq, cycle),
                             .nmi = active(inputs.nmi, cycle),
                             .so = active(inputs.so, cycle),
                             .rdy = !active(inputs.rdy, cycle) };
        chip_bus_t want;
        m6502_tick_result_t result;
        m6502_error_t error;
        /* The chip raises SYNC on reset's first read; the core calls that a dummy read. */
        const bool in_reset = cpu.reset_pending;

        if (inputs.rdy_seed != 0) {
            pins.rdy = next_random(&rdy_state) % 4 != 0;
        }
        /* SPECS.md 11.2 ignores edges during reset, where the chip would keep a late one. */
        if (inputs.interrupt_seed != 0 && !cpu.reset_pending) {
            irq ^= next_random(&interrupt_state) % 12 == 0;
            nmi ^= next_random(&interrupt_state) % 10 == 0;
            pins.irq = irq;
            pins.nmi = nmi;
            so ^= next_random(&interrupt_state) % 5 == 0;
            pins.so = so;
        }
        /* SPECS.md 11.2 ignores an NMI edge during reset; RDY can stretch reset over a fixed one. */
        if (in_reset) {
            pins.nmi = false;
        }
        want = chip_cycle(pins);
        (void)m6502_set_irq_line(&cpu, pins.irq);
        (void)m6502_set_nmi_line(&cpu, pins.nmi);
        (void)m6502_set_so_line(&cpu, pins.so);
        (void)m6502_set_rdy_line(&cpu, pins.rdy);
        error = m6502_tick(&cpu, NULL, &result);
        same = error == M6502_OK && machine.last.addr == want.addr &&
               machine.last.data == want.data && machine.last.write == want.write &&
               (in_reset || machine.last.sync == want.sync);
        if (!same && report) {
            printf("  SYNC %d, core %d\n", (int)want.sync, (int)machine.last.sync);
            printf("  cycle %u, opcode $%02X, core error %d\n", cycle + 1, (unsigned)cpu.opcode,
                   (int)error);
            print_access("perfect6502", want);
            print_access("m6502", machine.last);
        }
    }
    chip_stop();
    return same;
}

/*
 * Runs the core alone and returns the PC of the instruction after the one at test_addr, or -1 if it
 * is never reached. The cycle count up to there is stored in cycles.
 */
static unsigned test_start; /* the cycle that fetched the instruction at test_addr */

static long find_landing(const uint8_t* image, uint16_t test_addr, unsigned* cycles) {
    static machine_t machine;
    m6502_t cpu;
    bool reached = false;
    unsigned cycle;

    memcpy(machine.memory, image, 65536);
    if (!start_core(&cpu, &machine)) {
        return -1;
    }
    for (cycle = 0; cycle < MAX_CYCLES; ++cycle) {
        const uint16_t pc = cpu.regs.pc;
        m6502_cycle_info_t info;
        m6502_tick_result_t result;

        if (m6502_tick(&cpu, &info, &result) != M6502_OK) {
            return -1;
        }
        if (info.sync && reached) {
            *cycles = cycle;
            return pc;
        }
        if (info.sync && pc == test_addr) {
            reached = true;
            test_start = cycle;
        }
    }
    return -1;
}

static bool overlaps_dump(uint16_t dump_at, uint16_t start, size_t length) {
    return (uint16_t)(dump_at - start + sizeof DUMP - 1) < sizeof DUMP - 1 + length;
}

/*
 * Fills memory with random bytes, then adds a preamble that loads random registers and jumps to one
 * instruction with random operands, and a register dump wherever that instruction goes. Returns the
 * number of cycles to compare.
 */
static unsigned build_case(uint8_t* image, uint8_t opcode) {
    int attempt;

    for (attempt = 0; attempt < 100; ++attempt) {
        const uint16_t at = (uint16_t)(0x2000U + (next_random(&random_state) % 0x6000U));
        const uint8_t preamble[] = {
            0xA2,          random_byte(), 0x9A, /* LDX #sp; TXS */
            0xA9,          random_byte(), 0x48, /* LDA #p; PHA */
            0xA9,          random_byte(), 0xA2,
            random_byte(),                                   /* LDA #a; LDX #x */
            0xA0,          random_byte(), 0x28,              /* LDY #y; PLP */
            0x4C,          (uint8_t)at,   (uint8_t)(at >> 8) /* JMP at */
        };
        uint8_t instruction[] = { opcode, random_byte(), random_byte() };
        const uint8_t reset_vector[] = { (uint8_t)PROGRAM, (uint8_t)(PROGRAM >> 8) };
        unsigned cycles;
        unsigned confirmed;
        long landing;
        size_t i;

        /*
         * The netlist loses the AND of ANC, ALR and ARR, a bus conflict it cannot settle, and uses
         * A as it was. Only with $FF, where the AND changes nothing, can the two be compared.
         */
        if (opcode == 0x0B || opcode == 0x2B || opcode == 0x4B || opcode == 0x6B) {
            instruction[1] = 0xFF;
        }
        for (i = 0; i < 65536; ++i) {
            image[i] = random_byte();
        }
        put(image, PROGRAM, preamble, sizeof preamble);
        put(image, at, instruction, m6502_get_opcode_info(opcode)->length);
        put(image, UINT16_C(0xFFFC), reset_vector, sizeof reset_vector);
        image[0xFFFA] = (uint8_t)NMI_HANDLER;
        image[0xFFFB] = (uint8_t)(NMI_HANDLER >> 8);
        image[0xFFFE] = (uint8_t)IRQ_HANDLER;
        image[0xFFFF] = (uint8_t)(IRQ_HANDLER >> 8);
        image[IRQ_HANDLER] = 0x40;
        image[NMI_HANDLER] = 0x40;

        landing = find_landing(image, at, &cycles);
        /* The dump must not overwrite the preamble or the instruction under test. */
        if (landing < 0 || overlaps_dump((uint16_t)landing, PROGRAM, sizeof preamble) ||
            overlaps_dump((uint16_t)landing, at, m6502_get_opcode_info(opcode)->length)) {
            continue;
        }
        put(image, (uint16_t)landing, DUMP, sizeof DUMP);
        /* Writing the dump may have changed a pointer the instruction goes through. */
        if (find_landing(image, at, &confirmed) == landing) {
            /* PHP, PHA, TXA, PHA, TYA, PHA and one NOP. */
            return confirmed + 3 + 3 + 2 + 3 + 2 + 3 + 2;
        }
    }
    return 0;
}

/*
 * Every opcode with each input line changing at each cycle from just before its fetch to just after
 * its last one: each line alone, IRQ, NMI and SO also while RDY drops at random, and NMI while IRQ
 * is held.
 */
static unsigned compare_sweep(unsigned states) {
    static const struct {
        const char* name;
        unsigned line, length; /* 0 IRQ, 1 NMI, 2 SO, 3 RDY, 4 IRQ+RDY, 5 NMI+RDY, 6 SO+RDY,
                               * 7 NMI while IRQ is held */
    } changes[] = {
        { "IRQ 1", 0, 1 },  { "IRQ 2", 0, 2 },     { "IRQ held", 0, 40 }, { "NMI 1", 1, 1 },
        { "NMI held", 1, 40 }, { "SO", 2, 2 },     { "RDY 1", 3, 1 },     { "RDY 2", 3, 2 },
        { "IRQ+RDY", 4, 40 },  { "NMI+RDY", 5, 2 },
        { "SO+RDY", 6, 2 },    { "IRQ+NMI", 7, 2 },
    };
    static uint8_t image[65536];
    unsigned failed = 0;
    unsigned long runs = 0;
    unsigned opcode, state;

    for (opcode = 0; opcode < 256; ++opcode) {
        const m6502_operation_t op = m6502_get_opcode_info((uint8_t)opcode)->op;
        const bool masked = op == M6502_OP_SHX || op == M6502_OP_SHY || op == M6502_OP_AHX ||
                            op == M6502_OP_TAS;
        bool bad = false;

        if (op == M6502_OP_LAS) {
            continue;
        }
        for (state = 0; state < states; ++state) {
            unsigned cycles;
            size_t c;

            if (op == M6502_OP_KIL) {
                /* The NOPs keep the line changes out of reset, even when RDY stretches it. */
                const uint8_t program[] = { 0xA9, 0x55, 0x58,           0xEA,
                                            0xEA, 0xEA, 0xEA, (uint8_t)opcode };
                const uint8_t vector[] = { (uint8_t)PROGRAM, (uint8_t)(PROGRAM >> 8) };

                memset(image, 0xEA, sizeof image);
                put(image, PROGRAM, program, sizeof program);
                put(image, UINT16_C(0xFFFC), vector, sizeof vector);
                test_start = 19; /* seven reset cycles, LDA, CLI and four NOPs */
                cycles = 40;
            } else {
                cycles = build_case(image, (uint8_t)opcode);
                /*
                 * An NMI that takes over BRK has to end in the dump as well: an RTI would return
                 * into random bytes, where the netlist gets some opcodes wrong.
                 */
                if (op == M6502_OP_BRK) {
                    image[0xFFFA] = (uint8_t)IRQ_HANDLER;
                    image[0xFFFB] = (uint8_t)(IRQ_HANDLER >> 8);
                }
                /* Every other state has I clear, so that IRQ can be taken. */
                if (state % 2 == 0) {
                    image[PROGRAM + 4] &= 0xFBU;
                }
                /* As far into the NOPs as is safe, to fit in an interrupt and RDY's stretching. */
                cycles += 30;
            }
            for (c = 0; c < sizeof changes / sizeof changes[0]; ++c) {
                const unsigned line = changes[c].line;
                unsigned from;

                if (masked && line >= 3) {
                    continue; /* the netlist drops the mask when RDY holds the read before */
                }
                for (from = test_start - 3; from < test_start + 11; ++from) {
                    const span_t span = { from, from + changes[c].length };
                    inputs_t inputs = { 0 };

                    if (line == 0 || line == 4) {
                        inputs.irq = span;
                    } else if (line == 1 || line == 5) {
                        inputs.nmi = span;
                    } else if (line == 2 || line == 6) {
                        inputs.so = span;
                    } else if (line == 3) {
                        inputs.rdy = span;
                    } else {
                        inputs.irq = (span_t){ test_start - 3, test_start + 40 };
                        inputs.nmi = span;
                    }
                    if (line >= 4 && line <= 6) {
                        inputs.rdy_seed = next_random(&random_state) | 1U;
                    }
                    ++runs;
                    if (!compare(image, cycles, inputs, false)) {
                        printf("$%02X state %u %s at %+d\n", opcode, state, changes[c].name,
                               (int)from - (int)test_start);
                        bad = true;
                    }
                }
            }
        }
        failed += bad ? 1U : 0U;
    }
    printf("sweep: %lu programs, %u opcodes differ\n", runs, failed);
    return failed;
}

/* Every opcode but LAS and the JAMs, with RDY high and, in every other run, dropping at random. */
static unsigned compare_opcodes(void) {
    static uint8_t image[65536];
    unsigned failed = 0;
    unsigned programs = 0;
    unsigned opcode;

    for (opcode = 0; opcode < 256; ++opcode) {
        const m6502_operation_t op = m6502_get_opcode_info((uint8_t)opcode)->op;
        /*
         * The netlist, like real chips, loses the mask of SHX, SHY, AHX and TAS when RDY holds the
         * read before their write. The canonical profile does not, so they run with RDY high.
         */
        const bool masked = op == M6502_OP_SHX || op == M6502_OP_SHY || op == M6502_OP_AHX ||
                            op == M6502_OP_TAS;
        int run;

        /*
         * JAM never reaches the dump that build_case adds; compare_jams covers it. The netlist's
         * LAS leaves SP alone and gives A and X different values, so it cannot check that one.
         */
        if (op == M6502_OP_KIL || op == M6502_OP_LAS) {
            continue;
        }
        for (run = 0; run < RUNS_PER_OPCODE; ++run) {
            inputs_t inputs = { 0 };
            const unsigned cycles = build_case(image, (uint8_t)opcode);

            if (run % 2 != 0 && !masked) {
                inputs.rdy_seed = next_random(&random_state) | 1U;
            }
            ++programs;
            if (cycles == 0 || !compare(image, cycles, inputs, true)) {
                printf("$%02X run %d%s failed\n", opcode, run,
                       inputs.rdy_seed != 0 ? " with RDY" : "");
                ++failed;
                break;
            }
        }
    }
    printf("instructions: %u programs, %u opcodes differ\n", programs, failed);
    return failed;
}

/*
 * RES is held in the middle of a run of NOPs and released. The chip's next opcode fetch after that
 * is the first reset cycle; how long the pin was held is outside this API.
 */
static unsigned compare_reset_line(void) {
    unsigned failed = 0;
    int run;

    for (run = 0; run < RUNS_PER_OPCODE; ++run) {
        static machine_t machine;
        m6502_t cpu;
        uint8_t* chip_memory = chip_start();
        const m6502_bus_t bus = { .context = &machine, .read = read_memory, .write = write_memory };
        const uint8_t preamble[] = { 0xA9, random_byte(), 0x48, 0xA9,          random_byte(),
                                     0xA2, random_byte(), 0xA0, random_byte(), 0x28 };
        const uint8_t vector[] = { 0x00, 0x90 };
        chip_bus_t got = { 0 };
        uint8_t regs[5];
        chip_pins_t pins = { .rdy = true };
        unsigned cycle;
        bool same = true;

        memset(chip_memory, 0xEA, 65536);
        put(chip_memory, PROGRAM, preamble, sizeof preamble);
        put(chip_memory, UINT16_C(0x9000), DUMP, sizeof DUMP);
        chip_memory[0xFFFC] = 0x00;
        chip_memory[0xFFFD] = (uint8_t)(PROGRAM >> 8);
        for (cycle = 0; cycle < 40; ++cycle) {
            (void)chip_cycle(pins);
        }
        put(chip_memory, UINT16_C(0xFFFC), vector, sizeof vector);
        pins.res = true;
        for (cycle = 0; cycle < 8 + (unsigned)run % 2; ++cycle) {
            (void)chip_cycle(pins);
        }
        pins.res = false;
        for (cycle = 0; cycle < 8; ++cycle) {
            got = chip_cycle(pins);
            if (chip_sync()) {
                break;
            }
        }
        /* Where reset interrupts, and with what registers, is taken from the chip. */
        chip_registers(regs);
        memcpy(machine.memory, chip_memory, 65536);
        same = cycle < 8 && m6502_init(&cpu, &bus, NULL) == M6502_OK;
        cpu.regs = (m6502_registers_t){ .a = regs[0],
                                        .x = regs[1],
                                        .y = regs[2],
                                        .sp = regs[3],
                                        .p = (uint8_t)((regs[4] & 0xCFU) | 0x20U),
                                        .pc = got.addr };
        same = same && m6502_reset(&cpu) == M6502_OK;
        for (cycle = 0; cycle < 7 + 17 && same; ++cycle) {
            m6502_tick_result_t result;

            if (cycle != 0) {
                got = chip_cycle(pins);
            }
            same = m6502_tick(&cpu, NULL, &result) == M6502_OK && machine.last.addr == got.addr &&
                   machine.last.data == got.data && machine.last.write == got.write;
            if (!same) {
                printf("  reset cycle %u\n", cycle + 1);
                print_access("perfect6502", got);
                print_access("m6502", machine.last);
            }
        }
        chip_stop();
        failed += same ? 0U : 1U;
    }
    printf("RES during a program: %d runs, %u differ\n", RUNS_PER_OPCODE, failed);
    return failed;
}

/* The twelve JAMs, each reached with IRQ and NMI arriving, without and with RDY dropping. */
static unsigned compare_jams(void) {
    static uint8_t image[65536];
    unsigned failed = 0;
    unsigned programs = 0;
    unsigned opcode;

    for (opcode = 0; opcode < 256; ++opcode) {
        const uint8_t program[] = { 0xA9, 0x55, 0x58, (uint8_t)opcode };
        const uint8_t vector[] = { (uint8_t)PROGRAM, (uint8_t)(PROGRAM >> 8) };
        int run;

        if (m6502_get_opcode_info((uint8_t)opcode)->op != M6502_OP_KIL) {
            continue;
        }
        for (run = 0; run < RUNS_PER_OPCODE; ++run) {
            inputs_t inputs = { .irq = { 40, 50 }, .nmi = { 42, 50 } };
            size_t i;

            for (i = 0; i < 65536; ++i) {
                image[i] = random_byte();
            }
            put(image, PROGRAM, program, sizeof program);
            put(image, UINT16_C(0xFFFC), vector, sizeof vector);
            if (run % 2 != 0) {
                inputs.rdy_seed = next_random(&random_state) | 1U;
            }
            ++programs;
            if (!compare(image, 60, inputs, true)) {
                printf("$%02X run %d failed\n", opcode, run);
                ++failed;
                break;
            }
        }
    }
    printf("JAM: %u programs, %u opcodes differ\n", programs, failed);
    return failed;
}

/* Instructions and pairs that matter to interrupt timing, each followed by what it skips. */
static const struct {
    uint8_t length, bytes[6];
} SNIPPETS[] = {
    { 1, { 0x58 } },                               /* CLI */
    { 1, { 0x78 } },                               /* SEI */
    { 2, { 0x08, 0x28 } },                         /* PHP; PLP */
    { 4, { 0xA9, 0x00, 0x48, 0x28 } },             /* LDA #0; PHA; PLP, clearing I */
    { 4, { 0xA9, 0x04, 0x48, 0x28 } },             /* LDA #4; PHA; PLP, setting I */
    { 2, { 0x48, 0x68 } },                         /* PHA; PLA */
    { 1, { 0xEA } },                               /* NOP */
    { 2, { 0xA5, 0x10 } },                         /* LDA zp */
    { 3, { 0xBD, 0xF0, 0x12 } },                   /* LDA abs,X */
    { 3, { 0x9D, 0xF0, 0x12 } },                   /* STA abs,X */
    { 2, { 0xE6, 0x10 } },                         /* INC zp */
    { 3, { 0x18, 0x90, 0x00 } },                   /* CLC; BCC +0, taken */
    { 4, { 0x18, 0xB0, 0x01, 0xEA } },             /* CLC; BCS, not taken */
    { 6, { 0x18, 0x90, 0x03, 0xEA, 0xEA, 0xEA } }, /* CLC; BCC over three NOPs */
    { 5, { 0xA2, 0x03, 0xCA, 0xD0, 0xFD } },       /* LDX #3; DEX; BNE back to it */
    { 2, { 0x00, 0xEA } },                         /* BRK and its padding */
    { 3, { 0x20, 0x00, 0x91 } },                   /* JSR to an RTS */
    { 1, { 0xB8 } },                               /* CLV */
    { 2, { 0x69, 0x7F } },                         /* ADC */
    { 2, { 0x67, 0x10 } },                         /* RRA, which adds */
    { 2, { 0xE7, 0x10 } },                         /* ISC, which subtracts */
    { 2, { 0x6B, 0xFF } },                         /* ARR, which sets V */
    { 2, { 0xEB, 0x01 } },                         /* the SBC alias */
    { 3, { 0xED, 0xF0, 0x12 } },                   /* SBC abs */
    { 2, { 0x24, 0x10 } },                         /* BIT zp */
    { 3, { 0x2C, 0xF0, 0x12 } },                   /* BIT abs */
    { 2, { 0x50, 0x00 } },                         /* BVC +0 */
    { 3, { 0x70, 0x01, 0xEA } },                   /* BVS over a NOP */
    { 2, { 0x08, 0x68 } },                         /* PHP; PLA */
};

/*
 * Random runs of those instructions while IRQ and NMI, and in half of the runs RDY, change at
 * random. The program starts near the end of a page so that branches cross it.
 */
static unsigned compare_interrupts(void) {
    static uint8_t image[65536];
    unsigned failed = 0;
    int run;

    for (run = 0; run < INTERRUPT_RUNS; ++run) {
        const uint16_t start = (uint16_t)(0x80C0U + random_byte() % 0x40U);
        const uint8_t preamble[] = {
            0xA2, 0xFF, 0x9A, 0x4C, (uint8_t)start, (uint8_t)(start >> 8)
        };
        const uint8_t irq_handler[] = { 0x48, 0x68, 0x40 }; /* PHA; PLA; RTI */
        const uint8_t nmi_handler[] = { 0xE6, 0x20, 0x40 }; /* INC $20; RTI */
        const uint8_t vectors[] = { 0x10, 0x90, 0x00, 0x80, 0x00, 0x90 };
        inputs_t inputs = { 0 };
        uint16_t at = start;

        memset(image, 0xEA, sizeof image);
        put(image, PROGRAM, preamble, sizeof preamble);
        put(image, UINT16_C(0x9000), irq_handler, sizeof irq_handler);
        put(image, UINT16_C(0x9010), nmi_handler, sizeof nmi_handler);
        image[0x9100] = 0x60;
        put(image, UINT16_C(0xFFFA), vectors, sizeof vectors);
        while (at < 0x8200U) {
            const size_t pick = next_random(&random_state) % (sizeof SNIPPETS / sizeof SNIPPETS[0]);

            put(image, at, SNIPPETS[pick].bytes, SNIPPETS[pick].length);
            at = (uint16_t)(at + SNIPPETS[pick].length);
        }
        inputs.interrupt_seed = next_random(&random_state) | 1U;
        if (run % 2 != 0) {
            inputs.rdy_seed = next_random(&random_state) | 1U;
        }
        if (!compare(image, 250, inputs, failed < 8)) {
            if (failed < 8) {
                printf("interrupt run %d%s failed\n", run, inputs.rdy_seed != 0 ? " with RDY" : "");
            }
            ++failed;
        }
    }
    printf("random interrupts: %d runs, %u differ\n", INTERRUPT_RUNS, failed);
    return failed;
}

/*
 * Input lines changed during a program of NOPs. Cycle numbers count from the first reset cycle;
 * the program's CLI or SEI is over well before cycle 30. A case the core cannot match yet names the
 * plan step that will fix it, and fails once it starts matching so that the mark gets removed.
 */
static unsigned compare_input_lines(void) {
    static const struct {
        const char* name;
        uint8_t first;
        inputs_t inputs;
        const char* pending;
    } cases[] = {
        { "IRQ while masked", 0x78, { .irq = { 30, 50 } }, NULL },
        { "RDY dropping at random", 0x58, { .rdy_seed = 0x6502 }, NULL },
        { "IRQ while enabled", 0x58, { .irq = { 30, 50 } }, NULL },
        { "NMI", 0x78, { .nmi = { 30, 50 } }, NULL },
        { "SO falling edge", 0x78, { .so = { 30, 50 } }, NULL },
    };
    static uint8_t image[65536];
    unsigned failed = 0;
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        /* LDX #$FF; TXS; CLV; CLI or SEI; 24 NOPs; PHP; then NOPs. */
        const uint8_t head[] = { 0xA2, 0xFF, 0x9A, 0xB8, cases[i].first };
        const uint8_t handler[] = { 0x00, 0x90 };
        bool same;

        memset(image, 0xEA, sizeof image);
        put(image, PROGRAM, head, sizeof head);
        image[PROGRAM + sizeof head + 24] = 0x08;
        put(image, UINT16_C(0xFFFA), handler, sizeof handler);
        image[0xFFFC] = 0x00;
        image[0xFFFD] = (uint8_t)(PROGRAM >> 8);
        put(image, UINT16_C(0xFFFE), handler, sizeof handler);

        same = compare(image, 90, cases[i].inputs, cases[i].pending == NULL);
        if (cases[i].pending == NULL) {
            printf("%s: %s\n", cases[i].name, same ? "matches" : "DIFFERS");
            failed += same ? 0U : 1U;
        } else {
            printf("%s: %s%s\n", cases[i].name,
                   same ? "now matches, remove its pending mark " : "differs until plan step ",
                   cases[i].pending);
            failed += same ? 1U : 0U;
        }
    }
    return failed;
}

/* With --sweep, only the sweep of every opcode and input line runs, which takes minutes. */
int main(int argc, char** argv) {
    if (argc == 2 && strcmp(argv[1], "--sweep") == 0) {
        return compare_sweep(3) == 0 ? 0 : 1;
    }

    unsigned failed = compare_opcodes();

    failed += compare_jams();
    failed += compare_reset_line();
    failed += compare_input_lines();
    failed += compare_interrupts();
    return failed == 0 ? 0 : 1;
}
