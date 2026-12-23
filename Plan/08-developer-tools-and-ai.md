# Developer tools

| Feature | What it does | When |
| --- | --- | --- |
| `ysharp new mygame` | Creates a project that runs | v1 |
| `ysharp run`, `test`, `build` | Everyday commands | v1 |
| `ysharp format` | One code style | v1 |
| `ysharp explain` | Plain-words error help | v1 |
| AI guide file | Teaches an AI to write Y# | v1 |
| Templates | Command-line tool, window app, 2D game | v1 |
| Editor support | VS Code colors, then suggestions | v1 / v2 |

## Project layout
```
mygame/
  project.ysp
  AI_GUIDE.md
  src/main.ys
  tests/
  assets/
```
## project.ysp (Y#'s own format)
```
name: mygame
version: 0.1
targets: windows, android
use: graphics, physics
```

# Working well with AI and beginners
- A short language reference that fits in a model's context.
- Many small tested examples.
- `ysharp check --json` for write, check, fix loops.
- A command that prints a module's signatures and docs.
- Built-in `test` blocks.
- A benchmark of about 30 tasks to measure how well AI writes Y#.
- Beginner lessons from tested examples.
