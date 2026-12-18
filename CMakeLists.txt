cmake_minimum_required(VERSION 3.21)

project(mos65xx VERSION 0.1.0 LANGUAGES C)

include(CTest)

set(M6502_WARNING_FLAGS)
if(MSVC)
    list(APPEND M6502_WARNING_FLAGS /W4)
else()
    list(APPEND M6502_WARNING_FLAGS -Wall -Wextra -Wpedantic)
endif()

add_library(m6502 STATIC src/m6502.c)
set_target_properties(m6502 PROPERTIES
    C_STANDARD 17
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
)
target_compile_features(m6502 PUBLIC c_std_17)
target_include_directories(m6502 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_options(m6502 PRIVATE ${M6502_WARNING_FLAGS})

if(BUILD_TESTING)
    add_executable(m6502_tests tests/test_main.c tests/test_bus.c)
    set_target_properties(m6502_tests PROPERTIES
        C_STANDARD 17
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
    )
    target_compile_options(m6502_tests PRIVATE ${M6502_WARNING_FLAGS})
    target_link_libraries(m6502_tests PRIVATE m6502)
    add_test(NAME m6502_tests COMMAND m6502_tests)
endif()
