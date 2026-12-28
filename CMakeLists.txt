cmake_minimum_required(VERSION 3.21)

project(mos65xx VERSION 1.2.0 LANGUAGES C)

include(GNUInstallDirs)

# A project that embeds the library with add_subdirectory gets neither its tests nor CTest.
if(PROJECT_IS_TOP_LEVEL)
    include(CTest)
endif()

option(M6502_STRICT_WARNINGS "Treat warnings as errors and enable extra diagnostics" OFF)
option(M6502_SANITIZE "Build with AddressSanitizer (plus UBSan on GCC/Clang)" OFF)
option(M6502_INSTALL "Generate the install rules and find_package(mos65xx) support" ${PROJECT_IS_TOP_LEVEL})
set(M6502_SINGLESTEP_DIR "" CACHE PATH "SingleStepTests 65x02 6502/v1 directory; empty skips it")

set(M6502_PERFECT6502_DIR "" CACHE PATH "perfect6502 checkout; empty skips the netlist comparison")
set(M6502_KLAUS_DIR "" CACHE PATH "Klaus Dormann's test files; empty skips them")
set(M6502_SEDDON_DIR "" CACHE PATH "Directory with Tom Seddon's generic test image; empty skips it")
set(M6502_IMAGES_DIR "" CACHE PATH "The tests directory of fake6502, with the Lorenz and other images; empty skips them")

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

# Static unless BUILD_SHARED_LIBS is ON.
add_library(m6502
    src/m6502.c src/execute.c src/addressing.c src/control.c src/snapshot.c src/debug.c src/opcodes.c)
set_target_properties(m6502 PROPERTIES
    C_STANDARD 17
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
    C_VISIBILITY_PRESET hidden
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
)
target_compile_features(m6502 PUBLIC c_std_17)
target_compile_definitions(m6502 PRIVATE M6502_BUILDING)
if(BUILD_SHARED_LIBS)
    target_compile_definitions(m6502 PUBLIC M6502_SHARED)
