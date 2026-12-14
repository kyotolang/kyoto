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

- `size(text)` gives the length. `byte_at(text, index)` gives a byte from 0 to 255, or `-1` when the index is out of bounds.
- `equals(left, right)` returns `1` for equal strings and `0` otherwise. `concat(left, right)` joins two strings.
- `from_i64`, `from_i32`, and `from_u8` format integers in decimal.

The unsafe functions are `bytes`, which exposes the underlying pointer, and `strlen` and `strcmp`, which operate on zero-terminated strings.

## Byte buffers

Import `std::buffer` to build up bytes one at a time. `new()` creates a buffer. `append(buffer, byte)` adds one byte and returns the new length. Use `size(buffer)` for the current length and `get(buffer, index)` to read a byte. `get` returns `-1` outside the buffer.

## Dynamic arrays

Import `std::containers::dynarray` and call `dynarray::new<T>()` with the element type. `append(value)` adds a value and returns the new length. `length()` gives the number of stored values. `get(index)` reads a value and `set(index, value)` replaces it. Indices start at zero. An out-of-bounds index terminates the program with status 1.

```kyoto
import std::containers::dynarray;

function main() -> i64 {
    val values = dynarray::new<i64>();
    values.append(42);
    return values.get(0);
}
```

## Output and exit

Import `std::io` for `print(text)`, `println(text)`, and `exit(status)`. `print` writes the string's bytes to standard output, and `println` adds a newline. The raw `write(fd, bytes, length)` function requires an `unsafe` context. On Windows builds with the native runtime, use stream `1` for standard output and `2` for standard error.

## Raw memory

`std::unsafe::mem` exposes `memcpy` and `memset`. The caller supplies valid pointers and a byte count. The Kyoto runtime manages the lifetime of storage allocated with `alloc`.

## License

See [LICENSE](LICENSE).
