/*
 * Opt-in runner for the SingleStepTests/65x02 "6502" vectors. The data is not part of this
 * repository: pass the directory holding it and the opcodes to run.
 */
#include <errno.h>
#include <m6502.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Upstream cases list at most 8 cycles (JAM aside) and fewer than 16 memory bytes. */
#define MAX_CYCLES 16
#define MAX_RAM 16

typedef struct {
    uint16_t addr;
    uint8_t value;
} byte_t;

typedef struct {
    m6502_registers_t regs;
    byte_t ram[MAX_RAM];
    size_t ram_count;
} state_t;

typedef struct {
    uint16_t addr;
    uint8_t data;
    bool write;
} access_t;

typedef struct {
    char name[32];
    state_t initial, final;
    access_t cycles[MAX_CYCLES];
    size_t cycle_count;
} case_t;

typedef struct {
    uint8_t memory[65536];
    access_t last;
    m6502_access_kind_t last_kind;
    unsigned accesses; /* Callbacks since the runner last cleared it. */
} machine_t;

/*
 * The parser accepts only the upstream layout, with its keys in upstream order. Anything else
 * clears ok, after which every further match fails, so callers check ok once per case.
 */
typedef struct {
    const char* at;
    bool ok;
} parser_t;

static bool match(parser_t* parser, const char* token) {
    size_t length = strlen(token);

    parser->at += strspn(parser->at, " \t\r\n");
    if (!parser->ok || strncmp(parser->at, token, length) != 0) {
        return false;
    }
    parser->at += length;
    return true;
}

static void expect(parser_t* parser, const char* token) {
    if (!match(parser, token)) {
        parser->ok = false;
    }
}

static unsigned number(parser_t* parser, unsigned long max) {
    unsigned long value;
    char* end;

    parser->at += strspn(parser->at, " \t\r\n");
    value = strtoul(parser->at, &end, 10);
    if (end == parser->at || *parser->at == '-' || value > max) {
        parser->ok = false;
        return 0;
    }
    parser->at = end;
    return (unsigned)value;
}

static unsigned field(parser_t* parser, const char* key, unsigned long max) {
    unsigned value;

    expect(parser, key);
    expect(parser, ":");
    value = number(parser, max);
    expect(parser, ",");
    return value;
}

static void string(parser_t* parser, char* out, size_t size) {
    size_t length;

    expect(parser, "\"");
    length = strcspn(parser->at, "\"\\");
    if (!parser->ok || length >= size || parser->at[length] != '"') {
        parser->ok = false;
        return;
    }
    memcpy(out, parser->at, length);
    out[length] = '\0';
    parser->at += length + 1;
}

static void parse_state(parser_t* parser, state_t* state) {
    expect(parser, "{");
    state->regs.pc = (uint16_t)field(parser, "\"pc\"", 0xFFFF);
    state->regs.sp = (uint8_t)field(parser, "\"s\"", 0xFF);
    state->regs.a = (uint8_t)field(parser, "\"a\"", 0xFF);
    state->regs.x = (uint8_t)field(parser, "\"x\"", 0xFF);
    state->regs.y = (uint8_t)field(parser, "\"y\"", 0xFF);
    state->regs.p = (uint8_t)field(parser, "\"p\"", 0xFF);

    expect(parser, "\"ram\"");
    expect(parser, ":");
    expect(parser, "[");
    state->ram_count = 0;
    while (parser->ok && !match(parser, "]")) {
        byte_t* byte;

        if (state->ram_count > 0) {
            expect(parser, ",");
        }
        if (state->ram_count == MAX_RAM) {
            parser->ok = false;
            break;
        }
        byte = &state->ram[state->ram_count++];
        expect(parser, "[");
        byte->addr = (uint16_t)number(parser, 0xFFFF);
        expect(parser, ",");
        byte->value = (uint8_t)number(parser, 0xFF);
        expect(parser, "]");
    }
    expect(parser, "}");
}

