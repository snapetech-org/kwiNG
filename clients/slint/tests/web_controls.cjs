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
    stopPropagation() { this.propagationStopped = true; }
}

class Element {
    constructor(id) {
        this.id = id;
        this.listeners = new Map();
        this.dataset = {};
        this.parentElement = null;
        this.tagName = "BUTTON";
        this.hidden = true;
        this.disabled = false;
        this.value = "";
        this.textContent = "";
        this.children = [];
        this.checked = false;
        this.attributes = new Map();
        this.selectionStart = 0;
        this.selectionEnd = 0;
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
    select() { this.selectionStart = 0; this.selectionEnd = this.value.length; }
    closest(selector) { return selector === "label" ? this.label ?? null : null; }
    setAttribute(name, value) { this.attributes.set(name, value); }
    getAttribute(name) { return this.attributes.get(name) ?? null; }
    querySelectorAll(selector) { this.lastSelector = selector; return this.children; }
    get firstChild() { return this.children[0] ?? null; }
    removeChild(child) { this.children = this.children.filter(item => item !== child); }
    appendChild(child) { this.children.push(child); }
}

const ids = [
    "kwing-connection-panel", "kwing-disconnect-panel", "kwing-open-connection", "kwing-reconnect-ssh",
    "kwing-cancel-connection", "kwing-request-disconnect", "kwing-show-terminal-output",
    "kwing-cancel-connection-panel", "kwing-load-host-key", "kwing-keep-session",
    "kwing-confirm-disconnect", "kwing-submit-connection", "kwing-connection-status",
    "kwing-disconnect-session", "kwing-gateway-url", "kwing-gateway-token",
    "kwing-ssh-host", "kwing-ssh-port", "kwing-ssh-user", "kwing-ssh-fingerprint",
    "kwing-ssh-password", "kwing-ssh-keyboard-interactive", "kwing-ssh-private-session",
    "kwing-ssh-multiplexer-enabled", "kwing-ssh-multiplexer-provider",
    "kwing-ssh-multiplexer-session", "kwing-ssh-multiplexer-command", "kwing-ssh-multiplexer-status",
    "kwing-ssh-multiplexer-provider-label", "kwing-ssh-multiplexer-session-label",
    "kwing-toggle-private-session", "kwing-terminal-transcript", "canvas",
    "kwing-modal-backdrop", "kwing-browser-controls",
    "kwing-open-search", "kwing-terminal-search", "kwing-search-query",
    "kwing-search-previous", "kwing-search-next", "kwing-search-status", "kwing-search-close",
    "kwing-open-review",
    "kwing-history-older", "kwing-history-newer",
    "kwing-session-status",
    "kwing-zoom-out", "kwing-zoom-in",
    "kwing-open-terminal-input", "kwing-terminal-input-panel", "kwing-terminal-input",
    "kwing-close-terminal-input", "kwing-terminal-escape", "kwing-terminal-tab",
    "kwing-terminal-ctrl-c", "kwing-terminal-ctrl-d", "kwing-terminal-up",
    "kwing-terminal-down", "kwing-terminal-left", "kwing-terminal-right",
    "kwing-send-terminal-image", "kwing-terminal-image-file", "kwing-terminal-image-status",
    "kwing-connection-profile", "kwing-profile-name", "kwing-save-profile", "kwing-remove-profile",
    "kwing-profile-transfer-json", "kwing-replace-profiles", "kwing-export-profiles", "kwing-import-profiles",
    "kwing-copy-profiles",
    "kwing-terminal-review", "kwing-review-search", "kwing-review-text",
    "kwing-review-previous", "kwing-review-next", "kwing-review-select-all",
    "kwing-review-copy", "kwing-review-close",
    "kwing-command-draft-panel", "kwing-command-draft-search", "kwing-command-snippet-name",
    "kwing-command-draft-editor", "kwing-command-snippet-group", "kwing-command-snippet-tags",
    "kwing-command-snippet-save", "kwing-command-draft-review", "kwing-command-draft-close",
    "kwing-command-draft-paste", "kwing-command-draft-copy", "kwing-command-draft-preview",
    "kwing-command-draft-status", "kwing-command-snippet-list", "kwing-command-draft-raw",
    "kwing-command-draft-reveal-secret", "kwing-command-snippet-transfer-json",
    "kwing-command-snippet-replace-matching", "kwing-command-snippet-export",
    "kwing-command-snippet-copy-json", "kwing-command-snippet-review-import",
    "kwing-command-snippet-apply-import",
];
const elements = Object.fromEntries(ids.map(id => [id, new Element(id)]));
for (const id of ["kwing-terminal-input", "kwing-terminal-image-file", "kwing-search-query", "kwing-review-search", "kwing-review-text", "kwing-ssh-host", "kwing-ssh-port", "kwing-ssh-user", "kwing-ssh-fingerprint", "kwing-ssh-password", "kwing-ssh-keyboard-interactive", "kwing-ssh-private-session", "kwing-ssh-multiplexer-enabled", "kwing-ssh-multiplexer-provider", "kwing-ssh-multiplexer-session", "kwing-ssh-multiplexer-command", "kwing-gateway-url", "kwing-gateway-token", "kwing-profile-name", "kwing-profile-transfer-json", "kwing-command-draft-editor", "kwing-command-draft-preview", "kwing-command-snippet-transfer-json"]) {
    elements[id].tagName = id.endsWith("transfer-json") || id === "kwing-review-text" || id === "kwing-command-draft-editor" || id === "kwing-command-draft-preview" ? "TEXTAREA" : "INPUT";
}
for (const id of ["kwing-command-draft-raw", "kwing-command-draft-reveal-secret", "kwing-command-snippet-replace-matching"]) elements[id].type = "checkbox";
elements["kwing-connection-profile"].tagName = "SELECT";
elements["kwing-ssh-multiplexer-provider"].tagName = "SELECT";
elements["kwing-ssh-password"].label = new Element("kwing-ssh-password-label");
elements["kwing-ssh-password"].label.hidden = false;
elements["kwing-connection-panel"].children = [
    elements["kwing-connection-profile"], elements["kwing-profile-name"], elements["kwing-save-profile"],
    elements["kwing-remove-profile"], elements["kwing-profile-transfer-json"], elements["kwing-replace-profiles"],
    elements["kwing-export-profiles"], elements["kwing-import-profiles"], elements["kwing-gateway-url"],
    elements["kwing-gateway-token"], elements["kwing-ssh-host"], elements["kwing-ssh-port"],
    elements["kwing-ssh-user"], elements["kwing-ssh-fingerprint"], elements["kwing-load-host-key"],
    elements["kwing-ssh-keyboard-interactive"], elements["kwing-ssh-private-session"],
    elements["kwing-ssh-multiplexer-enabled"], elements["kwing-ssh-multiplexer-provider"],
    elements["kwing-ssh-multiplexer-session"], elements["kwing-ssh-multiplexer-command"],
    elements["kwing-ssh-multiplexer-status"], elements["kwing-ssh-multiplexer-provider-label"],
    elements["kwing-ssh-multiplexer-session-label"], elements["kwing-ssh-password"],
    elements["kwing-cancel-connection-panel"], elements["kwing-submit-connection"],
];
elements["kwing-disconnect-panel"].children = [
    elements["kwing-keep-session"], elements["kwing-confirm-disconnect"],
];
elements["kwing-terminal-review"].children = [
    elements["kwing-review-search"], elements["kwing-review-previous"], elements["kwing-review-next"],
    elements["kwing-review-text"], elements["kwing-review-select-all"], elements["kwing-review-copy"],
    elements["kwing-review-close"],
];
elements["kwing-command-draft-panel"].children = [
    elements["kwing-command-draft-search"], elements["kwing-command-snippet-transfer-json"],
    elements["kwing-command-snippet-replace-matching"], elements["kwing-command-snippet-export"],
    elements["kwing-command-snippet-copy-json"], elements["kwing-command-snippet-review-import"],
    elements["kwing-command-snippet-apply-import"], elements["kwing-command-draft-close"],
];
for (const [parentId, childIds] of [
    ["kwing-browser-controls", ["kwing-open-connection", "kwing-reconnect-ssh", "kwing-cancel-connection", "kwing-request-disconnect", "kwing-toggle-private-session", "kwing-open-terminal-input", "kwing-history-older", "kwing-history-newer", "kwing-zoom-out", "kwing-zoom-in", "kwing-show-terminal-output", "kwing-open-search", "kwing-open-review"]],
    ["kwing-terminal-input-panel", ["kwing-terminal-input", "kwing-terminal-escape", "kwing-terminal-tab", "kwing-terminal-ctrl-c", "kwing-terminal-ctrl-d", "kwing-terminal-up", "kwing-terminal-down", "kwing-terminal-left", "kwing-terminal-right", "kwing-send-terminal-image", "kwing-terminal-image-file", "kwing-terminal-image-status", "kwing-close-terminal-input"]],
    ["kwing-terminal-search", ["kwing-search-query", "kwing-search-previous", "kwing-search-next", "kwing-search-close"]],
    ["kwing-connection-panel", ["kwing-connection-profile", "kwing-profile-name", "kwing-save-profile", "kwing-remove-profile", "kwing-profile-transfer-json", "kwing-export-profiles", "kwing-copy-profiles", "kwing-import-profiles", "kwing-gateway-url", "kwing-gateway-token", "kwing-ssh-host", "kwing-ssh-port", "kwing-ssh-user", "kwing-ssh-fingerprint", "kwing-load-host-key", "kwing-ssh-keyboard-interactive", "kwing-ssh-private-session", "kwing-ssh-multiplexer-enabled", "kwing-ssh-multiplexer-provider", "kwing-ssh-multiplexer-session", "kwing-ssh-multiplexer-command", "kwing-ssh-multiplexer-status", "kwing-ssh-multiplexer-provider-label", "kwing-ssh-multiplexer-session-label", "kwing-ssh-password", "kwing-cancel-connection-panel", "kwing-submit-connection"]],
    ["kwing-disconnect-panel", ["kwing-keep-session", "kwing-confirm-disconnect"]],
    ["kwing-terminal-review", ["kwing-review-search", "kwing-review-previous", "kwing-review-next", "kwing-review-text", "kwing-review-select-all", "kwing-review-copy", "kwing-review-close"]],
]) {
    for (const id of childIds) elements[id].parentElement = elements[parentId];
}
const remoteFocusableIds = [
    "canvas", "kwing-terminal-transcript", "kwing-open-connection", "kwing-reconnect-ssh", "kwing-cancel-connection",
    "kwing-request-disconnect", "kwing-toggle-private-session", "kwing-open-terminal-input", "kwing-history-older", "kwing-history-newer",
    "kwing-zoom-out", "kwing-zoom-in", "kwing-show-terminal-output", "kwing-open-search", "kwing-open-review",
    "kwing-terminal-input", "kwing-terminal-escape", "kwing-terminal-tab", "kwing-terminal-ctrl-c",
    "kwing-terminal-ctrl-d", "kwing-terminal-up", "kwing-terminal-down", "kwing-terminal-left",
    "kwing-terminal-right", "kwing-send-terminal-image", "kwing-close-terminal-input", "kwing-search-query", "kwing-search-previous",
    "kwing-search-next", "kwing-search-close", "kwing-connection-profile", "kwing-profile-name",
    "kwing-save-profile", "kwing-remove-profile", "kwing-profile-transfer-json", "kwing-export-profiles",
    "kwing-copy-profiles", "kwing-import-profiles", "kwing-gateway-url", "kwing-gateway-token",
    "kwing-ssh-host", "kwing-ssh-port", "kwing-ssh-user", "kwing-ssh-fingerprint", "kwing-load-host-key",
    "kwing-ssh-password", "kwing-ssh-keyboard-interactive", "kwing-ssh-private-session",
    "kwing-ssh-multiplexer-enabled", "kwing-ssh-multiplexer-provider", "kwing-ssh-multiplexer-session",
    "kwing-cancel-connection-panel", "kwing-submit-connection", "kwing-keep-session",
    "kwing-confirm-disconnect", "kwing-review-search", "kwing-review-previous", "kwing-review-next",
    "kwing-review-text", "kwing-review-select-all", "kwing-review-copy", "kwing-review-close",
].map(id => elements[id]);
const document = {
    activeElement: null,
    getElementById: id => elements[id] ?? null,
    querySelectorAll: () => remoteFocusableIds,
    createElement: tag => new Element(tag),
    execCommand: command => command === "copy",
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
const html = fs.readFileSync(path.join(__dirname, "../web/index.html"), "utf8");
assert.match(html, /id="kwing-open-terminal-input"/);
assert.match(html, /id="kwing-terminal-input" type="password"/);
assert.match(html, /id="kwing-terminal-image-file" type="file" accept="image\/png,\.png"/);
assert.match(html, /id="kwing-send-terminal-image"/);
assert.match(source, /terminal-image/);
assert.match(html, /aria-label="Terminal keyboard input"/);
assert.match(html, /id="kwing-connection-profile"/);
assert.match(html, /id="kwing-reconnect-ssh"/);
assert.match(html, /id="kwing-save-profile"/);
assert.match(html, /id="kwing-export-profiles"/);
assert.match(html, /id="kwing-import-profiles"/);
assert.match(html, /id="kwing-copy-profiles"/);
assert.match(html, /id="kwing-profile-transfer-json"[^>]*maxlength="131072"/);
assert.match(html, /id="kwing-ssh-multiplexer-enabled"/);
assert.match(html, /id="kwing-ssh-multiplexer-provider"/);
assert.match(html, /id="kwing-ssh-multiplexer-session"[^>]*maxlength="128"/);
assert.match(html, /Passwords and gateway tokens are not stored/);
const match = source.match(/#\[wasm_bindgen\(inline_js = r#"\n([\s\S]*?)\n"#\)\]/);
assert.ok(match, "inline browser bridge found");
const script = match[1].replace(/\bexport function /g, "function ");
const context = vm.createContext({ document, window, CustomEvent: TestEvent, Event: TestEvent, Array, btoa: value => Buffer.from(value, "binary").toString("base64") });
vm.runInContext(script, context);

const rawUpdateConnectionControls = context.updateConnectionControls;
function updateConnectionControlsWithPrivacy(activeSessionPrivate, sshPrivateSession, ...legacyArgs) {
    const [panelVisible, connecting, sessionActive, disconnectReview, reviewVisible, status, portError,
        sessionTitle, host, port, username, fingerprint, gatewayUrl, searchVisible = false,
        searchQuery = "", searchStatus = "", profilesJson = "[]", selectedProfile = "",
        profileTransferJson = "", multiplexerEnabled = false, multiplexerProvider = "tmux",
        multiplexerSession = "", multiplexerCommand = "", reconnectAvailable = false] = legacyArgs;
    return rawUpdateConnectionControls(
        panelVisible, connecting, sessionActive, disconnectReview, reviewVisible, status, portError,
        sessionTitle, host, port, username, fingerprint, gatewayUrl, false, false, "", "", "", false,
        searchVisible, searchQuery, searchStatus, profilesJson, selectedProfile, profileTransferJson,
        activeSessionPrivate, sshPrivateSession, false, multiplexerEnabled,
        multiplexerProvider, multiplexerSession, multiplexerCommand, reconnectAvailable,
    );
}
context.updateConnectionControls = (...legacyArgs) => updateConnectionControlsWithPrivacy(false, false, ...legacyArgs);

const actions = new Map();
for (const action of ["open", "cancel", "submit", "field-update", "lookup-host-key", "disconnect-request", "session-private-toggle", "keep", "confirm-disconnect", "history-page", "review-open", "search-open", "search-close", "search-query", "search-next", "zoom", "terminal-text", "terminal-paste", "terminal-key", "terminal-key-repeat", "terminal-key-release", "profile-load", "profile-save", "profile-remove", "profile-export", "profile-transfer-update", "profile-import", "command-transfer-edit", "command-transfer-replace", "command-transfer-export", "command-transfer-review", "command-transfer-apply", "command-copy-status"]) {
    window.addEventListener(`kwing-connection-${action}`, event => actions.set(action, event.detail));
}

context.installConnectionControls();
context.installConnectionControls();
context.installCommandDraftControls();
context.installCommandDraftControls();
context.installConnectionActionEvents(event => {
    actions.set(event.type.slice("kwing-connection-".length), event.detail);
});
assert.equal((elements["kwing-open-connection"].listeners.get("click") ?? []).length, 1);
assert.equal((elements["kwing-reconnect-ssh"].listeners.get("click") ?? []).length, 1);
assert.equal((elements["kwing-toggle-private-session"].listeners.get("click") ?? []).length, 1);
assert.equal((elements["kwing-command-snippet-export"].listeners.get("click") ?? []).length, 1);
context.updateCommandDraftControls(false, false, false, "", "", "", "", "", "", "", false, false, false, false, "[]", "[]", -1, "", false, false);
assert.equal(elements["kwing-command-snippet-apply-import"].disabled, true);
const snippetJson = '{"version":1,"template_version":1,"snippets":[{"name":"Deploy","text":"deploy {{token:secret}}","group":"Release","tags":[]}]}';
elements["kwing-command-snippet-transfer-json"].value = snippetJson;
elements["kwing-command-snippet-transfer-json"].dispatchEvent(new TestEvent("input", { target: elements["kwing-command-snippet-transfer-json"] }));
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("command-transfer-edit"))), { json: snippetJson });
elements["kwing-command-snippet-replace-matching"].checked = true;
elements["kwing-command-snippet-replace-matching"].dispatchEvent(new TestEvent("change", { target: elements["kwing-command-snippet-replace-matching"] }));
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("command-transfer-replace"))), { replaceMatching: true });
elements["kwing-command-snippet-export"].click();
assert.equal(actions.has("command-transfer-export"), true);
elements["kwing-command-snippet-review-import"].click();
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("command-transfer-review"))), { json: snippetJson, replaceMatching: true });
context.updateCommandDraftControls(false, false, false, "", "", "", "", "", "", "", false, false, false, false, "[]", "[]", -1, snippetJson, true, true);
assert.equal(elements["kwing-command-snippet-replace-matching"].checked, true);
assert.equal(elements["kwing-command-snippet-apply-import"].disabled, false);
elements["kwing-command-snippet-apply-import"].click();
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("command-transfer-apply"))), { json: snippetJson, replaceMatching: true });
elements["kwing-open-connection"].click();
assert.equal(actions.has("open"), true);
elements["kwing-reconnect-ssh"].click();
assert.equal(actions.has("reconnect-ssh"), true);

