# mos65xx

A reusable, dependency-free C17 library for the original NMOS MOS Technology 6502, designed for cycle-by-cycle bus execution with caller-owned memory and peripherals. The current implementation provides initialization, register inspection, control-line setters, reset sequencing, opcode metadata for all 256 bytes, opcode fetch, and `NOP` (`$EA`); after fetching any other opcode, the next tick returns `M6502_ERROR_INVALID_STATE` until that instruction is implemented. `m6502_step_instruction` and `m6502_run` wrap `m6502_tick` for stepping one instruction and for running an exact cycle budget. Instruction execution and opcode coverage are still in progress.

## Build and test

Requires CMake 3.21 or newer and a C17 compiler. The default build and tests require no network access.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

For strict warnings (as errors) and sanitizers, use a separate build tree:

```sh
cmake -S . -B build-check -DCMAKE_BUILD_TYPE=Debug -DM6502_STRICT_WARNINGS=ON -DM6502_SANITIZE=ON
cmake --build build-check --parallel
ctest --test-dir build-check --output-on-failure
```
