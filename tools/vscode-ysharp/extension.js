"use strict";

const cp = require("child_process");
const path = require("path");
const vscode = require("vscode");

const LANGUAGE_ID = "ysharp";

function toRange(range) {
    return new vscode.Range(
        range.start.line,
        range.start.character,
        range.end.line,
        range.end.character
    );
}

function docPos(doc, pos) {
    return {
        textDocument: { uri: doc.uri.toString() },
        position: { line: pos.line, character: pos.character },
    };
}

class LspClient {
    constructor(context) {
        this.pending = new Map();
        this.queue = [];
        this.buffer = Buffer.alloc(0);
        this.nextId = 1;
        this.ready = false;
        this.disposed = false;
        this.child = null;
        this.output = vscode.window.createOutputChannel("Y# Language Server");
        this.diagnostics = vscode.languages.createDiagnosticCollection("ysharp");
        context.subscriptions.push(this.output, this.diagnostics);
    }

    start() {
        const cfg = vscode.workspace.getConfiguration("ysharp");
        const python = cfg.get("pythonPath", "python");
        const configured = cfg.get("serverPath", "");
        const repoRoot = path.resolve(__dirname, "..", "..");
        const serverPath = configured || path.resolve(__dirname, "..", "yslsp.py");
        const folders = vscode.workspace.workspaceFolders;
        const rootUri = folders && folders.length > 0 ? folders[0].uri.toString() : null;

        this.child = cp.spawn(python, [serverPath], {
            cwd: repoRoot,
            stdio: ["pipe", "pipe", "pipe"],
        });
        this.child.stdout.on("data", (chunk) => this.onData(chunk));
        this.child.stderr.on("data", (chunk) => {
            this.output.appendLine(String(chunk).trimEnd());
        });
        this.child.on("error", (err) => {
            this.output.appendLine(`Failed to start language server: ${err.message}`);
            vscode.window.showErrorMessage(
                `Y# language server failed to start (${err.message}). ` +
                    'Set "ysharp.pythonPath" to your Python executable.'
            );
        });
        this.child.on("exit", (code) => {
            this.ready = false;
            this.output.appendLine(`Language server exited (${code}).`);
        });

        const id = this.nextId++;
        this.pending.set(id, {
            resolve: () => {
                this.ready = true;
                this.write({ jsonrpc: "2.0", method: "initialized", params: {} });
                for (const q of this.queue.splice(0)) {
                    this.write({ jsonrpc: "2.0", method: q.method, params: q.params });
                }
            },
            reject: () => {},
        });
        this.write({
            jsonrpc: "2.0",
            id,
            method: "initialize",
            params: {
                processId: process.pid,
                rootUri,
                capabilities: {
                    textDocument: {
                        synchronization: { didSave: true },
                        hover: { contentFormat: ["markdown", "plaintext"] },
                        completion: { completionItem: { snippetSupport: false } },
                        inlayHint: {},
                    },
                },
            },
        });
    }

    write(payload) {
        if (!this.child || this.disposed) return;
        const body = Buffer.from(JSON.stringify(payload), "utf8");
        this.child.stdin.write(`Content-Length: ${body.length}\r\n\r\n`);
        this.child.stdin.write(body);
    }

    request(method, params) {
        if (!this.ready) return Promise.resolve(null);
        const id = this.nextId++;
        return new Promise((resolve) => {
            this.pending.set(id, { resolve, reject: () => resolve(null) });
            this.write({ jsonrpc: "2.0", id, method, params });
        });
    }

    notify(method, params) {
        if (!this.ready) {
            this.queue.push({ method, params });
            return;
        }
        this.write({ jsonrpc: "2.0", method, params });
    }

    onData(chunk) {
        this.buffer = Buffer.concat([this.buffer, chunk]);
        for (;;) {
            const sep = this.buffer.indexOf("\r\n\r\n");
            if (sep < 0) return;
            const header = this.buffer.slice(0, sep).toString("ascii");
            const match = /content-length:\s*(\d+)/i.exec(header);
            if (!match) {
                this.buffer = this.buffer.slice(sep + 4);
                continue;
            }
            const length = parseInt(match[1], 10);
            const start = sep + 4;
            if (this.buffer.length < start + length) return;
            const body = this.buffer.slice(start, start + length).toString("utf8");
            this.buffer = this.buffer.slice(start + length);
            let msg;
            try {
                msg = JSON.parse(body);
            } catch (_) {
                continue;
            }
            this.handle(msg);
        }
    }

    handle(msg) {
        if (msg.id !== undefined && msg.method === undefined) {
            const p = this.pending.get(msg.id);
            if (!p) return;
            this.pending.delete(msg.id);
            if (msg.error) p.reject(new Error(msg.error.message || "LSP error"));
            else p.resolve(msg.result);
            return;
        }
        if (msg.method === "textDocument/publishDiagnostics") {
            this.onDiagnostics(msg.params || {});
        }
    }

    onDiagnostics(params) {
        const uri = vscode.Uri.parse(params.uri);
        const diags = (params.diagnostics || []).map((d) => {
            const severity = d.severity ? d.severity - 1 : vscode.DiagnosticSeverity.Error;
            const diag = new vscode.Diagnostic(toRange(d.range), d.message || "", severity);
            if (d.code !== undefined && d.code !== "") diag.code = d.code;
            diag.source = d.source || "ysc";
            return diag;
        });
        this.diagnostics.set(uri, diags);
    }

