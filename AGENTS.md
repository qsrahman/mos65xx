# Repository Instructions

## Authority and workflow

- `SPECS.md` is normative for processor behavior, API, tests, and acceptance.
- `PLAN.md` contains review-sized steps.
- If instructions conflict, follow `SPECS.md` and flag the conflict before changing behavior.
- For emulator implementation, do one pending plan step per turn and stop for user review before continuing.
- Before a step, state its goal, expected files, and test gate.
- Run focused tests for each step and the full local suite at phase gates. Keep default builds offline.
- Research unresolved hardware behavior; document evidence and the chosen profile. Never invent bus sequences.
- Preserve API compatibility unless a plan step requires a documented change.

## Project constraints

Follow the language, ownership, file-layout, and scope rules in `SPECS.md` §§5 and 14. Add files or dependencies only for a concrete need.

## Engineering and validation

Follow the coding, portability, cycle, bus-trace, opcode-coverage, and test requirements in `SPECS.md`. Do not replace real bus accesses with idle cycles or collapse micro-operations into instruction-at-a-time execution. Review licensing before copying external code or data.

Use the CMake/CTest workflow in `SPECS.md`; run sanitizers where available. Do not claim a check passed unless it ran and its result was verified. Documentation-only changes need no build unless documentation tests exist.

## Documentation and reporting

Keep `SPECS.md` authoritative and avoid repeating it in other documents. `README.md` covers user-facing build and API entry points. `ONBOARDING.md` walks through the code as it exists; update it in the same change that adds, changes, or removes a function, type, file, or test, and do not restate `SPECS.md` or `PLAN.md` in it. Add no other architecture, instruction-set, or testing guide.

At each step, report what changed, files, validation, bus-trace coverage, known limitations, and the next pending plan step. Do not mark a step complete without its gate or claim full cycle compatibility before all acceptance criteria in `SPECS.md` pass.
