# MOS 6502 Emulator — Technical Specification

**Document status:** Normative implementation specification  
**Specification revision:** 2.2
**Project codename:** `m6502`  
**Language:** ISO C17  
**Target:** Original NMOS MOS Technology 6502  
**Build system:** CMake  
**Primary use:** Reusable CPU core for a future fantasy console

> Revision 2.0 supersedes earlier instruction-at-a-time requirements. The core is cycle-accurate at the CPU bus-cycle level and implements all 256 opcode byte values, including undocumented NMOS opcodes.

---

## 1. Purpose

Build a portable, independently testable emulator for the original NMOS MOS 6502. The result must be usable as a C library and must not depend on a particular host application, operating system, graphics framework, audio framework, or fantasy-console design.

The CPU core is responsible for processor state, instruction sequencing, one-cycle-at-a-time execution, ordered memory-bus transactions, undocumented opcode behavior, interrupt/reset sequencing, and cycle counting. A host machine supplies the memory map and peripherals such as RAM, ROM, video, audio, timers, and input devices. Keep the implementation deliberately compact: a small number of cohesive source files is preferred over a framework of narrowly scoped modules.

Correctness and observability take priority over optimizing instruction throughput. The implementation must expose enough timing and bus behavior for a host to advance video, audio, timers, and other devices in lockstep with the CPU.

## 2. Goals

The implementation shall:

1. Target the original NMOS MOS 6502 compatibility profile defined in this document.
2. Implement all 256 opcode byte values: the 151 documented opcode encodings and all 105 undocumented/unofficial encodings.
3. Execute one CPU clock cycle per `m6502_tick` call.
4. Perform the correct bus transaction for each running CPU cycle, in the correct order, including opcode/operand fetches, data accesses, dummy reads, dummy writes, stack accesses, vector reads, and page-crossing cycles.
5. Implement correct cycle-by-cycle behavior for documented and undocumented instructions, including conditional timing and bus activity.
6. Implement the NMOS reset, IRQ, NMI, BRK, RTI, and JAM behavior.
7. Preserve NMOS-specific behavior, including decimal-mode arithmetic, the indirect `JMP` page-boundary bug, and read-modify-write double writes.
8. Provide a caller-owned CPU instance and caller-owned external bus; the CPU must not own or allocate the machine's address space.
9. Provide deterministic, documented behavior for unstable undocumented opcodes through a configurable compatibility value and explicitly stated address-corruption rules.
10. Include exhaustive unit tests, bus-trace tests, external single-step/functional test integration, a flat-memory example, and optional disassembly/trace utilities.
11. Build as a dependency-free static C17 library using CMake.
12. Remain independent of the fantasy console's graphics, audio, input, storage, and user-interface implementation.

## 3. Terminology and accuracy contract

### 3.1 Cycle-accurate definition

For this project, **cycle-accurate** means *CPU bus-cycle accurate* for the selected NMOS 6502 profile:

- One call to `m6502_tick` on a valid initialized CPU advances exactly one CPU clock cycle and performs exactly one externally visible bus read or bus write.
- Reset cycles, RDY-held read cycles, and the locked JAM bus state are bus cycles too; they do not silently become callback-free idle cycles.
- The bus operation occurs at the correct address and in the correct order.
- Dummy reads and writes are real bus operations and must reach the host bus callbacks. They are not optimized away.
- A read-modify-write instruction exposes both writes: the old value is written back, followed by the modified value.
- Indexed addressing, branches, stack operations, jumps, interrupts, reset, and undocumented opcodes expose all of their cycle-specific bus accesses.
- The CPU's cumulative cycle counter increases by exactly one for each tick, including wait and JAM cycles.

The host can therefore call `m6502_tick`, then advance machine peripherals by one CPU cycle. Memory-mapped device side effects occur on the corresponding bus cycle rather than being deferred until an entire instruction completes. Invalid API calls return an error and do not advance the cycle counter or invoke the bus.

### 3.2 Explicit limits

This project does not attempt transistor-level simulation, analog voltage modeling, propagation-delay modeling, metastability, or a complete simulation of every manufacturing-mask revision. The selected processor is a behavioral NMOS 6502 with cycle-by-cycle bus behavior.

The core shall support the documented control inputs listed in §8. It does not emulate unrelated system hardware such as DMA controllers. If a future target requires a chip-specific pin or electrical effect not specified here, that is a separately scoped extension and must not be approximated silently.

### 3.3 No instruction-at-a-time shortcut

An implementation is non-compliant if it performs all memory accesses and register changes in one `m6502_step` call and merely reports the instruction's total cycle count afterward. The micro-operation state machine must do the actual work one cycle at a time.

---

## 4. Target processor and compatibility profile

### 4.1 Selected processor

The target is the **original NMOS MOS Technology 6502**. It is not a generic 6502-family emulator.

Do not include CMOS-only 65C02 instructions or behavior. Do not apply 6510-specific I/O-port behavior or Ricoh 2A03 decimal-mode differences. Those are different processor targets.

### 4.2 Documented and undocumented opcode coverage

The opcode space consists of all 256 possible byte values:

- **151 documented opcode encodings** are the manufacturer-documented instruction set.
- **105 undocumented/unofficial opcode encodings** have observable NMOS behavior and must also be implemented.

Every byte value from `$00` through `$FF` must have an explicit opcode-table entry and an execution path. There is no unsupported-opcode fault for an opcode byte in the NMOS 6502 matrix.

Opcode names for unofficial instructions are conventional assembler names, not manufacturer-assigned names. The project shall use the names and aliases in §4.4 consistently in metadata, disassembly, tests, and documentation.

### 4.3 Undocumented opcode categories

The 105 undocumented opcode encodings fall into these behavioral categories:

1. **Stable compound ALU/RMW instructions:** combine a memory read-modify-write operation with an ALU or compare operation.
2. **Stable combined register instructions:** such as `LAX`, `SAX`, and `AXS`.
3. **Unofficial NOP instructions:** consume their encoded operand bytes and perform the corresponding dummy/data bus reads and timing; they are not equivalent to skipping bytes.
4. **JAM/KIL instructions:** lock the CPU until reset. IRQ and NMI do not release the processor from JAM.
5. **Unstable instructions:** XAA, immediate LXA, LAS, and high-byte-masked stores whose outcomes vary with chip revision, internal data-bus state, or other physical conditions.

The 105 undocumented encodings comprise 85 stable encodings (including unofficial NOPs), 8 silicon-sensitive encodings (`$8B`, `$93`, `$9B`, `$9C`, `$9E`, `$9F`, `$AB`, `$BB`), and 12 JAM/KIL encodings. In this specification, memory-addressed `LAX` encodings are stable; `$AB` is the separately named, unstable immediate `LXA`.

The exact 105 undocumented encodings shall be present in the opcode table. The following encoding inventory is normative for completeness:

