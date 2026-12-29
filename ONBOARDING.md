# Onboarding: how the code works

A walk through every structure and function, for someone about to read or change the code. It covers the whole library as built: all 256 opcodes, reset, IRQ, NMI, RDY and SO, snapshots and the diagnostics. `SPECS.md` defines the intended behavior and `PLAN.md` the order of work; neither is repeated here.

Update the matching section when you change a function or type.

## The one idea

A real 6502 does exactly one bus access every clock cycle. The library mirrors that:

> One call to `m6502_tick` = one CPU cycle = one call to your `read` or `write` callback.

No function runs a whole instruction in one go. Between ticks, everything the CPU needs in order to continue is stored in `m6502_t`, mainly `opcode` and `step`.

```text
m6502_tick
  ├─ reset pending?   → tick_reset           (7 cycles)
  ├─ jammed?          → tick_jam             (one read per tick, until reset)
  ├─ step == 0?       → tick_fetch           (cycle 1 of every instruction)
  │                    (an IRQ or NMI that is due starts the BRK sequence here)
  └─ otherwise, by the opcode table's operation and addressing mode:
        immediate            → tick_immediate        (cycle 2)
        zero page            → tick_zeropage         (from cycle 2)
        absolute             → tick_absolute         (from cycle 2)
        zero page,X or ,Y    → tick_zeropage_indexed (from cycle 2)
        absolute,X or ,Y     → tick_absolute_indexed (from cycle 2)
        (zero page,X)        → tick_indexed_indirect (from cycle 2)
        (zero page),Y        → tick_indirect_indexed (from cycle 2)
        branches             → tick_branch           (cycles 2 to 4)
        implied, shifts on A → tick_implied          (cycle 2)
        PHA PHP / PLA PLP    → tick_push / tick_pull (cycles 2 to 3 or 4)
        JMP                  → tick_jump             (cycles 2 to 3 or 5)
        JSR                  → tick_jsr              (cycles 2 to 6)
        RTS RTI              → tick_return           (cycles 2 to 6)
        BRK                  → tick_brk              (cycles 2 to 7)
                                  every tick_* reads through read_cycle
                                  and writes through write_cycle
  then, outside reset   → poll_interrupts
```

Stores, shifts, increments and decrements use the same function as the reads of their addressing mode. Which of them an opcode is decides what happens at the effective address, so the cycle counts depend on it.

## A worked example: `LDA $1234,X`

The bytes `BD 34 12` are at `$8002`, and X is `$22`. The table is what the library does on each tick, the same as a bus trace of it. Each row says which function runs and the value of `cpu->step` once the tick is over, which is what the next tick starts from.

| Tick | Bus access | Runs | After the tick |
|---|---|---|---|
| 1 | read `$8002`, opcode fetch, gets `$BD` | `run_cycle` sees `step == 0`, so `tick_fetch`: it keeps the opcode | PC `$8003`, `step` 1 |
| 2 | read `$8003`, operand fetch, gets `$34` | `run_cycle` looks the opcode up: `LDA`, absolute,X, so `m6502_tick_absolute_indexed` at `ABSOLUTE_INDEXED_FETCH_LOW` | `unindexed_addr` `$0034`, PC `$8004`, `step` 2 |
| 3 | read `$8004`, operand fetch, gets `$12` | the same function at `ABSOLUTE_INDEXED_FETCH_HIGH` | `unindexed_addr` `$1234`, `work_addr` `$1256` (base + X), PC `$8005`, `step` 3 |
| 4 | read `$1256`, data, gets `$80` | the same function at `ABSOLUTE_INDEXED_READ` hands over to `tick_indexed_access`: the sum stayed in the page of `unindexed_addr` and `LDA` is a read, so this read is the real one and `tick_access` does it, with `m6502_execute_read` setting A to `$80` and N | `step` 0, result `M6502_TICK_INSTRUCTION_COMPLETE` |

With X = `$F0` the sum is `$1324`, in another page. The chip applies the carry into the high byte one cycle late, so it first reads at the right low byte on the old high byte. Ticks 1 to 3 are the same, apart from `work_addr` being `$1324`. Then:

| Tick | Bus access | Runs | After the tick |
|---|---|---|---|
| 4 | read `$1224`, a dummy read: the new low byte on the old high byte | `tick_indexed_access` sees that `work_addr` and the address it read from differ, so this read is dropped | `step` 4 |
| 5 | read `$1324`, data, gets `$80` | `tick_indexed_access` is now past `ABSOLUTE_INDEXED_READ`, so `tick_access` runs at `step` 4 and `m6502_execute_read` loads A | `step` 0, `M6502_TICK_INSTRUCTION_COMPLETE` |

So the 4 or 5 cycles of `LDA abs,X` are not looked up from a table: the page check in `tick_indexed_access` makes the extra tick happen, and it happens only for a read. A store (`STA $1234,X`) and a read-modify-write (`INC $1234,X`) always take the dummy read first, which is why they always cost more.

Two things run after every tick, whichever function ran in it. `apply_so` sets V for a noted SO edge, and `poll_interrupts` samples IRQ and NMI so that the next `tick_fetch` can start an interrupt instead of an instruction. Neither shows up in the bus trace.

To read the same sequence for another instruction, find the routine for its addressing mode in `addressing.c` (or for `JSR`, `RTS`, `RTI`, `JMP`, push, pull and `BRK`, in `control.c`). Its comment has a table of cycles against the `step` names, and `internal.h` has the names for `BRK`, reset, jam and the returns.

## A second example: when an IRQ is taken

An interrupt is not taken at once. Three things hold the state, and `poll_interrupts` moves them at the end of every cycle: `irq` is the level of the line, which the host sets; `irq_last_poll` is whether the line was asserted with I clear at the end of the latest cycle; and `irq_prev_poll` is what `irq_last_poll` was at the end of the cycle before. `tick_fetch` looks only at `irq_prev_poll`, as `poll_interrupts` left it after the previous tick. So the line has to be asserted by the end of an instruction's second-to-last cycle for the next fetch to start the interrupt. NMI works the same way, with `nmi_latched`, `nmi_last_poll` and `nmi_prev_poll`, except that it is an edge and not a level.

Take a run of `NOP`s from `$8000` with I clear, and the IRQ line asserted just before cycle 1 of the first one. Each row shows the state after the tick:

| Tick | Bus access | `irq_last_poll` | `irq_prev_poll` | What happens |
|---|---|---|---|---|
| 1 | read `$8000`, opcode fetch | 1 | 0 | `tick_fetch` starts the `NOP`; the line is sampled |
| 2 | read `$8001`, dummy | 1 | 1 | the `NOP` ends, and `irq_prev_poll` now carries the sample |
| 3 | read `$8001`, opcode fetch | 1 | 1 | `tick_fetch` sees `irq_prev_poll`: it drops the opcode, leaves PC on it and runs the `BRK` sequence (`interrupt_entry` is set) |
| 4 | read `$8001`, dummy | 1 | 1 | `BRK_DUMMY_READ`; PC does not move, since this is not a `BRK` |
| 5 to 7 | writes at `$01FD`, `$01FC` and `$01FB` of `$80`, `$01` and `$20` | 1 | 1 | the return address `$8001`, then P, with B clear |
| 8 | read `$FFFE`, vector | 0 | 1 | I is set, so the line is no longer seen |
| 9 | read `$FFFF`, vector | 0 | 0 | PC is `$9000`, the handler; the next cycle is its first opcode fetch |

The second `NOP`, at `$8001`, never ran, and the return address pushed is `$8001`, so `RTI` runs it.

Move the assertion one cycle later, to just before cycle 2. The sample is taken at the end of cycle 2, but `irq_prev_poll` only gets it at the end of cycle 3, and the fetch in tick 3 reads `irq_prev_poll` before that, so it still finds 0. The second `NOP` runs, and the interrupt starts at the fetch in tick 5.

`CLI` shows why the I flag matters here. With the line already asserted and I set, `CLI` at `$8000` samples the line at the end of cycle 1 with I still set, so `irq_last_poll` stays 0. `CLI` clears I in cycle 2, so the sample at the end of cycle 2 sees the line (`irq_last_poll` 1, `irq_prev_poll` still 0). The fetch in tick 3 therefore runs the next instruction, and the interrupt starts at the fetch in tick 5: one instruction runs after `CLI` before the IRQ is taken. `SEI` and `PLP` are late in the same way, and `RTI` is not: it restores I in cycle 4 of 6, so its sample at the end of cycle 5 is already the new one.

`poll_interrupts` has the details this leaves out: what a held (RDY) cycle does to the samples, the special cases for `CLI` and `SEI`, and why NMI is not seen in cycles 5 and 6 of the interrupt sequence.

## Quirks: where each lives and what pins it

The hardware behaviours that are easy to break by accident, with the function that implements each and the tests that fail when it is broken. The names are test functions in `tests/`; `m6502_tests` runs them all. Each row was checked by breaking that one behaviour in a scratch copy and running every test, so the tests listed here are ones that did fail, not ones that look related. A row lists the most specific tests, not every one that failed. The SingleStepTests, Seddon and perfect6502 comparisons need their data directories and check most of these as well.

