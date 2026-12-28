# mos65xx

A reusable, dependency-free C17 library for the original NMOS MOS Technology 6502. The host owns the memory and peripherals, and each `m6502_tick` runs one CPU cycle with its one bus access.

All 256 opcodes are implemented: the 151 documented ones, with NMOS decimal mode, and the 105 undocumented ones, including the unstable ones and JAM. So are reset, IRQ and NMI, RDY and the SO pin.

Real chips do not agree on the unstable opcodes. This library gives them one fixed behavior (`SPECS.md` §4.5): `XAA` and `LXA` mix in `m6502_config_t.unstable_magic` (default `$EE`), `LAS` loads A, X and SP with the operand ANDed with SP, and `SHX`, `SHY`, `AHX` and `TAS` mask with the address's high byte plus one, except that a store whose preceding read RDY held goes out unmasked, as on the netlist. Do not rely on any of them matching a particular chip.

## Quickstart

The host supplies the memory as two callbacks, and the library runs the CPU one cycle at a time against them. This program stores 42 at `$0200` and prints it:

```c
#include <m6502.h>
#include <stdio.h>

static uint8_t ram[65536]; /* the host owns the memory */

static uint8_t bus_read(void* context, uint16_t address, m6502_access_kind_t kind) {
    (void)context;
    (void)kind;
    return ram[address];
}

static void bus_write(void* context, uint16_t address, uint8_t value, m6502_access_kind_t kind) {
    (void)context;
    (void)kind;
    ram[address] = value;
}

int main(void) {
    /* LDA #$2A; STA $0200; JMP $8005 */
    const uint8_t program[] = {0xA9, 0x2A, 0x8D, 0x00, 0x02, 0x4C, 0x05, 0x80};
    for (size_t i = 0; i < sizeof program; i++) {
        ram[0x8000 + i] = program[i];
    }
    ram[0xFFFC] = 0x00; /* the reset vector points at $8000 */
    ram[0xFFFD] = 0x80;

    const m6502_bus_t bus = {.read = bus_read, .write = bus_write};
    m6502_t cpu;
    uint64_t cycles;
    m6502_init(&cpu, &bus, NULL);
    m6502_reset(&cpu);
    m6502_run(&cpu, 20, &cycles); /* 20 cycles, one bus access each */

    printf("$0200 = %u\n", (unsigned)ram[0x0200]); /* 42 */
    return 0;
}
```

Every function returns an `m6502_error_t`; the snippet leaves them unchecked to stay short ([examples/flat_memory.c](examples/flat_memory.c) checks them). `m6502_run` takes a cycle budget, and `m6502_step_instruction` runs one whole instruction. To drive the CPU one cycle at a time, with the bus access of each, call `m6502_tick`.

## Use

Link the library and include [m6502.h](include/m6502.h), which documents every function and works from C++ too. As a subdirectory (or with `FetchContent`):

```cmake
add_subdirectory(mos65xx)
target_link_libraries(your_program PRIVATE mos65xx::m6502)
```

Or install it and find it. `cmake --install build --prefix <dir>` installs `libm6502.a`, `m6502.h`, `m6502.hpp` and the CMake package, and a project that has `<dir>` on its `CMAKE_PREFIX_PATH` uses the same target name:

```cmake
find_package(mos65xx 1 REQUIRED)
target_link_libraries(your_program PRIVATE mos65xx::m6502)
```

`-DBUILD_SHARED_LIBS=ON` builds a shared library instead (`libm6502.so.1`, `.1.dylib` or `m6502.dll`), for hosts that load it from another language. Its exports are exactly the functions in `m6502.h`, marked `M6502_API`; the CMake target defines `M6502_SHARED` for anything that links it, and a host that uses the header with a DLL it built elsewhere must define `M6502_SHARED` itself. The soname follows the major version, so any change to the public API of a 1.x release must stay compatible.

The install rules exist only when this is the top-level project (`-DM6502_INSTALL=ON` forces them). `m6502` still names the target when the library is added as a subdirectory.

