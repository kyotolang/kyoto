'use strict';

const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawnSync } = require('node:child_process');
const { fileURLToPath, pathToFileURL } = require('node:url');

const compiler = process.argv[2];
const documents = new Map();
const pendingChecks = new Map();
const diagnosticsByRoot = new Map();
let incoming = Buffer.alloc(0);
let expectedLength = null;

function send(message) {
    const body = Buffer.from(JSON.stringify({ jsonrpc: '2.0', ...message }), 'utf8');
    process.stdout.write(`Content-Length: ${body.length}\r\n\r\n`);
    process.stdout.write(body);
}

function runCompiler(args, text) {
    const overlay = fs.mkdtempSync(path.join(os.tmpdir(), 'kyoto-editor-'));
    let result;
    try {
        for (const [uri, document] of documents) {
            const file = fileURLToPath(uri);
            const key = process.platform === 'win32' ? file.replace(/^([A-Za-z]):/, '$1/') : file.slice(1);
            const target = path.join(overlay, key);
            fs.mkdirSync(path.dirname(target), { recursive: true });
            fs.writeFileSync(target, document.text, 'utf8');
        }
        result = spawnSync(compiler, [...args, '--stdin'], {
            input: text,
            encoding: 'utf8',
            timeout: 10000,
            maxBuffer: 8 * 1024 * 1024,
            env: { ...process.env, KYOTO_SOURCE_OVERLAY: overlay },
        });
    } finally {
        fs.rmSync(overlay, { recursive: true, force: true });
    }
    if (result.error) throw result.error;
    return (result.stdout || '').split('\n').filter(Boolean).flatMap(line => {
        try { return [JSON.parse(line)]; } catch { return []; }
    });
}

function sourceText(uri) {
    return documents.get(uri)?.text ?? fs.readFileSync(fileURLToPath(uri), 'utf8');
}

function positionFromBytes(uri, position) {
    const lines = sourceText(uri).split('\n');
    const line = Math.max(0, Math.min(lines.length - 1, position.line - 1));
    const bytes = Buffer.from(lines[line] || '', 'utf8');
    const character = bytes.subarray(0, Math.max(0, position.column - 1)).toString('utf8').length;
    return { line, character };
}

function rangeFromBytes(uri, start, end) {
    return { start: positionFromBytes(uri, start), end: positionFromBytes(uri, end) };
}

function locationFromKyoto(location) {
    const uri = pathToFileURL(location.path).href;
    return { uri, range: rangeFromBytes(uri, location.start, location.end) };
}

function byteColumn(text, position) {
    const line = text.split('\n')[position.line] || '';
    return Buffer.byteLength(line.slice(0, position.character), 'utf8') + 1;
}

function refreshPublished(uris) {
    for (const uri of uris) {
        const diagnostics = [];
        const seen = new Set();
        for (const grouped of diagnosticsByRoot.values())
            for (const item of grouped.get(uri) || []) {
                const key = JSON.stringify([item.range, item.message]);
                if (!seen.has(key)) { seen.add(key); diagnostics.push(item); }
            }
        send({ method: 'textDocument/publishDiagnostics', params: { uri, diagnostics } });
    }
}

function checkDocument(uri) {
    if (!documents.has(uri)) return;
    const file = fileURLToPath(uri);
    const grouped = new Map();
    try {
        for (const item of runCompiler(['check', file], documents.get(uri).text)) {
            if (!item.message || !item.start || !item.end) continue;
            const target = item.path ? pathToFileURL(item.path).href : uri;
            const list = grouped.get(target) || [];
            list.push({
                range: rangeFromBytes(target, item.start, item.end),
                severity: 1,
                source: 'kyoto',
                message: item.message,
            });
            grouped.set(target, list);
        }
    } catch (error) {
        grouped.set(uri, [{
            range: { start: { line: 0, character: 0 }, end: { line: 0, character: 0 } },
            severity: 1,
            source: 'kyoto',
            message: `Kyoto check failed: ${error.message}`,
        }]);
    }
    const old = diagnosticsByRoot.get(uri) || new Map();
    diagnosticsByRoot.set(uri, grouped);
    refreshPublished(new Set([uri, ...old.keys(), ...grouped.keys()]));
}

function scheduleCheck(uri) {
    clearTimeout(pendingChecks.get(uri));
    pendingChecks.set(uri, setTimeout(() => {
        pendingChecks.delete(uri);
        checkDocument(uri);
    }, 150));
}