| Behaviour | Function | Tests |
|---|---|---|
| Reset sets I on its first tick | `tick_reset` | `test_reset_sequence` |
| Reset reads the stack where an interrupt would push, and SP still drops by 3 | `tick_reset` | `test_reset_sequence`, `test_control_sequences_together` |
| An NMI edge before reset's last cycle is dropped | `m6502_set_nmi_line` | `test_nmi_edge_during_reset`, `test_interrupt_results_and_reset` |
| A jammed CPU reads the byte after the opcode, `$FFFF`, `$FFFE` twice, then `$FFFF` | `tick_jam` | `test_jam` |
| A jammed CPU is at step 1 to 5, never 0 or 6, so a snapshot outside that is refused | `m6502_check_snapshot` | `test_snapshot_rejects_impossible_states` |
| An interrupt acts on the sample from the second-to-last cycle, which makes `CLI`, `SEI` and `PLP` take effect one instruction late | `poll_interrupts`, `tick_fetch` | `test_irq_entry_and_polling`, `test_interrupts_with_rdy` |
| IRQ is sampled with I as it is in that cycle | `poll_interrupts` | `test_irq_entry_and_polling` |
| NMI is an edge, not a level | `m6502_set_nmi_line` | `test_nmi_entry`, `test_nmi_during_an_interrupt_sequence` |
| A taken branch that stays in its page polls on its first cycle | `m6502_tick_branch` | `test_branch_polling` |
| A taken branch across a page polls again in its fourth cycle, and keeps an IRQ seen in its first | `m6502_tick_branch` | `test_branch_polling` |
| NMI is not seen in cycles 5 and 6 of an interrupt sequence | `poll_interrupts` | `test_nmi_during_an_interrupt_sequence` |
| An NMI that has arrived by the P push takes over the vector of `BRK` and IRQ | `m6502_tick_brk` | `test_nmi_entry`, `test_nmi_during_an_interrupt_sequence` |
| `BRK` and `PHP` push P with B and U set | `pushed_status` | `test_brk_and_rti`, `test_stack_push` |
| IRQ and NMI entry push P with B clear | `m6502_tick_brk` | `test_irq_entry_and_polling`, `test_control_sequences_together` |
| IRQ and NMI entry do not skip the byte after the opcode, which `BRK` does | `m6502_tick_brk` | `test_control_sequences_together` |
| `PLP` and `RTI` load P with U set and B clear | `m6502_normalized_status` | `test_stack_pull`, `test_brk_and_rti` |
| `JSR` pushes the address of its last byte | `m6502_tick_jsr` | `test_subroutines` |
| `JMP (indirect)` does not carry into the pointer's high byte | `m6502_tick_jump` | `test_jumps` |
| Zero page,X and ,Y wrap within page zero | `m6502_tick_zeropage_indexed` | `test_indexed_loads`, `test_stores` |
| The pointer of `(zp,X)` wraps within page zero | `m6502_tick_indexed_indirect` | `test_indirect_lda` |
| The pointer of `(zp),Y` wraps within page zero | `m6502_tick_indirect_indexed` | `test_indirect_lda` |
| An indexed read that stays in its page takes no extra cycle; one that crosses reads the unfixed address first | `tick_indexed_access` | `test_indexed_reads_at_page_boundaries` |
| An indexed store or read-modify-write always does that extra read | `tick_indexed_access` | `test_stores`, `test_memory_modify` |
| A read-modify-write writes the old value back before the new one | `tick_access` | `test_memory_modify`, `test_modify_and_combine` |
| An implied or accumulator instruction reads the byte after its opcode | `m6502_tick_implied` | `test_nop_completes_in_two_cycles`, `test_implied_instructions` |
| `SHX`, `SHY`, `AHX` and `TAS` mask the stored value, and the address after a page cross | `masked_address`, `write_masked` | `test_masked_stores`, `test_masked_stores_after_an_rdy_stall` |
| `XAA` and `LXA` use the configured magic constant | `m6502_execute_read` | `test_unstable_reads` |
| RDY stalls a read | `m6502_read_cycle` | `test_rdy_holds_reads`, `test_rdy_on_every_read_cycle` |
| RDY does not stall a write | `m6502_write_cycle` | `test_rdy_on_every_read_cycle`, `test_interrupts_with_rdy` |
| With `quiet_held_reads`, a held read makes no bus access | `m6502_read_cycle` | `test_quiet_held_reads` |
| An SO edge sets V after the cycle, and an instruction that writes V wins over it | `apply_so` | `test_so_sets_v` |
| A CPU without decimal mode (the 2A03) adds in binary even with D set | `decimal_mode` | `test_decimal_disabled` |

One behaviour has no test that fails when it breaks, in the own tests or in the three external comparisons: **the NMI half of that second poll in `m6502_tick_branch`** (`nmi_last_poll` taking `nmi_prev_poll`). Removing it changes nothing in any of the cycle windows tried against the netlist, for IRQ or for NMI. NMI is an edge that stays pending until it is taken, so the half may be redundant; it has not been shown either way.

## Files

| File | Contents |
|---|---|
| `include/m6502.h` | The whole public API: types and functions |
| `src/m6502.c` | The cycle engine: validation, bus reads, reset, interrupts and stepping, plus the input-line setters and the register, status, cycle-count and jam accessors |
| `src/execute.c` | What each operation does to the registers and flags, decimal mode included |
| `src/addressing.c` | The cycles of every addressing mode, and branches |
| `src/control.c` | Stack access, jumps, calls, returns and `BRK` |
| `src/snapshot.c` | Saving, checking and restoring the CPU state |
| `src/debug.c` | The disassembler and the trace text |
| `src/internal.h` | What the CPU files share: status-bit constants, `OPCODE_BRK`, the `STEP_*` names of the two steps every instruction has, the `BRK_*`, `RESET_*`, `JAM_*` and `RETURN_*` step names and the NMI and IRQ vector addresses, `current_op` and the shared functions; not part of the API |
| `src/opcodes.c` | The 256-entry table describing every opcode byte |
| `cpp/m6502.hpp` | Optional C++17 wrapper: `mos65xx::Cpu<Bus>`; header only |
| `CHANGELOG.md` | What each release changes for a user of the library |
| `cmake/mos65xxConfig.cmake.in` | The template of the `find_package(mos65xx)` config file that `CMakeLists.txt` installs |
| `examples/nes_map.h` | A copy-and-use helper for an NES host on `page_bus.h`: the CPU address map and the 2A03 config |
| `examples/nes_map.c` | A host that uses it, with mirrored RAM, a PPU device and PRG ROM |
| `examples/benchmark.c` | Times `m6502_run`, `m6502_tick` and `m6502_step_instruction` in cycles per second on a mixed program; not a CTest test |
| `examples/page_bus.h` | A copy-and-use bus for a host: a table of 256 pages mapped to RAM, ROM, devices or nothing, with open-bus reads and a side-effect-free peek |
| `examples/page_bus.c` | A host that uses it, with mirrored RAM, a device, ROM and an unmapped region |
| `examples/dma.c` | A host whose DMA engine stalls the CPU through RDY, run with and without `quiet_held_reads` |
| `examples/c64_banking.h` | A copy-and-use helper for a C64 host: the 6510 port at `$00` and `$01` and the memory map its bits select |
| `examples/c64_banking.c` | A host that uses it, with stand-in ROMs and an I/O area |
| `examples/devices.c` | A second host: a timer that raises IRQ, a periodic NMI and a console register, with the program and handlers in machine code |
| `examples/flat_memory.c` | A small host: 64 KB of RAM and a cycle counter around the CPU |
| `tests/install_consumer/` | A tiny C and C++ project that CI builds against an installed copy with `find_package(mos65xx)`; not part of the default build |
| `tests/test_main.c` | Start-up, getter, reset, RDY and stepping tests, and the test program's `main`, which calls each file's `run_*_tests` |
| `tests/test_reads.c` | Loads, logic, compares, `BIT` and branches |
| `tests/test_writes.c` | Stores, read-modify-write, unofficial opcodes, masked stores, JAM and implied instructions |
| `tests/test_arithmetic.c` | `ADC` and `SBC`, binary and decimal, and `decimal_disabled` |
| `tests/test_stack.c` | Pushes, pulls, jumps, calls, `BRK` and `RTI`, and RDY across them |
| `tests/test_interrupts.c` | IRQ, NMI, SO and reset, and RDY with them |
| `tests/test_common.c`, `.h` | `CHECK`, `run_tests` and the `run_*_tests` declarations, and the check helpers more than one file uses |
| `tests/test_bus.c`, `.h` | A fake 64 KB bus that records every access |
| `tests/test_snapshot.c` | Snapshots taken at every cycle of random programs and restored into a second CPU, rejected snapshots, random accepted ones run under the sanitizers, and `quiet_held_reads` |
| `tests/test_cpp.cpp` | The C++ wrapper's tests, with their own `main`; built only where a C++ compiler exists |
| `tests/test_cpu.c` | Checks the opcode table against a second copy; tests the disassembler and trace formatter |
| `tests/test_singlestep.c` | Optional runner for the SingleStepTests dataset |
| `tests/test_perfect6502.c` | Optional bus-cycle comparison with the perfect6502 netlist simulation |
| `tests/test_klaus.c` | Optional runner for Klaus Dormann's test programs |
| `tests/test_seddon.c` | Optional runner for Tom Seddon's tests |
| `tests/images.cmake` | The entry and trap addresses of the fake6502 test images, which `m6502_klaus` also runs |
| `tests/klaus/` | Builds two of those programs: a CMake script, an `as65` to `ca65` conversion and two linker layouts |
| `tests/perfect6502_chip.h` and `.c` | The interface to that simulation |
| `tests/perfect6502_sim.c` | Compiles its simulator with zeroed memory, working around an upstream uninitialised field |

## Public types (`include/m6502.h`)

### `M6502_API`

Prefixes every public function. It is empty in a static build; with `M6502_SHARED` defined it exports the function from a DLL or shared object (`M6502_BUILDING` selects `dllexport` on Windows, otherwise `dllimport`). The library is compiled with hidden visibility, so a function without it is not exported.

### `M6502_DEFAULT_UNSTABLE_MAGIC`

`$EE`. Two undocumented opcodes, `XAA` and `LXA`, mix a chip-dependent constant into their result. This is the value used unless you choose another. No instruction reads it yet.

### `m6502_error_t`

What every API call returns. It says whether the **call** worked, not what the CPU did.

| Value | Meaning |
|---|---|
| `M6502_OK` | Success |
| `M6502_ERROR_NULL_ARGUMENT` | A required pointer was null |
| `M6502_ERROR_INVALID_BUS` | `read` or `write` callback missing |
| `M6502_ERROR_NOT_INITIALIZED` | `m6502_init` has not been run on this struct |
| `M6502_ERROR_INVALID_STATE` | The CPU cannot continue; only a corrupted `step` causes this, in reset or in an instruction |
| `M6502_ERROR_NO_PEEK` | The call needs the bus's `peek` callback and it is null |
| `M6502_ERROR_BUFFER_TOO_SMALL` | The text does not fit the caller's buffer |
| `M6502_ERROR_INVALID_SNAPSHOT` | The snapshot holds a state the CPU cannot be in |
| `M6502_ERROR_NOT_BETWEEN_INSTRUCTIONS` | `m6502_set_registers` was called in the middle of an instruction, an interrupt entry or reset, or on a jammed CPU |

### `m6502_access_kind_t`

*Why* the bus is being used: opcode fetch, operand fetch, data, dummy (the value is discarded), stack, vector or JAM. Real hardware does not expose all of this. It is there so hosts and tests can follow along, and it never changes behavior.

