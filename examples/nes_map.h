/*
 * The NES CPU's address map and chip configuration, as a helper for a host built on page_bus.h.
 * The CPU library models the NMOS 6502 only, so none of this is in it: copy this header with
 * page_bus.h into an NES host.
 *
 * Documented, from the nesdev wiki pages "CPU memory map" and "2A03": 2 KB of internal RAM at
 * $0000-$07FF, mirrored through $1FFF; the PPU registers at $2000-$2007, repeating every 8
 * bytes through $3FFF; the APU and I/O registers at $4000-$4017; $4018-$401F normally disabled;
 * everything from $4020 on belongs to the cartridge, conventionally with PRG RAM at $6000-$7FFF
 * and PRG ROM at $8000-$FFFF; and the 2A03's 6502 core has no decimal mode.
 *
 * nes_map maps the RAM, the PPU device and the PRG ROM. The PPU device is mapped over all of
 * $2000-$3FFF and receives offsets from $2000, so it keeps the low 3 bits itself. A 16 KB ROM
 * repeats through $8000-$FFFF. $4000-$5FFF and $6000-$7FFF are left unmapped, reading as open bus:
 * the page table cannot split $4000-$401F from the cartridge's $4020-$40FF, so a host with an APU
 * maps page $40 to a device that decodes both, and one with PRG RAM calls page_bus_map_ram.
 *
 * Not modelled: the registers themselves, the cartridge's mapper, OAM DMA and DMC DMA (see
 * dma.c for how a host stalls the CPU), and the 2A07 of the PAL machine.
 */
#ifndef NES_MAP_H
#define NES_MAP_H

#include "page_bus.h"

#include <m6502.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ram is 2 KB; prg_size is a multiple of 256 that fits $8000-$FFFF. False, if a mapping fails. */
static inline bool nes_map(page_bus_t* bus, uint8_t* ram, const page_bus_device_t* ppu,
                           const uint8_t* prg_rom, size_t prg_size) {
    return page_bus_map_ram(bus, 0x00, 0x20, ram, 0x0800) &&
           page_bus_map_device(bus, 0x20, 0x20, ppu) &&
           page_bus_map_rom(bus, 0x80, 0x80, prg_rom, prg_size);
}

/* The 2A03's core has no decimal mode, so ADC and SBC stay binary whatever D says. */
static inline m6502_config_t nes_cpu_config(void) {
    m6502_config_t config = {0};

    config.unstable_magic = M6502_DEFAULT_UNSTABLE_MAGIC;
    config.decimal_disabled = true;
    return config;
}

#endif
