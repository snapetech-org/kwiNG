// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use wasm_bindgen::prelude::*;

#[wasm_bindgen(inline_js = r#"
    export function updateTerminalTranscript(text) {
        const region = document.getElementById("kwing-terminal-transcript");
        if (region && region.textContent !== text) {
            region.textContent = text;
        }
    }
"#)]
extern "C" {
    #[wasm_bindgen(js_name = updateTerminalTranscript)]
    fn update_terminal_transcript(text: &str);
}

pub fn update(text: &str) {
    update_terminal_transcript(text);
}
