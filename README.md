# mos65xx

A reusable, dependency-free C17 library for the original NMOS MOS Technology 6502, designed for cycle-by-cycle bus execution with caller-owned memory and peripherals. The current implementation provides initialization, register inspection, control-line setters, reset sequencing, opcode metadata for all 256 bytes and all 151 documented opcodes, including NMOS decimal mode, and IRQ and NMI entry, polling and vector takeover, RDY, and the SO pin. All 105 undocumented opcodes are implemented, including the unstable ones and JAM. `m6502_step_instruction` and `m6502_run` wrap `m6502_tick` for stepping one instruction and for running an exact cycle budget. `m6502_disassemble` turns the instruction at an address into text through the optional `peek` callback, and `m6502_get_trace` and `m6502_format_trace` record and format single cycles.

Real chips do not agree on the unstable opcodes. This library gives them one fixed behavior (`SPECS.md` §4.5): `XAA` and `LXA` mix in `m6502_config_t.unstable_magic` (default `$EE`), `LAS` loads A, X and SP with the operand ANDed with SP, and `SHX`, `SHY`, `AHX` and `TAS` always mask with the address's high byte plus one, even when RDY stalls them, where real chips can lose the mask. Do not rely on any of them matching a particular chip.

## Build and test

Requires CMake 3.21 or newer and a C17 compiler. The default build and tests require no network access.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

[examples/flat_memory.c](examples/flat_memory.c) shows how to embed the CPU: the host owns the memory and a peripheral, and drives the CPU one cycle at a time. CTest runs it too, or run it to see each instruction and its cycle:

```sh
./build/m6502_example_flat_memory
```

For strict warnings (as errors) and sanitizers, use a separate build tree:

```sh
cmake -S . -B build-check -DCMAKE_BUILD_TYPE=Debug -DM6502_STRICT_WARNINGS=ON -DM6502_SANITIZE=ON
cmake --build build-check --parallel
ctest --test-dir build-check --output-on-failure
```

The optional [SingleStepTests 65x02](https://github.com/SingleStepTests/65x02) runner checks registers, memory and every bus cycle of all 256 opcodes. The data (MIT, dataset `6502/v1`, commit `2f6980a2d95757486c7bee24355c360e40e2a224`) is not included; point CMake at a local copy of that directory:

```sh
cmake -S . -B build -DM6502_SINGLESTEP_DIR=/path/to/65x02/6502/v1
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The optional [Klaus Dormann tests](https://github.com/Klaus2m5/6502_65C02_functional_tests) run programs that check the documented instructions, decimal mode (Bruce Clark's test, invalid BCD included) and interrupts. They are GPL-3.0 and not included. They were run at commit `7954e2dbb49c469ea286070bf46cdd71aeb29e4b`; the success addresses CMake expects belong to that version. Put `bin_files/6502_functional_test.bin`, `6502_decimal_test.a65` and `6502_interrupt_test.a65` in one directory. Assembling the last two needs cc65 (`ca65`, `ld65`) and `sed`:

```sh
cmake -S . -B build -DM6502_KLAUS_DIR=/path/to/klaus
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Two checks of the interrupt test are skipped. They expect that an NMI taking over a `BRK` loses nothing, which the test's source says a real NMOS 6502 may not do; perfect6502 fails them in the same way.

The optional [Tom Seddon tests](https://github.com/tom-seddon/6502-tests) check decimal arithmetic and the stable undocumented opcodes. They are GPL-3.0 and not included. Download `releases/6502-tests-generic.20221022T231937.dat` from commit `6ecccbfebdb9e10588b1019166bcb5b3b6e617bc` into a directory and point CMake at it:

```sh
cmake -S . -B build -DM6502_SEDDON_DIR=/path/to/6502-tests
cmake --build build --parallel
ctest --test-dir build -R seddon -V
```

The optional netlist comparison runs the same programs and input-line changes on [perfect6502](https://github.com/mist64/perfect6502), a transistor-level simulation, and compares every bus cycle. It was written against commit `09fc542877a84318291aa42dab143a3e2c3db974`. Its netlist data is CC BY-NC-SA 3.0 (non-commercial): it is not included here and is linked only into the test program, never into the library. Point CMake at your own checkout:

```sh
cmake -S . -B build -DM6502_PERFECT6502_DIR=/path/to/perfect6502
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

A longer sweep, not part of CTest, changes IRQ, NMI, SO and RDY at every cycle of every opcode except `LAS`. It takes over ten minutes in a Release build:

```sh
./build/m6502_perfect6502 --sweep
```