static void parse_case(parser_t* parser, case_t* test) {
    expect(parser, "{");
    expect(parser, "\"name\"");
    expect(parser, ":");
    string(parser, test->name, sizeof test->name);
    expect(parser, ",");
    expect(parser, "\"initial\"");
    expect(parser, ":");
    parse_state(parser, &test->initial);
    expect(parser, ",");
    expect(parser, "\"final\"");
    expect(parser, ":");
    parse_state(parser, &test->final);
    expect(parser, ",");
    expect(parser, "\"cycles\"");
    expect(parser, ":");
    expect(parser, "[");
    test->cycle_count = 0;
    while (parser->ok && !match(parser, "]")) {
        access_t* cycle;
        char direction[8] = "";

        if (test->cycle_count > 0) {
            expect(parser, ",");
        }
        if (test->cycle_count == MAX_CYCLES) {
            parser->ok = false;
            break;
        }
        cycle = &test->cycles[test->cycle_count++];
        expect(parser, "[");
        cycle->addr = (uint16_t)number(parser, 0xFFFF);
        expect(parser, ",");
        cycle->data = (uint8_t)number(parser, 0xFF);
        expect(parser, ",");
        string(parser, direction, sizeof direction);
        cycle->write = strcmp(direction, "write") == 0;
        if (!cycle->write && strcmp(direction, "read") != 0) {
            parser->ok = false;
        }
        expect(parser, "]");
    }
    expect(parser, "}");
}

static uint8_t bus_read(void* context, uint16_t address, m6502_access_kind_t kind) {
    machine_t* machine = context;

    machine->last_kind = kind;
    machine->last = (access_t){ address, machine->memory[address], false };
    ++machine->accesses;
    return machine->memory[address];
}

static void bus_write(void* context, uint16_t address, uint8_t value, m6502_access_kind_t kind) {
    machine_t* machine = context;

    machine->last_kind = kind;
    machine->memory[address] = value;
    machine->last = (access_t){ address, value, true };
    ++machine->accesses;
}

/* Returns NULL when the CPU matches the case, and otherwise what differed first. */
static const char* run_case(machine_t* machine, const case_t* test) {
    const m6502_bus_t bus = { .context = machine, .read = bus_read, .write = bus_write };
    const m6502_registers_t* want = &test->final.regs;
    m6502_registers_t got;
    m6502_t cpu;
    size_t i;

    if (test->cycle_count == 0) {
        return "case lists no cycles";
    }
    memset(machine->memory, 0, sizeof machine->memory);
    for (i = 0; i < test->initial.ram_count; ++i) {
        machine->memory[test->initial.ram[i].addr] = test->initial.ram[i].value;
    }
    if (m6502_init(&cpu, &bus, NULL) != M6502_OK) {
        return "init failed";
    }
    /* The public API has no register setter, so write the state directly. */
    cpu.regs = test->initial.regs;

    /* A JAM never completes: every tick, its fetch included, reports the jammed state. */
    const bool jam =
        m6502_get_opcode_info(machine->memory[test->initial.regs.pc])->op == M6502_OP_KIL;

    for (i = 0; i < test->cycle_count; ++i) {
        const access_t* expected = &test->cycles[i];
        m6502_cycle_info_t cycle;
        m6502_tick_result_t result;

        machine->accesses = 0;
        if (m6502_tick(&cpu, &cycle, &result) != M6502_OK) {
            return "tick returned an error";
        }
        if (machine->accesses != 1) {
            return "tick did not make exactly one bus access";
        }
        if (machine->last.addr != expected->addr || machine->last.data != expected->data ||
            machine->last.write != expected->write) {
            return "bus access differs";
        }
        /* The data names no access kinds; only the first cycle may be an opcode fetch. */
        if ((machine->last_kind == M6502_ACCESS_OPCODE_FETCH) != (i == 0) ||
            cycle.sync != (i == 0)) {
            return "opcode fetch or SYNC differs";
        }
        if (result != (jam                         ? M6502_TICK_JAMMED
                       : i + 1 == test->cycle_count ? M6502_TICK_INSTRUCTION_COMPLETE
                                                    : M6502_TICK_PROGRESS)) {
            return "instruction boundary differs";
        }
    }

    if (m6502_get_registers(&cpu, &got) != M6502_OK) {
        return "registers unavailable";
    }
    /* Snapshots report U set and B clear, so compare the data's P the same way. */
    if (got.pc != want->pc || got.sp != want->sp || got.a != want->a || got.x != want->x ||
        got.y != want->y || got.p != (uint8_t)((want->p | 0x20U) & ~0x10U)) {
        return "final registers differ";
    }
    for (i = 0; i < test->final.ram_count; ++i) {
        if (machine->memory[test->final.ram[i].addr] != test->final.ram[i].value) {
            return "final memory differs";
        }
    }
    return NULL;
}