context.updateConnectionControls(true, false, false, false, false, "Ready", false, "SSH · user@host:22", "host", "22", "user", "SHA256:key", "https://gateway.example", false, "", "");
assert.equal(elements["kwing-connection-panel"].hidden, false);
assert.equal(elements["kwing-modal-backdrop"].hidden, false);
assert.equal(elements.canvas.inert, true);
assert.equal(document.activeElement, elements["kwing-ssh-host"]);
assert.equal(elements["kwing-ssh-fingerprint"].value, "SHA256:key");
updateConnectionControlsWithPrivacy(false, true, true, false, false, false, false, "Ready", false, "SSH · user@host:22", "host", "22", "user", "SHA256:key", "https://gateway.example", false, "", "");
assert.equal(elements["kwing-ssh-private-session"].checked, true);
assert.equal(elements["kwing-save-profile"].disabled, true);
const savedProfiles = JSON.stringify([{ name: "production" }]);
const profileJson = '{"version":1,"profiles":[]}';
context.updateConnectionControls(true, false, false, false, false, "Ready", false, "SSH · user@host:22", "host", "22", "user", "SHA256:key", "https://gateway.example", false, "", "", savedProfiles, "", profileJson);
assert.deepEqual(elements["kwing-connection-profile"].children.map(option => option.value), ["", "production"]);
assert.equal(elements["kwing-profile-transfer-json"].value, profileJson);
elements["kwing-connection-profile"].value = "production";
elements["kwing-connection-profile"].dispatchEvent(new TestEvent("change"));
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("profile-load"))), { name: "production" });
context.updateConnectionControls(true, false, false, false, false, "Ready", false, "SSH · user@host:22", "prod.example", "2200", "deploy", "SHA256:key", "https://gateway.example", false, "", "", savedProfiles, "production");
assert.equal(elements["kwing-ssh-host"].value, "prod.example");
assert.equal(elements["kwing-profile-name"].value, "production");
elements["kwing-ssh-host"].value = "shell.example";
elements["kwing-ssh-port"].value = "2222";
elements["kwing-ssh-port"].dispatchEvent(new TestEvent("input", { target: elements["kwing-ssh-port"] }));
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("field-update"))), { field: "kwing-ssh-port", value: "2222" });
elements["kwing-ssh-user"].value = "keith";
elements["kwing-ssh-fingerprint"].value = "SHA256:trusted";
elements["kwing-profile-name"].value = "production";
elements["kwing-save-profile"].click();
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("profile-save"))), {
    name: "production", host: "shell.example", port: "2222", username: "keith",
    fingerprint: "SHA256:trusted", gatewayUrl: "https://gateway.example",
});
elements["kwing-remove-profile"].click();
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("profile-remove"))), { name: "production" });
elements["kwing-profile-transfer-json"].value = profileJson;
elements["kwing-profile-transfer-json"].dispatchEvent(new TestEvent("input"));
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("profile-transfer-update"))), { json: profileJson });
const manuallyEditedProfileJson = '{"version":1,"profiles":[{"name":"work"}]}';
elements["kwing-profile-transfer-json"].value = manuallyEditedProfileJson;
elements["kwing-profile-transfer-json"].dispatchEvent(new TestEvent("input"));
context.updateConnectionControls(true, false, false, false, false, "Ready", false, "SSH · user@host:22", "host", "22", "user", "SHA256:key", "https://gateway.example", false, "", "", savedProfiles, "production", manuallyEditedProfileJson);
assert.equal(elements["kwing-profile-transfer-json"].value, manuallyEditedProfileJson);
elements["kwing-replace-profiles"].checked = true;
elements["kwing-import-profiles"].click();
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("profile-import"))), { json: manuallyEditedProfileJson, replace: true });
elements["kwing-export-profiles"].click();
assert.equal(actions.has("profile-export"), true);
elements["kwing-copy-profiles"].click();
assert.equal(elements["kwing-connection-status"].textContent, "Connection profile JSON copied.");
elements["kwing-gateway-token"].value = "temporary-token";
elements["kwing-ssh-password"].value = "temporary-password";
elements["kwing-ssh-private-session"].checked = true;
elements["kwing-ssh-private-session"].dispatchEvent(new TestEvent("change", { target: elements["kwing-ssh-private-session"] }));
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("field-update"))), {
    field: "kwing-ssh-private-session",
    value: "true",
});
updateConnectionControlsWithPrivacy(false, true, true, false, false, false, false, "Ready", false, "SSH · user@host:22", "host", "22", "user", "SHA256:key", "https://gateway.example", false, "", "", savedProfiles, "production", manuallyEditedProfileJson);
assert.equal(elements["kwing-save-profile"].disabled, true);
elements["kwing-connection-panel"].dispatchEvent(new TestEvent("submit"));
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("submit"))), {
    gatewayUrl: "https://gateway.example", gatewayToken: "temporary-token",
    host: "shell.example", port: "2222", username: "keith",
    fingerprint: "SHA256:trusted", password: "temporary-password",
    keyboardInteractive: "false", privateSession: "true", multiplexerCommand: "",
});
assert.equal(elements["kwing-gateway-token"].value, "");
assert.equal(elements["kwing-ssh-password"].value, "");

