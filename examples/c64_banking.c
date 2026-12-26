/*
 * A C64-style memory map on the public API: 64 KB of RAM under BASIC, KERNAL and character ROM and
 * an I/O area, banked by the 6510 port with c64_banking.h. The program fills RAM under the BASIC
 * ROM, switches the ROM out and reads it back, then switches the I/O area in.
 */
#include "c64_banking.h"

#include <m6502.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROGRAM UINT16_C(0x8000)
#define HALT UINT16_C(0x802C) /* the JMP that jumps to itself */
#define BASIC_MARKER 0xB0U    /* what the stand-in BASIC ROM holds */
#define IO_MARKER 0xD0U       /* what the stand-in I/O area reads */

typedef struct {
    uint8_t ram[65536];
    uint8_t basic_rom[0x2000];
    uint8_t kernal_rom[0x2000];
    uint8_t char_rom[0x1000];
    m6510_port_t port;
} machine_t;

static const uint8_t program[] = {
    0xA9, 0x2F,       /* 8000  LDA #$2F     */
    0x85, 0x00,       /* 8002  STA $00      bits 0-3 and 5 become outputs */
    0xA9, 0x37,       /* 8004  LDA #$37     mode 31, the power-on map */
    0x85, 0x01,       /* 8006  STA $01      */
    0xAD, 0x00, 0xA0, /* 8008  LDA $A000    reads the BASIC ROM */
    0x8D, 0x00, 0x02, /* 800B  STA $0200    */
    0xA9, 0x55,       /* 800E  LDA #$55     */
    0x8D, 0x00, 0xA0, /* 8010  STA $A000    goes to the RAM beneath the ROM */
    0xA9, 0x36,       /* 8013  LDA #$36     LORAM low: RAM at $A000 */
    0x85, 0x01,       /* 8015  STA $01      */
    0xAD, 0x00, 0xA0, /* 8017  LDA $A000    reads that RAM */
    0x8D, 0x01, 0x02, /* 801A  STA $0201    */
    0xA9, 0x35,       /* 801D  LDA #$35     HIRAM low, CHAREN high: I/O at $D000 */
    0x85, 0x01,       /* 801F  STA $01      */
    0xAD, 0x00, 0xD0, /* 8021  LDA $D000    reads the I/O area */
    0x8D, 0x02, 0x02, /* 8024  STA $0202    */
    0xA5, 0x01,       /* 8027  LDA $01      reads the port back */
    0x8D, 0x03, 0x02, /* 8029  STA $0203    */
    0x4C, 0x2C, 0x80  /* 802C  JMP $802C    */
};

/* The mode table of the C64-Wiki "Bankswitching" page, no cartridge: $A000, $D000 and $E000. */
static bool mode_table_matches(void) {
    static const c64_zone_t table[8][3] = {
        /* CHAREN HIRAM LORAM, as a number from 0 to 7 */
        {C64_RAM, C64_RAM, C64_RAM},               /* 000: mode 24 */
        {C64_RAM, C64_CHAR_ROM, C64_RAM},          /* 001: mode 25 */
        {C64_RAM, C64_CHAR_ROM, C64_KERNAL_ROM},   /* 010: mode 26 */
        {C64_BASIC_ROM, C64_CHAR_ROM, C64_KERNAL_ROM}, /* 011: mode 27 */
        {C64_RAM, C64_RAM, C64_RAM},               /* 100: mode 28 */
        {C64_RAM, C64_IO, C64_RAM},                /* 101: mode 29 */
        {C64_RAM, C64_IO, C64_KERNAL_ROM},         /* 110: mode 30 */
        {C64_BASIC_ROM, C64_IO, C64_KERNAL_ROM},   /* 111: mode 31 */
    };

    for (uint8_t levels = 0; levels < 8; ++levels) {
        if (c64_zone(levels, 0xA000) != table[levels][0] ||
            c64_zone(levels, 0xD000) != table[levels][1] ||
            c64_zone(levels, 0xE000) != table[levels][2]) {
            return false;
        }
    }
    return true;
}

static uint8_t read_bus(void* context, uint16_t address, m6502_access_kind_t kind) {
    const machine_t* machine = context;
    uint8_t value;

    (void)kind;
    if (m6510_port_read(&machine->port, address, &value)) {
        return value;
    }
    switch (c64_zone(m6510_port_levels(&machine->port), address)) {
        case C64_BASIC_ROM:
            return machine->basic_rom[address - 0xA000U];
        case C64_KERNAL_ROM:
            return machine->kernal_rom[address - 0xE000U];
        case C64_CHAR_ROM:
            return machine->char_rom[address - 0xD000U];
        case C64_IO:
            return IO_MARKER;
        case C64_RAM:
            break;
    }
    return machine->ram[address];
}

static void write_bus(void* context, uint16_t address, uint8_t value, m6502_access_kind_t kind) {
    machine_t* machine = context;

    (void)kind;
    if (m6510_port_write(&machine->port, address, value)) {
        return;
    }
    if (c64_zone(m6510_port_levels(&machine->port), address) == C64_IO) {
        return; /* a device register; this host has none */
    }
    machine->ram[address] = value; /* ROM is read only: a write reaches the RAM beneath it */
}

int main(void) {
    static machine_t machine;
    const m6502_bus_t bus = {.context = &machine, .read = read_bus, .write = write_bus};
    m6502_t cpu;

    memset(machine.basic_rom, (int)BASIC_MARKER, sizeof machine.basic_rom);
    /* The reset vector is read from the KERNAL ROM, which the power-on map shows. */
    machine.kernal_rom[0x1FFC] = (uint8_t)(PROGRAM & 0xFFU);
    machine.kernal_rom[0x1FFD] = (uint8_t)(PROGRAM >> 8);
    memcpy(&machine.ram[PROGRAM], program, sizeof program);
    machine.port.pins = 0x17; /* the control lines held high, and the cassette sense line high */

    if (m6502_init(&cpu, &bus, NULL) != M6502_OK || m6502_reset(&cpu) != M6502_OK) {
        fputs("cannot start the CPU\n", stderr);
        return EXIT_FAILURE;
    }
    for (unsigned cycles = 0; cycles < 1000; ++cycles) {
        m6502_cycle_info_t cycle;
        m6502_tick_result_t result;

        if (m6502_tick(&cpu, &cycle, &result) != M6502_OK) {
            fputs("tick failed\n", stderr);
            return EXIT_FAILURE;
        }
        if (cycle.sync && cycle.addr == HALT) {
            break;
        }
    }

    printf("$A000 with BASIC in: $%02X\n$A000 with RAM in:   $%02X\n$D000 with I/O in:   $%02X\n"
           "$01 read back:       $%02X\n",
           (unsigned)machine.ram[0x0200], (unsigned)machine.ram[0x0201],
           (unsigned)machine.ram[0x0202], (unsigned)machine.ram[0x0203]);
    if (!mode_table_matches() || machine.ram[0x0200] != BASIC_MARKER ||
        machine.ram[0x0201] != 0x55 || machine.ram[0x0202] != IO_MARKER ||
        machine.ram[0x0203] != 0x35) {
        fputs("wrong result\n", stderr);
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
