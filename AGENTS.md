# AGENTS.md — Claude Code Instructions

## 1. Mission

Build the reusable NMOS MOS 6502 CPU emulator defined by `SPECS.md`. The library is written in ISO C17, built with CMake, has no runtime dependencies, and is intended to be embedded in a future fantasy console.

The two central requirements are non-negotiable:

1. **Cycle-accurate bus execution:** the CPU advances one clock cycle per `m6502_tick` call and performs the corresponding bus transaction during that call.
2. **Complete opcode coverage:** implement all 256 opcode bytes, including all 105 undocumented NMOS encodings.

Do not regress to instruction-at-a-time execution with reported cycle totals. Do not reject undocumented opcodes as unsupported.

## 2. Source of truth

`SPECS.md` is the normative definition of processor behavior, compatibility profile, public API semantics, cycle model, bus contract, opcode coverage, tests, and acceptance criteria.

When a task prompt conflicts with `SPECS.md`, follow `SPECS.md` and call out the conflict before changing the implementation. When a source comment conflicts with the specification, the specification wins and the comment must be corrected.

`PROMPTS.md` defines the broad implementation phase order; `PLAN.md` divides those phases into review-sized steps. Implement only one `PLAN.md` step per user turn unless the user explicitly authorizes otherwise, then stop for review before proceeding. Do not silently start later steps or mark phases/steps complete without validation.

If the specification leaves a hardware detail unresolved, research reliable NMOS references and cycle-trace tests, document the evidence and chosen behavior, and ask only when the decision materially changes the compatibility target. Do not invent bus sequences.

## 3. Project constraints

- Language: ISO C17. No C++.
- Build: CMake; keep compiler extensions disabled where supported.
- Library: static library named `m6502`.
- Runtime dependencies: none.
- CPU core: no dynamic allocation and no owned 64 KB memory array.
- Memory: caller-owned external bus callbacks.
- State: instance-local; no mutable global CPU state.
- Host: do not add a graphics framework, audio framework, UI toolkit, or fantasy-console hardware to this repository.
- Portability: GCC and Clang first; keep MSVC-compatible C17 code where practical.
- Testing: local C tests and CTest must work offline.
- File layout: start with one public header (`include/m6502.h`) and two production source files (`src/m6502.c` and `src/opcodes.c`).

### Compact-codebase rule

This is a small CPU library, not a general emulator framework. Keep the cycle sequencer, bus operations, addressing logic, instruction semantics, interrupt handling, and reset handling together in `src/m6502.c`, organized with section comments and `static` helpers. Keep the 256-entry declarative opcode table in `src/opcodes.c`. Do not create separate files for registers, flags, addressing modes, instruction families, interrupts, reset, or bus operations. Do not create separate public headers for these concepts. Keep tests in a few cohesive files rather than nested directories per feature. Add a source/header only when a concrete maintenance or compilation need exists; explain that need in the implementation report.

A separate `src/debug.c` is acceptable only if the disassembler and trace utilities become substantial. Do not create separate disassembler, trace, or formatting modules. Avoid duplicate architecture/instruction-set/testing documents that repeat `SPECS.md`.

## 4. Mandatory execution architecture

### 4.1 One tick equals one cycle

`m6502_tick` is the primitive operation. On each call for a valid initialized CPU:

- Advance exactly one CPU clock cycle.
- Perform exactly one read or write callback, including reset, RDY-held, and JAM cycles.
- Update only the CPU state transitions belonging to that cycle.
- Increment the cumulative cycle counter by exactly one.
- Return diagnostic cycle information and an explicit tick result.

A cycle must not perform two or more bus callbacks. If an instruction needs six bus operations, its work must span six calls to `m6502_tick`.

### 4.2 Micro-operation state machine

Use explicit persistent microstate: current instruction/opcode, current microstep, temporary operand/address/data latches, and interrupt/reset sequencing state. The exact internal representation is up to the implementation, but it must be understandable and testable.

Do not:

- Fetch all instruction bytes in one call.
- Resolve an entire address using multiple hidden bus reads inside one helper.
- Execute the complete instruction at opcode fetch and then wait out the remaining cycles.
- Replace dummy reads with idle counters.
- Collapse the two NMOS RMW writes into one final write.
- Let the disassembler or test code modify execution state.

### 4.3 Bus fidelity

The callbacks must see the complete ordered read/write sequence, including dummy accesses. Dummy reads can trigger memory-mapped device side effects and therefore are real bus operations. The `peek` callback is debugger-only and must never be used by instruction execution.

Use bus-spy tests to prove transaction order. Final register and RAM state alone is not adequate evidence of cycle accuracy.

### 4.4 Complete opcode map

The opcode table must have 256 initialized entries. Every byte value has a documented or undocumented instruction behavior. Keep the 151/105 classification accurate. Implement all unofficial NOP addressing variants and the 12 JAM/KIL values. Do not map unofficial opcodes to generic NOPs unless that byte is specifically one of the unofficial NOP encodings.

Unstable opcodes must use the canonical configurable profile in `SPECS.md`; document the magic value and page-crossing address behavior. Do not claim all physical NMOS revisions behave identically.

## 5. Working method

For each requested review-sized step:

1. Read the relevant specification sections and existing implementation before editing.
2. State a short implementation plan and list the affected files.
3. Implement the smallest coherent slice that satisfies the phase.
4. Add or update tests alongside the implementation.
5. Build and run the relevant tests.
6. Run focused tests for each review-sized step; run the full local suite at the phase gate before declaring that phase complete.
7. Update documentation only when behavior/API actually changes.
8. Report exact commands and observed results; do not invent passing test results.

Do not rewrite working code unnecessarily. Preserve public API compatibility unless the active phase explicitly changes it and the specification is updated in the same change.