elements["kwing-ssh-multiplexer-enabled"].checked = true;
elements["kwing-ssh-multiplexer-enabled"].dispatchEvent(new TestEvent("change", {
    target: elements["kwing-ssh-multiplexer-enabled"],
}));
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("field-update"))), {
    field: "kwing-ssh-multiplexer-enabled", value: "true",
});
elements["kwing-ssh-multiplexer-provider"].value = "zellij";
elements["kwing-ssh-multiplexer-provider"].dispatchEvent(new TestEvent("change", {
    target: elements["kwing-ssh-multiplexer-provider"],
}));
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("field-update"))), {
    field: "kwing-ssh-multiplexer-provider", value: "zellij",
});
elements["kwing-ssh-multiplexer-session"].value = "release-1";
elements["kwing-ssh-multiplexer-session"].dispatchEvent(new TestEvent("input", {
    target: elements["kwing-ssh-multiplexer-session"],
}));
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("field-update"))), {
    field: "kwing-ssh-multiplexer-session", value: "release-1",
});
updateConnectionControlsWithPrivacy(
    false, false, true, false, false, false, false, "Ready", false, "SSH · user@host:22",
    "host", "22", "user", "SHA256:key", "https://gateway.example", false, "", "", "[]", "", "",
    true, "zellij", "release-1", "zellij attach release-1",
);
assert.equal(elements["kwing-ssh-private-session"].checked, true);
assert.equal(elements["kwing-ssh-private-session"].disabled, true);
assert.equal(elements["kwing-ssh-multiplexer-provider-label"].hidden, false);
assert.equal(elements["kwing-ssh-multiplexer-session-label"].hidden, false);
assert.equal(elements["kwing-ssh-multiplexer-command"].value, "zellij attach release-1");
assert.match(elements["kwing-ssh-multiplexer-status"].textContent, /send this command once/);
elements["kwing-gateway-token"].value = "temporary-token";
elements["kwing-ssh-password"].value = "temporary-password";
elements["kwing-connection-panel"].dispatchEvent(new TestEvent("submit"));
assert.equal(JSON.parse(JSON.stringify(actions.get("submit"))).multiplexerCommand, "zellij attach release-1");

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
assert.equal(document.activeElement, elements["kwing-connection-profile"]);
assert.match(elements["kwing-connection-panel"].lastSelector, /select/);
assert.match(elements["kwing-connection-panel"].lastSelector, /textarea/);

