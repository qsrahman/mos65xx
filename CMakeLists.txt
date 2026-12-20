cmake_minimum_required(VERSION 3.21)

project(mos65xx VERSION 0.1.0 LANGUAGES C)

# A project that embeds the library with add_subdirectory gets neither its tests nor CTest.
if(PROJECT_IS_TOP_LEVEL)
    include(CTest)
endif()

option(M6502_STRICT_WARNINGS "Treat warnings as errors and enable extra diagnostics" OFF)
option(M6502_SANITIZE "Build with AddressSanitizer (plus UBSan on GCC/Clang)" OFF)
set(M6502_SINGLESTEP_DIR "" CACHE PATH "SingleStepTests 65x02 6502/v1 directory; empty skips it")

set(M6502_PERFECT6502_DIR "" CACHE PATH "perfect6502 checkout; empty skips the netlist comparison")
set(M6502_KLAUS_DIR "" CACHE PATH "Klaus Dormann's test files; empty skips them")

set(M6502_WARNING_FLAGS)
if(MSVC)
    list(APPEND M6502_WARNING_FLAGS /W4)
else()
    list(APPEND M6502_WARNING_FLAGS -Wall -Wextra -Wpedantic)
endif()
if(M6502_STRICT_WARNINGS)
    if(MSVC)
        list(APPEND M6502_WARNING_FLAGS /WX)
    else()
        list(APPEND M6502_WARNING_FLAGS -Werror -Wconversion -Wshadow)
    endif()
endif()

