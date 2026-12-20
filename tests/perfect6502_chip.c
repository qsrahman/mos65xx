/*
 * Includes perfect6502.c itself to reach its node names, so that none of the netlist data has to be
 * copied here. Built only with M6502_PERFECT6502_DIR, and without this project's warnings.
 */
#include <stddef.h>
#include <string.h>

#include "perfect6502.c"
#include "perfect6502_chip.h"

/* The SYNC pin's node, which upstream leaves commented out in its enum. */
#define SYNC_NODE 539

static void* chip;

uint8_t* chip_start(void) {
    /* The chip reads memory while starting, so clear it to start the same way every time. */
    memset(memory, 0, sizeof memory);
    chip = initAndResetChip();
    /* Upstream leaves SO low; raise it so that a test can give it a falling edge. */
    setNode(chip, so, 1);
    return memory;
}

void chip_stop(void) {
    destroyChip(chip);
    chip = NULL;
}

bool chip_sync(void) {
    return isNodeHigh(chip, SYNC_NODE);
}

chip_bus_t chip_cycle(chip_pins_t pins) {
    chip_bus_t bus;

    setNode(chip, res, !pins.res);
    setNode(chip, so, !pins.so);
    step(chip);
    /*
     * IRQ, NMI and RDY change between the two clock phases, so that a line set before a tick is
     * the one the chip samples in that cycle.
     */
    setNode(chip, irq, !pins.irq);
    setNode(chip, nmi, !pins.nmi);
    setNode(chip, rdy, pins.rdy);
    step(chip);
    bus.addr = readAddressBus(chip);
    bus.data = readDataBus(chip);
    bus.write = !readRW(chip);
    bus.sync = chip_sync();
    return bus;
}

void chip_registers(uint8_t out[5]) {
    out[0] = readA(chip);
    out[1] = readX(chip);
    out[2] = readY(chip);
    out[3] = readSP(chip);
    out[4] = readP(chip);
}