endif()
target_include_directories(m6502 PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")

# The optional C++ wrapper cpp/m6502.hpp, header only. It is kept out of include/ so that a build
# that takes that directory as a C module does not see it.
add_library(m6502_cpp INTERFACE)
target_include_directories(m6502_cpp INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/cpp>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(m6502_cpp INTERFACE m6502)

# The same names whether the library is added with add_subdirectory or found with find_package.
add_library(mos65xx::m6502 ALIAS m6502)
add_library(mos65xx::m6502_cpp ALIAS m6502_cpp)
set_target_properties(m6502 PROPERTIES EXPORT_NAME m6502)
set_target_properties(m6502_cpp PROPERTIES EXPORT_NAME m6502_cpp)

if(M6502_INSTALL)
    include(CMakePackageConfigHelpers)
    set(M6502_CMAKE_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/mos65xx")

    install(TARGETS m6502 m6502_cpp EXPORT mos65xxTargets
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
    install(FILES include/m6502.h cpp/m6502.hpp DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
    install(EXPORT mos65xxTargets NAMESPACE mos65xx:: DESTINATION "${M6502_CMAKE_DIR}")

    configure_package_config_file(cmake/mos65xxConfig.cmake.in
        "${CMAKE_CURRENT_BINARY_DIR}/mos65xxConfig.cmake" INSTALL_DESTINATION "${M6502_CMAKE_DIR}")
    write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/mos65xxConfigVersion.cmake"
        COMPATIBILITY SameMajorVersion ARCH_INDEPENDENT)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/mos65xxConfig.cmake"
                  "${CMAKE_CURRENT_BINARY_DIR}/mos65xxConfigVersion.cmake"
            DESTINATION "${M6502_CMAKE_DIR}")
endif()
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

if(PROJECT_IS_TOP_LEVEL)
    # The examples and tests use sscanf and fopen, which MSVC deprecates; the library uses neither.
    if(MSVC)
        add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
    endif()
    foreach(example flat_memory devices c64_banking nes_map dma page_bus)
        add_executable(m6502_example_${example} examples/${example}.c)
        set_target_properties(m6502_example_${example} PROPERTIES
            C_STANDARD 17
            C_STANDARD_REQUIRED ON
            C_EXTENSIONS OFF
        )
        target_compile_options(m6502_example_${example} PRIVATE ${M6502_WARNING_FLAGS})
        target_link_libraries(m6502_example_${example} PRIVATE m6502)
        if(BUILD_TESTING)
            add_test(NAME m6502_example_${example} COMMAND m6502_example_${example})
        endif()
    endforeach()

    # Timing, not a test, so CTest does not run it.
    add_executable(m6502_benchmark examples/benchmark.c)
    set_target_properties(m6502_benchmark PROPERTIES
        C_STANDARD 17
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
    )
    target_compile_options(m6502_benchmark PRIVATE ${M6502_WARNING_FLAGS})
    target_link_libraries(m6502_benchmark PRIVATE m6502)
endif()

if(PROJECT_IS_TOP_LEVEL AND BUILD_TESTING)
    add_executable(m6502_tests
        tests/test_main.c tests/test_reads.c tests/test_writes.c tests/test_arithmetic.c
        tests/test_stack.c tests/test_interrupts.c tests/test_common.c
        tests/test_cpu.c tests/test_snapshot.c tests/test_bus.c)
    set_target_properties(m6502_tests PROPERTIES
        C_STANDARD 17
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
    )
    target_compile_options(m6502_tests PRIVATE ${M6502_WARNING_FLAGS})
    target_link_libraries(m6502_tests PRIVATE m6502)
    add_test(NAME m6502_tests COMMAND m6502_tests)

    # cpp/m6502.hpp is header-only and optional: it is tested only where a C++ compiler exists.
    include(CheckLanguage)
    check_language(CXX)
    if(CMAKE_CXX_COMPILER)
        enable_language(CXX)
        add_executable(m6502_cpp_tests tests/test_cpp.cpp)
        set_target_properties(m6502_cpp_tests PROPERTIES
            CXX_STANDARD 17
            CXX_STANDARD_REQUIRED ON
            CXX_EXTENSIONS OFF
        )
        target_compile_options(m6502_cpp_tests PRIVATE ${M6502_WARNING_FLAGS})
        target_link_libraries(m6502_cpp_tests PRIVATE m6502_cpp)
        add_test(NAME m6502_cpp_tests COMMAND m6502_cpp_tests)
    endif()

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
        add_test(NAME m6502_singlestep
            COMMAND m6502_singlestep "${M6502_SINGLESTEP_DIR}")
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

    # The test images collected in the tests directory of github.com/ivop/fake6502 (the Lorenz suite
    # for undocumented opcodes among them) run on the same runner. They stay outside the repository.
    if(M6502_IMAGES_DIR)
        function(m6502_image_test image start success)
            get_filename_component(name "${image}" NAME_WE)
            add_test(NAME m6502_image_${name}
                COMMAND m6502_klaus "${M6502_IMAGES_DIR}/${image}" ${start} ${success})
        endfunction()
        include(tests/images.cmake)
    endif()

    # Tom Seddon's tests are GPL-3.0 and stay outside the repository.
    add_executable(m6502_seddon tests/test_seddon.c)
    set_target_properties(m6502_seddon PROPERTIES
        C_STANDARD 17
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
    )
    target_compile_options(m6502_seddon PRIVATE ${M6502_WARNING_FLAGS})
    target_compile_definitions(m6502_seddon PRIVATE $<$<BOOL:${MSVC}>:_CRT_SECURE_NO_WARNINGS>)
    target_link_libraries(m6502_seddon PRIVATE m6502)
    if(M6502_SEDDON_DIR)
        add_test(NAME m6502_seddon
            COMMAND m6502_seddon "${M6502_SEDDON_DIR}/6502-tests-generic.20221022T231937.dat")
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