context.updateConnectionControls(false, false, false, false, false, "Ready", false, "SSH · user@host:22", "host", "22", "user", "SHA256:key", "https://gateway.example", false, "", "");
assert.equal(elements["kwing-connection-panel"].hidden, true);
assert.equal(elements["kwing-modal-backdrop"].hidden, true);
assert.equal(elements.canvas.inert, false);
assert.equal(document.activeElement, elements.canvas);
elements["kwing-request-disconnect"].hidden = false;
elements["kwing-request-disconnect"].click();
assert.equal(actions.has("disconnect-request"), true);
context.updateConnectionControls(false, false, true, true, false, "Connected", false, "SSH · keith@shell.example:2222", "", "22", "", "", "", false, "", "");
assert.equal(elements["kwing-disconnect-panel"].hidden, false);
assert.equal(elements["kwing-disconnect-session"].textContent, "SSH · keith@shell.example:2222");
assert.equal(elements["kwing-session-status"].textContent, "Connected: SSH · keith@shell.example:2222");
assert.equal(elements["kwing-reconnect-ssh"].hidden, true);
assert.equal(document.activeElement, elements["kwing-keep-session"]);
elements["kwing-keep-session"].click();
assert.equal(actions.has("keep"), true);
elements["kwing-confirm-disconnect"].click();
assert.equal(actions.has("confirm-disconnect"), true);