### `m6502_bus_read_fn`, `m6502_bus_write_fn`, `m6502_bus_peek_fn`

The function pointer types for your memory. `read` returns a byte, `write` stores one. `peek` is for debuggers: it returns a byte **without** side effects (reading a real device register can change it). Nothing calls `write` or `peek` yet.

### `m6502_bus_t`

The three callbacks plus `context`, a pointer of your own that is handed back to each of them. The CPU owns no memory; this struct is its only way to reach yours. `peek` may be null.

### `m6502_config_t`

Settings chosen at start-up: `unstable_magic` (see above), `decimal_disabled` (see `decimal_mode`) and `quiet_held_reads`, which makes `m6502_read_cycle` skip the read callback in a held cycle.

### `m6502_registers_t`

The programmer-visible registers: `a`, `x`, `y`, `sp`, `pc` and the status byte `p`.

| P bit | 7 | 6 | 5 | 4 | 3 | 2 | 1 | 0 |
|---|---|---|---|---|---|---|---|---|
| Flag | N | V | U | B | D | I | Z | C |

`sp` is only the low byte; the stack is always at `$0100`–`$01FF`.

### `m6502_bus_direction_t`

`M6502_BUS_READ` or `M6502_BUS_WRITE`.

### `m6502_cycle_info_t`

