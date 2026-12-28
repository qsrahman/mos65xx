/*
 * The CPU on the bus in page_bus.h: 2 KB of RAM mirrored four times, a device with a few
 * registers, 32 KB of ROM that ignores writes, and an unmapped region that reads as open bus. The
 * program touches each, and the checks confirm what the bus did, and that peek has no effect.
 */
#include "page_bus.h"

#include <m6502.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROGRAM UINT16_C(0x8000)
#define HALT UINT16_C(0x801C) /* the JMP that jumps to itself */

typedef struct {
    unsigned reads;
    unsigned writes;
    uint16_t last_write_offset;
    uint8_t last_write_value;
} device_t;

static uint8_t device_read(void* context, uint16_t offset, m6502_access_kind_t kind) {
    device_t* device = context;

    (void)kind;
    ++device->reads;
    return (uint8_t)(0x40U + offset);
}

static void device_write(void* context, uint16_t offset, uint8_t value, m6502_access_kind_t kind) {
    device_t* device = context;

    (void)kind;
    ++device->writes;
    device->last_write_offset = offset;
    device->last_write_value = value;
}

static uint8_t device_peek(void* context, uint16_t offset) {
    (void)context;
    (void)offset;
    return 0xEE; /* a read would count; a peek must not */
}

static const uint8_t program[] = {
    0xA9, 0x37,       /* 8000  LDA #$37                                       */
    0x8D, 0x00, 0x08, /* 8002  STA $0800   the second mirror of $0000         */
    0xAD, 0x00, 0x00, /* 8005  LDA $0000   reads it back                      */
    0x85, 0x10,       /* 8008  STA $10                                        */
    0x8D, 0x00, 0x80, /* 800A  STA $8000   ROM drops it                       */
    0xAD, 0x05, 0x20, /* 800D  LDA $2005   the device, offset 5               */
    0x85, 0x11,       /* 8010  STA $11                                        */
    0xA9, 0x99,       /* 8012  LDA #$99                                       */
    0x8D, 0x03, 0x20, /* 8014  STA $2003   the device, offset 3               */
    0xAD, 0x00, 0x40, /* 8017  LDA $4000   nothing there: the bus's last byte */
    0x85, 0x12,       /* 801A  STA $12                                        */
    0x4C, 0x1C, 0x80  /* 801C  JMP $801C                                      */
};

static bool check(bool condition, const char* what) {
    if (!condition) {
        fprintf(stderr, "wrong result: %s\n", what);
    }
    return condition;
}

int main(void) {
    static uint8_t ram[0x0800];
    static uint8_t rom[0x8000];
    static page_bus_t bus;
    device_t device = {0};
    const page_bus_device_t device_map = {
        .context = &device, .read = device_read, .write = device_write, .peek = device_peek
    };
    const m6502_bus_t cpu_bus = page_bus_cpu_bus(&bus);
    m6502_t cpu;
    uint8_t latch;
    bool ok = true;

    memcpy(rom, program, sizeof program);
    rom[0x7FFC] = (uint8_t)(PROGRAM & 0xFFU); /* the reset vector at $FFFC */
    rom[0x7FFD] = (uint8_t)(PROGRAM >> 8);

    page_bus_init(&bus);
    if (!page_bus_map_ram(&bus, 0x00, 0x20, ram, sizeof ram) ||
        !page_bus_map_device(&bus, 0x20, 1, &device_map) ||
        !page_bus_map_rom(&bus, 0x80, 0x80, rom, sizeof rom) ||
        m6502_init(&cpu, &cpu_bus, NULL) != M6502_OK || m6502_reset(&cpu) != M6502_OK) {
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

    printf("Read back through $0000 after writing $0800: $%02X\n"
           "Device offset 5 read: $%02X; offset %u written with $%02X\n"
           "Unmapped $4000 read: $%02X\n",
           (unsigned)ram[0x10], (unsigned)ram[0x11], (unsigned)device.last_write_offset,
           (unsigned)device.last_write_value, (unsigned)ram[0x12]);
    ok &= check(ram[0x00] == 0x37 && ram[0x10] == 0x37, "RAM mirror");
    ok &= check(rom[0] == 0xA9, "ROM write dropped");
    ok &= check(ram[0x11] == 0x45 && device.reads == 1, "device read at offset 5");
    ok &= check(device.writes == 1 && device.last_write_offset == 3 &&
                    device.last_write_value == 0x99, "device write at offset 3");
    ok &= check(ram[0x12] == 0x40, "open bus returns the address's high byte");

    /* A peek reads without side effects: no device access, no change to the latch. */
    latch = bus.latch;
    ok &= check(page_bus_peek(&bus, 0x1810) == 0x37, "peek of a RAM mirror");
    ok &= check(page_bus_peek(&bus, 0x8000) == 0xA9, "peek of ROM");
    ok &= check(page_bus_peek(&bus, 0x2000) == 0xEE && device.reads == 1, "peek of a device");
    ok &= check(page_bus_peek(&bus, 0x4000) == latch && bus.latch == latch, "peek of nothing");

    /* Rejected mappings change nothing. */
    ok &= check(!page_bus_map_ram(&bus, 0xFF, 2, ram, sizeof ram) && !page_bus_map_ram(&bus, 0, 1, ram, 100),
                "bad range or size");
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
