function(check_listener source expected)
    execute_process(COMMAND "${KYOTO}" run "${ROOT}/${source}"
        OUTPUT_VARIABLE output ERROR_VARIABLE error RESULT_VARIABLE status TIMEOUT 10)
    if(NOT status STREQUAL "0" OR NOT output STREQUAL expected OR NOT error STREQUAL "")
        message(FATAL_ERROR "Listener failed in ${source} (exit ${status})\n${output}\n${error}")
    endif()
endfunction()

check_listener(examples/panic_listener.kyo "cleanup\ncoroutine 3\nrequest failed\n  in kyoto/examples/panic_listener.handle_request\n")
check_listener(tests/panic_events.kyo "main recovered\nlistener stopped\n")
