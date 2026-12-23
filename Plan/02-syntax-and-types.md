# Syntax and types (v1 draft)

## Variables and types
```
int score = 0;            // can change
const float speed = 4.5;  // cannot change
int[3] lives = [3, 3, 3];
string name = "Ana";
str nickname = name;      // str is the same type as string
```
- `int` and `float` are 32-bit. Exact sizes: `int8` to `int64`, `uint8` to `uint64`, `float32`, `float64`, `usize`.
- `bool` for true or false.
- Conversions are written out: `float(score)`.

## Control flow
```
if health < 50 { io.print("Low health!"); } else { io.print("Fine."); }
for i in 0..3 { coins += 10; }   // runs 3 times
```

## Functions and structs
```
struct Player { string name; int score; }

int double_it(int number) { return number * 2; }

Player p = { name: "Ana", score: 5 };
p.score += 1;
```

## Enums and match
```
enum Shape {
    Circle(float radius),
    Box(float width, float height),
}

float area(Shape s) {
    match s {
        Circle(r) => return 3.14159 * r * r;
        Box(w, h) => return w * h;
    }
}
```
`match` must cover every case.

## Generics
```
struct Pair<T> { T first; T second; }

T largest<T: Ordered>(T a, T b) {
    if a > b { return a; }
    return b;
}
```
The compiler infers `T` and makes one copy per type used.

## Errors and optional values
```
int ! ParseError read_age(string text) {
    int age = try parse_int(text);
    return age;
}

int age = read_age("21") else 0;
string? winner;                       // may hold nothing
io.print(winner else "No winner yet");
```
`!` can fail, `try` passes the error up, `else` gives a fallback, `?` may be missing.

## Parsing rules
- Semicolons end statements; braces are required.
- Raw pointers are written `ptr<T>`.
- No preprocessor, `#include` or function overloading. Operators can be overloaded for math types.
