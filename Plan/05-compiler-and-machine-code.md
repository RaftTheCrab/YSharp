# Compiler and machine code

## Start
- Write the first compiler (`ysc`) in C++ with MSVC.
- Translate Y# to standard C17 and compile it with `cl`; also test with Clang or GCC.
- Pipeline: lexer, parser, type checking, safety checks, middle form, C output.
- The middle form (intermediate representation) lets new backends be added later.

```
cl /std:c++20 /EHsc /W4 ysc.cpp
cl /std:c17 /W4 out.c
```
First milestone: `int main() { return 1 + 2 * 3; }` builds and exits with code 7.

## Independence
| Stage | Written in | Still needs | Version |
| --- | --- | --- | --- |
| 0. Bootstrap | C++ | MSVC | v1 |
| 1. Self-hosting | Y# | A C compiler | v2 |
| 2. Own backend | Y# | Linker and system libraries | v2 |

## Machine code steps
| Step | Version | Done when |
| --- | --- | --- |
| Middle form with C output | v1 | All tests pass |
| x86-64 code generator | v2 | Same results as the C backend |
| Windows object and .exe writing | v2 | No C compiler needed for development builds |
| ARM64 for Android | v2 | Tests run on a real phone |
| Optimization and debugger support | v3 | Good enough for real projects |
| Linux and macOS backends | v3 | All tests pass |

## Speed
A fast own backend for development, C or LLVM for optimized releases, and rebuild only changed files. Matching LLVM's optimization with your own code generator is not a realistic goal.