| Family | Opcode encodings |
|---|---|
| `KIL` / `JAM` | `02 12 22 32 42 52 62 72 92 B2 D2 F2` |
| `SLO` | `03 07 0F 13 17 1B 1F` |
| `RLA` | `23 27 2F 33 37 3B 3F` |
| `SRE` | `43 47 4F 53 57 5B 5F` |
| `RRA` | `63 67 6F 73 77 7B 7F` |
| `SAX` | `83 87 8F 97` |
| `LAX` | `A3 A7 AF B3 B7 BF` |
| `DCP` | `C3 C7 CF D3 D7 DB DF` |
| `ISC` / `ISB` | `E3 E7 EF F3 F7 FB FF` |
| `ANC` | `0B 2B` |
| `ALR` / `ASR` | `4B` |
| `ARR` | `6B` |
| `XAA` / `ANE` | `8B` |
| `AXS` / `SBX` | `CB` |
| `LXA` / immediate `LAX` | `AB` |
| `SBC` unofficial alias (`USBC`) | `EB` |
| `LAS` / `LAR` | `BB` |
| `AHX` / `SHA` | `93 9F` |
| `TAS` / `SHS` | `9B` |
| `SHY` / `SAY` | `9C` |
| `SHX` / `SXA` | `9E` |
| Unofficial NOPs | `04 0C 14 1A 1C 34 3A 3C 44 54 5A 5C 64 74 7A 7C 80 82 89 C2 D4 DA DC E2 F4 FA FC` |

The opcode-table tests must establish that the inventory above contains exactly 105 undocumented encodings and that all 256 byte values are accounted for exactly once.

### 4.4 Unofficial instruction naming and semantics

Use these conventional names and semantic families:

| Instruction | Required semantic behavior |
|---|---|
| `SLO` | `ASL` memory, then `ORA` the shifted value into A |
| `RLA` | `ROL` memory, then `AND` the rotated value with A |
| `SRE` | `LSR` memory, then `EOR` the shifted value with A |
| `RRA` | `ROR` memory, then `ADC` the rotated value into A |
| `DCP` | `DEC` memory, then compare A with the decremented value |
| `ISC` | `INC` memory, then `SBC` the incremented value from A |
| `LAX` (stable memory-addressed encodings) | Load the operand into both A and X; set N/Z |
| `SAX` | Store `A & X`; do not modify flags |
| `ANC` | `A &= immediate`; set N/Z and copy bit 7 to C |
| `ALR` | `A &= immediate`, then logical shift right; update C/N/Z |
| `ARR` | Implement the NMOS AND/rotate/adder behavior, including its V/C and decimal-mode quirks |
| `AXS` | Compute `(A & X) - immediate` into X; set C/N/Z as specified by NMOS behavior |
| `LAS` (`$BB`, silicon-sensitive) | Under the selected deterministic profile, load `memory & old_SP` into A, X, and SP; set N/Z |
| `USBC` | Same arithmetic operation as immediate `SBC`, using opcode `$EB` |
| Unofficial `NOP` | Preserve registers/flags but execute all encoded operand/dummy bus cycles |
| `KIL` | Enter JAM state; remain jammed until reset |

The implementation must validate unofficial instruction semantics and cycle traces against independent references and available single-step tests. Do not implement composite instructions by calling helpers that perform multiple bus operations in a single tick; their micro-operations must be sequenced cycle by cycle.

### 4.5 Unstable undocumented opcode policy

The NMOS 6502 does not have one universal, revision-independent result for every unstable undocumented opcode. In particular, `XAA` (`$8B`) and `LXA` (`$AB`) depend on a so-called magic value; `LAS` (`$BB`) is sensitive to internal bus behavior; and `AHX`, `TAS`, `SHX`, and `SHY` have high-byte masking and page-crossing address-corruption behavior that is not portable across all dies.

To satisfy the requirement to execute all 256 opcode bytes without pretending that physical variation does not exist:

- Implement every unstable opcode.
- Define one deterministic **canonical NMOS compatibility profile**.
- Make the immediate-opcode magic value configurable through `m6502_config_t.unstable_magic`.
- Use `$EE` as the default magic value. This is an emulator convention, not a claim that every physical 6502 uses `$EE`.
- Use `LAS = A = X = SP = memory_value & old_SP` as the deterministic `LAS` model. Set N/Z from the resulting value and leave other flags unchanged. `LAS` does not use `unstable_magic`; its silicon sensitivity and this profile choice must be disclosed.
- Document the selected formulas and page-crossing behavior in `SPECS.md`.
- Keep the profile configurable so a future hardware-specific profile can supply another magic value or behavior policy without changing the normal instruction engine.
- Add tests for default and non-default magic values, page-crossing and non-crossing high-byte stores, and all unstable opcode encodings.

The canonical immediate formulas are:

- `XAA`: `A = (A | unstable_magic) & X & immediate`.
- `LXA`: `A = X = (A | unstable_magic) & immediate`.

`XAA` sets N/Z from the resulting A and leaves X unchanged. `LXA` sets N/Z from its result and updates both A and X.

For `AHX`, `TAS`, `SHX`, and `SHY`, use this canonical deterministic model. Let `H` be the high byte of the unindexed base address, `L` the low byte of the effective address, and `mask = (uint8_t)(H + 1)`. Compute the stored value as follows:

- `AHX`: `value = A & X & mask`.
- `TAS`: first set `SP = A & X`, then `value = SP & mask`.
- `SHX`: `value = X & mask`.
- `SHY`: `value = Y & mask`.

If indexing crosses a page boundary, the canonical profile uses `(value << 8) | L` as the write address (the high byte is corrupted by the value); otherwise use the normal effective address. The instruction's dummy read and final write still occur on their specified cycles. This is a deterministic emulator convention for the selected profile; reference the test corpus and document the known physical-chip variation. Do not infer the behavior from a generic `STA` implementation.

These four store instructions do not change flags; `TAS` also assigns `SP = A & X` before computing its stored value. The deterministic `LAS` model above is included in the unstable-opcode test set even though its selected formula has no configurable magic value.

All instability caveats must be exposed in the public documentation. Do not market the result as bit-for-bit identical to every NMOS 6502 revision.

Evidence-backed unstable-profile clarification:

- `XAA`/`ANE` is bus/analog-dependent even in Visual6502-type switching models. The emulator therefore uses the specified magic formula rather than a physical-die simulation or a generic stable instruction model.
- `LXA` is likewise instability-dependent. It must use the specified `(A | unstable_magic) & immediate` formula for both A and X.
- `LAS` (`$BB`) is silicon-sensitive in its stack-pointer/data-bus interaction. Falstad's Visual6502-derived analysis notes the stack-pointer feedback through the bus; this profile chooses `A = X = SP = memory_value & old_SP`. Test the formula and disclose that physical parts may differ.
- `AHX`, `TAS`, `SHX`, and `SHY` must not be inferred from `STA`: use the specified base/effective address latches, `H + 1` mask, crossed-page corrupted address, and store value.
- The default magic is `$EE`. Public tests must cover `$EE`, `$00`, `$FF`, and at least one caller-selected intermediate value.
- External corpus disagreement for an unstable opcode is not an implementation error if the result follows this canonical profile; the difference must be recorded as a compatibility limitation.

## 5. Technical constraints

| Concern | Requirement |
|---|---|
| Language | ISO C17; no C++ |
| C extensions | Disabled where supported (`CMAKE_C_EXTENSIONS OFF`) |
| Build | CMake, minimum version 3.21 |
| Library | Static library named `m6502` |
| Runtime dependencies | None |
| Test dependencies | None required for local tests; use an in-repository C test harness and CTest |
| Allocation | CPU core performs no dynamic allocation |
| Integer types | `<stdint.h>` fixed-width types for architectural values |
| Host assumptions | No reliance on host endianness, signed overflow, packed structs, or unaligned access |
| Portability | GCC, Clang, and MSVC-compatible C17 code where practical |
| Threading | One CPU instance is single-threaded; independent instances may be used independently |

