add_subdirectory(scanner)

add_test(NAME spawn COMMAND "${CMAKE_COMMAND}" "-DKYOTO=$<TARGET_FILE:kyoto>"
    "-DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/spawn.kyo" -P "${CMAKE_CURRENT_SOURCE_DIR}/spawn.cmake")
set_tests_properties(spawn PROPERTIES ENVIRONMENT "KYOTO_STDLIB=${KYOTO_STDLIB_DIR}")

add_test(NAME sync COMMAND "${CMAKE_COMMAND}" "-DKYOTO=$<TARGET_FILE:kyoto>"
    "-DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/sync.kyo" -P "${CMAKE_CURRENT_SOURCE_DIR}/sync.cmake")
set_tests_properties(sync PROPERTIES ENVIRONMENT "KYOTO_STDLIB=${KYOTO_STDLIB_DIR}")

add_test(NAME panic_events COMMAND "${CMAKE_COMMAND}" "-DKYOTO=$<TARGET_FILE:kyoto>"
    "-DROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_CURRENT_SOURCE_DIR}/panic_events.cmake")
set_tests_properties(panic_events PROPERTIES ENVIRONMENT "KYOTO_STDLIB=${KYOTO_STDLIB_DIR}" TIMEOUT 25)

add_test(NAME switch_statement COMMAND $<TARGET_FILE:kyoto> run "${CMAKE_CURRENT_SOURCE_DIR}/switch.kyo")
set_tests_properties(switch_statement PROPERTIES ENVIRONMENT "KYOTO_STDLIB=${KYOTO_STDLIB_DIR}" TIMEOUT 25)

add_test(NAME language_features COMMAND $<TARGET_FILE:kyoto> run "${CMAKE_CURRENT_SOURCE_DIR}/language_features.kyo")
set_tests_properties(language_features PROPERTIES ENVIRONMENT "KYOTO_STDLIB=${KYOTO_STDLIB_DIR}" TIMEOUT 25)

add_test(NAME numeric_recover COMMAND $<TARGET_FILE:kyoto> run "${CMAKE_CURRENT_SOURCE_DIR}/numeric_recover.kyo")
set_tests_properties(numeric_recover PROPERTIES ENVIRONMENT "KYOTO_STDLIB=${KYOTO_STDLIB_DIR}" TIMEOUT 25)

add_test(NAME struct_zero COMMAND $<TARGET_FILE:kyoto> run "${CMAKE_CURRENT_SOURCE_DIR}/struct_zero.kyo")
set_tests_properties(struct_zero PROPERTIES ENVIRONMENT "KYOTO_STDLIB=${KYOTO_STDLIB_DIR}")

add_test(NAME stringable COMMAND $<TARGET_FILE:kyoto> run "${CMAKE_CURRENT_SOURCE_DIR}/stringable.kyo")
set_tests_properties(stringable PROPERTIES ENVIRONMENT "KYOTO_STDLIB=${KYOTO_STDLIB_DIR}")

add_test(NAME sum_print COMMAND $<TARGET_FILE:kyoto> run "${CMAKE_CURRENT_SOURCE_DIR}/sum_print.kyo")
set_tests_properties(sum_print PROPERTIES PASS_REGULAR_EXPRESSION "ok\\(42\\) error\\(bad input\\)[\r\n]+none some\\(81\\)[\r\n]+ok\\(some\\(81\\)\\)[\r\n]+error\\(problem: file\\)" ENVIRONMENT "KYOTO_STDLIB=${KYOTO_STDLIB_DIR}")

add_test(NAME commands COMMAND "${CMAKE_COMMAND}" "-DKYOTO=$<TARGET_FILE:kyoto>"
    "-DROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_CURRENT_SOURCE_DIR}/commands.cmake")
set_tests_properties(commands PROPERTIES ENVIRONMENT "KYOTO_STDLIB=${KYOTO_STDLIB_DIR}")

if(EXISTS "${KYOTO_STDLIB_DIR}/containers/vector.kyo")
    add_test(NAME vector COMMAND "${CMAKE_COMMAND}" "-DKYOTO=$<TARGET_FILE:kyoto>"
        "-DROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_CURRENT_SOURCE_DIR}/vector.cmake")
    set_tests_properties(vector PROPERTIES ENVIRONMENT "KYOTO_STDLIB=${KYOTO_STDLIB_DIR}")
endif()

if(WIN32)
    add_test(NAME windows_native COMMAND "${CMAKE_COMMAND}" "-DKYOTO=$<TARGET_FILE:kyoto>"
        "-DROOT=${CMAKE_SOURCE_DIR}" -P "${CMAKE_CURRENT_SOURCE_DIR}/windows/native.cmake")
    set_tests_properties(windows_native PROPERTIES ENVIRONMENT "KYOTO_STDLIB=${KYOTO_STDLIB_DIR}")
endif()