rawUpdateConnectionControls(false, false, false, false, false, "Disconnected", false, "SSH · keith@shell.example:2222", "shell.example", "2222", "keith", "SHA256:key", "https://gateway.example", false, false, "", "", "", false, false, "", "", "[]", "", "", true, true, false, false, "tmux", "", "", true, "7");
assert.equal(elements["kwing-reconnect-ssh"].hidden, false);
assert.equal(elements["kwing-terminal-input-panel"].dataset.sessionId, "7");

context.updateConnectionControls(false, true, false, false, false, "Connecting", false, "SSH · keith@shell.example:2222", "", "22", "", "", "", false, "", "");
assert.equal(elements["kwing-open-connection"].hidden, true);
assert.equal(elements["kwing-cancel-connection"].hidden, false);
assert.equal(elements["kwing-session-status"].textContent, "Connecting through secure gateway…");
elements["kwing-cancel-connection"].click();
assert.equal(actions.has("disconnect-request"), true);
elements["kwing-show-terminal-output"].click();
assert.equal(document.activeElement, elements["kwing-terminal-transcript"]);
context.updateConnectionControls(false, false, true, false, false, "Connected", false, "SSH · keith@shell.example:2222", "shell.example", "2222", "keith", "SHA256:key", "https://gateway.example", false, "", "");
assert.equal(elements["kwing-open-terminal-input"].hidden, false);
assert.equal(elements["kwing-terminal-input-panel"].hidden, true);
updateConnectionControlsWithPrivacy(true, false, false, false, true, false, false, "Connected", false, "SSH · keith@shell.example:2222", "shell.example", "2222", "keith", "SHA256:key", "https://gateway.example", false, "", "");
assert.equal(elements["kwing-toggle-private-session"].hidden, false);
assert.equal(elements["kwing-toggle-private-session"].textContent, "Private session");
assert.equal(elements["kwing-toggle-private-session"].getAttribute("aria-pressed"), "true");
assert.match(elements["kwing-session-status"].textContent, /Private session; session-specific details are not saved/);
assert.equal(elements["kwing-save-profile"].disabled, true);
elements["kwing-toggle-private-session"].click();
assert.equal(actions.has("session-private-toggle"), true);
elements["kwing-open-terminal-input"].click();
assert.equal(elements["kwing-terminal-input-panel"].hidden, false);
assert.equal(document.activeElement, elements["kwing-terminal-input"]);
elements["kwing-terminal-input"].value = "ls -la";
elements["kwing-terminal-input"].dispatchEvent(new TestEvent("input", { target: elements["kwing-terminal-input"] }));
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("terminal-text"))), { text: "ls -la" });
assert.equal(elements["kwing-terminal-input"].value, "");
elements["kwing-terminal-input"].dispatchEvent(new TestEvent("compositionstart"));
elements["kwing-terminal-input"].value = "水";
elements["kwing-terminal-input"].dispatchEvent(new TestEvent("input", { target: elements["kwing-terminal-input"], isComposing: true }));
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("terminal-text"))), { text: "ls -la" });
elements["kwing-terminal-input"].dispatchEvent(new TestEvent("compositionend", { data: "水" }));
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("terminal-text"))), { text: "水" });
const terminalPaste = new TestEvent("paste", {
    clipboardData: { getData: type => type === "text/plain" ? "pwd\nwhoami" : "" },
});
elements["kwing-terminal-input"].dispatchEvent(terminalPaste);
assert.equal(terminalPaste.defaultPrevented, true);
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("terminal-paste"))), { text: "pwd\nwhoami" });
assert.equal(elements["kwing-terminal-input"].value, "");
const mobileArrow = new TestEvent("keydown", { key: "ArrowUp", ctrlKey: false, altKey: false, shiftKey: false });
elements["kwing-terminal-input"].dispatchEvent(mobileArrow);
assert.equal(mobileArrow.defaultPrevented, true);
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("terminal-key"))), { text: "", name: "up", control: false, alt: false, shift: false });
const mobileArrowRepeat = new TestEvent("keydown", { key: "ArrowUp", ctrlKey: false, altKey: false, shiftKey: false, repeat: true });
elements["kwing-terminal-input"].dispatchEvent(mobileArrowRepeat);
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("terminal-key-repeat"))), { text: "", name: "up", control: false, alt: false, shift: false });
const mobileArrowRelease = new TestEvent("keyup", { key: "ArrowUp" });
elements["kwing-terminal-input"].dispatchEvent(mobileArrowRelease);
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("terminal-key-release"))), { text: "", name: "up", control: false, alt: false, shift: false });
const mobileArrowHeld = new TestEvent("keydown", { key: "ArrowLeft", ctrlKey: false, altKey: false, shiftKey: false });
elements["kwing-terminal-input"].dispatchEvent(mobileArrowHeld);
elements["kwing-terminal-input"].dispatchEvent(new TestEvent("blur"));
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("terminal-key-release"))), { text: "", name: "left", control: false, alt: false, shift: false });
elements["kwing-terminal-ctrl-c"].click();
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("terminal-key"))), { text: "c", name: "", control: true, alt: false, shift: false });
assert.deepEqual(JSON.parse(JSON.stringify(actions.get("terminal-key-release"))), { text: "c", name: "", control: true, alt: false, shift: false });
const inputTab = new TestEvent("keydown", { key: "Tab", ctrlKey: false, altKey: false, shiftKey: false });
elements["kwing-terminal-input"].dispatchEvent(inputTab);
assert.equal(inputTab.defaultPrevented, false);
elements["kwing-close-terminal-input"].click();
assert.equal(elements["kwing-terminal-input-panel"].hidden, true);
assert.equal(document.activeElement, elements.canvas);
elements["kwing-history-older"].click();
assert.equal(actions.get("history-page").direction, 1);
assert.equal(document.activeElement, elements["kwing-terminal-transcript"]);
elements["kwing-history-newer"].click();
assert.equal(actions.get("history-page").direction, -1);
elements["kwing-zoom-out"].click();
assert.equal(actions.get("zoom").step, -1);
elements["kwing-zoom-in"].click();
assert.equal(actions.get("zoom").step, 1);
elements["kwing-open-review"].click();
assert.equal(actions.has("review-open"), true);

