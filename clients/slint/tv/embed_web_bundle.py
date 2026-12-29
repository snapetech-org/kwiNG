#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
"""Create a self-contained HTML entry point for TV WebViews."""

from __future__ import annotations

import base64
import re
import sys
from pathlib import Path


def main() -> int:
    if len(sys.argv) != 3:
        print("usage: embed_web_bundle.py WEB_ROOT OUTPUT_HTML", file=sys.stderr)
        return 2

    web_root = Path(sys.argv[1])
    output = Path(sys.argv[2])
    package = web_root / "pkg"
    javascript_path = package / "kwing_slint_client.js"
    wasm_path = package / "kwing_slint_client_bg.wasm"
    html_path = web_root / "index.html"
    snippets = sorted(package.rglob("inline*.js"))

    for path in (javascript_path, wasm_path, html_path):
        if not path.is_file():
            print(f"missing WebAssembly build input: {path}", file=sys.stderr)
            return 1
    if not snippets:
        print("expected wasm-bindgen inline snippets", file=sys.stderr)
        return 1

    javascript = javascript_path.read_text(encoding="utf-8")
    snippet_paths = {
        f"./{path.relative_to(package).as_posix()}": path for path in snippets
    }
    used_snippets: set[Path] = set()
    inlined_snippets: set[Path] = set()
    import_pattern = re.compile(
        r'^[ \t]*import\s*\{[^}]+\}\s*from\s*["\']([^"\']+)["\'];\s*',
        re.MULTILINE,
    )
    namespace_import_pattern = re.compile(
        r'^[ \t]*import\s+\*\s+as\s+([A-Za-z_$][\w$]*)\s+from\s*["\']([^"\']+)["\'];?\s*',
        re.MULTILINE,
    )
    unresolved_imports: list[str] = []

    def inline_snippet(snippet_path: Path) -> str:
        used_snippets.add(snippet_path)
        if snippet_path in inlined_snippets:
            return ""
        inlined_snippets.add(snippet_path)
        source = snippet_path.read_text(encoding="utf-8")
        return source if source.endswith("\n") else source + "\n"

    def inline_import(match: re.Match[str]) -> str:
        specifier = match.group(1)
        snippet_path = snippet_paths.get(specifier)
        if snippet_path is None:
            unresolved_imports.append(specifier)
            return match.group(0)
        return inline_snippet(snippet_path)

    def inline_namespace_import(match: re.Match[str]) -> str:
        alias, specifier = match.groups()
        snippet_path = snippet_paths.get(specifier)
        if snippet_path is None:
            unresolved_imports.append(specifier)
            return match.group(0)
        source = snippet_path.read_text(encoding="utf-8")
        exports = re.findall(
            r"\bexport\s+(?:(?:async\s+)?function|class|const|let|var)\s+([A-Za-z_$][\w$]*)",
            source,
        )
        if not exports:
            unresolved_imports.append(f"{specifier} (namespace has no named exports)")
            return match.group(0)
        source = inline_snippet(snippet_path)
        namespace = ", ".join(exports)
        return f"{source}\nconst {alias} = Object.freeze({{ {namespace} }});\n"

    javascript, _ = import_pattern.subn(inline_import, javascript)
    javascript, _ = namespace_import_pattern.subn(inline_namespace_import, javascript)
    if (
        len(used_snippets) != len(snippets)
        or unresolved_imports
        or re.search(r"(?<![\w$])import(?:\s|\{|\()", javascript)
    ):
        print("could not inline wasm-bindgen JavaScript dependencies", file=sys.stderr)
        return 1

    html = html_path.read_text(encoding="utf-8")
    script = re.compile(
        r'(<script\b[^>]*type=["\']module["\'][^>]*>)(.*?)(</script>)',
        re.IGNORECASE | re.DOTALL,
    )
    module_match = script.search(html)
    expected_entry = re.compile(
        r'^\s*import\s+init\s+from\s+["\'][^"\']+["\'];\s*await\s+init\(\);\s*$',
        re.DOTALL,
    )
    if module_match is None or expected_entry.fullmatch(module_match.group(2)) is None:
        print("expected the standard wasm-pack web entry script in index.html", file=sys.stderr)
        return 1

    encoded = base64.b64encode(wasm_path.read_bytes()).decode("ascii")
    chunks = [encoded[index : index + 65_536] for index in range(0, len(encoded), 65_536)]
    chunk_array = ",\n".join(f'        "{chunk}"' for chunk in chunks)
    embedded_module = (
        module_match.group(1)
        + "\n"
        + javascript
        + "\nconst kwingWasmBytes = new Uint8Array("
        + str(wasm_path.stat().st_size)
        + ");\nlet kwingWasmOffset = 0;\n"
        + "for (const kwingWasmChunk of [\n"
        + chunk_array
        + "\n]) {\n"
        + "  const kwingWasmBinary = atob(kwingWasmChunk);\n"
        + "  for (let kwingByte = 0; kwingByte < kwingWasmBinary.length; kwingByte++) {\n"
        + "    kwingWasmBytes[kwingWasmOffset++] = kwingWasmBinary.charCodeAt(kwingByte);\n"
        + "  }\n}\n"
        + "await __wbg_init(kwingWasmBytes);\n"
        + module_match.group(3)
    )
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(
        html[: module_match.start()] + embedded_module + html[module_match.end() :],
        encoding="utf-8",
    )
    print(f"Created self-contained TV HTML at {output} ({output.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
