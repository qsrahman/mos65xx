# MOS 6502 Emulator — Claude Code Implementation Prompts

This file defines the broad phase order for building the emulator defined in `SPECS.md`. `PLAN.md` subdivides phases into review-sized steps. The prompts deliberately build the cycle engine before adding the full instruction set.

## How to use this file

1. Put `SPECS.md`, `AGENTS.md`, and `PROMPTS.md` at the repository root.
2. Start Claude Code in that repository.
3. Ask it to execute **one numbered step in `PLAN.md`** within the appropriate phase below.
4. Review the implementation and test output before authorizing the next step.
5. Use each step's gate before proceeding and the phase exit criteria as the broader validation gate.

Do not ask Claude Code to implement all phases or multiple plan steps in one pass unless explicitly authorized. Cycle-accurate CPU work needs small, verifiable increments and a user review pause after every step.

## Shared instructions for every phase

Append this instruction to every phase request:

> Follow `AGENTS.md` and treat `SPECS.md` as normative. Work on only the requested `PLAN.md` step in the requested phase, then stop for review. Preserve the C17/CMake/no-runtime-dependency constraints. The CPU must execute one clock cycle per `m6502_tick` using a persistent micro-operation state machine. Do not implement whole instructions atomically and do not fake cycle accuracy by delaying after the work is complete. Every tick must expose exactly one ordered bus read or write, including dummy, reset, RDY-held, and JAM cycles. Keep all 256 opcode bytes in scope. Keep the codebase compact: one public header, one main CPU source file, and one opcode-table source file are the default; do not split instruction families or subsystems into separate modules. Keep tests in a few cohesive files. Add tests, run focused step-level validation, report exact results, and stop for review; run the full suite at phase gates.

---

# Phase 0 — Repository foundation and CMake scaffolding

## Prompt

Initialize the repository using the compact layout in `SPECS.md`. Do not implement instruction semantics yet.

Requirements:

- Create a C17 CMake project with extensions disabled where supported.
- Create the static library target `m6502`.
- Create a small local test executable and register it with CTest.
- Create the flat-memory example as a single source file when it is time to implement it; a placeholder target is optional.
- Use one public header at `include/m6502.h`.
- Use `src/m6502.c` for the CPU implementation and reserve `src/opcodes.c` for the authoritative opcode metadata table added in Phase 2.
- Use a small `tests/` directory with a test entry point and a small number of cohesive test files. Do not create feature-specific test directories.
- Enable practical compiler warnings for GCC, Clang, and MSVC.
- Add `.gitignore` for build directories and common generated files.
- Add a minimal `README.md` describing the project, selected processor, and basic build/test commands.
- Ensure the default build works offline and has no external package fetches.

Do not add a private internal header, separate bus/register/flag/addressing/interrupt modules, a complicated framework, dependency manager, generated-code system, or per-opcode source files. Keep the initial repository small; add files only when an implementation need is demonstrated.

## Exit criteria

- Clean Debug configure/build succeeds.
- CTest runs the placeholder test executable successfully.
- The `m6502` static library target exists.
- No external runtime dependency or network access is required.

---

# Phase 1 — Public API, CPU state, bus contract, cycle records, and reset sequencing

## Prompt

Implement the initial public API and CPU state model. Do not implement the full instruction set yet.

Requirements:

- Define the public types in the single header `include/m6502.h`: CPU instance, bus callbacks/context, configuration, registers, cycle info, tick result, step result, error result, and opcode metadata view.
- Implement caller-owned CPU state with no dynamic allocation and no mutable globals.
- Implement required bus read/write callbacks and optional side-effect-free `peek`.
- Define bus access kinds for opcode fetch, operand, data, dummy, stack, vector, and any special held/JAM cycle reporting.
- Implement `m6502_init`, register/status getters, cycle counter getter, line setters, and JAM query.
- Implement `m6502_reset` as a request that starts a seven-cycle reset sequence when RDY is ready; do not load the vector immediately. The API does not model time spent holding RES or pre-sequence startup.
- Implement the reset sequence one bus operation per `m6502_tick`, including the correct dummy/stack-page reads and SP decrements, then read `$FFFC` and `$FFFD` on separate cycles.
- Implement a minimal bus-spy test backend in the existing bus-test file; record cycle number, address, direction, value, access kind, and opcode-fetch/SYNC state.
- Implement `m6502_tick` scaffolding so one call represents exactly one elapsed CPU cycle and increments the cycle counter once. Non-reset execution may remain a controlled placeholder until later phases.
- Document exact initialization and reset behavior in `include/m6502.h`.

