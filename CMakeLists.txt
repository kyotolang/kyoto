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
        src/cg/x86.c
)

target_include_directories(generator PUBLIC
        ${CMAKE_SOURCE_DIR}/include
)
target_link_libraries(generator PUBLIC ast sym util global)

if(EXISTS "${CMAKE_SOURCE_DIR}/src/runtime/runtime.c")
    add_library(runtime STATIC
            src/runtime/runtime.c
    )
    target_include_directories(runtime PUBLIC
            ${CMAKE_SOURCE_DIR}/include
    )
endif()

add_executable(kyoto
        src/main.c
        src/editor/query.c
)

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

if(TARGET runtime)
    target_link_libraries(kyoto PRIVATE runtime global)
endif()

if(EXISTS "${CMAKE_SOURCE_DIR}/tests")
    add_subdirectory(tests)
endif()

install(TARGETS kyoto
        RUNTIME DESTINATION bin
)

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