| Task | Functions |
|---|---|
| Set up and reset | `m6502_init`, `m6502_reset` |
| Run | `m6502_tick` for one cycle, `m6502_step_instruction`, `m6502_run` for an exact number of cycles, `m6502_run_until` for a breakpoint or watchpoint |
| Drive the input lines | `m6502_set_irq_line`, `m6502_set_nmi_line`, `m6502_set_rdy_line`, `m6502_set_so_line` |
| Inspect | `m6502_get_registers`, `m6502_set_registers` (between instructions), `m6502_get_status`, `m6502_get_cycle_count`, `m6502_is_jammed` |
| Save and restore at any cycle | `m6502_get_snapshot`, `m6502_set_snapshot`, `m6502_check_snapshot` (the bus, config and memory are yours to save) |
| Debug | `m6502_disassemble` (needs the `peek` callback), `m6502_get_trace`, `m6502_format_trace`, `m6502_get_opcode_info` |

From C++17, [cpp/m6502.hpp](cpp/m6502.hpp) is an optional header-only wrapper, reached by linking `mos65xx::m6502_cpp` (or `m6502_cpp`) instead of `mos65xx::m6502`: `mos65xx::Cpu<Bus>` takes any type with `read(address, Access)` and `write(address, value, Access)` (and optionally `peek(address)`), and forwards each call to the C API above, with the checks asserted. It adds no behavior and nothing in the library includes it. `raw()` returns the `m6502_t` for anything it does not wrap.

[examples/flat_memory.c](examples/flat_memory.c) is a small host: it owns the memory and a peripheral, and drives the CPU one cycle at a time.

[examples/devices.c](examples/devices.c) adds what a real machine has: a timer that raises IRQ until the program acknowledges it, a periodic NMI, and a console register on the bus. It shows how to clock devices once per CPU cycle and how to drive the IRQ level and the NMI edge.

[examples/c64_banking.h](examples/c64_banking.h) is a copy-and-use helper for a C64 host: the 6510's on-chip I/O port at `$00` and `$01`, and the C64 memory map that its LORAM, HIRAM and CHAREN bits select. [examples/c64_banking.c](examples/c64_banking.c) uses it with a stand-in BASIC ROM and I/O area. The library itself models the NMOS 6502 only, so none of this is in it; the header lists which of its behaviors the C64-Wiki and C64 OS pages document and which are choices made here (what an output bit of `$01` reads back, the reset values, which the two sources give differently, and `$00` and bits 6 and 7).

[examples/nes_map.h](examples/nes_map.h) is the same kind of helper for an NES host, built on `page_bus.h`: `nes_map` sets up the CPU address map, with the 2 KB of RAM and the PPU registers mirrored, and the 2A03's missing decimal mode as an `m6502_config_t`. [examples/nes_map.c](examples/nes_map.c) uses it and shows decimal mode having no effect.

[examples/page_bus.h](examples/page_bus.h) is a ready-made bus to copy instead of writing your own callbacks: it maps 256-byte pages of RAM (mirrored if you like), ROM, devices and nothing into the 64 KB space, answers an unmapped read with the data bus's last byte, and gives `peek` that never touches a device. `page_bus_cpu_bus` returns the `m6502_bus_t` for `m6502_init`. [examples/page_bus.c](examples/page_bus.c) uses it with mirrored RAM, a device, ROM and an unmapped region. The library still owns no memory.

[examples/dma.c](examples/dma.c) shows a DMA engine taking the bus: the host pulls RDY low, the CPU stops at its next read, the engine copies 256 bytes, and the host lets go. It runs with and without `quiet_held_reads` to show what the CPU's held reads do to a bus that another device owns.

What each release changes is in [CHANGELOG.md](CHANGELOG.md).

## Limits

- A cycle that RDY holds repeats its read on the bus, as on the chip, and calls your `read` callback each time. A host where another device owns the bus then, such as a C64's VIC-II, sets `m6502_config_t.quiet_held_reads`: the callback is not called, and the cycle's info reports held with data 0.
- `m6502_config_t.decimal_disabled` makes `ADC`, `SBC` and `ARR` binary only, as on the Ricoh 2A03 of the NES. It is the only part of that chip, or of the 6510 or 65C02, that the library offers.
- Timing is per cycle. The library does not model half cycles or transistors, and is not identical to every NMOS chip revision.
- `m6502_reset` stands for a whole pulse on the RES pin: the seven-cycle sequence starts on the next tick.
- Unstable opcodes have the one fixed behavior described above.
- It has been built and tested with Apple clang 21 on macOS (arm64) only.

