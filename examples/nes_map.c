/*
 * An NES-style memory map on the public API, using nes_map.h and page_bus.h: 2 KB of RAM mirrored
 * four times, PPU registers mirrored every 8 bytes, 32 KB of PRG ROM, and a CPU with no decimal
 * mode. The program stores through two mirrors, reads a PPU register mirror, and adds in
 * "decimal mode".
 */
#include "nes_map.h"

#include <m6502.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PRG_START UINT16_C(0x8000)
#define HALT UINT16_C(0x8019) /* the JMP that jumps to itself */

typedef struct {
    uint8_t last_register; /* the register the last PPU access reached */
    unsigned accesses;
} ppu_t;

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

/* A stand-in PPU: it remembers which register an access reached. The offset counts from $2000. */
static uint8_t ppu_read(void* context, uint16_t offset, m6502_access_kind_t kind) {
    ppu_t* ppu = context;

    (void)kind;
    ppu->last_register = (uint8_t)(offset & 7U);
    ++ppu->accesses;
    return 0;
}

static void ppu_write(void* context, uint16_t offset, uint8_t value, m6502_access_kind_t kind) {
    (void)context;
    (void)offset;
    (void)value;
    (void)kind;
}

int main(void) {
    static uint8_t ram[0x0800];
    static uint8_t prg_rom[0x8000];
    static page_bus_t page_bus;
    ppu_t ppu = {0};
    const page_bus_device_t ppu_map = {.context = &ppu, .read = ppu_read, .write = ppu_write};
    const m6502_bus_t bus = page_bus_cpu_bus(&page_bus);
    const m6502_config_t config = nes_cpu_config();
    m6502_t cpu;

    memcpy(prg_rom, program, sizeof program);
    prg_rom[0x7FFC] = (uint8_t)(PRG_START & 0xFFU); /* the reset vector at $FFFC */
    prg_rom[0x7FFD] = (uint8_t)(PRG_START >> 8);
    page_bus_init(&page_bus);
    if (!nes_map(&page_bus, ram, &ppu_map, prg_rom, sizeof prg_rom) ||
        m6502_init(&cpu, &bus, &config) != M6502_OK || m6502_reset(&cpu) != M6502_OK) {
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
           (unsigned)ram[0x0010], (unsigned)ppu.last_register,
           (unsigned)ram[0x0011]);
    if (ram[0x0000] != 0x37 || ram[0x0010] != 0x37 ||
        ppu.last_register != 6 || ppu.accesses != 1 ||
        ram[0x0011] != 0x1A) {
        fputs("wrong result\n", stderr);
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
