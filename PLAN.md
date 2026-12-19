# MOS 6502 Emulator — Incremental Build Plan

## Purpose

Review-sized steps and test gates for each implementation phase. Follow `SPECS.md` for behavior and `AGENTS.md` for workflow. Project completion requires the acceptance criteria in `SPECS.md`.

## Steps

### 0. Repository foundation

- [x] **0.1 — Minimal CMake project:** Add the C17 static `m6502` target, a minimal test executable registered with CTest, and the initial compact directory layout. Do not add CPU behavior.
  **Gate:** Configure and build a clean Debug tree; CTest passes offline.
- [x] **0.2 — Project entry points:** Add a concise README with purpose, NMOS target, and build/test commands; ensure ignore rules cover generated build output.
  **Gate:** README commands match the actual CMake targets; default configure/build has no network dependency.

### 1. Public API and reset

- [x] **1.1 — Public type contract:** Define the single public header's API types and documented bus, configuration, register, cycle, tick, step, error, and opcode-metadata contracts. Keep implementation behavior minimal.
  **Gate:** A small C17 consumer compiles against the header; header is self-contained.
- [x] **1.2 — Instance initialization and inspection:** Initialize CPU state and configured/default instability magic; validate required bus callbacks and implement register/status/cycle getters and line setters.
  **Gate:** Focused API tests cover valid and invalid initialization and prove instances are independent.
- [x] **1.3 — Bus-spy foundation:** Add a reusable test bus that records cycle number, access direction, address, data, access kind, and SYNC/opcode-fetch state.
  **Gate:** A focused test verifies trace recording and does not rely only on final memory state.
- [x] **1.4 — Reset request and sequence:** Implement reset as a request followed by seven bus cycles when RDY is ready, including each required dummy/stack read and vector read. The API does not model time spent holding RES or pre-sequence startup; reset reads obey RDY and may therefore take more than seven elapsed ticks. The minimal opcode-fetch tick path is introduced here; instruction sequencing remains in step 2.2.
  **Gate:** Assert the exact seven-cycle ready trace, final PC/SP/status, and one counter increment per tick. Local tests cover reset-read holding; step 7.5 covers the rest of RDY behavior.

### 2. Sequencer and opcode metadata

- [x] **2.1 — Metadata types and table:** Add `src/opcodes.c` and populate the declarative 256-entry table from the specification's opcode inventory.
  **Gate:** Tests assert 256 entries, 151 documented/105 undocumented, all 12 JAM bytes, and exact opcode indexing.
- [x] **2.2 — Persistent execution state:** Extend the opcode-fetch tick path from step 1.4 with the per-instance microstate and instruction sequencing.
  **Gate:** Bus-spy test proves fetch address, SYNC, PC transition, and one callback for that tick.
- [x] **2.3 — Minimal instruction path:** Implement one simple implied instruction through the persistent sequencer to demonstrate instruction completion across ticks.
  **Gate:** Exact cycle count and complete bus trace pass; no instruction-at-a-time shortcut.
- [x] **2.4 — Step/run wrappers:** Implement instruction stepping as repeated ticks and cycle-budget running without overshoot.
  **Gate:** Tests cover zero budget, exact budget, and wrapper results while confirming all bus activity still comes from `m6502_tick`.
- [x] **2.5 — Optional SingleStepTests runner:** Add an opt-in runner for the NMOS `6502` dataset that loads each case's initial state, ticks once per listed bus cycle, and compares final state and every access (address, data, direction). Keep the data outside the repository; default builds neither require nor download it.
  **Gate:** Every case for the step 2.3 opcode passes; default configure/build/CTest still works offline without the data. Record the upstream commit and dataset version.
  **Result:** `$EA` passed all 10,000 cases; dataset `6502/v1` at commit `2f6980a2d95757486c7bee24355c360e40e2a224`.

### 3. Documented read instructions

From here on, every step that implements opcodes also runs the step 2.5 runner on those opcodes, when the data is available. Its gate includes no unexplained mismatch; record the opcodes run, or that the data was unavailable.

- [ ] **3.1 — Immediate reads:** Implement immediate operand fetch and the first load operation as a verified read template.
  **Gate:** Test state/flags and exact two-cycle trace, including PC behavior.
- [ ] **3.2 — Zero-page and absolute reads:** Add the non-indexed memory read templates, then apply them to all documented loads, logical operations, `BIT`, and comparisons using those modes.
  **Gate:** Each applicable opcode encoding is tested; trace and flag results match the specification.
- [ ] **3.3 — Zero-page indexed reads:** Add zero-page indexed read sequencing, including the base-page dummy read and 8-bit address wrap.
  **Gate:** Test both index registers where applicable, `$FF` wrap, and exact bus order.
- [ ] **3.4 — Absolute indexed reads:** Add absolute,X and absolute,Y provisional-address sequencing, initially testing no-cross and cross cases with a representative load.
  **Gate:** Assert the extra read only on a crossing and the correct address on every cycle.