Test the complete seven-bus-cycle reset trace when RDY is ready, not just final SP/PC values. RDY-held reset reads are tested with the control-line behavior in Phase 7. Use the NMOS reference behavior specified in `SPECS.md`; research before deciding any unresolved dummy address.

## Exit criteria

- Public API compiles as C17.
- CPU instance owns no memory array and performs no dynamic allocation.
- `m6502_reset` does not read the vector immediately.
- Seven subsequent ticks perform the reset bus sequence and load the vector when RDY is ready; RDY may extend the elapsed tick count.
- Cycle counter increments once per tick.
- Bus-spy tests verify reset trace and register results.

---

# Phase 2 — Micro-operation engine and complete 256-entry opcode metadata

## Prompt

Build the core cycle-sequencing architecture and the authoritative opcode table. Do not attempt the entire instruction set in this phase.

### Micro-operation engine

- Create explicit persistent CPU microstate: opcode latch, opcode address, microstep, temporary operand/address/data latches, and current execution mode (normal, reset, interrupt, JAM).
- Implement opcode fetch as an individual bus-read cycle with PC increment at the correct point.
- Implement the instruction-boundary/SYNC reporting contract.
- Ensure each normal `m6502_tick` invokes exactly one bus read or write callback. A helper may calculate values but must not hide additional bus operations.
- Add a minimal known instruction path (for example, implied NOP) to prove multi-cycle instructions progress across separate ticks.
- Provide `m6502_step_instruction` only as a wrapper around repeated `m6502_tick` calls. Do not duplicate execution logic.
- Provide `m6502_run` with exact cycle-budget behavior and no overshoot.

### Opcode metadata

Create one authoritative 256-entry table in `src/opcodes.c`. Each entry must describe opcode, mnemonic/operation, addressing mode, length, cycle metadata, documented/unofficial status, and special classification (NOP, JAM, unstable) as needed. Keep the execution microstate and cycle engine in `src/m6502.c`; do not create a separate source file for each cycle template or instruction family.

- Populate all 151 documented and all 105 undocumented encodings.
- Use the complete undocumented encoding inventory in `SPECS.md`.
- Do not leave holes, unsupported entries, or aliases accidentally pointing at unrelated operations.
- Metadata must be read-only through the public API.

### Tests

- Assert exactly 256 entries exist.
- Assert exactly 151 are documented and 105 are undocumented.
- Assert the 12 JAM encodings are correctly marked.
- Assert the complete undocumented inventory appears exactly once.
- Assert opcode fetch is one bus read on one tick.
- Assert `m6502_run(N)` advances exactly N cycles and never overshoots.

## Exit criteria

- Persistent microstate is in place.
- The opcode table covers all 256 byte values.
- Tick performs one bus transaction per normal cycle.
- Step/run wrappers use tick rather than independent instruction execution.
- All local tests pass.

---

# Phase 3 — Documented reads, addressing cycles, and basic ALU instructions

## Prompt

Implement the documented instructions whose primary operation reads an operand and updates registers/flags. Build the read-side addressing microsequences cycle by cycle.

Implement all documented encodings for:

- Loads: `LDA`, `LDX`, `LDY`.
- Logic: `AND`, `ORA`, `EOR`.
- Bit test: `BIT`.
- Compare: `CMP`, `CPX`, `CPY`.

Addressing coverage must include all legal modes for these instructions: immediate, zero page, zero page indexed, absolute, absolute indexed, indexed indirect, and indirect indexed where the opcode matrix specifies them.

Requirements:

- Fetch each operand byte on its own cycle.
- Perform zero-page pointer reads as separate cycles with zero-page wrapping.
- Perform all provisional/wrong-page indexed reads on the appropriate cycles.
- For indexed read instructions, use the provisional read as the final read when no page boundary is crossed; add the effective-address read when a page is crossed.
- Implement 16-bit address wrap and zero-page pointer wrap explicitly.
- Update registers and flags at the correct end-of-cycle point.
- Make every data and dummy read visible through the bus callbacks.
- Keep instruction metadata logically separate from cycle sequencing and semantic helpers, but do not split those helpers into additional source files.

