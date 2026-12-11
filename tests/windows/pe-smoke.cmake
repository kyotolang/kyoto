cmake_minimum_required(VERSION 3.22)

find_program(ASSEMBLER NAMES llvm-mc llvm-mc-15 REQUIRED)
find_program(IMPORT_LIB_TOOL NAMES llvm-dlltool llvm-dlltool-15 REQUIRED)
find_program(LINKER NAMES lld-link lld-link-15 REQUIRED)
find_program(INSPECTOR NAMES llvm-readobj llvm-readobj-15 REQUIRED)

if(NOT DEFINED OUTPUT_DIR)
    set(OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/build-windows-smoke")
endif()
file(MAKE_DIRECTORY "${OUTPUT_DIR}")
execute_process(COMMAND "${ASSEMBLER}" -triple=x86_64-pc-windows-msvc -filetype=obj
        "${CMAKE_CURRENT_LIST_DIR}/entry.s" -o entry.obj
        WORKING_DIRECTORY "${OUTPUT_DIR}" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${IMPORT_LIB_TOOL}" -m i386:x86-64 -d "${CMAKE_CURRENT_LIST_DIR}/../../src/runtime/kernel32.def"
        -l kernel32.lib WORKING_DIRECTORY "${OUTPUT_DIR}" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${LINKER}" /machine:x64 /subsystem:console /entry:kyoto_start /nodefaultlib
        /out:smoke.exe entry.obj kernel32.lib
        WORKING_DIRECTORY "${OUTPUT_DIR}" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${INSPECTOR}" --file-headers --coff-imports smoke.exe
        WORKING_DIRECTORY "${OUTPUT_DIR}" OUTPUT_VARIABLE headers COMMAND_ERROR_IS_FATAL ANY)
foreach(expected "IMAGE_FILE_MACHINE_AMD64" "Magic: 0x20B" "KERNEL32.dll" "ExitProcess")
    string(FIND "${headers}" "${expected}" index)
    if(index EQUAL -1)
        message(FATAL_ERROR "Missing PE header or import: ${expected}")
    endif()
endforeach()
if(CMAKE_HOST_WIN32)
    execute_process(COMMAND "${OUTPUT_DIR}/smoke.exe" RESULT_VARIABLE status)
    if(NOT status STREQUAL "42")
        message(FATAL_ERROR "Expected exit code 42, got ${status}")
    endif()
endif()
message(STATUS "Verified PE32+ AMD64 executable: ${OUTPUT_DIR}/smoke.exe")
