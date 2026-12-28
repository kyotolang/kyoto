execute_process(COMMAND "${KYOTO}" run "${SOURCE}"
    COMMAND_ERROR_IS_FATAL ANY TIMEOUT 25)

set(work "${CMAKE_CURRENT_BINARY_DIR}/sync-test")
file(MAKE_DIRECTORY "${work}")
file(WRITE "${work}/kyoto.mod" "module sync_test;\n")

function(expect_panic name statement message)
    set(source "${work}/${name}.kyo")
    file(WRITE "${source}" "import std::sync;\nfunction main() { ${statement} }\n")
    execute_process(COMMAND "${KYOTO}" run "${source}"
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10)
    if(NOT status STREQUAL "1" OR NOT error MATCHES "${message}")
        message(FATAL_ERROR "Expected ${name} to panic, got ${status}: ${output}${error}")
    endif()
endfunction()

expect_panic(unlocked "val mutex = sync::mutex(); mutex.unlock();" "unlock of unlocked mutex")
expect_panic(negative "val group = sync::wait_group(); group.done();" "wait_group counter out of range")
expect_panic(overflow "val group = sync::wait_group(); group.add(9223372036854775807); group.add(1);"
    "wait_group counter out of range")