Tests:

- Test every encoding implemented in this phase.
- Compare exact bus traces for each addressing template, both page-cross and non-page-cross.
- Test zero-page wrap at `$FF`, absolute wrap at `$FFFF`, and indexed crossing at `$xxFF`.
- Test N/Z/V flag behavior and preservation of unrelated flags.

## Exit criteria

- Every listed instruction and legal documented encoding works.
- Full bus traces match expected cycles.
- No addressing helper performs hidden multiple bus calls in one tick.
- Full prior test suite passes.

---

# Phase 4 — Indexed addressing edge cases, branches, and dummy-read audit

## Prompt

Complete and audit cycle sequencing for indexed reads and relative branches. This phase concentrates on dummy bus accesses and variable-length instruction cycles.

Implement all documented branches:

`BCC BCS BEQ BMI BNE BPL BVC BVS`.

Requirements:

- A branch not taken performs its exact two-cycle sequence.
- A taken branch performs the sequential-PC dummy read.
- A taken branch that crosses a page performs the additional wrong-page read before the target PC is committed.
- Relative offsets are sign-extended correctly without relying on implementation-defined signed shifts or overflow.
- Confirm absolute,X, absolute,Y, and `(zero-page),Y` read timing at and across page boundaries.
- Confirm that indexed store and indexed RMW timing are not incorrectly treated as indexed-read timing; their write/RMW microsequences will be completed in the following phase.
- Add bus-trace fixtures with exact address/direction/data expectations for all dynamic cases.

## Exit criteria

- All eight branch conditions work.
- Taken/not-taken and page-crossing traces are exact.
- Indexed read cycle behavior is verified.
- No cycle is represented by a delay counter without its corresponding bus event.

---

# Phase 5 — Stores, shifts, memory RMW, and NMOS double writes

## Prompt

Implement store and read-modify-write instructions with exact cycle-by-cycle bus behavior.

Implement all documented encodings for:

- Stores: `STA`, `STX`, `STY`.
- Shifts/rotates: `ASL`, `LSR`, `ROL`, `ROR`, including accumulator variants.
- Memory arithmetic: `INC`, `DEC`.

Requirements:

- Implement zero-page, indexed zero-page, absolute, indexed absolute, indexed-indirect, and indirect-indexed forms where supported by the opcode matrix.
- Zero-page indexed modes must perform the base-address dummy read before the effective access.
- Absolute indexed and indirect indexed stores must perform their provisional-address dummy read even when the page does not cross.
- Memory RMW must use separate cycles for reading old data, writing the old data back, and writing the modified data.
- Indexed RMW instructions must include the correct provisional-address/dummy read sequence.
- Accumulator shifts must perform their implied dummy read and must not access an operand address.
- Ensure all writes go through the bus callback on their actual cycle.
- Implement carry and N/Z flag behavior exactly.

Tests must record the full transaction trace, including the two writes of every RMW form. Include a bus backend where writes to a test address have observable side effects so a missing old-value write fails.

## Exit criteria

- All listed documented opcodes execute with correct cycles and bus traces.
- RMW old-value and final-value writes occur on separate ticks in the correct order.
- Indexed stores have fixed timing and correct provisional reads.
- Full test suite passes.

---

# Phase 6 — Arithmetic, decimal mode, transfers, and implied instructions

## Prompt

Implement the remaining documented arithmetic and implied/register instructions.

Implement:

- Arithmetic: `ADC`, `SBC`.
- Register transfers: `TAX`, `TAY`, `TSX`, `TXA`, `TXS`, `TYA`.
- Register increments/decrements: `INX`, `INY`, `DEX`, `DEY`.
- Flag instructions: `CLC`, `CLD`, `CLI`, `CLV`, `SEC`, `SED`, `SEI`.
- Official `NOP`.

Requirements:

- Every implied instruction exposes its NMOS dummy read cycle.
- Implement binary ADC/SBC with correct C/V/N/Z behavior.
- Implement NMOS decimal ADC/SBC behavior, including flag behavior and invalid BCD cases. Do not copy 65C02 rules.
- Do not add a CMOS decimal extra cycle.
- Ensure the cycle sequencer's instruction-completion timing is correct for all implied and immediate forms.
- Create focused tests for all arithmetic edge cases, carry/borrow, overflow, decimal correction, and unaffected flags.
- Run Bruce Clark's decimal test if assets are available; otherwise add local vectors and document the external test command.

## Exit criteria

- All listed official opcodes have correct semantics and per-cycle bus behavior.
- NMOS decimal behavior has local regression coverage and external test instructions.
- All prior tests pass.

---

# Phase 7 — Stack, control flow, BRK/RTI, reset, and interrupt timing

## Prompt

Implement remaining documented control-flow and stack instructions, then complete the cycle-accurate interrupt and reset behavior.

Implement:

- `JMP` absolute and indirect, including the NMOS indirect page-wrap bug.
- `JSR`, `RTS`.
- `PHA`, `PHP`, `PLA`, `PLP`.
- `BRK`, `RTI`.
- `IRQ`, `NMI`, and the documented reset sequence.

Requirements:

- Each instruction's stack dummy reads, stack reads/writes, operand reads, and vector reads occur on separate cycles.
- Preserve exact JSR/RTS return-address behavior.
- Preserve PHP/PLP and BRK/RTI B/U status handling.
- Keep BRK separate from hardware IRQ/NMI entry.
- Implement level-sensitive IRQ and edge-latched NMI.
- Implement NMOS interrupt polling timing, including CLI/SEI/PLP/RTI delay behavior and branch-specific polling points.
- Implement NMI priority and supported vector-hijack behavior.
- Verify reset over seven bus cycles when RDY is ready and preserve D/A/X/Y/C/N/V/Z as specified. Reset reads must obey RDY.
- IRQ/NMI must not release JAM; reset must.

Implement RDY and SO cycle-level input behavior. RDY must repeat read cycles while not-ready, including reset reads, and must not stall writes; SO assertion must set V on the required edge. NMI's active API transition is false-to-true and represents the physical falling edge. Test vector hijack before vector-low selection and late-NMI behavior as specified. Do not claim accurate support for a control input that is only checked at instruction boundaries.

Tests must assert every cycle of JSR, RTS, BRK, RTI, IRQ, NMI, and reset sequences, including stack images and vector reads. Include interrupt arrival on relevant boundary cycles.

## Exit criteria

- All documented control-flow and stack instructions work cycle by cycle.
- IRQ/NMI behavior is no longer instruction-boundary simplified.
- Reset and interrupt bus traces pass.
- Full test suite passes.

---

# Phase 8 — Complete documented-opcode audit

## Prompt

Audit and finish all 151 documented opcode encodings. Do not begin undocumented semantics until every official opcode has correct behavior and bus timing.

Requirements:

- Enumerate all 256 opcode bytes through the public metadata API.
- Confirm exactly 151 are documented and each one executes.
- For every documented encoding, verify operand length, register/flag semantics, base cycles, and complete ordered bus trace.
- Add test cases for all documented encodings, not just one encoding per mnemonic.
- Check all address wraparound, page-crossing, branch, stack, JMP-indirect, BRK, and interrupt cases.
- Run Klaus Dormann's 6502 functional test, decimal test, and interrupt test if assets are available.
- Use the SingleStepTests NMOS 6502 corpus for cycle/bus comparisons where applicable.
- Record discrepancies in a compatibility report. Do not weaken expected behavior to get a green test run.

## Exit criteria

- All 151 documented opcode encodings are individually covered.
- Cycle traces match the chosen NMOS reference for the covered test corpus.
- External functional-test status is accurately reported.
- No official opcode remains a placeholder.

---

# Phase 9 — Stable undocumented opcodes and unofficial NOPs

## Prompt

Implement the stable undocumented NMOS instruction families and all unofficial NOP encodings. Every opcode must run through the same cycle-by-cycle engine as official instructions.

Implement:

- `SLO`, `RLA`, `SRE`, `RRA`.
- `DCP`, `ISC`/`ISB`.
- `LAX`, `SAX`.
- `ANC`, `ALR`, `ARR`, `AXS`/`SBX`.
- `USBC` (`$EB`).
- All unofficial NOP encodings from `SPECS.md`.

