// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
// Install matching slint-ui and slint-ui-dev 1.19.1 packages on NODE_PATH.
// Select the development binary for its headless backend.
process.env.SLINT_BACKEND ??= "headless";
process.env.SLINT_LIVE_PREVIEW ??= "";
const assert = require("node:assert/strict");
const path = require("node:path");
const slint = require("slint-ui");
slint.private_api.initTesting();
const ui = slint.loadFile(path.resolve(__dirname, "../ui/app.slint"));
const window = new ui.MainWindow();
const events = [];
const releaseEvents = [];
const mouseEvents = [];
const selectedWorkspaceTabIds = [];
let mouseReporting = false;
window.ssh_supported = true;
window.send_text = text => events.push(["literal", text]);
window.request_terminal_paste = text => window.send_text(text);
window.send_key = (...args) => events.push(args);
window.send_key_release = (...args) => releaseEvents.push(args);
window.send_mouse = (...args) => {
    mouseEvents.push(args);
    return mouseReporting;
};
window.disconnect_session = () => events.push("disconnect");

// Use the same key constants as the client, including non-printable keys.
const keyModule = slint.loadSource(`export component TestKeys inherits Window {
    out property <string> ctrl: Key.Control;
    out property <string> meta: Key.Meta;
    out property <string> alt: Key.Alt;
    out property <string> shift: Key.Shift;
    out property <string> left: Key.LeftArrow;
    out property <string> page: Key.PageUp;
    out property <string> page_down: Key.PageDown;
    out property <string> f3: Key.F3;
    out property <string> tab: Key.Tab;
}`, "test-keys.slint");
const keys = new keyModule.TestKeys();
const workspaceActionIds = [];
window.run_workspace_action = id => workspaceActionIds.push(id);
window.select_workspace_tab = id => selectedWorkspaceTabIds.push(id);

function chord(modifiers, text) {
    for (const modifier of modifiers)
        window.window.dispatchEvent({ type: "key-pressed", text: modifier });
    key(text);
    for (const modifier of modifiers.slice().reverse())
        window.window.dispatchEvent({ type: "key-released", text: modifier });
}

function click(x, y) {
    for (const type of ["pointer-moved", "pointer-pressed", "pointer-released"]) {
        window.window.dispatchEvent({ type, position: { x, y }, button: "left" });
    }
}
function key(text) {
    for (const type of ["key-pressed", "key-released"]) {
        window.window.dispatchEvent({ type, text });
    }
}

function wheel(deltaY) {
    window.window.dispatchEvent({ type: "pointer-scrolled", position: {x: 450, y: 270}, deltaX: 0, deltaY });
}

