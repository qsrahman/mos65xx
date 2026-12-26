/*
 * A host with devices on the bus, using only the public API: a timer that raises IRQ, a source
 * of NMI, and a console register. It shows the parts that need care in a real machine: devices
 * are clocked once per CPU cycle, IRQ is a level the program must acknowledge, and NMI is an edge.
 */
#include <m6502.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROGRAM UINT16_C(0x8000)
#define IRQ_HANDLER UINT16_C(0x9000)
#define NMI_HANDLER UINT16_C(0x9100)
#define HALT UINT16_C(0x801D) /* the JMP that jumps to itself */

#define TIMER_ACK UINT16_C(0xD000) /* any write acknowledges the timer's IRQ */
#define CONSOLE UINT16_C(0xD001)   /* a write prints the character */
#define IRQ_PERIOD 100             /* cycles between timer interrupts */
#define NMI_PERIOD 500             /* cycles between NMIs */

/* In RAM: the counters the handlers increment. */
#define IRQ_COUNT_ADDRESS UINT16_C(0x00)
#define NMI_COUNT_ADDRESS UINT16_C(0x01)

typedef struct {
    uint8_t memory[65536];
    bool irq_acknowledged; /* set by the bus, applied to the IRQ line between cycles */
    unsigned acknowledged; /* IRQs the program acknowledged */
} machine_t;

/* Waits for three NMIs, prints "OK" and stops. IRQs are enabled throughout. */
static const uint8_t main_program[] = {
    0xA9, 0x00,       /* 8000  LDA #$00     */
    0x85, 0x00,       /* 8002  STA $00      IRQ count   */
    0x85, 0x01,       /* 8004  STA $01      NMI count   */
    0x58,             /* 8006  CLI          */
    0xA5, 0x01,       /* 8007  LDA $01      */
    0xC9, 0x03,       /* 8009  CMP #$03     */
    0xD0, 0xFA,       /* 800B  BNE $8007    */
    0x78,             /* 800D  SEI          */
    0xA9, 0x4F,       /* 800E  LDA #'O'     */
    0x8D, 0x01, 0xD0, /* 8010  STA $D001    */
    0xA9, 0x4B,       /* 8013  LDA #'K'     */
    0x8D, 0x01, 0xD0, /* 8015  STA $D001    */
    0xA9, 0x0A,       /* 8018  LDA #$0A     */
    0x8D, 0x01, 0xD0, /* 801A  STA $D001    */
    0x4C, 0x1D, 0x80  /* 801D  JMP $801D    */
};

/* Acknowledges the timer, which drops the IRQ line, and counts the interrupt. */
static const uint8_t irq_handler[] = {
    0x48,             /* 9000  PHA          */
    0x8D, 0x00, 0xD0, /* 9001  STA $D000    */
    0xE6, 0x00,       /* 9004  INC $00      */
    0x68,             /* 9006  PLA          */
    0x40              /* 9007  RTI          */
};

static const uint8_t nmi_handler[] = {
    0xE6, 0x01, /* 9100  INC $01 */
    0x40        /* 9102  RTI     */
};

static uint8_t read_bus(void* context, uint16_t address, m6502_access_kind_t kind) {
    const machine_t* machine = context;

    (void)kind;
    return machine->memory[address];
}

static void write_bus(void* context, uint16_t address, uint8_t value, m6502_access_kind_t kind) {
    machine_t* machine = context;

    (void)kind;
    if (address == TIMER_ACK) {
        machine->irq_acknowledged = true;
        ++machine->acknowledged;
    } else if (address == CONSOLE) {
        putchar(value);
    } else {
        machine->memory[address] = value;
    }
}

/* Stores a little-endian address at a vector. */
static void set_vector(machine_t* machine, uint16_t vector, uint16_t target) {
    machine->memory[vector] = (uint8_t)(target & 0xFFU);
    machine->memory[vector + 1U] = (uint8_t)(target >> 8);
}

int main(void) {
    static machine_t machine;
    const m6502_bus_t bus = {.context = &machine, .read = read_bus, .write = write_bus};
    m6502_t cpu;
    uint64_t clock = 0;
    bool nmi_pulse = false;
    unsigned irqs_raised = 0;

    memcpy(&machine.memory[PROGRAM], main_program, sizeof main_program);
    memcpy(&machine.memory[IRQ_HANDLER], irq_handler, sizeof irq_handler);
    memcpy(&machine.memory[NMI_HANDLER], nmi_handler, sizeof nmi_handler);
    set_vector(&machine, 0xFFFA, NMI_HANDLER);
    set_vector(&machine, 0xFFFC, PROGRAM);
    set_vector(&machine, 0xFFFE, IRQ_HANDLER);
    if (m6502_init(&cpu, &bus, NULL) != M6502_OK || m6502_reset(&cpu) != M6502_OK) {
        fputs("cannot start the CPU\n", stderr);
        return EXIT_FAILURE;
    }

    /* The limit ends the run should the program never finish. */
    while (clock < 5000) {
        m6502_cycle_info_t cycle;
        m6502_tick_result_t result;

        if (m6502_tick(&cpu, &cycle, &result) != M6502_OK) {
            fputs("tick failed\n", stderr);
            return EXIT_FAILURE;
        }
        ++clock;

        /* Devices advance once per CPU cycle, after the cycle's bus access. */
        if (clock % IRQ_PERIOD == 0) {
            ++irqs_raised;
            (void)m6502_set_irq_line(&cpu, true); /* a level: held until the program acknowledges */
        }
        if (machine.irq_acknowledged) {
            machine.irq_acknowledged = false;
            (void)m6502_set_irq_line(&cpu, false);
        }
        /* An NMI is an edge, so a pulse of one cycle is enough: assert, then release. */
        if (nmi_pulse) {
            nmi_pulse = false;
            (void)m6502_set_nmi_line(&cpu, false);
        } else if (clock % NMI_PERIOD == 0) {
            nmi_pulse = true;
            (void)m6502_set_nmi_line(&cpu, true);
        }

        if (cycle.sync && (cycle.addr == IRQ_HANDLER || cycle.addr == NMI_HANDLER)) {
            printf("cycle %4llu  %s handler\n", (unsigned long long)clock,
                   cycle.addr == IRQ_HANDLER ? "IRQ" : "NMI");
        }
        if (cycle.sync && cycle.addr == HALT) {
            break;
        }
    }

    printf("%u IRQs raised, %u handled; %u NMIs; %llu cycles\n", irqs_raised,
           (unsigned)machine.memory[IRQ_COUNT_ADDRESS],
           (unsigned)machine.memory[NMI_COUNT_ADDRESS], (unsigned long long)clock);
    if (machine.memory[NMI_COUNT_ADDRESS] != 3 || machine.acknowledged == 0 ||
        machine.memory[IRQ_COUNT_ADDRESS] != machine.acknowledged) {
        fputs("wrong result\n", stderr);
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