- [ ] **3.5 — Indirect indexed reads:** Add `(zero-page,X)` and `(zero-page),Y` pointer-fetch templates, including zero-page pointer wrap and provisional reads.
  **Gate:** Test pointer wrap, indexed crossing/no-crossing, and exact traces.
- [ ] **3.6 — Complete documented read families:** Apply the validated addressing templates to every documented read/load/logic/bit-test/compare encoding.
  **Gate:** Every encoding in scope has semantic and trace coverage; all previous tests pass.

### 4. Branches and indexed-read audit

- [ ] **4.1 — Branch decision and same-page path:** Implement relative offset handling and all branch conditions, first for not-taken and same-page taken paths.
  **Gate:** Test all eight conditions, signed offsets, flags, and each cycle's read.
- [ ] **4.2 — Branch page crossing:** Add the wrong-page read and delayed target-PC update for taken branches crossing a page.
  **Gate:** Exact traces cover forward/backward crossing and non-crossing branches.
- [ ] **4.3 — Read-template audit:** Exercise every indexed read encoding at page boundaries and confirm no dummy read is hidden or omitted.
  **Gate:** Table-driven tests validate per-encoding outcomes and relevant full traces.

### 5. Stores and read-modify-write

- [ ] **5.1 — Basic stores:** Implement zero-page and absolute stores for `STA`, `STX`, and `STY`.
  **Gate:** Test exact writes, flags/register preservation, and bus trace for every encoding.
- [ ] **5.2 — Indexed stores:** Add indexed zero-page, absolute-indexed, indexed-indirect, and indirect-indexed store sequences with required provisional reads.
  **Gate:** Verify fixed cycles and dummy reads both with and without page crossing.
- [ ] **5.3 — Non-indexed memory RMW:** Implement shifts/rotates and `INC`/`DEC` for accumulator, zero-page, and absolute forms.
  **Gate:** Bus trace proves read, old-value write, and new-value write are separate cycles.
- [ ] **5.4 — Indexed memory RMW:** Add indexed RMW address templates and cover every applicable documented encoding.
  **Gate:** Exact cycle and double-write traces pass, including side-effectful test-bus writes.

### 6. Arithmetic and implied instructions

- [ ] **6.1 — Register transfers and flags:** Implement transfer, register increment/decrement, flag set/clear, and official `NOP` operations with implied-cycle reads.
  **Gate:** Every encoding has semantic and bus-cycle coverage.
- [ ] **6.2 — Binary ADC/SBC:** Implement binary arithmetic and comparison edge cases, preserving unrelated status bits.
  **Gate:** Focused tests cover carry, borrow, overflow, and N/Z.
- [ ] **6.3 — NMOS decimal arithmetic:** Implement NMOS decimal ADC/SBC; do not apply CMOS extra-cycle rules. ARR is implemented and tested with the undocumented instruction group in step 8.3, not as groundwork here.
  **Gate:** Local valid/invalid-BCD vectors pass; run Bruce Clark tests if available and report exact status.

### 7. Control flow, stack, interrupts, and pins

- [ ] **7.1 — Stack push/pull:** Implement `PHA`, `PHP`, `PLA`, and `PLP` with stack-page dummy accesses and correct B/U handling.
  **Gate:** Exact traces and pushed/pulled status-image tests pass.
- [ ] **7.2 — Jumps and subroutines:** Implement `JMP` absolute/indirect, the NMOS indirect-page wrap, `JSR`, and `RTS`.
  **Gate:** Assert every bus cycle, stack ordering, and return address.
- [ ] **7.3 — BRK and RTI:** Implement software interrupt entry and return distinctly from hardware interrupts.
  **Gate:** Verify stack contents, status image, vectors, and full cycle traces.
