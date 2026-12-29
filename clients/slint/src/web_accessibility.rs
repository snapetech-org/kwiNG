// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use slint::ComponentHandle;
use wasm_bindgen::{JsCast, closure::Closure, prelude::*};

#[wasm_bindgen(inline_js = r#"
    export function updateTerminalTranscript(text) {
        const region = document.getElementById("kwing-terminal-transcript");
        if (region && region.textContent !== text) {
            region.textContent = text;
        }
    }

    export function showTerminalReview(text, start, end) {
        const panel = document.getElementById("kwing-terminal-review");
        const editor = document.getElementById("kwing-review-text");
        if (!panel || !editor) return;
        panel.hidden = false;
        editor.value = text;
        const search = document.getElementById("kwing-review-search");
        if (search) search.value = "";
        initializeReviewControls();
        if (search) search.dispatchEvent(new Event("input"));
        editor.focus();
        editor.setSelectionRange(start, end);
        const status = document.getElementById("kwing-review-status");
        if (status) status.textContent = start === end ? "Select text to copy it." : "Selection ready to copy.";
    }

    export function hideTerminalReview() {
        const panel = document.getElementById("kwing-terminal-review");
        if (panel) panel.hidden = true;
        const editor = document.getElementById("kwing-review-text");
        if (editor) {
            editor.value = "";
            editor.setSelectionRange(0, 0);
        }
        const search = document.getElementById("kwing-review-search");
        if (search) search.value = "";
        const status = document.getElementById("kwing-review-status");
        if (status) status.textContent = "";
        const canvas = document.getElementById("canvas");
        if (canvas) canvas.focus();
    }

    export function installTerminalReviewClose(callback) {
        window.addEventListener("kwing-review-close", callback);
    }

    function initializeReviewControls() {
        const panel = document.getElementById("kwing-terminal-review");
        if (!panel || panel.dataset.initialized === "true") return;
        panel.dataset.initialized = "true";
        const editor = document.getElementById("kwing-review-text");
        const search = document.getElementById("kwing-review-search");
        const status = document.getElementById("kwing-review-status");
        const previous = document.getElementById("kwing-review-previous");
        const next = document.getElementById("kwing-review-next");
        let matches = [];
        let matchIndex = -1;

        const close = () => window.dispatchEvent(new Event("kwing-review-close"));
        const closeButton = document.getElementById("kwing-review-close");
        if (closeButton) closeButton.addEventListener("click", close);
        panel.addEventListener("keydown", event => {
            if (event.key === "Escape") {
                event.preventDefault();
                close();
            } else if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === "f") {
                event.preventDefault();
                if (search) {
                    search.focus();
                    search.select();
                }
            } else if (event.key === "Tab") {
                const focusable = Array.from(panel.querySelectorAll("input, textarea, button:not(:disabled)"));
                const first = focusable[0];
                const last = focusable[focusable.length - 1];
                if (event.shiftKey && document.activeElement === first) {
                    event.preventDefault();
                    if (last) last.focus();
                } else if (!event.shiftKey && document.activeElement === last) {
                    event.preventDefault();
                    if (first) first.focus();
                }
            }
        });

        const findMatches = () => {
            matches = [];
            matchIndex = -1;
            const query = search ? search.value : "";
            if (query) {
                let offset = 0;
                while (offset <= editor.value.length) {
                    const found = editor.value.indexOf(query, offset);
                    if (found < 0) break;
                    matches.push(found);
                    offset = found + Math.max(1, query.length);
                }
            }
            if (status) status.textContent = matches.length ? `${matches.length} matches` : query ? "No match" : "Select text to copy it.";
        };

        const navigate = backwards => {
            if (!matches.length || !search || !search.value) return;
            matchIndex = backwards
                ? (matchIndex <= 0 ? matches.length - 1 : matchIndex - 1)
                : (matchIndex + 1) % matches.length;
            const start = matches[matchIndex];
            editor.focus();
            editor.setSelectionRange(start, start + search.value.length);
            if (status) status.textContent = `${matchIndex + 1}/${matches.length}`;
        };

        if (search) {
            search.addEventListener("input", findMatches);
            search.addEventListener("keydown", event => {
                if (event.key === "Enter") {
                    event.preventDefault();
                    navigate(event.shiftKey);
                }
            });
        }
        if (previous) previous.addEventListener("click", () => navigate(true));
        if (next) next.addEventListener("click", () => navigate(false));
        const selectAllButton = document.getElementById("kwing-review-select-all");
        if (selectAllButton) selectAllButton.addEventListener("click", () => {
            editor.focus();
            editor.select();
            if (status) status.textContent = "All snapshot text selected.";
        });
        const copyButton = document.getElementById("kwing-review-copy");
        if (copyButton) copyButton.addEventListener("click", async () => {
            const selected = editor.value.slice(editor.selectionStart, editor.selectionEnd);
            if (!selected) {
                if (status) status.textContent = "Select text before copying.";
                return;
            }
            try {
                if (navigator.clipboard && navigator.clipboard.writeText && window.isSecureContext) {
                    await navigator.clipboard.writeText(selected);
                } else {
                    editor.focus();
                    if (!document.execCommand("copy")) throw new Error("copy command unavailable");
                }
                if (status) status.textContent = `Copied ${Array.from(selected).length} characters.`;
            } catch {
                if (status) status.textContent = "Clipboard access failed. Select the text and use the browser copy command.";
            }
        });
    }
"#)]
extern "C" {
    #[wasm_bindgen(js_name = updateTerminalTranscript)]
    fn update_terminal_transcript(text: &str);

    #[wasm_bindgen(js_name = showTerminalReview)]
    fn show_terminal_review(text: &str, start: u32, end: u32);

    #[wasm_bindgen(js_name = hideTerminalReview)]
    fn hide_terminal_review();

    #[wasm_bindgen(js_name = installTerminalReviewClose)]
    fn install_terminal_review_close(callback: &js_sys::Function);
}

pub fn update(text: &str) {
    update_terminal_transcript(text);
}

pub fn show_review(text: &str, start: usize, end: usize) {
    let start = super::terminal_search::utf16_offset(text, start).min(u32::MAX as usize) as u32;
    let end = super::terminal_search::utf16_offset(text, end).min(u32::MAX as usize) as u32;
    show_terminal_review(text, start, end);
}

pub fn hide_review() {
    hide_terminal_review();
}

pub fn install_review_close(window: &super::MainWindow) {
    let weak_window = window.as_weak();
    let callback = Closure::<dyn FnMut()>::new(move || {
        if let Some(window) = weak_window.upgrade() {
            window.invoke_dismiss_review();
        }
    });
    install_terminal_review_close(callback.as_ref().unchecked_ref());
    callback.forget();
}