Use warnings for project targets. Treat warnings as errors in CI or an opt-in configuration rather than forcing `-Werror` on every consumer build.

### 5.1 Code organization constraint

Keep the codebase small and easy to navigate. The default implementation should use one public header, one main CPU implementation file, and one opcode-table file. The cycle sequencer, addressing logic, instruction semantics, bus handling, reset, and interrupt logic belong together in the main CPU implementation file, organized into clearly marked sections with `static` helper functions. The 256-entry opcode metadata table may live in its own source file because it is a large, declarative data table. Do not create separate source files for individual instruction families, addressing modes, registers, flags, interrupts, reset, or bus operations. Add another production source file only when a concrete size or maintenance problem justifies it.

## 6. CPU architecture

### 6.1 Architectural registers

| Register | Width | Description |
|---|---:|---|
| A | 8 bits | Accumulator |
| X | 8 bits | X index register |
| Y | 8 bits | Y index register |
| SP | 8 bits | Stack pointer; stack is page one |
| PC | 16 bits | Program counter |
| P | 8 bits | Processor status register |

The address space has 65,536 byte addresses (`$0000` through `$FFFF`).

### 6.2 Status flags

| Flag | Bit | Mask | Meaning |
|---|---:|---:|---|
| N | 7 | `$80` | Negative |
| V | 6 | `$40` | Overflow |
| U | 5 | `$20` | Unused; reads as 1 in the software-visible status value |
| B | 4 | `$10` | Break indication in a pushed status byte |
| D | 3 | `$08` | Decimal mode |
| I | 2 | `$04` | IRQ disable |
| Z | 1 | `$02` | Zero |
| C | 0 | `$01` | Carry |

Rules:

- Stored P keeps U set and B clear during normal execution.
- B is not a persistent hardware latch. It is synthesized in status bytes pushed by `PHP` and `BRK`; hardware IRQ/NMI pushes have B clear.
- `PLP` and `RTI` restore the actual flags while forcing U to 1 and B to 0 in stored P.
- Flag updates preserve unrelated flags.
- Public status reads return U set and B clear.

### 6.3 Stack

The stack occupies `$0100`–`$01FF`. SP is an 8-bit offset.

- Push writes to `$0100 | SP`, then decrements SP modulo 256.
- Pull increments SP modulo 256, then reads from `$0100 | SP`.
- 16-bit values are pushed high byte first and low byte second; pulls restore low byte first and high byte second.
- The exact per-cycle dummy accesses surrounding stack operations must also match the NMOS bus sequence.

### 6.4 Initialization and reset

Power-on values of several NMOS 6502 registers are not a portable hardware guarantee. The emulator defines deterministic software initialization separately from the RESET sequence.

`m6502_init` shall:

- Initialize every caller-owned CPU field explicitly.
- Attach and validate the supplied bus callbacks.
- Set A, X, Y, SP, PC to zero.
- Set P to U | I.
- Clear pending interrupt latches, JAM state, and temporary micro-operation state.
- Set the total cycle counter to zero.
- Install the default unstable-opcode magic value unless the caller supplies a configuration with a different value. Every `uint8_t` magic value is valid.

`m6502_reset` shall schedule or restart the NMOS reset sequence; it shall not read the reset vector immediately. The API abstracts the external RES pin's assertion/release interval and starts the seven-cycle sequence on the next tick. With RDY ready, those seven ticks are: two dummy reads at the current PC, three stack-page dummy reads at `$0100 | SP` with SP decremented after each read, then separate reads of `$FFFC` and `$FFFD`. RDY may extend the elapsed tick count by holding a reset read cycle, as specified in §11.5. The first reset tick sets I and preserves D, A, X, Y, C, N, V, and Z; the software-visible U/B representation remains normalized as specified in §6.2. Starting from deterministic SP `$00`, the stack-page reads are `$0100`, `$01FF`, and `$01FE`, leaving SP `$FD`.

A reset request exits JAM state, clears the pending NMI latch, and begins or restarts the seven-cycle reset sequence. For this API profile, new NMI edges while the reset sequence is active are not queued; the host must present a new edge after reset completes. Do not emulate reset as an instantaneous vector assignment.

## 7. Memory bus and per-cycle integration

### 7.1 Ownership boundary

The CPU core does not allocate, own, clear, or map the machine's 64 KB address space. The host owns all memory and device state. The CPU accesses memory only through callbacks supplied at initialization.

### 7.2 Bus API contract

The public bus structure shall contain:

- An opaque `void *context` owned by the caller.
- A required `read(context, address, access_kind)` callback returning one byte.
- A required `write(context, address, value, access_kind)` callback.
- An optional `peek(context, address)` callback for side-effect-free debugger/disassembler reads.

`read` and `write` are synchronous and are invoked by the CPU's micro-operation engine. A callback must not retain pointers to temporary CPU-local data or recursively execute the same CPU instance.

`access_kind` should distinguish at least opcode fetch, operand fetch, data access, dummy access, stack access, vector access, and JAM/held access where applicable. This metadata is diagnostic; it must not alter hardware-visible behavior.

Every tick on a valid initialized CPU performs exactly one bus callback: one `read` or one `write`, including reset, RDY-held, and JAM bus cycles. A bus callback may therefore update memory-mapped device state on the exact CPU cycle in which the access occurs. The core never uses `peek` for instruction execution.

### 7.3 Host device-clock ordering

The recommended host loop is:

```c
while (machine_running) {
    m6502_cycle_info_t cycle;
    m6502_tick_result_t result = m6502_tick(&cpu, &cycle);

    /* The CPU bus transaction has occurred inside m6502_tick. */
    machine_clock_peripherals(&machine, 1);
    machine_update_cpu_inputs(&machine, &cpu);

    if (result == M6502_TICK_JAMMED) {
        /* The machine may keep running peripherals while the CPU is jammed. */
    }
}
```

The host must advance its peripherals once for every CPU cycle, not once per instruction. Device-specific ordering (for example whether a video device observes a CPU write before or after its own dot transition) belongs to the machine integration layer and must be consistent and documented there.

### 7.4 Addressing and data rules

- 16-bit operands and vectors are little-endian.
- Address arithmetic wraps modulo 65,536.
- Zero-page pointer arithmetic wraps modulo 256.
- Zero-page indexed addressing wraps within page zero.
- Bus reads from memory-mapped devices are real reads and may have side effects, including when they are dummy reads.
- Debugger `peek` must not trigger device side effects.

### 7.5 Dummy accesses and read-modify-write

Dummy cycles are not optional optimization opportunities. The following are examples, not an exhaustive list:

- Zero-page indexed operations perform their base-address dummy read.
- Absolute indexed reads perform the provisional-address read; it becomes the actual operand read when no page is crossed, otherwise an additional effective-address read follows.
- Absolute indexed stores perform the provisional-address dummy read even when no page crossing occurs, then write the effective address.
- Taken branches perform their sequential-PC dummy read; a page-crossing branch performs the additional wrong-page read.
- Implied and accumulator instructions perform the NMOS dummy read on the appropriate cycle.
- Stack, JSR/RTS/RTI, BRK, interrupt, and reset sequences expose their dummy bus activity.
- Memory read-modify-write instructions read the old value, write the old value, then write the modified value, each on its own cycle.

