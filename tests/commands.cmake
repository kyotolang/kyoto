set(source "${ROOT}/tests/testdata/commands.kyo")
execute_process(COMMAND "${KYOTO}" tree "${source}"
    OUTPUT_VARIABLE ast COMMAND_ERROR_IS_FATAL ANY)
foreach(node "Struct resource" "Field label" "Global cleaned" "Function Panic_Test" "Panic : void" "Defer : void")
    if(NOT ast MATCHES "${node}")
        message(FATAL_ERROR "Missing ${node} in tree output:\n${ast}")
    endif()
endforeach()
if(ast MATCHES "Function std__")
    message(FATAL_ERROR "Imported function appeared in the requested file's tree")
endif()

execute_process(COMMAND "${KYOTO}" test "${source}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE diagnostic)
if(NOT result STREQUAL "1" OR NOT output MATCHES "^FAIL     kyoto/tests/testdata/commands\n" OR
   NOT diagnostic STREQUAL "" OR output MATCHES "RUN  |PASS |should not run")
    message(FATAL_ERROR "Unexpected test result ${result}:\n${output}\n${diagnostic}")
endif()
string(REPLACE "\r\n" "\n" output "${output}")
if(NOT output MATCHES "--- FAIL: Panic_Test:\npanic: expected failure\n  in kyoto/tests/testdata/commands\\.panic_leaf\n  in kyoto/tests/testdata/commands\\.Panic_Test\n  in __kyoto_test_entry\nclean inner\nclean outer" OR
   NOT output MATCHES "--- FAIL: NestedPanic_Test:\npanic: initial failure" OR
   NOT output MATCHES "panic: cleanup failed\n  in kyoto/tests/testdata/commands\\.panic_cleanup\n  in kyoto/tests/testdata/commands\\.NestedPanic_Test" OR
   NOT output MATCHES "remaining cleanup\n--- FAIL: Status_Test:\nreturned 256 \\(expected 0\\)" OR
   NOT output MATCHES "--- FAIL: Bool_Test:\nreturned false \\(expected true\\)" OR
   NOT output MATCHES "--- FAIL: Exit_Test:\nprocess exited with status 17" OR
   NOT output MATCHES "--- FAIL: methodFail_Test:\npanic: fixture count should be 1" OR
   NOT output MATCHES "--- FAIL: IntegerAssertion_Test:\npanic: expected -4, got 7" OR
   NOT output MATCHES "--- FAIL: StringAssertion_Test:\npanic: expected string: expected text\ngot string:      actual text")
    message(FATAL_ERROR "Unexpected panic output:\n${output}\n${diagnostic}")
endif()

set(work "${CMAKE_CURRENT_BINARY_DIR}/commands-test")
file(MAKE_DIRECTORY "${work}")
file(WRITE "${work}/kyoto.mod" "module commands;\n")
file(WRITE "${work}/dependency.kyo" "function ignored_Test() { panic(\"imported test\"); }\n")
file(WRITE "${work}/passing.kyo" [=[
import commands::dependency;
import std::io;
import std::testing;

struct value { number: i64; }

function only_Test() {
    io::println("successful test output is hidden");
    testing::assert(true, "condition should pass");
    testing::assert_eq_string("Kyoto", "Kyoto");
]=])
foreach(index RANGE 1 65)
    file(APPEND "${work}/passing.kyo" "    val item${index} = &value{ number: ${index} };\n")
endforeach()
foreach(index RANGE 1 65)
    file(APPEND "${work}/passing.kyo" "    testing::assert_eq_i64(${index}, item${index}.number);\n")
endforeach()
file(APPEND "${work}/passing.kyo" "}\n")
file(WRITE "${work}/invalid.kyo" "function bad_Test(value: i64) { return; }\n")
file(WRITE "${work}/empty.kyo" "function helper() { return; }\n")
execute_process(COMMAND "${KYOTO}" test "${work}/passing.kyo" OUTPUT_VARIABLE output
    ERROR_VARIABLE diagnostic COMMAND_ERROR_IS_FATAL ANY)
if(NOT output STREQUAL "ok        commands/passing\n" OR NOT diagnostic STREQUAL "")
    message(FATAL_ERROR "Unexpected passing test output:\n${output}\n${diagnostic}")
endif()
execute_process(COMMAND "${KYOTO}" test "${work}/invalid.kyo" RESULT_VARIABLE result ERROR_VARIABLE error)
if(NOT result STREQUAL "1" OR NOT error MATCHES "test bad_Test must be concrete, take no arguments")
    message(FATAL_ERROR "Invalid test signature was not diagnosed: ${result} ${error}")
endif()
execute_process(COMMAND "${KYOTO}" test "${work}/empty.kyo" RESULT_VARIABLE result ERROR_VARIABLE error)
if(NOT result STREQUAL "1" OR NOT error MATCHES "no _Test functions or methods")
    message(FATAL_ERROR "Missing tests were not diagnosed: ${result} ${error}")
endif()

file(MAKE_DIRECTORY "${work}/suite/nested/bad_manifest" "${work}/suite/testdata" "${work}/traces")
file(WRITE "${work}/suite/alpha.kyo" [=[
function Forward_Test() -> bool { return even<i64>(2); }
function even<T>(n: i64) -> bool {
    if (n == 0) { return true; }
    return odd<T>(n - 1);
}
function odd<T>(n: i64) -> bool {
    if (n == 0) { return false; }
    return even<T>(n - 1);
}
]=])
file(WRITE "${work}/suite/nested/bad_manifest/kyoto.mod" "invalid manifest\n")
file(WRITE "${work}/suite/nested/bad_manifest/sample.kyo" "function Config_Test() {}\n")
file(WRITE "${work}/suite/nested/broken.kyo" "function Broken_Test() { missing(); }\n")
file(WRITE "${work}/suite/nested/fail.kyo" "function Fail_Test() { panic(\"recursive failure\"); }\n")
file(WRITE "${work}/suite/nested/skipped.kyo" "// function FalsePositive_Test() {}\nfunction ordinary() {}\n")
file(WRITE "${work}/suite/testdata/ignored.kyo" "function Ignored_Test() { panic(\"fixture\"); }\n")
file(WRITE "${work}/suite/omega.kyo" [=[
struct fixture { value: i64; }
function (item: *fixture) Receiver_Test() -> bool { return item.ready(); }
function (item: *fixture) ready() -> bool { return item.value == 0; }
]=])
execute_process(COMMAND "${KYOTO}" test ./...
    WORKING_DIRECTORY "${work}/suite" RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result STREQUAL "1" OR NOT error STREQUAL "" OR
   NOT output MATCHES "^ok        commands/suite/alpha\nFAIL     nested/bad_manifest/sample\ninvalid kyoto.mod[^\n]*\nFAIL     commands/suite/nested/broken\nundeclared variable missing\nFAIL     commands/suite/nested/fail\n--- FAIL: Fail_Test:\npanic: recursive failure\n" OR
   NOT output MATCHES "ok        commands/suite/omega\n$" OR output MATCHES "ignored|skipped")
    message(FATAL_ERROR "Unexpected recursive test output ${result}:\n${output}\n${error}")
endif()
execute_process(COMMAND "${KYOTO}" test ./
    WORKING_DIRECTORY "${work}/suite" RESULT_VARIABLE directory_result
    OUTPUT_VARIABLE directory_output ERROR_VARIABLE directory_error)
if(NOT directory_result STREQUAL result OR NOT directory_output STREQUAL output OR
   NOT directory_error STREQUAL error)
    message(FATAL_ERROR "Unexpected directory test output ${directory_result}:\n${directory_output}\n${directory_error}")
endif()

file(WRITE "${work}/traces/forward.kyo" [=[
import std::testing;
function main() -> i64 { foo(); }
function foo() { bar(); }
function bar() { baz(); }
function baz() { quux(); }
function quux() { testing::assert_eq_string("123", "122"); }
]=])
execute_process(COMMAND "${KYOTO}" run "${work}/traces/forward.kyo"
    RESULT_VARIABLE result ERROR_VARIABLE error)
if(NOT result STREQUAL "1" OR NOT error MATCHES "panic: expected string: 123\ngot string:      122\n  in std/testing\\.fail\n  in std/testing\\.assert_eq_string\n  in commands/traces/forward\\.quux\n  in commands/traces/forward\\.baz\n  in commands/traces/forward\\.bar\n  in commands/traces/forward\\.foo\n  in commands/traces/forward\\.main")
    message(FATAL_ERROR "Unexpected forward-call panic trace ${result}:\n${error}")
endif()