## 6. Engineering standards

### 6.1 C conventions

- Use explicit fixed-width integer types from `<stdint.h>`.
- Use `bool` from `<stdbool.h>` for boolean values.
- Use `size_t` for object/buffer sizes and `uint64_t` for cycle counts.
- Use `static` for translation-unit-private functions and data.
- Keep the single public header self-contained and use a consistent include guard.
- Use `const` for read-only inputs.
- Return explicit error/result enums for public operations.
- Avoid macros for behavior that is clearer as a function or enum.

### 6.2 Arithmetic and portability

- Avoid signed overflow and undefined shifts.
- Implement 8-bit and 16-bit wraparound explicitly using unsigned types.
- Do not rely on host endianness, packed structs, unaligned reads, or aliasing tricks.
- Use intermediate integer widths carefully for ADC/SBC, decimal correction, address calculation, and branch displacement.
- Keep all externally visible behavior deterministic under the configured compatibility profile.

### 6.3 CPU semantics

- Stored status P keeps U set and B clear; synthesize B/U correctly for pushed bytes.
- Keep NMOS decimal-mode behavior distinct from CMOS 65C02 behavior.
- Preserve the NMOS indirect JMP page-wrap bug.
- Keep documented BRK and hardware IRQ/NMI entry distinct.
- Preserve stack ordering and dummy bus activity.
- Treat JAM as a CPU state, not an unsupported opcode or ordinary NOP.
- Test every undocumented family, including unstable behavior and aliases.

### 6.4 Timing and bus sequencing

- One tick, one cycle.
- One normal bus transaction per cycle.
- All bus accesses must occur at the appropriate microstep.
- Indexed reads/stores must expose provisional-address reads correctly.
- Branches must expose taken and wrong-page dummy reads.
- Memory RMW must expose read, old-value write, and new-value write on separate cycles.
- Interrupt polling and reset sequencing must be cycle-based.
- RDY read-cycle stalls and SO edge behavior must be implemented and tested, not reduced to instruction-count adjustments.
- `m6502_run` must never exceed the requested cycle budget.
- A helper must not conceal additional cycles by invoking the bus multiple times.

When uncertain about a bus sequence, consult the cycle-level test corpus and credible NMOS references. Record the evidence in a focused test, not only a comment.

## 7. Testing requirements

Every new instruction implementation must include:

- Expected final registers/flags/memory.
- Exact cycle count.
- Ordered bus trace for its addressing/cycle template.
- Page-crossing or wraparound tests where relevant.
- A regression test for every bug found.

For opcode-table work, test all 256 values and assert the 151/105 classification. For undocumented opcodes, add coverage for every encoding, not just one representative per mnemonic. The silicon-sensitive set is `$8B`, `$93`, `$9B`, `$9C`, `$9E`, `$9F`, `$AB`, and `$BB`; memory-addressed `LAX` opcodes are stable. Test `LAS` under the deterministic profile in `SPECS.md`, all configured magic values for XAA/LXA, and high-byte-store page-crossing cases.

Use independent test sources where licensing and availability allow:

- SingleStepTests/65x02 for per-instruction state and bus activity.
- Klaus Dormann's 6502 functional/decimal/interrupt tests.
- Tom Seddon's undocumented opcode tests.

Do not check in external assets or copy external implementation code without reviewing its license. External test suites may be optional, but report clearly whether they were run.

## 8. Build and validation workflow

Use CMake and CTest. The project must build offline.

Typical validation commands (adapt only if the project defines different build-directory names):

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel
ctest --test-dir build --output-on-failure

cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --parallel
ctest --test-dir build-release --output-on-failure
```

Where available, run AddressSanitizer and UndefinedBehaviorSanitizer builds. Do not claim a configuration passed unless the command ran successfully and its output was checked.

## 9. Scope control

Do not add these unless explicitly requested:

- A GUI, monitor, assembler, game editor, or game runtime.
- Video/audio/input device implementations.
- A full C64, NES, Apple II, or other existing machine.
- 65C02, 6510, 2A03, or other processor variants.
- Transistor-level or analog circuit simulation.
- DMA or extra chip pins beyond the explicitly specified IRQ/NMI/RDY/SO control inputs.
- JIT compilation, scripting, plugin systems, or premature optimization.

A future fantasy console should consume this library through its public API and own its own machine bus/peripherals.

## 10. Documentation expectations

- `SPECS.md` remains the normative behavior/API specification.
- `PROMPTS.md` remains the broad phase guide; `PLAN.md` remains the review-sized step plan.
- `README.md` covers build, tests, API entry points, and example use.
- Do not create `docs/architecture.md`, `docs/instruction-set.md`, or `docs/testing.md` by default; those would duplicate the specification. Add a focused document only when it contains non-duplicative information that is useful to maintainers.
- State clearly that cycle accuracy means cycle-by-cycle bus behavior for the selected NMOS profile, not transistor-level simulation or universal die-revision identity.

When public behavior changes, update the API documentation and tests in the same phase.

## 11. Completion report

At the end of each review-sized step, report:

- **Implemented:** behavior and API delivered.
- **Files changed:** source, test, and documentation files.
- **Validation:** exact configure/build/test commands and observed results.
- **Bus-trace coverage:** which cycle sequences/opcode families were validated.
- **Known limitations:** unresolved defects or deliberate compatibility approximations.
- **Next step:** identify the next pending item in `PLAN.md`; do not start it without authorization.

At phase gates, also report the full local suite results. Stop after every step for user review and approval before continuing.

Never claim full cycle compatibility until the required per-cycle tests and 256-opcode acceptance criteria in `SPECS.md` have been validated.
