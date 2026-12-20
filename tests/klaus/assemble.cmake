# Usage: cmake -DSOURCE_DIR=<dir> -DOUTPUT=<dir> -DCA65=<ca65> -DLD65=<ld65> -P assemble.cmake
# Builds Klaus Dormann's decimal and interrupt tests, which come as as65 source.
file(MAKE_DIRECTORY "${OUTPUT}")

function(run)
    execute_process(COMMAND ${ARGV} RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "failed: ${ARGV}")
    endif()
endfunction()

foreach(name decimal interrupt)
    execute_process(
        COMMAND sed -E -f "${CMAKE_CURRENT_LIST_DIR}/as65_to_ca65.sed"
            "${SOURCE_DIR}/6502_${name}_test.a65"
        OUTPUT_VARIABLE assembly RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "cannot convert 6502_${name}_test.a65 in ${SOURCE_DIR}")
    endif()
    if(name STREQUAL "decimal")
        # The defaults check only A and C. Check N, V and Z too.
        foreach(flag n v z)
            string(REGEX REPLACE "\nchk_${flag}([ \t]*)=([ \t]*)0" "\nchk_${flag}\\1=\\21"
                assembly "${assembly}")
            if(NOT assembly MATCHES "\nchk_${flag}[ \t]*=[ \t]*1")
                message(FATAL_ERROR "could not switch on chk_${flag}")
            endif()
        endforeach()
        # It ends on a 65C02 STP; end in the trap the other tests use.
        string(REGEX REPLACE "\\.byte([ \t]+)\\$db" "jmp *" assembly "${assembly}")
    else()
        # Two checks expect what the source says a real 6502 may not do, when an NMI takes over
        # a BRK: B stays set in the pushed status, and the BRK is lost. The netlist fails both
        # too, so each becomes two NOPs, the same size, which keeps every address.
        foreach(marker "unexpected B-flag!" "lost an interrupt")
            set(before "${assembly}")
            string(REGEX REPLACE "trap_ne([ \t]+;${marker})" "nop\n        nop\\1"
                assembly "${assembly}")
            if(assembly STREQUAL before)
                message(FATAL_ERROR "the \"${marker}\" check is not where it was")
            endif()
        endforeach()
    endif()
    file(WRITE "${OUTPUT}/${name}.s" "${assembly}")
    run("${CA65}" --feature labels_without_colons -l "${OUTPUT}/${name}.lst"
        -o "${OUTPUT}/${name}.o" "${OUTPUT}/${name}.s")
    run("${LD65}" -C "${CMAKE_CURRENT_LIST_DIR}/${name}.cfg" -o "${OUTPUT}/${name}.bin"
        "${OUTPUT}/${name}.o")
endforeach()