    dispose() {
        this.disposed = true;
        if (this.child) {
            try {
                const body = Buffer.from(JSON.stringify({ jsonrpc: "2.0", method: "exit" }), "utf8");
                this.child.stdin.write(`Content-Length: ${body.length}\r\n\r\n`);
                this.child.stdin.write(body);
                this.child.stdin.end();
            } catch (_) {}
            try {
                this.child.kill();
            } catch (_) {}
        }
    }
}

function activate(context) {
    const client = new LspClient(context);
    client.start();

    const openDoc = (doc) => {
        client.notify("textDocument/didOpen", {
            textDocument: {
                uri: doc.uri.toString(),
                languageId: LANGUAGE_ID,
                version: doc.version,
                text: doc.getText(),
            },
        });
    };

    context.subscriptions.push(
        vscode.workspace.onDidOpenTextDocument((doc) => {
            if (doc.languageId === LANGUAGE_ID) openDoc(doc);
        }),
        vscode.workspace.onDidChangeTextDocument((ev) => {
            const doc = ev.document;
            if (doc.languageId !== LANGUAGE_ID) return;
            client.notify("textDocument/didChange", {
                textDocument: { uri: doc.uri.toString(), version: doc.version },
                contentChanges: [{ text: doc.getText() }],
            });
        }),
        vscode.workspace.onDidSaveTextDocument((doc) => {
            if (doc.languageId !== LANGUAGE_ID) return;
            client.notify("textDocument/didSave", { textDocument: { uri: doc.uri.toString() } });
        }),
        vscode.workspace.onDidCloseTextDocument((doc) => {
            if (doc.languageId !== LANGUAGE_ID) return;
            client.notify("textDocument/didClose", { textDocument: { uri: doc.uri.toString() } });
        })
    );
    for (const doc of vscode.workspace.textDocuments || []) {
        if (doc.languageId === LANGUAGE_ID) openDoc(doc);
    }

    const selector = { language: LANGUAGE_ID };
    context.subscriptions.push(
        vscode.languages.registerHoverProvider(selector, {
            async provideHover(doc, pos) {
                const res = await client.request("textDocument/hover", docPos(doc, pos));
                if (!res || !res.contents) return null;
                const value = typeof res.contents === "string" ? res.contents : res.contents.value || "";
                return new vscode.Hover(new vscode.MarkdownString(value));
            },
        }),
        vscode.languages.registerDefinitionProvider(selector, {
            async provideDefinition(doc, pos) {
                const res = await client.request("textDocument/definition", docPos(doc, pos));
                if (!res) return null;
                const list = Array.isArray(res) ? res : [res];
                return list.map((loc) => new vscode.Location(vscode.Uri.parse(loc.uri), toRange(loc.range)));
            },
        }),
        vscode.languages.registerCompletionProvider(
            selector,
            {
                async provideCompletionItems(doc, pos) {
                    const res = await client.request("textDocument/completion", docPos(doc, pos));
                    const items = Array.isArray(res) ? res : (res && res.items) || [];
                    return items.map((it) => {
                        const kind = Math.max(0, (it.kind || 1) - 1);
                        const item = new vscode.CompletionItem(it.label, kind);
                        if (it.detail) item.detail = it.detail;
                        return item;
                    });
                },
            },
            "."
        ),
        vscode.languages.registerReferenceProvider(selector, {
            async provideReferences(doc, pos) {
                const params = docPos(doc, pos);
                params.context = { includeDeclaration: true };
                const res = await client.request("textDocument/references", params);
                return (res || []).map(
                    (loc) => new vscode.Location(vscode.Uri.parse(loc.uri), toRange(loc.range))
                );
            },
        }),
        vscode.languages.registerRenameProvider(selector, {
            async provideRenameEdits(doc, pos, newName) {
                const params = docPos(doc, pos);
                params.newName = newName;
                const res = await client.request("textDocument/rename", params);
                const edit = new vscode.WorkspaceEdit();
                if (!res || !res.changes) return edit;
                for (const [uri, edits] of Object.entries(res.changes)) {
                    for (const e of edits) {
                        edit.replace(vscode.Uri.parse(uri), toRange(e.range), e.newText);
                    }
                }
                return edit;
            },
        }),
        vscode.languages.registerInlayHintsProvider(selector, {
            async provideInlayHints(doc) {
                const res = await client.request("textDocument/inlayHint", {
                    textDocument: { uri: doc.uri.toString() },
                    range: {
                        start: { line: 0, character: 0 },
                        end: { line: doc.lineCount, character: 0 },
                    },
                });
                return (res || []).map((h) => {
                    const pos = new vscode.Position(h.position.line, h.position.character);
                    const kind =
                        h.kind === 2 ? vscode.InlayHintKind.Parameter : vscode.InlayHintKind.Type;
                    const hint = new vscode.InlayHint(pos, h.label, kind);
                    if (h.paddingRight) hint.paddingRight = true;
                    return hint;
                });
            },
        }),
        { dispose: () => client.dispose() }
    );
}

function deactivate() {}

module.exports = { activate, deactivate };