add_library(m6502 STATIC src/m6502.c src/opcodes.c)
set_target_properties(m6502 PROPERTIES
    C_STANDARD 17
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
)
target_compile_features(m6502 PUBLIC c_std_17)
target_include_directories(m6502 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_options(m6502 PRIVATE ${M6502_WARNING_FLAGS})
# PUBLIC so that anything linking the library is instrumented and links the runtime.
if(M6502_SANITIZE)
    if(MSVC)
        target_compile_options(m6502 PUBLIC /fsanitize=address)
    else()
        target_compile_options(m6502 PUBLIC -fsanitize=address,undefined -fno-sanitize-recover=all)
        target_link_options(m6502 PUBLIC -fsanitize=address,undefined)
    endif()
endif()

if(PROJECT_IS_TOP_LEVEL AND BUILD_TESTING)
    add_executable(m6502_tests tests/test_main.c tests/test_cpu.c tests/test_bus.c)
    set_target_properties(m6502_tests PROPERTIES
        C_STANDARD 17
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
    )
    target_compile_options(m6502_tests PRIVATE ${M6502_WARNING_FLAGS})
    target_link_libraries(m6502_tests PRIVATE m6502)
    add_test(NAME m6502_tests COMMAND m6502_tests)

    # Always built, so it cannot rot; registered as a test only when the external data is given.
    add_executable(m6502_singlestep tests/test_singlestep.c)
    set_target_properties(m6502_singlestep PROPERTIES
        C_STANDARD 17
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
    )
    target_compile_options(m6502_singlestep PRIVATE ${M6502_WARNING_FLAGS})
    target_compile_definitions(m6502_singlestep PRIVATE $<$<BOOL:${MSVC}>:_CRT_SECURE_NO_WARNINGS>)
    target_link_libraries(m6502_singlestep PRIVATE m6502)
    if(M6502_SINGLESTEP_DIR)
        # Add each opcode here as it is implemented.
        add_test(NAME m6502_singlestep
            COMMAND m6502_singlestep "${M6502_SINGLESTEP_DIR}" 00 01 03 04 05 06 07 08 09 0a 0b 0c 0d 0e 0f 10 11 13 14 15 16 17 18 19 1a 1b 1c 1d 1e 1f 20 21 23 24 25 26 27 28 29 2a 2b 2c 2d 2e 2f 30 31 33 34 35 36 37 38 39 3a 3b 3c 3d 3e 3f 40 41 43 44 45 46 47 48 49 4a 4b 4c 4d 4e 4f 50 51 53 54 55 56 57 58 59 5a 5b 5c 5d 5e 5f 60 61 63 64 65 66 67 68 69 6a 6b 6c 6d 6e 6f 70 71 73 74 75 76 77 78 79 7a 7b 7c 7d 7e 7f 80 81 82 83 84 85 86 87 88 89 8a 8c 8d 8e 8f 90 91 94 95 96 97 98 99 9a 9d a0 a1 a2 a3 a4 a5 a6 a7 a8 a9 aa ac ad ae af b0 b1 b3 b4 b5 b6 b7 b8 b9 ba bc bd be bf c0 c1 c2 c3 c4 c5 c6 c7 c8 c9 ca cb cc cd ce cf d0 d1 d3 d4 d5 d6 d7 d8 d9 da db dc dd de df e0 e1 e2 e3 e4 e5 e6 e7 e8 e9 ea eb ec ed ee ef f0 f1 f3 f4 f5 f6 f7 f8 f9 fa fb fc fd fe ff)
    endif()

    # Klaus Dormann's tests are GPL-3.0 and stay outside the repository.
    add_executable(m6502_klaus tests/test_klaus.c)
    set_target_properties(m6502_klaus PROPERTIES
        C_STANDARD 17
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
    )
    target_compile_options(m6502_klaus PRIVATE ${M6502_WARNING_FLAGS})
    target_compile_definitions(m6502_klaus PRIVATE $<$<BOOL:${MSVC}>:_CRT_SECURE_NO_WARNINGS>)
    target_link_libraries(m6502_klaus PRIVATE m6502)
    if(M6502_KLAUS_DIR)
        find_program(M6502_CA65 ca65 REQUIRED)
        find_program(M6502_LD65 ld65 REQUIRED)
        set(klaus_out "${CMAKE_CURRENT_BINARY_DIR}/klaus")
        add_test(NAME m6502_klaus_assemble
            COMMAND ${CMAKE_COMMAND} "-DSOURCE_DIR=${M6502_KLAUS_DIR}" "-DOUTPUT=${klaus_out}"
                "-DCA65=${M6502_CA65}" "-DLD65=${M6502_LD65}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/klaus/assemble.cmake")
        set_tests_properties(m6502_klaus_assemble PROPERTIES FIXTURES_SETUP klaus)
        # The addresses are the success traps of the pinned versions (see README.md).
        add_test(NAME m6502_klaus_functional
            COMMAND m6502_klaus "${M6502_KLAUS_DIR}/6502_functional_test.bin" 0x0400 0x3469)
        add_test(NAME m6502_klaus_decimal
            COMMAND m6502_klaus "${klaus_out}/decimal.bin" 0x0200 0x024B --zero 0x000B)
        add_test(NAME m6502_klaus_interrupt
            COMMAND m6502_klaus "${klaus_out}/interrupt.bin" 0x0400 0x06F5 --feedback)
        set_tests_properties(m6502_klaus_decimal m6502_klaus_interrupt
            PROPERTIES FIXTURES_REQUIRED klaus)
    endif()

    # The netlist data is CC BY-NC-SA 3.0: it stays in its own checkout and is linked into this
    # test program only, never into the library.
    if(M6502_PERFECT6502_DIR)
        add_library(perfect6502 STATIC
            tests/perfect6502_chip.c tests/perfect6502_sim.c)
        target_include_directories(perfect6502 PRIVATE "${M6502_PERFECT6502_DIR}")
        target_compile_options(perfect6502 PRIVATE $<IF:$<BOOL:${MSVC}>,/w,-w;-fno-common>)
        add_executable(m6502_perfect6502 tests/test_perfect6502.c)
        set_target_properties(m6502_perfect6502 PROPERTIES
            C_STANDARD 17
            C_STANDARD_REQUIRED ON
            C_EXTENSIONS OFF
        )
        target_compile_options(m6502_perfect6502 PRIVATE ${M6502_WARNING_FLAGS})
        target_link_libraries(m6502_perfect6502 PRIVATE perfect6502 m6502)
        add_test(NAME m6502_perfect6502 COMMAND m6502_perfect6502)
    endif()
endif()