static char* read_file(const char* path) {
    FILE* file = fopen(path, "rb");
    char* text = NULL;
    long size;

    if (file == NULL) {
        return NULL;
    }
    if (fseek(file, 0, SEEK_END) == 0 && (size = ftell(file)) >= 0 &&
        fseek(file, 0, SEEK_SET) == 0) {
        text = malloc((size_t)size + 1);
        if (text != NULL && fread(text, 1, (size_t)size, file) == (size_t)size) {
            text[size] = '\0';
        } else {
            free(text);
            text = NULL;
        }
    }
    (void)fclose(file);
    return text;
}

static bool run_file(const char* path, unsigned opcode) {
    static machine_t machine;
    parser_t parser;
    case_t test;
    unsigned long cases = 0;
    unsigned long failures = 0;
    char* text = read_file(path);

    if (text == NULL) {
        fprintf(stderr, "$%02X: cannot read %s: %s\n", opcode, path, strerror(errno));
        return false;
    }
    parser = (parser_t){ text, true };
    expect(&parser, "[");
    while (parser.ok && !match(&parser, "]")) {
        const char* why;

        if (cases > 0) {
            expect(&parser, ",");
        }
        parse_case(&parser, &test);
        if (!parser.ok) {
            break;
        }
        ++cases;
        why = run_case(&machine, &test);
        if (why != NULL && failures++ == 0) {
            fprintf(stderr, "$%02X: first failure \"%s\": %s\n", opcode, test.name, why);
        }
    }
    if (!parser.ok) {
        fprintf(stderr, "$%02X: cannot parse %s after %lu cases\n", opcode, path, cases);
    }
    free(text);

    printf("$%02X: %lu cases, %lu failed\n", opcode, cases, failures);
    return parser.ok && cases > 0 && failures == 0;
}

int main(int argc, char** argv) {
    bool passed = true;
    int i;

    if (argc < 2) {
        fprintf(stderr, "usage: m6502_singlestep DIRECTORY [OPCODE...]\n");
        return EXIT_FAILURE;
    }
    /* With no opcode named, run all 256. */
    for (i = 0; i < (argc == 2 ? 256 : argc - 2); ++i) {
        char path[1024];
        char* end = NULL;
        unsigned long opcode = argc == 2 ? (unsigned long)i : strtoul(argv[i + 2], &end, 16);
        int length;

        if (argc > 2 && (end == argv[i + 2] || *end != '\0' || opcode > 0xFF)) {
            fprintf(stderr, "not an opcode: %s\n", argv[i + 2]);
            return EXIT_FAILURE;
        }
        length = snprintf(path, sizeof path, "%s/%02lx.json", argv[1], opcode);
        if (length < 0 || (size_t)length >= sizeof path) {
            fprintf(stderr, "path too long: %s\n", argv[1]);
            return EXIT_FAILURE;
        }
        passed = run_file(path, (unsigned)opcode) && passed;
    }
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
