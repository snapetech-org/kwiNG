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

window.show();
try {
    click(450, 270);
    key("a");
    assert.deepEqual(events, [["literal", "a"]]);
    events.length = 0;
    click(927, 24);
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
    window.mobile_input_supported = true;
    window.window.logicalSize = { width: 360, height: 680 };
    click(155, 104);
    key("enter");
    assert.deepEqual(events, [["literal", "enter"]]);
} finally {
    window.hide();
}
