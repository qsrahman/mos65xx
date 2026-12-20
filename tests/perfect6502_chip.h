/*
 * A small interface to the perfect6502 transistor-level simulation, which stays outside this
 * repository. One call of chip_cycle is one CPU cycle.
 */
#ifndef PERFECT6502_CHIP_H
#define PERFECT6502_CHIP_H

#include <stdbool.h>
#include <stdint.h>

/* The input pins. true means active for all of them but RDY, where true means ready. */
typedef struct {
    bool irq, nmi, rdy, so, res;
} chip_pins_t;

typedef struct {
    uint16_t addr;
    uint8_t data;
    bool write;
    bool sync; /* an opcode fetch */
} chip_bus_t;

/* One chip at a time: perfect6502 keeps its 64 KiB memory in a global, returned here. */
uint8_t* chip_start(void);
void chip_stop(void);
chip_bus_t chip_cycle(chip_pins_t pins);
/* Whether the chip is fetching an opcode in the cycle just run. */
bool chip_sync(void);
/* A, X, Y, SP and P as they are inside the chip now. */
void chip_registers(uint8_t out[5]);

#endif