elements["kwing-open-search"].click();
assert.equal(actions.has("search-open"), true);
context.updateConnectionControls(false, false, false, false, false, "Ready", false, "No session", "", "22", "", "", "", true, "", "");
assert.equal(elements["kwing-terminal-search"].hidden, false);
assert.equal(document.activeElement, elements["kwing-search-query"]);
elements["kwing-search-query"].value = "needle";
elements["kwing-search-query"].dispatchEvent(new TestEvent("input"));
assert.equal(actions.get("search-query").query, "needle");
elements["kwing-terminal-search"].dispatchEvent(new TestEvent("submit"));
assert.equal(actions.get("search-next").backwards, false);
elements["kwing-search-previous"].click();
assert.equal(actions.get("search-next").backwards, true);
context.updateConnectionControls(false, false, false, false, false, "Ready", false, "No session", "", "22", "", "", "", true, "needle", "Match 1 of 2");
assert.equal(elements["kwing-search-status"].textContent, "Match 1 of 2");
const searchEscape = new TestEvent("keydown", { key: "Escape" });
elements["kwing-terminal-search"].dispatchEvent(searchEscape);
assert.equal(searchEscape.defaultPrevented, true);
assert.equal(actions.has("search-close"), true);
context.updateConnectionControls(false, false, false, false, true, "Ready", false, "No session", "", "22", "", "", "", true, "needle", "Match 1 of 2");
assert.equal(elements["kwing-modal-backdrop"].hidden, false);
assert.equal(elements["kwing-browser-controls"].inert, true);
context.updateConnectionControls(false, false, false, false, false, "Ready", false, "No session", "", "22", "", "", "", false, "", "");
assert.equal(elements["kwing-terminal-search"].hidden, true);
context.updateConnectionControls(false, false, true, false, false, "Connected", false, "SSH · user@host:22", "host", "22", "user", "SHA256:key", "https://gateway.example", false, "", "");
elements["kwing-open-terminal-input"].click();
elements["kwing-terminal-input"].value = "clear on disconnect";
context.updateConnectionControls(false, false, false, false, false, "Ready", false, "No session", "", "22", "", "", "", false, "", "");
assert.equal(elements["kwing-terminal-input-panel"].hidden, true);
assert.equal(elements["kwing-terminal-input"].value, "");
assert.equal(elements["kwing-open-terminal-input"].hidden, true);

