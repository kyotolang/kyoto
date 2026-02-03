add_executable(test_scanner test_scanner.c)

target_link_libraries(test_scanner PRIVATE scanner)

target_compile_definitions(test_scanner PRIVATE TEST_SRC_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

add_test(NAME scanner_tests COMMAND test_scanner)

add_custom_command(TARGET test_scanner
        POST_BUILD
        COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure -R scanner_tests
)