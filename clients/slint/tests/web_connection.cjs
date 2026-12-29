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
        this.disabled = false;
        this.value = "";
        this.textContent = "";
        this.children = [];
    }
    addEventListener(type, callback) {
        const list = this.listeners.get(type) ?? [];
        list.push(callback);
        this.listeners.set(type, list);
    }
    dispatchEvent(event) {
        for (const callback of this.listeners.get(event.type) ?? []) callback(event);
        return true;
    }
    click() { return this.dispatchEvent(new TestEvent("click")); }
    focus() { document.activeElement = this; }
    querySelectorAll() { return this.children; }
}

const ids = [
    "kwing-connection-panel", "kwing-disconnect-panel", "kwing-open-connection",
    "kwing-cancel-connection", "kwing-request-disconnect", "kwing-show-terminal-output",
    "kwing-cancel-connection-panel", "kwing-load-host-key", "kwing-keep-session",
    "kwing-confirm-disconnect", "kwing-submit-connection", "kwing-connection-status",
    "kwing-disconnect-session", "kwing-gateway-url", "kwing-gateway-token",
    "kwing-ssh-host", "kwing-ssh-port", "kwing-ssh-user", "kwing-ssh-fingerprint",
    "kwing-ssh-password", "kwing-terminal-transcript", "canvas",
    "kwing-modal-backdrop", "kwing-browser-controls",
];
const elements = Object.fromEntries(ids.map(id => [id, new Element(id)]));
elements["kwing-connection-panel"].children = [
    elements["kwing-gateway-url"], elements["kwing-gateway-token"], elements["kwing-ssh-host"],
    elements["kwing-ssh-port"], elements["kwing-ssh-user"], elements["kwing-ssh-fingerprint"],
    elements["kwing-load-host-key"], elements["kwing-ssh-password"],
    elements["kwing-cancel-connection-panel"], elements["kwing-submit-connection"],
];
elements["kwing-disconnect-panel"].children = [
    elements["kwing-keep-session"], elements["kwing-confirm-disconnect"],
];
const document = {
    activeElement: null,
    getElementById: id => elements[id] ?? null,
};
const windowListeners = new Map();
const window = {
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
const source = fs.readFileSync(path.join(__dirname, "../src/web_accessibility.rs"), "utf8");
const match = source.match(/#\[wasm_bindgen\(inline_js = r#"\n([\s\S]*?)\n"#\)\]/);
assert.ok(match, "inline browser bridge found");
const script = match[1].replace(/\bexport function /g, "function ");
const context = vm.createContext({ document, window, CustomEvent: TestEvent, Event: TestEvent, Array });
vm.runInContext(script, context);

const actions = new Map();
for (const action of ["open", "cancel", "submit", "field-update", "lookup-host-key", "disconnect-request", "keep", "confirm-disconnect"]) {
    window.addEventListener(`kwing-connection-${action}`, event => actions.set(action, event.detail));
}

context.installConnectionControls();
context.installConnectionControls();
assert.equal((elements["kwing-open-connection"].listeners.get("click") ?? []).length, 1);
elements["kwing-open-connection"].click();
assert.equal(actions.has("open"), true);

context.updateConnectionControls(true, false, false, false, "Ready", false, "SSH · user@host:22", "host", "22", "user", "SHA256:key", "https://gateway.example");
assert.equal(elements["kwing-connection-panel"].hidden, false);
assert.equal(elements["kwing-modal-backdrop"].hidden, false);
assert.equal(elements.canvas.inert, true);
assert.equal(document.activeElement, elements["kwing-ssh-host"]);
assert.equal(elements["kwing-ssh-fingerprint"].value, "SHA256:key");
elements["kwing-ssh-host"].value = "shell.example";
elements["kwing-ssh-port"].value = "2222";
elements["kwing-ssh-port"].dispatchEvent(new TestEvent("input", { target: elements["kwing-ssh-port"] }));
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("field-update"))), { field: "kwing-ssh-port", value: "2222" });
elements["kwing-ssh-user"].value = "keith";
elements["kwing-ssh-fingerprint"].value = "SHA256:trusted";
elements["kwing-gateway-token"].value = "temporary-token";
elements["kwing-ssh-password"].value = "temporary-password";
elements["kwing-connection-panel"].dispatchEvent(new TestEvent("submit"));
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("submit"))), {
    gatewayUrl: "https://gateway.example", gatewayToken: "temporary-token",
    host: "shell.example", port: "2222", username: "keith",
    fingerprint: "SHA256:trusted", password: "temporary-password",
});
assert.equal(elements["kwing-gateway-token"].value, "");
assert.equal(elements["kwing-ssh-password"].value, "");

elements["kwing-ssh-host"].value = "saved.example";
elements["kwing-ssh-port"].value = "2200";
elements["kwing-load-host-key"].click();
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("lookup-host-key"))), { host: "saved.example", port: "2200" });
context.setSavedHostKey("SHA256:stored", "Loaded saved host key.");
assert.equal(elements["kwing-ssh-fingerprint"].value, "SHA256:stored");
assert.equal(elements["kwing-connection-status"].textContent, "Loaded saved host key.");

const escape = new TestEvent("keydown", { key: "Escape" });
elements["kwing-connection-panel"].dispatchEvent(escape);
assert.equal(escape.defaultPrevented, true);
assert.equal(actions.has("cancel"), true);
const tab = new TestEvent("keydown", { key: "Tab" });
document.activeElement = elements["kwing-submit-connection"];
elements["kwing-connection-panel"].dispatchEvent(tab);
assert.equal(tab.defaultPrevented, true);
assert.equal(document.activeElement, elements["kwing-gateway-url"]);

context.updateConnectionControls(false, false, false, false, "Ready", false, "SSH · user@host:22", "host", "22", "user", "SHA256:key", "https://gateway.example");
assert.equal(elements["kwing-connection-panel"].hidden, true);
assert.equal(elements["kwing-modal-backdrop"].hidden, true);
assert.equal(elements.canvas.inert, false);
assert.equal(document.activeElement, elements.canvas);
elements["kwing-request-disconnect"].hidden = false;
elements["kwing-request-disconnect"].click();
assert.equal(actions.has("disconnect-request"), true);
context.updateConnectionControls(false, false, true, true, "Connected", false, "SSH · keith@shell.example:2222", "", "22", "", "", "");
assert.equal(elements["kwing-disconnect-panel"].hidden, false);
assert.equal(elements["kwing-disconnect-session"].textContent, "SSH · keith@shell.example:2222");
assert.equal(document.activeElement, elements["kwing-keep-session"]);
elements["kwing-keep-session"].click();
assert.equal(actions.has("keep"), true);
elements["kwing-confirm-disconnect"].click();
assert.equal(actions.has("confirm-disconnect"), true);

context.updateConnectionControls(false, true, false, false, "Connecting", false, "SSH · keith@shell.example:2222", "", "22", "", "", "");
assert.equal(elements["kwing-open-connection"].hidden, true);
assert.equal(elements["kwing-cancel-connection"].hidden, false);
elements["kwing-cancel-connection"].click();
assert.equal(actions.has("disconnect-request"), true);
elements["kwing-show-terminal-output"].click();
assert.equal(document.activeElement, elements["kwing-terminal-transcript"]);

console.log("browser connection accessibility tests passed");
