# Implementation Phase Guide

Phase map only: `SPECS.md` defines requirements, `AGENTS.md` defines workflow, and `PLAN.md` provides actionable steps and test gates.

## Phase map

| Phase | Scope | Plan steps |
|---|---|---|
| 0 | Repository and CMake foundation | 0.1–0.2 |
| 1 | Public API, bus, initialization, and reset | 1.1–1.4 |
| 2 | Sequencer, opcode metadata, and wrappers | 2.1–2.4 |
| 3 | Documented reads and addressing | 3.1–3.6 |
| 4 | Indexed-read and branch audit | 4.1–4.3 |
| 5 | Stores and read-modify-write | 5.1–5.4 |
| 6 | Arithmetic, decimal mode, and implied instructions | 6.1–6.3 |
| 7 | Stack, control flow, interrupts, and pins | 7.1–7.6 |
| 8 | Complete documented-opcode audit | 7.7 |
| 9 | Stable undocumented instructions and NOPs | 8.1–8.4 |
| 10 | Unstable instructions and JAM | 9.1–9.4 |
| 11 | External tests and compatibility validation | 10.1–10.4 |
| 12 | Disassembly and cycle tracing | 11.1–11.2 |
| 13 | Example and release readiness | 12.1–12.3 |
