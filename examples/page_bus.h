/*
 * A ready-made bus for a host, so that it need not write its own read, write and peek callbacks:
 * copy this header, map RAM, ROM and devices into the 64 KB space, and pass page_bus_cpu_bus() to
 * m6502_init. The CPU library has no bus of its own (the host owns memory), so none of this is in it.
 *
 * The space is 256 pages of 256 bytes, and each page is one of
 *   - memory: RAM reads and writes, ROM reads and drops writes; a region can mirror a smaller
 *     block, so 2 KB of RAM mapped over $0000-$1FFF repeats four times;
 *   - a device: its callbacks get the offset from where the device was mapped, and mask it
 *     themselves to repeat a register block smaller than a page;
 *   - nothing: a read returns the last byte on the data bus, as on a real board, and a write is lost.
 * Remapping a page is how a host does bank switching. A page with a read pointer and a different
 * write pointer, set through bus->pages, is RAM under ROM, which a write reaches and a read does not.
 *
 * The bus owns no memory and allocates none. The kind of access is passed to a device for tracing
 * only and, as the CPU library requires, must not change what the device does. Not modelled:
 * clocking devices, interrupt lines and DMA, which belong to the host's loop (see devices.c, dma.c).
 */
#ifndef PAGE_BUS_H
#define PAGE_BUS_H

#include <m6502.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PAGE_BUS_PAGES 256U
#define PAGE_BUS_PAGE_SIZE 256U

/* peek may be null: a debugger then sees the data bus's last value and the device is left alone. */
typedef struct {
    void* context;
    uint8_t (*read)(void* context, uint16_t offset, m6502_access_kind_t kind);
    void (*write)(void* context, uint16_t offset, uint8_t value, m6502_access_kind_t kind);
    uint8_t (*peek)(void* context, uint16_t offset); /* must have no side effects */
} page_bus_device_t;

typedef struct {
    const uint8_t* read;  /* the page's first byte, or null if a read goes to the device or nowhere */
    uint8_t* write;       /* null if a write goes to the device or is dropped */
    const page_bus_device_t* device;
    uint16_t base;        /* where the device was mapped; its offsets count from here */
} page_bus_page_t;

typedef struct {
    page_bus_page_t pages[PAGE_BUS_PAGES];
    uint8_t latch; /* the last byte on the data bus: what an unmapped read returns */
} page_bus_t;

/* Every page starts unmapped. */
static inline void page_bus_init(page_bus_t* bus) {
    *bus = (page_bus_t){0};
}

static inline bool page_bus_range_valid(unsigned first_page, unsigned pages) {
    return pages != 0 && first_page < PAGE_BUS_PAGES && pages <= PAGE_BUS_PAGES - first_page;
}

/*
 * Maps pages pages from first_page onto memory, which repeats when the region is longer than size.
 * size is a nonzero multiple of 256. Returns false, mapping nothing, for a bad range or size.
 */
static inline bool page_bus_map_memory(page_bus_t* bus, unsigned first_page, unsigned pages,
                                       uint8_t* memory, size_t size, bool writable) {
    if (!page_bus_range_valid(first_page, pages) || size == 0 || size % PAGE_BUS_PAGE_SIZE != 0) {
        return false;
    }
    for (unsigned i = 0; i < pages; ++i) {
        uint8_t* page = memory + ((size_t)i * PAGE_BUS_PAGE_SIZE) % size;

        bus->pages[first_page + i] =
            (page_bus_page_t){.read = page, .write = writable ? page : NULL};
    }
    return true;
}

static inline bool page_bus_map_ram(page_bus_t* bus, unsigned first_page, unsigned pages,
                                    uint8_t* memory, size_t size) {
    return page_bus_map_memory(bus, first_page, pages, memory, size, true);
}

/* Reads come from memory and writes are dropped; the bytes are never written through this map. */
static inline bool page_bus_map_rom(page_bus_t* bus, unsigned first_page, unsigned pages,
                                    const uint8_t* memory, size_t size) {
    return page_bus_map_memory(bus, first_page, pages, (uint8_t*)(uintptr_t)memory, size, false);
}

/* device must outlive the mapping; its read and write are required. */
static inline bool page_bus_map_device(page_bus_t* bus, unsigned first_page, unsigned pages,
                                       const page_bus_device_t* device) {
    if (!page_bus_range_valid(first_page, pages) || device == NULL || device->read == NULL ||
        device->write == NULL) {
        return false;
    }
    for (unsigned i = 0; i < pages; ++i) {
        bus->pages[first_page + i] =
            (page_bus_page_t){.device = device, .base = (uint16_t)(first_page * PAGE_BUS_PAGE_SIZE)};
    }
    return true;
}

static inline bool page_bus_unmap(page_bus_t* bus, unsigned first_page, unsigned pages) {
    if (!page_bus_range_valid(first_page, pages)) {
        return false;
    }
    for (unsigned i = 0; i < pages; ++i) {
        bus->pages[first_page + i] = (page_bus_page_t){0};
    }
    return true;
}

/* The callbacks m6502_bus_t takes; its context is the page_bus_t. */
static inline uint8_t page_bus_read(void* context, uint16_t address, m6502_access_kind_t kind) {
    page_bus_t* bus = context;
    const page_bus_page_t* page = &bus->pages[address >> 8];

    if (page->read != NULL) {
        bus->latch = page->read[address & 0xFFU];
    } else if (page->device != NULL) {
        bus->latch = page->device->read(page->device->context, (uint16_t)(address - page->base), kind);
    }
    return bus->latch;
}

static inline void page_bus_write(void* context, uint16_t address, uint8_t value,
                                  m6502_access_kind_t kind) {
    page_bus_t* bus = context;
    const page_bus_page_t* page = &bus->pages[address >> 8];

    bus->latch = value; /* the CPU drives the bus whether or not anything listens */
    if (page->write != NULL) {
        page->write[address & 0xFFU] = value;
    } else if (page->device != NULL) {
        page->device->write(page->device->context, (uint16_t)(address - page->base), value, kind);
    }
}

/* A read for a debugger or disassembler: it changes neither a device nor the latch. */
static inline uint8_t page_bus_peek(void* context, uint16_t address) {
    const page_bus_t* bus = context;
    const page_bus_page_t* page = &bus->pages[address >> 8];

    if (page->read != NULL) {
        return page->read[address & 0xFFU];
    }
    if (page->device != NULL && page->device->peek != NULL) {
        return page->device->peek(page->device->context, (uint16_t)(address - page->base));
    }
    return bus->latch;
}

static inline m6502_bus_t page_bus_cpu_bus(page_bus_t* bus) {
    return (m6502_bus_t){
        .context = bus, .read = page_bus_read, .write = page_bus_write, .peek = page_bus_peek};
}

#endif
