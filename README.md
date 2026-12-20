# mos65xx

A reusable, dependency-free C17 library for the original NMOS MOS Technology 6502, designed for cycle-by-cycle bus execution with caller-owned memory and peripherals. The current implementation provides initialization, register inspection, control-line setters, reset sequencing, opcode metadata for all 256 bytes, opcode fetch, immediate `LDA`, `LDX` and `LDY` (`$A9 $A2 $A0`), immediate, zero-page and absolute `AND`, `ORA` and `EOR` (`$29 $09 $49 $25 $05 $45 $2D $0D $4D`), immediate `CMP`, `CPX` and `CPY` (`$C9 $E0 $C0`), zero-page and absolute `LDA`, `LDX` and `LDY` (`$A5 $AD $A6 $AE $A4 $AC`), zero-page and absolute `CMP`, `CPX` and `CPY` (`$C5 $CD $E4 $EC $C4 $CC`), zero-page and absolute `BIT` (`$24 $2C`), zero-page indexed `LDA`, `LDX`, `LDY`, `AND`, `ORA`, `EOR` and `CMP` (`$B5 $B6 $B4 $35 $15 $55 $D5`), absolute indexed `LDA`, `LDX`, `LDY`, `AND`, `ORA`, `EOR` and `CMP` (`$BD $B9 $BE $BC $3D $39 $1D $19 $5D $59 $DD $D9`), indirect `LDA`, `AND`, `ORA`, `EOR` and `CMP` in both `(zero-page,X)` and `(zero-page),Y` modes (`$A1 $B1 $21 $31 $01 $11 $41 $51 $C1 $D1`), the eight branches (`$10 $30 $50 $70 $90 $B0 $D0 $F0`),, every documented `STA`, `STX` and `STY`, every documented `ASL`, `LSR`, `ROL`, `ROR`, `INC` and `DEC`,, the register transfers, `INX`, `INY`, `DEX`, `DEY`, the flag set and clear instructions, `NOP` (`$EA`) and every documented `ADC` and `SBC` in binary mode (with D set they return `M6502_ERROR_INVALID_STATE`); after fetching any other opcode, the next tick returns `M6502_ERROR_INVALID_STATE` until that instruction is implemented. `m6502_step_instruction` and `m6502_run` wrap `m6502_tick` for stepping one instruction and for running an exact cycle budget. Instruction execution and opcode coverage are still in progress.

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

The optional [SingleStepTests 65x02](https://github.com/SingleStepTests/65x02) runner checks registers, memory and every bus cycle of the implemented opcodes. The data (MIT, dataset `6502/v1`, commit `2f6980a2d95757486c7bee24355c360e40e2a224`) is not included; point CMake at a local copy of that directory:

```sh
cmake -S . -B build -DM6502_SINGLESTEP_DIR=/path/to/65x02/6502/v1
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```