## Build and test

Requires CMake 3.21 or newer and a C17 compiler. The default build and tests require no network access.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

CTest also runs the examples. Run them yourself to see each instruction and its cycle, and each interrupt:

```sh
./build/m6502_example_flat_memory
./build/m6502_example_devices
./build/m6502_example_c64_banking
./build/m6502_example_nes_map
./build/m6502_example_dma
./build/m6502_example_page_bus
```

`m6502_benchmark` reports millions of CPU cycles per second for `m6502_run`, `m6502_tick` and `m6502_step_instruction` on a mixed program; run it from a Release build, and only compare numbers from one machine:

```sh
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --target m6502_benchmark
./build-release/m6502_benchmark
```

For strict warnings (as errors) and sanitizers, use a separate build tree:

```sh
cmake -S . -B build-check -DCMAKE_BUILD_TYPE=Debug -DM6502_STRICT_WARNINGS=ON -DM6502_SANITIZE=ON
cmake --build build-check --parallel
ctest --test-dir build-check --output-on-failure
```

## Optional suites

None of these is included or downloaded; the default build and tests need none. To enable one, point CMake at a local copy and build and test as above:

```sh
cmake -S . -B build -D<OPTION>=/path/to/data
cmake --build build --parallel
ctest --test-dir build -R <filter> --output-on-failure
```

| Suite | Option | Filter | Checks | License | Version run |
|---|---|---|---|---|---|
| [SingleStepTests 65x02](https://github.com/SingleStepTests/65x02), directory `6502/v1` | `M6502_SINGLESTEP_DIR` | `singlestep` | Registers, memory and every bus cycle of all 256 opcodes | MIT | commit `2f6980a` |
| [Klaus Dormann](https://github.com/Klaus2m5/6502_65C02_functional_tests) | `M6502_KLAUS_DIR` | `klaus` | Documented instructions, decimal mode (Bruce Clark's test, invalid BCD included) and interrupts | GPL-3.0 | commit `7954e2d` |
| [Tom Seddon](https://github.com/tom-seddon/6502-tests), `releases/6502-tests-generic.20221022T231937.dat` | `M6502_SEDDON_DIR` | `seddon` | Decimal arithmetic and the stable undocumented opcodes | GPL-3.0 | commit `6ecccbf` |
| `tests` of [fake6502](https://github.com/ivop/fake6502) | `M6502_IMAGES_DIR` | `m6502_image` | The Lorenz programs for the undocumented opcodes, and the decimal, `LAS`, Avery Lee, Bird, ttl6502 and AllSuiteA tests | BSD-2-Clause | not pinned |
| [perfect6502](https://github.com/mist64/perfect6502), a transistor-level simulation | `M6502_PERFECT6502_DIR` | `perfect6502` | The same programs and input-line changes, compared on every bus cycle | netlist data CC BY-NC-SA 3.0 | commit `09fc542` |

- **Klaus:** put `bin_files/6502_functional_test.bin`, `6502_decimal_test.a65` and `6502_interrupt_test.a65` in one directory; the success addresses CMake expects belong to the commit above. Assembling the last two needs cc65 (`ca65`, `ld65`) and `sed`. Two checks of the interrupt test are skipped: they expect that an NMI taking over a `BRK` loses nothing, which the test's source says a real NMOS 6502 may not do, and perfect6502 fails them in the same way.
- **perfect6502:** its non-commercial netlist data is not included here and is linked only into the test program, never into the library.

A longer sweep, not part of CTest, changes IRQ, NMI, SO and RDY at every cycle of every opcode except `LAS`. It takes over ten minutes even in a Release build, so give it a build of its own:

```sh
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DM6502_PERFECT6502_DIR=/path/to/perfect6502
cmake --build build-release --parallel
./build-release/m6502_perfect6502 --sweep
```