For RMW instructions, the old-value write is visible to memory-mapped devices. The final write follows on the next CPU cycle. Combined undocumented RMW instructions use the same bus sequence as the corresponding RMW instruction, then apply their second ALU operation using the modified value.

## 8. Execution model and public API

### 8.1 One-cycle clock API

`m6502_tick` is the primitive execution operation. It advances exactly one CPU clock cycle and performs that cycle's bus operation.

The implementation shall use a micro-operation/state-machine execution engine. Each cycle performs one bus read or write: opcode/operand fetch, dummy access, memory access, stack access, vector access, or a held/JAM read. Internal state transitions occur alongside that bus operation. The engine must retain its microstate between calls.

The opcode is not decoded by reading all of its operands in the same call. The PC, register state, and bus are updated at the appropriate cycle boundaries.

### 8.2 Cycle result and bus trace

The API should expose a small `m6502_cycle_info_t` snapshot for the cycle just executed, including at least:

- CPU cycle number.
- Bus address.
- Data value transferred or presented.
- Read/write direction.
- Access kind.
- Whether the cycle is an opcode-fetch/SYNC cycle.
- Whether the cycle was held by RDY (`ready=false`).
- JAM and RDY-held cycles are identified by their access/result metadata; each still performs a read callback.

This structure is diagnostic; the host should not need to decode it to make the CPU run. `m6502_tick` may return an enum indicating normal progress, instruction completion, reset completion, or JAM, but it must always account for exactly one elapsed CPU cycle when called on a valid initialized CPU.

### 8.3 Instruction stepping convenience API

Provide `m6502_step_instruction` as a convenience wrapper for tests and simple clients. It repeatedly calls the same `m6502_tick` primitive until one instruction (or one interrupt sequence) reaches its documented boundary. Its result reports the ticks consumed and whether an instruction, interrupt sequence, or JAM boundary was reached. An instruction that enters JAM returns at its opcode-fetch tick; if the CPU is already jammed on entry, the wrapper returns JAM with zero ticks consumed. Use `m6502_tick` or `m6502_run` to advance subsequent `$FFFF` JAM reads. If RDY remains not-ready indefinitely, the wrapper may not return; use `m6502_run` with a finite budget when a bounded call is required.

It must not have a separate instruction-level execution implementation. All memory callbacks and state transitions must still occur cycle by cycle. `m6502_step_result_t` reports the number of ticks consumed and an explicit outcome (instruction completed, interrupt completed, or JAM).

### 8.4 Run-for-cycle-budget API

Provide `m6502_run` or `m6502_run_cycles` that advances at most the requested number of CPU cycles. Unlike the previous instruction-level API, it must never overshoot the budget. A budget of zero performs no cycles and reports zero cycles consumed. On success, its required output receives the number of cycles consumed, which equals the budget; JAM cycles remain clocked bus cycles and do not stop the run early. A caller can run exactly N cycles, then clock its peripherals or inspect the trace.

### 8.5 Suggested public API

Exact names may be adjusted during scaffolding only if the semantics remain unchanged. Use the `m6502_` prefix consistently.

Expected public types:

- `m6502_t`: caller-owned CPU instance/state.
- `m6502_bus_t`: caller-provided memory callbacks and context.
- `m6502_config_t`: compatibility settings including `unstable_magic`.
- `m6502_registers_t`: register snapshot/view.
- `m6502_cycle_info_t`: per-cycle bus trace information.
- `m6502_tick_result_t`: per-tick status.
- `m6502_step_result_t`: convenience instruction-step result.
- `m6502_opcode_info_t`: read-only metadata for all 256 opcode bytes.

Expected operations. All operations that take a CPU pointer or write through an output pointer return an explicit `m6502_error_t`; outcome data is returned through required output parameters. The `config` and `cycle_out` parameters are optional, but all other output parameters shown below are required. Except for `m6502_init`, a non-null CPU pointer must refer to an instance successfully initialized by `m6502_init`. Null required pointers are rejected before execution; on error, output values are left unchanged and no CPU cycle is consumed. After argument validation, bus callbacks cannot report errors. The opcode metadata lookup accepts every `uint8_t` value and always returns a valid read-only entry.

```c
m6502_error_t m6502_init(
    m6502_t *cpu,
    const m6502_bus_t *bus,
    const m6502_config_t *config
);

m6502_error_t m6502_reset(m6502_t *cpu); /* schedules reset; no bus access yet */
m6502_error_t m6502_tick(
    m6502_t *cpu,
    m6502_cycle_info_t *cycle_out,
    m6502_tick_result_t *result_out
);
m6502_error_t m6502_step_instruction(
    m6502_t *cpu,
    m6502_step_result_t *result_out
);
m6502_error_t m6502_run(
    m6502_t *cpu,
    uint64_t cycle_budget,
    uint64_t *cycles_out
);

m6502_error_t m6502_set_irq_line(m6502_t *cpu, bool asserted);
m6502_error_t m6502_set_nmi_line(m6502_t *cpu, bool asserted);
m6502_error_t m6502_set_rdy_line(m6502_t *cpu, bool ready);
m6502_error_t m6502_set_so_line(m6502_t *cpu, bool asserted);

m6502_error_t m6502_get_registers(
    const m6502_t *cpu,
    m6502_registers_t *out
);
m6502_error_t m6502_get_status(const m6502_t *cpu, uint8_t *out);
m6502_error_t m6502_get_cycle_count(const m6502_t *cpu, uint64_t *out);
m6502_error_t m6502_is_jammed(const m6502_t *cpu, bool *out);
const m6502_opcode_info_t *m6502_get_opcode_info(uint8_t opcode);
```

The exact public state layout is an API design decision for Phase 1. Prefer a caller-allocated state type with no heap allocation. Do not add mutable global CPU state.

`m6502_init` accepts a null `config` to select documented defaults. It validates non-null `cpu` and `bus` pointers and the required read/write callbacks. Every `uint8_t` `unstable_magic` setting is valid. Initialization must initialize each field explicitly; do not assume an all-bits-zero representation is a null pointer or a valid representation for every field. `m6502_reset` schedules or restarts the reset sequence on the next tick and performs no synchronous bus access.

### 8.6 Control inputs

- IRQ is level-sensitive and active when asserted. It is sampled at the NMOS-accurate instruction polling point, not merely at an arbitrary instruction boundary.
- NMI is edge-triggered. The active transition is latched and serviced at the correct NMOS sampling point. NMI has priority over IRQ.
- CLI, SEI, PLP, and RTI interrupt-polling behavior must match NMOS timing; do not use a simplified “check before every instruction” rule.
- RDY stalls the processor on read cycles when `ready=false` (physical RDY is low). The held read bus cycle is represented and repeated as required; write cycles are not stalled by RDY.
- SO falling-edge behavior sets V as specified by the NMOS 6502.
- A reset request starts the reset microsequence. Reset is not equivalent to an IRQ and exits JAM.

Control inputs are supplied by the host between ticks. For IRQ, NMI, and SO, `asserted=true` means the external signal is active; the physical active-low polarity is abstracted away. For `m6502_set_rdy_line`, `ready=true` means reads proceed (physical RDY high), while `ready=false` holds read cycles (physical RDY low). NMI latches only on a false-to-true transition of the API value. SO assertion is detected as the active transition corresponding to a falling edge on the physical SO pin. The precise sampling cycle and line-transition semantics must be covered by tests.