if(UNIX)
    if(KYOTO_WINDOWS_TARGET)
        add_test(NAME windows_cross_build COMMAND $<TARGET_FILE:kyoto> build --target windows-x86_64
                "${CMAKE_CURRENT_SOURCE_DIR}/windows/return42.kyo" -o return42.exe)
        add_test(NAME windows_cross_io COMMAND $<TARGET_FILE:kyoto> build --target windows-x86_64
                "${CMAKE_CURRENT_SOURCE_DIR}/windows/io.kyo" -o io.exe)
    endif()
    if(EXISTS "${KYOTO_STDLIB_DIR}/kyoto.mod" AND EXISTS "${KYOTO_STDLIB_DIR}/string.kyo")
        add_test(NAME standalone_std_string COMMAND $<TARGET_FILE:kyoto> check string.kyo)
        set_tests_properties(standalone_std_string PROPERTIES WORKING_DIRECTORY "${KYOTO_STDLIB_DIR}")
    endif()
    add_test(NAME basic_types COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/basic_types.sh $<TARGET_FILE:kyoto> ${CMAKE_SOURCE_DIR})
    add_test(NAME generic_struct COMMAND $<TARGET_FILE:kyoto> run tests/generic_struct.kyo)
    set_tests_properties(generic_struct PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(NAME enum_values COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/enum_values.sh $<TARGET_FILE:kyoto> ${CMAKE_SOURCE_DIR})
    add_test(NAME union_values COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/union_values.sh $<TARGET_FILE:kyoto> ${CMAKE_SOURCE_DIR})
    add_test(NAME function_values COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/function_values.sh $<TARGET_FILE:kyoto> ${CMAKE_SOURCE_DIR})
    add_test(NAME value_pointers COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/value_pointers.sh $<TARGET_FILE:kyoto> ${CMAKE_SOURCE_DIR})
    set_tests_properties(value_pointers PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(NAME methods COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/methods.sh $<TARGET_FILE:kyoto>)
    set_tests_properties(methods PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(NAME language_minimum COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/language_minimum.sh $<TARGET_FILE:kyoto>)
    set_tests_properties(language_minimum PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(NAME void_main COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/void_main.sh $<TARGET_FILE:kyoto>)
    set_tests_properties(void_main PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(NAME primitive_print COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/primitive_print.sh $<TARGET_FILE:kyoto>)
    set_tests_properties(primitive_print PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    function(runtime_test name source backend)
        add_executable(${name}_test ${source} ${CMAKE_SOURCE_DIR}/src/runtime/runtime.c)
        target_include_directories(${name}_test PRIVATE "${CMAKE_SOURCE_DIR}/include")
        target_compile_definitions(${name}_test PRIVATE KYOTO_GC_BACKEND="${backend}")
        add_test(NAME ${name} COMMAND ${name}_test)
        set_tests_properties(${name} PROPERTIES TIMEOUT 15)
    endfunction()
    runtime_test(gc_reclaims gc_runtime_test.c "${KYOTO_GC_BACKEND}")
    runtime_test(gc_global_root gc_global_root_test.c "${KYOTO_GC_BACKEND}")
    runtime_test(gc_backend gc_global_root_test.c "${CMAKE_CURRENT_SOURCE_DIR}/single_object.inc")
    add_test(NAME gc COMMAND $<TARGET_FILE:kyoto> run examples/gc.kyo)
    set_tests_properties(gc PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} PASS_REGULAR_EXPRESSION "GC works")
    add_test(NAME gc_roots COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/gc_roots.sh $<TARGET_FILE:kyoto>)
    set_tests_properties(gc_roots PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(NAME gc_oom COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/gc_oom.sh $<TARGET_FILE:kyoto>)
    set_tests_properties(gc_oom PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(NAME string_nul COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/string_nul.sh $<TARGET_FILE:kyoto>)
    set_tests_properties(string_nul PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(NAME structs COMMAND $<TARGET_FILE:kyoto> run examples/structs.kyo)
    set_tests_properties(structs PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(NAME bindings
            COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/bindings.sh $<TARGET_FILE:kyoto> ${CMAKE_SOURCE_DIR})
    set_tests_properties(bindings PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(NAME type_errors
            COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/type_errors.sh $<TARGET_FILE:kyoto> ${CMAKE_SOURCE_DIR})
    set_tests_properties(type_errors PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(NAME unsafe_boundary
            COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/unsafe_boundary.sh $<TARGET_FILE:kyoto> ${CMAKE_SOURCE_DIR})
    set_tests_properties(unsafe_boundary PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(NAME safe_bytes COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/safe_bytes.sh $<TARGET_FILE:kyoto>)
    set_tests_properties(safe_bytes PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(NAME editor_syntax COMMAND $<TARGET_FILE:kyoto> run tests/editor/valid.kyo)
    set_tests_properties(editor_syntax PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} PASS_REGULAR_EXPRESSION "editor syntax works")
    add_test(NAME editor_check COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/editor/check.sh $<TARGET_FILE:kyoto> ${CMAKE_SOURCE_DIR})
    add_test(NAME editor_query COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/editor/query.sh $<TARGET_FILE:kyoto> ${CMAKE_SOURCE_DIR})
    find_program(PYTHON3_EXECUTABLE python3)
    find_program(NODE_EXECUTABLE node)
    if(PYTHON3_EXECUTABLE AND NODE_EXECUTABLE)
        add_test(NAME editor_lsp COMMAND ${PYTHON3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/editor/lsp_test.py $<TARGET_FILE:kyoto> ${CMAKE_SOURCE_DIR})
        set_tests_properties(editor_lsp PROPERTIES TIMEOUT 30)
    endif()
    set(KYOTO_VSCODE_DIR "${CMAKE_SOURCE_DIR}/../ide/vscode" CACHE PATH "Kyoto VS Code extension checkout")
    if(NODE_EXECUTABLE AND EXISTS "${KYOTO_VSCODE_DIR}/package.json")
        add_test(NAME editor_extension COMMAND ${NODE_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/editor/extension_test.js
                ${CMAKE_SOURCE_DIR} "${KYOTO_VSCODE_DIR}" $<TARGET_FILE:kyoto>)
        set_tests_properties(editor_extension PROPERTIES TIMEOUT 30)
    endif()
    add_test(NAME dead_code
            COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/dead_code.sh $<TARGET_FILE:kyoto>)
    set_tests_properties(dead_code PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
endif()
