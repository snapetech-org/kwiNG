# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
from __future__ import annotations

import base64
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parents[3]
BUNDLER = REPO_ROOT / "clients/slint/tv/embed_web_bundle.py"
WEB_HOST = REPO_ROOT / "clients/slint/web/index.html"
WEB_ACCESSIBILITY = REPO_ROOT / "clients/slint/src/web_accessibility.rs"


class TvBundleTest(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory(prefix="kwing-tv-bundle-")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name) / "web"
        self.package = self.root / "pkg"
        snippets = self.package / "snippets" / "fixture"
        snippets.mkdir(parents=True)
        (self.root / "index.html").write_text(
            '<!doctype html><canvas id="canvas"></canvas>\n'
            '<script type="module">\n'
            '  import init from "./pkg/kwing_slint_client.js";\n'
            "  await init();\n"
            "</script>\n",
            encoding="utf-8",
        )
        (self.package / "kwing_slint_client.js").write_text(
            '/* wasm-bindgen output header */\n'
            'import{read,write}from"./snippets/fixture/inline0.js";'
            "async function __wbg_init(e){return e;}export{__wbg_init as default};",
            encoding="utf-8",
        )
        (snippets / "inline0.js").write_text(
            "export function read(){return null}export function write(){return true}",
            encoding="utf-8",
        )
        self.wasm = bytes(range(256)) * 300
        (self.package / "kwing_slint_client_bg.wasm").write_bytes(self.wasm)
        self.output = Path(self.temp.name) / "tv-inline.html"

    def run_bundler(self) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [sys.executable, str(BUNDLER), str(self.root), str(self.output)],
            capture_output=True,
            check=False,
            text=True,
        )

    def test_embeds_wasm_and_all_javascript_without_local_imports(self) -> None:
        result = self.run_bundler()
        self.assertEqual(result.returncode, 0, result.stderr)
        html = self.output.read_text(encoding="utf-8")
        self.assertIn("await __wbg_init(kwingWasmBytes)", html)
        self.assertIn("export function read()", html)
        self.assertNotRegex(html, r"(?<![\w$])import(?:\s|\{|\()")
        self.assertNotRegex(html, r"<script[^>]+src=")

        chunks_match = re.search(
            r"for \(const kwingWasmChunk of \[\n(.*?)\n\]\)", html, re.DOTALL
        )
        self.assertIsNotNone(chunks_match)
        chunks = re.findall(r'"([A-Za-z0-9+/=]+)"', chunks_match.group(1))
        self.assertGreater(len(chunks), 1)
        self.assertEqual(base64.b64decode("".join(chunks)), self.wasm)

    def test_inlines_multiple_wasm_bindgen_snippets(self) -> None:
        second_snippet = self.package / "snippets" / "fixture" / "inline1.js"
        second_snippet.write_text(
            "export function readKnownHostKeys(){return null}"
            "export function writeKnownHostKeys(){return true}",
            encoding="utf-8",
        )
        javascript_path = self.package / "kwing_slint_client.js"
        javascript = javascript_path.read_text(encoding="utf-8")
        javascript_path.write_text(
            javascript.replace(
                'import{read,write}from"./snippets/fixture/inline0.js";',
                'import{read,write}from"./snippets/fixture/inline0.js";'
                '\nimport{readKnownHostKeys,writeKnownHostKeys}from"./snippets/fixture/inline1.js";',
            ),
            encoding="utf-8",
        )

        result = self.run_bundler()
        self.assertEqual(result.returncode, 0, result.stderr)
        html = self.output.read_text(encoding="utf-8")
        self.assertIn("export function read()", html)
        self.assertIn("export function readKnownHostKeys()", html)
        self.assertNotRegex(html, r"(?<![\w$])import(?:\s|\{|\()")

    def test_inlines_repeated_wasm_bindgen_namespace_imports(self) -> None:
        javascript_path = self.package / "kwing_slint_client.js"
        javascript_path.write_text(
            'import {read,write}from"./snippets/fixture/inline0.js";\n'
            'import * as import1 from "./snippets/fixture/inline0.js"\n'
            'import * as import2 from "./snippets/fixture/inline0.js"\n'
            'const result = [import1.read(), import2.write()];\n'
            "export { result };\n",
            encoding="utf-8",
        )

        result = self.run_bundler()
        self.assertEqual(result.returncode, 0, result.stderr)
        html = self.output.read_text(encoding="utf-8")
        self.assertEqual(html.count("export function read()"), 1)
        self.assertIn("const import1 = Object.freeze({ read, write });", html)
        self.assertIn("const import2 = Object.freeze({ read, write });", html)
        self.assertNotRegex(html, r"(?<![\w$])import(?:\s|\{|\()")

    def test_rejects_unexpected_wasm_pack_entry_script(self) -> None:
        (self.root / "index.html").write_text(
            '<script type="module">import init from "./pkg/kwing_slint_client.js"; init();</script>',
            encoding="utf-8",
        )
        result = self.run_bundler()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("standard wasm-pack web entry script", result.stderr)
        self.assertFalse(self.output.exists())


class WebAccessibilityTest(unittest.TestCase):
    def test_terminal_transcript_is_focusable_and_written_as_text(self) -> None:
        html = WEB_HOST.read_text(encoding="utf-8")
        source = WEB_ACCESSIBILITY.read_text(encoding="utf-8")
        self.assertRegex(
            html,
            r'id="kwing-terminal-transcript"[^>]*role="region"[^>]*tabindex="0"',
        )
        self.assertIn("region.textContent = text", source)
        self.assertNotIn("innerHTML", source)

    def test_review_dialog_uses_dom_selection_and_system_clipboard(self) -> None:
        html = WEB_HOST.read_text(encoding="utf-8")
        source = WEB_ACCESSIBILITY.read_text(encoding="utf-8")
        self.assertIn('id="kwing-terminal-review" role="dialog" aria-modal="true"', html)
        self.assertIn('id="kwing-review-text" aria-label="Terminal history snapshot" readonly', html)
        self.assertIn('aria-live="polite"', html)
        self.assertIn("editor.setSelectionRange(start, end)", source)
        self.assertIn("navigator.clipboard.writeText", source)
        self.assertIn('document.execCommand("copy")', source)
        self.assertIn('window.dispatchEvent(new Event("kwing-review-close"))', source)
        self.assertIn('window.addEventListener("kwing-review-close", callback)', source)
        self.assertIn('editor.value = ""', source)
        self.assertNotIn("innerHTML", source)


if __name__ == "__main__":
    unittest.main()
