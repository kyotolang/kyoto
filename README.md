# Kyoto

Kyoto is an open source programming language that makes it easy to build simple yet efficient software.

To begin running kyoto, start with a small program, then use the language reference below when you need the details.

```kyoto
import std::io;

function main() {
    io::println("Hello from Kyoto");
}
```

Save it as `main.kyo` next to a `kyoto.mod` file containing `module hello;`. Run `kyoto run main.kyo` from the project directory.

Get the compiler and its runtime from [GitHub Releases](https://github.com/kyotolang/kyoto/releases). Use the ZIP on Windows or the tarball on Linux to get the complete distribution. The standalone compiler files need the runtime, standard library, and build tools from their platform distribution.

<details>
<summary>Build from native</summary>

### Build and run on Windows x86-64

The Windows build uses CMake, Ninja, and LLVM-MinGW UCRT for x86-64. Set `$llvm` to the unpacked toolchain folder in PowerShell. The example uses the versioned Clang executable from LLVM-MinGW 21.

```powershell
cmake -S . -B build-native -G Ninja "-DCMAKE_C_COMPILER=$llvm/bin/clang-21.exe" -DCMAKE_C_COMPILER_TARGET=x86_64-w64-windows-gnu
cmake --build build-native
ctest --test-dir build-native --output-on-failure
cpack --config build-native/CPackConfig.cmake
```

The ZIP contains the compiler, runtime, standard library, and tools it uses to build programs. Once unpacked, run the compiler from `bin\kyoto.exe`. [LLVM-MinGW downloads](https://github.com/mstorsjo/llvm-mingw/releases)

### Build and run on Linux

With CMake 3.22+, a C toolchain and GNU Binutils (`as` and `ld`):

```bash
cmake -S . -B build-linux
cmake --build build-linux
ctest --test-dir build-linux --output-on-failure
cmake --install build-linux --prefix "$PWD/build-linux/install"
./build-linux/install/bin/kyoto run examples/stdlib_demo.kyo
```

CMake installs the standard library from this repository's `std/` directory. Use `-DKYOTO_STDLIB_DIR=/path/to/std` to install a different copy. If an existing build cache points at the old standalone checkout, run `cmake -S . -B <build-dir> -U KYOTO_STDLIB_DIR` to pick up the new default. For an uninstalled compiler, set `KYOTO_STDLIB=/path/to/std` when the library is outside the compiler's parent directories. [Standard library reference](std/README.md)

Node.js is required for `kyoto lsp`. CTest runs the VS Code client integration test when the separate editor checkout is available at `../ide/vscode` or the path set with `-DKYOTO_VSCODE_DIR=/path/to/vscode`.

### Build a Windows executable from Linux

For experimental Windows x86-64 cross-compilation from Linux, configure with `cmake -S . -B build-cross -DKYOTO_WINDOWS_TARGET=ON` and run `cmake --build build-cross`. This configuration requires Clang, llvm-mc, llvm-dlltool and lld-link. Generate a PE32+ executable with `./build-cross/bin/kyoto build --target windows-x86_64 tests/windows/return42.kyo -o return42.exe`.

</details>

<a id="ru"></a>

## 1. Source files and projects

Source files use the `.kyo` suffix. A project root contains `kyoto.mod` with one declaration, for example:

```kyoto
module myapp;
```

The compiler searches upward from the source file for that manifest. The declared name is the root component of local module paths. Imports come before all declarations in each source file:

```kyoto
import std::io;
import myapp::math as numbers;
```

The last path component is the default alias. Use `as name` to pick another one. An alias belongs to its importing file. A local path `myapp::math` resolves to `<project root>/math.kyo`. A standard path `std::io` resolves to `std/io.kyo` beside the compiler installation. `unsafe` is allowed as a path component. Imports recurse, each canonical file is compiled once, and cycles are errors. Duplicate aliases in one file are errors. External packages and versioned dependencies are not defined by this format.

The compiler automatically loads `std/string.kyo` so the `string` type and string literals exist without an explicit import. Its functions still need `import std::string;`. Other std modules are loaded only when imported.

## 2. Lexical rules

The source is scanned as bytes. Identifiers start with an ASCII letter or `_` and continue with ASCII letters, digits, or `_`. They are case sensitive and limited to 511 bytes. Whitespace separates tokens. `//` comments run through the end of a line; `/* ... */` comments cannot nest.

Integer literals are decimal digits with no type suffix. A leading `-` is a unary operator. The expression type is `i64`. Literals fit in the signed `i64` range, including `-9223372036854775808`.

Strings use double quotes. Escapes are `\n`, `\t`, `\r`, `\0`, `\"`, and `\\`. An embedded zero is data, not a terminator. The current scanner permits a literal newline in a string. Literal length is limited to 512 bytes. The compiler treats strings as bytes and does not validate UTF-8.

Reserved words are `as`, `bool`, `break`, `continue`, `defer`, `else`, `enum`, `false`, `for`, `function`, `i32`, `i64`, `if`, `import`, `in`, `interface`, `null`, `panic`, `private`, `return`, `spawn`, `step`, `struct`, `syscall`, `true`, `u8`, `union`, `unsafe`, `val`, `var`, `void`, and `while`. `print` is an ordinary identifier. Import `std::io` to use `io::print`.

The language uses these operators and delimiters. `+` `-` `*` `/` `%` `=` `==` `!=` `<` `<=` `>` `>=` `!` `&&` `||` `&` `->` `..` `::` `.` `;` `,` `:` `(` `)` `{` `}` `[` `]`. Semicolons end declarations and simple statements.

## 3. Types and values

Primitive value types are `u8`, `i32`, `i64`, and `bool` (`true` and `false`). `void` denotes no value and is the default function result type. A struct declaration defines a named type:

```kyoto
struct pair { left: i64; right: i64; }
```

Each field has `name: type;`. Prefix `private` restricts field access to the module declaring that struct. Declare a type before using it in another type declaration or in a function signature.

Pointer types are written `*T` or `T*`. The pointee may be a type parameter, a struct, an enum, a union, an interface, a function type, a primitive or another pointer. Pointers directly to structs are managed. Other pointers require `unsafe` for dereferencing. Use an explicit type when initializing a binding with `null`, as in `val missing: *pair = null;`. `null` is accepted for pointers, function values, and interfaces. Pointers and function values can be compared with `null`.

A struct literal can supply named fields in any order. Kyoto evaluates the initializers in the order they appear. Omitted fields receive their zero values, so `pair{}` initializes both fields to zero.

```kyoto
pair { left: 2, right: 3 }
```

The zero value is `0` for integers, `false` for booleans, an empty string for strings, and `null` for pointers, function values, and interfaces. A nested struct gets zero values for its fields. An enum or union starts at its first variant, with a zero-valued payload for a union variant that carries one. A private field can be omitted from a literal outside its module.

The compiler checks initializer, assignment, argument, and return types. Integer values can convert among `u8`, `i32`, and `i64`; narrowing keeps the low 8 or 32 bits. `u8` is unsigned and `i32` is signed. When a call expects a `string` argument, the compiler accepts integers, booleans, and `stringable` values by converting them with `toString()`.

- Generic structs take up to four type parameters. Declare one with `struct box<T> { value: T; }` and construct an instance with `box<i64>{ value: 9 }`.
- Generic structs can point to their own specialization, as in `struct node<T> { next: *node<T>; value: T; }`. A receiver like `function (item: *node<T>) next() -> *node<T> { return item.next; }` declares `T` for that method's signature and body. Receiver parameters correspond to the struct parameters by position and may have different names.
- Import `std::containers::dynarray` for a growable array of any element type. [Standard library API](std/README.md#dynamic-arrays)
- `enum state { idle, busy }` defines named variants. Use `state::busy` or `alias::state::busy` for an imported enum. Values of the same enum support `==` and `!=`.
- `union outcome { ok: i64; error: string; empty; }` defines tagged variants. Construct them with `outcome::ok(42)` or `outcome::empty()`. Use `.is_ok` to test the variant, `.tag` for the zero-based tag, and `.ok` for the payload. Reading a payload from the wrong variant terminates the program.

## 4. Bindings and scope

Bindings can occur at top level or in a function body:

```kyoto
var count = 1;
val title = "Kyoto";
var small: u8 = 7;
i64 legacy = 2;
```

`var` and `val` require an initializer. Their type is inferred unless given after `:`. Type-first declarations of managed struct pointers also require an initializer. `val` prohibits rebinding the name and allows mutation through a pointer. `var` and type-first bindings are mutable. Repeating a name in the same scope is an error. Function parameters are local bindings. Globals are initialized before `main`, with imported modules processed before the importing file.

## 5. Functions and methods

Syntax:

```kyoto
function add(a: i64, b: i64) -> i64 { return a + b; }
function greet() { return; }
unsafe function raw_read(p: *u8) -> u8 { return p[0]; }
```

The result arrow may be omitted for `void`. A non-void `return` needs a value. `void` functions allow `return;` or reaching the closing brace. Calls take at most six parameters including any receiver. Functions are resolved by name within the current module, or through an import alias with `::`. A function name can also be used as a value, for example `val callback: function(i64, i64) -> i64 = add;`. Call it with `callback(20, 22)`. An `unsafe function(i64) -> i64` value requires an unsafe context at the call site.

Functions and methods are callable throughout their module, including before their declarations. This also lets two functions call each other recursively.

Free functions can declare up to four type parameters. Supply the type arguments explicitly at each call.

```kyoto
function identity<T>(value: T) -> T { return value; }
val answer = identity<i64>(42);
```

Methods have a named receiver before the method name:

```kyoto
function (item: pair) sum() -> i64 { return item.left + item.right; }
function (item: *pair) set(x: i64) { item.left = x; }
private function (item: pair) secret() -> i64 { return item.left; }
```

The receiver name is arbitrary. A method must be declared in the same module as its struct. `private` methods are callable only inside that module. Calls use `value.sum()` or `value.set(3)`. A pointer receiver can be invoked on an addressable value by taking its address automatically; a value receiver called through a pointer receives a copy. Defining both receiver forms with the same method name triggers a warning and dispatches by caller type. Mixing value and pointer receivers under different method names also triggers a warning. `private` currently applies to methods; a private free function is rejected.

An interface describes up to five explicit parameters per method, for example `interface counter { function get() -> i64; }`. A struct value or pointer can be passed where an interface is expected when it has public, safe pointer-receiver methods with matching signatures. Calls dispatch through the interface value. Interface dispatch is implemented, with limitations such as the unsupported comparison of an interface value with `null`.

The built-in `stringable` interface accepts any value and exposes `toString() -> string`. Structs can customize their representation with a public, safe value- or pointer-receiver method of that signature. [Stringable values](std/README.md#stringable-values)

## 6. Statements and control flow

A body is `{ statement* }`. Supported statements are bindings, assignments, function/method calls, `return`, `unsafe { ... }`, `if`, `while`, `for`, `break`, and `continue`. Assignments use `=`, including `name = expr;`, `name.field = expr;`, `name[index] = expr;`, and `*pointer = expr;` where permitted by the type and safety rules. A call used as a statement ends in `;`.

```kyoto
if (condition) { ... } else { ... }
while (condition) { ... }
for (i64 i in 0..5 step 1) { ... }
```

Conditions are expressions; zero is false and nonzero is true. `else` requires a braced block; there is no dedicated `else if` grammar. A `for` range includes its start and excludes its end. For example, `0..5` visits 0 through 4. `step` is optional and defaults to 1. A descending range is selected only when both bounds are integer literals and `start > end`. `break` and `continue` are valid only in a loop; `continue` in a `for` loop still runs the step expression.

Use `defer resource.destroy();` to register cleanup for the current function. The receiver and arguments are evaluated when the call is registered. Deferred calls run in reverse registration order when the function returns or when `panic` unwinds it. Register destructors explicitly with `defer`.

An anonymous function is an expression. It can use module-level names and takes local values through explicit parameters. With `defer` or `spawn`, an immediately invoked anonymous function may end at a line break after the call.

```kyoto
defer function() {
    io::println("cleanup");
}();

spawn function(message: string) {
    defer io::println("done");
    io::println(message);
}("working");
```

`spawn call();` evaluates the receiver and arguments in the caller and starts the call on its own operating-system thread. Spawned calls can execute in parallel with each other and with the caller. An ordinary `return` runs that function's deferred calls. The runtime discards the result of a spawned call and waits for outstanding calls after a normal return from `main`. Shared mutable data requires synchronization.

`panic("message");` prints the message and the Kyoto call stack to standard error. Frames use source module paths and function or method names, such as `std/testing.assert_eq_string`. The runtime runs deferred calls from the innermost function outward and terminates the process with status 1.

## 7. Expressions

Primary forms include integer, string, boolean, `null` and struct literals, names, enum variants, union constructors, parenthesized expressions, `alloc(expr)`, `alloc<T>(count)` and `syscall(...)`. Postfix forms include calls, field and method access, and pointer indexing. Prefix forms are `-expr`, `!expr`, `&expr`, and `*expr`.

Binary precedence, from lowest to highest:

1. `||`
2. `&&`
3. `==` `!=`
4. `<` `<=` `>` `>=`
5. `+` `-`
6. `*` `/` `%`

Operators at the same precedence associate left to right. `&&` and `||` short circuit. Logical operators and comparisons produce `bool`. A `bool` can convert to an integer, but an integer does not implicitly convert to `bool`. `%` is signed remainder. Pointers of the same type support `==` and `!=`. Only raw pointers support pointer arithmetic, which requires `unsafe` and scales the offset by the element size.

## 8. Values, pointers, and memory

A struct value `T` has value semantics: assignment, argument passing, return, and storage in another struct copy its fields recursively. `&value` creates a managed `*T` referring to the original value. `*managed_pointer` reads a copy; writing through it updates the original. Reassigning a `T` updates its existing box, so pointers previously taken to it continue to see the new value. A pointer to a struct field likewise continues to refer to that field after the parent value is reassigned. The runtime uses a conservative mark-and-sweep collector that keeps objects at stable addresses. It scans the stack and global roots. Reachability may retain an object longer than necessary; programs do not explicitly free managed values.

The collector runs every 64 allocation requests. Each collection retains reachable objects, so a function can keep more than 64 allocations alive at once.

`alloc(size)` returns a `*u8` to GC-managed byte storage. `alloc<T>(count)` reserves zero-initialized storage for `count` values of type `T` and returns a `*T`. Both forms require an `unsafe` context and terminate the program on an invalid size or allocation failure. Raw address-taking, dereferencing, pointer indexing, pointer arithmetic, and `syscall` also require an unsafe context. A managed struct's `&` and `*` operations are safe. The caller must keep pointer indexes within the allocation.

## 9. Standard interface and target

The built-in `string` type is defined as a struct in `std/string.kyo` with private data and length fields. String literals are static values. The std functions `string::concat`, `string::size`, `string::equals`, and `string::byte_at` provide managed construction and byte operations. `io::print` writes the string's bytes, including embedded zeros. `io::println` appends a newline. Both accept an implicitly converted integer. Other standard modules include the growable byte buffer `std::buffer` and the raw memory utilities in `std::unsafe::mem`.

Kyoto targets Linux and Windows on x86-64. Write `function main()` for a program that exits with status 0, or `function main() -> i64` to return an exit status. Raw `syscall` is available for Linux targets. On Windows, `std::io` provides standard output, standard error, and process exit.

## 10. Compiler interface and diagnostics

```bash
kyoto build main.kyo -o program
kyoto run main.kyo
kyoto tree main.kyo
kyoto test calculator.kyo
kyoto test ./...
kyoto check main.kyo
kyoto symbols main.kyo
kyoto query definition main.kyo LINE COLUMN
kyoto query hover main.kyo LINE COLUMN
kyoto query complete main.kyo LINE COLUMN
kyoto lsp
```

`build` accepts multiple source paths. It produces ELF on Linux and PE on Windows. A Linux build configured for cross-compilation can select PE with `--target windows-x86_64`. `run` builds and runs one file, returning 0 on success and 1 on failure. To observe the program's exit status directly, use `build` and run the resulting executable. Invoking `kyoto main.kyo` without a subcommand emits `out.s`.

`tree` prints the selected file's typed AST after parsing and type checking. The output includes top-level declarations, function bodies, and source positions where available.

`check` emits newline-delimited JSON diagnostics. `symbols` and `query` expose editor data. All three support `--stdin` for the contents of an existing source path. The LSP server additionally overlays open imported documents so unsaved changes can be analyzed across files. Diagnostic lines and byte columns are one-based. Byte offsets are zero-based and end positions are exclusive. LSP positions use UTF-16.

## 11. Unit tests

`kyoto test file.kyo` runs the concrete functions and methods in that file whose names end in `_Test`. A test takes no explicit arguments. Methods receive a fresh zero-initialized receiver. Each test runs in a fresh process, so a panic fails that test and the runner continues with the next one. The command returns 0 if every test passes and 1 on failure or when the file has no tests.

Tests can return `void`, `bool`, or `i64`. Returning normally from a `void` test passes. Boolean tests pass on `true` and integer tests pass on 0.

Import `std::testing` for `assert(condition, message)`, `assert_eq_i64(expected, actual)`, `assert_eq_string(expected, actual)`, and `fail(message)`. Assertions use `panic` on failure, so deferred cleanup runs.

```kyoto
import std::testing;

function Addition_Test() {
    testing::assert_eq_i64(42, 20 + 22);
}
```

The runner prints an `ok` line for a passing file or a `FAIL` line followed by each failed test's name and captured output. It identifies the file with its module name and path relative to `kyoto.mod`, without the `.kyo` extension.

Run `kyoto test ./...` or `kyoto test ./` to discover tests recursively from the current directory. Pass a path such as `kyoto test std` or `kyoto test std/...` to start in that directory. The runner prints one result per module containing tests and continues after failures, returning 1 if any module fails. Recursive discovery skips hidden entries, symbolic links, `testdata`, and generated directories named `build` or starting with `build-`.
