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
   NOT output MATCHES "--- FAIL: method_fail_Test:\npanic: fixture count should be 1" OR
   NOT output MATCHES "--- FAIL: IntegerAssertion_Test:\npanic: expected -4, got 7" OR
   NOT output MATCHES "--- FAIL: StringAssertion_Test:\npanic: expected expected text, got actual text")
    message(FATAL_ERROR "Unexpected panic output:\n${output}\n${diagnostic}")
endif()

set(work "${CMAKE_CURRENT_BINARY_DIR}/commands-test")
file(MAKE_DIRECTORY "${work}")
file(WRITE "${work}/kyoto.mod" "module commands;\n")
file(WRITE "${work}/inference.kyo" [=[
import std::testing;
struct box<T> { value: T; }
function new() -> *box<i64> { return &box<i64>{value: 42}; }
function identity<T>(value: T) -> T { return value; }
function relay<U>(value: U) -> U { return identity(value); }
function unwrap<T>(item: *box<T>) -> T { return item.value; }
function increment(value: i64) -> i64 { return value + 1; }
function apply<T>(transform: function(T) -> T, value: T) -> T { return transform(value); }
function main() {
    testing::assert_eq(42, identity(42));
    testing::assert_eq("text", relay("text"));
    testing::assert_eq(42, unwrap(new()));
    testing::assert_eq(42, apply(increment, 41));
    testing::assert_eq(42, identity<i64>(42));
    if ("a\0x" == "a\0y") { panic("string equality stopped before the end"); }
}
]=])
execute_process(COMMAND "${KYOTO}" run "${work}/inference.kyo" COMMAND_ERROR_IS_FATAL ANY)

function(expect_check_error name source message)
    file(WRITE "${work}/${name}.kyo" "${source}")
    execute_process(COMMAND "${KYOTO}" check "${work}/${name}.kyo"
        RESULT_VARIABLE status OUTPUT_VARIABLE diagnostic)
    if(NOT status STREQUAL "1" OR NOT diagnostic MATCHES "${message}")
        message(FATAL_ERROR "Unexpected ${name} diagnostic ${status}: ${diagnostic}")
    endif()
endfunction()

expect_check_error(inference_conflict
    "function same<T>(a: T, b: T) -> T { return a; } function main() { val x = same(1, true); }"
    "conflicting types inferred")
expect_check_error(inference_missing
    "function make<T>() {} function main() { make(); }"
    "cannot infer type argument")
expect_check_error(constructor_name
    "struct item {} function new_item() -> *item { return &item{}; }"
    "constructor must be named new")
expect_check_error(constructor_parameters
    "struct item {} function new(value: i64) -> *item { return &item{}; }"
    "constructor must be declared")
expect_check_error(constructor_result
    "function new() -> i64 { return 1; }"
    "constructor must be declared")

file(WRITE "${work}/dependency.kyo" "function ignored_Test() { panic(\"imported test\"); }\n")
file(WRITE "${work}/passing.kyo" [=[
import commands::dependency;
import std::io;
import std::testing;

struct value { number: i64; }

function only_Test() {
    io::println("successful test output is hidden");
    testing::assert(true, "condition should pass");
    testing::assert_eq("Kyoto", "Kyoto");
]=])
foreach(index RANGE 1 65)
    file(APPEND "${work}/passing.kyo" "    val item${index} = &value{ number: ${index} };\n")
endforeach()
foreach(index RANGE 1 65)
    file(APPEND "${work}/passing.kyo" "    testing::assert_eq(${index}, item${index}.number);\n")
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
function main() -> i64 { foo(); return 0; }
function foo() { bar(); }
function bar() { baz(); }
function baz() { quux(); }
function quux() { testing::assert_eq("123", "122"); }
]=])
execute_process(COMMAND "${KYOTO}" run "${work}/traces/forward.kyo"
    RESULT_VARIABLE result ERROR_VARIABLE error)
if(NOT result STREQUAL "1" OR NOT error MATCHES "panic: expected 123, got 122\n  in std/testing\\.fail\n  in std/testing\\.assert_eq\n  in commands/traces/forward\\.quux\n  in commands/traces/forward\\.baz\n  in commands/traces/forward\\.bar\n  in commands/traces/forward\\.foo\n  in commands/traces/forward\\.main")
    message(FATAL_ERROR "Unexpected forward-call panic trace ${result}:\n${error}")
endif()

expect_check_error(missing_return "function f(flag: bool) -> i64 { if (flag) { return 1; } }" "missing return")
expect_check_error(removed_match "enum state { a, b } function main() { match (state::a) { a {} b {} } }" "undeclared variable match")
expect_check_error(suffix "function main() { val x = 81u64; }" "explicit type")
expect_check_error(unsigned_overflow "function main() { u64 x = 18446744073709551616; }" "out of u64 range")
expect_check_error(inferred_overflow "function main() { val x = 9223372036854775808; }" "out of i64 range")
expect_check_error(explicit_error "function main() { val x = result<i64, i64>::ok(1)?; }" "bad character")
expect_check_error(bound "struct obj {} function f<T: comparable>(x: T) {} function main() { f(obj{}); }" "does not satisfy comparable")
expect_check_error(bare_spawn "function main() { spawn recover(); }" "spawn expects")
expect_check_error(struct_bound "struct obj {} struct key<T: comparable> { value: T; } function main() { val x = key<obj>{}; }" "does not satisfy comparable")

expect_check_error(duplicate_case "function main() { switch (1) { case 1, 2: break; case 2: break; } }" "duplicate case")
expect_check_error(duplicate_default "function main() { switch (false) { default: break; default: break; } }" "duplicate default")
expect_check_error(case_type "function main() { switch (1) { case true: break; } }" "case expects")
expect_check_error(case_range "function main() { u8 x = 1; switch (x) { case 256: break; } }" "out of range")
expect_check_error(switch_return "function f(x: i64) -> i64 { switch (x) { case 1: return 2; } }" "missing return")
expect_check_error(switch_break "function f(x: i64) -> i64 { switch (x) { case 1: break; default: return 2; } }" "missing return")
expect_check_error(switch_continue "function main() { switch (1) { case 1: continue; } }" "continue outside loop")
expect_check_error(case_scope "function main() { switch (1) { case 1: val local = 1; default: val value = local; } }" "unknown symbol local")

expect_check_error(case_assignment "function main() { var x = 1; switch { case x = 5: break; } }" "use == for comparison")
expect_check_error(case_not_bool "function main() { switch { case 42: break; } }" "condition expects bool")
expect_check_error(condition_return "function f(x: i64) -> i64 { switch { case x == 5: return 1; } }" "missing return")
