# mos65xx

A reusable, dependency-free C17 library for the original NMOS MOS Technology 6502. The host owns the memory and peripherals, and each `m6502_tick` runs one CPU cycle with its one bus access.

All 256 opcodes are implemented: the 151 documented ones, with NMOS decimal mode, and the 105 undocumented ones, including the unstable ones and JAM. So are reset, IRQ and NMI, RDY and the SO pin.

Real chips do not agree on the unstable opcodes. This library gives them one fixed behavior (`SPECS.md` §4.5): `XAA` and `LXA` mix in `m6502_config_t.unstable_magic` (default `$EE`), `LAS` loads A, X and SP with the operand ANDed with SP, and `SHX`, `SHY`, `AHX` and `TAS` mask with the address's high byte plus one, except that a store whose preceding read RDY held goes out unmasked, as on the netlist. Do not rely on any of them matching a particular chip.

## Use

Link the `m6502` target and include [m6502.h](include/m6502.h), which documents every function and works from C++ too:

```cmake
add_subdirectory(mos65xx)
target_link_libraries(your_program PRIVATE m6502)
```

| Task | Functions |
|---|---|
| Set up and reset | `m6502_init`, `m6502_reset` |
| Run | `m6502_tick` for one cycle, `m6502_step_instruction`, `m6502_run` for an exact number of cycles |
| Drive the input lines | `m6502_set_irq_line`, `m6502_set_nmi_line`, `m6502_set_rdy_line`, `m6502_set_so_line` |
| Inspect | `m6502_get_registers`, `m6502_set_registers` (between instructions), `m6502_get_status`, `m6502_get_cycle_count`, `m6502_is_jammed` |
| Save and restore at any cycle | `m6502_get_snapshot`, `m6502_set_snapshot`, `m6502_check_snapshot` (the bus, config and memory are yours to save) |
| Debug | `m6502_disassemble` (needs the `peek` callback), `m6502_get_trace`, `m6502_format_trace`, `m6502_get_opcode_info` |

[examples/flat_memory.c](examples/flat_memory.c) is a small host: it owns the memory and a peripheral, and drives the CPU one cycle at a time.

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

CTest also runs the example. Run it yourself to see each instruction and its cycle:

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

The test images in the `tests` directory of [fake6502](https://github.com/ivop/fake6502) (BSD-2-Clause) run the same way: the Lorenz programs for the undocumented opcodes, and the decimal, `LAS`, Avery Lee, Bird, ttl6502 and AllSuiteA tests. They are not included. Point CMake at that directory:

```sh
cmake -S . -B build -DM6502_IMAGES_DIR=/path/to/fake6502/tests
cmake --build build --parallel
ctest --test-dir build -R m6502_image
```

The optional netlist comparison runs the same programs and input-line changes on [perfect6502](https://github.com/mist64/perfect6502), a transistor-level simulation, and compares every bus cycle. It was written against commit `09fc542877a84318291aa42dab143a3e2c3db974`. Its netlist data is CC BY-NC-SA 3.0 (non-commercial): it is not included here and is linked only into the test program, never into the library. Point CMake at your own checkout:

```sh
cmake -S . -B build -DM6502_PERFECT6502_DIR=/path/to/perfect6502
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

A longer sweep, not part of CTest, changes IRQ, NMI, SO and RDY at every cycle of every opcode except `LAS`. It takes over ten minutes even in a Release build, so give it one of its own:

```sh
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DM6502_PERFECT6502_DIR=/path/to/perfect6502
cmake --build build-release --parallel
./build-release/m6502_perfect6502 --sweep
```
