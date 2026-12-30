// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");
const path = require("node:path");

const source = fs.readFileSync(path.join(__dirname, "../src/appearance.rs"), "utf8");
const match = source.match(/inline_js\s*=\s*r#"([\s\S]*?)"#/);
assert.ok(match, "inline browser preference bridge found");
const script = match[1].replace(/\bexport function /g, "function ");

const entries = new Map();
const localStorage = {
    getItem: key => entries.get(key) ?? null,
    setItem: (key, value) => entries.set(key, value),
};
const context = vm.createContext({ localStorage });
vm.runInContext(script, context);

assert.equal(context.read("font-size-pt"), null);
assert.equal(context.read("keyboard-shortcuts"), null);
assert.equal(context.write("font-size-pt", "15"), true);
assert.equal(context.write("keyboard-shortcuts", "app"), true);
assert.equal(context.read("font-size-pt"), "15");
assert.equal(context.read("keyboard-shortcuts"), "app");
assert.deepEqual([...entries.keys()].sort(), [
    "kwing-slint.font-size-pt",
    "kwing-slint.keyboard-shortcuts",
]);

const blocked = vm.createContext({
    localStorage: {
        getItem() { throw new Error("storage denied"); },
        setItem() { throw new Error("storage denied"); },
    },
});
vm.runInContext(script, blocked);
assert.equal(blocked.read("keyboard-shortcuts"), null);
assert.equal(blocked.write("keyboard-shortcuts", "terminal"), false);

console.log("browser preference storage tests passed");
