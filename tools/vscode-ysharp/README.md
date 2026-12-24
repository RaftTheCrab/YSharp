# Y# (YSharp) VS Code Extension

Provides syntax highlighting (`.ys` TextMate grammar), basic editor configuration, and an LSP client that launches the stdio language server in [`../yslsp.py`](../yslsp.py).

## Features

- Diagnostics from `build/ysc.exe` on open, change and save
- Hover, go-to-definition, completion (triggered by `.`), find references, rename and inlay hints

## Local installation

Copy or symlink this folder into `~/.vscode/extensions/ysharp-0.2.0` and reload VS Code.

## Requirements

- `python` on PATH (or set `ysharp.pythonPath`)
- A built `build/ysc.exe` in the repository root (`scripts\build.bat`)

The extension has no npm dependencies and starts the server with `python tools/yslsp.py` from this repository.

## Settings

- `ysharp.pythonPath`: Python executable used to run `yslsp.py` (default `python`)
- `ysharp.serverPath`: path to `yslsp.py` when the extension is installed outside the repository
