/*
 * The NES CPU's address decoding and chip configuration, as a bus-side helper for a host. The CPU
 * library models the NMOS 6502 only, so none of this is in it: copy this header into an NES host
 * and call it from the bus callbacks.
 *
 * Documented, from the nesdev wiki pages "CPU memory map" and "2A03": 2 KB of internal RAM at
 * $0000-$07FF, mirrored through $1FFF; the PPU registers at $2000-$2007, repeating every 8
 * bytes through $3FFF; the APU and I/O registers at $4000-$4017; $4018-$401F normally disabled;
 * everything from $4020 on belongs to the cartridge, conventionally with PRG RAM at $6000-$7FFF
 * and PRG ROM at $8000-$FFFF; and the 2A03's 6502 core has no decimal mode.
 *
 * Not modelled: the registers themselves, the cartridge's mapper, OAM DMA and DMC DMA (see
 * dma.c for how a host stalls the CPU), and the 2A07 of the PAL machine.
 */
#ifndef NES_MAP_H
#define NES_MAP_H

#include <m6502.h>
#include <stdint.h>

typedef enum {
    NES_RAM,         /* index is the offset into the 2 KB */
    NES_PPU,         /* index is the register, 0 to 7 */
    NES_APU_IO,      /* index is the offset from $4000 */
    NES_DISABLED,    /* $4018-$401F */
    NES_CARTRIDGE,   /* $4020-$5FFF; index is the offset from $4020 */
    NES_PRG_RAM,     /* index is the offset from $6000 */
    NES_PRG_ROM      /* index is the offset from $8000 */
} nes_region_t;

static inline nes_region_t nes_decode(uint16_t address, uint16_t* index) {
    if (address < 0x2000U) {
        *index = (uint16_t)(address & 0x07FFU);
        return NES_RAM;
    }
    if (address < 0x4000U) {
        *index = (uint16_t)(address & 0x0007U);
        return NES_PPU;
    }
    if (address < 0x4018U) {
        *index = (uint16_t)(address - 0x4000U);
        return NES_APU_IO;
    }
    if (address < 0x4020U) {
        *index = (uint16_t)(address - 0x4018U);
        return NES_DISABLED;
    }
    if (address < 0x6000U) {
        *index = (uint16_t)(address - 0x4020U);
        return NES_CARTRIDGE;
    }
    if (address < 0x8000U) {
        *index = (uint16_t)(address - 0x6000U);
        return NES_PRG_RAM;
    }
    *index = (uint16_t)(address - 0x8000U);
    return NES_PRG_ROM;
}

/* The 2A03's core has no decimal mode, so ADC and SBC stay binary whatever D says. */
static inline m6502_config_t nes_cpu_config(void) {
    m6502_config_t config = {0};

    config.unstable_magic = M6502_DEFAULT_UNSTABLE_MAGIC;
    config.decimal_disabled = true;
    return config;
}

#endif
