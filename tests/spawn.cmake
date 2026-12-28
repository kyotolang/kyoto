execute_process(COMMAND "${KYOTO}" run "${SOURCE}"
    OUTPUT_VARIABLE output COMMAND_ERROR_IS_FATAL ANY TIMEOUT 15)
if(NOT output STREQUAL "hello from main\nhello from foo\nhello from defer\nhello from function\nworker resumed\nworker defer\nqueued continuation\nmain scheduling\nfrom spawn\nspawn defer\n")
    message(FATAL_ERROR "Unexpected spawn and defer output:\n${output}")
endif()