elements["kwing-browser-controls"].hidden = false;
elements.canvas.hidden = false;
elements["kwing-terminal-transcript"].hidden = false;
for (const id of ["kwing-history-older", "kwing-history-newer", "kwing-zoom-out", "kwing-zoom-in", "kwing-show-terminal-output", "kwing-open-search", "kwing-open-review"]) {
    elements[id].hidden = false;
}
context.navigator = { userAgent: "Mozilla/5.0 (SMART-TV; Tizen 8.0)" };
context.location = { search: "" };
context.installRemoteNavigation();
assert.equal(document.activeElement, elements["kwing-open-connection"]);
const remoteRight = new TestEvent("keydown", { key: "ArrowRight", target: document.activeElement });
window.dispatchEvent(remoteRight);
assert.equal(remoteRight.defaultPrevented, true);
assert.equal(remoteRight.propagationStopped, true);
assert.equal(document.activeElement, elements["kwing-history-older"]);
const remoteLeft = new TestEvent("keydown", { key: "ArrowLeft", target: document.activeElement });
window.dispatchEvent(remoteLeft);
assert.equal(document.activeElement, elements["kwing-open-connection"]);
const remoteBackWithoutPanel = new TestEvent("keydown", { key: "Back", keyCode: 10009 });
window.dispatchEvent(remoteBackWithoutPanel);
assert.equal(remoteBackWithoutPanel.defaultPrevented, false);