window.show();
try {
    click(450, 270);
    assert.equal(window.input_ready, false);
    key("a");
    assert.deepEqual(events, []);
    window.session_active = true;
    assert.equal(window.input_ready, true);
    window.open_terminal_text_input();
    assert.equal(window.terminal_text_input_visible, true);
    key("界");
    assert.deepEqual(events.splice(0), [["literal", "界"]]);
    key("@");
    assert.deepEqual(events.splice(0), [["literal", "@"]]);
    window.close_terminal_text_input();
    assert.equal(window.terminal_text_input_visible, false);
    key("a");
    assert.deepEqual(events, [["a", "", false, false, false]]);
    events.length = 0;
    releaseEvents.length = 0;
    window.window.dispatchEvent({ type: "key-released", text: "a" });
    assert.deepEqual(releaseEvents.splice(0), [["a", "", false, false, false]]);
    for (const [type, x] of [["pointer-pressed", 440], ["pointer-moved", 520], ["pointer-released", 520]]) {
        window.window.dispatchEvent({ type, position: { x, y: 260 }, button: "left" });
    }
    assert.equal(window.review_visible, true);
    assert.ok(window.end_column > window.start_column);
    window.review_pending = false;
    window.review_text = "ab界cdef";
    window.mark_range(2, 8);
    key("x");
    chord([keys.ctrl], "c");
    assert.deepEqual(events, []);
    key("\u001b");
    assert.equal(window.review_visible, false);
    assert.equal(window.review_text, "");
    mouseReporting = true;
    mouseEvents.length = 0;
    window.window.dispatchEvent({ type: "pointer-moved", position: { x: 420, y: 260 }, button: "left" });
    for (const [type, x] of [["pointer-pressed", 440], ["pointer-moved", 520], ["pointer-released", 520]]) {
        window.window.dispatchEvent({ type, position: { x, y: 260 }, button: "left" });
    }
    assert.equal(window.review_visible, false);
    assert.deepEqual(mouseEvents.slice(0, 4).map(event => event[6]), [2, 0, 2, 1]);
    assert.equal(mouseEvents[0][7], 0);
    window.history_lines = 100;
    wheel(90);
    assert.equal(window.history_offset, 0);
    assert.ok(mouseEvents.some(event => event[6] === 4));
    mouseReporting = false;
    mouseEvents.length = 0;
    wheel(90);
    assert.ok(window.history_offset > 0 && window.history_offset < 100);
    wheel(9000);
    assert.equal(window.history_offset, 100);
    wheel(-9000);
    assert.equal(window.history_offset, 0);
    window.alternate_screen = true;
    wheel(90);
    assert.equal(window.history_offset, 0);
    window.alternate_screen = false;
    for (const letter of "abcdefghijklmnopqrstuvwxyz") {
        chord([keys.ctrl], letter);
        assert.deepEqual(events.splice(0), [[letter, "", true, false, false]]);
    }
    chord([keys.alt], "c");
    chord([keys.ctrl, keys.alt], "c");
    chord([keys.ctrl], keys.tab);
    chord([keys.shift], keys.left);
    chord([keys.shift], keys.page);
    chord([], keys.f3);
    chord([keys.ctrl], "0");
    assert.deepEqual(events.splice(0), [
        ["c", "", false, true, false],
        ["c", "", true, true, false],
        [keys.tab, "tab", true, false, false],
        [keys.left, "left", false, false, true],
        [keys.page, "page-up", false, false, true],
        [keys.f3, "f3", false, false, false],
        ["0", "", true, false, false],
    ]);

    window.macos = true;
    chord([keys.meta], "c");
    chord([keys.ctrl], "c");
    assert.deepEqual(events.splice(0), [["c", "", true, false, false]]);
    chord([keys.meta], "v");
    assert.deepEqual(events.splice(0), [["literal", "界cde"]]);
    window.macos = false;
    chord([keys.ctrl, keys.shift], "v");
    assert.deepEqual(events.splice(0), [["literal", "界cde"]]);
    window.workspace_actions = [{
        id: "terminal.find",
        label: "Find in scrollback",
        description: "Search the current terminal history.",
        shortcut: "",
        enabled: true,
        unavailable_reason: "",
    }];
    window.app_shortcuts = true;
    chord([keys.ctrl, keys.shift], "p");
    assert.equal(window.action_palette_visible, true);
    assert.equal(window.input_ready, false);
    key("\u001b");
    assert.equal(window.action_palette_visible, false);
    assert.equal(window.input_ready, true);
    let pasteCanceled = 0;
    window.cancel_terminal_paste = () => pasteCanceled++;
    window.terminal_paste_text = "printf\\n\\u{1b}";
    window.terminal_paste_review_visible = true;
    assert.equal(window.input_ready, false);
    key("\u001b");
    assert.equal(window.terminal_paste_review_visible, false);
    assert.equal(window.terminal_paste_text, "");
    assert.equal(pasteCanceled, 1);
    assert.equal(window.input_ready, true);
    window.workspace_tabs_supported = true;
    window.workspace_can_move_left = true;
    window.workspace_can_move_right = true;
    window.workspace_tabs = [
        { id: 101, title: "one", active: true, connected: true },
        { id: 202, title: "two", active: false, connected: true },
        { id: 303, title: "three", active: false, connected: false },
    ];
    chord([keys.ctrl, keys.shift], keys.page);
    assert.deepEqual(events.splice(0), [[keys.page, "page-up", true, false, true]]);
    chord([keys.ctrl], keys.page);
    chord([keys.ctrl], keys.page_down);
    chord([keys.ctrl, keys.shift], "t");
    chord([keys.ctrl, keys.shift], "w");
    assert.deepEqual(workspaceActionIds.splice(0), [
        "workspace.tab.select-previous",
        "workspace.tab.select-next",
        "workspace.tab.new",
        "workspace.tab.close",
    ]);
    assert.deepEqual(events.splice(0), []);
    events.length = 0;
    releaseEvents.length = 0;
    chord([keys.ctrl], "1");
    chord([keys.ctrl], "3");
    chord([keys.ctrl], "4");
    assert.deepEqual(selectedWorkspaceTabIds.splice(0), [101, 303]);
    assert.deepEqual(events.splice(0), [["4", "", true, false, false]]);
    assert.deepEqual(releaseEvents.splice(0), [["4", "", true, false, false]]);
    window.macos = true;
    chord([keys.meta], keys.page_down);
    chord([keys.meta], "t");
    chord([keys.meta], "w");
    chord([keys.meta], "2");
    assert.deepEqual(workspaceActionIds.splice(0), [
        "workspace.tab.select-next",
        "workspace.tab.new",
        "workspace.tab.close",
    ]);
    assert.deepEqual(selectedWorkspaceTabIds.splice(0), [202]);
    assert.deepEqual(events.splice(0), []);
    window.macos = false;
    window.workspace_can_move_left = false;
    chord([keys.ctrl], keys.page);
    assert.deepEqual(events.splice(0), [[keys.page, "page-up", true, false, false]]);
    window.workspace_tabs_supported = false;
    window.workspace_can_move_right = false;
    window.local_multiplexer_supported = true;
    window.multiplexer_attach_command = (provider, name) => name
        ? `${provider === "tmux" ? "tmux attach-session -t" : provider} ${name}` : "";
    window.attach_local_multiplexer = (...args) => events.push(["attach-multiplexer", ...args]);
    window.review_local_multiplexer();
    assert.equal(window.input_ready, false);
    key("\u001b");
    assert.equal(window.input_ready, true);
    window.local_multiplexer_supported = false;
    window.review_local_multiplexer();
    assert.equal(window.input_ready, true);
    window.ssh_multiplexer_enabled = true;
    window.ssh_multiplexer_provider_value = "tmux";
    window.ssh_multiplexer_session_name = "release-42";
    assert.equal(window.ssh_multiplexer_command, "tmux attach-session -t release-42");
    window.ssh_multiplexer_enabled = false;
    window.ssh_private_session = false;
    click(927, 24);
    wheel(90);
    assert.equal(window.history_offset, 0);
    key("x");
    assert.equal(window.ssh_host, "x");
    window.ssh_password = "test";
    window.gateway_token = "test";
    window.port_error = true;
    key("3");
    assert.equal(window.port_error, false);
    assert.ok(window.ssh_port.includes("3"));
    assert.equal(window.ssh_host, "x");
    assert.equal(window.ssh_password, "test");
    assert.equal(window.gateway_token, "test");
    click(1045, 24);
    key("\u001b");
    assert.equal(window.connection_panel_visible, false);
    assert.equal(window.ssh_password, "");
    assert.equal(window.gateway_token, "");
    assert.deepEqual(events, []);
    window.session_active = true;
    click(1045, 24);
    assert.equal(window.disconnect_review, true);
    key("x");
    wheel(90);
    assert.equal(window.history_offset, 0);
    key("\u001b");
    assert.equal(window.disconnect_review, false);
    assert.deepEqual(events, []);
    click(1045, 24);
    click(650, 422);
    assert.equal(window.disconnect_review, false);
    assert.deepEqual(events, ["disconnect"]);
    events.length = 0;
    window.connecting = true;
    assert.equal(window.input_ready, false);
    click(450, 270);
    key("b");
    chord([keys.ctrl], "c");
    assert.deepEqual(events, []);
    click(1045, 24);
    assert.deepEqual(events, ["disconnect"]);
    window.connecting = false;
    events.length = 0;
    window.mobile_input_supported = true;
    window.window.logicalSize = { width: 360, height: 680 };
    window.connecting = true;
    click(155, 104);
    key("enter");
    assert.deepEqual(events, []);
    window.connecting = false;
    click(155, 104);
    key("enter");
    assert.deepEqual(events.splice(0), [["literal", "enter"]]);
    chord([keys.ctrl], "c");
    chord([keys.ctrl], keys.left);
    chord([keys.shift], keys.tab);
    assert.deepEqual(events, [
        ["c", "", true, false, false],
        [keys.left, "left", true, false, false],
        [keys.tab, "tab", false, false, true],
    ]);
} finally {
    window.hide();
}