## 9. Addressing modes and cycle sequencing

Implement effective-address calculations as internal helpers where useful, but do not allow an addressing helper to perform multiple bus operations in one tick. The micro-operation engine must schedule each operand and pointer read on its own CPU cycle.

Supported modes include:

- Implied and accumulator.
- Immediate.
- Zero page, zero page,X, zero page,Y.
- Absolute, absolute,X, absolute,Y.
- Relative.
- Indirect (for `JMP`).
- Indexed indirect `(zero-page,X)`.
- Indirect indexed `(zero-page),Y`.

The engine must preserve intermediate values needed for provisional/wrong-page addresses, effective addresses, branch targets, pointer wrapping, and indexed-store corruption.

The NMOS `JMP (addr)` page-wrap bug is mandatory: if the indirect pointer's low byte is `$FF`, the high destination byte is read from the beginning of the same page. For example, `JMP ($10FF)` reads the high byte from `$1000`, not `$1100`.

The official and undocumented opcode table determines instruction length, legal addressing mode, unofficial status, and nominal cycle template. The micro-operation engine determines actual per-cycle behavior; do not implement a generic “resolve full address, then execute” pipeline that skips the physical bus sequence.

## 10. Instruction semantics

All documented and undocumented instructions must follow the selected NMOS profile, including register updates, flag changes, memory writes, and cycle-specific accesses.

### 10.1 Documented instructions

Implement all 151 documented encodings for:

`ADC AND ASL BCC BCS BEQ BIT BMI BNE BPL BRK BVC BVS CLC CLD CLI CLV CMP CPX CPY DEC DEX DEY EOR INC INX INY JMP JSR LDA LDX LDY LSR NOP ORA PHA PHP PLA PLP ROL ROR RTI RTS SBC SEC SED SEI STA STX STY TAX TAY TSX TXA TXS TYA`.

All legal addressing variants must be implemented according to the actual NMOS opcode matrix. Do not infer that a mnemonic supports every addressing mode.

### 10.2 Load, store, transfer, and logic

- `LDA`, `LDX`, `LDY` load the selected value and update N/Z.
- `STA`, `STX`, `STY` write the selected register and do not change flags.
- `TAX`, `TAY`, `TSX`, `TXA`, and `TYA` update N/Z.
- `TXS` does not update flags.
- `AND`, `ORA`, and `EOR` update A and N/Z.
- `BIT` sets Z from `(A & operand) == 0`, copies operand bit 7 to N, and bit 6 to V.

### 10.3 Arithmetic and comparison

- `ADC` and `SBC` implement binary and NMOS decimal modes.
- Binary arithmetic must calculate carry/borrow and signed overflow correctly.
- Decimal arithmetic and flags must match the NMOS 6502, not the 65C02. Validate using Bruce Clark's decimal test and representative invalid BCD operands.
- NMOS decimal flag semantics are processor-specific. Do not use a generic BCD helper that assigns flags according to modern CPU conventions.
- `CMP`, `CPX`, and `CPY` update C/N/Z from subtraction without storing the result.
- Unofficial `RRA` and `ISC` must use the same NMOS ADC/SBC implementation and decimal behavior.
- `ARR` must have its own tested NMOS behavior, including the decimal-mode quirks.

Evidence-backed decimal clarification:

- Decimal `ADC` and `SBC` use NMOS accumulator/result correction and NMOS flag behavior. C and the accumulator for valid BCD results, plus V/N/Z behavior for binary and invalid-BCD cases, are validated exhaustively against the Bruce Clark/Klaus Dormann decimal corpus.
- N and Z are not universally valid as decimal-result flags on the NMOS 6502. The implementation must preserve the NMOS values produced by the selected test corpus rather than re-deriving them as `P` flags from the BCD accumulator value.
- Invalid-nibble BCD inputs are not rejected and are not treated with 65C02 rules. They are deterministic NMOS test vectors in this project and must be covered by the decimal test.
- `RRA` and `ISC` reuse decimal `ADC`/`SBC`; they do not implement independent decimal arithmetic.
- `ARR` keeps a separate NMOS implementation. It performs its AND/rotate operation first, then applies the NMOS decimal result correction and C/V/N/Z behavior defined by the reference vectors. Do not substitute a generic decimal `ADC` or 65C02 correction.

### 10.4 Shifts, rotates, and memory RMW

- `ASL`, `LSR`, `ROL`, and `ROR` support documented accumulator and memory encodings.
- C receives the shifted-out bit; N/Z are computed from the resulting 8-bit value.
- `INC` and `DEC` wrap modulo 256 and set N/Z.
- Memory RMW operations expose the old-value write and modified-value write on separate cycles.
- Composite unofficial RMW instructions use the same memory bus sequence before applying their secondary ALU operation.

### 10.5 Branches and control flow

- `BCC`, `BCS`, `BEQ`, `BMI`, `BNE`, `BPL`, `BVC`, and `BVS` use signed relative offsets.
- Branches expose the taken-branch and wrong-page dummy reads in the exact cycles.
- `JMP absolute`, `JMP indirect`, `JSR`, and `RTS` expose all documented dummy and stack cycles.
- `JSR` pushes the address of its final operand byte; `RTS` pulls and increments it.

### 10.6 Stack, BRK, and RTI

- `PHA`, `PHP`, `PLA`, `PLP`, `BRK`, and `RTI` expose all bus cycles.
- `PHP` pushes B/U set; `BRK` pushes PC after its padding byte and a status byte with B/U set.
- Hardware IRQ/NMI pushes B clear and U set.
- `RTI` restores status and PC without incrementing the restored PC.
- NMOS BRK/IRQ/NMI behavior does not automatically clear D.

### 10.7 Unofficial NOPs and JAM

Unofficial NOPs preserve architectural registers and flags but perform all opcode, operand, provisional-address, and dummy reads that their addressing form requires. They can therefore have memory-mapped read side effects.

`KIL`/`JAM` causes the CPU to enter a locked state. The CPU does not fetch or execute additional opcodes and does not respond to IRQ/NMI until reset. The jammed state and its bus-visible idle signature must be explicit in cycle results and covered by tests; peripherals continue to receive one host clock per elapsed CPU cycle.

## 11. Interrupt and reset behavior

Interrupt behavior is cycle sequenced, not an instruction-boundary shortcut.

### 11.1 IRQ

- IRQ is level-sensitive.
- The CPU samples it at the NMOS polling point for the current instruction.
- If accepted, the CPU executes the hardware interrupt bus sequence over its documented cycles, pushes PC and status with B clear, sets I, and fetches the IRQ vector from `$FFFE/$FFFF`.
- The exact delayed polling effects around CLI, SEI, PLP, RTI, and branches must be matched and tested.

Canonical polling clarification:

- CLI, SEI, and PLP poll before the instruction's I-register update takes effect; an IRQ pending while one of these instructions executes is considered at the next polling point.
- RTI restores I before interrupt polling, so a pending IRQ is accepted immediately after RTI if the restored I flag is clear.
- For a taken branch, the first interrupt poll occurs in the second branch cycle. A not-crossing taken branch performs no later poll in that instruction; a crossing branch performs the poll in its final cycle.
- IRQ is rechecked only after the current instruction reaches its polling point. During hardware IRQ entry, I is set during the low-byte vector fetch, after the status push; do not model it as set throughout the entry sequence.

### 11.2 NMI