A report of the one bus access a tick made: the running `cycle` number, `addr`, `data`, `rw`, `access`, `sync` (true on an opcode fetch, like the chip's SYNC pin) and `held` (RDY stalled this read).

### `m6502_trace_t`, `M6502_TRACE_SIZE`, `M6502_DISASSEMBLY_SIZE`

`m6502_trace_t` is one cycle's report plus the registers, opcode and step after it, so a host can store cheap records and format only those it shows. The two sizes are buffers that hold any line.

### `m6502_tick_result_t`

What the CPU did on that tick: `M6502_TICK_PROGRESS` (mid-sequence), `_INSTRUCTION_COMPLETE`, `_RESET_COMPLETE`, `_INTERRUPT_COMPLETE` (the last cycle of an IRQ or NMI entry) or `_JAMMED`. `JAMMED` comes from a JAM opcode, on its fetch and on every tick after it.

### `m6502_step_outcome_t` and `m6502_step_result_t`

The answer from `m6502_step_instruction`: how many `cycles` it used and whether it ended at an instruction, an interrupt sequence (which includes reset) or a jam.

### `m6502_operation_t`

One name per operation (`M6502_OP_LDA`, `M6502_OP_ASL` and so on), documented and undocumented. Several opcodes share an operation and differ in addressing mode.

### `m6502_addressing_mode_t`

How an instruction finds its operand: implied, immediate, zero page, absolute, indexed, indirect and relative forms.

### `m6502_opcode_info_t`

One row of the opcode table: the `opcode` byte, its `op` and `mode`, `length` in bytes, `min_cycles` and `max_cycles` (they differ for page crossings and branches), and the `undocumented` and `unstable` marks. Execution uses `op` to decide what to do with a value it has read.

### `m6502_t`

The whole CPU. You allocate it; the library keeps no global state, so two CPUs never interfere. Treat the members as private.

| Member | Purpose |
|---|---|
| `bus`, `config` | Copies of what you passed to `m6502_init` |
| `regs` | The registers |
| `cycles` | Cycles since init, held ones included |
| `opcode` | The instruction in progress |
| `step` | Cycles of the current sequence already done; 0 means fetch next |
| `work_addr` | The effective address being built or used (reset keeps the low vector byte here; a branch its target) |
| `unindexed_addr` | The unindexed address of an indexed sequence |
| `carried_data` | A byte carried between ticks: a branch offset, or the value being modified |
| `initialized` | Set by `m6502_init` |
| `jammed` | The CPU has locked up on a JAM opcode; only reset clears it |
| `index_fixed` | RDY held the read before an indexed address was fixed, so later reads use the fixed address |
| `store_unmasked` | RDY held the indexed read before a `SHX`, `SHY`, `AHX` or `TAS` write, so its value is stored unmasked; cleared at each opcode fetch |
| `reset_pending` | A reset sequence is scheduled or running |
| `irq`, `nmi`, `rdy`, `so` | Current levels of the input lines |
| `nmi_latched` | An NMI edge has arrived and not been serviced |
| `rdy_held` | RDY held the cycle just run |
| `so_edge_pending` | SO became asserted and V is not yet set for it |
| `so_edge_blocked` | `ADC`, `SBC` or `CLV` just wrote V, which can lose the next SO edge |
| `interrupt_entry` | The BRK sequence in progress is really an IRQ or NMI entry |
| `irq_last_poll`, `irq_prev_poll` | IRQ asserted and unmasked at the end of the last cycle, and of the one before |
| `nmi_last_poll`, `nmi_prev_poll` | The same two samples of `nmi_latched` |

## The C++ wrapper (`cpp/m6502.hpp`)

Header only, namespace `mos65xx`; nothing in `src/` includes it. It is outside `include/` because `mos65xx-monitor` takes `include/` whole as a C module. The `m6502_cpp` CMake target adds its directory and links `m6502`. `Cpu<Bus>` stores an `m6502_t` and hands the C library three static thunks that cast the context back to `Bus` and call `read`, `write` and (only if `Bus` has one, found by `detail::has_peek`) `peek`. Each public method forwards to the C function of the same name, `assert`s that no error came back, and returns the output by value; the two errors a caller can cause (`set_registers` between instructions, `restore` of an impossible snapshot) return `false` instead. `Access` mirrors `m6502_access_kind_t` and `Tick` pairs a cycle's `m6502_cycle_info_t` with its result. The thunks are `noexcept`, so a bus that throws ends the program. `raw()` gives the C state for anything not wrapped.

## The CPU (`src/`)

The walkthrough below follows the order in which a cycle uses the functions, not the files. Functions shared between files carry an `m6502_` prefix and are declared in `src/internal.h`; the rest are `static`. A function lives in:

| File | Functions |
|---|---|
| `m6502.c` | `m6502_init`, `m6502_validate_cpu`, `m6502_validate_call`, `m6502_reset`, `m6502_normalized_status`, `m6502_read_cycle`, `m6502_write_cycle`, `tick_reset`, `tick_fetch`, `tick_jam`, `poll_interrupts`, `run_cycle`, `apply_so`, and the public `m6502_tick`, `m6502_step_instruction`, `m6502_run`, `m6502_run_until`, `m6502_set_irq_line`, `m6502_set_nmi_line`, `m6502_set_rdy_line`, `m6502_set_so_line`, `m6502_get_registers`, `m6502_set_registers`, `m6502_get_status`, `m6502_get_cycle_count`, `m6502_is_jammed` |
| `execute.c` | `m6502_set_nz`, `compare`, `test_bits`, `add_with_carry`, `decimal_mode`, `add_decimal`, `subtract_with_carry`, `add`, `shift_left`, `shift_right`, `and_rotate`, `m6502_execute_read`, `m6502_store_value`, `m6502_execute_modify`, `m6502_operation_class`, `m6502_execute_implied` |
| `addressing.c` | `m6502_fetch_operand`, the `tick_` functions of the addressing modes, `tick_access`, `tick_indexed_access`, `masked_address`, `write_masked`, `m6502_tick_implied`, `branch_taken`, `m6502_tick_branch` |
| `control.c` | `push`, `pull`, `dummy_read`, `stack_dummy_read`, `finish`, `pushed_status`, `m6502_tick_push`, `m6502_tick_pull`, `m6502_tick_jump`, `m6502_tick_jsr`, `m6502_tick_return`, `drop_nmi`, `m6502_tick_brk` |
| `snapshot.c` | `m6502_get_snapshot`, `m6502_check_snapshot`, `m6502_set_snapshot` |
| `debug.c` | `copy_text`, `m6502_disassemble`, `m6502_get_trace`, `m6502_format_trace` |

### `m6502_init`

Sets up a CPU. It checks the pointers and that `read` and `write` exist, then assigns a complete new struct in one statement. Members not listed become zero, so A, X, Y, SP and PC start at 0. P starts at `$24` (U and I set) and `rdy` starts true.

It performs no bus access and does **not** read the reset vector. Call `m6502_reset` for that.

### `m6502_validate_cpu`

The check shared by functions that only need a CPU: not null, and initialized. The second test is best-effort, because an uninitialized struct may hold any garbage.

### `m6502_validate_call`

The same, for functions with a required output pointer. A null output is reported first.

### `m6502_reset`

Call it between ticks, never from a bus callback. Like pulling the RESET pin: it only **schedules** the sequence by setting `reset_pending`. It abandons any instruction in progress (`step`, `opcode` and scratch cleared), leaves JAM and drops a pending NMI. Registers, line levels and the cycle count are kept. The seven cycles happen on the next seven ticks.

### `m6502_normalized_status`

Forces bit 5 (U) on and bit 4 (B) off. U always reads as 1. B is not stored in the chip at all; it appears only in the copy of P pushed to the stack.

```text
in   1101 0101   ($D5)
out  1110 0101   ($E5)
```

### `m6502_read_cycle`

The **only** place the bus is read, so it is the only place that deals with cycle counting and RDY.

1. Calls your `read` callback and stores the byte in `*data`; with `quiet_held_reads` and RDY low it makes no call and stores 0.
2. Counts the cycle.
3. Fills `cycle_out`, if you passed one.
4. Returns `false` if RDY is low.

A `false` return means "this cycle happened, but the CPU is stalled". The caller must change nothing, so the next tick repeats the same read. Unless `quiet_held_reads` is set, the read really does reach the bus each time, as on the chip.

### `tick_reset`

One cycle of the seven-cycle reset.

| `step` | Name in `internal.h` | Reads from | Kind | Effect |
|---|---|---|---|---|
| 0 | `RESET_READ_PC_1` | PC | dummy | I set (before the read) |
| 1 | `RESET_READ_PC_2` | PC | dummy | none |
| 2–4 | `RESET_READ_STACK_1` to `_3` | `$0100 \| SP` | stack | SP − 1 |
| 5 | `RESET_READ_VECTOR_LOW` | `$FFFC` (`VECTOR_RESET`, local to `m6502.c`) | vector | low byte saved in `work_addr` |
| 6 | `RESET_READ_VECTOR_HIGH` | `$FFFD` | vector | PC loaded, reset finished |

Reset has no opcode fetch, so unlike `BRK` its first cycle is step 0. The function's comment has the same table by cycle number.

RESET reuses the interrupt sequence with writing disabled: the three cycles that would push PC and P become reads, and SP still drops by three. Starting from `$00` it reads `$0100`, `$01FF`, `$01FE` and ends at `$FD`.

I is set even if RDY holds the first cycle. PC changes only once both vector bytes have arrived.

### `tick_fetch`

The first cycle of every instruction: reads the opcode at PC. If not held, it remembers the opcode, advances PC and sets `step` to `STEP_AFTER_FETCH` (1). Every instruction ends by setting `step` back to `STEP_OPCODE_FETCH` (0), which is what `run_cycle` tests to choose `tick_fetch`. It decodes nothing but JAM, which sets `jammed` there and then; the next tick does the rest.

### `tick_jam`

A jammed CPU only reads: the byte after the opcode, then `$FFFF`, `$FFFE` twice and `$FFFF` from then on. `step` counts up to the last of these and stays. The steps are `JAM_READ_NEXT` (1), `JAM_READ_FFFF_1`, `JAM_READ_FFFE_1`, `JAM_READ_FFFE_2` and `JAM_READ_FFFF_2` (5), in `internal.h`; the fetch of the `KIL` leaves `step` at 1. RDY repeats a read as usual, and IRQ and NMI are ignored.

### `m6502_set_nz`

Updates N and Z from a result and leaves the other six flags alone. `~$82` clears bits 7 and 1; Z is set if the value is 0; bit 7 of the value is copied straight into N.

```text
P          0110 1111   ($6F)
clear N,Z  0110 1101   ($6D)
value $80  1110 1101   ($ED)
```

### `compare`

The flag part of `CMP`, `CPX` and `CPY`. It sets C if the register is greater than or equal to the value (no borrow) and returns the difference, from which `m6502_set_nz` takes N and Z. No register changes, V is untouched and decimal mode is ignored.

```text
A = $01, operand $02:  difference $FF → C clear, Z clear, N set
```

### `test_bits`

The flags of `BIT`. N and V are bits 7 and 6 of the value read; Z is set if `A & value` is 0. No register changes.

```text
A = $01, value $C1:  A & value = $01 → Z clear, N set, V set
```

### `add_with_carry`

Binary `ADC`: A plus the value plus C. C is the ninth bit; V is set when both inputs have the same sign and the result has the other one. `SBC` calls it with the value complemented, so C means "no borrow".

```text
A = $7F, ADC $01, C = 0:  A = $80, N and V set, C clear
A = $05, SBC $03, C = 1:  A = $05 + $FC + 1 = $02, C set
```

### `decimal_mode`

Whether `ADC`, `SBC`, `RRA`, `ISC` and `ARR` work in decimal: D is set and `decimal_disabled` is not. `add`, `subtract_with_carry` and `and_rotate` ask it instead of reading D themselves. With `decimal_disabled`, as on the Ricoh 2A03, they always take their binary paths; D remains an ordinary flag.

### `add_decimal`

NMOS decimal `ADC`. The digits are adjusted in two steps, and the flags are taken at different points: Z from the binary sum, N and V after the low digit only, C at the end. Invalid BCD digits give defined results, and there is no extra cycle.

```text
D = 1, A = $99, ADC $01, C = 0:  A = $00, C set, N set, Z clear
```

### `subtract_with_carry`

`SBC`. It always runs `add_with_carry` on the complemented value, which gives the NMOS flags in both modes. With D set it then replaces A with the digit-by-digit difference.

### `add`

`ADC` in whichever mode D selects: `add_decimal` or `add_with_carry`. `ADC` and `RRA` use it.

### `and_rotate`

`ARR`: ANDs A with the operand and rotates the result right, then takes C and V from the adder's side of the chip. In binary mode C is bit 6 of the result and V is bit 6 exclusive-or bit 5. In decimal mode each digit of the result is corrected according to the value before the rotate.

### `m6502_execute_read`

What an instruction does with a byte it has read: looks up the operation in the opcode table. A load stores the value in A, X or Y; `AND`, `ORA` and `EOR` combine it with A and store the result in A. In those cases `m6502_set_nz` sees what was stored; the compares store nothing and pass it the difference from `compare`. `BIT` sets its flags in `test_bits`, `ADC` in `add`, and `SBC` (with its alias at `$EB`) in `subtract_with_carry`; all three return without the common `m6502_set_nz`. Of the undocumented reads, `LAX` loads A and X; `ANC` is `AND` with C copied from N; `ALR` is `AND` then a shift right of A; `ARR` goes to `and_rotate`; and `AXS` uses `compare` on `A & X` and keeps the difference in X. Of the unstable reads, `XAA` is `(A | magic) & X & operand` into A, `LXA` is `(A | magic) & operand` into A and X, and `LAS` puts the operand ANDed with SP into A, X and SP. An unofficial `NOP` with an operand makes the reads of its addressing mode and ignores the byte. It does no bus access, so later addressing modes can use it unchanged.

### `m6502_fetch_operand`

Reads the byte at PC as an operand fetch and advances PC. It returns `false` for a held cycle, leaving PC alone.

### `m6502_tick_immediate`

Cycle 2 of an immediate instruction. Fetches the operand, passes the byte to `m6502_execute_read` and completes. The operand is the data itself, so no further cycle is needed.

```text
$8000: A2   tick 1: fetch, PC → $8001
$8001: 80   tick 2: operand read, X = $80, N set, PC → $8002 → complete
```

### `m6502_tick_zeropage`

Cycles 2 and 3 of a zero-page read. `step` 1 (`ZEROPAGE_FETCH_ADDRESS`, an enum local to `addressing.c`) fetches the address byte into `work_addr`; `step` 2 (`ZEROPAGE_ACCESS`) is `tick_access`. The function's comment has the cycle table, with the read-modify-write cycles. `work_addr` holds only the low byte, so the read is always in page zero.

```text
$8000: A5   tick 1: fetch, PC → $8001
$8001: 10   tick 2: operand read, work_addr = $0010, PC → $8002
$0010: 80   tick 3: data read, A = $80, N set → complete
```

### `m6502_tick_zeropage_indexed`

Cycles 2 to 4 of a zero page,X or zero page,Y read. The steps are `ZEROPAGE_INDEXED_FETCH_BASE`, `ZEROPAGE_INDEXED_DUMMY_READ` and `ZEROPAGE_INDEXED_ACCESS` (1 to 3, local to `addressing.c`), and the function's comment has the cycle table. `step` 1 fetches the base address into `work_addr`. `step` 2 reads that unindexed address as a dummy read and then adds X or Y, chosen by the opcode table's addressing mode, dropping any carry. `step` 3 is `tick_access`.

```text
X = $22
$8000: B5   tick 1: fetch, PC → $8001
$8001: F0   tick 2: operand read, work_addr = $00F0, PC → $8002
$00F0: ..   tick 3: dummy read, work_addr = $0012 ($F0 + $22 wraps)
$0012: 80   tick 4: data read, A = $80, N set → complete
```

### `m6502_tick_absolute`

Cycles 2 to 4 of an absolute read. The steps are `ABSOLUTE_FETCH_LOW`, `ABSOLUTE_FETCH_HIGH` and `ABSOLUTE_ACCESS` (1 to 3, local to `addressing.c`), and the function's comment has the cycle table. `step` 1 fetches the low address byte into `work_addr`, `step` 2 adds the high byte, and `step` 3 is `tick_access`.

```text
$8000: AD   tick 1: fetch, PC → $8001
$8001: 34   tick 2: operand read, work_addr = $0034, PC → $8002
$8002: 12   tick 3: operand read, work_addr = $1234, PC → $8003
$1234: 80   tick 4: data read, A = $80, N set → complete
```

### `m6502_write_cycle`

The write counterpart of `m6502_read_cycle`: calls your `write`, counts the cycle and fills the cycle info. RDY does not stall it.

### `masked_address`

The address `SHX`, `SHY`, `AHX` and `TAS` write to. If indexing crossed a page, the register (`m6502_store_value`) ANDed with the high byte of the unindexed address plus one replaces the high byte of `work_addr`; otherwise it is `work_addr`.

### `write_masked`

The write of `SHX`, `SHY`, `AHX` and `TAS`. The register is ANDed with the high byte of the unindexed address plus one, and the write goes to `masked_address`. `TAS` loads SP with `A & X` first. If `store_unmasked` is set the value is written unmasked; the address is formed from the masked one either way.

### `m6502_store_value`, `m6502_execute_modify`, `shift_left`, `shift_right`

`m6502_store_value` picks what a store writes: A, X, Y, or `A & X` for `SAX`, `AHX` and `TAS`; `write_masked` masks it for the unstable four. `m6502_execute_modify` turns an old value into a new one for `ASL`, `LSR`, `ROL`, `ROR`, `INC`, `DEC`, `SLO`, `RLA`, `SRE`, `RRA`, `DCP` and `ISC`, setting the flags. The last six also use A: `SLO` shifts left and ORs the result into A, `RLA` rotates left and ANDs it into A, `SRE` shifts right and exclusive-ORs it into A, and N and Z follow A. `RRA` rotates right and then adds the result to A with `add`, taking the bit rotated out as the carry. `DCP` decrements and then compares A with the result, leaving A alone; `ISC` increments and then subtracts the result from A with `subtract_with_carry`. The shifts and rotates go through `shift_left` or `shift_right`, which put the outgoing bit into C.

### `m6502_operation_class` and `operation_class_t`

Sorts an opcode into read, write or read-modify-write. This is what separates the access from the addressing mode.

### `tick_access`

The cycles at the effective address in `work_addr`; the caller says which `step` is the first of them. A read-modify-write runs on from there as `write_back_step` (the old value written back) and `final_write_step` (the new value written), which the function computes from that first step.

| Class | Cycles |
|---|---|
| Read | one read, then `m6502_execute_read` |
| Write | one write of `m6502_store_value`, through `write_masked` for `SHX`, `SHY`, `AHX` and `TAS` |
| Read-modify-write | read into `carried_data`; write it back unchanged (a dummy write); write the result of `m6502_execute_modify` |

```text
ASL $10, value $41
$8000: 06   tick 1: fetch
$8001: 10   tick 2: operand read, work_addr = $0010
$0010: 41   tick 3: data read
$0010: 41   tick 4: write the old value, C clear, N set
$0010: 82   tick 5: write the new value → complete
```

### `tick_indexed_access`

The end of an indexed sequence, given the unindexed address in `unindexed_addr` and the indexed one in `work_addr`. The caller passes the step of the read at the unindexed address, and `access_step`, the step after it, is where `tick_access` runs at `work_addr`. On the first attempt the chip has only added the index to the low byte. A read whose sum did not cross a page is complete there. A read that crossed, and every store or read-modify-write, spends that cycle on a dummy read and then runs `tick_access` at `work_addr`. The sum wraps from `$FFFF` to `$0000`.

If RDY holds that dummy read and a page was crossed, the chip fixes the high byte anyway: `index_fixed` is set, later ticks read `work_addr`, and the dummy read is completed there before the real access. Before the write of `SHX`, `SHY`, `AHX` and `TAS` that address is `masked_address`, as on the netlist.

### `m6502_tick_absolute_indexed`

Cycles 2 to 4 or 5 of an absolute,X or absolute,Y read. The steps are `ABSOLUTE_INDEXED_FETCH_LOW`, `ABSOLUTE_INDEXED_FETCH_HIGH` and `ABSOLUTE_INDEXED_READ` (1 to 3, local to `addressing.c`; `tick_indexed_access` runs the step after `READ` at the final address), and the function's comment has the cycle table, including the cycle that a read without a page cross skips. `step` 1 and 2 fetch the base address into `unindexed_addr`, and `step` 2 also puts base plus index in `work_addr`. From `step` 3 it is `tick_indexed_access`.

```text
X = $22
$8000: BD   tick 1: fetch, PC → $8001
$8001: F0   tick 2: operand read, unindexed_addr = $00F0
$8002: 12   tick 3: operand read, unindexed_addr = $12F0, work_addr = $1312, PC → $8003
$1212: ..   tick 4: dummy read, the carry is still missing
$1312: 80   tick 5: data read, A = $80, N set → complete
```

### `m6502_tick_indexed_indirect`

Cycles 2 to 6 of a `(zero-page,X)` read. The steps are `INDEXED_INDIRECT_FETCH_POINTER`, `_DUMMY_READ`, `_READ_ADDRESS_LOW`, `_READ_ADDRESS_HIGH` and `_ACCESS` (1 to 5, local to `addressing.c`), and the function's comment has the cycle table. `step` 1 fetches the zero-page address, `step` 2 dummy-reads it and adds X, `step` 3 and 4 read the pointer's low and high bytes, and `step` 5 is `tick_access`. Every pointer address wraps within page zero.

```text
X = $22
$8000: A1   tick 1: fetch
$8001: F0   tick 2: operand read, work_addr = $00F0
$00F0: ..   tick 3: dummy read, work_addr = $0012
$0012: 34   tick 4: pointer low
$0013: 12   tick 5: pointer high, work_addr = $1234
$1234: 80   tick 6: data read → complete
```

### `m6502_tick_indirect_indexed`

Cycles 2 to 5 or 6 of a `(zero-page),Y` read. The steps are `INDIRECT_INDEXED_FETCH_POINTER`, `_READ_POINTER_LOW`, `_READ_POINTER_HIGH` and `_READ` (1 to 4, local to `addressing.c`; `tick_indexed_access` runs the step after `_READ` at the final address), and the function's comment has the cycle table. `step` 1 fetches the zero-page address, `step` 2 and 3 read the pointer into `unindexed_addr`, and `step` 3 also puts pointer plus Y in `work_addr`. From `step` 4 it is `tick_indexed_access`.

```text
Y = $33
$8000: B1   tick 1: fetch
$8001: 10   tick 2: operand read, work_addr = $0010
$0010: F0   tick 3: pointer low
$0011: 12   tick 4: pointer high, unindexed_addr = $12F0, work_addr = $1323
$1223: ..   tick 5: dummy read, the carry is still missing
$1323: 80   tick 6: data read → complete
```

### `m6502_execute_implied`

What the operand-less instructions do: the transfers, `INX`, `INY`, `DEX`, `DEY` and the flag set and clear instructions. All of them set N and Z from the result except `TXS` and the flag instructions. `NOP` does nothing.

### `m6502_tick_implied`

Cycle 2 of an implied or accumulator instruction. The chip still reads the byte after the opcode, then throws it away; PC is not advanced, so that byte is fetched again as the next opcode. A shift or rotate on A then goes to `m6502_execute_modify`, everything else to `m6502_execute_implied`.

```text
$8000: EA   tick 1: fetch, PC → $8001
$8001: ..   tick 2: dummy read, PC stays $8001 → complete
```

### `branch_taken`

Picks the flag and sense from the opcode table: `BPL`/`BMI` test N, `BVC`/`BVS` V, `BCC`/`BCS` C, `BNE`/`BEQ` Z.

### `m6502_tick_branch`

The steps are `BRANCH_FETCH_OFFSET`, `BRANCH_ADD_OFFSET` and `BRANCH_FIX_PAGE` (1 to 3, local to `addressing.c`), and the function's comment has the cycle table. Cycle 2 fetches the offset; a branch not taken completes there. A taken branch keeps the offset in `carried_data` and on cycle 3 reads the byte at PC, discards it, and adds the signed offset. If the target is in the same page, PC takes it and the branch completes. Otherwise only PC's low byte moves, the target waits in `work_addr`, and cycle 4 reads from that wrong-page address before PC takes the target. If RDY holds cycle 4 of a forward branch, PC takes the target at once, so the repeats read there; a backward branch just repeats. A branch that stays in its page acts on the interrupt sample from its first cycle; one that crosses takes either that sample or the one from cycle 3.

```text
Z = 0
$8000: D0   tick 1: fetch
$8001: 80   tick 2: operand read, taken, PC → $8002
$8002: ..   tick 3: dummy read, target $7F82, PC → $8082
$8082: ..   tick 4: dummy read, PC → $7F82 → complete
```

### `push`, `pull`, `dummy_read`, `stack_dummy_read`

`push` writes at `$0100 | SP` and moves SP down. `pull` reads one above SP and moves SP up, only if the read was not held. The dummy reads are the discarded cycles of the stack sequences.

### `finish`

Ends the instruction: it sets `step` back to 0 and returns `M6502_TICK_INSTRUCTION_COMPLETE`. A cycle that does not end the instruction sets its own next `step`, only if the bus access was not held.

### `pushed_status`

P as `PHP` and `BRK` push it, with B and U set.

### `m6502_tick_push` and `m6502_tick_pull`

`m6502_tick_push` has the steps `PUSH_DUMMY_READ` and `PUSH_WRITE` (1 and 2), and `m6502_tick_pull` has `PULL_DUMMY_READ`, `PULL_STACK_DUMMY_READ` and `PULL_READ` (1 to 3); all are local to `control.c`, and the comments have the cycle tables. `PHA`/`PHP`: dummy read at PC, then the push. `PLA`/`PLP`: dummy read at PC, dummy read of the stack, then the pull. `PLA` sets N and Z; `PLP` takes P with U forced on and B off.

### `m6502_tick_jump`

The steps are `JUMP_FETCH_LOW`, `JUMP_FETCH_HIGH`, `JUMP_READ_TARGET_LOW` and `JUMP_READ_TARGET_HIGH` (1 to 4, local to `control.c`), and the function's comment has the cycle table. `JMP` absolute takes PC from the two operand bytes. `JMP` indirect reads the target from the address they form, without carrying into its high byte, so `($10FF)` reads `$10FF` and `$1000`.

### `m6502_tick_jsr`

The steps are `JSR_FETCH_TARGET_LOW`, `JSR_STACK_DUMMY_READ`, `JSR_PUSH_PCH`, `JSR_PUSH_PCL` and `JSR_FETCH_TARGET_HIGH` (1 to 5, local to `control.c`), and the function's comment has the cycle table.

```text
$8000: 20   tick 1: fetch
$8001: 34   tick 2: target low into data, PC → $8002
$01SP: ..   tick 3: dummy stack read
$01SP: 80   tick 4: push PCH
$01SP: 02   tick 5: push PCL
$8002: 12   tick 6: target high, PC → $1234 → complete
```

The pushed address is that of the `JSR`'s last byte.

### `m6502_tick_return`

The steps are `RETURN_DUMMY_READ`, `RETURN_STACK_DUMMY_READ`, `RETURN_PULL_FIRST`, `RETURN_PULL_SECOND` and `RETURN_LAST` (1 to 5, in `internal.h`, since `apply_so` uses `RETURN_PULL_SECOND` to see that `RTI` has pulled P), and the function's comment has the cycle table. `RTS` and `RTI` begin with a dummy read at PC and one of the stack. `RTI` then pulls P, PCL and PCH. `RTS` pulls PCL and PCH, reads the byte at that address and moves PC past it.

### `drop_nmi`

Forgets a latched NMI.

### `m6502_tick_brk`

`BRK`, IRQ and NMI share this sequence, and `internal.h` names its steps: `BRK_DUMMY_READ`, `BRK_PUSH_PCH`, `BRK_PUSH_PCL`, `BRK_PUSH_P`, `BRK_READ_VECTOR_LOW` and `BRK_READ_VECTOR_HIGH`. `cpu->step` holds the cycles already run, so each name is the step at which its cycle runs, one less than the cycle's number; the function's comment has the table. `tick_fetch` starts an interrupt at `BRK_DUMMY_READ`, and `poll_interrupts` matches the two vector-read steps. `VECTOR_NMI` and `VECTOR_IRQ` are the addresses the vector is read from. `BRK` skips the byte after the opcode and pushes P with B set; an interrupt (`interrupt_entry`) does neither. When P is pushed the vector is chosen: `$FFFA` if an NMI had arrived before that cycle, so it can take over a `BRK` or IRQ, else `$FFFE`. I is set on the first vector read. D is not cleared.

A late NMI edge is treated as the chip treats it: a sequence going to `$FFFA` drops edges up to cycle 6, and one going to `$FFFE` keeps a late edge only if the line is still asserted in its first cycle 7.

### `poll_interrupts`

Runs after every cycle outside reset. It moves `irq_last_poll` and `nmi_last_poll` to the `_due` pair and takes new samples; `tick_fetch` starts an interrupt instead of an instruction when a `_due` flag is set. That makes the second-to-last cycle of an instruction the deciding one:

```text
NOP      IRQ asserted in cycle 1 → cycle 3 starts the interrupt
         IRQ asserted in cycle 2 → one more instruction runs first
CLI      I is still set in cycle 1, so one more instruction runs
RTI      I is restored in cycle 4 of 6, so the interrupt follows at once
```

While RDY holds a cycle nothing shifts, and samples are only added. `m6502_tick_branch` adjusts the flags so that a branch acts on its first cycle. NMI is not sampled in cycles 5 and 6 of the interrupt sequence, so the handler's first instruction runs.

### `run_cycle`

The body of a tick: reset, fetch, or the step of the current opcode. `m6502_tick` checks its arguments, calls it and then polls. Before it runs an instruction's cycle it checks that `step` is below the opcode's `max_cycles`, the same test `m6502_check_snapshot` applies, and returns `M6502_ERROR_INVALID_STATE` otherwise, with no bus access and no cycle counted; the same goes for a reset step past its seventh cycle. The sequences' `default:` cases are therefore their last cycle only.

### `apply_so`

Runs after every cycle, including reset. It sets V for a noted SO edge, so the following cycle is the first that can see it. An instruction writing V in this cycle wins over the edge. `ADC`, `SBC` (and `$EB`), `CLV`, `ARR`, `RRA` and `ISC` also win in the next cycle, the fetch, and `CLV` for as long as RDY holds that fetch and in the cycle completing it. `RRA` and `ISC` also overwrite an edge in their first write cycle: the chip adds or subtracts later than the core does, so `tick_access` drops that edge.

### `m6502_tick`

The engine. Everything else that runs the CPU goes through it.

1. Validates the arguments.
2. If a reset is pending, runs `tick_reset`. A `step` above 6 would mean corrupted state.
3. Else if jammed, runs `tick_jam`.
4. Else if `step == 0`, runs `tick_fetch`.
5. Else looks the stored opcode up in the table and picks the function: `BRK`, `JSR`, `RTI`, `RTS`, `JMP` and the pushes and pulls by operation, everything else by addressing mode.

On any error, your output variables are left unchanged.

### `m6502_step_instruction`

Calls `m6502_tick` until the result is no longer `PROGRESS`, counting the calls. Starting mid-instruction counts only the remaining cycles. A pending reset ends the step when reset completes. A jammed CPU is reported at once with 0 cycles.

It has no execution logic of its own. It can loop forever if RDY stays low, so use `m6502_run` when you need a limit. An error from a tick is passed through, though earlier cycles have already happened.

### `m6502_run`

Calls `m6502_tick` exactly `budget` times, stopping mid-instruction if necessary; the next call carries on from there. It writes the count only on success. The arguments are checked even when `budget` is 0.

### `m6502_run_until`

`m6502_run` with a test after each cycle. It calls `m6502_tick` with a cycle record, then `stop(context, &cycle, result)`, and returns at the first `true` with that cycle already run and counted. `stopped` tells a stop from an exhausted budget, so a stop on the last cycle of the budget reads as stopped. Both outputs are written only on success, and the arguments are checked even when `budget` is 0. A breakpoint is `cycle->sync && cycle->addr == address`: the opcode fetch has happened, so the instruction is still in progress and the registers are not yet its result.

### `m6502_set_irq_line`

Stores the IRQ level (`true` = asserted); `poll_interrupts` reads it. Like the other line setters, it is meant to be called between ticks; from a bus callback, the change counts for the cycle in progress.

### `m6502_set_nmi_line`

NMI reacts to an **edge**, not a level. Going from inactive to asserted sets `nmi_latched`; holding the line does nothing more. An edge is dropped while reset has not yet reached its seventh cycle (`reset_pending` and `step < 6`); from the seventh cycle on it is latched. The level is always stored.

### `m6502_set_rdy_line`

`true` lets the CPU run; `false` stalls it on reads. `m6502_read_cycle` applies it.

### `m6502_set_so_line`

Stores the SO level and notes in `so_edge_pending` when it becomes asserted, which is the pin's falling edge. `apply_so` sets V on the next tick. Releasing the line does nothing.

### `m6502_get_registers`

Copies the registers out, with P normalized.

### `m6502_set_registers`

For a debugger. It succeeds only where `step` is 0, so the next cycle is an opcode fetch, and not while reset is pending or the CPU is jammed; otherwise it returns `M6502_ERROR_NOT_BETWEEN_INSTRUCTIONS` and changes nothing. It copies the registers in and normalizes P, so U reads as set and B as clear. It leaves the interrupt samples alone: an IRQ or NMI that was already due at the last cycle is taken at the next fetch even if the new P masks it.

### `m6502_get_status`

Returns just the normalized P.

### `m6502_get_cycle_count`

Returns `cycles`.

### `m6502_is_jammed`

Returns `jammed`.

### `m6502_get_snapshot`, `m6502_set_snapshot`, `m6502_check_snapshot`

`m6502_snapshot_t` mirrors the fields of `m6502_t` below, leaving out `bus`, `config` and `initialized`. `m6502_get_snapshot` copies them out and `m6502_set_snapshot` copies them back after `m6502_check_snapshot` accepts them. The check says only what could crash or confuse the sequencer: a `step` the opcode does not have (below its `max_cycles`; 0 to 6 in reset; 1 to 5 in a jam, which needs a JAM opcode), status with U set and B clear, no jam during reset, and `interrupt_entry` only with the BRK opcode. Everything else, addresses, data and the flags, is free. A refused snapshot changes nothing.

### Diagnostics: `copy_text`, `m6502_disassemble`, `m6502_get_trace`, `m6502_format_trace`

In `src/debug.c`; none of them changes the CPU.

- `copy_text` copies a finished line into the caller's buffer, or returns `M6502_ERROR_BUFFER_TOO_SMALL` and leaves it alone.
- `m6502_disassemble` reads the instruction through `peek` only and writes text such as `LDA ($10),Y`, with the length in bytes. Branches show their target. Undocumented opcodes start with `*`, and JAM and unstable ones say so. Its `names` list follows the order of `m6502_operation_t`.
- `m6502_get_trace` fills a `m6502_trace_t` from the CPU and the cycle `m6502_tick` just reported.
- `m6502_format_trace` turns a record into one line.

## The opcode table (`src/opcodes.c`)

### `ENTRY`, `DOC`, `UND`, `UNS`

Macros that keep each row to one line. `ENTRY` builds one `m6502_opcode_info_t` at index `code`; the other three fill in its two flags: documented, undocumented, and undocumented and unstable.

### `opcodes`

The 256 rows, indexed by opcode byte. It is `const`, so it can be shared freely.

### `m6502_get_opcode_info`

Returns `&opcodes[opcode]`. Every byte value is valid, so there is no error case.

## Tests

### `tests/test_bus.h` and `.c`: the bus spy

| Name | What it does |
|---|---|
| `M6502_TEST_BUS_MEMORY_SIZE` | 65536 |
| `m6502_test_bus_event_t` | One recorded access: cycle, address, data, direction, kind, SYNC |
| `m6502_test_bus_t` | The memory, a caller-supplied trace buffer, counts and an `overflow` mark |
| `record_access` | Appends an event; marks overflow instead of writing past the buffer |
| `bus_read`, `bus_write` | Callbacks that access memory and record it |
| `bus_peek` | Reads memory without recording, since it is not a bus cycle |
| `m6502_test_bus_init` | Clears memory and attaches the trace buffer |
| `m6502_test_bus_callbacks` | Returns an `m6502_bus_t` wired to the spy |

### `tests/test_cpu.c`: the opcode table check, disassembly and trace formatting

| Name | What it does |
|---|---|
| `matrix` | A second transcription of all 256 opcodes, in the 16 × 16 grid layout |
| `mnemonics` | Operation names in enum order, to turn text into `m6502_operation_t` |
| `modes` | Short mode codes with their enum value and length |
| `entry_matches` | Decodes one grid token and compares it with a table row |
| `test_opcode_table` | Checks all 256 rows and the totals (151 documented, 105 undocumented and so on) |
| `disassembles` | Places bytes in memory and compares the text and length |
| `test_disassembly` | Every addressing form, the labels, all 256 opcodes, small buffers, missing `peek`, and that `read` is never called |
| `test_trace_formatting` | The fields of a line, the bounds, and that the CPU is left as it was |

Writing the table twice catches typing mistakes: both copies would need the same error.

### `tests/test_cpp.cpp`: the C++ wrapper

Each test defines a bus, wraps it in `Cpu` and checks that the C library's behavior comes through unchanged. A test returns `false` through `CHECK`.

| Name | What it checks |
|---|---|
| `RecordingBus`, `BusWithoutPeek` | A bus that records every access and has `peek`, and one with neither |
| `the_bus_sees_each_access_with_its_kind` | The reset sequence and a load and a store, each access with its `Access` kind |
| `tick_step_and_run_count_cycles` | `cycle_count`, `step_instruction` and `run` |
| `run_until_stops_at_a_breakpoint` | `run_until` with a lambda that stops on an opcode fetch, and with a const callable that never does |
| `registers_can_be_set_only_between_instructions` | `set_registers` returns `false` in the middle of an instruction and changes nothing |
| `a_snapshot_restores_the_same_run` | `snapshot` and `restore` mid-instruction give the same run, and an impossible snapshot is refused |
| `the_input_lines_reach_the_cpu` | `set_irq` enters the handler, and `set_rdy` holds a read |
| `a_bus_without_peek_still_works` | No `peek` is installed, so the disassembler refuses |
| `peek_reaches_the_disassembler_and_causes_no_access` | `peek` is used by `m6502_disassemble` and makes no bus access |

### `tests/test_*.c`: behavior and bus traces

The tests below are split by subject across `test_main.c`, `test_reads.c`, `test_writes.c`, `test_arithmetic.c`, `test_stack.c` and `test_interrupts.c`; the file table above says what each holds, and `test_snapshot.c` and `test_cpu.c` hold the rest. Each file keeps its tests `static` and lists them in its own `run_<subject>_tests`, which `run_tests` in `test_common.c` runs in order and stops at the first failure; `main` in `test_main.c` calls them all. The helpers `same_trace`, `immediate_start` and the `check_*` read functions live in `test_common.c` because several files use them.

| Name | What it checks |
|---|---|
| `CHECK` | Macro: print the failing line and return `false` |
| `test_read`, `test_write` | Stub callbacks for tests that ignore memory |
| `test_initialization_and_getters` | Initial state, getters, line setters, independent instances |
| `test_invalid_initialization_and_outputs` | Errors leave the CPU and outputs unchanged |
| `test_bus_spy_records_accesses` | The spy itself records correctly |
| `test_reset_sequence` | All seven reset cycles, then the first fetch |
| `test_rdy_holds_reads` | RDY on each reset read and on the fetch |
| `test_fetch_starts_an_instruction` | State after a fetch; reset abandons the instruction |
| `test_nop_completes_in_two_cycles` | Full `NOP` trace, including PC wrapping from `$FFFF` |
| `test_rdy_holds_the_nop_dummy_read` | RDY on `NOP`'s second cycle |
| `same_trace` | Helper: two spies recorded identical accesses |
| `init_nop_machine` | Helper: a CPU about to reset into a run of `NOP`s |
| `test_run_consumes_exactly_the_budget` | `m6502_run` matches manual ticking |
| `test_run_until_ends_after_the_stopping_cycle` | `m6502_run_until`: the whole budget when nothing stops, the stopping cycle counted, a stop on the last cycle, and null arguments; `stop_probe_t` and `stop_at_call` are its callback |
| `test_step_stops_at_boundaries` | `m6502_step_instruction` stops in the right places |
| `test_wrapper_errors_leave_outputs` | Errors from both wrappers |
| `immediate_start`, `check_immediate` | Helpers: starting registers, and one immediate instruction with its full trace |
| `test_immediate_loads` | Trace, registers, N, Z and PC for `LDA`, `LDX` and `LDY` with four values |
| `check_read` | Helper: one memory read with its full trace, including any dummy read of an indexed mode |
| `check_memory_read` | Helper: `check_read` for zero page and absolute |
| `test_memory_loads` | `LDA`, `LDX` and `LDY` from three zero-page and three absolute addresses |
| `test_logic` | Trace, A, N, Z and PC for `AND`, `ORA` and `EOR` in immediate, zero-page, absolute, zero page,X, absolute indexed and indirect modes |
| `test_compares` | Trace, C, N, Z and untouched registers for `CMP`, `CPX` and `CPY` in immediate, zero-page and absolute modes, and `CMP` zero page,X, absolute indexed and indirect |
| `test_bit` | Trace, N, V, Z and untouched registers for `BIT` in zero page and absolute |
| `test_documented_memory_operations_are_complete` | All 99 documented load, store, logic, `BIT`, compare, shift, `INC` and `DEC` opcodes run, in the table's minimum and maximum cycles |
| `check_branch` | Helper: one branch with its full trace |
| `test_branch_conditions` | All eight branches, taken and not taken |
| `test_branch_offsets` | Signed offsets, both page ends and PC wrap |
| `test_branch_page_crossing` | Forward and backward crossings, `$FFFF` wrap both ways |
| `expect_cycle` | Helper: append one expected bus cycle |
| `check_write` | Helper: one store or memory read-modify-write with its full trace |
| `test_stores` | All 13 documented stores and the four of `SAX` on both sides of their boundary |
| `modify_cases` | Old value, result and flags, two per operation |
| `test_memory_modify` | All 24 memory read-modify-write opcodes, including both writes |
| `test_modify_and_combine` | The `SLO`, `RLA`, `SRE`, `RRA`, `DCP` and `ISC` opcodes on both sides of a page: both writes, A and the flags |
| `test_combined_register_opcodes` | `ANC`, `ALR`, `ARR` in both modes, `AXS`, `$EB`, and the unindexed `LAX` forms |
| `test_unofficial_nops` | All 27 unofficial `NOP`s are counted; those that do not index have their reads checked |
| `test_unstable_reads` | `XAA` and `LXA` under four magic values, and `LAS` on both sides of a page |
| `check_masked_run`, `check_masked`, `test_masked_stores`, `test_masked_stores_after_an_rdy_stall` | `SHX`, `SHY`, `AHX` and `TAS` with and without a page crossing, with the full trace, and with RDY held on the read before the write |
| `test_nmi_edge_during_reset` | An NMI edge at each cycle of reset: dropped before the seventh, taken after one instruction from the seventh on |
| `test_jam` | All 12 JAMs: the locked reads, RDY, IRQ and NMI, the wrappers and reset |
| `test_reset_at_every_cycle` | Reset in any cycle of every opcode, also during interrupt entry and after an RDY hold, leaves the CPU running like a freshly initialized one |
| `test_accumulator_modify` | The four shifts and rotates on A |
| `test_implied_instructions` | Trace, registers and flags for the 18 implied opcodes |
| `test_binary_arithmetic` | Carry, borrow, overflow, N and Z for `ADC` and `SBC` in all eight modes |
| `test_decimal_arithmetic` | NMOS decimal results and flags, including invalid BCD digits |
| `run_immediate`, `signed_high` | Helpers for the exhaustive decimal test |
| `test_decimal_arithmetic_exhaustively` | Every A, operand and carry against Bruce Clark's Appendix A model |
| `test_set_registers` | `m6502_set_registers` between instructions, P normalized, and refusals in the middle of an instruction, with reset pending and when jammed |
| `test_decimal_disabled` | With `decimal_disabled`, `ADC`, `SBC` and `ARR` give the binary results for every A, operand and carry, D stays a flag, and a zeroed config keeps decimal mode |
| `poke_t`, `R`, `W`, `COUNT` | A byte to preload, shorthands for expected read and stack-write cycles, and an array length |
| `check_sequence` | Helper: one instruction over preloaded memory, with its full trace and registers |
| `test_stack_push`, `test_stack_pull` | `PHA`, `PHP`, `PLA`, `PLP`, SP wrap and the B and U bits |
| `test_jumps` | `JMP` absolute and indirect, including the page wrap |
| `test_subroutines` | `JSR` and `RTS` |
| `test_brk_and_rti` | `BRK` entry and `RTI` return |
| `rdy_run_t`, `run_held` | Helpers: one instruction with RDY low before a chosen cycle |
| `test_rdy_on_every_read_cycle` | Every read cycle of every opcode but the JAMs held once and twice, including the fixed-address case, and RDY low in every write cycle |
| `cycles_t`, `lines_t`, `during` | When IRQ, NMI and RDY change in a run |
| `check_lines`, `CHECK_LINES`, `at_8000` | Helpers: run with those changes and check every address |
| `test_irq_entry_and_polling`, `test_nmi_entry`, `test_branch_polling` | Entry sequences, masking, CLI, SEI, PLP, RTI and branch polls, including an IRQ that is gone before a page-crossing branch ends |
| `test_nmi_during_an_interrupt_sequence` | Vector takeover and late edges |
| `test_interrupts_with_rdy` | Polls during held cycles, and pushes that RDY cannot stop |
| `v_after_so`, `test_so_sets_v` | The first SO edge that leaves V set after each instruction that writes V |
| `test_so_edge_only_and_no_extra_cycle` | Only the falling edge sets V, and it costs no cycle |
| `test_interrupt_results_and_reset` | SYNC, step outcome, and reset dropping NMI |
| `access_t`, `check_accesses`, `test_control_sequences_together` | Reset, stack, control flow, NMI, BRK and IRQ back to back with every bus access checked, then a reset in the middle of `JSR` |
| `test_indexed_loads` | `LDA`, `LDX` and `LDY` indexed, with and without a wrap or page crossing |
| `check_indirect_read` | Helper: one `(zero-page,X)` or `(zero-page),Y` read with its full trace |
| `test_indexed_reads_at_page_boundaries` | All 29 documented indexed reads, the four of `LAX` and the twelve indexed `NOP`s on both sides of their page or zero-page boundary |
| `check_indirect` | Helper: both indirect forms of one operation |
| `test_indirect_lda` | `LDA` in both indirect modes, with pointer wrap and page crossing |
| `check_absolute_indexed` | Helper: the absolute,X and absolute,Y forms of one operation |
| `check_rdy_on_indexed_lda` | Helper: hold each cycle of an indexed `LDA` once |
| `test_snapshot_keeps_every_field`, `snapshots_equal`, `snapshot_survives` | Every member of `m6502_snapshot_t` set to a non-default value (three snapshots, as reset and a jam exclude each other) comes back unchanged from `m6502_set_snapshot` then `m6502_get_snapshot`; a `_Static_assert` on the struct's size fails when a field is added without covering it here |
| `test_snapshot_round_trip` | A snapshot taken at every cycle of random programs, restored into a second CPU, which then runs identically |
| `test_snapshot_rejects_impossible_states` | `m6502_check_snapshot` and `m6502_set_snapshot` refuse each state the CPU cannot be in, leaving the CPU unchanged; a jammed CPU is accepted at steps 1 and 5 and refused at 0 and 6 |
| `test_accepted_random_snapshots_run_safely` | Random snapshots that pass the check run under the sanitizers without a fault |
| `test_quiet_held_reads` | The same NOP program with `quiet_held_reads` off and on: held cycles report `held`, the quiet CPU makes no `read` call and reports data 0 in them, and the program runs the same |
| `test_quiet_held_cpu_still_writes` | A quiet CPU still makes a write while RDY is low |
| `run_*_tests` | One per test file: the file's tests in a table, run by `run_tests` |
| `run_tests` | Helper in `test_common.c`: run a table of tests, stop at the first failure |
| `main` | Calls every `run_*_tests`; exit status 1 on the first failure |

### `tests/test_singlestep.c`: the dataset runner

Each dataset case gives a starting state, the expected final state and every bus cycle in between.

| Name | What it does |
|---|---|
| `MAX_CYCLES`, `MAX_RAM` | Size limits for one case |
| `byte_t` | An address and its value |
| `state_t` | Registers plus the memory bytes that matter |
| `access_t` | One bus access: address, data, read or write |
| `case_t` | Name, initial state, final state, cycles |
| `machine_t` | 64 KB of memory, the last access and its kind, and an access counter |
| `parser_t` | Position in the text and an `ok` flag |
| `match` | Skips spaces and consumes a token if it is next |
| `expect` | Like `match`, but a miss marks the parse as failed |
| `number`, `string` | Read one value, with range and length checks |
| `field` | Reads `"key": number,` |
| `parse_state`, `parse_case` | Read one state or one whole case |
| `bus_read`, `bus_write` | Callbacks that record the access |
| `run_case` | Loads the state, ticks once per listed cycle, compares everything, and requires an opcode fetch and SYNC on the first cycle only; returns what differed or `NULL` |
| `read_file` | Loads a whole file into memory |
| `run_file` | Runs every case for one opcode and prints the totals |
| `main` | `m6502_singlestep DIRECTORY [OPCODE...]`; with no opcode, all 256 |

The parser accepts only the dataset's exact layout, so a format change fails loudly instead of being skipped.

### `tests/test_seddon.c`: Tom Seddon's test runner

| Name | What it does |
|---|---|
| `bus_read`, `bus_write` | Flat 64 KB memory |
| `main` | Loads the image at `$2000`, runs it, counts instruction fetches at its begin, pass and fail hooks until its finish hook, and prints what reaches its character hook |

`m6502_seddon IMAGE` passes if the image finishes, at least one test ran and every one that began passed. CMake adds the test when `M6502_SEDDON_DIR` is set.

### `tests/test_klaus.c`: the test program runner

Built always, run only with `M6502_KLAUS_DIR`. Each program is a 64 KB image that reports its result by looping on one instruction.

| Name | What it does |
|---|---|
| `FEEDBACK_PORT`, `CYCLE_LIMIT`, `TRAP_REPEATS` | The interrupt test's feedback register, a bound on a runaway program, and how often an instruction must repeat to count as a trap |
| `machine_t` | Memory, the CPU, the start address and the feedback switch |
| `bus_read` | Reads memory, answering reset's vector reads with the start address |
| `bus_write` | Writes memory; a write to the feedback register drives IRQ and NMI |
| `main` | `m6502_klaus IMAGE START SUCCESS [--feedback] [--zero ADDRESS]` |

`M6502_IMAGES_DIR` points at the `tests` directory of fake6502, and `tests/images.cmake` calls the `m6502_image_test` function, defined in `CMakeLists.txt`, once per image with its start and success addresses. Each becomes a test that runs `m6502_klaus` on the image.

`tests/klaus/assemble.cmake` builds the decimal and interrupt images before those tests run. It switches on the decimal test's N, V and Z checks, ends it in a trap, and replaces two interrupt checks with `NOP`s; `README.md` says why.

### `examples/flat_memory.c`: embedding the CPU

`machine_t` holds the 64 KB of memory and `timer`, a peripheral that counts cycles. `read_memory`, `write_memory` and `peek_memory` are the bus callbacks. `main` installs `program`, which adds 10 down to 1, and the reset vector, then calls `m6502_tick` once per cycle and advances `timer` after each. At each opcode fetch it prints the disassembled instruction, and it stops at the `JMP` to itself. It fails if the sum or the cycle count is wrong, and CTest runs it as `m6502_example_flat_memory`.

### `examples/devices.c`: devices, IRQ and NMI

`machine_t` holds the memory, and `irq_acknowledged`, which `write_bus` sets when the program writes `$D000`; writes to `$D001` print a character. The program in `main_program` waits for three NMIs and prints `OK`; `irq_handler` acknowledges the timer and counts the interrupt, and `nmi_handler` counts the NMI. `main` clocks the devices after each `m6502_tick`: every 100th cycle it asserts the IRQ line, which stays asserted until the acknowledged write has been seen and `m6502_set_irq_line(false)` is called between ticks; every 500th it asserts NMI for one cycle and releases it on the next, because the CPU reacts to the edge. It prints the cycle at which each handler's first instruction is fetched, and fails if the NMI count is not 3 or the program's IRQ count differs from the number of acknowledgements the bus saw.

### `examples/c64_banking.h` and `c64_banking.c`: the 6510 port and C64 banking

Outside the library, which models the NMOS 6502 only. `m6510_port_t` holds the direction register, the output latch and `pins`, the levels the machine drives. `m6510_port_levels` gives `(data & ddr) | (pins & ~ddr)`, which `m6510_port_read` returns for `$01` and `c64_zone` uses to say what a read of an address sees: RAM, BASIC ROM, KERNAL ROM, character ROM or I/O. The header's comment separates what the C64-Wiki pages give (the registers, the bit meanings, the mode table) from what is chosen (the read rule, the reset values, writes under ROM). `machine_t` in the example holds RAM and the three stand-in ROMs; `read_bus` and `write_bus` try the port first, then ask `c64_zone`. `mode_table_matches` checks all eight combinations against the wiki's table, and `main_program`'s bytes read `$A000` with BASIC in, write RAM under it, switch it out and read the RAM, then switch I/O in and read `$01` back.

### `examples/nes_map.h` and `nes_map.c`: the NES address map

Outside the library, on top of `page_bus.h`. `nes_map` maps 2 KB of RAM over `$0000`-`$1FFF` (so it mirrors four times), a PPU device over `$2000`-`$3FFF` and the PRG ROM over `$8000`-`$FFFF`, and returns false if any mapping fails. The APU and I/O registers, the cartridge space and PRG RAM are left unmapped, because the page table cannot split `$4000`-`$401F` from `$4020` on; the header's comment says how a host fills them in. `nes_cpu_config` returns a config with `decimal_disabled` set. In the example, `ppu_t` records which register an access reached, from the offset from `$2000` masked to 3 bits; the program stores through `$0800`, reads `$1800` and `$3456`, then adds `$19` and `$01` with D set, and `main` checks the RAM mirror, the PPU register and the binary sum `$1A`. What the header documents, and what it leaves out (OAM and DMC DMA, the mapper, the 2A07), is in its comment.

### `examples/benchmark.c`: how fast the CPU runs

`program` loops through zero-page, absolute-indexed and indirect-indexed accesses, a read-modify-write, the stack, a `JSR` and a branch. `run_mode` runs it for at least a budget of cycles in one of four ways (`MODE_RUN`, `MODE_TICK`, `MODE_TICK_INFO`, `MODE_STEP`) and times it with `timespec_get`. `modes_agree` first runs 1,000,003 cycles, a stop inside an instruction, through `m6502_run` and through `m6502_tick` and fails unless the registers and a hash of memory match and the program has run. `main` prints millions of cycles per second and nanoseconds per cycle for each mode. It is not registered with CTest, because a timing result is not a pass or fail.

### `examples/page_bus.h` and `page_bus.c`: a ready-made bus

Outside the library. `page_bus_t` is a table of 256 `page_bus_page_t` entries plus `latch`, the last byte on the data bus. An entry has a `read` pointer, a `write` pointer, or a `device` with the `base` its offsets count from; `page_bus_map_ram`, `page_bus_map_rom` (both through `page_bus_map_memory`), `page_bus_map_device` and `page_bus_unmap` fill entries over a range of pages, return false for a bad range or size and change nothing then. Memory repeats when the region is longer than its block, which is how 2 KB of RAM mirrors. `page_bus_read` and `page_bus_write` are the CPU callbacks: memory is a pointer access, a device is called with its offset, a read of nothing returns `latch`, and every access sets `latch` to the byte on the bus. `page_bus_peek` returns memory, the device's `peek` if it has one, or `latch`, and changes nothing. `page_bus_cpu_bus` packs the three into an `m6502_bus_t`. In the example, `device_t` counts its reads and `device_peek` does not, `program` writes through a RAM mirror, to ROM and to the device and reads nothing at `$4000`, and `main` checks each result, that `$4000` reads back its high byte (the last byte fetched), and that a peek changes no counter and not the latch.

### `examples/dma.c`: stalling the CPU through RDY

`program` stores to `$D000`, which `write_bus` takes as the DMA start, then runs `LDA #$77` and `STA $0400`. `run` ticks the CPU one cycle at a time; after the write it calls `m6502_set_rdy_line(false)`, and every cycle whose `cycle.held` is set belongs to the engine: `dma_cycle` spends the first as the halted cycle and then alternates a read into `latch` and a write into `destination`. After 513 held cycles it sets RDY again. `run` checks the copy, that the stall is 513 cycles, and that the marker store comes `513 + 6` cycles after the DMA start, so the CPU lost exactly the DMA. `main` runs it twice: by default the CPU's repeated read reaches `read_bus` on each held cycle (513 calls), and with `quiet_held_reads` it never does. A real NES takes 513 or 514 cycles, because of an alignment cycle that this does not model.

### `tests/test_perfect6502.c`: the netlist comparison

Built only with `M6502_PERFECT6502_DIR`. The chip and the core run the same memory image with the same input lines, and address, data and direction must match on every cycle.

| Name | What it does |
| --- | --- |
| `chip_start`, `chip_stop`, `chip_cycle` | Start a chip on cleared memory, free it, run one CPU cycle with the given pins |
| `chip_sync`, `chip_registers` | SYNC and the chip's registers, used to line up a reset in mid-program |
| `chip_pins_t`, `chip_bus_t`, `span_t`, `inputs_t`, `machine_t` | Pins, one bus cycle, a range of cycles, a run's input changes, the core's memory |
| `read_memory`, `write_memory`, `print_access` | The core's bus callbacks and the mismatch report |
| `next_random`, `random_byte`, `active`, `put` | Repeatable random bytes, span test, copy into memory |
| `start_core` | Put the core where the chip is after power-on and request reset |
| `compare` | Run both and compare each cycle |
| `find_landing` | Run the core alone to find where an instruction goes next |
| `overlaps_dump` | Whether a register dump would overwrite a range |
| `build_case` | Random memory and registers, one instruction, and a register dump where it goes |
| `compare_opcodes` | 16 programs per opcode, half of them with RDY dropping, except `LAS` (the netlist gets it wrong) and the JAMs. `ANC`, `ALR` and `ARR` always get `#$FF`, because the netlist loses their AND |
| `compare_jams` | All 12 JAMs with IRQ, NMI and RDY changing |
| `compare_sweep` | Every opcode but `LAS` with IRQ, NMI, SO or RDY changing at each cycle around it, alone and in pairs. Run by `m6502_perfect6502 --sweep`, not by CTest, as it takes minutes |
| `compare_reset_line` | RES held during a program |
| `SNIPPETS`, `compare_interrupts` | Random programs with IRQ, NMI, SO and RDY changing at random |
| `compare_input_lines` | IRQ, NMI, RDY and SO changes; cases the core cannot match yet name their plan step |

The chip pushes P, A, X and Y after the instruction (`DUMP`), which is how registers are compared without reading them out. `chip_cycle` changes RDY between the two clock phases, so that it means what `m6502_set_rdy_line` before a tick means. The core runs with `unstable_magic` 0, which is what the netlist's `XAA` and `LXA` behave as.

