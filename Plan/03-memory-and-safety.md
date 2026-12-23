# Memory and safety

Goal: Rust-level memory safety in safe code without lifetime annotations, by restricting what programs can express.

## Design
- Each value has one owner; assigning copies or moves it.
- References are temporary. They cannot be stored in structs or returned.
- Linked data (game objects, UI trees, graphs) uses checked handles into a pool.
- Automatic cleanup at end of scope, plus arenas.
- Bounds, optional values and integer overflow are checked; variables must be initialized (an optional `T?` starts empty).
- Threads share no changeable data.
- `unsafe` blocks for raw pointers and C calls.

## Rules by example
**1. Changes are visible**
```
void heal(mut Player p) { p.score += 10; }
heal(mut hero);   // allowed
heal(hero);       // rejected
```
**2. Removed items cannot be touched**
```
Handle<Enemy> target = enemies.add({ health: 100 });
enemies.remove(target);
if enemies.get(target) |mut enemy| { enemy.health -= 10; }
else { io.print("No enemy there"); }   // this runs
```
**3. Lists cannot be overrun**
```
int[3] scores = [10, 20, 30];
scores[2];   // 30 (positions start at 0)
scores[5];   // rejected
```
A position known only at run time stops the program with a clear error.

**4. Empty values must be handled**
```
string? winner;
io.print(winner else "No winner yet");
```

## Limits
Some runtime checks and copies; some C++ patterns need handles. Safety depends on a correct compiler (including the generated C) and does not cover `unsafe` or C libraries. Study Hylo, Vale and Swift.
