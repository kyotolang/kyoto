# Kyoto standard library

This is the standard library for Kyoto. Its modules are written in Kyoto and loaded by the compiler when you import them.

The compiler and standard library live in the same repository. CMake installs this directory by default, so a build includes the matching library. [Kyoto build instructions](../README.md)

## A first program

```kyoto
import std::io;
import std::string;

function main() {
    val greeting = string::concat("Hello, ", "Kyoto!");
    io::println(greeting);
}
```

## Strings

Kyoto loads the `string` type automatically. Import `std::string` to call its functions. Strings hold bytes and can contain zero bytes. Lengths and indexes count bytes.

- `slice(text, start, end)` shares the byte range from `start` up to but excluding `end`. Invalid bounds cause a panic.
- `size(text)` gives the length. `byte_at(text, index)` gives a byte from 0 to 255, or `-1` when the index is out of bounds.
- `equals(left, right)` returns `1` for equal strings and `0` otherwise. `concat(left, right)` joins two strings.
- `value.to_string()` formats integers in decimal and floating-point values with up to seven significant digits for `f32` or fifteen for `f64`. Booleans produce `"true"` or `"false"`, and strings preserve their contents.

The unsafe functions are `bytes`, which exposes the underlying pointer, and `str_len` and `str_cmp`, which operate on zero-terminated strings.

## Stringable values

Use `stringable` as a parameter or binding type to accept values with `to_string() -> string`. Kyoto supplies a default implementation. A struct's default representation is `Type@hash`, where the suffix is a hexadecimal identity hash. Define a public, safe `to_string() -> string` method on a struct to supply a representation based on its fields.

```kyoto
struct score { points: i64; }

function (value: score) to_string() -> string {
    return value.points.to_string();
}

function render(value: stringable) -> string {
    return value.to_string();
}
```

## Byte buffers

Import `std::buffer` to build up bytes one at a time. `new()` creates a buffer. `append(buffer, byte)` adds one byte and returns the new length. Use `size(buffer)` for the current length and `get(buffer, index)` to read a byte. `get` returns `-1` outside the buffer.

## Vectors

Import `std::containers::vector` and call `vector::new<T>()` to create a `*vector<T>`. A zero-value vector is also ready to use. Both start empty and allocate their contiguous element storage on demand.

- `length()`, `capacity()` and `is_empty()` report the current state. `reserve(minimum)` ensures room for at least that many elements without changing the length or shrinking storage.
- `append(value)` adds a value at the end. `insert(index, value)` inserts before an element or at the end. Both return the new length.
- `get(index)` reads an element. `set(index, value)` replaces it.
- `remove(index)` preserves the order of the remaining elements and returns the new length. `pop()` removes and returns the last element. `clear()` empties the vector. All three retain the allocated capacity.

Indices start at zero. `get`, `set` and `remove` require an existing index. `insert` also accepts the current length. Invalid indices, `pop()` on an empty vector and invalid capacities trigger a panic.

```kyoto
import std::containers::vector;

function main() -> i64 {
    val values = vector::new<i64>();
    values.reserve(4);
    values.append(40);
    values.insert(1, 42);
    values.pop();
    return values.get(0);
}
```

## Output and exit

Use `io::read_all()` to read standard input through EOF. It returns a `result<string, i64>`. Check `.is_error` before accessing `.ok`.

Import `std::io` for `print(text)`, `println(text)`, and `exit(status)`. `print` writes the string's bytes to standard output, and `println` adds a newline. The raw `write(fd, bytes, length)` function requires an `unsafe` context. On Windows builds with the native runtime, use stream `1` for standard output and `2` for standard error.

## Synchronization

Import `std::sync` for the `mutex` and `wait_group` types. Call `sync::mutex()` or `sync::wait_group()` to create them. Both zero values are ready to use. Share them by pointer and keep the same instance after its first use.

`mutex.lock()` acquires the mutex, and `mutex.unlock()` releases it. Contending callers acquire it in ticket order. A later acquisition sees the writes made before release. Locking twice waits for a release. Any coroutine holding a reference may release the mutex, and releasing an unlocked mutex panics.

Call `group.add(n)` before spawning the work, `group.done()` once per completed call, and `group.wait()` to wait for the counter to reach zero. A negative argument to `add` decrements the counter. Counter underflow and overflow panic. Once a round reaches zero, start the next round after its waits have returned. Writes made before `done()` are visible after `wait()` returns.

Waiting for either primitive frees the scheduler worker to run another coroutine.

### Atomic operations and parking

`std::atomic` provides sequentially consistent `load`, `store`, `exchange`, `compare_exchange` and `fetch_add` for aligned `*i64` addresses. `exchange` and `fetch_add` return the previous value. `compare_exchange` returns whether it replaced the expected value. Use atomic operations for every concurrent access to the same location.

`std::unsafe::parking` provides `wait_until(address, value)` and `wake_value(address, value)`. Publish a value with an atomic write before notifying waiters for that value. Waiting returns once it observes the requested value. Keep the address valid while any coroutine can access or wait on it.

## Raw memory

`std::unsafe::mem` provides `mem_copy`, `mem_set`, `mem_move`, and `mem_zero`. Use `mem_move` for overlapping byte ranges and `mem_zero` to clear a range. The caller supplies valid pointers and a byte count. The Kyoto runtime manages the lifetime of storage allocated with `alloc`.

## Testing

Import `std::testing` to use assertions in functions and methods ending in `_Test`.

- `assert(condition, message)` fails when the condition is false.
- `assert_eq(expected, actual, message)` infers the operand type, compares values that support `!=` and reports the supplied message on a mismatch. With the message omitted or empty, it formats both operands with `to_string()`.
- `fail(message)` fails immediately.

A failure calls `panic` and runs any deferred cleanup. Run the file with `kyoto test` to see failure diagnostics.

## License

See [LICENSE](LICENSE).
