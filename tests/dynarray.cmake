set(work "${CMAKE_CURRENT_BINARY_DIR}/dynarray-test")
file(MAKE_DIRECTORY "${work}")
file(WRITE "${work}/kyoto.mod" "module dynarray_test;\n")

execute_process(COMMAND "${KYOTO}" check "${ROOT}/std/containers/dynarray.kyo"
    WORKING_DIRECTORY "${ROOT}" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${KYOTO}" run "${ROOT}/tests/dynarray.kyo"
    WORKING_DIRECTORY "${work}" COMMAND_ERROR_IS_FATAL ANY)

file(WRITE "${work}/bounds.kyo" [=[
import std::containers::dynarray;
function main() -> i64 {
    val items = dynarray::new<i64>();
    return items.get(0);
}
]=])
execute_process(COMMAND "${KYOTO}" build bounds.kyo -o bounds.exe
    WORKING_DIRECTORY "${work}" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${work}/bounds.exe" RESULT_VARIABLE status ERROR_VARIABLE diagnostic)
if(NOT status STREQUAL "1" OR NOT diagnostic MATCHES "dynarray index out of bounds")
    message(FATAL_ERROR "Expected a bounds error, got ${status}: ${diagnostic}")
endif()

foreach(index -1 1)
    file(WRITE "${work}/remove_bounds.kyo" "import std::containers::dynarray;
function main() -> i64 {
    val items = dynarray::new<i64>();
    items.append(42);
    return items.remove(${index});
}
")
    execute_process(COMMAND "${KYOTO}" build remove_bounds.kyo -o remove_bounds.exe
        WORKING_DIRECTORY "${work}" COMMAND_ERROR_IS_FATAL ANY)
    execute_process(COMMAND "${work}/remove_bounds.exe" RESULT_VARIABLE status ERROR_VARIABLE diagnostic)
    if(NOT status STREQUAL "1" OR NOT diagnostic MATCHES "dynarray index out of bounds")
        message(FATAL_ERROR "Expected a bounds error removing index ${index}, got ${status}: ${diagnostic}")
    endif()
endforeach()

file(WRITE "${work}/legacy.kyo" "function main() { val values = array<i64>(1); }\n")
execute_process(COMMAND "${KYOTO}" check legacy.kyo WORKING_DIRECTORY "${work}"
    RESULT_VARIABLE status OUTPUT_VARIABLE diagnostic)
if(NOT status STREQUAL "1" OR NOT diagnostic MATCHES "unknown symbol array")
    message(FATAL_ERROR "Expected old array syntax to be rejected, got ${status}: ${diagnostic}")
endif()
