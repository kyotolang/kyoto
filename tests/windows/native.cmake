file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/kyoto.mod" "module windows_smoke;\n")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/native-return42.kyo" "function main() -> i64 { return 42; }\n")
execute_process(COMMAND "${KYOTO}" check native-return42.kyo
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${KYOTO}" build native-return42.kyo -o native-return42.exe
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CMAKE_CURRENT_BINARY_DIR}/native-return42.exe" RESULT_VARIABLE status)
if(NOT status STREQUAL "42")
    message(FATAL_ERROR "Expected Windows exit code 42, got ${status}")
endif()
execute_process(COMMAND "${KYOTO}" run "${ROOT}/tests/generic_struct.kyo"
    COMMAND_ERROR_IS_FATAL ANY)
