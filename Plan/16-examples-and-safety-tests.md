# Example programs and safety test suite (Phase 0)

These concrete programs stress-test the v1 syntax, ownership rules, error handling, and safety checks before compiler implementation begins.

---

## Part A: Passing example programs (`tests/pass/`)

### 1. Arithmetic exit code (Milestone 1)
```
// expect_exit: 7
int main() {
    return 1 + 2 * 3;
}
```

### 2. Variables, `const`, explicit casts, and loops
```
// expect_stdout: 55\n11.0\n
import std.io;

int main() {
    const int limit = 10;
    int sum = 0;
    for i in 1..11 {
        sum += i;
    }
    float average = float(sum) / float(limit);
    io.print(sum);
    io.print(average);
    return 0;
}
```

### 3. Mutation visibility (`mut`)
```
// expect_stdout: 110\n
import std.io;

struct Player {
    string name;
    int health;
}

void heal(mut Player p, int amount) {
    p.health += amount;
}

int main() {
    Player hero = { name: "Ana", health: 80 };
    heal(mut hero, 30);
    io.print(hero.health);
    return 0;
}
```

### 4. Tagged `enum` and exhaustive `match`
```
// expect_stdout: 12.0\n
import std.io;

enum Shape {
    Circle(float radius),
    Rect(float w, float h),
}

float area(Shape s) {
    match s {
        Circle(r) => return 3.14159 * r * r;
        Rect(w, h) => return w * h;
    }
}

int main() {
    Shape box = Shape.Rect(3.0, 4.0);
    io.print(area(box));
    return 0;
}
```

### 5. Errors (`!`, `try`, `else`) and optionals (`?`)
```
// expect_stdout: 21\n0\nNo winner\n
import std.io;
import std.conv;

int ! conv.ParseError read_age(string text) {
    int age = try conv.parse_int(text);
    return age;
}

int main() {
    int a = read_age("21") else 0;
    int b = read_age("bad") else 0;
    string? winner;
    io.print(a);
    io.print(b);
    io.print(winner else "No winner");
    return 0;
}
```

### 6. Generics with `interface` and `impl`
```
// expect_stdout: 9\n
import std.io;

interface Ordered {
    bool less_than(Self other);
}

impl Ordered for int {
    bool less_than(int other) { return self < other; }
}

T largest<T: Ordered>(T a, T b) {
    if a.less_than(b) { return b; }
    return a;
}

int main() {
    io.print(largest(4, 9));
    return 0;
}
```

### 7. `Pool<T>` and `Handle<T>` (safe entity lifecycle)
```
// expect_stdout: hit\ngone\n
import std.io;

struct Enemy { int hp; }

int main() {
    Pool<Enemy> enemies = Pool<Enemy>.new();
    Handle<Enemy> target = enemies.add({ hp: 100 });

    if enemies.get(target) |mut e| {
        e.hp -= 25;
        io.print("hit");
    }

    enemies.remove(target);

    if enemies.get(target) |e| {
        io.print("still alive");
    } else {
        io.print("gone");
    }
    return 0;
}
```

### 8. `Arena` frame allocation
```
// expect_stdout: 3\n
import std.io;

int main() {
    Arena scratch = Arena.new(4096);
    List<int> items = List<int>.in(mut scratch);
    items.push(10);
    items.push(20);
    items.push(30);
    io.print(items.len());
    scratch.reset();
    return 0;
}
```

### 9. `Task<T>` and `Channel<T>` concurrency
```
// expect_stdout: 42\n
import std.io;

int compute(int x) { return x * 2; }

int main() {
    Task<int> job = spawn compute(21);
    int result = job.wait();
    io.print(result);
    return 0;
}
```

### 10. Built-in `test` block
```
// expect_test_pass: 1
int add(int a, int b) { return a + b; }

test "add works for positive numbers" {
    assert(add(2, 3) == 5);
}
```

---

## Part B: Rejected safety tests (`tests/fail/`)

Every unsafe or ambiguous program below must be rejected by `ysc` with its exact error code:

| Test file | Code | What it tests |
| --- | --- | --- |
| `01_implicit_cast.ys` | `E0201` | `float f = 5;` (implicit `int` to `float`) |
| `02_use_after_move.ys` | `E0301` | Passing `Player` with `take` then reading it |
| `03_missing_mut_call.ys` | `E0302` | Calling `heal(hero)` without `mut` |
| `04_double_mut_borrow.ys` | `E0303` | `swap(mut a, mut a)` (overlapping `mut` borrows) |
| `05_mut_and_read_borrow.ys` | `E0303` | `update(mut a, a)` (simultaneous `mut` + read borrow) |
| `06_uninit_read.ys` | `E0304` | `int x; io.print(x);` (non-optional uninitialized read) |
| `07_non_exhaustive_match.ys` | `E0401` | `match` on `Shape` missing `Rect` arm |
| `08_unchecked_optional.ys` | `E0202` | Using `string?` directly where `string` is expected |
| `09_unsafe_ptr_outside.ys` | `E0501` | Dereferencing `ptr<int>` outside `unsafe { ... }` |
| `10_c_call_outside_unsafe.ys` | `E0502` | Calling `import c` function outside `unsafe { ... }` |
| `11_static_oob.ys` | `E0402` | `int[3] a = [1, 2, 3]; a[5];` (compile-time out of bounds) |
| `12_send_handle_to_task.ys` | `E0305` | Passing `Handle<Enemy>` into `spawn` (not `Send`) |
