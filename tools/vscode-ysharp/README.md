# Y# (YSharp) VS Code Extension

Provides syntax highlighting (`.ys` TextMate grammar) and basic editor configuration for Y#.

## Local installation
Copy or symlink this folder into `~/.vscode/extensions/ysharp-0.1.0` and reload VS Code.

## Language server
Pair with the stdio LSP server in [`../yslsp.py`](../yslsp.py):

```bash
python tools/ysharp.py lsp
```
