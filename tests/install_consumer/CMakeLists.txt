# Built by CI against an installed copy of the library, to check what a find_package user gets.
cmake_minimum_required(VERSION 3.21)
project(m6502_install_consumer C CXX)

find_package(mos65xx 1 REQUIRED)

add_executable(consumer_c consumer.c)
target_link_libraries(consumer_c PRIVATE mos65xx::m6502)

add_executable(consumer_cpp consumer.cpp)
target_compile_features(consumer_cpp PRIVATE cxx_std_17)
target_link_libraries(consumer_cpp PRIVATE mos65xx::m6502_cpp)

# A shared library installed beside the program is not found at run time on Windows.
if(WIN32)
    foreach(target consumer_c consumer_cpp)
        add_custom_command(TARGET ${target} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:${target}> $<TARGET_FILE_DIR:${target}> COMMAND_EXPAND_LISTS)
    endforeach()
endif()

enable_testing()
add_test(NAME consumer_c COMMAND consumer_c)
add_test(NAME consumer_cpp COMMAND consumer_cpp)
