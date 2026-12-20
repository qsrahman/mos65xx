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
#define MAX_CYCLES 256
#define PROGRAM UINT16_C(0x8000)
/* PHP, then PHA of A, X and Y, then NOPs. The pushes show P, A, X, Y and, by address, SP. */
static const uint8_t DUMP[] = { 0x08, 0x48, 0x8A, 0x48, 0x98, 0x48, 0xEA, 0xEA };

typedef struct {
    uint8_t memory[65536];
    chip_bus_t last;
} machine_t;

/* An input line that is active (or, for RDY, not ready) from one cycle until another. */
typedef struct {
    unsigned from, to;
} span_t;

typedef struct {
    span_t irq, nmi, so;
    /* Cycles with RDY low, picked pseudo-randomly from this seed; 0 keeps RDY high. */
    uint32_t rdy_seed;
} inputs_t;

static uint8_t read_memory(void* context, uint16_t addr, m6502_access_kind_t kind) {
    machine_t* machine = context;

    (void)kind;
    machine->last = (chip_bus_t){ addr, machine->memory[addr], false };
    return machine->last.data;
}

static void write_memory(void* context, uint16_t addr, uint8_t value, m6502_access_kind_t kind) {
    machine_t* machine = context;

    (void)kind;
    machine->memory[addr] = value;
    machine->last = (chip_bus_t){ addr, value, true };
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

    if (m6502_init(cpu, &bus, NULL) != M6502_OK) {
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

/* Runs that needed the exception for a held read at a page crossing. */
static unsigned page_fix_runs;

/*
 * Runs the program in image on both for the given cycles.
 *
 * One difference is known. When RDY holds the read made before an indexed or branch address has its
 * high byte fixed, the chip fixes it anyway, so its repeated cycle reads the corrected address.
 * The core repeats the same address, as SPECS.md 11.5 says. The run is then repeated with RDY high
 * for that one cycle, so that the rest of it is still compared.
 */
static bool compare(const uint8_t* image, unsigned cycles, inputs_t inputs, bool report) {
    static machine_t machine;
    bool force_ready[MAX_CYCLES] = { false };
    bool excepted = false;

    for (;;) {
        m6502_t cpu;
        uint8_t* chip_memory = chip_start();
        uint32_t rdy_state = inputs.rdy_seed;
        bool held_before = false;
        bool retry = false;
        bool same = true;
        unsigned cycle;

        /* The startup cycle runs on the cleared memory, as its reads steer what follows. */
        (void)chip_cycle((chip_pins_t){ .rdy = true });
        memcpy(chip_memory, image, 65536);
        memcpy(machine.memory, image, 65536);
        if (cycles > MAX_CYCLES || !start_core(&cpu, &machine)) {
            chip_stop();
            return false;
        }
        for (cycle = 0; cycle < cycles && same; ++cycle) {
            chip_pins_t pins = { .irq = active(inputs.irq, cycle),
                                 .nmi = active(inputs.nmi, cycle),
                                 .so = active(inputs.so, cycle),
                                 .rdy = true };
            chip_bus_t want;
            m6502_tick_result_t result;
            m6502_error_t error;

            if (inputs.rdy_seed != 0) {
                pins.rdy = next_random(&rdy_state) % 4 != 0 || force_ready[cycle];
            }
            want = chip_cycle(pins);
            (void)m6502_set_irq_line(&cpu, pins.irq);
            (void)m6502_set_nmi_line(&cpu, pins.nmi);
            (void)m6502_set_so_line(&cpu, pins.so);
            (void)m6502_set_rdy_line(&cpu, pins.rdy);
            error = m6502_tick(&cpu, NULL, &result);
            same = error == M6502_OK && machine.last.addr == want.addr &&
                   machine.last.data == want.data && machine.last.write == want.write;
            if (!same && error == M6502_OK && held_before && !want.write && !machine.last.write &&
                (uint16_t)(want.addr - machine.last.addr + 0x100U) % 0x200U == 0) {
                force_ready[cycle - 1] = true;
                excepted = retry = true;
            } else if (!same && report) {
                printf("  cycle %u, opcode $%02X, core error %d\n", cycle + 1, (unsigned)cpu.opcode,
                       (int)error);
                print_access("perfect6502", want);
                print_access("m6502", machine.last);
            }
            held_before = !pins.rdy;
        }
        chip_stop();
        if (!retry) {
            page_fix_runs += excepted ? 1U : 0U;
            return same;
        }
    }
}

/*
 * Runs the core alone and returns the PC of the instruction after the one at test_addr, or -1 if it
 * is never reached. The cycle count up to there is stored in cycles.
 */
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
        const uint8_t instruction[] = { opcode, random_byte(), random_byte() };
        const uint8_t reset_vector[] = { (uint8_t)PROGRAM, (uint8_t)(PROGRAM >> 8) };
        unsigned cycles;
        unsigned confirmed;
        long landing;
        size_t i;

        for (i = 0; i < 65536; ++i) {
            image[i] = random_byte();
        }
        put(image, PROGRAM, preamble, sizeof preamble);
        put(image, at, instruction, m6502_get_opcode_info(opcode)->length);
        put(image, UINT16_C(0xFFFC), reset_vector, sizeof reset_vector);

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

/* Every documented opcode, first with RDY high and then with it dropping at random. */
static unsigned compare_opcodes(void) {
    static uint8_t image[65536];
    unsigned failed = 0;
    unsigned programs = 0;
    unsigned opcode;

    for (opcode = 0; opcode < 256; ++opcode) {
        int run;

        if (m6502_get_opcode_info((uint8_t)opcode)->undocumented) {
            continue;
        }
        for (run = 0; run < RUNS_PER_OPCODE; ++run) {
            inputs_t inputs = { 0 };
            const unsigned cycles = build_case(image, (uint8_t)opcode);

            if (run % 2 != 0) {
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
    printf("documented instructions: %u programs, %u opcodes differ\n", programs, failed);
    printf("held page-crossing reads: %u programs show the known difference\n", page_fix_runs);
    if (page_fix_runs == 0) {
        printf("the known difference is gone: remove its exception\n");
        ++failed;
    }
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
        { "IRQ while enabled", 0x58, { .irq = { 30, 50 } }, "7.4" },
        { "NMI", 0x78, { .nmi = { 30, 50 } }, "7.4" },
        { "SO falling edge", 0x78, { .so = { 30, 50 } }, "7.5.3" },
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

int main(void) {
    unsigned failed = compare_opcodes();

    failed += compare_reset_line();
    failed += compare_input_lines();
    return failed == 0 ? 0 : 1;
}
