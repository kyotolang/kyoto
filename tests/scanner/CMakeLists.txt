add_executable(test_scanner test_scanner.c)

target_link_libraries(test_scanner PRIVATE scanner global)

target_compile_definitions(test_scanner PRIVATE TEST_SRC_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

add_test(NAME scanner_test_0 COMMAND test_scanner 0)
add_test(NAME scanner_test_1 COMMAND test_scanner 1)
add_test(NAME scanner_test_2 COMMAND test_scanner 2)

add_executable(scanner_spans test_spans.c)
target_link_libraries(scanner_spans PRIVATE scanner global)
add_test(NAME scanner_spans COMMAND scanner_spans)

add_custom_command(TARGET test_scanner
        POST_BUILD
        COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure -R scanner_test
)

add_executable(scanner_reference reference.c)
target_link_libraries(scanner_reference PRIVATE scanner global)
add_test(NAME scanner_literals COMMAND $<TARGET_FILE:kyoto> test "${CMAKE_CURRENT_SOURCE_DIR}/literals.kyo")
set_tests_properties(scanner_literals PROPERTIES ENVIRONMENT "KYOTO_STDLIB=${KYOTO_STDLIB_DIR}" TIMEOUT 30)
add_test(NAME scanner_parity COMMAND "${CMAKE_COMMAND}"
    "-DKYOTO=$<TARGET_FILE:kyoto>" "-DREFERENCE=$<TARGET_FILE:scanner_reference>"
    "-DROOT=${CMAKE_SOURCE_DIR}" "-DEXT=${CMAKE_EXECUTABLE_SUFFIX}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/parity.cmake")
set_tests_properties(scanner_parity PROPERTIES ENVIRONMENT "KYOTO_STDLIB=${KYOTO_STDLIB_DIR}" TIMEOUT 90)
