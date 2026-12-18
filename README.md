# mos65xx

A reusable, dependency-free C17 library for the original NMOS MOS Technology 6502, designed for cycle-by-cycle bus execution with caller-owned memory and peripherals. The current source is a build-and-test scaffold; CPU behavior will be added incrementally.

## Build and test

Requires CMake 3.21 or newer and a C17 compiler. The default build and tests require no network access.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```
