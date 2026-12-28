set(work "${CMAKE_CURRENT_BINARY_DIR}/vector-test")
file(MAKE_DIRECTORY "${work}")
file(WRITE "${work}/kyoto.mod" "module vector_test;\n")

execute_process(COMMAND "${KYOTO}" check "${ROOT}/std/containers/vector.kyo"
    WORKING_DIRECTORY "${ROOT}" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${KYOTO}" test "${ROOT}/std/containers/vector.kyo"
    WORKING_DIRECTORY "${ROOT}" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${KYOTO}" run "${ROOT}/tests/vector.kyo"
    WORKING_DIRECTORY "${work}" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${KYOTO}" test "${ROOT}/tests/vector.kyo"
    WORKING_DIRECTORY "${work}" COMMAND_ERROR_IS_FATAL ANY)

function(expect_panic name setup statement message)
    file(WRITE "${work}/${name}.kyo" "import std::containers::vector;
function main() {
    val items = vector::new<i64>();
    ${setup}
    ${statement}
}
")
    execute_process(COMMAND "${KYOTO}" run "${name}.kyo" WORKING_DIRECTORY "${work}"
        RESULT_VARIABLE status ERROR_VARIABLE diagnostic TIMEOUT 10)
    if(NOT status STREQUAL "1" OR NOT diagnostic MATCHES "${message}")
        message(FATAL_ERROR "Expected ${name} to panic, got ${status}: ${diagnostic}")
    endif()
endfunction()

set(bounds "vector index out of bounds")
expect_panic(get_empty "" "items.get(0);" "${bounds}")
expect_panic(set_past_end "items.append(42);" "items.set(1, 7);" "${bounds}")
expect_panic(remove_negative "items.append(42);" "items.remove(-1);" "${bounds}")
expect_panic(remove_past_end "items.append(42);" "items.remove(1);" "${bounds}")
expect_panic(insert_negative "" "items.insert(-1, 42);" "${bounds}")
expect_panic(insert_past_end "" "items.insert(1, 42);" "${bounds}")
expect_panic(pop_empty "" "items.pop();" "${bounds}")
expect_panic(reserve_negative "" "items.reserve(-1);" "vector capacity must be nonnegative")
expect_panic(reserve_overflow "" "items.reserve(9223372036854775807);" "vector capacity overflow")

file(WRITE "${work}/legacy.kyo" "function main() { val values = array<i64>(1); }\n")
execute_process(COMMAND "${KYOTO}" check legacy.kyo WORKING_DIRECTORY "${work}"
    RESULT_VARIABLE status OUTPUT_VARIABLE diagnostic)
if(NOT status STREQUAL "1" OR NOT diagnostic MATCHES "unknown symbol array")
    message(FATAL_ERROR "Expected old array syntax to be rejected, got ${status}: ${diagnostic}")
endif()
