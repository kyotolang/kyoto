'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const Module = require('node:module');
const { fileURLToPath, pathToFileURL } = require('node:url');

const root = process.argv[2];
const extensionRoot = path.join(root, 'editor', 'vscode');
const manifest = JSON.parse(fs.readFileSync(path.join(extensionRoot, 'package.json'), 'utf8'));
const language = JSON.parse(fs.readFileSync(path.join(extensionRoot, 'language-configuration.json'), 'utf8'));
const grammar = JSON.parse(fs.readFileSync(path.join(extensionRoot, 'syntaxes', 'kyoto.tmLanguage.json'), 'utf8'));
assert.equal(manifest.contributes.languages[0].id, 'kyoto');
assert.ok(manifest.contributes.languages[0].extensions.includes('.kyo'));
assert.equal(grammar.scopeName, 'source.kyoto');
assert.equal(language.comments.lineComment, '//');
const file = path.join(root, 'examples', 'import_demo.kyo');
const fileUri = pathToFileURL(file).href;
let source = fs.readFileSync(file, 'utf8');
const diagnostics = new Map();
const providers = {};
const events = {};
const messages = [];
const dispose = () => { };

const document = {
    languageId: 'kyoto', version: 1,
    uri: { scheme: 'file', fsPath: file, toString: () => fileUri },
    getText: () => source,
};
const vscode = {
    workspace: {
        workspaceFolders: [{ uri: { fsPath: root, toString: () => pathToFileURL(root).href } }],
        textDocuments: [document],
        getConfiguration: () => ({ get: () => '' }),
        onDidOpenTextDocument: callback => { events.open = callback; return { dispose }; },
        onDidChangeTextDocument: callback => { events.change = callback; return { dispose }; },
        onDidSaveTextDocument: callback => { events.save = callback; return { dispose }; },
        onDidCloseTextDocument: callback => { events.close = callback; return { dispose }; },
    },
    window: {
        createOutputChannel: () => ({ append: value => messages.push(value), appendLine: value => messages.push(value), dispose }),
        showWarningMessage: message => { throw new Error(message); },
    },
    languages: {
        createDiagnosticCollection: () => ({
            set: (uri, values) => diagnostics.set(uri.toString(), values),
            delete: uri => diagnostics.delete(uri.toString()),
            dispose,
        }),
        registerCompletionItemProvider: (_selector, provider) => { providers.complete = provider; return { dispose }; },
        registerHoverProvider: (_selector, provider) => { providers.hover = provider; return { dispose }; },
        registerDefinitionProvider: (_selector, provider) => { providers.definition = provider; return { dispose }; },
    },
    Uri: { parse: value => ({ scheme: 'file', fsPath: fileURLToPath(value), toString: () => value }) },
    Range: class {
        constructor(startLine, startCharacter, endLine, endCharacter) {
            this.start = { line: startLine, character: startCharacter };
            this.end = { line: endLine, character: endCharacter };
        }
    },
    Diagnostic: class { constructor(range, message, severity) { Object.assign(this, { range, message, severity }); } },
    DiagnosticSeverity: { Error: 0, Warning: 1 },
    CompletionItem: class { constructor(label, kind) { Object.assign(this, { label, kind }); } },
    MarkdownString: class { constructor(value) { this.value = value; } },
    Hover: class { constructor(contents) { this.contents = contents; } },
    Location: class { constructor(uri, range) { Object.assign(this, { uri, range }); } },
};

const originalLoad = Module._load;
Module._load = function (request, parent, isMain) {
    if (request === 'vscode') return vscode;
    return originalLoad.call(this, request, parent, isMain);
};
const extension = require(path.join(root, 'editor', 'vscode', 'extension.js'));
Module._load = originalLoad;

async function waitFor(predicate) {
    for (let attempt = 0; attempt < 40; attempt++) {
        if (predicate()) return;
        await new Promise(resolve => setTimeout(resolve, 50));
    }
    throw new Error(`timed out; server output: ${messages.join(' ')}`);
}

(async () => {
    const context = { subscriptions: [] };
    try {
        await extension.activate(context);
        assert.ok(providers.complete && providers.hover && providers.definition);
        await waitFor(() => diagnostics.has(fileUri));
        assert.equal(diagnostics.get(fileUri).length, 0);

        const position = { line: 5, character: 17 };
        const completion = await providers.complete.provideCompletionItems(document, position);
        assert.ok(completion.some(item => item.label === 'double'));
        const hover = await providers.hover.provideHover(document, position);
        assert.match(hover.contents.value, /double\(value: i64\)/);
        const definition = await providers.definition.provideDefinition(document, position);
        assert.equal(definition.uri.fsPath, path.join(root, 'demo', 'math.kyo'));

        source = 'import std::io;\nfunction main() -> i64 {\n    io::\n}\n';
        document.version++;
        events.change({ document });
        await waitFor(() => (diagnostics.get(fileUri) || []).length > 0);
        const unsaved = await providers.complete.provideCompletionItems(document, { line: 2, character: 8 });
        assert.ok(unsaved.some(item => item.label === 'print'));
    } finally {
        for (const item of context.subscriptions) item.dispose?.();
    }
})().catch(error => { console.error(error); process.exitCode = 1; });