- NMI is edge-triggered and latched.
- A pending NMI is serviced at the correct NMOS polling/entry point and takes priority over IRQ.
- NMI loads `$FFFA/$FFFB`.
- The edge must not be serviced repeatedly while the line remains asserted; a new qualifying edge is required.
- NMI arriving during interrupt/BRK entry must follow the selected NMOS vector-hijack behavior where applicable and must be covered by tests.

Canonical NMI clarification:

- The abstract active transition supplied through `m6502_set_nmi_line` is false-to-true; it represents the physical active-low pin's falling edge. Latch it until entry or reset. A continuously active line is one latched event; after servicing, a new inactive-to-active transition is required.
- If NMI wins a pending IRQ/BRK entry before vector-low selection, it replaces the IRQ/BRK vector with `$FFFA/$FFFB` while preserving the original stack push sequence.
- The vector-low read is the hijack boundary. An NMI edge after vector-low selection is too late to change the current vector. If the line remains active after the high-vector read, the event is re-latched and serviced after the handler's first instruction; if it is no longer active, that late edge may be lost. Test both sides of the boundary.
- Reset clears the pending NMI latch. Edges occurring during reset are ignored until the reset vector has completed; then subsequent qualifying edges are latched normally.

### 11.3 BRK

BRK is a software instruction with its own padding-byte fetch, stack writes, status image, and vector sequence. It is not interchangeable with hardware IRQ entry. Preserve the NMOS differences and cycle-by-cycle order.

Canonical BRK clarification:

- BRK pushes P with B set and U set, advances PC to the address after the padding byte, and loads `$FFFE/$FFFF` unless NMI hijacks the entry as described above.
- Hardware IRQ and NMI push B clear and U set.
- BRK sets I during the low-byte vector fetch, after the status push, as in the NMOS interrupt sequence.
- After BRK entry, the CPU polls IRQ normally; pending NMI behavior follows the NMI clarification above.

### 11.4 RESET

RESET is a seven-cycle sequence when reads are not held by RDY, with per-cycle bus activity. It exits JAM, performs the appropriate stack-page dummy accesses/decrements, sets I, preserves D, A/X/Y, C, N, V, and Z, and reads the reset vector in two separate bus cycles. The API does not model time spent holding the physical RES pin low or pre-sequence startup; see §6.4.

### 11.5 RDY and SO

RDY and SO are part of the required public API. When the API's `ready` value is false (physical RDY is low), the CPU repeats the current read bus cycle and does not advance that micro-operation; each repeated read cycle remains visible to the bus callback and increments the CPU cycle counter. RDY does not stall write cycles, and reset read micro-operations are not exempt. Thus, RDY can extend reset beyond seven elapsed ticks. SO assertion sets V on the specified edge without consuming an additional CPU cycle. Their exact sampling and bus behavior must be covered by dedicated tests.

### 11.6 Evidence-backed control-line clarification

The following defaults resolve control-line edge cases for the canonical NMOS profile:

- **JAM/KIL:** the opcode-fetch tick enters JAM. On every subsequent jammed tick, read `$FFFF` through the bus callback and report `M6502_ACCESS_JAM`; the CPU remains locked until reset. IRQ and NMI do not release JAM.
- **RESET:** reset begins the seven-cycle sequence on the next tick. Its reads obey RDY like other reads, so RDY may extend the elapsed tick count. The API's first reset tick sets I; reset does not clear D or A/X/Y/C/N/V/Z.
- **RDY:** RDY applies only to a read cycle. When API `ready=false` (physical RDY low), repeat the current read callback and address at every tick until ready is restored; the microstep is not advanced. Consecutive write cycles are not stalled. Held read cycles increment the cumulative cycle counter normally.
- **SO:** a high-to-low (falling) edge on SO sets V immediately. A rising edge does not clear V. The edge is sampled at CPU cycle boundaries and consumes no extra cycle.

The seven-cycle API reset sequence is based on the MOS MCS6500 Family Programming Manual; the Visual6502-derived trace includes surrounding startup/fetch cycles that this API deliberately excludes. RDY read-cycle holds follow the MOS MCS6500 Hardware Manual. JAM's repeated `$FFFF` reads follow the Visual6502-derived JAM analysis. Interrupt polling, vector hijacking, and I-flag timing follow the Peddle interrupt analysis, cross-checked against the Visual6502-derived trace and the `perfect6502` netlist simulator. I-flag timing is specified at CPU-cycle granularity; internal half-cycle phase is outside this API's accuracy contract. These sources do not establish universal behavior for every physical chip revision; the documented NMI-during-reset rule is an explicit API-profile choice.

## 12. Opcode metadata

Provide one authoritative 256-entry opcode table. Every entry shall include enough information for execution, tests, and disassembly:

- Opcode byte.
- Mnemonic/operation enum.
- Addressing mode.
- Instruction length.
- Nominal/minimum/maximum cycle metadata as appropriate.
- Documented versus undocumented classification.
- Unstable/JAM/NOP classification where applicable.
- Cycle-template or microcode dispatch identifier.

The table must describe all 256 bytes. No table entry may be left undefined or treated as an unsupported opcode. The table is not itself the microcode: actual bus cycles are emitted by the state machine.

At startup or in tests, validate the table's completeness and classification counts: 151 documented, 105 undocumented, 12 JAM/KIL, and exactly 256 total entries.

## 13. Debugging, tracing, and disassembly

A compact trace facility is required for development. Keep its implementation in the main CPU source file unless it grows enough to justify one optional debug source file; do not split disassembly, tracing, formatting, and logging into separate modules.

- Record/format one cycle at a time, including cycle number, address, R/W, data, SYNC/access kind, PC, registers, and current opcode/microstep where available.
- Support a bus-spy test implementation that records every callback in order.
- The disassembler must use the same 256-entry opcode table as execution.
- Disassembly requires the optional debugger-only `peek` callback. If `peek` is absent, return an explicit API error; never substitute `read`, which may have side effects.
- Disassemble official and unofficial opcodes using consistent names. Mark unstable opcodes and JAM explicitly.
- Do not disassemble a valid undocumented opcode as `.byte` merely because it is unofficial.
- Use `peek` for side-effect-free disassembly; never call execution `read` without explicitly documented permission.
- Caller-provided output buffers only; no dynamic allocation.

## 14. Project layout

Use a deliberately small layout. The following is the preferred starting point; do not create directories or files for components that do not yet exist.

```text
m6502/
├── CMakeLists.txt
├── README.md
├── SPECS.md
├── AGENTS.md
├── PROMPTS.md
├── include/
│   └── m6502.h              # single public API header
├── src/
│   ├── m6502.c              # CPU state, bus access, cycle engine, addressing,
│   │                        # instruction behavior, interrupts, and reset
│   └── opcodes.c            # authoritative 256-entry opcode metadata table
├── tests/
│   ├── test_main.c
│   ├── test_cpu.c           # functional, arithmetic, opcode, and state tests
│   └── test_bus.c           # bus-spy and per-cycle trace tests
└── examples/
    └── flat_memory.c        # minimal 64 KB host-memory integration example
```

The layout rules are intentional:

- Keep one public header (`include/m6502.h`) containing the public types and API. Do not create separate public headers for the bus, registers, flags, opcodes, or debug helpers.
- Keep the CPU implementation in `src/m6502.c`. Use file-local `static` helpers and clear section comments rather than splitting the implementation by instruction family or hardware concept.
- Keep only the large declarative opcode table in `src/opcodes.c`; do not create one file per opcode or opcode family.
- Keep tests in a small number of cohesive files. The initial split between CPU behavior and bus traces is sufficient; do not create one test directory/file per subsystem.
- Add `src/debug.c` only if the optional disassembler/trace code becomes substantial enough to make `m6502.c` harder to navigate. Otherwise keep it in `m6502.c`.
- Do not add a private internal header unless a real compilation boundary requires one.
- Do not create duplicate architecture, instruction-set, and testing documents that restate this specification. Add a focused document only when it records information that does not belong here or in the README.

The source layout may grow when the implementation demonstrates a concrete need. Simplicity is the default; speculative modularity is not a goal.

## 15. Build and developer workflow

### 15.1 CMake targets

Provide at least:

- `m6502`: static library.
- `m6502_tests`: local test executable.
- `m6502_example_flat_memory`: standalone integration example.

Use CTest. The default build must not require network access or external test assets.

### 15.2 Compiler diagnostics

Enable practical warning sets for GCC, Clang, and MSVC. Provide optional strict-warning and sanitizer configurations. The code must not rely on undefined signed overflow or implementation-defined signed shifts.

### 15.3 Flat-memory example

The example owns a 64 KB RAM array outside the CPU library, implements `read`, `write`, and `peek`, installs a small program and reset vector, requests reset, advances the CPU one cycle at a time, and clocks a trivial peripheral counter once per tick. It demonstrates that the CPU can be embedded without changing library code.

## 16. Testing strategy

Cycle/bus correctness is a first-class acceptance requirement. Instruction result tests alone are insufficient.

### 16.1 Local unit tests

Test at minimum:

- Register and status initialization.
- Reset sequence over seven individual ticks, including all bus addresses/directions and final SP/PC/P.
- Every documented and undocumented opcode encoding.
- All addressing modes and wraparound edges.
- Exact per-cycle bus traces for representative instructions in each addressing and instruction family.
- Dummy reads for zero-page indexed, absolute indexed, indirect indexed, branches, jumps, stack, interrupt, and NOP instructions.
- RMW old-value and new-value writes on separate cycles.
- Branch taken/not-taken and page-crossing traces.
- Interrupt polling latency, IRQ/NMI priority, NMI edge latch, BRK/vector hijack behavior, and status stack images.
- Decimal ADC/SBC and ARR behavior, including invalid BCD operands.
- Every unofficial opcode family and all 12 JAM encodings.
- Unstable opcodes under multiple `unstable_magic` values and high-byte-store crossing cases.
- RDY stalls and SO edge behavior.
- Exact cycle budget behavior for `m6502_run`.

### 16.2 Bus-spy tests

Implement a test bus that records for each cycle:

- Cycle number.
- Read or write.
- Address.
- Data.
- Access kind.
- Opcode-fetch/SYNC indicator.

Compare the entire ordered trace, not only final memory/register state. Fail tests on missing, extra, reordered, or wrong-address accesses. Include write callback assertions for memory-mapped RMW instructions.

### 16.3 External test suites and references

Use these resources as independent validation inputs. Do not vendor code or test data with incompatible licenses without review.

- **Tom Harte / SingleStepTests 65x02:** https://github.com/SingleStepTests/65x02 — language-agnostic instruction-by-instruction state and bus-activity corpus. Use its `6502` dataset for this target; do not substitute `nes6502` or a 65C02 dataset, whose processor behavior differs. Record the repository commit, dataset version, command, and any exclusions.
- **Klaus Dormann 6502 functional tests:** https://github.com/Klaus2m5/6502_65C02_functional_tests — useful for documented instructions, interrupts, and decimal mode. This suite does not replace bus-cycle trace tests and does not cover every undocumented opcode.
- **Bruce Clark decimal test:** included in/associated with the Klaus Dormann test repository; use it for NMOS decimal arithmetic validation and document its test configuration.
- **Tom Seddon undocumented opcode tests:** https://github.com/tom-seddon/6502-tests — useful additional checks for stable unofficial behavior.
- **Masswerk NMOS instruction/opcode references:** https://www.masswerk.at/6502/6502_instruction_set.html and https://www.masswerk.at/nowgobang/2021/6502-illegal-opcodes — opcode matrix and undocumented opcode reference; cross-check rather than treating a single web table as definitive silicon truth.

SingleStepTests supplies generated cases rather than a silicon specification. Its project describes the generation implementation as one that follows available documentation, passes other published test sets, and has been used in an emulated machine. Treat it as a valuable broad regression corpus, but triangulate disputed or unstable behavior against primary technical references and other evidence; do not treat any one emulator-derived corpus as infallible.

External assets may be configured through a CMake option or environment variable. Default local tests must run without downloading them. Report exactly which external tests were run and which were unavailable.

### 16.4 Test oracle policy

- Prefer test suites that include bus activity when validating cycle accuracy.
- Compare final register/memory state and the complete bus trace.
- Where external suites disagree on unstable opcodes, document the selected canonical profile and the reason for choosing it.
- Do not weaken a test to hide a mismatch.
- Never claim transistor-level or universal-revision accuracy based only on instruction-level functional tests.

Evidence-backed test policy clarification:

- The default build and CTest run are fully offline and do not fetch or vendor external assets.
- External suites are opt-in through CMake options or environment configuration. A run report must record repository/asset commit or release, command, pass/fail counts, and exclusions.
- External assets are not copied into the repository unless their license is compatible and has been reviewed. License text or attribution required by the asset is included when vendoring is approved.
- Stable NMOS functional or bus-trace mismatch is a release blocker: do not weaken, skip, or waive it without a cited compatibility limitation.
- An unstable-opcode mismatch may be recorded only when it is explained by the configurable canonical profile. Tests must still prove the emulator's selected formula and bus behavior.
- Local Debug and Release test suites are mandatory. External-suite availability is reported separately and cannot be represented as a passing local test.

### 16.5 Acceptance coverage

Before release:

- Every one of the 256 opcodes must have at least one execution test.
- Every opcode must have cycle and bus-access expectations, either directly or through generated table-driven fixtures.
- All official and unofficial addressing/cycle variants must be covered.
- All 12 JAM encodings must be tested.
- All unstable opcode families must be tested under the documented canonical profile.
- All local tests must pass in Debug and Release builds.
- The status of external tests and known deviations must be recorded.

## 17. Error handling

All 256 opcode values are implemented; an opcode-byte “unsupported” fault is not a valid normal runtime outcome.

Return API errors for null required pointers, missing required bus callbacks, or misuse that can be detected safely. The caller must pass a successfully initialized instance to CPU operations; do not continue using a partially initialized CPU after initialization failure.

A JAM opcode is a processor state, not an API error. It must be observable through the tick result and `m6502_is_jammed`. Reset is the only normal recovery path.

Do not silently recover from corrupted internal microstate. Debug builds should assert internal invariants; release builds should return a documented fatal CPU-state error if recovery is possible without undefined behavior.

## 18. Code quality requirements