function query(method, params) {
    const uri = params.textDocument.uri;
    const file = fileURLToPath(uri);
    const text = sourceText(uri);
    const action = method === 'textDocument/completion' ? 'complete' :
                   method === 'textDocument/hover' ? 'hover' : 'definition';
    const items = runCompiler(['query', action, file,
        String(params.position.line + 1), String(byteColumn(text, params.position))], text);
    if (action === 'complete') {
        const kinds = { function: 3, variable: 6, field: 5, struct: 7, module: 9, keyword: 14 };
        return items.filter(item => item.kind === 'completion').map(item => ({
            label: item.label,
            kind: kinds[item.symbol] || 1,
            detail: item.type ? `${item.unsafe ? 'unsafe ' : ''}${item.type}` : undefined,
        }));
    }
    if (action === 'hover') {
        const item = items.find(value => value.kind === 'hover');
        if (!item) return null;
        const paramsText = (item.parameters || []).map(value => `${value.name}: ${value.type}`).join(', ');
        const signature = item.symbol === 'function' ?
            `${item.unsafe ? 'unsafe ' : ''}function ${item.label}(${paramsText}) -> ${item.type}` :
            `${item.label}: ${item.type}`;
        return { contents: { kind: 'markdown', value: `\`${signature}\`` } };
    }
    const item = items.find(value => value.kind === 'definition');
    return item ? locationFromKyoto(item.location) : null;
}

function handle(message) {
    const { method, params = {} } = message;
    if (method === 'initialize') {
        send({ id: message.id, result: {
            capabilities: {
                textDocumentSync: 1,
                completionProvider: { triggerCharacters: [':', '.'] },
                hoverProvider: true,
                definitionProvider: true,
                positionEncoding: 'utf-16',
            },
            serverInfo: { name: 'kyoto' },
        } });
        return;
    }
    if (method === 'shutdown') { send({ id: message.id, result: null }); return; }
    if (method === 'exit') { process.exit(0); }
    if (method === 'textDocument/didOpen') {
        const document = params.textDocument;
        documents.set(document.uri, { text: document.text, version: document.version });
        scheduleCheck(document.uri);
        return;
    }
    if (method === 'textDocument/didChange') {
        const uri = params.textDocument.uri;
        const change = params.contentChanges[params.contentChanges.length - 1];
        if (change) documents.set(uri, { text: change.text, version: params.textDocument.version });
        for (const openUri of documents.keys()) scheduleCheck(openUri);
        return;
    }
    if (method === 'textDocument/didSave') {
        for (const openUri of documents.keys()) scheduleCheck(openUri);
        return;
    }
    if (method === 'textDocument/didClose') {
        const uri = params.textDocument.uri;
        clearTimeout(pendingChecks.get(uri));
        pendingChecks.delete(uri);
        documents.delete(uri);
        const old = diagnosticsByRoot.get(uri) || new Map();
        diagnosticsByRoot.delete(uri);
        refreshPublished(new Set([uri, ...old.keys()]));
        for (const openUri of documents.keys()) scheduleCheck(openUri);
        return;
    }
    if (method === 'textDocument/completion' || method === 'textDocument/hover' ||
        method === 'textDocument/definition') {
        try { send({ id: message.id, result: query(method, params) }); }
        catch (error) { send({ id: message.id, error: { code: -32603, message: error.message } }); }
        return;
    }
    if (Object.prototype.hasOwnProperty.call(message, 'id'))
        send({ id: message.id, result: null });
}

process.stdin.on('data', chunk => {
    incoming = Buffer.concat([incoming, chunk]);
    while (true) {
        if (expectedLength === null) {
            const end = incoming.indexOf('\r\n\r\n');
            if (end < 0) break;
            const match = incoming.subarray(0, end).toString('ascii').match(/Content-Length:\s*(\d+)/i);
            incoming = incoming.subarray(end + 4);
            if (!match) { process.stderr.write('missing Content-Length\n'); process.exit(1); }
            expectedLength = Number(match[1]);
        }
        if (incoming.length < expectedLength) break;
        const body = incoming.subarray(0, expectedLength);
        incoming = incoming.subarray(expectedLength);
        expectedLength = null;
        try { handle(JSON.parse(body.toString('utf8'))); }
        catch (error) { process.stderr.write(`${error.message}\n`); }
    }
});
