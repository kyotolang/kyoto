**Languages:** [English](#en) | [Русский](#ru)

<a id="en"></a>

# Kyoto language specification

This file specifies the language accepted by the current compiler. If an example contradicts this document, the compiler and its tests are the source of truth until the discrepancy is fixed. Unlisted syntax and behavior are not part of the language contract yet.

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

The last path component is the alias by default; `as name` replaces it. An alias belongs to its importing file. A local path `myapp::math` resolves to `<project root>/math.kyo`. A standard path `std::io` resolves to `std/io.kyo` beside the compiler installation. `unsafe` is allowed as a path component. Imports recurse, each canonical file is compiled once, and cycles are errors. Duplicate aliases in one file are errors. External packages and versioned dependencies are not defined by this format.

The compiler automatically loads `std/string.kyo` so the `string` type and string literals exist without an explicit import. Its functions still need `import std::string;`. Other std modules are loaded only when imported.

## 2. Lexical rules

The source is scanned as bytes. Identifiers start with an ASCII letter or `_` and continue with ASCII letters, digits, or `_`. They are case sensitive and limited to 511 bytes. Whitespace separates tokens. `//` comments run through the end of a line; `/* ... */` comments cannot nest.

Integer literals are decimal digits with no type suffix. A leading `-` is a unary operator. The expression type is `i64`. The signed `i64` range is accepted, including `-9223372036854775808`; larger magnitudes are rejected.

Strings use double quotes. Escapes are `\n`, `\t`, `\r`, `\0`, `\"`, and `\\`. An embedded zero is data, not a terminator. The current scanner permits a literal newline in a string. Literal length is limited to 512 bytes. The compiler treats strings as bytes and does not validate UTF-8.

Reserved words: `as`, `break`, `continue`, `else`, `for`, `function`, `i32`, `i64`, `if`, `import`, `in`, `private`, `return`, `step`, `struct`, `syscall`, `u8`, `unsafe`, `val`, `var`, `void`, `while`. A legacy `print` token still exists internally, but the current scanner treats `print` as an identifier; use `std::io` for output. There are no boolean literals or a `bool` type.

Operators and punctuation: `+` `-` `*` `/` `%` `=` `==` `!=` `<` `<=` `>` `>=` `!` `&&` `||` `&` `->` `..` `::` `.` `;` `,` `:` `(` `)` `{` `}` `[` `]`. Semicolons end declarations and simple statements.

## 3. Types and values

Primitive value types are `u8`, `i32`, and `i64`. `void` denotes no value and is the default function result type. A struct declaration defines a named type:

```kyoto
struct pair { left: i64; right: i64; }
```

Each field has `name: type;`. Prefix `private` restricts field access to the module declaring that struct. Struct names and functions become usable after their declarations; forward declarations are not supported.

Pointer types are written `*T` or `T*`; the leading form is conventional. `*struct_type` is a managed pointer. Pointers to primitive values are raw. Nested pointers to structs are currently rejected. There is no null literal, array type, generic type, union, enum, interface, or function value.

A struct literal supplies every field in declaration order:

```kyoto
pair { left: 2, right: 3 }
```

The compiler checks initializer, assignment, argument, and return types. Integer values can convert among `u8`, `i32`, and `i64`; narrowing keeps the low 8 or 32 bits. `u8` is unsigned and `i32` is signed. Struct values do not convert to other structs. An implicit conversion from `i64`, `i32`, or `u8` to `string` exists only for arguments to a parameter of type `string`; the decimal formatting functions live in `std/string.kyo`. Raw pointers do not convert to `string`.

## 4. Bindings and scope

Bindings can occur at top level or in a function body:

```kyoto
var count = 1;
val title = "Kyoto";
var small: u8 = 7;
i64 legacy = 2;
```

`var` and `val` require an initializer; their type is inferred unless given after `:`. A type-first declaration may omit an initializer, except for a managed struct pointer. `val` prohibits rebinding the name; it does not make the object reached through a pointer immutable. `var` and type-first bindings are mutable. Repeating a name in the same scope is an error. Function parameters are local bindings. Globals are initialized before `main`, with imported modules processed before the importing file.

## 5. Functions and methods

Syntax:

```kyoto
function add(a: i64, b: i64) -> i64 { return a + b; }
function greet() { return; }
unsafe function raw_read(p: *u8) -> u8 { return p[0]; }
```

The result arrow may be omitted for `void`. A non-void `return` needs a value; `void` functions allow `return;` or reaching the closing brace. Calls take at most six parameters in the current backend. Functions are resolved by name within the current module, or through an import alias with `::`.

Methods have a named receiver before the method name:

```kyoto
function (item: pair) sum() -> i64 { return item.left + item.right; }
function (item: *pair) set(x: i64) { item.left = x; }
private function (item: pair) secret() -> i64 { return item.left; }
```

The receiver name is arbitrary. A method must be declared in the same module as its struct. `private` methods are callable only inside that module. Calls use `value.sum()` or `value.set(3)`. A pointer receiver can be invoked on an addressable value by taking its address automatically; a value receiver called through a pointer receives a copy. Defining both receiver forms with the same method name triggers a warning and dispatches by caller type. Mixing value and pointer receivers under different method names also triggers a warning. `private` currently applies to methods; a private free function is rejected.

## 6. Statements and control flow

A body is `{ statement* }`. Supported statements are bindings, assignments, function/method calls, `return`, `unsafe { ... }`, `if`, `while`, `for`, `break`, and `continue`. Assignments use `=`, including `name = expr;`, `name.field = expr;`, `name[index] = expr;`, and `*pointer = expr;` where permitted by the type and safety rules. A call used as a statement ends in `;`.

```kyoto
if (condition) { ... } else { ... }
while (condition) { ... }
for (i64 i in 0..5 step 1) { ... }
```

Conditions are expressions; zero is false and nonzero is true. `else` requires a braced block; there is no dedicated `else if` grammar. A `for` range includes both endpoints. `step` is optional and defaults to 1. A descending range is selected only when both bounds are integer literals and `start > end`. `break` and `continue` are valid only in a loop; `continue` in a `for` loop still runs the step expression.

## 7. Expressions

Primary forms: integer literal, string literal, identifier, call, `alias::name(...)`, struct literal, parenthesized expression, `alloc(expr)` and `syscall(...)`. Postfix forms: `expr.field`, `expr.method(...)`, and `expr[index]`. Prefix forms: `-expr`, `!expr`, `&expr`, and `*expr`.

Binary precedence, from lowest to highest:

1. `||`
2. `&&`
3. `==` `!=`
4. `<` `<=` `>` `>=`
5. `+` `-`
6. `*` `/` `%`

Operators at the same precedence associate left to right. `&&` and `||` short circuit and produce `i64` truth values (0 or 1). Comparisons produce `i64` truth values. `%` is signed remainder. Structs cannot be used as binary arithmetic operands. Pointers of the same type can be compared with `==` or `!=`. Raw pointer arithmetic (`+`/`-` an integer, with element-size scaling) requires `unsafe`. Managed struct pointers do not support arithmetic.

## 8. Values, pointers, and memory

A struct value `T` has value semantics: assignment, argument passing, return, and storage in another struct copy its fields recursively. `&value` creates a managed `*T` referring to the original value. `*managed_pointer` reads a copy; writing through it updates the original. Reassigning a `T` updates its existing box, so pointers previously taken to it continue to see the new value. A pointer to a struct field likewise continues to refer to that field after the parent value is reassigned. The compiler's managed allocations are traced by a nonmoving, conservative mark-and-sweep GC in the current runtime. Stack and global roots are scanned. Reachability may retain an object longer than necessary; programs do not explicitly free managed values.

Raw allocation via `alloc(size)` returns raw bytes and requires `unsafe`. Raw pointer address-taking, dereferencing, indexing, arithmetic, and syscall require an `unsafe` block or an `unsafe function`. Calls to an unsafe function also require unsafe context. A managed struct's `&` and `*` operations are safe. `unsafe` permits these operations; it does not add bounds checks or change the ownership of raw memory. The program is responsible for valid raw addresses and indexes.

## 9. Standard interface and target

The built-in `string` type is defined as a struct in `std/string.kyo` with private data and length fields. String literals are static values. The std functions `string::concat`, `string::size`, `string::equals`, and `string::byte_at` provide managed construction and byte operations. `io::print` accepts a `string` (or an implicitly converted integer), writes exactly its byte length, and does not append a newline. Other standard modules, including `std::buffer` and `std::unsafe::mem`, are separate imports. Their APIs are in the source files and are not language keywords.

The current target is Linux x86-64. `function main()` or `function main() -> i64` is the program entry point. A `void main` exits with status 0; an `i64` result is passed to the Linux exit syscall. The generated program does not link libc. A raw syscall is Linux-specific. The bootstrap compiler has no other backend in the current build.

## 10. Compiler interface and diagnostics

```bash
kyoto build main.kyo -o program
kyoto run main.kyo
kyoto check main.kyo
kyoto symbols main.kyo
kyoto query definition main.kyo LINE COLUMN
kyoto query hover main.kyo LINE COLUMN
kyoto query complete main.kyo LINE COLUMN
kyoto lsp
```

`build` accepts multiple source paths and produces an ELF executable; `run` builds and runs one file. Invoking `kyoto main.kyo` without a subcommand emits `out.s`. `check` emits newline-delimited JSON diagnostics. `symbols` and `query` provide editor data; `--stdin` on these commands analyzes unsaved text for the named source file, while imports still read from disk. Diagnostic lines and columns are one-based byte positions; offsets are zero-based UTF-8 bytes, and end positions are exclusive. LSP positions are converted to UTF-16.

The implementation currently does not define concurrency, exception handling, external package resolution, a stable ABI, cross-platform code generation, floating-point types, or user-defined generics. These are outside this implemented-language specification rather than implied future syntax.

---

<a id="ru"></a>

# Спецификация языка Kyoto

[English](#en)

Этот файл описывает язык, принимаемый текущим компилятором. Если пример противоречит этому документу, компилятор и его тесты являются источником истины, пока расхождение не исправлено. Не перечисленные синтаксис и поведение пока не входят в контракт языка.

## 1. Исходные файлы и проекты

Исходные файлы используют суффикс `.kyo`. Корень проекта содержит `kyoto.mod` с одним объявлением, например:

```kyoto
module myapp;
```

Компилятор ищет этот манифест вверх от исходного файла. Объявленное имя — корневой компонент путей локальных модулей. Импорты идут перед всеми объявлениями в каждом исходном файле:

```kyoto
import std::io;
import myapp::math as numbers;
```

Последний компонент пути по умолчанию является псевдонимом; `as name` заменяет его. Псевдоним принадлежит импортирующему файлу. Локальный путь `myapp::math` разрешается в `<project root>/math.kyo`. Стандартный путь `std::io` разрешается в `std/io.kyo` рядом с установкой компилятора. `unsafe` допускается как компонент пути. Импорты рекурсивны, каждый канонический файл компилируется один раз, циклы являются ошибками. Повторяющиеся псевдонимы в одном файле являются ошибками. Внешние пакеты и версионированные зависимости этим форматом не определяются.

Компилятор автоматически загружает `std/string.kyo`, поэтому тип `string` и строковые литералы существуют без явного импорта. Его функции всё ещё требуют `import std::string;`. Другие модули `std` загружаются только при импорте.

## 2. Лексические правила

Исходный текст сканируется как байты. Идентификаторы начинаются с ASCII-буквы или `_` и продолжаются ASCII-буквами, цифрами или `_`. Они чувствительны к регистру и ограничены 511 байтами. Пробельные символы разделяют токены. Комментарии `//` идут до конца строки; комментарии `/* ... */` не могут вкладываться.

Целочисленные литералы — десятичные цифры без суффикса типа. Ведущий `-` — унарный оператор. Тип выражения — `i64`. Принимается знаковый диапазон `i64`, включая `-9223372036854775808`; большие по модулю значения отвергаются.

Строки используют двойные кавычки. Экранирования: `\n`, `\t`, `\r`, `\0`, `\"` и `\\`. Встроенный ноль является данными, а не терминатором. Текущий сканер допускает литеральный перевод строки в строке. Длина литерала ограничена 512 байтами. Компилятор трактует строки как байты и не проверяет UTF-8.

Зарезервированные слова: `as`, `break`, `continue`, `else`, `for`, `function`, `i32`, `i64`, `if`, `import`, `in`, `private`, `return`, `step`, `struct`, `syscall`, `u8`, `unsafe`, `val`, `var`, `void`, `while`. Устаревший токен `print` всё ещё существует внутри, но текущий сканер трактует `print` как идентификатор; для вывода используйте `std::io`. 

Операторы и пунктуация: `+` `-` `*` `/` `%` `=` `==` `!=` `<` `<=` `>` `>=` `!` `&&` `||` `&` `->` `..` `::` `.` `;` `,` `:` `(` `)` `{` `}` `[` `]`. Точки с запятой завершают объявления и простые операторы.

## 3. Типы и значения

Примитивные типы значений — `u8`, `i32` и `i64`. `void` обозначает отсутствие значения и является типом результата функции по умолчанию. Объявление структуры определяет именованный тип:

```kyoto
struct pair { left: i64; right: i64; }
```

Каждое поле имеет вид `name: type;`. Префикс `private` ограничивает доступ к полю модулем, объявляющим эту структуру. Имена структур и функции становятся доступными после их объявлений; предварительные объявления не поддерживаются.

Типы указателей записываются как `*T` или `T*`; ведущая форма общепринята. `*struct_type` — управляемый указатель. Указатели на примитивные значения являются сырыми. Вложенные указатели на структуры сейчас отвергаются. Нет null-литерала, типа массива, обобщённого типа, объединения, перечисления, интерфейса или функционального значения.

Литерал структуры задаёт каждое поле в порядке объявления:

```kyoto
pair { left: 2, right: 3 }
```

Компилятор проверяет типы инициализаторов, присваиваний, аргументов и возвращаемых значений. Целочисленные значения могут преобразовываться между `u8`, `i32` и `i64`; сужение сохраняет младшие 8 или 32 бита. `u8` беззнаковый, `i32` знаковый. Значения структур не преобразуются в другие структуры. Неявное преобразование из `i64`, `i32` или `u8` в `string` существует только для аргументов параметра типа `string`; функции десятичного форматирования находятся в `std/string.kyo`. Сырые указатели не преобразуются в `string`.

## 4. Привязки и область видимости

Привязки могут находиться на верхнем уровне или в теле функции:

```kyoto
var count = 1;
val title = "Kyoto";
var small: u8 = 7;
i64 legacy = 2;
```

`var` и `val` требуют инициализатор; их тип выводится, если не указан после `:`. Объявление с типом в начале может опускать инициализатор, кроме управляемого указателя на структуру. `val` запрещает повторное связывание имени; это не делает объект, доступный через указатель, неизменяемым. `var` и привязки с типом в начале изменяемы. Повторение имени в одной области видимости является ошибкой. Параметры функций — локальные привязки. Глобальные переменные инициализируются перед `main`, причём импортированные модули обрабатываются перед импортирующим файлом.

## 5. Функции и методы

Синтаксис:

```kyoto
function add(a: i64, b: i64) -> i64 { return a + b; }
function greet() { return; }
unsafe function raw_read(p: *u8) -> u8 { return p[0]; }
```

Стрелка результата может быть опущена для `void`. `return` в не-`void` функции требует значения; `void`-функции допускают `return;` или достижение закрывающей скобки. Вызовы принимают не более шести параметров в текущем бэкенде. Функции разрешаются по имени в текущем модуле или через псевдоним импорта с `::`.

Методы имеют именованный получатель перед именем метода:

```kyoto
function (item: pair) sum() -> i64 { return item.left + item.right; }
function (item: *pair) set(x: i64) { item.left = x; }
private function (item: pair) secret() -> i64 { return item.left; }
```

Имя получателя произвольно. Метод должен быть объявлен в том же модуле, что и его структура. `private`-методы вызываются только внутри этого модуля. Вызовы используют `value.sum()` или `value.set(3)`. Метод с получателем-указателем можно вызвать для адресуемого значения, автоматически взяв его адрес; метод с получателем-значением, вызванный через указатель, получает копию. Определение обеих форм получателя с одним именем метода вызывает предупреждение, и диспетчеризация выполняется по типу вызывающего. Смешивание получателей-значений и получателей-указателей под разными именами методов также вызывает предупреждение. `private` сейчас применяется к методам; приватная свободная функция отвергается.

## 6. Операторы и управление потоком

Тело — это `{ statement* }`. Поддерживаемые операторы: привязки, присваивания, вызовы функций/методов, `return`, `unsafe { ... }`, `if`, `while`, `for`, `break` и `continue`. Присваивания используют `=`, включая `name = expr;`, `name.field = expr;`, `name[index] = expr;` и `*pointer = expr;`, где это разрешено правилами типов и безопасности. Вызов, используемый как оператор, заканчивается `;`.

```kyoto
if (condition) { ... } else { ... }
while (condition) { ... }
for (i64 i in 0..5 step 1) { ... }
```

Условия — это выражения; ноль ложен, ненулевое значение истинно. `else` требует блока в фигурных скобках; отдельной грамматики `else if` нет. Диапазон `for` включает обе границы. `step` необязателен и по умолчанию равен 1. Нисходящий диапазон выбирается только когда обе границы являются целочисленными литералами и `start > end`. `break` и `continue` допустимы только в цикле; `continue` в цикле `for` всё равно выполняет выражение `step`.

## 7. Выражения

Первичные формы: целочисленный литерал, строковый литерал, идентификатор, вызов, `alias::name(...)`, литерал структуры, выражение в скобках, `alloc(expr)` и `syscall(...)`. Постфиксные формы: `expr.field`, `expr.method(...)` и `expr[index]`. Префиксные формы: `-expr`, `!expr`, `&expr` и `*expr`.

Бинарный приоритет, от низшего к высшему:

1. `||`
2. `&&`
3. `==` `!=`
4. `<` `<=` `>` `>=`
5. `+` `-`
6. `*` `/` `%`

Операторы с одинаковым приоритетом ассоциируются слева направо. `&&` и `||` вычисляются с коротким замыканием и дают логические значения `i64` (0 или 1). Сравнения дают логические значения `i64`. `%` — знаковый остаток. Структуры нельзя использовать как операнды бинарной арифметики. Указатели одного типа можно сравнивать с помощью `==` или `!=`. Арифметика сырых указателей (`+`/`-` целое число, с масштабированием на размер элемента) требует `unsafe`. Управляемые указатели на структуры не поддерживают арифметику.

## 8. Значения, указатели и память

Значение структуры `T` имеет семантику значений: присваивание, передача аргумента, возврат и хранение в другой структуре рекурсивно копируют её поля. `&value` создаёт управляемый `*T`, ссылающийся на оригинал. `*managed_pointer` читает копию; запись через него обновляет оригинал. Повторное присваивание `T` обновляет его существующий бокс, поэтому указатели, взятые ранее, продолжают видеть новое значение. Указатель на поле структуры также продолжает ссылаться на это поле после повторного присваивания родительского значения. Управляемые выделения компилятора отслеживаются неперемещающимся консервативным mark-and-sweep GC в текущей среде выполнения. Стек и глобальные корни сканируются. Достижимость может удерживать объект дольше необходимого; программы явно не освобождают управляемые значения.

Сырое выделение через `alloc(size)` возвращает сырые байты и требует `unsafe`. Взятие адреса сырого указателя, разыменование, индексация, арифметика и `syscall` требуют блока `unsafe` или `unsafe function`. Вызовы unsafe-функции также требуют unsafe-контекста. Операции `&` и `*` для управляемой структуры безопасны. `unsafe` разрешает эти операции; он не добавляет проверки границ и не меняет владение сырой памятью. Программа отвечает за допустимые сырые адреса и индексы.

## 9. Стандартный интерфейс и целевая платформа

Встроенный тип `string` определён как структура в `std/string.kyo` с приватными полями `data` и `length`. Строковые литералы — статические значения. Функции std `string::concat`, `string::size`, `string::equals` и `string::byte_at` обеспечивают управляемое конструирование и байтовые операции. `io::print` принимает `string` (или неявно преобразованное целое), записывает ровно его байтовую длину и не добавляет перевод строки. Другие стандартные модули, включая `std::buffer` и `std::unsafe::mem`, импортируются отдельно. Их API находятся в исходных файлах и не являются ключевыми словами языка.

Текущая целевая платформа — Linux x86-64. `function main()` или `function main() -> i64` — точка входа программы. `void main` завершается со статусом 0; результат `i64` передаётся в syscall выхода Linux. Сгенерированная программа не линкуется с libc. Сырой syscall специфичен для Linux. Бутстрап-компилятор не имеет другого бэкенда в текущей сборке.

## 10. Интерфейс компилятора и диагностика

```bash
kyoto build main.kyo -o program
kyoto run main.kyo
kyoto check main.kyo
kyoto symbols main.kyo
kyoto query definition main.kyo LINE COLUMN
kyoto query hover main.kyo LINE COLUMN
kyoto query complete main.kyo LINE COLUMN
kyoto lsp
```

`build` принимает несколько путей к исходным файлам и создаёт ELF-исполняемый файл; `run` собирает и запускает один файл. Вызов `kyoto main.kyo` без подкоманды выводит `out.s`. `check` выдаёт JSON-диагностику, разделённую новыми строками. `symbols` и `query` предоставляют данные для редактора; `--stdin` в этих командах анализирует несохранённый текст для указанного исходного файла, при этом импорты всё равно читаются с диска. Строки и столбцы диагностики — однобайтовые позиции с единицы; смещения — нулевые UTF-8 байты, а конечные позиции исключительны. Позиции LSP преобразуются в UTF-16.

Реализация в настоящее время не определяет конкурентность, обработку исключений, разрешение внешних пакетов, стабильный ABI, кроссплатформенную генерацию кода, типы с плавающей точкой или пользовательские обобщения. Они находятся вне этой спецификации реализованного языка, а не подразумеваются как будущий синтаксис.