- Use clear, explicit C17.
- Keep CPU state instance-local; no mutable global state.
- Avoid dynamic allocation in the CPU core.
- Use fixed-width unsigned types for registers, addresses, cycle counters, and intermediate arithmetic where appropriate.
- Handle wraparound explicitly.
- Avoid signed overflow, signed right-shift assumptions, strict-aliasing violations, and packed-struct assumptions.
- Keep bus side effects visible and ordered.
- Do not hide multiple bus cycles inside an addressing or instruction helper.
- Keep opcode metadata authoritative and table-driven, while keeping the micro-operation sequencer explicit and auditable.
- Prefer a few cohesive source files and file-local helper functions. Do not split code merely to make files shorter or to mirror every conceptual subsystem.
- Add a regression test for every discovered correctness defect.
- Comment hardware quirks and timing-sensitive logic, not obvious C syntax.

## 19. Acceptance criteria

The project is complete when:

1. It builds as a dependency-free C17 static library with CMake.
2. It targets the original NMOS MOS 6502 profile described here.
3. All 256 opcode byte values have explicit, tested behavior.
4. The 151 documented and 105 undocumented encodings are correctly classified.
5. One `m6502_tick` performs exactly one CPU cycle and one bus transaction, including reset, RDY-held, and JAM cycles.
6. Ordered bus traces match the selected NMOS cycle reference, including dummy accesses and RMW double writes.
7. Reset, IRQ, NMI, BRK, RTI, and JAM are cycle-sequenced and tested.
8. Decimal mode and NMOS-specific quirks are tested.
9. Unstable opcodes implement the configurable canonical profile and disclose its limitations.
10. The CPU can be embedded in the flat-memory example without modification.
11. Debug/Release local test suites pass; external suite status and known deviations are documented.
12. Documentation does not describe the core as transistor-level or universally identical across all chip revisions.

## 20. Implementation order

Implement the project in the following order. `PROMPTS.md` defines the broad phases and `PLAN.md` the review-sized steps; neither changes the normative requirements in this specification:

0. Repository foundation and CMake scaffolding.
1. Public API, CPU state, bus contract, cycle trace types, test bus, and reset sequencing.
2. Micro-operation engine and complete 256-entry opcode metadata table.
3. Read addressing cycles and documented load/logical/compare instructions.
4. Indexed reads, branch timing, and exact dummy bus cycles.
5. Stores, shifts, memory RMW, and double-write bus sequences.
6. Arithmetic, decimal mode, implied/transfer instructions, and remaining documented operation semantics.
7. Stack/control-flow, BRK/RTI, IRQ/NMI, reset verification, and control input timing.
8. Completion and exhaustive audit of all 151 documented encodings.
9. Stable undocumented opcodes and unofficial NOP variants.
10. Unstable undocumented opcodes, configurable magic value, address corruption, and JAM.
11. External test harnesses, complete bus-trace validation, and compatibility hardening.
12. Disassembler and cycle trace utilities.
13. Flat-memory example, documentation, release hardening.

Do not skip bus-trace validation to make functional tests pass sooner.

## 21. Reference material

- Masswerk, *6502 Instruction Set*: https://www.masswerk.at/6502/6502_instruction_set.html
- Masswerk, *6502 Illegal Opcodes Demystified*: https://www.masswerk.at/nowgobang/2021/6502-illegal-opcodes
- NESdev Wiki, *CPU unofficial opcodes*: https://www.nesdev.org/wiki/CPU_unofficial_opcodes
- Michael Steil, *Internals of BRK/IRQ/NMI/RESET on a MOS 6502*: https://www.pagetable.com/94
- 6502.org, *Decimal Mode*: https://6502.org/tutorials/decimal_mode.html
- 6502.org, *The Overflow (V) Flag Explained*: https://6502.org/tutorials/vflag.html
- 6502.org, *Investigating Interrupts*: https://6502.org/tutorials/interrupts.html
- Dirk Hoffmann, *Peddle — Interrupts*: https://dirkwhoffmann.github.io/Peddle/docs/guides/concepts/Interrupts
- Tom Seddon, *6502 tests*: https://github.com/tom-seddon/6502-tests
- Visual6502/NESdev, *6502 Opcode 8B (XAA/ANE)*: https://www.nesdev.org/wiki/Visual6502wiki/6502_Opcode_8B_(XAA,_ANE)
- MOS Technology, *MCS6500 Family Programming Manual* (1976): https://6502.org/documents/books/mcs6500_family_programming_manual.pdf
- MOS Technology, *MCS6500 Hardware Manual* (1976): https://archive.org/download/6500-10A_MCS6500_Hardware_Manual_1976_Jan/6500-10A_MCS6500_Hardware_Manual_1976_Jan_text.pdf
- Michael Steil, *Internals of BRK/IRQ/NMI/RESET on a MOS 6502* (Visual6502-derived trace): https://www.pagetable.com/94
- Falstad, *6502: JAM* (Visual6502-derived timing analysis): https://www.falstad.com/6502/jam.html
- Falstad, *6502: Undocumented Opcodes*: https://www.falstad.com/6502/undocumented.html
- mist64, *perfect6502* (Visual6502 NMOS netlist simulator): https://github.com/mist64/perfect6502
- SingleStepTests, *65x02*: https://github.com/SingleStepTests/65x02
- Klaus Dormann, *6502/65C02 functional tests*: https://github.com/Klaus2m5/6502_65C02_functional_tests
- Visual6502 project: http://www.visual6502.org/

These are reference and validation resources. Where references disagree, record the selected NMOS compatibility behavior and the test evidence supporting it. Unstable undocumented behavior must never be presented as universal across all manufactured 6502 chips.

### 21.1 Open-source implementation studies and code reuse

The following projects are useful for studying design and implementation trade-offs. They are references, not normative specifications; their processor targets, APIs, architecture, and test coverage do not automatically match this project.

| Project | Relevant contribution | Constraints and appropriate use |
|---|---|---|
| [floooh/chips](https://github.com/floooh/chips), especially [`m6502.h`](https://github.com/floooh/chips/blob/master/chips/m6502.h) | A C 6502/6510 core advanced in clock ticks; the project exposes chip pins through a bit-mask API and is distributed under the zlib license. | Study its cycle-stepped organization and embeddable-C trade-offs. Its pin-mask interface and 6510 support are not requirements here; retain this project's caller-owned callback bus and compact C17 layout. |
| [redcode/6502](https://github.com/redcode/6502) | A portable ANSI C 6502 implementation under LGPL-3.0; its README identifies an external `Z` header dependency. | Useful for C portability and semantic cross-checks. Check its exact license obligations and dependency before considering any code reuse; do not treat it as a cycle-trace oracle unless the specific behavior is independently established. |
| [mre/mos6502](https://github.com/mre/mos6502) | A Rust implementation with separate processor variants, BSD-3-Clause licensing, and reported validation with Klaus Dormann tests and `solid65`. | Useful for studying variant separation and layered functional/differential testing. It is not a C implementation or proof of cycle-by-cycle bus fidelity. |
| [Visual6502](https://github.com/trebonian/visual6502) | A transistor-level JavaScript simulation and chip-layout research project. | Use as behavioral research for obscure hardware questions, not as a drop-in behavioral core. The repository warns that copyrights and licenses vary by file; inspect the exact asset before any reuse. |

Use external implementations to compare behavior, identify edge cases, and inform independently written tests. Before copying or adapting any source, inspect the exact file's copyright and license, confirm compatibility with this repository's distribution terms, preserve required notices/attribution, and record the upstream URL, revision, files, and license in the change. If the file's terms or compatibility are unclear, do not copy it; use it only as a reference and implement the behavior independently. No implementation reference overrides the processor profile or bus contract in this specification.