context.updateConnectionControls(true, false, false, false, false, "Ready", false, "No session", "", "22", "", "", "", false, "", "");
const remoteBackFromConnection = new TestEvent("keydown", { key: "Back", keyCode: 10009, target: elements["kwing-ssh-host"] });
window.dispatchEvent(remoteBackFromConnection);
assert.equal(remoteBackFromConnection.defaultPrevented, true);
assert.equal(actions.has("cancel"), true);

context.updateConnectionControls(false, false, false, false, false, "Ready", false, "No session", "", "22", "", "", "", false, "", "");
context.updateConnectionControls(false, false, true, false, false, "Connected", false, "SSH · user@host:22", "host", "22", "user", "SHA256:key", "https://gateway.example", false, "", "");
elements["kwing-open-terminal-input"].click();
const remoteArrowInTerminal = new TestEvent("keydown", { key: "ArrowUp", target: elements["kwing-terminal-input"] });
window.dispatchEvent(remoteArrowInTerminal);
assert.equal(remoteArrowInTerminal.defaultPrevented, false);
const remoteBackFromTerminal = new TestEvent("keydown", { key: "Back", keyCode: 10009, target: elements["kwing-terminal-input"] });
window.dispatchEvent(remoteBackFromTerminal);
assert.equal(remoteBackFromTerminal.defaultPrevented, true);
assert.equal(elements["kwing-terminal-input-panel"].hidden, true);
assert.equal(document.activeElement, elements["kwing-open-terminal-input"]);

elements["kwing-terminal-review"].hidden = false;
for (const id of ["kwing-review-search", "kwing-review-previous", "kwing-review-next", "kwing-review-text", "kwing-review-select-all", "kwing-review-copy", "kwing-review-close"]) {
    elements[id].hidden = false;
}
window.addEventListener("kwing-review-close", () => { elements["kwing-terminal-review"].hidden = true; });
elements["kwing-review-text"].focus();
const remoteDownInReview = new TestEvent("keydown", { key: "ArrowDown", target: elements["kwing-review-text"] });
window.dispatchEvent(remoteDownInReview);
assert.equal(remoteDownInReview.defaultPrevented, true);
assert.equal(document.activeElement, elements["kwing-review-select-all"]);
const remoteBackFromReview = new TestEvent("keydown", { key: "Back", keyCode: 461, target: document.activeElement });
window.dispatchEvent(remoteBackFromReview);
assert.equal(remoteBackFromReview.defaultPrevented, true);
assert.equal(elements["kwing-terminal-review"].hidden, true);

async function verifyTerminalImagePicker() {
    context.updateConnectionControls(false, false, true, false, false, "Connected", false, "SSH · user@host:22", "host", "22", "user", "SHA256:key", "https://gateway.example", false, "", "");
    elements["kwing-terminal-input-panel"].dataset.sessionId = "7";
    elements["kwing-open-terminal-input"].click();
    elements["kwing-send-terminal-image"].click();
    elements["kwing-terminal-image-file"].files = [{
        size: 3,
        async arrayBuffer() {
            elements["kwing-terminal-input-panel"].dataset.sessionId = "8";
            return new Uint8Array([1, 2, 3]).buffer;
        },
    }];
    await elements["kwing-terminal-image-file"].listeners.get("change")[0]();
    const image = actions.get("terminal-image");
    assert.equal(image.sessionId, "7", "image pick remains bound to the tab that opened the picker");
    assert.equal(Buffer.from(image.base64, "base64").toString("binary"), "\x01\x02\x03");
    assert.equal(elements["kwing-terminal-image-file"].value, "", "selected file reference is cleared immediately");
    elements["kwing-close-terminal-input"].click();
    assert.equal(elements["kwing-terminal-image-status"].textContent, "");
}

verifyTerminalImagePicker().then(() => {
    console.log("browser session, search, and Kitty image picker tests passed");
}).catch(error => {
    console.error(error);
    process.exitCode = 1;
});
