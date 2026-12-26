/*
 * An NES-style memory map on the public API, using nes_map.h: 2 KB of RAM mirrored four times,
 * PPU registers mirrored every 8 bytes, 32 KB of PRG ROM, and a CPU with no decimal mode. The
 * program stores through two mirrors, reads a PPU register mirror, and adds in "decimal mode".
 */
#include "nes_map.h"

#include <m6502.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PRG_START UINT16_C(0x8000)
#define HALT UINT16_C(0x8019) /* the JMP that jumps to itself */

typedef struct {
    uint8_t ram[0x0800];
    uint8_t prg_rom[0x8000];
    uint8_t last_ppu_register; /* the register the last PPU access reached */
    unsigned ppu_accesses;
} machine_t;

static const uint8_t program[] = {
    0xA9, 0x37,       /* 8000  LDA #$37     */
    0x8D, 0x00, 0x08, /* 8002  STA $0800    the second mirror of $0000 */
    0xAD, 0x00, 0x18, /* 8005  LDA $1800    the fourth mirror, which reads it back */
    0x8D, 0x10, 0x00, /* 8008  STA $0010    */
    0xAD, 0x56, 0x34, /* 800B  LDA $3456    a mirror of PPU register 6 */
    0xF8,             /* 800E  SED          */
    0x18,             /* 800F  CLC          */
    0xA9, 0x19,       /* 8010  LDA #$19     */
    0x69, 0x01,       /* 8012  ADC #$01     $1A here; $20 on a chip with decimal mode */
    0x8D, 0x11, 0x00, /* 8014  STA $0011    */
    0xEA,             /* 8017  NOP          */
    0xEA,             /* 8018  NOP          */
    0x4C, 0x19, 0x80  /* 8019  JMP $8019    */
};

static uint8_t read_bus(void* context, uint16_t address, m6502_access_kind_t kind) {
    machine_t* machine = context;
    uint16_t index;

    (void)kind;
    switch (nes_decode(address, &index)) {
        case NES_RAM:
            return machine->ram[index];
        case NES_PPU:
            machine->last_ppu_register = (uint8_t)index;
            ++machine->ppu_accesses;
            return 0;
        case NES_PRG_ROM:
            return machine->prg_rom[index];
        default:
            return 0; /* no device here: this host has no registers, cartridge RAM or mapper */
    }
}

static void write_bus(void* context, uint16_t address, uint8_t value, m6502_access_kind_t kind) {
    machine_t* machine = context;
    uint16_t index;

    (void)kind;
    if (nes_decode(address, &index) == NES_RAM) {
        machine->ram[index] = value;
    }
}

int main(void) {
    static machine_t machine;
    const m6502_bus_t bus = {.context = &machine, .read = read_bus, .write = write_bus};
    const m6502_config_t config = nes_cpu_config();
    m6502_t cpu;

    memcpy(machine.prg_rom, program, sizeof program);
    machine.prg_rom[0x7FFC] = (uint8_t)(PRG_START & 0xFFU); /* the reset vector at $FFFC */
    machine.prg_rom[0x7FFD] = (uint8_t)(PRG_START >> 8);
    if (m6502_init(&cpu, &bus, &config) != M6502_OK || m6502_reset(&cpu) != M6502_OK) {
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

    printf("Read back through $1800 after writing $0800: $%02X\n"
           "PPU register reached by $3456: %u\n"
           "$19 + $01 with D set: $%02X\n",
           (unsigned)machine.ram[0x0010], (unsigned)machine.last_ppu_register,
           (unsigned)machine.ram[0x0011]);
    if (machine.ram[0x0000] != 0x37 || machine.ram[0x0010] != 0x37 ||
        machine.last_ppu_register != 6 || machine.ppu_accesses != 1 ||
        machine.ram[0x0011] != 0x1A) {
        fputs("wrong result\n", stderr);
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