Memory-addressed `LAX` opcodes are stable. Do not implement LAS (`$BB`) in this phase; it is classified as silicon-sensitive and belongs to Phase 10.

Requirements:

- Add metadata and execution coverage for every encoding in each family.
- Composite RMW opcodes must use the same real bus sequence as the corresponding RMW instruction, including the old-value write and final write on separate cycles.
- Apply secondary ALU/compare behavior in the correct order using the modified memory value.
- Ensure `RRA` and `ISC` share the NMOS ADC/SBC decimal implementation.
- Unofficial NOPs must fetch operand bytes and execute all data/provisional/dummy reads exactly as their addressing form requires. They must not be reduced to PC increments or idle cycles.
- Include cycle-trace tests for all distinct microcode templates and at least one exhaustive test per opcode encoding.

## Exit criteria

- All stable undocumented encodings are implemented and tested.
- All unofficial NOPs perform their correct bus accesses.
- No undocumented opcode is reported as unsupported.
- Full test suite passes.

---

# Phase 10 — Unstable undocumented opcodes, configurable behavior, and JAM

## Prompt

Implement the unstable undocumented opcode families and all JAM/KIL encodings according to the canonical configurable NMOS profile in `SPECS.md`.

Implement:

- `XAA`/`ANE` (`$8B`).
- `LXA` (`$AB`).
- `LAS`/`LAR` (`$BB`).
- `AHX`/`SHA` (`$93`, `$9F`).
- `TAS`/`SHS` (`$9B`).
- `SHY`/`SAY` (`$9C`).
- `SHX`/`SXA` (`$9E`).
- All 12 `KIL`/`JAM` encodings.

The silicon-sensitive undocumented encodings are exactly `$8B`, `$93`, `$9B`, `$9C`, `$9E`, `$9F`, `$AB`, and `$BB`. Memory-addressed `LAX` encodings remain in Phase 9 as stable operations.

Requirements:

- Add `unstable_magic` to the public configuration and use the default `$EE` when no value is supplied.
- Implement and document the exact `XAA` and `LXA` formulas.
- Implement LAS under the deterministic profile `A = X = SP = memory_value & old_SP`, set N/Z, preserve other flags, and do not use `unstable_magic`.
- Implement the canonical high-byte mask and page-crossing address-corruption formulas for `AHX`, `TAS`, `SHY`, and `SHX` using base/effective address latches. Do not route these stores through generic `STA` logic.
- Verify bus addresses, dummy reads, write data, and cycle counts for crossing and non-crossing cases.
- Make the selected canonical behavior explicit in `SPECS.md` and explain that real NMOS revisions may vary.
- Implement JAM as a locked CPU state requiring reset. On each jammed tick, read `$FFFF` through the bus callback and report JAM access metadata. IRQ/NMI do not resume normal execution.
- Test every JAM byte value, reset recovery, interrupt immunity, LAS's selected profile, and XAA/LXA with multiple `unstable_magic` settings.

## Exit criteria

- All 256 opcode encodings have executable behavior or an explicit JAM state.
- All unstable families use the configured canonical policy.
- Known silicon/revision variation is documented rather than hidden.
- Full test suite passes.

---

# Phase 11 — Full cycle-accuracy validation and external test integration

## Prompt

Perform a systematic cycle and bus-activity validation pass across all documented and undocumented opcode encodings. This phase is primarily verification and correction.

### Single-step bus traces

- Integrate the Tom Harte/SingleStepTests 65x02 format for the NMOS 6502 dataset where available.
- Compare pre-state, post-state, cycle count, and every bus access in order.
- Run all non-empty applicable NMOS `6502` opcode-vector files and provided variants, including page-crossing cases. Record empty/missing opcode files and exclusions; use local tests for behavior the external corpus does not cover.
- Keep external corpus configuration optional and offline by default.

### Functional suites

- Run Klaus Dormann's 6502 functional, decimal, and interrupt tests where available.
- Run Tom Seddon's undocumented opcode tests where available.
- Record exact dataset commit/version, commands, pass/fail counts, and exclusions.

### Targeted audit

Audit:

- RDY repeated read cycles and write-cycle non-stalling behavior.
- SO edge detection and V flag behavior.
- Dummy reads for each addressing template.
- Read-modify-write double writes.
- Provisional/wrong-page reads and address wraparound.
- Branch page-cross cycles.
- All official/unofficial NOP cycle sequences.
- Composite unofficial RMW instruction semantics.
- Unstable store data/address corruption.
- Decimal ADC/SBC/ARR behavior.
- Interrupt polling, BRK vector selection, NMI edge handling, and reset.
- RDY and SO behavior.
- JAM state and reset recovery.

Do not claim universal silicon identity for unstable opcodes. Record every known deviation from the canonical profile.

## Exit criteria

- Every opcode encoding has an execution test and cycle/bus trace expectation.
- All available external suites have documented outcomes.
- Debug and Release local test suites pass.
- No known bus-cycle mismatch is hidden or waived without written rationale.

---

# Phase 12 — Disassembler and cycle trace tools

## Prompt

Implement optional disassembly and developer trace utilities using the same opcode metadata as execution. Keep this code in `src/m6502.c` if it remains compact; add a single `src/debug.c` only if the implementation becomes substantial. Do not create separate disassembler, trace, and formatter files.

Requirements:

- Disassemble all documented and undocumented opcodes with consistent conventional names.
- Mark unstable opcodes and JAM/KIL clearly.
- Correctly format all addressing modes and report byte length.
- Use caller-supplied buffers; no dynamic allocation.
- Use optional `peek` for side-effect-free disassembly; return an explicit error if it is absent and never perform a normal device read implicitly.
- Provide a per-cycle trace formatter with cycle count, address, R/W, data, access kind, SYNC, PC, registers, opcode, and microstep where available.
- Preserve CPU execution state; disassembly must not advance or mutate the CPU.
- Test all addressing forms, special opcodes, output-buffer boundaries, and peek behavior.

## Exit criteria

- Disassembly uses the authoritative 256-entry table.
- Trace output is useful for diagnosing bus-cycle mismatches.
- Debug utilities are side-effect-safe and tested.
- Full test suite passes.

---

# Phase 13 — Flat-memory example, documentation, and release hardening

## Prompt

Complete the first usable release of the CPU library.

### Flat-memory example

- Own a 64 KB memory array in the example only.
- Provide read, write, and peek callbacks.
- Install a small demonstration program and reset vector.
- Request reset and execute the seven reset cycles through `m6502_tick`.
- Run the program one CPU cycle at a time.
- Advance a trivial host peripheral counter once per CPU tick.
- Print final registers and cycle count.
- Demonstrate that no CPU library source changes are required to embed the CPU.

### Documentation

- Complete `README.md` and ensure `SPECS.md`, `AGENTS.md`, and `PROMPTS.md` match the implemented API and behavior.
- Document the 256-opcode map, cycle API, bus callback semantics, control inputs, reset/interrupt behavior, unstable opcode profile, and accuracy limits without creating duplicate architecture, instruction-set, or testing documents.
- Include examples showing exact-cycle `m6502_run` use and the recommended host tick loop.

### Hardening

- Run clean Debug and Release builds.
- Run all local tests and configured external suites.
- Use sanitizers where supported.
- Verify no memory allocation occurs in the core.
- Check all public API arguments and output-buffer bounds.
- Check that default builds require no network access.
- Review all 256 metadata entries and ensure no stale instruction-level cycle code remains.

## Exit criteria

- Library, tests, and example build cleanly.
- The example runs through the public cycle API.
- The acceptance criteria in `SPECS.md` are checked off or explicitly listed as incomplete.
- Final report includes actual validation commands/results and remaining compatibility limitations.

---

## Final review prompt — Optional

Use after Phase 13:

> Perform a read-only code review of the completed emulator against `SPECS.md` and `AGENTS.md`. Do not modify files. Prioritize cycle accuracy, ordered bus transactions, dummy reads/writes, micro-operation sequencing, opcode-table completeness, undocumented opcode semantics, unstable opcode configuration, JAM behavior, interrupt polling, reset timing, decimal arithmetic, integer wraparound, C undefined behavior, API misuse, and test coverage that could pass while hiding a timing defect. For every finding, provide severity, file/line references, an explanation, and a concrete reproduction or missing test. Explicitly distinguish behavioral correctness, bus-cycle correctness, and silicon-revision-dependent unstable behavior. Do not claim formal verification or universal hardware identity.
