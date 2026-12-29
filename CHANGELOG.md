# Changelog

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the versions follow [Semantic Versioning](https://semver.org/). Within a major version the public API in `include/m6502.h` stays source compatible, and the shared library's soname is its major version.

## [Unreleased]

## [1.3.0] - 2026-12-29

### Added

- `m6502_benchmark`, which times `m6502_run`, `m6502_tick` and `m6502_step_instruction` in millions of cycles per second. It is not a CTest test.
- `examples/page_bus.h` and `page_bus.c`: a ready-made bus as a copy-and-use helper outside the library, mapping pages of RAM (with mirrors), ROM, devices and open bus, with a CTest-run demo.
- `examples/nes_map.h` and `nes_map.c`: the NES CPU address map and the 2A03 config as a copy-and-use helper outside the library, with a CTest-run demo.
- `examples/dma.c`: a DMA engine that stalls the CPU through RDY, with and without `quiet_held_reads`, run by CTest.

### Changed

- `examples/nes_map.h` maps the NES address space onto `page_bus.h` with `nes_map` instead of decoding addresses with `nes_decode` and `nes_region_t`, which are removed; copy `page_bus.h` with it. `nes_cpu_config` is unchanged.
- The interrupt-state fields of `m6502_t` and `m6502_snapshot_t` have clearer names: `irq_seen`, `irq_due`, `nmi_seen`, `nmi_due` and `nmi_pending` are now `irq_last_poll`, `irq_prev_poll`, `nmi_last_poll`, `nmi_prev_poll` and `nmi_latched`. Behavior and the order of the snapshot's fields are unchanged; code that names these fields must be updated.
- `m6502_t` and `m6502_snapshot_t` also rename `high_fixed`, `mask_lost`, `held`, `so_edge`, `so_blocked` and `interrupting` to `index_fixed`, `store_unmasked`, `rdy_held`, `so_edge_pending`, `so_edge_blocked` and `interrupt_entry`. `m6502_cycle_info_t::held` keeps its name.
- `m6502_t` and `m6502_snapshot_t` rename `addr`, `base` and `data` to `work_addr`, `unindexed_addr` and `carried_data`. `m6502_cycle_info_t::addr` and `data` keep their names.
- The C64 helper's header now separates what the C64-Wiki and C64 OS pages document (an input reads its pin, the banking lines and the cassette sense line have pull-ups, a write to ROM reaches the RAM beneath) from what it chooses (what an output bit reads back, the reset values, `$00` and bits 6 and 7).
- `m6502_tick` (and so `m6502_run` and `m6502_step_instruction`) returns `M6502_ERROR_INVALID_STATE` for a `step` that the instruction in progress does not have, as it already did in reset, instead of running it as the instruction's last cycle. No bus access is made and no cycle is counted. A CPU driven only through the API never gets there; only code that writes `m6502_t`'s private fields can.

## [1.2.0] - 2026-12-26

### Added

- `m6502_run_until`: `m6502_run` with a callback that sees every cycle and can end the run, for breakpoints and watchpoints. `Cpu::run_until` in the C++ wrapper takes a lambda.
- `examples/devices.c`, a host with a timer IRQ, a periodic NMI and a console register, run by CTest.
- `examples/c64_banking.h` and `c64_banking.c`: the 6510 I/O port and the C64 memory banking it selects, as a copy-and-use helper outside the library, with a CTest-run demo. The header says which behaviors are documented and which are chosen.

### Fixed

- Strict-warning build errors on GCC (a disassembler format that could in theory overflow) and on MSVC (casts of constants, in the library and the tests). The library's behavior is unchanged.

## [1.1.0] - 2026-12-26

### Added

- `find_package(mos65xx)` support. `cmake --install` installs the library, `m6502.h`, `m6502.hpp` and the CMake package, and the targets are named `mos65xx::m6502` and `mos65xx::m6502_cpp` both there and under `add_subdirectory`. The install rules exist only when this is the top-level project (`M6502_INSTALL`).
- Shared library: `-DBUILD_SHARED_LIBS=ON` builds `libm6502.so.1`, `libm6502.1.dylib` or `m6502.dll`, versioned 1.1.0. Every public function carries the new `M6502_API` macro, which is empty in a static build, and all other symbols are hidden.
- A README quickstart.
- CI builds shared libraries on Linux, macOS and Windows and an AddressSanitizer and UBSan job, and builds a program against the installed library in every entry.

## [1.0.0] - 2026-12-25

The first release: a cycle-accurate, dependency-free C17 library for the original NMOS 6502.

### Added

- All 256 opcodes: the 151 documented ones, with NMOS decimal mode, and the 105 undocumented ones, including the unstable ones and JAM, with one fixed behavior set by `m6502_config_t.unstable_magic`.
- Execution one cycle at a time (`m6502_tick`), per instruction (`m6502_step_instruction`) or for an exact cycle budget (`m6502_run`), each cycle with one real bus access.
- Reset, IRQ, NMI (edge latch, polling latency, vector hijack), RDY stalls and the SO pin.
- Snapshots of the CPU at any cycle, `m6502_set_registers`, a disassembler and a cycle trace formatter.
- `m6502_config_t.quiet_held_reads`, for hosts where another device owns the bus while RDY is low, and `decimal_disabled`, for the Ricoh 2A03.
- `cpp/m6502.hpp`, an optional header-only C++17 wrapper.
- A flat-memory example, and an offline test suite with opt-in comparisons against SingleStepTests, Klaus Dormann's tests, Tom Seddon's tests, the fake6502 images and the perfect6502 netlist.

[Unreleased]: https://github.com/qsrahman/mos65xx/compare/v1.3.0...HEAD
[1.3.0]: https://github.com/qsrahman/mos65xx/compare/v1.2.0...v1.3.0
[1.2.0]: https://github.com/qsrahman/mos65xx/compare/v1.1.0...v1.2.0
[1.1.0]: https://github.com/qsrahman/mos65xx/compare/v1.0.0...v1.1.0
[1.0.0]: https://github.com/qsrahman/mos65xx/releases/tag/v1.0.0
