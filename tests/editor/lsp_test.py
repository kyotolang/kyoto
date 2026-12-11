import json
import os
import select
import subprocess
import sys
import time
from pathlib import Path

compiler = Path(sys.argv[1]).resolve()
root = Path(sys.argv[2]).resolve()
document = root / "tests" / "editor" / "imports.kyo"
uri = document.as_uri()
process = subprocess.Popen(
    [str(compiler), "lsp"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
    stderr=subprocess.PIPE,
)
buffer = bytearray()


def send(message):
    body = json.dumps({"jsonrpc": "2.0", **message}).encode("utf-8")
    process.stdin.write(f"Content-Length: {len(body)}\r\n\r\n".encode() + body)
    process.stdin.flush()


def receive(timeout=10):
    deadline = time.monotonic() + timeout
    while True:
        header_end = buffer.find(b"\r\n\r\n")
        if header_end >= 0:
            header = bytes(buffer[:header_end]).decode("ascii")
            length = int(next(line.split(":", 1)[1].strip() for line in header.split("\r\n")
                              if line.lower().startswith("content-length:")))
            if len(buffer) >= header_end + 4 + length:
                body = bytes(buffer[header_end + 4:header_end + 4 + length])
                del buffer[:header_end + 4 + length]
                return json.loads(body)
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise TimeoutError("language server did not respond")
        ready, _, _ = select.select([process.stdout], [], [], remaining)
        if not ready:
            raise TimeoutError("language server did not respond")
        chunk = os.read(process.stdout.fileno(), 4096)
        if not chunk:
            raise RuntimeError(process.stderr.read().decode("utf-8"))
        buffer.extend(chunk)


def until(predicate):
    while True:
        message = receive()
        if predicate(message):
            return message


try:
    send({"id": 1, "method": "initialize", "params": {"processId": os.getpid(), "capabilities": {}}})
    capabilities = until(lambda message: message.get("id") == 1)["result"]["capabilities"]
    assert capabilities["completionProvider"] and capabilities["definitionProvider"]
    send({"method": "initialized", "params": {}})

    source = document.read_text(encoding="utf-8")
    send({"method": "textDocument/didOpen", "params": {"textDocument": {
        "uri": uri, "languageId": "kyoto", "version": 1, "text": source,
    }}})
    opened = until(lambda message: message.get("method") == "textDocument/publishDiagnostics"
                   and message["params"]["uri"] == uri)
    assert opened["params"]["diagnostics"] == []

    position = {"line": 5, "character": 17}
    send({"id": 2, "method": "textDocument/completion", "params": {
        "textDocument": {"uri": uri}, "position": position,
    }})
    completion = until(lambda message: message.get("id") == 2)["result"]
    assert any(item["label"] == "double" for item in completion)

    send({"id": 3, "method": "textDocument/definition", "params": {
        "textDocument": {"uri": uri}, "position": position,
    }})
    definition = until(lambda message: message.get("id") == 3)["result"]
    assert definition["uri"] == (root / "tests" / "editor" / "imported_math.kyo").as_uri()
    assert definition["range"]["start"] == {"line": 0, "character": 9}

    send({"id": 4, "method": "textDocument/hover", "params": {
        "textDocument": {"uri": uri}, "position": position,
    }})
    hover = until(lambda message: message.get("id") == 4)["result"]
    assert "double(value: i64)" in hover["contents"]["value"]

    imported = root / "tests" / "editor" / "imported_math.kyo"
    imported_uri = imported.as_uri()
    imported_source = imported.read_text(encoding="utf-8")
    send({"method": "textDocument/didOpen", "params": {"textDocument": {
        "uri": imported_uri, "languageId": "kyoto", "version": 1, "text": imported_source,
    }}})
    changed_import = imported_source.replace("-> i64", "-> u8", 1)
    send({"method": "textDocument/didChange", "params": {
        "textDocument": {"uri": imported_uri, "version": 2},
        "contentChanges": [{"text": changed_import}],
    }})
    send({"id": 7, "method": "textDocument/hover", "params": {
        "textDocument": {"uri": uri}, "position": position,
    }})
    imported_hover = until(lambda message: message.get("id") == 7)["result"]
    assert "-> u8" in imported_hover["contents"]["value"]
    send({"method": "textDocument/didClose", "params": {"textDocument": {"uri": imported_uri}}})
    send({"id": 8, "method": "textDocument/hover", "params": {
        "textDocument": {"uri": uri}, "position": position,
    }})
    restored_hover = until(lambda message: message.get("id") == 8)["result"]
    assert "-> i64" in restored_hover["contents"]["value"]

    incomplete = "import std::io;\nfunction main() -> i64 {\n    io::\n}\n"
    send({"method": "textDocument/didChange", "params": {
        "textDocument": {"uri": uri, "version": 2}, "contentChanges": [{"text": incomplete}],
    }})
    changed = until(lambda message: message.get("method") == "textDocument/publishDiagnostics"
                    and message["params"]["uri"] == uri)
    assert changed["params"]["diagnostics"]
    send({"id": 5, "method": "textDocument/completion", "params": {
        "textDocument": {"uri": uri}, "position": {"line": 2, "character": 8},
    }})
    assert any(item["label"] == "print" for item in until(lambda message: message.get("id") == 5)["result"])

    unicode_source = 'function main() -> i64 { return "😀" + missing; }\n'
    send({"method": "textDocument/didChange", "params": {
        "textDocument": {"uri": uri, "version": 3}, "contentChanges": [{"text": unicode_source}],
    }})
    changed = until(lambda message: message.get("method") == "textDocument/publishDiagnostics"
                    and message["params"]["uri"] == uri)
    missing = next(item for item in changed["params"]["diagnostics"] if "unknown symbol missing" in item["message"])
    expected_column = len(unicode_source.split("missing")[0].encode("utf-16-le")) // 2
    assert missing["range"]["start"] == {"line": 0, "character": expected_column}

    send({"method": "textDocument/didClose", "params": {"textDocument": {"uri": uri}}})
    closed = until(lambda message: message.get("method") == "textDocument/publishDiagnostics"
                   and message["params"]["uri"] == uri)
    assert closed["params"]["diagnostics"] == []
    send({"id": 6, "method": "shutdown", "params": {}})
    assert until(lambda message: message.get("id") == 6)["result"] is None
    send({"method": "exit", "params": {}})
    assert process.wait(timeout=5) == 0
finally:
    if process.poll() is None:
        process.kill()
        process.wait(timeout=5)