- [ ] **7.3a — Optional netlist comparison:** Add an opt-in harness that runs the same program and input-line changes on [perfect6502](https://github.com/mist64/perfect6502) and on this core, and compares every bus cycle. It can change IRQ, NMI, RDY, SO and RESET at chosen cycles. Keep perfect6502 outside the repository: its netlist data is CC BY-NC-SA 3.0 (non-commercial), so none of it is vendored or linked into the library; default builds neither require nor download it.
  **Gate:** Reset and documented-instruction traces match, or each difference is explained and recorded; default configure/build/CTest still works offline without it. Record the upstream commit.

  Steps 7.4, 7.5 and 10.3 also compare their interrupt, RDY and SO cases with this harness when it is available, and record unavailability otherwise. One netlist does not settle unstable-opcode behavior, which varies between chips.
- [ ] **7.4 — IRQ/NMI sequencing:** Implement hardware entry, NMI edge latch/priority, IRQ level behavior, polling points, and documented vector selection/hijack behavior.
  **Gate:** Bus traces and boundary-cycle tests cover polling latency and vector reads.
- [ ] **7.5 — RDY and SO:** Implement held read-cycle behavior and SO falling-edge V behavior.
  **Gate:** RDY repeats instruction and reset reads but not writes; SO tests cover active edge and no extra cycle.
- [ ] **7.6 — Control-sequence regression:** Re-run reset, interrupt, stack, and control-flow traces together.
  **Gate:** All sequences pass with no boundary simplifications or regressions.
- [ ] **7.7 — Official opcode audit:** Review all 151 documented encodings for metadata, length, state effects, cycles, and trace fixtures after control-flow behavior is available.
  **Gate:** Every documented encoding has an explicit passing local test before undocumented semantics begin.

### 8. Stable undocumented instructions

- [ ] **8.1 — Composite RMW group:** Implement `SLO`, `RLA`, `SRE`, and `RRA` atop verified RMW cycles.
  **Gate:** Every encoding is tested; bus trace includes both writes and semantic operation order.
- [ ] **8.2 — Compare/increment RMW group:** Implement `DCP` and `ISC`/`ISB`.
  **Gate:** Every encoding has state/flag tests and exact RMW trace.
- [ ] **8.3 — Combined register and immediate group:** Implement stable `LAX`, `SAX`, `ANC`, `ALR`, `ARR`, `AXS`, and `$EB` SBC alias. Defer silicon-sensitive LAS (`$BB`) to step 9.2.
  **Gate:** Test every stable encoding and semantic alias; cover ARR's NMOS decimal behavior as specified.
- [ ] **8.4 — Unofficial NOPs:** Implement each unofficial NOP encoding according to its addressing form and bus accesses.
  **Gate:** Every byte is covered; operand and dummy reads are verified rather than replaced by PC skips.

### 9. Unstable instructions and JAM

- [ ] **9.1 — Configurable immediate instability:** Apply the `unstable_magic` setting from step 1.2 in the canonical XAA/LXA formulas.
  **Gate:** Test `$EE`, `$00`, `$FF`, and an intermediate value for both immediate opcodes.
- [ ] **9.2 — Silicon-sensitive LAS:** Implement `$BB` LAS using `A = X = SP = memory_value & old_SP`, setting N/Z and preserving other flags.
  **Gate:** Verify the exact bus trace, result and flag behavior; report that physical parts may differ.
- [ ] **9.3 — High-byte-masked stores:** Implement AHX/TAS/SHX/SHY data masking and page-cross address corruption using the specified latches.
  **Gate:** Each encoding has crossing and non-crossing bus/data tests.
- [ ] **9.4 — JAM state:** Implement all 12 JAM/KIL bytes; each locked tick reads `$FFFF` through the bus callback and reports JAM access metadata. Implement reset recovery and IRQ/NMI immunity.
  **Gate:** Test each opcode and every state-transition requirement.

### 10. Exhaustive compatibility validation

- [ ] **10.1 — Full SingleStepTests run:** Run the step 2.5 runner over all non-empty applicable vectors for all 256 opcodes, and record empty/missing opcode files and other exclusions.
  **Gate:** Record upstream commit, dataset version, command, and results; retain local regression tests for uncovered behavior.
- [ ] **10.2 — External functional suites:** Run available Klaus Dormann, decimal, interrupt, and Tom Seddon tests without making external assets mandatory.
  **Gate:** Record exact commands, versions, pass/fail counts, and unavailable suites.
- [ ] **10.3 — Full bus-trace audit:** Correct mismatches and add regressions for every discovered defect across all 256 encodings, control inputs, and bus templates.
  **Gate:** No unexplained stable-opcode mismatch; unstable differences follow the documented profile.
- [ ] **10.4 — Debug and Release validation:** Run complete local Debug and Release configure/build/CTest flows and sanitizers where supported.
  **Gate:** Record actual results; do not report full compatibility if any acceptance criterion remains open.

### 11. Developer diagnostics

- [ ] **11.1 — Cycle trace utility:** Add a compact, caller-buffer-based formatter for cycle and CPU diagnostic state.
  **Gate:** Tests validate fields, bounds, and that formatting does not mutate execution.
- [ ] **11.2 — Disassembler:** Add side-effect-safe disassembly for all opcode metadata using optional `peek`; return an explicit error if it is absent, never fall back to `read`.
  **Gate:** Test each addressing form, unofficial/JAM/unstable labels, output bounds, and absence of execution reads.

### 12. Example and release readiness

- [ ] **12.1 — Flat-memory example:** Add caller-owned memory and callbacks, reset-vector setup, cycle-by-cycle execution, and a peripheral tick counter.
  **Gate:** Example runs using only the public API without modifying library memory ownership.
- [ ] **12.2 — Documentation consistency:** Update README and public API docs to match the delivered behavior; keep `SPECS.md` normative and avoid duplicate reference documents.
  **Gate:** Build/run instructions and API statements match the validated implementation.
- [ ] **12.3 — Final hardening and review:** Run clean Debug/Release and available sanitizer checks; inspect portability, allocation, input validation, and all 256 opcode entries.
  **Gate:** Report acceptance criteria individually as met or outstanding, plus remaining compatibility limitations.

## Completion rule

The project is complete only when all steps are either validated or explicitly recorded as incomplete, and the acceptance criteria in `SPECS.md` are satisfied. Completing a planning step or a subset of opcodes is not evidence of full cycle accuracy.
