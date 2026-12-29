// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
// Run with slint-ui 1.19.1 on NODE_PATH and SLINT_BACKEND=headless.
const assert = require("node:assert/strict");
const path = require("node:path");
const slint = require("slint-ui");
slint.private_api.initTesting();
const ui = slint.loadFile(path.resolve(__dirname, "../ui/app.slint"));
const window = new ui.MainWindow();
const events = [];
window.ssh_supported = true;
window.send_text = text => events.push(["literal", text]);
window.send_key = (...args) => events.push(args);
window.disconnect_session = () => events.push("disconnect");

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
    key("a");
    assert.deepEqual(events, [["literal", "a"]]);
    events.length = 0;
    window.history_lines = 100;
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
    click(927, 24);
    wheel(90);
    assert.equal(window.history_offset, 0);
    key("x");
    assert.equal(window.ssh_host, "x");
    window.ssh_password = "test";
    window.gateway_token = "test";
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
    click(1045, 24);
    assert.deepEqual(events, ["disconnect"]);
    window.connecting = false;
    events.length = 0;
    window.mobile_input_supported = true;
    window.window.logicalSize = { width: 360, height: 680 };
    click(155, 104);
    key("enter");
    assert.deepEqual(events, [["literal", "enter"]]);
} finally {
    window.hide();
}
