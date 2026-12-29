# MOS 6502 Emulator — Incremental Build Plan

## Purpose

Review-sized steps and test gates for each implementation phase. Follow `SPECS.md` for behavior and `AGENTS.md` for workflow. Project completion requires the acceptance criteria in `SPECS.md`.

Where a step lists numbered sub-steps, each sub-step is one review turn; otherwise the step is. A turn should add one idea, small enough to read in one sitting, and its report explains how the new code works. Split it further before implementing if it grows. Each sub-step passes the parts of its parent's gate that apply to it; check off the parent when all of them are done and the whole gate passes.

## Status

Every step below is done; `SPECS.md` §19's twelve criteria are met (step 12.3 lists the evidence). Results are dated and some were revised later: where a step has a **Revised** note, the note replaces the result above it (step 9.3, the masked stores after an RDY stall). Last full validation, 2026-12-21: Release with every external suite, the strict sanitizer build, the netlist `--sweep` (128,520 programs, 0 opcodes differ), the 73 fake6502 images and the monitor app's 23 tests, all passing. The built monitor app also loaded the hello sample, ran it, printed its text, and paused and stepped with a matching cycle trace.

After that, outside the steps: `m6502_config_t.decimal_disabled` (the Ricoh 2A03's lack of decimal mode, off by default), the split of `src/m6502.c` by role (`SPECS.md` §14 now describes it) and a CI workflow, all on 2026-12-22. Later that day: `m6502_set_registers` (for a debugger; it works only between instructions), the split of `tests/test_main.c` by subject (`SPECS.md` §14) and one doc block per function in `src/`. The source split was checked in Release against the SingleStepTests, Tom Seddon's tests, the 73 fake6502 images, the netlist (`--sweep` again 128,520 programs, 0 differ), the Klaus functional binary and the monitor app's 28 tests. On 2026-12-29, at `7f786fc`, a Release build and a Debug sanitizer build (ASan and UBSan), both with strict warnings and every external suite (SingleStepTests, Klaus's functional, decimal and interrupt tests, Tom Seddon's image, the 73 fake6502 images and the netlist comparison), passed all 88 CTest tests with no sanitizer fault, and the netlist `--sweep` ran 128,520 programs with 0 opcodes differing. That covers the split code, `decimal_disabled` and `m6502_set_registers`, and closes the earlier gap of the sanitizer build and Klaus's decimal and interrupt tests not being rerun. The monitor app's tests were not rerun.

Open limits: timing is per cycle, not per half cycle; the unstable opcodes follow one profile; only Apple clang on macOS (arm64) has built it; the netlist cannot check `LAS`, and checks `ANC`, `ALR`, `ARR`, `XAA` and `LXA` only in part (the fake6502 images in step 10.2 cover them); `.github/workflows/ci.yml` (GCC, Clang, Apple clang, MSVC) has never run.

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

- [x] **3.1 — Immediate reads:** Implement immediate operand fetch and the first load operation as a verified read template.
  **Gate:** Test state/flags and exact two-cycle trace, including PC behavior.
  - [x] **3.1.1** LDA immediate: the operand fetch cycle, the read completing the instruction, and N/Z flags (`$A9`).
  - [x] **3.1.2** LDX and LDY immediate (`$A2 $A0`).
  - [x] **3.1.3** AND, ORA and EOR immediate (`$29 $09 $49`).
  - [x] **3.1.4** CMP, CPX and CPY immediate, with the shared compare flags (`$C9 $E0 $C0`).
- [x] **3.2 — Zero-page and absolute reads:** Add the non-indexed memory read templates, then apply them to all documented loads, logical operations, `BIT`, and comparisons using those modes.
  **Gate:** Each applicable opcode encoding is tested; trace and flag results match the specification.
  - [x] **3.2.1** Zero-page read sequence, using LDA only (`$A5`).
  - [x] **3.2.2** Absolute read sequence, using LDA only (`$AD`).
  - [x] **3.2.3** LDX and LDY, zero page and absolute (`$A6 $A4 $AE $AC`).
  - [x] **3.2.4** AND, ORA and EOR, zero page and absolute (`$25 $05 $45 $2D $0D $4D`).
  - [x] **3.2.5** CMP, CPX and CPY, zero page and absolute (`$C5 $E4 $C4 $CD $EC $CC`).
  - [x] **3.2.6** BIT, zero page and absolute (`$24 $2C`).
- [x] **3.3 — Zero-page indexed reads:** Add zero-page indexed read sequencing, including the base-page dummy read and 8-bit address wrap.
  **Gate:** Test both index registers where applicable, `$FF` wrap, and exact bus order.
  - [x] **3.3.1** Zero-page,X sequence with its dummy read and wrap, using LDA only (`$B5`).
  - [x] **3.3.2** Zero-page,Y with LDX, and LDY zero page,X (`$B6 $B4`).
  - [x] **3.3.3** AND, ORA, EOR and CMP zero page,X (`$35 $15 $55 $D5`).
- [x] **3.4 — Absolute indexed reads:** Add absolute,X and absolute,Y provisional-address sequencing, initially testing no-cross and cross cases with a representative load.
  **Gate:** Assert the extra read only on a crossing and the correct address on every cycle.
  - [x] **3.4.1** Absolute,X sequence with and without a page crossing, using LDA only (`$BD`).
  - [x] **3.4.2** LDA absolute,Y, LDX absolute,Y and LDY absolute,X (`$B9 $BE $BC`).
  - [x] **3.4.3** AND, ORA, EOR and CMP, absolute indexed (`$3D $39 $1D $19 $5D $59 $DD $D9`).
- [x] **3.5 — Indirect indexed reads:** Add `(zero-page,X)` and `(zero-page),Y` pointer-fetch templates, including zero-page pointer wrap and provisional reads.
  **Gate:** Test pointer wrap, indexed crossing/no-crossing, and exact traces.
  - [x] **3.5.1** `(zero-page,X)` sequence with pointer wrap, using LDA only (`$A1`).
  - [x] **3.5.2** `(zero-page),Y` sequence with and without a page crossing, using LDA only (`$B1`).
  - [x] **3.5.3** AND, ORA, EOR and CMP in both indirect modes (`$21 $31 $01 $11 $41 $51 $C1 $D1`).
- [x] **3.6 — Complete documented read families:** Apply the validated addressing templates to every documented read/load/logic/bit-test/compare encoding.
  **Gate:** Every encoding in scope has semantic and trace coverage; all previous tests pass.

### 4. Branches and indexed-read audit

- [x] **4.1 — Branch decision and same-page path:** Implement relative offset handling and all branch conditions, first for not-taken and same-page taken paths.
  **Gate:** Test all eight conditions, signed offsets, flags, and each cycle's read.
  - [x] **4.1.1** Relative operand fetch and a branch not taken, using BNE and BEQ (`$D0 $F0`).
  - [x] **4.1.2** Taken branch within the same page, for BNE and BEQ.
  - [x] **4.1.3** The other six branch conditions (`$10 $30 $50 $70 $90 $B0`).
- [x] **4.2 — Branch page crossing:** Add the wrong-page read and delayed target-PC update for taken branches crossing a page.
  **Gate:** Exact traces cover forward/backward crossing and non-crossing branches.
- [x] **4.3 — Read-template audit:** Exercise every indexed read encoding at page boundaries and confirm no dummy read is hidden or omitted.
  **Gate:** Table-driven tests validate per-encoding outcomes and relevant full traces.

### 5. Stores and read-modify-write

- [x] **5.1 — Basic stores:** Implement zero-page and absolute stores for `STA`, `STX`, and `STY`.
  **Gate:** Test exact writes, flags/register preservation, and bus trace for every encoding.
  - [x] **5.1.1** The write cycle, using STA zero page and absolute (`$85 $8D`).
  - [x] **5.1.2** STX and STY, zero page and absolute (`$86 $84 $8E $8C`).
- [x] **5.2 — Indexed stores:** Add indexed zero-page, absolute-indexed, indexed-indirect, and indirect-indexed store sequences with required provisional reads.
  **Gate:** Verify fixed cycles and dummy reads both with and without page crossing.
  - [x] **5.2.1** Zero-page indexed stores (`$95 $96 $94`).
  - [x] **5.2.2** STA absolute,X and absolute,Y (`$9D $99`).
  - [x] **5.2.3** STA in both indirect modes (`$81 $91`).
- [x] **5.3 — Non-indexed memory RMW:** Implement shifts/rotates and `INC`/`DEC` for accumulator, zero-page, and absolute forms.
  **Gate:** Bus trace proves read, old-value write, and new-value write are separate cycles.
  - [x] **5.3.1** Accumulator shifts and rotates (`$0A $4A $2A $6A`).
  - [x] **5.3.2** The read, write-old, write-new sequence, using ASL zero page only (`$06`).
  - [x] **5.3.3** LSR, ROL, ROR, INC and DEC zero page (`$46 $26 $66 $E6 $C6`).
  - [x] **5.3.4** The absolute forms of all six (`$0E $4E $2E $6E $EE $CE`).
- [x] **5.4 — Indexed memory RMW:** Add indexed RMW address templates and cover every applicable documented encoding.
  **Gate:** Exact cycle and double-write traces pass, including side-effectful test-bus writes.
  - [x] **5.4.1** Zero-page,X read-modify-write (`$16 $56 $36 $76 $F6 $D6`).
  - [x] **5.4.2** Absolute,X read-modify-write (`$1E $5E $3E $7E $FE $DE`).

### 6. Arithmetic and implied instructions

- [x] **6.1 — Register transfers and flags:** Implement transfer, register increment/decrement, flag set/clear, and official `NOP` operations with implied-cycle reads.
  **Gate:** Every encoding has semantic and bus-cycle coverage.
  - [x] **6.1.1** TAX, TAY, TXA and TYA (`$AA $A8 $8A $98`).
  - [x] **6.1.2** TSX and TXS (`$BA $9A`).
  - [x] **6.1.3** INX, INY, DEX and DEY (`$E8 $C8 $CA $88`).
  - [x] **6.1.4** Flag set and clear instructions (`$18 $38 $58 $78 $D8 $F8 $B8`).
- [x] **6.2 — Binary ADC/SBC:** Implement binary arithmetic and comparison edge cases, preserving unrelated status bits.
  **Gate:** Focused tests cover carry, borrow, overflow, and N/Z.
  - [x] **6.2.1** Binary ADC immediate (`$69`).
  - [x] **6.2.2** Binary SBC immediate (`$E9`).
  - [x] **6.2.3** ADC and SBC in the other addressing modes (`$65 $75 $6D $7D $79 $61 $71 $E5 $F5 $ED $FD $F9 $E1 $F1`).
- [x] **6.3 — NMOS decimal arithmetic:** Implement NMOS decimal ADC/SBC; do not apply CMOS extra-cycle rules. ARR is implemented and tested with the undocumented instruction group in step 8.3, not as groundwork here.
  **Gate:** Local valid/invalid-BCD vectors pass; run Bruce Clark tests if available and report exact status.
  - [x] **6.3.1** NMOS decimal ADC.
  - [x] **6.3.2** NMOS decimal SBC.

### 7. Control flow, stack, interrupts, and pins

- [x] **7.1 — Stack push/pull:** Implement `PHA`, `PHP`, `PLA`, and `PLP` with stack-page dummy accesses and correct B/U handling.
  **Gate:** Exact traces and pushed/pulled status-image tests pass.
  - [x] **7.1.1** PHA and PHP (`$48 $08`).
  - [x] **7.1.2** PLA and PLP (`$68 $28`).
- [x] **7.2 — Jumps and subroutines:** Implement `JMP` absolute/indirect, the NMOS indirect-page wrap, `JSR`, and `RTS`.
  **Gate:** Assert every bus cycle, stack ordering, and return address.
  - [x] **7.2.1** JMP absolute (`$4C`).
  - [x] **7.2.2** JMP indirect with the page wrap (`$6C`).
  - [x] **7.2.3** JSR (`$20`).
  - [x] **7.2.4** RTS (`$60`).
- [x] **7.3 — BRK and RTI:** Implement software interrupt entry and return distinctly from hardware interrupts.
  **Gate:** Verify stack contents, status image, vectors, and full cycle traces.
  - [x] **7.3.1** BRK (`$00`).
  - [x] **7.3.2** RTI (`$40`).
- [x] **7.3a — Optional netlist comparison:** Add an opt-in harness that runs the same program and input-line changes on [perfect6502](https://github.com/mist64/perfect6502) and on this core, and compares every bus cycle. It can change IRQ, NMI, RDY, SO and RESET at chosen cycles. Keep perfect6502 outside the repository: its netlist data is CC BY-NC-SA 3.0 (non-commercial), so none of it is vendored or linked into the library; default builds neither require nor download it.
  **Gate:** Reset and documented-instruction traces match, or each difference is explained and recorded; default configure/build/CTest still works offline without it. Record the upstream commit.
  - [x] **7.3a.1** Build the harness and compare the reset sequence.
  - [x] **7.3a.2** Compare documented-instruction traces.
  - [x] **7.3a.3** Change input lines at chosen cycles.

  Result (perfect6502 `09fc542`, `tests/test_perfect6502.c`): the reset sequence, RES during a program, 16 programs for each documented opcode, random RDY and a masked IRQ match on every bus cycle. The one difference found, the address of a held read before its high byte is fixed, was resolved in 7.5.1. SO matched after 7.5.3, whose random programs also change SO at random. Since 7.4 the harness also compares SYNC (except during reset, where the chip raises it on the first read and the core reports a dummy read) and runs random programs with IRQ, NMI and RDY changing at random; IRQ and NMI change between the clock phases too, and only after reset, as §11.2 ignores edges during it. RDY must change between the netlist's two clock phases to mean what `m6502_set_rdy_line` means before a tick.

  Steps 7.4, 7.5 and 10.3 also compare their interrupt, RDY and SO cases with this harness when it is available, and record unavailability otherwise. One netlist does not settle unstable-opcode behavior, which varies between chips.
- [x] **7.4 — IRQ/NMI sequencing:** Implement hardware entry, NMI edge latch/priority, IRQ level behavior, polling points, and documented vector selection/hijack behavior.
  **Gate:** Bus traces and boundary-cycle tests cover polling latency and vector reads.
  - [x] **7.4.1** IRQ entry sequence, taken between instructions.
  - [x] **7.4.2** IRQ polling points, including the delayed effect of CLI, SEI and PLP.
  - [x] **7.4.3** NMI edge latch, entry and priority over IRQ.
  - [x] **7.4.4** Polling during branches.
  - [x] **7.4.5** NMI and IRQ vector hijacking of BRK and each other.
- [x] **7.5 — RDY and SO:** Implement held read-cycle behavior and SO falling-edge V behavior.
  **Gate:** RDY repeats instruction and reset reads but not writes; SO tests cover active edge and no extra cycle.
  - [x] **7.5.1** RDY on every read cycle of the implemented sequences.
  - [x] **7.5.2** Writes proceeding while RDY is low.
  - [x] **7.5.3** SO falling edge setting V.
- [x] **7.6 — Control-sequence regression:** Re-run reset, interrupt, stack, and control-flow traces together.
  **Gate:** All sequences pass with no boundary simplifications or regressions.
- [x] **7.7 — Official opcode audit:** Review all 151 documented encodings for metadata, length, state effects, cycles, and trace fixtures after control-flow behavior is available.
  **Gate:** Every documented encoding has an explicit passing local test before undocumented semantics begin.

### 8. Stable undocumented instructions

- [x] **8.1 — Composite RMW group:** Implement `SLO`, `RLA`, `SRE`, and `RRA` atop verified RMW cycles.
  **Gate:** Every encoding is tested; bus trace includes both writes and semantic operation order.
  - [x] **8.1.1** SLO (`$07 $17 $0F $1F $1B $03 $13`). All seven match SingleStepTests (10,000 cases each) and perfect6502.
  - [x] **8.1.2** RLA (`$27 $37 $2F $3F $3B $23 $33`). All seven match SingleStepTests (10,000 cases each) and perfect6502.
  - [x] **8.1.3** SRE (`$47 $57 $4F $5F $5B $43 $53`). All seven match SingleStepTests (10,000 cases each) and perfect6502.
  - [x] **8.1.4** RRA (`$67 $77 $6F $7F $7B $63 $73`). All seven match SingleStepTests (10,000 cases each) and perfect6502, which also showed that its V overwrites an SO edge in the first write cycle.
- [x] **8.2 — Compare/increment RMW group:** Implement `DCP` and `ISC`/`ISB`.
  **Gate:** Every encoding has state/flag tests and exact RMW trace.
  - [x] **8.2.1** DCP (`$C7 $D7 $CF $DF $DB $C3 $D3`). All seven match SingleStepTests (10,000 cases each) and perfect6502.
  - [x] **8.2.2** ISC (`$E7 $F7 $EF $FF $FB $E3 $F3`). All seven match SingleStepTests (10,000 cases each) and perfect6502.
- [x] **8.3 — Combined register and immediate group:** Implement stable `LAX`, `SAX`, `ANC`, `ALR`, `ARR`, `AXS`, and `$EB` SBC alias. Defer silicon-sensitive LAS (`$BB`) to step 9.2.
  **Gate:** Test every stable encoding and semantic alias; cover ARR's NMOS decimal behavior as specified.
  - [x] **8.3.1** LAX (`$A7 $B7 $AF $BF $A3 $B3`). Matches SingleStepTests and perfect6502.
  - [x] **8.3.2** SAX (`$87 $97 $8F $83`). Matches SingleStepTests and perfect6502.
  - [x] **8.3.3** ANC and ALR (`$0B $2B $4B`). Match SingleStepTests. perfect6502 loses the AND, so it is compared with `#$FF` only.
  - [x] **8.3.4** ARR, binary and decimal (`$6B`). Matches SingleStepTests; perfect6502, with `#$FF` only, confirms the decimal correction and SO timing.
  - [x] **8.3.5** AXS and the SBC alias (`$CB $EB`). Match SingleStepTests and perfect6502.
- [x] **8.4 — Unofficial NOPs:** Implement each unofficial NOP encoding according to its addressing form and bus accesses.
  **Gate:** Every byte is covered; operand and dummy reads are verified rather than replaced by PC skips.
  - [x] **8.4.1** Implied NOPs (`$1A $3A $5A $7A $DA $FA`). Match SingleStepTests and perfect6502.
  - [x] **8.4.2** Immediate NOPs (`$80 $82 $89 $C2 $E2`). Match SingleStepTests and perfect6502.
  - [x] **8.4.3** Zero-page and zero-page,X NOPs (`$04 $44 $64 $14 $34 $54 $74 $D4 $F4`). Match SingleStepTests and perfect6502.
  - [x] **8.4.4** Absolute and absolute,X NOPs (`$0C $1C $3C $5C $7C $DC $FC`). Match SingleStepTests and perfect6502.

### 9. Unstable instructions and JAM

- [x] **9.1 — Configurable immediate instability:** Apply the `unstable_magic` setting from step 1.2 in the canonical XAA/LXA formulas.
  **Gate:** Test `$EE`, `$00`, `$FF`, and an intermediate value for both immediate opcodes.
  - [x] **9.1.1** XAA (`$8B`). Matches SingleStepTests with `$EE`, and perfect6502 with `$00`.
  - [x] **9.1.2** LXA (`$AB`). Matches SingleStepTests with `$EE`, and perfect6502 with `$00`.
- [x] **9.2 — Silicon-sensitive LAS:** Implement `$BB` LAS using `A = X = SP = memory_value & old_SP`, setting N/Z and preserving other flags.
  **Gate:** Verify the exact bus trace, result and flag behavior; report that physical parts may differ.
  **Result:** matches SingleStepTests. perfect6502 `09fc542` leaves SP unchanged for `LAS`, so it is not compared there.
- [x] **9.3 — High-byte-masked stores:** Implement AHX/TAS/SHX/SHY data masking and page-cross address corruption using the specified latches.
  **Gate:** Each encoding has crossing and non-crossing bus/data tests.
  - [x] **9.3.1** SHX and SHY (`$9E $9C`). Match SingleStepTests, and perfect6502 with RDY high.
  - [x] **9.3.2** AHX (`$9F $93`). Match SingleStepTests, and perfect6502 with RDY high.
  - [x] **9.3.3** TAS (`$9B`). Matches SingleStepTests, and perfect6502 with RDY high.
  **Revised** (2026-12-21, commit `a3309e9`): when RDY held the read before the write, the value is now stored unmasked, as `SPECS.md` §4.5 describes; before, the mask always applied. The notes above and the results of 9.3 to 12.3 are for the earlier behavior. That commit left the harness running these four opcodes with RDY high, and a scratch run with RDY enabled still showed `$93`, `$9B` and `$9E` differing: after a held dummy read the netlist repeats the read at the masked address, where the core used the unmasked fixed one (the write itself matched). Fixed in `tick_indexed_access` with `masked_address`; the harness now runs these opcodes with RDY too, and `test_masked_stores_after_an_rdy_stall` checks the repeated read.
- [x] **9.4 — JAM state:** Implement all 12 JAM/KIL bytes; each locked tick follows the `SPECS.md` §10.7 read sequence through the bus callback and reports JAM access metadata. Implement reset recovery and IRQ/NMI immunity.
  **Gate:** Test each opcode and every state-transition requirement.
  - [x] **9.4.1** Entering JAM and the locked reads (`$02 $12 $22 $32 $42 $52 $62 $72 $92 $B2 $D2 $F2`). Match SingleStepTests and perfect6502.
  - [x] **9.4.2** Reset recovery, interrupt immunity and wrapper behavior while jammed.

### 10. Exhaustive compatibility validation

- [x] **10.1 — Full SingleStepTests run:** Run the step 2.5 runner over all non-empty applicable vectors for all 256 opcodes, and record empty/missing opcode files and other exclusions.
  **Gate:** Record upstream commit, dataset version, command, and results; retain local regression tests for uncovered behavior.
  **Result** (2026-12-20, core commit `f08c6cc`, Apple clang 21.0.0, `SingleStepTests/65x02` dataset `6502/v1` at commit `2f6980a2d95757486c7bee24355c360e40e2a224`): 256 of 256 opcode files pass, 10,000 cases each (2,560,000), in Release and in a strict sanitizer Debug build. No file is empty or missing and no case is skipped.
  Not compared: the access kind of a cycle, beyond whether it is an opcode fetch, and P's U and B bits, which are normalized. The vectors use the default `unstable_magic` only, and drive no reset, IRQ, NMI, RDY or SO. The local tests cover those and pass in a default offline build, as `ctest --test-dir build` runs them.
- [x] **10.2 — External functional suites:** Run available Klaus Dormann, decimal, interrupt, and Tom Seddon tests without making external assets mandatory.
  **Gate:** Record exact commands, versions, pass/fail counts, and unavailable suites.
  **Result** (2026-12-20, Apple clang 21.0.0, ca65 V2.18, Klaus Dormann commit `7954e2d`): Functional (96,241,412 cycles), decimal (53,953,873) and interrupt (2,962) pass, 3 of 3, in Release and in a strict sanitizer Debug build. The interrupt test's "unexpected B-flag!" and "lost an interrupt" checks are replaced by NOPs: unchanged, the core and perfect6502 `09fc542` stop at the same one (`$075C`, then `$06F3`). Rerun at core commit `d10daac`, with all 256 opcodes implemented: the same 3 of 3, with the same cycle counts, in Release and in the sanitizer build.
  **Tom Seddon** (2026-12-20, `tom-seddon/6502-tests` commit `6ecccbf`, `releases/6502-tests-generic.20221022T231937.dat`, git blob `3f1f578`): 60 of 60 tests pass (1,932,445,084 cycles), in Release and in the sanitizer build. They cover decimal `ADC` and `SBC` and the stable undocumented opcodes, `LAS` included, but not `XAA`, `LXA`, the masked stores or JAM. The suite's consistency tests (`6502-consistency-tests.s65`) and BBC Micro build need 64tass and Acorn hardware and were not run.
  **Test images of fake6502** (2026-12-21, the `tests` directory of the fake6502 checkout in `../emu6502/fake6502-master`, BSD-2-Clause; the Lorenz suite in it is Wolfgang Lorenz's): 73 of 73 pass in Release with the default `unstable_magic`: the 64 Lorenz programs for the undocumented opcodes (`ANE`, `LXA`, `SHA`, `SHX`, `SHY`, `TAS` and `LAS` among them), Bird, ttl6502, the Visual6502 decimal test, Piotr Fusik's decimal and `LAS` tests, Avery Lee's three and AllSuiteA. They run on the `m6502_klaus` runner with the entry and trap addresses of that project's `test.c` (`tests/images.cmake`). They check `LAS`, `ANC`, `ALR`, `ARR`, `XAA` and `LXA` beyond what the netlist could (step 10.3), against programs written for real chips. They are no replacement for a hardware comparison: they pass or fail as whole programs, and fake6502's author picked their trap addresses for a profile that may differ from other chips.
- [x] **10.3 — Full bus-trace audit:** Correct mismatches and add regressions for every discovered defect across all 256 encodings, control inputs, and bus templates.
  **Gate:** No unexplained stable-opcode mismatch; unstable differences follow the documented profile.
  **Result** (2026-12-20, Apple clang 21.0.0, perfect6502 commit `09fc542877a84318291aa42dab143a3e2c3db974`): `m6502_perfect6502 --sweep`, Release: 127,260 programs, 0 opcodes differ. It covers every opcode but `LAS`, three register and memory states each, with IRQ, NMI, SO or RDY changing at each cycle from three before the fetch to ten after it, alone, under random RDY, or NMI while IRQ is held. No core defect was found; the differences seen on the way came from the harness. `test_reset_at_every_cycle` covers reset in any cycle of all 256 opcodes, against a freshly initialized CPU rather than the chip, as the API does not model the RES pin's timing (§6.4).
  Netlist limits, not compared there: `LAS`; `ANC`, `ALR` and `ARR` only with operand `$FF`; `XAA` and `LXA` only with magic `$00`. SingleStepTests and the local tests cover these.
- [x] **10.4 — Debug and Release validation:** Run complete local Debug and Release configure/build/CTest flows and sanitizers where supported.
  **Gate:** Record actual results; do not report full compatibility if any acceptance criterion remains open.
  **Result** (2026-12-20, core commit `7599cfa`, macOS, arm64, Apple clang 21.0.0, CMake 4.5.2): six configurations, each configured, built and tested from an empty directory: Debug, Release, and Debug with `-DM6502_STRICT_WARNINGS=ON -DM6502_SANITIZE=ON`, each once offline by default and once with the four external directories of steps 2.5, 7.3a and 10.2. Every run passed with no warnings and no sanitizer report: 1 of 1 test by default, 8 of 8 with the external suites (SingleStepTests, Klaus assemble and three tests, Seddon, perfect6502). The `--sweep` of step 10.3 was not part of these runs.
  Full compatibility is not claimed: `SPECS.md` §19 criterion 10 is open, as the flat-memory example of step 12.1 does not exist. Step 12.3 reports every criterion.

### 11. Developer diagnostics

- [x] **11.1 — Cycle trace utility:** Add a compact, caller-buffer-based formatter for cycle and CPU diagnostic state.
  **Gate:** Tests validate fields, bounds, and that formatting does not mutate execution.
- [x] **11.2 — Disassembler:** Add side-effect-safe disassembly for all opcode metadata using optional `peek`; return an explicit error if it is absent, never fall back to `read`.
  **Gate:** Test each addressing form, unofficial/JAM/unstable labels, output bounds, and absence of execution reads.
  - [x] **11.2.1** Disassemble implied, accumulator, immediate and zero-page forms, including the missing-`peek` error.
  - [x] **11.2.2** The remaining addressing forms and the unofficial, JAM and unstable labels.

### 12. Example and release readiness

- [x] **12.1 — Flat-memory example:** Add caller-owned memory and callbacks, reset-vector setup, cycle-by-cycle execution, and a peripheral tick counter.
  **Gate:** Example runs using only the public API without modifying library memory ownership.
  **Result** (2026-12-20): `examples/flat_memory.c`, built as `m6502_example_flat_memory`, includes only `m6502.h` and the C library. It runs under CTest and passes in Debug, Release and the strict sanitizer build: sum 55 after 127 cycles.
- [x] **12.2 — Documentation consistency:** Update README and public API docs to match the delivered behavior; keep `SPECS.md` normative and avoid duplicate reference documents.
  **Gate:** Build/run instructions and API statements match the validated implementation.
  **Result** (2026-12-20, Apple clang 21.0.0): README and the comments in `m6502.h` were checked against the source. Every command in the README ran as written, apart from the external data paths, in a clean copy of the tracked files: all builds and tests passed with no warnings (9 of 9 with every external directory set), and `--sweep` in its Release build reported 0 of 127,260 programs differing. A scratch project using the README's `add_subdirectory` lines built and ran.
- [x] **12.3 — Final hardening and review:** Run clean Debug/Release and available sanitizer checks; inspect portability, allocation, input validation, and all 256 opcode entries.
  **Gate:** Report acceptance criteria individually as met or outstanding, plus remaining compatibility limitations.
  **Result** (2026-12-20, macOS, arm64, Apple clang 21.0.0).
  Checks: clean Debug, Release and strict sanitizer builds, offline (2 of 2) and with every external suite (9 of 9), with no warnings. The core also compiles with `-Wsign-conversion`, `-Wcast-qual`, `-Wmissing-prototypes`, `-Wundef` and `-Wvla` as errors. `clang --analyze` reports one false positive, in `tests/test_main.c`. No allocation: the library's only external calls are `memcpy`, `snprintf`, `strlen` and the stack protector. Every public function returns the documented error for null, uninitialized and too-small arguments. All 256 table entries agree with the SingleStepTests vectors on cycle counts (JAMs excluded) and on operand bytes read (`BRK` and JAMs excluded). Fixed: C++ programs could not link, as `m6502.h` had no `extern "C"`; after that fix the builds were rebuilt and retested without Seddon and perfect6502.

  | `SPECS.md` §19 criterion | Status | Evidence |
  |---|---|---|
  | 1. Dependency-free C17 static library | Met | The build and the symbol list above |
  | 2. Original NMOS 6502 | Met | NMOS test data throughout |
  | 3. All 256 opcodes explicit and tested | Met | SingleStepTests 256 of 256, local table check and reset test |
  | 4. 151 documented, 105 undocumented | Met | Table counted and checked against a second copy |
  | 5. One tick, one cycle, one bus access | Met | Every vector cycle compared; reset, RDY and JAM tests |
  | 6. Bus traces match the reference | Met | SingleStepTests, and the step 10.3 sweep within its limits |
  | 7. Reset, IRQ, NMI, BRK, RTI, JAM | Met | Local tests, netlist comparison, Klaus interrupt test (two checks skipped) |
  | 8. Decimal mode and NMOS quirks | Met | Exhaustive local test, Klaus decimal, Seddon |
  | 9. Unstable profile and its limits | Met | Tests under several magic values; `README.md` |
  | 10. Flat-memory example | Met | Step 12.1 |
  | 11. Debug and Release pass; external status documented | Met | This result and steps 10.1 to 10.4 |
  | 12. No transistor-level or universal claim | Met | `README.md` Limits |

  Rerun on `a3309e9` (2026-12-21), which changed the masked stores after RDY stalls and other behavior: Release with every external suite 9 of 9 and strict sanitizer build 2 of 2, no warnings. The masked-store fix in 9.3 then made the sweep cover those opcodes with RDY: Release `--sweep`, 128,520 programs, 0 opcodes differ; Release with every external suite 9 of 9, strict sanitizer build 2 of 2, no warnings. The monitor app's tests were not rerun.

  All 12 criteria are met. The limitations are the open limits under Status, and that `m6502_reset` abstracts the RES pin.

### 13. macOS app (optional)

A SwiftUI app for writing, assembling and running 6502 programs. It lives in a separate repository and uses only the public API, so the library stays C17 with no dependencies. It targets macOS only and is not part of the completion rule below. Start after step 12.

Step 13, with the library steps 11.1 and 11.2 it uses, was done early, after step 7.7, to make the core easier to try. The app is in `../mos65xx-monitor`.

- [x] **13.1 — Machine and execution controls:** Link the library, define a flat 64 KB machine with a text output address and a key input address, and load a raw binary at a chosen address. Add reset, run, pause, instruction and cycle stepping, registers and a memory view. Emulation runs off the main thread with one owner for the CPU instance.
  **Gate:** A sample binary loads, runs, produces its output and can be paused and stepped; machine tests pass without the UI.
  - [x] **13.1.1** App project that links the library, resets the CPU, steps it and shows registers.
  - [x] **13.1.2** The 64 KB machine with its text output and key input addresses, with tests.
  - [x] **13.1.3** Loading a binary and the memory view.
  - [x] **13.1.4** Run and pause with emulation off the main thread.
- [x] **13.2 — Editor and assembly:** Edit source files and assemble them by running `ca65` and `ld65` from a local cc65 install, then load the result. Show assembler and linker errors with their source lines, and report a missing tool clearly.
  **Gate:** A sample program goes from source to output; syntax errors and a missing `ca65` are both reported without crashing.
  - [x] **13.2.1** Run `ca65` and `ld65` on a source file and load the result.
  - [x] **13.2.2** The source editor.
  - [x] **13.2.3** Assembler and linker errors shown on their lines.
- [x] **13.3 — Debugger views:** Add disassembly (step 11.2), the cycle trace (step 11.1), breakpoints, and IRQ, NMI and RDY controls.
  **Gate:** Breakpoints stop on the expected opcode fetch, and the trace matches the core's per-cycle information.
  - [x] **13.3.1** Disassembly view.
  - [x] **13.3.2** Breakpoints.
  - [x] **13.3.3** Cycle trace view.
  - [x] **13.3.4** IRQ, NMI and RDY controls.

## Completion rule

The project is complete only when all steps are either validated or explicitly recorded as incomplete, and the acceptance criteria in `SPECS.md` are satisfied. Completing a planning step or a subset of opcodes is not evidence of full cycle accuracy.
