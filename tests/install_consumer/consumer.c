#include <m6502.h>

#include <stdio.h>

/* Runs 20 cycles of NOPs after a reset and checks that the library links and runs. */
static uint8_t read_nop(void* context, uint16_t address, m6502_access_kind_t kind) {
    (void)context;
    (void)address;
    (void)kind;
    return 0xEA;
}

static void write_ignore(void* context, uint16_t address, uint8_t value, m6502_access_kind_t kind) {
    (void)context;
    (void)address;
    (void)value;
    (void)kind;
}

int main(void) {
    m6502_bus_t bus = {.read = read_nop, .write = write_ignore};
    m6502_t cpu;
    uint64_t cycles = 0;
    if (m6502_init(&cpu, &bus, NULL) != M6502_OK || m6502_reset(&cpu) != M6502_OK ||
        m6502_run(&cpu, 20, &cycles) != M6502_OK || cycles != 20) {
        puts("consumer_c failed");
        return 1;
    }
    puts("consumer_c ok");
    return 0;
}
