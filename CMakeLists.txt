cmake_minimum_required(VERSION 3.22)

set(PROJECT_NAME kyoto)
project(${PROJECT_NAME} C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_compile_options(
        -Wall
        -Wextra
        -Wno-unused-parameter
        -g
)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

include(CTest)
enable_testing()


add_library(util STATIC
        src/util/fatal.c
)

target_include_directories(util PUBLIC
        ${CMAKE_SOURCE_DIR}/include
)

add_library(global STATIC
        src/global/global.c
)

target_include_directories(global PUBLIC
        ${CMAKE_SOURCE_DIR}/include
)

add_library(ast STATIC
        src/ast/node.c
        src/ast/dump.c
        src/ast/interpret.c
)

target_include_directories(ast PUBLIC
        ${CMAKE_SOURCE_DIR}/include
)
target_link_libraries(ast PUBLIC util global)

add_library(scanner STATIC
        src/scanner/scanner.c
)

target_include_directories(scanner PUBLIC
        ${CMAKE_SOURCE_DIR}/include
)
target_link_libraries(scanner PUBLIC util global)

add_library(sym STATIC
        src/sym/symbol.c
        src/sym/types.c
)

target_include_directories(sym PUBLIC
        ${CMAKE_SOURCE_DIR}/include
)
target_link_libraries(sym PUBLIC util global)

add_library(parser_core STATIC
        src/parser/parser.c
        src/parser/match.c
)

add_library(parser_statements STATIC
        src/parser/statement.c
        src/parser/switch_statement.c
        src/parser/declaration.c
        src/parser/print.c
        src/parser/assignment.c
        src/parser/if_statement.c
        src/parser/while_statement.c
        src/parser/for_statement.c
        src/parser/function_declaration.c
        src/parser/return.c
        src/parser/struct.c
        src/parser/enum.c
        src/parser/interface.c
)

target_include_directories(parser_core PUBLIC
        ${CMAKE_SOURCE_DIR}/include
)
target_include_directories(parser_statements PUBLIC
        ${CMAKE_SOURCE_DIR}/include
)

target_link_libraries(parser_core PUBLIC ast scanner sym util global)
target_link_libraries(parser_statements PUBLIC parser_core ast scanner sym util global)

add_library(generator STATIC
        src/cg/codegen.c
        src/cg/stringable.c
        src/cg/x86.c
)

target_include_directories(generator PUBLIC
        ${CMAKE_SOURCE_DIR}/include
)
target_link_libraries(generator PUBLIC ast sym util global)

set(KYOTO_GC_BACKEND "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/collectors/mark_sweep.inc"
    CACHE FILEPATH "Collector implementation conforming to src/runtime/collector.h")
if(NOT EXISTS "${KYOTO_GC_BACKEND}")
    message(FATAL_ERROR "Unknown Kyoto GC backend: ${KYOTO_GC_BACKEND}")
endif()
set(gc_config "${CMAKE_CURRENT_BINARY_DIR}/collector_config.h")
file(CONFIGURE OUTPUT "${gc_config}" CONTENT "#define KYOTO_GC_BACKEND \"@KYOTO_GC_BACKEND@\"\n" @ONLY)
file(GLOB runtime_modules CONFIGURE_DEPENDS "src/runtime/*.inc" "src/runtime/*.h")
set(runtime_sources src/runtime/runtime.c "${gc_config}" "${KYOTO_GC_BACKEND}" ${runtime_modules}
    include/internal/ast/node.h include/internal/scanner/token.h)

add_executable(kyoto
        src/main.c
        src/driver/project.c
        src/driver/discovery.c
        src/driver/build.c
        src/driver/compiler.c
        $<IF:$<BOOL:${WIN32}>,src/driver/windows.c,src/driver/posix.c>
        src/editor/query.c
)

if(NOT WIN32)
set(kyoto_runtime_object "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/kyoto-runtime.o")
add_custom_command(OUTPUT "${kyoto_runtime_object}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
        COMMAND "${CMAKE_C_COMPILER}" -std=c99 -include "${gc_config}" -ffreestanding -fno-builtin -fno-stack-protector -I "${CMAKE_CURRENT_SOURCE_DIR}/include"
                -ffunction-sections -fdata-sections -c "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/runtime.c"
                -o "${kyoto_runtime_object}"
        DEPENDS ${runtime_sources}
        VERBATIM
)
add_custom_target(kyoto_runtime_object DEPENDS "${kyoto_runtime_object}")
add_dependencies(kyoto kyoto_runtime_object)
install(FILES "${kyoto_runtime_object}" DESTINATION bin)
endif()

option(KYOTO_WINDOWS_TARGET "Enable Linux-to-Windows x86-64 cross-compilation" OFF)
if(WIN32)
    if(NOT CMAKE_C_COMPILER_ID STREQUAL "Clang" OR NOT MINGW OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "Build native Kyoto with x86-64 LLVM-MinGW Clang")
    endif()
    get_filename_component(llvm_bin "${CMAKE_C_COMPILER}" DIRECTORY)
    set(KYOTO_CLANG "${CMAKE_C_COMPILER}")
    find_program(KYOTO_DLLTOOL NAMES llvm-dlltool HINTS "${llvm_bin}" REQUIRED)
    target_link_options(kyoto PRIVATE -municode)
    file(GLOB llvm_libraries "${llvm_bin}/libLLVM-*.dll" "${llvm_bin}/libclang-cpp.dll"
        "${llvm_bin}/libc++.dll" "${llvm_bin}/libunwind.dll" "${llvm_bin}/libwinpthread-1.dll")
    add_custom_command(TARGET kyoto POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${KYOTO_CLANG}" "$<TARGET_FILE_DIR:kyoto>/clang.exe"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${llvm_bin}/ld.lld.exe" "$<TARGET_FILE_DIR:kyoto>/lld.exe"
        VERBATIM)
    if(llvm_libraries)
        add_custom_command(TARGET kyoto POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${llvm_libraries} "$<TARGET_FILE_DIR:kyoto>" VERBATIM)
        install(FILES ${llvm_libraries} DESTINATION bin)
    endif()
    install(PROGRAMS "${KYOTO_CLANG}" DESTINATION bin RENAME clang.exe)
    install(PROGRAMS "${llvm_bin}/ld.lld.exe" DESTINATION bin RENAME lld.exe)
endif()
if(KYOTO_WINDOWS_TARGET AND NOT WIN32)
    find_program(KYOTO_CLANG NAMES clang clang-18 clang-15 REQUIRED)
    find_program(KYOTO_MC NAMES llvm-mc llvm-mc-18 llvm-mc-15 REQUIRED)
    find_program(KYOTO_LLD NAMES lld-link lld-link-18 lld-link-15 REQUIRED)
    find_program(KYOTO_DLLTOOL NAMES llvm-dlltool llvm-dlltool-18 llvm-dlltool-15 REQUIRED)
    target_compile_definitions(kyoto PRIVATE KYOTO_MC="${KYOTO_MC}" KYOTO_LLD="${KYOTO_LLD}")
endif()
if(KYOTO_WINDOWS_TARGET OR WIN32)
    set(win_runtime "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/kyoto-windows.obj")
    set(win_imports "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/kyoto-kernel32.lib")
    add_custom_command(OUTPUT "${win_runtime}" "${win_imports}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
        COMMAND "${KYOTO_CLANG}" --target=x86_64-pc-windows-msvc -std=c99 -include "${gc_config}" -ffreestanding -I "${CMAKE_CURRENT_SOURCE_DIR}/include"
                -fno-stack-protector -mno-red-zone -c "${CMAKE_SOURCE_DIR}/src/runtime/runtime.c" -o "${win_runtime}"
        COMMAND "${KYOTO_DLLTOOL}" -m i386:x86-64 -d "${CMAKE_SOURCE_DIR}/src/runtime/kernel32.def" -l "${win_imports}"
        DEPENDS ${runtime_sources} src/runtime/kernel32.def VERBATIM)
    add_custom_target(windows_runtime DEPENDS "${win_runtime}" "${win_imports}")
    add_dependencies(kyoto windows_runtime)
    install(FILES "${win_runtime}" "${win_imports}" DESTINATION bin)
endif()

target_include_directories(kyoto PRIVATE
        ${CMAKE_SOURCE_DIR}/include
)

target_link_libraries(kyoto
        PRIVATE
        parser_statements
        parser_core
        generator
        scanner
        sym
        ast
        util
        global
)

install(TARGETS kyoto
        RUNTIME DESTINATION bin
)
set(KYOTO_STDLIB_DIR "${CMAKE_SOURCE_DIR}/std" CACHE PATH "Kyoto standard library directory to install")
install(DIRECTORY "${KYOTO_STDLIB_DIR}/" DESTINATION std FILES_MATCHING PATTERN "*.kyo"
        PATTERN ".git" EXCLUDE PATTERN ".idea" EXCLUDE PATTERN "drafts" EXCLUDE)
install(FILES editor/server.js DESTINATION editor)
if(WIN32)
    install(FILES README.md DESTINATION .)
    install(FILES LICENSE DESTINATION licenses RENAME Kyoto.txt)
    if(EXISTS "${KYOTO_STDLIB_DIR}/LICENSE")
        install(FILES "${KYOTO_STDLIB_DIR}/LICENSE" DESTINATION licenses RENAME std.txt)
    endif()
    if(EXISTS "${llvm_bin}/../LICENSE.TXT")
        install(FILES "${llvm_bin}/../LICENSE.TXT" DESTINATION licenses RENAME LLVM-MinGW.txt)
    endif()
    set(CPACK_GENERATOR ZIP)
    set(CPACK_PACKAGE_FILE_NAME "kyoto-windows-x86_64")
    include(CPack)
endif()

if(EXISTS "${CMAKE_SOURCE_DIR}/tests")
    add_subdirectory(tests)
endif()

option(BUILD_TESTS "Build tests" ON)
option(BUILD_EXAMPLES "Build examples" OFF)
option(ENABLE_LLVM "Enable LLVM backend" OFF)

if(BUILD_EXAMPLES AND EXISTS "${CMAKE_SOURCE_DIR}/examples")
    add_subdirectory(examples)
endif()

if(ENABLE_LLVM)
    find_package(LLVM REQUIRED CONFIG)
    message(STATUS "Found LLVM ${LLVM_PACKAGE_VERSION}")

    add_library(generator_llvm STATIC
            src/cg/llvm.c
    )

    target_include_directories(generator_llvm PUBLIC
            ${CMAKE_SOURCE_DIR}/include
            ${LLVM_INCLUDE_DIRS}
    )

    target_link_libraries(generator_llvm PUBLIC ast util global)
    target_link_libraries(generator_llvm PRIVATE ${LLVM_LIBRARIES})

    target_link_libraries(generator PRIVATE generator_llvm)
endif()

message(STATUS "Kyoto Compiler Configuration:")
message(STATUS "  Source directory: ${CMAKE_SOURCE_DIR}")
message(STATUS "  Build directory: ${CMAKE_BINARY_DIR}")
message(STATUS "  C Compiler: ${CMAKE_C_COMPILER}")
message(STATUS "  Build type: ${CMAKE_BUILD_TYPE}")
message(STATUS "  Build tests: ${BUILD_TESTS}")
message(STATUS "  Build examples: ${BUILD_EXAMPLES}")
message(STATUS "  LLVM backend: ${ENABLE_LLVM}")
