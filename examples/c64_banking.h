/*
 * The 6510's on-chip I/O port and the C64's memory banking, as a bus-side helper for a host. The
 * CPU library models the NMOS 6502 only, so none of this is in it: copy this header into a C64
 * host and call it from the bus callbacks.
 *
 * Verified, from the C64-Wiki pages "Zeropage" and "Bankswitching": the data direction register
 * is at $00 (a 0 bit is an input, a 1 bit an output) and the port at $01; bits 0, 1 and 2 of the
 * port are LORAM, HIRAM and CHAREN; the memory map for each of their eight values with no
 * cartridge (mode table, c64_zone below); mode 31, all three high, is the default.
 *
 * Chosen here, not found in those pages, so check a datasheet before relying on them:
 *  - A read of $01 returns the latch for output bits and the pin level (m6510_port_t.pins) for
 *    input bits, and the banking follows the same levels, so an input bit reads as the pin does.
 *  - Reset clears the direction register and the latch; the host sets pins, whose control bits
 *    should be high (the C64 holds them high, which gives mode 31 until the program sets $00).
 *  - Reads of $00 return the register. Bits 6 and 7 are stored like the others: the standard 6510
 *    has no pins for them, and what they read on a chip is not modelled.
 *  - Writes to an address where ROM is read always go to the RAM beneath it.
 */
#ifndef C64_BANKING_H
#define C64_BANKING_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t ddr;  /* $00 */
    uint8_t data; /* the output latch behind $01 */
    uint8_t pins; /* the levels the machine drives on the pins; inputs read these */
} m6510_port_t;

/* The levels on the pins, which is what $01 reads and what the banking follows. */
static inline uint8_t m6510_port_levels(const m6510_port_t* port) {
    return (uint8_t)((port->data & port->ddr) | (port->pins & ~port->ddr));
}

/* Returns true, and the value, if the address is the direction register or the port. */
static inline bool m6510_port_read(const m6510_port_t* port, uint16_t address, uint8_t* value) {
    if (address > 1U) {
        return false;
    }
    *value = address == 0U ? port->ddr : m6510_port_levels(port);
    return true;
}

/* Returns true if the address is the direction register or the port, and stores the value. */
static inline bool m6510_port_write(m6510_port_t* port, uint16_t address, uint8_t value) {
    if (address > 1U) {
        return false;
    }
    if (address == 0U) {
        port->ddr = value;
    } else {
        port->data = value;
    }
    return true;
}

typedef enum { C64_RAM, C64_BASIC_ROM, C64_KERNAL_ROM, C64_CHAR_ROM, C64_IO } c64_zone_t;

/* What a read of the address sees, from the port levels (LORAM bit 0, HIRAM 1, CHAREN 2). */
static inline c64_zone_t c64_zone(uint8_t levels, uint16_t address) {
    const bool loram = (levels & 0x01U) != 0;
    const bool hiram = (levels & 0x02U) != 0;
    const bool charen = (levels & 0x04U) != 0;

    if (address >= 0xA000U && address <= 0xBFFFU) {
        return loram && hiram ? C64_BASIC_ROM : C64_RAM;
    }
    if (address >= 0xD000U && address <= 0xDFFFU) {
        if (!loram && !hiram) {
            return C64_RAM;
        }
        return charen ? C64_IO : C64_CHAR_ROM;
    }
    if (address >= 0xE000U) {
        return hiram ? C64_KERNAL_ROM : C64_RAM;
    }
    return C64_RAM;
}

#endif
