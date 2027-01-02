# cmake -DFROM=<folder> -DTO=<folder> -P copy_changed.cmake
# Like "cmake -E copy_directory", but a file with the same date and size on both sides is not even opened: that one reads
# all of them after every link, minutes on a hard disk when Windows does not have them in memory.
find_program(ROBOCOPY robocopy)
if(ROBOCOPY)
    file(TO_NATIVE_PATH "${FROM}" _from)
    file(TO_NATIVE_PATH "${TO}" _to)
    execute_process(COMMAND "${ROBOCOPY}" "${_from}" "${_to}" /E /R:2 /W:1 /NJH /NJS /NFL /NDL /NP
                    RESULT_VARIABLE _r OUTPUT_VARIABLE _out)
    if(NOT _r MATCHES "^[0-7]$") # (up to 7 it says what it did; from 8 on, something was not copied)
        message(FATAL_ERROR "robocopy ${_r}: ${_out}")
    endif()
else()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_directory "${FROM}" "${TO}" RESULT_VARIABLE _r)
    if(NOT _r EQUAL 0)
        message(FATAL_ERROR "copy_directory: ${_r}")
    endif()
endif()
