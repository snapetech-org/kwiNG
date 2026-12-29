// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");
const path = require("node:path");

class TestEvent {
    constructor(type, values = {}) {
        this.type = type;
        this.defaultPrevented = false;
        Object.assign(this, values);
    }
    preventDefault() { this.defaultPrevented = true; }
}

class Element {
    constructor(id) {
        this.id = id;
        this.listeners = new Map();
        this.dataset = {};
        this.hidden = true;
        this.value = "";
        this.textContent = "";
        this.selectionStart = 0;
        this.selectionEnd = 0;
        this.disabled = false;
    }
    addEventListener(type, callback) {
        const list = this.listeners.get(type) ?? [];
        list.push(callback);
        this.listeners.set(type, list);
    }
    dispatchEvent(event) {
        let result;
        for (const callback of this.listeners.get(event.type) ?? []) result = callback(event);
        return result;
    }
    click() { return this.dispatchEvent(new TestEvent("click")); }
    focus() { document.activeElement = this; }
    select() { this.setSelectionRange(0, this.value.length); }
    setSelectionRange(start, end) {
        this.selectionStart = Math.max(0, Math.min(start, this.value.length));
        this.selectionEnd = Math.max(this.selectionStart, Math.min(end, this.value.length));
    }
    querySelectorAll() { return focusable; }
}

const ids = [
    "kwing-terminal-transcript", "kwing-terminal-review", "kwing-review-text",
    "kwing-review-search", "kwing-review-status", "kwing-review-previous",
    "kwing-review-next", "kwing-review-close", "kwing-review-select-all",
    "kwing-review-copy", "canvas",
];
const elements = Object.fromEntries(ids.map(id => [id, new Element(id)]));
const focusable = [
    elements["kwing-review-search"], elements["kwing-review-previous"],
    elements["kwing-review-next"], elements["kwing-review-text"],
    elements["kwing-review-select-all"], elements["kwing-review-copy"],
    elements["kwing-review-close"],
];
const document = {
    activeElement: null,
    getElementById: id => elements[id] ?? null,
    execCommand: () => {
        fallbackCopies++;
        return true;
    },
};
const windowListeners = new Map();
const window = {
    isSecureContext: true,
    addEventListener(type, callback) {
        const list = windowListeners.get(type) ?? [];
        list.push(callback);
        windowListeners.set(type, list);
    },
    dispatchEvent(event) {
        for (const callback of windowListeners.get(event.type) ?? []) callback(event);
        return true;
    },
};
const clipboardWrites = [];
let fallbackCopies = 0;
const navigator = { clipboard: { writeText: async text => clipboardWrites.push(text) } };
const source = fs.readFileSync(path.join(__dirname, "../src/web_accessibility.rs"), "utf8");
const match = source.match(/#\[wasm_bindgen\(inline_js = r#"\n([\s\S]*?)\n"#\)\]/);
assert.ok(match, "inline web review bridge found");
const script = match[1].replace(/\bexport function /g, "function ");
const context = vm.createContext({ document, window, navigator, Event: TestEvent, Array });
vm.runInContext(script, context);

async function main() {
    context.updateTerminalTranscript("transcript <literal>");
    assert.equal(elements["kwing-terminal-transcript"].textContent, "transcript <literal>");

    let closeCount = 0;
    context.installTerminalReviewClose(() => closeCount++);
    const text = "🦀 first needle, second needle";
    context.showTerminalReview(text, 0, 2);
    assert.equal(elements["kwing-terminal-review"].hidden, false);
    assert.equal(elements["kwing-review-text"].value, text);
    assert.deepEqual(
        [elements["kwing-review-text"].selectionStart, elements["kwing-review-text"].selectionEnd],
        [0, 2],
    );
    await elements["kwing-review-copy"].click();
    assert.deepEqual(clipboardWrites, ["🦀"]);
    window.isSecureContext = false;
    await elements["kwing-review-copy"].click();
    assert.equal(fallbackCopies, 1);
    window.isSecureContext = true;

    const search = elements["kwing-review-search"];
    search.value = "needle";
    search.dispatchEvent(new TestEvent("input"));
    elements["kwing-review-next"].click();
    assert.equal(elements["kwing-review-text"].selectionStart, text.indexOf("needle"));
    elements["kwing-review-next"].click();
    assert.equal(elements["kwing-review-text"].selectionStart, text.lastIndexOf("needle"));
    elements["kwing-review-next"].click();
    assert.equal(elements["kwing-review-text"].selectionStart, text.indexOf("needle"));
    elements["kwing-review-previous"].click();
    assert.equal(elements["kwing-review-text"].selectionStart, text.lastIndexOf("needle"));

    elements["kwing-review-select-all"].click();
    await elements["kwing-review-copy"].click();
    assert.deepEqual(clipboardWrites, ["🦀", text]);
    elements["kwing-review-close"].click();
    assert.equal(closeCount, 1);

    elements["kwing-terminal-review"].dispatchEvent(new TestEvent("keydown", { key: "Escape" }));
    assert.equal(closeCount, 2);
    context.hideTerminalReview();
    assert.equal(elements["kwing-terminal-review"].hidden, true);
    assert.equal(elements["kwing-review-text"].value, "");
    assert.equal(elements["kwing-review-search"].value, "");
    assert.equal(document.activeElement, elements.canvas);
}

main().catch(error => {
    process.exitCode = 1;
    console.error(error);
});
