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
            COMMAND m6502_singlestep "${M6502_SINGLESTEP_DIR}" 00 01 05 06 08 09 0a 0d 0e 10 11 15 16 18 19 1d 1e 20 21 24 25 26 28 29 2a 2c 2d 2e 30 31 35 36 38 39 3d 3e 40 41 45 46 48 49 4a 4c 4d 4e 50 51 55 56 58 59 5d 5e 60 61 65 66 68 69 6a 6c 6d 6e 70 71 75 76 78 79 7d 7e 81 84 85 86 88 8a 8c 8d 8e 90 91 94 95 96 98 99 9a 9d a0 a1 a2 a4 a5 a6 a8 a9 aa ac ad ae b0 b1 b4 b5 b6 b8 b9 ba bc bd be c0 c1 c4 c5 c6 c8 c9 ca cc cd ce d0 d1 d5 d6 d8 d9 dd de e0 e1 e4 e5 e6 e8 e9 ea ec ed ee f0 f1 f5 f6 f8 f9 fd fe)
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
