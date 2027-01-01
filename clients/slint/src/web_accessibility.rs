// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use base64::Engine;
use base64::engine::general_purpose::STANDARD as BASE64;
use slint::{ComponentHandle, Model};
use wasm_bindgen::{JsCast, closure::Closure, prelude::*};

#[wasm_bindgen(inline_js = r#"
    let tvRemoteControls = false;
    let remoteNavigationInstalled = false;
    let commandDraftDeletePending = "";

    function isTvPlatform() {
        const userAgent = typeof navigator === "undefined" ? "" : navigator.userAgent || "";
        const search = typeof location === "undefined" ? "" : location.search || "";
        return /(?:tizen|webos|netcast|amazonwebappplatform|\bAFT[A-Z0-9]+\b|smart-tv)/i.test(userAgent)
            || /(?:^|[?&])kwing-tv=1(?:&|$)/i.test(search);
    }

    function isRemoteBack(event) {
        return event.key === "Back" || event.key === "BrowserBack" || event.key === "GoBack"
            || event.keyCode === 461 || event.keyCode === 10009;
    }

    function visibleRemoteControls() {
        return Array.from(document.querySelectorAll(
            "button:not(:disabled), input:not(:disabled), select:not(:disabled), textarea:not(:disabled), [tabindex]:not([tabindex='-1'])"
        )).filter(element => {
            let current = element;
            while (current) {
                if (current.hidden || current.inert || current.disabled) return false;
                current = current.parentElement;
            }
            return !element.getClientRects || element.getClientRects().length > 0;
        });
    }

    function isTextEntry(element) {
        if (!element) return false;
        const tag = (element.tagName || "").toLowerCase();
        return tag === "input" || tag === "textarea" || tag === "select" || element.isContentEditable;
    }

    function nextRemoteControl(controls, active, key) {
        const currentRect = active && active.getBoundingClientRect ? active.getBoundingClientRect() : null;
        if (currentRect && (currentRect.width > 0 || currentRect.height > 0)) {
            const centerX = (currentRect.left + currentRect.right) / 2;
            const centerY = (currentRect.top + currentRect.bottom) / 2;
            let nearest = null;
            let bestScore = Number.POSITIVE_INFINITY;
            for (const candidate of controls) {
                if (candidate === active || !candidate.getBoundingClientRect) continue;
                const rect = candidate.getBoundingClientRect();
                if (rect.width === 0 && rect.height === 0) continue;
                const candidateX = (rect.left + rect.right) / 2;
                const candidateY = (rect.top + rect.bottom) / 2;
                let primary;
                let cross;
                if (key === "ArrowLeft") {
                    primary = centerX - candidateX;
                    cross = Math.abs(centerY - candidateY);
                } else if (key === "ArrowRight") {
                    primary = candidateX - centerX;
                    cross = Math.abs(centerY - candidateY);
                } else if (key === "ArrowUp") {
                    primary = centerY - candidateY;
                    cross = Math.abs(centerX - candidateX);
                } else {
                    primary = candidateY - centerY;
                    cross = Math.abs(centerX - candidateX);
                }
                if (primary < 0) continue;
                const score = primary + cross * 2;
                if (score < bestScore) {
                    nearest = candidate;
                    bestScore = score;
                }
            }
            if (nearest) return nearest;
        }
        const current = controls.indexOf(active);
        const backwards = key === "ArrowLeft" || key === "ArrowUp";
        const next = current < 0
            ? (backwards ? controls.length - 1 : 0)
            : (current + (backwards ? -1 : 1) + controls.length) % controls.length;
        return controls[next];
    }

    function handleRemoteBack() {
        const review = document.getElementById("kwing-terminal-review");
        if (review && !review.hidden) {
            window.dispatchEvent(new Event("kwing-review-close"));
            return true;
        }
        const search = document.getElementById("kwing-terminal-search");
        if (search && !search.hidden) {
            const close = document.getElementById("kwing-search-close");
            if (close) close.click();
            return true;
        }
        const inputPanel = document.getElementById("kwing-terminal-input-panel");
        if (inputPanel && !inputPanel.hidden) {
            const close = document.getElementById("kwing-close-terminal-input");
            if (close) close.click();
            return true;
        }
        const commandDraft = document.getElementById("kwing-command-draft-panel");
        if (commandDraft && !commandDraft.hidden) {
            const close = document.getElementById("kwing-command-draft-close");
            if (close) close.click();
            return true;
        }
        const connection = document.getElementById("kwing-connection-panel");
        if (connection && !connection.hidden) {
            const cancel = document.getElementById("kwing-cancel-connection-panel");
            if (cancel) cancel.click();
            return true;
        }
        const disconnect = document.getElementById("kwing-disconnect-panel");
        if (disconnect && !disconnect.hidden) {
            const keep = document.getElementById("kwing-keep-session");
            if (keep) keep.click();
            return true;
        }
        const quickSelectLink = document.getElementById("kwing-quick-select-link-panel");
        if (quickSelectLink && !quickSelectLink.hidden) {
            const cancel = document.getElementById("kwing-quick-select-link-cancel");
            if (cancel) cancel.click();
            return true;
        }
        const quickSelect = document.getElementById("kwing-quick-select-panel");
        if (quickSelect && !quickSelect.hidden) {
            const close = document.getElementById("kwing-quick-select-close");
            if (close) close.click();
            return true;
        }
        return false;
    }

    export function installRemoteNavigation(force = false) {
        if (remoteNavigationInstalled || (!force && !isTvPlatform())) return;
        tvRemoteControls = true;
        remoteNavigationInstalled = true;
        window.addEventListener("keydown", event => {
            if (isRemoteBack(event)) {
                if (handleRemoteBack()) {
                    event.preventDefault();
                    event.stopPropagation();
                }
                return;
            }
            if (!["ArrowLeft", "ArrowRight", "ArrowUp", "ArrowDown"].includes(event.key)) return;
            const active = event.target || document.activeElement;
            if (isTextEntry(active)) {
                const tag = (active.tagName || "").toLowerCase();
                const vertical = event.key === "ArrowUp" || event.key === "ArrowDown";
                const reviewNavigation = active.id === "kwing-review-text" && vertical;
                if (!reviewNavigation && (active.id === "kwing-terminal-input" || tag !== "input"
                    || !vertical)) return;
            }
            const controls = visibleRemoteControls();
            if (controls.length === 0) return;
            const next = nextRemoteControl(controls, document.activeElement, event.key);
            if (!next) return;
            event.preventDefault();
            event.stopPropagation();
            next.focus();
        }, true);
        focus("kwing-open-connection");
    }

    function focusTerminalReturn() {
        if (tvRemoteControls) {
            const terminalInput = document.getElementById("kwing-open-terminal-input");
            const connection = document.getElementById("kwing-open-connection");
            if (terminalInput && !terminalInput.hidden) {
                terminalInput.focus();
                return;
            }
            if (connection && !connection.hidden) {
                connection.focus();
                return;
            }
        }
        focus("canvas");
    }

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
        focusTerminalReturn();
    }

    export function installConnectionControls() {
        const panel = document.getElementById("kwing-connection-panel");
        const disconnectPanel = document.getElementById("kwing-disconnect-panel");
        const authenticationPanel = document.getElementById("kwing-authentication-panel");
        if (!panel || panel.dataset.initialized === "true") return;
        panel.dataset.initialized = "true";
        const dispatch = (name, detail = {}) => window.dispatchEvent(new CustomEvent(`kwing-connection-${name}`, { detail }));
        const button = (id, action) => {
            const element = document.getElementById(id);
            if (element) element.addEventListener("click", action);
        };
        button("kwing-open-connection", () => dispatch("open"));
        button("kwing-reconnect-ssh", () => dispatch("reconnect-ssh"));
        button("kwing-cancel-connection", () => dispatch("disconnect-request"));
        button("kwing-request-disconnect", () => dispatch("disconnect-request"));
        button("kwing-open-terminal-input", () => {
            const inputPanel = document.getElementById("kwing-terminal-input-panel");
            if (!inputPanel) return;
            inputPanel.dataset.open = "true";
            inputPanel.hidden = false;
            focus("kwing-terminal-input");
        });
        button("kwing-close-terminal-input", () => {
            const inputPanel = document.getElementById("kwing-terminal-input-panel");
            if (!inputPanel) return;
            inputPanel.dataset.open = "false";
            inputPanel.hidden = true;
            setValue("kwing-terminal-input", "");
            const imagePicker = document.getElementById("kwing-terminal-image-file");
            const imageStatus = document.getElementById("kwing-terminal-image-status");
            if (imagePicker) imagePicker.value = "";
            if (imageStatus) imageStatus.textContent = "";
            focusTerminalReturn();
        });
        let imagePickerSessionId = "";
        button("kwing-send-terminal-image", () => {
            const picker = document.getElementById("kwing-terminal-image-file");
            const status = document.getElementById("kwing-terminal-image-status");
            if (!picker) return;
            imagePickerSessionId = document.getElementById("kwing-terminal-input-panel")?.dataset.sessionId || "";
            picker.value = "";
            if (status) status.textContent = "Choose a PNG image up to 700 KiB. It will be sent to the active terminal.";
            picker.click();
        });
        const imagePicker = document.getElementById("kwing-terminal-image-file");
        if (imagePicker) imagePicker.addEventListener("change", async () => {
            const status = document.getElementById("kwing-terminal-image-status");
            const sessionId = imagePickerSessionId;
            const file = imagePicker.files && imagePicker.files[0];
            imagePicker.value = "";
            if (!file) return;
            if (file.size === 0 || file.size > 700 * 1024) {
                if (status) status.textContent = "Choose a non-empty PNG image no larger than 700 KiB.";
                return;
            }
            if (status) status.textContent = "Validating PNG image…";
            try {
                const bytes = new Uint8Array(await file.arrayBuffer());
                let binary = "";
                for (let offset = 0; offset < bytes.length; offset += 0x8000) {
                    binary += String.fromCharCode(...bytes.subarray(offset, Math.min(offset + 0x8000, bytes.length)));
                }
                const detail = { base64: btoa(binary), sessionId, status: "" };
                dispatch("terminal-image", detail);
                if (status) status.textContent = detail.status || "The image could not be sent to the active terminal.";
            } catch {
                if (status) status.textContent = "The PNG image could not be read or sent.";
            }
        });
        const terminalInput = document.getElementById("kwing-terminal-input");
        if (terminalInput) {
            let composing = false;
            const forwardedKeys = new Map();
            const sendText = text => {
                if (!text) return;
                dispatch("terminal-text", { text });
            };
            const flushText = () => {
                if (composing) return;
                const text = terminalInput.value;
                terminalInput.value = "";
                sendText(text);
            };
            terminalInput.addEventListener("input", event => {
                if (composing || event.isComposing) return;
                flushText();
            });
            terminalInput.addEventListener("paste", event => {
                const text = event.clipboardData && event.clipboardData.getData("text/plain");
                if (!text) return;
                event.preventDefault();
                terminalInput.value = "";
                dispatch("terminal-paste", { text });
            });
            terminalInput.addEventListener("compositionstart", () => { composing = true; });
            terminalInput.addEventListener("compositionend", event => {
                composing = false;
                const text = event.data || terminalInput.value;
                terminalInput.value = "";
                sendText(text);
            });
            const keyNames = new Map([
                ["Enter", "enter"], ["Tab", "tab"], ["Backspace", "backspace"], ["Delete", "delete"],
                ["Escape", "escape"], ["Insert", "insert"], ["ArrowUp", "up"],
                ["ArrowDown", "down"], ["ArrowLeft", "left"], ["ArrowRight", "right"],
                ["Home", "home"], ["End", "end"], ["PageUp", "page-up"], ["PageDown", "page-down"],
                ...Array.from({ length: 24 }, (_, index) => [`F${index + 1}`, `f${index + 1}`]),
            ]);
            const nonTextKeys = new Set([
                "Shift", "Control", "Alt", "Meta", "AltGraph", "CapsLock", "NumLock",
                "ScrollLock", "Dead", "Process", "Unidentified", "ContextMenu", "Fn", "FnLock",
            ]);
            const releaseKey = identity => {
                const detail = forwardedKeys.get(identity);
                if (!detail) return;
                forwardedKeys.delete(identity);
                dispatch("terminal-key-release", detail);
            };
            const releaseHeldKeys = () => {
                for (const identity of forwardedKeys.keys()) releaseKey(identity);
            };
            terminalInput.addEventListener("keydown", event => {
                if (event.isComposing || (event.getModifierState && event.getModifierState("AltGraph"))) return;
                if (event.key === "Tab") return;
                let text = "";
                let name = keyNames.get(event.key) || "";
                if (!name && !nonTextKeys.has(event.key) && event.key.length > 0) {
                    text = event.key;
                } else if (!name) {
                    return;
                }
                event.preventDefault();
                const detail = {
                    text,
                    name,
                    control: event.ctrlKey,
                    alt: event.altKey,
                    shift: event.shiftKey,
                };
                const identity = event.code || event.key;
                const repeated = event.repeat || forwardedKeys.has(identity);
                forwardedKeys.set(identity, detail);
                dispatch(repeated ? "terminal-key-repeat" : "terminal-key", detail);
            });
            terminalInput.addEventListener("keyup", event => releaseKey(event.code || event.key));
            terminalInput.addEventListener("blur", releaseHeldKeys);
            window.addEventListener("blur", releaseHeldKeys);
            const sendKey = (name, text = "", control = false) => {
                const detail = { text, name, control, alt: false, shift: false };
                dispatch("terminal-key", detail);
                dispatch("terminal-key-release", detail);
                terminalInput.focus();
            };
            for (const [id, name] of [
                ["kwing-terminal-escape", "escape"], ["kwing-terminal-tab", "tab"],
                ["kwing-terminal-up", "up"], ["kwing-terminal-down", "down"],
                ["kwing-terminal-left", "left"], ["kwing-terminal-right", "right"],
            ]) button(id, () => sendKey(name));
            button("kwing-terminal-ctrl-c", () => sendKey("", "c", true));
            button("kwing-terminal-ctrl-d", () => sendKey("", "d", true));
        }
        button("kwing-history-older", () => {
            dispatch("history-page", { direction: 1 });
            focus("kwing-terminal-transcript");
        });
        button("kwing-history-newer", () => {
            dispatch("history-page", { direction: -1 });
            focus("kwing-terminal-transcript");
        });
        button("kwing-zoom-out", () => dispatch("zoom", { step: -1 }));
        button("kwing-zoom-in", () => dispatch("zoom", { step: 1 }));
        button("kwing-show-terminal-output", () => {
            const transcript = document.getElementById("kwing-terminal-transcript");
            if (transcript) transcript.focus();
        });
        button("kwing-cancel-connection-panel", () => dispatch("cancel"));
        button("kwing-toggle-private-session", () => dispatch("session-private-toggle"));
        button("kwing-load-host-key", () => dispatch("lookup-host-key", {
            host: value("kwing-ssh-host"),
            port: value("kwing-ssh-port"),
        }));
        button("kwing-keep-session", () => dispatch("keep"));
        button("kwing-confirm-disconnect", () => dispatch("confirm-disconnect"));
        button("kwing-open-search", () => dispatch("search-open"));
        button("kwing-open-review", () => dispatch("review-open"));
        button("kwing-open-quick-select", () => dispatch("quick-select-open", { includeWords: false }));
        button("kwing-open-quick-select-words", () => dispatch("quick-select-open", { includeWords: true }));
        button("kwing-quick-select-close", () => dispatch("quick-select-close"));
        button("kwing-quick-select-copy-current", () => copyQuickSelect("current"));
        button("kwing-quick-select-copy-selected", () => copyQuickSelect("selected"));
        button("kwing-quick-select-insert-selected", () => copyQuickSelect("insert"));
        button("kwing-quick-select-open-link", () => {
            const panel = document.getElementById("kwing-quick-select-panel");
            dispatch("quick-select-open-link", {
                index: Number(panel?.dataset.currentIndex ?? -1),
                sessionId: panel?.dataset.sessionId ?? "",
                revision: panel?.dataset.revision ?? "",
            });
        });
        button("kwing-quick-select-url-action-review", () => {
            const panel = document.getElementById("kwing-quick-select-panel");
            const action = document.getElementById("kwing-quick-select-url-action");
            dispatch("quick-select-url-action", {
                index: Number(panel?.dataset.currentIndex ?? -1),
                actionIndex: Number(action?.value ?? -1),
                sessionId: panel?.dataset.sessionId ?? "",
                revision: panel?.dataset.revision ?? "",
                includeWords: panel?.dataset.includeWords === "true",
            });
        });
        button("kwing-quick-select-link-cancel", () => dispatch("quick-select-link-cancel"));
        button("kwing-quick-select-link-confirm", () => dispatch("quick-select-link-confirm"));
        const quickSelectPanel = document.getElementById("kwing-quick-select-panel");
        const quickSelectTargets = document.getElementById("kwing-quick-select-targets");
        const quickSelectFilter = document.getElementById("kwing-quick-select-filter");
        const quickSelectKind = document.getElementById("kwing-quick-select-kind");
        const quickSelectJoiner = document.getElementById("kwing-quick-select-joiner");
        const quickSelectIndex = document.getElementById("kwing-quick-select-index");
        const quickSelectTrailingSpace = document.getElementById("kwing-quick-select-trailing-space");
        if (quickSelectPanel) {
            quickSelectPanel.addEventListener("keydown", event => trapDialogKeys(
                event,
                quickSelectPanel,
                () => dispatch("quick-select-close"),
            ));
        }
        const quickSelectLinkPanel = document.getElementById("kwing-quick-select-link-panel");
        if (quickSelectLinkPanel) {
            quickSelectLinkPanel.addEventListener("keydown", event => trapDialogKeys(
                event,
                quickSelectLinkPanel,
                () => dispatch("quick-select-link-cancel"),
            ));
        }
        if (quickSelectFilter) quickSelectFilter.addEventListener("input", () => filterQuickSelectTargets());
        if (quickSelectFilter) quickSelectFilter.addEventListener("keydown", event => submitQuickSelectHint(event));
        if (quickSelectKind) quickSelectKind.addEventListener("change", () => filterQuickSelectTargets());
        if (quickSelectJoiner) quickSelectJoiner.addEventListener("change", () => updateQuickSelectSelection());
        if (quickSelectIndex) quickSelectIndex.addEventListener("change", () => updateQuickSelectSelection());
        if (quickSelectTrailingSpace) quickSelectTrailingSpace.addEventListener("change", () => updateQuickSelectSelection());
        if (quickSelectTargets) {
            quickSelectTargets.addEventListener("change", event => {
                const checkbox = event.target;
                if (!checkbox.matches("input[type=checkbox][data-index]")) return;
                const selected = quickSelectTargets.querySelectorAll("input[type=checkbox]:checked");
                if (selected.length > 64) {
                    checkbox.checked = false;
                    const status = document.getElementById("kwing-quick-select-status");
                    if (status) status.textContent = "Quick Select can batch up to 64 targets.";
                }
                updateQuickSelectSelection();
            });
            quickSelectTargets.addEventListener("click", event => {
                const targetButton = event.target.closest("button[data-index]");
                if (!targetButton) return;
                const index = Number(targetButton.dataset.index);
                const panel = document.getElementById("kwing-quick-select-panel");
                if (!panel || !Number.isInteger(index)) return;
                panel.dataset.currentIndex = String(index);
                updateQuickSelectSelection();
                dispatch("quick-select-current", { index });
            });
        }

        async function copyQuickSelect(mode, explicitIndex = null) {
            const panel = document.getElementById("kwing-quick-select-panel");
            const list = document.getElementById("kwing-quick-select-targets");
            const status = document.getElementById("kwing-quick-select-status");
            if (!panel || !list) return;
            const currentTarget = mode === "current" || mode === "insert-hint";
            const indices = currentTarget
                ? [Number(explicitIndex ?? panel.dataset.currentIndex ?? -1)]
                : Array.from(list.querySelectorAll("input[type=checkbox]:checked"), checkbox => Number(checkbox.dataset.index));
            if (indices.length === 0 || indices.some(index => !Number.isInteger(index) || index < 0)) return;
            const detail = {
                indicesJson: JSON.stringify(indices),
                joiner: currentTarget ? "newline" : value("kwing-quick-select-joiner"),
                selectedIndex: currentTarget ? 1 : (Number(value("kwing-quick-select-index")) || 1),
                trailingSpace: currentTarget ? "never" : value("kwing-quick-select-trailing-space"),
                includeWords: panel.dataset.includeWords === "true",
                sessionId: panel.dataset.sessionId || "",
                revision: panel.dataset.revision || "",
                mode,
                result: "",
            };
            dispatch("quick-select-batch", detail);
            if (!detail.result) {
                if (status) status.textContent = "Terminal output changed. Select the targets again.";
                return;
            }
            let copiedForInsertHint = false;
            if (mode === "insert-hint") {
                const preview = document.getElementById("kwing-quick-select-preview");
                if (preview) preview.value = detail.result;
                try {
                    if (navigator.clipboard?.writeText && window.isSecureContext) {
                        await navigator.clipboard.writeText(detail.result);
                        copiedForInsertHint = true;
                    } else if (preview) {
                        preview.focus();
                        preview.select();
                        copiedForInsertHint = document.execCommand("copy");
                    }
                } catch {
                    if (preview) {
                        preview.focus();
                        preview.select();
                    }
                }
            }
            if (mode === "insert" || mode === "insert-hint") {
                dispatch("terminal-paste", { text: detail.result });
                dispatch("quick-select-close");
                if (status) status.textContent = mode === "insert-hint"
                    ? copiedForInsertHint
                        ? "Selected target copied and sent to the terminal paste review. Enter is not sent."
                        : "Selected target sent to the terminal paste review. The preview is selected for copying. Enter is not sent."
                    : "Text sent to the terminal paste review. Enter is not sent.";
                return;
            }
            const preview = document.getElementById("kwing-quick-select-preview");
            if (preview) preview.value = detail.result;
            try {
                if (navigator.clipboard?.writeText && window.isSecureContext) {
                    await navigator.clipboard.writeText(detail.result);
                } else {
                    if (!preview) throw new Error("Clipboard unavailable");
                    preview.focus();
                    preview.select();
                    if (!document.execCommand("copy")) throw new Error("Clipboard unavailable");
                }
                if (status) status.textContent = "Selected target text copied.";
            } catch {
                if (preview) {
                    preview.focus();
                    preview.select();
                }
                if (status) status.textContent = "Clipboard access failed. The preview is selected for copying.";
            }
        }

        function submitQuickSelectHint(event) {
            if (event.isComposing || event.key !== "Enter") return;
            const panel = document.getElementById("kwing-quick-select-panel");
            const list = document.getElementById("kwing-quick-select-targets");
            const filter = document.getElementById("kwing-quick-select-filter");
            if (!panel || !list || !filter) return;
            const query = filter.value;
            if (!query) return;
            const kind = value("kwing-quick-select-kind") || "all";
            const candidates = Array.from(list.querySelectorAll(".quick-select-row"))
                .filter(row => kind === "all" || row.dataset.kind === kind);
            const exact = candidates.find(row => row.dataset.hint === query);
            if (exact) {
                event.preventDefault();
                void copyQuickSelect("current", Number(exact.dataset.index));
                return;
            }
            if (query !== query.toUpperCase()) return;
            const uppercase = candidates.filter(row => row.dataset.hint
                && row.dataset.hint !== row.dataset.hint.toUpperCase()
                && row.dataset.hint.toUpperCase() === query);
            if (uppercase.length === 1) {
                event.preventDefault();
                void copyQuickSelect("insert-hint", Number(uppercase[0].dataset.index));
            }
        }
        button("kwing-search-close", () => dispatch("search-close"));
        button("kwing-search-previous", () => dispatch("search-next", { backwards: true }));

        const searchPanel = document.getElementById("kwing-terminal-search");
        const searchQuery = document.getElementById("kwing-search-query");
        if (searchPanel && searchQuery) {
            searchQuery.addEventListener("input", () => dispatch("search-query", { query: searchQuery.value }));
            searchPanel.addEventListener("submit", event => {
                event.preventDefault();
                dispatch("search-next", { backwards: false });
            });
            searchPanel.addEventListener("keydown", event => {
                if (event.key === "Escape") {
                    event.preventDefault();
                    dispatch("search-close");
                }
            });
        }
        const profileSelect = document.getElementById("kwing-connection-profile");
        if (profileSelect) profileSelect.addEventListener("change", () => dispatch("profile-load", { name: profileSelect.value }));
        button("kwing-save-profile", () => dispatch("profile-save", {
            name: value("kwing-profile-name"),
            host: value("kwing-ssh-host"),
            port: value("kwing-ssh-port"),
            username: value("kwing-ssh-user"),
            fingerprint: value("kwing-ssh-fingerprint"),
            gatewayUrl: value("kwing-gateway-url"),
        }));
        button("kwing-remove-profile", () => dispatch("profile-remove", { name: value("kwing-connection-profile") }));
        button("kwing-export-profiles", () => dispatch("profile-export"));
        button("kwing-copy-profiles", () => {
            const editor = document.getElementById("kwing-profile-transfer-json");
            const status = document.getElementById("kwing-connection-status");
            if (!editor || !editor.value) {
                if (status) status.textContent = "Export profiles before copying the JSON.";
                return;
            }
            editor.focus();
            editor.select();
            const clipboard = typeof navigator !== "undefined" ? navigator.clipboard : null;
            if (clipboard && clipboard.writeText && window.isSecureContext) {
                clipboard.writeText(editor.value).then(() => {
                    if (status) status.textContent = "Connection profile JSON copied.";
                }).catch(() => {
                    if (status) status.textContent = "Clipboard access failed. Use the browser copy command.";
                });
            } else if (document.execCommand("copy")) {
                if (status) status.textContent = "Connection profile JSON copied.";
            } else if (status) {
                status.textContent = "Select the profile JSON and use the browser copy command.";
            }
        });
        const profileTransfer = document.getElementById("kwing-profile-transfer-json");
        if (profileTransfer) profileTransfer.addEventListener("input", () => dispatch("profile-transfer-update", {
            json: profileTransfer.value,
        }));
        button("kwing-import-profiles", () => {
            const replace = document.getElementById("kwing-replace-profiles");
            dispatch("profile-import", {
                json: value("kwing-profile-transfer-json"),
                replace: Boolean(replace && replace.checked),
            });
        });
        for (const id of ["kwing-gateway-url", "kwing-ssh-host", "kwing-ssh-port", "kwing-ssh-user", "kwing-ssh-fingerprint", "kwing-ssh-multiplexer-provider", "kwing-ssh-multiplexer-session"]) {
            const input = document.getElementById(id);
            if (input && input.tagName !== "SELECT") input.addEventListener("input", event => dispatch("field-update", {
                field: id,
                value: event.target.value,
            }));
            if (input && input.tagName === "SELECT") input.addEventListener("change", event => dispatch("field-update", {
                field: id,
                value: event.target.value,
            }));
        }
        const multiplexerEnabled = document.getElementById("kwing-ssh-multiplexer-enabled");
        if (multiplexerEnabled) multiplexerEnabled.addEventListener("change", event => dispatch("field-update", {
            field: "kwing-ssh-multiplexer-enabled",
            value: event.target.checked ? "true" : "false",
        }));
        const keyboardInteractive = document.getElementById("kwing-ssh-keyboard-interactive");
        if (keyboardInteractive) keyboardInteractive.addEventListener("change", event => {
            if (event.target.checked) setValue("kwing-ssh-password", "");
            dispatch("field-update", {
                field: "kwing-ssh-keyboard-interactive",
                value: event.target.checked ? "true" : "false",
            });
        });
        const privateSession = document.getElementById("kwing-ssh-private-session");
        if (privateSession) privateSession.addEventListener("change", event => dispatch("field-update", {
            field: "kwing-ssh-private-session",
            value: event.target.checked ? "true" : "false",
        }));

        installRemoteNavigation();
        panel.addEventListener("submit", event => {
            event.preventDefault();
            dispatch("submit", {
                gatewayUrl: value("kwing-gateway-url"),
                gatewayToken: value("kwing-gateway-token"),
                host: value("kwing-ssh-host"),
                port: value("kwing-ssh-port"),
                username: value("kwing-ssh-user"),
                fingerprint: value("kwing-ssh-fingerprint"),
                password: value("kwing-ssh-password"),
                keyboardInteractive: document.getElementById("kwing-ssh-keyboard-interactive")?.checked ? "true" : "false",
                privateSession: document.getElementById("kwing-ssh-private-session")?.checked ? "true" : "false",
                multiplexerCommand: value("kwing-ssh-multiplexer-command"),
            });
            setValue("kwing-gateway-token", "");
            setValue("kwing-ssh-password", "");
        });
        panel.addEventListener("keydown", event => trapDialogKeys(event, panel, () => dispatch("cancel")));
        disconnectPanel.addEventListener("keydown", event => trapDialogKeys(event, disconnectPanel, () => dispatch("keep")));
        const authenticationResponse = document.getElementById("kwing-authentication-response");
        button("kwing-authentication-cancel", () => {
            setValue("kwing-authentication-response", "");
            dispatch("authentication-cancel");
        });
        if (authenticationPanel && authenticationResponse) {
            authenticationPanel.addEventListener("submit", event => {
                event.preventDefault();
                const response = authenticationResponse.value;
                authenticationResponse.value = "";
                dispatch("authentication-submit", { response });
            });
            authenticationPanel.addEventListener("keydown", event => trapDialogKeys(
                event,
                authenticationPanel,
                () => {
                    authenticationResponse.value = "";
                    dispatch("authentication-cancel");
                },
            ));
        }
    }

    export function installCommandDraftControls() {
        const panel = document.getElementById("kwing-command-draft-panel");
        if (!panel || panel.dataset.initialized === "true") return;
        panel.dataset.initialized = "true";
        const dispatch = (name, detail = {}) => window.dispatchEvent(
            new CustomEvent(`kwing-connection-command-${name}`, { detail })
        );
        const element = id => document.getElementById(id);
        const button = (id, action) => element(id)?.addEventListener("click", action);
        const edit = () => dispatch("edit", {
            name: value("kwing-command-snippet-name"),
            text: value("kwing-command-draft-editor"),
            group: value("kwing-command-snippet-group"),
            tags: value("kwing-command-snippet-tags"),
        });
        button("kwing-open-command-draft", () => dispatch("open"));
        for (const id of ["kwing-command-snippet-name", "kwing-command-draft-editor", "kwing-command-snippet-group", "kwing-command-snippet-tags"]) {
            element(id)?.addEventListener("input", edit);
        }
        element("kwing-command-draft-search")?.addEventListener("input", event => {
            dispatch("search", { query: event.target.value });
        });
        element("kwing-command-draft-raw")?.addEventListener("change", event => {
            dispatch("raw", { accepted: event.target.checked });
        });
        element("kwing-command-draft-reveal-secret")?.addEventListener("change", event => {
            dispatch("reveal", { revealed: event.target.checked });
        });
        button("kwing-command-snippet-save", () => dispatch("save", {
            name: value("kwing-command-snippet-name"),
            text: value("kwing-command-draft-editor"),
            group: value("kwing-command-snippet-group"),
            tags: value("kwing-command-snippet-tags"),
        }));
        button("kwing-command-draft-review", () => dispatch("review"));
        button("kwing-command-draft-close", () => { commandDraftDeletePending = ""; dispatch("close"); });
        button("kwing-command-draft-paste", () => dispatch("paste"));
        button("kwing-command-draft-copy", async () => {
            const preview = element("kwing-command-draft-preview");
            const status = element("kwing-command-draft-status");
            if (!preview || !preview.value) return;
            try {
                if (navigator.clipboard && navigator.clipboard.writeText && window.isSecureContext) {
                    try {
                        await navigator.clipboard.writeText(preview.value);
                    } catch {
                        preview.focus();
                        preview.select();
                        if (!document.execCommand("copy")) throw new Error("copy command unavailable");
                    }
                } else {
                    preview.focus();
                    preview.select();
                    if (!document.execCommand("copy")) throw new Error("copy command unavailable");
                }
                if (status) status.textContent = "Copied reviewed text. No terminal input was sent.";
                dispatch("copy-status", { status: "Copied reviewed text. No terminal input was sent." });
            } catch {
                if (status) status.textContent = "Clipboard access failed. Select the preview and use the browser copy command.";
                dispatch("copy-status", { status: "Clipboard access failed. Select the preview and use the browser copy command." });
            }
        });
        element("kwing-command-snippet-transfer-json")?.addEventListener("input", event => {
            dispatch("transfer-edit", { json: event.target.value });
        });
        element("kwing-command-snippet-replace-matching")?.addEventListener("change", event => {
            dispatch("transfer-replace", { replaceMatching: event.target.checked });
        });
        button("kwing-command-snippet-export", () => dispatch("transfer-export"));
        button("kwing-command-snippet-copy-json", async () => {
            const editor = element("kwing-command-snippet-transfer-json");
            const json = editor?.value ?? "";
            if (!json) return;
            try {
                if (navigator.clipboard && navigator.clipboard.writeText && window.isSecureContext) {
                    try {
                        await navigator.clipboard.writeText(json);
                    } catch {
                        editor.focus();
                        editor.select();
                        if (!document.execCommand("copy")) throw new Error("copy command unavailable");
                    }
                } else {
                    editor.focus();
                    editor.select();
                    if (!document.execCommand("copy")) throw new Error("copy command unavailable");
                }
                dispatch("copy-status", { status: "Copied versioned snippet JSON. Placeholder values and credentials are not included." });
            } catch {
                dispatch("copy-status", { status: "Clipboard access failed. Select the snippet JSON and use the browser copy command." });
            }
        });
        button("kwing-command-snippet-review-import", () => dispatch("transfer-review", {
            json: value("kwing-command-snippet-transfer-json"),
            replaceMatching: element("kwing-command-snippet-replace-matching")?.checked ?? false,
        }));
        button("kwing-command-snippet-apply-import", () => dispatch("transfer-apply", {
            json: value("kwing-command-snippet-transfer-json"),
            replaceMatching: element("kwing-command-snippet-replace-matching")?.checked ?? false,
        }));
        panel.addEventListener("keydown", event => trapDialogKeys(event, panel, () => {
            commandDraftDeletePending = "";
            dispatch("close");
        }));

        const list = element("kwing-command-snippet-list");
        if (!list) return;
        list.addEventListener("click", event => {
            const target = event.target?.closest?.("button[data-command-snippet]");
            if (!target) return;
            const name = target.dataset.commandSnippet;
            if (target.dataset.commandDelete === "true") {
                if (commandDraftDeletePending !== name) {
                    commandDraftDeletePending = name;
                    target.textContent = "Confirm";
                    const status = element("kwing-command-draft-status");
                    if (status) status.textContent = `Select Confirm to remove ${name}.`;
                    dispatch("remove", { name });
                    return;
                }
                commandDraftDeletePending = "";
                dispatch("remove", { name });
                return;
            }
            dispatch("load", { name });
        });
    }

    export function updateCommandDraftControls(visible, sessionActive, activeSessionPrivate, name, text, group, tags, query, statusText, preview, previewValid, hasSecret, secretsRevealed, rawAccepted, snippetsJson, parametersJson, secretContextId, transferJson, replaceMatching, importReady) {
        const panel = document.getElementById("kwing-command-draft-panel");
        if (!panel) return;
        const dispatch = (eventName, detail = {}) => window.dispatchEvent(
            new CustomEvent(`kwing-connection-command-${eventName}`, { detail })
        );
        const wasVisible = panel.dataset.visible === "true";
        panel.hidden = !visible;
        panel.dataset.visible = visible ? "true" : "false";
        const setUnlessFocused = (id, next) => {
            const target = document.getElementById(id);
            if (target && document.activeElement !== target && target.value !== next) target.value = next;
        };
        setUnlessFocused("kwing-command-draft-search", query);
        setUnlessFocused("kwing-command-snippet-name", name);
        setUnlessFocused("kwing-command-snippet-group", group);
        setUnlessFocused("kwing-command-snippet-tags", tags);
        setUnlessFocused("kwing-command-draft-editor", text);
        setUnlessFocused("kwing-command-draft-preview", preview);
        setUnlessFocused("kwing-command-snippet-transfer-json", transferJson);
        const status = document.getElementById("kwing-command-draft-status");
        if (status && status.textContent !== statusText) status.textContent = statusText;
        const raw = document.getElementById("kwing-command-draft-raw");
        if (raw && raw.checked !== rawAccepted) raw.checked = rawAccepted;
        const reveal = document.getElementById("kwing-command-draft-reveal-secret");
        const wasSecretsRevealed = panel.dataset.secretsRevealed === "true";
        panel.dataset.secretsRevealed = secretsRevealed ? "true" : "false";
        const previousSecretContext = panel.dataset.secretContextId;
        const currentSecretContext = String(secretContextId);
        const secretContextWasInvalidated = previousSecretContext !== undefined
            && previousSecretContext !== "-1"
            && previousSecretContext !== currentSecretContext;
        panel.dataset.secretContextId = currentSecretContext;
        if (reveal) {
            reveal.disabled = !hasSecret || !activeSessionPrivate;
            if (reveal.checked !== secretsRevealed) reveal.checked = secretsRevealed;
        }
        const paste = document.getElementById("kwing-command-draft-paste");
        const copy = document.getElementById("kwing-command-draft-copy");
        if (paste) paste.disabled = !previewValid || !sessionActive;
        if (copy) copy.disabled = !previewValid || hasSecret;
        const replaceSnippets = document.getElementById("kwing-command-snippet-replace-matching");
        if (replaceSnippets && replaceSnippets.checked !== replaceMatching) replaceSnippets.checked = replaceMatching;
        const copySnippetJson = document.getElementById("kwing-command-snippet-copy-json");
        const reviewSnippetImport = document.getElementById("kwing-command-snippet-review-import");
        const applySnippetImport = document.getElementById("kwing-command-snippet-apply-import");
        if (copySnippetJson) copySnippetJson.disabled = !transferJson;
        if (reviewSnippetImport) reviewSnippetImport.disabled = !transferJson;
        if (applySnippetImport) applySnippetImport.disabled = !importReady;
        const list = document.getElementById("kwing-command-snippet-list");
        if (list && list.dataset.snippets !== snippetsJson) {
            list.dataset.snippets = snippetsJson;
            commandDraftDeletePending = "";
            while (list.firstChild) list.removeChild(list.firstChild);
            let snippets = [];
            try { snippets = JSON.parse(snippetsJson); } catch { snippets = []; }
            for (const snippet of snippets) {
                if (!snippet || typeof snippet.name !== "string") continue;
                const row = document.createElement("div");
                row.className = "draft-snippet-row";
                row.setAttribute("role", "listitem");
                const load = document.createElement("button");
                load.type = "button";
                load.className = "draft-snippet-name";
                load.dataset.commandSnippet = snippet.name;
                load.textContent = snippet.group ? `${snippet.name} · ${snippet.group}` : snippet.name;
                const remove = document.createElement("button");
                remove.type = "button";
                remove.dataset.commandSnippet = snippet.name;
                remove.dataset.commandDelete = "true";
                remove.setAttribute("aria-label", `Remove saved snippet ${snippet.name}`);
                remove.textContent = "×";
                row.append(load, remove);
                list.appendChild(row);
            }
            if (!snippets.length) {
                const empty = document.createElement("p");
                empty.textContent = query ? "No saved snippets match this search." : "No saved snippets yet.";
                list.appendChild(empty);
            }
        }
        const parameters = document.getElementById("kwing-command-draft-parameters");
        if (parameters) {
            let rows = [];
            try { rows = JSON.parse(parametersJson); } catch { rows = []; }
            const shape = JSON.stringify(rows.map(row => [row.name, row.kind, row.choices]));
            if (parameters.dataset.shape !== shape) {
                parameters.dataset.shape = shape;
                while (parameters.firstChild) parameters.removeChild(parameters.firstChild);
                for (const [index, parameter] of rows.entries()) {
                    const row = document.createElement("div");
                    row.className = "draft-parameter-row";
                    const label = document.createElement("label");
                    label.textContent = `${parameter.name} · ${parameter.kind}`;
                    const input = document.createElement("input");
                    input.id = `kwing-command-draft-parameter-${index}`;
                    input.type = parameter.kind === "secret" ? "password" : "text";
                    input.autocomplete = "off";
                    input.autocapitalize = "off";
                    input.autocorrect = "off";
                    input.setAttribute("aria-label", parameter.kind === "secret"
                        ? `Secret value for ${parameter.name}. Not saved in the snippet.`
                        : `Value for ${parameter.name} (${parameter.kind})`);
                    if (parameter.kind === "choice") input.placeholder = `Choose one: ${parameter.choices}`;
                    if (parameter.kind !== "secret") input.value = parameter.value || "";
                    input.addEventListener("input", () => dispatch("parameter", { index, value: input.value }));
                    label.appendChild(input);
                    row.appendChild(label);
                    parameters.appendChild(row);
                }
            } else {
                for (const [index, parameter] of rows.entries()) {
                    const input = document.getElementById(`kwing-command-draft-parameter-${index}`);
                    if (input && parameter.kind === "secret"
                        && (!activeSessionPrivate || secretContextWasInvalidated
                            || wasSecretsRevealed && !secretsRevealed)) {
                        input.value = "";
                    }
                    if (input && parameter.kind !== "secret" && document.activeElement !== input) {
                        input.value = parameter.value || "";
                    }
                }
            }
        }
        if (visible && !wasVisible) focus("kwing-command-draft-search");
        else if (!visible && wasVisible) focusTerminalReturn();
    }

    export function installConnectionActionEvents(callback) {
        for (const name of ["open", "reconnect-ssh", "cancel", "submit", "field-update", "lookup-host-key", "disconnect-request", "session-private-toggle", "keep", "confirm-disconnect", "authentication-submit", "authentication-cancel", "history-page", "review-open", "search-open", "search-close", "search-query", "search-next", "zoom", "terminal-text", "terminal-paste", "terminal-image", "terminal-key", "terminal-key-repeat", "terminal-key-release", "quick-select-open", "quick-select-close", "quick-select-current", "quick-select-batch", "quick-select-open-link", "quick-select-url-action", "quick-select-link-cancel", "quick-select-link-confirm", "profile-load", "profile-save", "profile-remove", "profile-export", "profile-transfer-update", "profile-import", "command-open", "command-search", "command-edit", "command-raw", "command-reveal", "command-save", "command-review", "command-parameter", "command-load", "command-remove", "command-paste", "command-close", "command-copy-status", "command-transfer-edit", "command-transfer-replace", "command-transfer-export", "command-transfer-review", "command-transfer-apply"]) {
            window.addEventListener(`kwing-connection-${name}`, callback);
        }
    }

    export function updateConnectionControls(panelVisible, connecting, sessionActive, disconnectReview, reviewVisible, status, portError, sessionTitle, host, port, username, fingerprint, gatewayUrl, keyboardInteractive, authenticationVisible, authenticationName, authenticationInstructions, authenticationPrompt, authenticationEcho, searchVisible, searchQuery, searchStatus, profilesJson = "[]", selectedProfile = "", profileTransferJson = "", activeSessionPrivate = false, sshPrivateSession = false, commandDraftVisible = false, multiplexerEnabled = false, multiplexerProvider = "tmux", multiplexerSession = "", multiplexerCommand = "", reconnectAvailable = false, activeSessionId = "", quickSelectVisible = false, quickSelectAvailable = false, quickSelectIncludeWords = false, quickSelectTargetsJson = "[]", quickSelectCurrentIndex = -1, quickSelectSessionId = "", quickSelectRevision = "", linkReviewVisible = false, terminalLinkUrl = "", quickSelectActionNamesJson = "[]") {
        const panel = document.getElementById("kwing-connection-panel");
        const disconnectPanel = document.getElementById("kwing-disconnect-panel");
        const authenticationPanel = document.getElementById("kwing-authentication-panel");
        const wasPanelVisible = panel && panel.dataset.visible === "true";
        const wasDisconnectReview = disconnectPanel && disconnectPanel.dataset.visible === "true";
        const wasAuthenticationVisible = authenticationPanel && authenticationPanel.dataset.visible === "true";
        const open = document.getElementById("kwing-open-connection");
        const reconnect = document.getElementById("kwing-reconnect-ssh");
        const cancel = document.getElementById("kwing-cancel-connection");
        const disconnect = document.getElementById("kwing-request-disconnect");
        const privateToggle = document.getElementById("kwing-toggle-private-session");
        const submit = document.getElementById("kwing-submit-connection");
        const keyboardInteractiveInput = document.getElementById("kwing-ssh-keyboard-interactive");
        const privateSessionInput = document.getElementById("kwing-ssh-private-session");
        const saveProfile = document.getElementById("kwing-save-profile");
        const passwordInput = document.getElementById("kwing-ssh-password");
        const multiplexerToggle = document.getElementById("kwing-ssh-multiplexer-enabled");
        const multiplexerProviderInput = document.getElementById("kwing-ssh-multiplexer-provider");
        const multiplexerSessionInput = document.getElementById("kwing-ssh-multiplexer-session");
        const multiplexerCommandInput = document.getElementById("kwing-ssh-multiplexer-command");
        const multiplexerStatus = document.getElementById("kwing-ssh-multiplexer-status");
        const privateSessionLabel = document.getElementById("kwing-ssh-private-session");
        const muxProviderLabel = document.getElementById("kwing-ssh-multiplexer-provider-label");
        const muxSessionLabel = document.getElementById("kwing-ssh-multiplexer-session-label");
        const effectiveSshPrivateSession = sshPrivateSession || multiplexerEnabled;
        if (multiplexerToggle && multiplexerToggle.checked !== multiplexerEnabled) multiplexerToggle.checked = multiplexerEnabled;
        if (multiplexerProviderInput && multiplexerProviderInput.value !== multiplexerProvider) multiplexerProviderInput.value = multiplexerProvider;
        if (multiplexerSessionInput && multiplexerSessionInput.value !== multiplexerSession && document.activeElement !== multiplexerSessionInput) multiplexerSessionInput.value = multiplexerSession;
        if (multiplexerCommandInput) multiplexerCommandInput.value = multiplexerCommand;
        if (muxProviderLabel) muxProviderLabel.hidden = !multiplexerEnabled;
        if (muxSessionLabel) muxSessionLabel.hidden = !multiplexerEnabled;
        if (privateSessionLabel) privateSessionLabel.disabled = multiplexerEnabled;
        if (multiplexerStatus) multiplexerStatus.textContent = multiplexerEnabled
            ? (multiplexerCommand ? `After login, send this command once: ${multiplexerCommand}` : "Use a valid session name with letters, numbers, dots, underscores or hyphens.")
            : "";
        if (keyboardInteractiveInput && keyboardInteractiveInput.checked !== keyboardInteractive) {
            keyboardInteractiveInput.checked = keyboardInteractive;
        }
        const passwordLabel = passwordInput?.closest("label");
        if (passwordLabel) passwordLabel.hidden = keyboardInteractive;
        if (privateSessionInput && privateSessionInput.checked !== effectiveSshPrivateSession) {
            privateSessionInput.checked = effectiveSshPrivateSession;
        }
        if (saveProfile) saveProfile.disabled = effectiveSshPrivateSession || activeSessionPrivate;
        const modalVisible = panelVisible || disconnectReview || reviewVisible || authenticationVisible || commandDraftVisible || quickSelectVisible || linkReviewVisible;
        const backdrop = document.getElementById("kwing-modal-backdrop");
        const controls = document.getElementById("kwing-browser-controls");
        const canvas = document.getElementById("canvas");
        const transcript = document.getElementById("kwing-terminal-transcript");
        const searchPanel = document.getElementById("kwing-terminal-search");
        const terminalInputPanel = document.getElementById("kwing-terminal-input-panel");
        if (terminalInputPanel) terminalInputPanel.dataset.sessionId = String(activeSessionId);
        const openTerminalInput = document.getElementById("kwing-open-terminal-input");
        const searchInput = document.getElementById("kwing-search-query");
        const searchStatusElement = document.getElementById("kwing-search-status");
        const sessionStatusElement = document.getElementById("kwing-session-status");
        const quickSelectPanel = document.getElementById("kwing-quick-select-panel");
        const quickSelectLinkPanel = document.getElementById("kwing-quick-select-link-panel");
        const quickSelectOpen = document.getElementById("kwing-open-quick-select");
        const quickSelectWordsOpen = document.getElementById("kwing-open-quick-select-words");
        const quickSelectUrlAction = document.getElementById("kwing-quick-select-url-action");
        const quickSelectUrlActionButton = document.getElementById("kwing-quick-select-url-action-review");
        const wasQuickSelectVisible = quickSelectPanel && quickSelectPanel.dataset.visible === "true";
        const wasQuickSelectLinkVisible = quickSelectLinkPanel && quickSelectLinkPanel.dataset.visible === "true";
        const profileSelect = document.getElementById("kwing-connection-profile");
        const removeProfile = document.getElementById("kwing-remove-profile");
        const profileTransfer = document.getElementById("kwing-profile-transfer-json");
        const profileChanged = panel && panel.dataset.profile !== selectedProfile;
        if (profileSelect && profileSelect.dataset.profiles !== profilesJson) {
            let profiles = [];
            try { profiles = JSON.parse(profilesJson); } catch { profiles = []; }
            while (profileSelect.firstChild) profileSelect.removeChild(profileSelect.firstChild);
            const empty = document.createElement("option");
            empty.value = "";
            empty.textContent = "Saved connection profiles";
            profileSelect.appendChild(empty);
            for (const profile of profiles) {
                if (!profile || typeof profile.name !== "string") continue;
                const option = document.createElement("option");
                option.value = profile.name;
                option.textContent = profile.name;
                profileSelect.appendChild(option);
            }
            profileSelect.dataset.profiles = profilesJson;
        }
        if (profileSelect && profileSelect.value !== selectedProfile) profileSelect.value = selectedProfile;
        if (removeProfile) removeProfile.disabled = !selectedProfile;
        if (profileTransfer && profileTransfer.value !== profileTransferJson) profileTransfer.value = profileTransferJson;
        if (panel) panel.dataset.profile = selectedProfile;
        if (quickSelectOpen) quickSelectOpen.disabled = !quickSelectAvailable || modalVisible;
        if (quickSelectWordsOpen) quickSelectWordsOpen.disabled = !quickSelectAvailable || modalVisible;
        if (quickSelectPanel) {
            quickSelectPanel.hidden = !quickSelectVisible;
            quickSelectPanel.inert = !quickSelectVisible;
            quickSelectPanel.dataset.visible = quickSelectVisible ? "true" : "false";
            quickSelectPanel.dataset.currentIndex = String(quickSelectCurrentIndex);
            quickSelectPanel.dataset.sessionId = quickSelectSessionId;
            quickSelectPanel.dataset.revision = quickSelectRevision;
            quickSelectPanel.dataset.includeWords = quickSelectIncludeWords ? "true" : "false";
            if (quickSelectUrlAction && quickSelectUrlAction.dataset.actions !== quickSelectActionNamesJson) {
                let actionNames = [];
                try { actionNames = JSON.parse(quickSelectActionNamesJson); } catch { actionNames = []; }
                while (quickSelectUrlAction.firstChild) quickSelectUrlAction.removeChild(quickSelectUrlAction.firstChild);
                if (Array.isArray(actionNames)) {
                    for (const [index, name] of actionNames.entries()) {
                        if (typeof name !== "string") continue;
                        const option = document.createElement("option");
                        option.value = String(index);
                        option.textContent = name;
                        quickSelectUrlAction.appendChild(option);
                    }
                }
                quickSelectUrlAction.dataset.actions = quickSelectActionNamesJson;
            }
            const quickSelectActionLabel = quickSelectUrlAction?.closest("label");
            const quickSelectActionRow = quickSelectUrlAction?.closest(".quick-select-actions");
            const hasQuickSelectActions = Boolean(quickSelectUrlAction?.options.length);
            if (quickSelectActionLabel) quickSelectActionLabel.hidden = !hasQuickSelectActions;
            if (quickSelectActionRow) quickSelectActionRow.hidden = !hasQuickSelectActions;
            if (quickSelectUrlActionButton) {
                quickSelectUrlActionButton.hidden = !hasQuickSelectActions;
                quickSelectUrlActionButton.disabled = !quickSelectVisible || quickSelectCurrentIndex < 0
                    || !hasQuickSelectActions;
            }
            if (quickSelectVisible && !wasQuickSelectVisible) {
                const joiner = document.getElementById("kwing-quick-select-joiner");
                const selectedIndex = document.getElementById("kwing-quick-select-index");
                const trailingSpace = document.getElementById("kwing-quick-select-trailing-space");
                const kind = document.getElementById("kwing-quick-select-kind");
                const filter = document.getElementById("kwing-quick-select-filter");
                if (joiner) joiner.value = "newline";
                if (selectedIndex) selectedIndex.value = "1";
                if (trailingSpace) trailingSpace.value = "auto";
                if (kind) kind.value = "all";
                if (filter) filter.value = "";
                if (quickSelectUrlAction) quickSelectUrlAction.selectedIndex = 0;
            }
            renderQuickSelectTargets(quickSelectTargetsJson);
            filterQuickSelectTargets();
            updateQuickSelectSelection();
            if (quickSelectVisible && !wasQuickSelectVisible) {
                focus("kwing-quick-select-filter");
            } else if (!quickSelectVisible && wasQuickSelectVisible && !linkReviewVisible) {
                focusTerminalReturn();
            }
        }
        if (quickSelectLinkPanel) {
            quickSelectLinkPanel.hidden = !linkReviewVisible;
            quickSelectLinkPanel.inert = !linkReviewVisible;
            quickSelectLinkPanel.dataset.visible = linkReviewVisible ? "true" : "false";
            const url = document.getElementById("kwing-quick-select-link-url");
            if (url && url.textContent !== terminalLinkUrl) url.textContent = terminalLinkUrl;
            if (linkReviewVisible && !wasQuickSelectLinkVisible) focus("kwing-quick-select-link-confirm");
            else if (!linkReviewVisible && wasQuickSelectLinkVisible && !quickSelectVisible) focusTerminalReturn();
        }
        if (backdrop) backdrop.hidden = !modalVisible;
        if (controls) controls.inert = modalVisible;
        if (canvas) canvas.inert = modalVisible;
        if (transcript) transcript.inert = modalVisible;
        if (terminalInputPanel) {
            const inputWasOpen = terminalInputPanel.dataset.open === "true";
            if (!sessionActive || modalVisible) {
                terminalInputPanel.dataset.open = "false";
                setValue("kwing-terminal-input", "");
            }
            const inputOpen = terminalInputPanel.dataset.open === "true" && sessionActive && !modalVisible;
            terminalInputPanel.hidden = !inputOpen;
            terminalInputPanel.inert = !sessionActive || modalVisible;
            if (inputWasOpen && !inputOpen && !modalVisible) focusTerminalReturn();
        }
        if (searchPanel) {
            searchPanel.hidden = !searchVisible;
            searchPanel.inert = modalVisible;
            const wasSearchVisible = searchPanel.dataset.visible === "true";
            searchPanel.dataset.visible = searchVisible ? "true" : "false";
            if (searchInput && searchInput.value !== searchQuery) searchInput.value = searchQuery;
            if (searchVisible && !wasSearchVisible) {
                focus("kwing-search-query");
                if (searchInput) searchInput.select();
            } else if (!searchVisible && wasSearchVisible && !modalVisible) {
                focusTerminalReturn();
            }
        }
        if (searchStatusElement) searchStatusElement.textContent = searchStatus;
        if (open) open.hidden = connecting || sessionActive;
        if (reconnect) reconnect.hidden = !reconnectAvailable;
        if (openTerminalInput) openTerminalInput.hidden = !sessionActive;
        if (cancel) cancel.hidden = !connecting;
        if (disconnect) disconnect.hidden = !sessionActive;
        if (privateToggle) {
            privateToggle.hidden = !sessionActive;
            privateToggle.textContent = activeSessionPrivate ? "Private session" : "Mark session private";
            privateToggle.setAttribute("aria-pressed", String(activeSessionPrivate));
        }
        const replaceSession = document.getElementById("kwing-ssh-session-replace");
        if (submit) submit.disabled = connecting || (sessionActive && !replaceSession?.checked) || (multiplexerEnabled && !multiplexerCommand);
        if (sessionStatusElement) {
            const sessionStatus = connecting
                ? "Connecting through secure gateway…"
                : sessionActive
                    ? `Connected: ${sessionTitle}`
                    : status;
            const privateStatus = activeSessionPrivate ? " · Private session; session-specific details are not saved" : "";
            const announcedStatus = `${sessionStatus}${privateStatus}`;
            if (sessionStatusElement.textContent !== announcedStatus) sessionStatusElement.textContent = announcedStatus;
        }
        if (panel) {
            panel.hidden = !panelVisible;
            panel.dataset.visible = panelVisible ? "true" : "false";
            if (panelVisible && (!wasPanelVisible || profileChanged)) {
                if (selectedProfile || !wasPanelVisible) {
                    setValue("kwing-gateway-url", gatewayUrl);
                    setValue("kwing-ssh-host", host);
                    setValue("kwing-ssh-port", port);
                    setValue("kwing-ssh-user", username);
                    setValue("kwing-ssh-fingerprint", fingerprint);
                }
                setValue("kwing-profile-name", selectedProfile);
                setValue("kwing-gateway-token", "");
                setValue("kwing-ssh-password", "");
                if (!wasPanelVisible) focus("kwing-ssh-host");
            } else if (!panelVisible && wasPanelVisible) {
                setValue("kwing-gateway-token", "");
                setValue("kwing-ssh-password", "");
                if (!disconnectReview) focusTerminalReturn();
            }
            const statusElement = document.getElementById("kwing-connection-status");
            if (statusElement) statusElement.textContent = portError ? "Enter an SSH port from 1 to 65535." : status;
        }
        if (disconnectPanel) {
            disconnectPanel.hidden = !disconnectReview;
            disconnectPanel.dataset.visible = disconnectReview ? "true" : "false";
            const title = document.getElementById("kwing-disconnect-session");
            if (title) title.textContent = sessionTitle;
            if (disconnectReview && !wasDisconnectReview) focus("kwing-keep-session");
            if (!disconnectReview && wasDisconnectReview && !panelVisible) focusTerminalReturn();
        }
        if (authenticationPanel) {
            authenticationPanel.hidden = !authenticationVisible;
            authenticationPanel.dataset.visible = authenticationVisible ? "true" : "false";
            const title = document.getElementById("kwing-authentication-name");
            const instructions = document.getElementById("kwing-authentication-instructions");
            const responseLabel = document.getElementById("kwing-authentication-response-label");
            const response = document.getElementById("kwing-authentication-response");
            const promptKey = JSON.stringify([authenticationName, authenticationInstructions, authenticationPrompt, authenticationEcho]);
            const promptChanged = authenticationPanel.dataset.prompt !== promptKey;
            if (title) title.textContent = authenticationName || "Additional SSH authentication";
            if (instructions) instructions.textContent = authenticationInstructions || authenticationPrompt;
            if (responseLabel) {
                responseLabel.textContent = authenticationPrompt || "Authentication response";
                responseLabel.htmlFor = "kwing-authentication-response";
            }
            if (response) response.type = authenticationEcho ? "text" : "password";
            if (promptChanged) {
                authenticationPanel.dataset.prompt = promptKey;
                if (response) response.value = "";
            }
            if (authenticationVisible && (!wasAuthenticationVisible || promptChanged) && response) {
                response.focus();
            } else if (!authenticationVisible && wasAuthenticationVisible && response) {
                response.value = "";
                if (!panelVisible && !disconnectReview && !reviewVisible) focusTerminalReturn();
            }
        }
    }

    export function setSavedHostKey(fingerprint, status) {
        setValue("kwing-ssh-fingerprint", fingerprint);
        const statusElement = document.getElementById("kwing-connection-status");
        if (statusElement) statusElement.textContent = status;
    }

    function value(id) {
        const element = document.getElementById(id);
        return element ? element.value : "";
    }

    function setValue(id, text) {
        const element = document.getElementById(id);
        if (element) element.value = text;
    }

    function renderQuickSelectTargets(targetsJson) {
        const list = document.getElementById("kwing-quick-select-targets");
        if (!list || list.dataset.targets === targetsJson) return;
        const selected = new Set(Array.from(
            list.querySelectorAll("input[type=checkbox]:checked"),
            checkbox => checkbox.dataset.index,
        ));
        let targets = [];
        try { targets = JSON.parse(targetsJson); } catch { targets = []; }
        if (!Array.isArray(targets)) targets = [];
        while (list.firstChild) list.removeChild(list.firstChild);
        for (const target of targets) {
            if (!target || !Number.isInteger(target.index) || typeof target.text !== "string") continue;
            const row = document.createElement("div");
            row.className = "quick-select-row";
            row.setAttribute("role", "listitem");
            row.dataset.index = String(target.index);
            row.dataset.hint = typeof target.hint === "string" ? target.hint : "";
            row.dataset.kind = typeof target.kind === "string" ? target.kind : "";
            row.dataset.search = `${target.hint || ""} ${target.text} ${target.kind || ""}`.toLocaleLowerCase();
            row.dataset.text = target.text;
            row.dataset.url = typeof target.url === "string" ? target.url : "";

            const label = document.createElement("label");
            label.className = "quick-select-include";
            const checkbox = document.createElement("input");
            checkbox.type = "checkbox";
            checkbox.dataset.index = String(target.index);
            checkbox.setAttribute("aria-label", `Include target in batch: ${target.text}`);
            checkbox.checked = selected.has(String(target.index));
            const hint = document.createElement("span");
            hint.textContent = `${target.hint || ""} · ${target.kind || "text"}`;
            label.append(checkbox, hint);

            const choose = document.createElement("button");
            choose.type = "button";
            choose.dataset.index = String(target.index);
            choose.textContent = target.text;
            choose.setAttribute("aria-label", `Select Quick Select target ${target.hint || ""}: ${target.text}`);
            row.append(label, choose);
            list.appendChild(row);
        }
        list.dataset.targets = targetsJson;
        filterQuickSelectTargets();
    }

    function filterQuickSelectTargets() {
        const list = document.getElementById("kwing-quick-select-targets");
        const filter = document.getElementById("kwing-quick-select-filter");
        if (!list) return;
        const query = (filter?.value || "").toLocaleLowerCase();
        const kind = value("kwing-quick-select-kind") || "all";
        for (const row of list.querySelectorAll(".quick-select-row")) {
            row.hidden = (kind !== "all" && row.dataset.kind !== kind)
                || (query.length > 0 && !row.dataset.search.includes(query));
        }
    }

    function updateQuickSelectSelection() {
        const panel = document.getElementById("kwing-quick-select-panel");
        const list = document.getElementById("kwing-quick-select-targets");
        if (!panel || !list) return;
        const selected = list.querySelectorAll("input[type=checkbox]:checked");
        const currentIndex = Number(panel.dataset.currentIndex ?? -1);
        let current = null;
        for (const row of list.querySelectorAll(".quick-select-row")) {
            const isCurrent = Number(row.dataset.index) === currentIndex;
            row.setAttribute("aria-current", isCurrent ? "true" : "false");
            if (isCurrent) current = row;
        }
        const currentCopy = document.getElementById("kwing-quick-select-copy-current");
        const selectedCopy = document.getElementById("kwing-quick-select-copy-selected");
        const insert = document.getElementById("kwing-quick-select-insert-selected");
        const openLink = document.getElementById("kwing-quick-select-open-link");
        const preview = document.getElementById("kwing-quick-select-preview");
        const count = document.getElementById("kwing-quick-select-selected-count");
        const joiner = document.getElementById("kwing-quick-select-joiner");
        const selectedIndex = document.getElementById("kwing-quick-select-index");
        const selectedIndexLabel = document.getElementById("kwing-quick-select-index-label");
        const trailingSpace = document.getElementById("kwing-quick-select-trailing-space");
        if (currentCopy) currentCopy.disabled = !current;
        if (selectedCopy) selectedCopy.disabled = selected.length === 0;
        if (insert) insert.disabled = selected.length === 0;
        if (openLink) openLink.hidden = !current || !current.dataset.url;
        if (preview && document.activeElement !== preview) preview.value = current?.dataset.text || "";
        if (count) count.textContent = selected.length === 0
            ? "Choose a target or include up to 64 targets in a batch."
            : `${selected.length} target${selected.length === 1 ? "" : "s"} selected`;
        if (joiner?.parentElement) joiner.parentElement.hidden = selected.length < 2;
        if (selectedIndex) {
            selectedIndex.max = String(Math.max(1, selected.length));
            const value = Number(selectedIndex.value);
            selectedIndex.value = String(Math.min(Math.max(1, Number.isInteger(value) ? value : 1), Math.max(1, selected.length)));
        }
        if (selectedIndexLabel) selectedIndexLabel.hidden = selected.length < 2 || joiner?.value !== "index";
        if (trailingSpace?.parentElement) trailingSpace.parentElement.hidden = selected.length === 0;
    }

    function focus(id) {
        const element = document.getElementById(id);
        if (element && element.focus) element.focus();
    }

    function trapDialogKeys(event, panel, close) {
        if (event.key === "Escape") {
            event.preventDefault();
            close();
        } else if (event.key === "Tab") {
            const focusable = Array.from(panel.querySelectorAll("input:not(:disabled), select:not(:disabled), textarea:not(:disabled), button:not(:disabled)"));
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

    #[wasm_bindgen(js_name = installConnectionControls)]
    fn install_connection_controls();

    #[wasm_bindgen(js_name = installCommandDraftControls)]
    fn install_command_draft_controls();

    #[wasm_bindgen(js_name = installConnectionActionEvents)]
    fn install_connection_action_events(callback: &js_sys::Function);

    #[wasm_bindgen(js_name = updateConnectionControls)]
    fn update_connection_controls(
        panel_visible: bool,
        connecting: bool,
        session_active: bool,
        disconnect_review: bool,
        review_visible: bool,
        status: &str,
        port_error: bool,
        session_title: &str,
        host: &str,
        port: &str,
        username: &str,
        fingerprint: &str,
        gateway_url: &str,
        keyboard_interactive: bool,
        authentication_visible: bool,
        authentication_name: &str,
        authentication_instructions: &str,
        authentication_prompt: &str,
        authentication_echo: bool,
        search_visible: bool,
        search_query: &str,
        search_status: &str,
        profiles_json: &str,
        selected_profile: &str,
        profile_transfer_json: &str,
        active_session_private: bool,
        ssh_private_session: bool,
        command_draft_visible: bool,
        multiplexer_enabled: bool,
        multiplexer_provider: &str,
        multiplexer_session: &str,
        multiplexer_command: &str,
        reconnect_available: bool,
        active_session_id: &str,
        quick_select_visible: bool,
        quick_select_available: bool,
        quick_select_include_words: bool,
        quick_select_targets_json: &str,
        quick_select_current_index: i32,
        quick_select_session_id: &str,
        quick_select_revision: &str,
        link_review_visible: bool,
        terminal_link_url: &str,
        quick_select_action_names_json: &str,
    );

    #[wasm_bindgen(js_name = updateCommandDraftControls)]
    fn update_command_draft_controls(
        visible: bool,
        session_active: bool,
        active_session_private: bool,
        name: &str,
        text: &str,
        group: &str,
        tags: &str,
        query: &str,
        status: &str,
        preview: &str,
        preview_valid: bool,
        has_secret: bool,
        secrets_revealed: bool,
        raw_accepted: bool,
        snippets_json: &str,
        parameters_json: &str,
        secret_context_id: i32,
        transfer_json: &str,
        replace_matching: bool,
        import_ready: bool,
    );

    #[wasm_bindgen(js_name = setSavedHostKey)]
    fn set_saved_host_key(fingerprint: &str, status: &str);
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

pub fn install_connection_events(window: &super::MainWindow) {
    install_connection_controls();
    install_command_draft_controls();
    let weak_window = window.as_weak();
    let callback = Closure::<dyn FnMut(web_sys::Event)>::new(move |event: web_sys::Event| {
        let Some(window) = weak_window.upgrade() else {
            return;
        };
        match event.type_().as_str() {
            "kwing-connection-open" => window.invoke_open_panel(),
            "kwing-connection-reconnect-ssh" => window.invoke_request_ssh_reconnect(),
            "kwing-connection-cancel" => window.invoke_cancel_panel(),
            "kwing-connection-authentication-cancel" => window.invoke_cancel_ssh_authentication(),
            "kwing-connection-authentication-submit" => {
                let response = js_sys::Reflect::get(&event, &"detail".into())
                    .ok()
                    .and_then(|detail| js_sys::Reflect::get(&detail, &"response".into()).ok())
                    .and_then(|value| value.as_string())
                    .unwrap_or_default();
                window.invoke_submit_ssh_authentication(response.into());
            }
            "kwing-connection-search-open" => window.invoke_open_search(),
            "kwing-connection-search-close" => window.invoke_close_search(),
            "kwing-connection-review-open" => window.invoke_open_review(0, 0, 0, 0),
            "kwing-connection-quick-select-open" => {
                let include_words = js_sys::Reflect::get(&event, &"detail".into())
                    .ok()
                    .and_then(|detail| js_sys::Reflect::get(&detail, &"includeWords".into()).ok())
                    .and_then(|value| value.as_bool())
                    .unwrap_or(false);
                window.invoke_open_quick_select(include_words);
            }
            "kwing-connection-quick-select-close" => window.invoke_close_quick_select(),
            "kwing-connection-quick-select-current" => {
                let index = js_sys::Reflect::get(&event, &"detail".into())
                    .ok()
                    .and_then(|detail| js_sys::Reflect::get(&detail, &"index".into()).ok())
                    .and_then(|value| value.as_f64())
                    .map(|value| value as i32)
                    .unwrap_or(-1);
                if index >= 0 && index < window.get_quick_select_targets().row_count() as i32 {
                    window.set_quick_select_current_index(index);
                }
            }
            "kwing-connection-quick-select-batch" => {
                let Ok(detail) = js_sys::Reflect::get(&event, &"detail".into()) else {
                    return;
                };
                let string_field = |name: &str| {
                    js_sys::Reflect::get(&detail, &name.into())
                        .ok()
                        .and_then(|value| value.as_string())
                        .unwrap_or_default()
                };
                let bool_field = |name: &str| {
                    js_sys::Reflect::get(&detail, &name.into())
                        .ok()
                        .and_then(|value| value.as_bool())
                        .unwrap_or(false)
                };
                let indices = serde_json::from_str::<Vec<i32>>(&string_field("indicesJson"))
                    .unwrap_or_default();
                let session_id = string_field("sessionId").parse::<i32>().unwrap_or(-1);
                let revision = string_field("revision");
                let joiner = string_field("joiner");
                let selected_index = js_sys::Reflect::get(&detail, &"selectedIndex".into())
                    .ok()
                    .and_then(|value| value.as_f64())
                    .filter(|value| value.is_finite())
                    .map(|value| value as i32)
                    .unwrap_or(1);
                let trailing_space = string_field("trailingSpace");
                let include_words = bool_field("includeWords");
                let indices = std::rc::Rc::new(slint::VecModel::from(indices));
                let result = if session_id == window.get_quick_select_session_id()
                    && window
                        .invoke_quick_select_target_current(session_id, revision.clone().into())
                {
                    window.invoke_quick_select_batch(
                        session_id,
                        revision.into(),
                        indices.into(),
                        joiner.into(),
                        selected_index,
                        trailing_space.into(),
                        include_words,
                    )
                } else {
                    "".into()
                };
                let _ = js_sys::Reflect::set(
                    &detail,
                    &"result".into(),
                    &wasm_bindgen::JsValue::from_str(result.as_str()),
                );
            }
            "kwing-connection-quick-select-open-link" => {
                let Ok(detail) = js_sys::Reflect::get(&event, &"detail".into()) else {
                    return;
                };
                let index = js_sys::Reflect::get(&detail, &"index".into())
                    .ok()
                    .and_then(|value| value.as_f64())
                    .map(|value| value as usize);
                let session_id = js_sys::Reflect::get(&detail, &"sessionId".into())
                    .ok()
                    .and_then(|value| value.as_string())
                    .and_then(|value| value.parse::<i32>().ok());
                let revision = js_sys::Reflect::get(&detail, &"revision".into())
                    .ok()
                    .and_then(|value| value.as_string())
                    .unwrap_or_default();
                let target =
                    index.and_then(|index| window.get_quick_select_targets().row_data(index));
                if let (Some(session_id), Some(target)) = (session_id, target)
                    && session_id == window.get_quick_select_session_id()
                    && target.session_id == session_id
                    && target.revision == revision
                    && window.invoke_quick_select_target_current(session_id, revision.into())
                    && !target.url.is_empty()
                {
                    window.invoke_close_quick_select();
                    window.invoke_review_terminal_link(target.url);
                }
            }
            "kwing-connection-quick-select-url-action" => {
                let Ok(detail) = js_sys::Reflect::get(&event, &"detail".into()) else {
                    return;
                };
                let number_field = |name: &str| {
                    js_sys::Reflect::get(&detail, &name.into())
                        .ok()
                        .and_then(|value| value.as_f64())
                        .filter(|value| {
                            value.is_finite()
                                && value.fract() == 0.0
                                && *value >= i32::MIN as f64
                                && *value <= i32::MAX as f64
                        })
                        .map(|value| value as i32)
                        .unwrap_or(-1)
                };
                let bool_field = |name: &str| {
                    js_sys::Reflect::get(&detail, &name.into())
                        .ok()
                        .and_then(|value| value.as_bool())
                        .unwrap_or(false)
                };
                let session_id = js_sys::Reflect::get(&detail, &"sessionId".into())
                    .ok()
                    .and_then(|value| value.as_string())
                    .and_then(|value| value.parse::<i32>().ok());
                let revision = js_sys::Reflect::get(&detail, &"revision".into())
                    .ok()
                    .and_then(|value| value.as_string())
                    .unwrap_or_default();
                let target_index = number_field("index");
                let action_index = number_field("actionIndex");
                let include_words = bool_field("includeWords");
                let url = session_id
                    .filter(|session_id| {
                        *session_id == window.get_quick_select_session_id()
                            && target_index >= 0
                            && action_index >= 0
                            && window.invoke_quick_select_target_current(
                                *session_id,
                                revision.clone().into(),
                            )
                    })
                    .map(|session_id| {
                        window.invoke_resolve_quick_select_url_action(
                            session_id,
                            revision.into(),
                            target_index,
                            action_index,
                            include_words,
                        )
                    })
                    .unwrap_or_default();
                if url.is_empty() {
                    crate::set_status(
                        &window,
                        "Could not resolve this Quick Select action. Check the action and target."
                            .into(),
                    );
                } else {
                    window.invoke_close_quick_select();
                    window.invoke_review_terminal_link(url);
                }
            }
            "kwing-connection-quick-select-link-cancel" => window.invoke_dismiss_link_review(),
            "kwing-connection-quick-select-link-confirm" => {
                let url = window.get_terminal_link_url();
                if window.get_link_review_visible() && !url.is_empty() {
                    let opened = window.invoke_open_terminal_link(url);
                    crate::set_status(
                        &window,
                        if opened {
                            "Opened terminal link.".into()
                        } else {
                            "Could not open terminal link.".into()
                        },
                    );
                    window.invoke_dismiss_link_review();
                }
            }
            "kwing-connection-search-query" => {
                let Ok(detail) = js_sys::Reflect::get(&event, &"detail".into()) else {
                    return;
                };
                let query = js_sys::Reflect::get(&detail, &"query".into())
                    .ok()
                    .and_then(|value| value.as_string())
                    .unwrap_or_default();
                window.set_search_query(query.clone().into());
                window.invoke_search_terminal(query.into(), false);
            }
            "kwing-connection-history-page" => {
                let Ok(detail) = js_sys::Reflect::get(&event, &"detail".into()) else {
                    return;
                };
                let direction = js_sys::Reflect::get(&detail, &"direction".into())
                    .ok()
                    .and_then(|value| value.as_f64())
                    .map(|value| value as i32)
                    .unwrap_or_default();
                window.invoke_page_history(direction);
            }
            "kwing-connection-zoom" => {
                let Ok(detail) = js_sys::Reflect::get(&event, &"detail".into()) else {
                    return;
                };
                let step = js_sys::Reflect::get(&detail, &"step".into())
                    .ok()
                    .and_then(|value| value.as_f64())
                    .map(|value| value as f32)
                    .unwrap_or_default();
                window.invoke_zoom(step);
            }
            "kwing-connection-search-next" => {
                let Ok(detail) = js_sys::Reflect::get(&event, &"detail".into()) else {
                    return;
                };
                let backwards = js_sys::Reflect::get(&detail, &"backwards".into())
                    .ok()
                    .and_then(|value| value.as_bool())
                    .unwrap_or(false);
                window.invoke_search_terminal(window.get_search_query(), backwards);
            }
            "kwing-connection-terminal-text" => {
                let text = js_sys::Reflect::get(&event, &"detail".into())
                    .ok()
                    .and_then(|detail| js_sys::Reflect::get(&detail, &"text".into()).ok())
                    .and_then(|value| value.as_string())
                    .unwrap_or_default();
                if !text.is_empty() {
                    window.invoke_send_text(text.into());
                }
            }
            "kwing-connection-terminal-image" => {
                let status: String;
                if let Ok(detail) = js_sys::Reflect::get(&event, &"detail".into()) {
                    let target_id = js_sys::Reflect::get(&detail, &"sessionId".into())
                        .ok()
                        .and_then(|value| value.as_string())
                        .unwrap_or_default();
                    if target_id.is_empty()
                        || target_id != window.get_active_workspace_tab_id().to_string()
                    {
                        status = "The active terminal changed while the image was being selected. Select the image again.".to_owned();
                    } else if window.get_connection_panel_visible() || window.get_connecting() {
                        status = "Connect to a terminal before sending an image.".to_owned();
                    } else {
                        let encoded = js_sys::Reflect::get(&detail, &"base64".into())
                            .ok()
                            .and_then(|value| value.as_string())
                            .unwrap_or_default();
                        if encoded.is_empty() || encoded.len() > 1_000_000 {
                            status = "Choose a PNG image no larger than 700 KiB.".to_owned();
                        } else {
                            match BASE64.decode(encoded) {
                                Ok(bytes) => match crate::kitty_transmit::transmit_png(&bytes) {
                                    Ok((command, width, height)) => {
                                        window.invoke_send_text(command.into());
                                        status = if window.get_input_error().is_empty() {
                                            format!(
                                                "Sent {width} × {height} PNG image using Kitty graphics."
                                            )
                                        } else {
                                            window.get_input_error().to_string()
                                        };
                                    }
                                    Err(error) => status = error,
                                },
                                Err(_) => {
                                    status =
                                        "The selected PNG image could not be decoded.".to_owned()
                                }
                            }
                        }
                    }
                    let _ = js_sys::Reflect::set(&detail, &"status".into(), &status.into());
                }
            }
            "kwing-connection-terminal-paste" => {
                let text = js_sys::Reflect::get(&event, &"detail".into())
                    .ok()
                    .and_then(|detail| js_sys::Reflect::get(&detail, &"text".into()).ok())
                    .and_then(|value| value.as_string())
                    .unwrap_or_default();
                if !text.is_empty() {
                    window.invoke_request_terminal_paste(text.into());
                }
            }
            "kwing-connection-terminal-key"
            | "kwing-connection-terminal-key-repeat"
            | "kwing-connection-terminal-key-release" => {
                let Ok(detail) = js_sys::Reflect::get(&event, &"detail".into()) else {
                    return;
                };
                let string_field = |name: &str| {
                    js_sys::Reflect::get(&detail, &name.into())
                        .ok()
                        .and_then(|value| value.as_string())
                        .unwrap_or_default()
                };
                let bool_field = |name: &str| {
                    js_sys::Reflect::get(&detail, &name.into())
                        .ok()
                        .and_then(|value| value.as_bool())
                        .unwrap_or(false)
                };
                let text = string_field("text").into();
                let name = string_field("name").into();
                let control = bool_field("control");
                let alt = bool_field("alt");
                let shift = bool_field("shift");
                match event.type_().as_str() {
                    "kwing-connection-terminal-key-repeat" => {
                        window.invoke_send_key_repeat(text, name, control, alt, shift);
                    }
                    "kwing-connection-terminal-key-release" => {
                        window.invoke_send_key_release(text, name, control, alt, shift);
                    }
                    _ => window.invoke_send_key(text, name, control, alt, shift),
                }
            }
            "kwing-connection-profile-load" => {
                if let Ok(detail) = js_sys::Reflect::get(&event, &"detail".into())
                    && let Ok(name) = js_sys::Reflect::get(&detail, &"name".into())
                    && let Some(name) = name.as_string()
                {
                    window.invoke_load_profile(name.into());
                }
            }
            "kwing-connection-profile-save" => {
                let Ok(detail) = js_sys::Reflect::get(&event, &"detail".into()) else {
                    return;
                };
                let field = |name: &str| {
                    js_sys::Reflect::get(&detail, &name.into())
                        .ok()
                        .and_then(|value| value.as_string())
                        .unwrap_or_default()
                };
                window.invoke_save_profile(
                    field("name").into(),
                    field("host").into(),
                    field("port").into(),
                    field("username").into(),
                    field("fingerprint").into(),
                    field("gatewayUrl").into(),
                );
            }
            "kwing-connection-profile-remove" => {
                if let Ok(detail) = js_sys::Reflect::get(&event, &"detail".into())
                    && let Ok(name) = js_sys::Reflect::get(&detail, &"name".into())
                    && let Some(name) = name.as_string()
                {
                    window.invoke_remove_profile(name.into());
                }
            }
            "kwing-connection-profile-export" => {
                let json = window.invoke_export_profiles();
                window.set_profile_transfer_json(json);
            }
            "kwing-connection-profile-transfer-update" => {
                let Ok(detail) = js_sys::Reflect::get(&event, &"detail".into()) else {
                    return;
                };
                let json = js_sys::Reflect::get(&detail, &"json".into())
                    .ok()
                    .and_then(|value| value.as_string())
                    .unwrap_or_default();
                window.set_profile_transfer_json(json.into());
            }
            "kwing-connection-profile-import" => {
                let Ok(detail) = js_sys::Reflect::get(&event, &"detail".into()) else {
                    return;
                };
                let json = js_sys::Reflect::get(&detail, &"json".into())
                    .ok()
                    .and_then(|value| value.as_string())
                    .unwrap_or_default();
                let replace = js_sys::Reflect::get(&detail, &"replace".into())
                    .ok()
                    .and_then(|value| value.as_bool())
                    .unwrap_or(false);
                window.set_profile_transfer_json(json.clone().into());
                window.invoke_import_profiles(json.into(), replace);
            }
            "kwing-connection-field-update" => {
                let Ok(detail) = js_sys::Reflect::get(&event, &"detail".into()) else {
                    return;
                };
                let field = js_sys::Reflect::get(&detail, &"field".into())
                    .ok()
                    .and_then(|value| value.as_string())
                    .unwrap_or_default();
                let value = js_sys::Reflect::get(&detail, &"value".into())
                    .ok()
                    .and_then(|value| value.as_string())
                    .unwrap_or_default();
                match field.as_str() {
                    "kwing-gateway-url" => window.set_gateway_url(value.into()),
                    "kwing-ssh-host" => window.set_ssh_host(value.into()),
                    "kwing-ssh-port" => window.set_ssh_port(value.into()),
                    "kwing-ssh-user" => window.set_ssh_user(value.into()),
                    "kwing-ssh-fingerprint" => window.set_ssh_fingerprint(value.into()),
                    "kwing-ssh-multiplexer-enabled" => {
                        window.set_ssh_multiplexer_enabled(value == "true")
                    }
                    "kwing-ssh-multiplexer-provider" => {
                        window.set_ssh_multiplexer_provider_value(value.into())
                    }
                    "kwing-ssh-multiplexer-session" => {
                        window.set_ssh_multiplexer_session_name(value.into())
                    }
                    "kwing-ssh-keyboard-interactive" => {
                        window.set_use_ssh_keyboard_interactive(value == "true")
                    }
                    "kwing-ssh-private-session" => window.set_ssh_private_session(value == "true"),
                    _ => {}
                }
            }
            "kwing-connection-submit" => {
                let Some(detail) = js_sys::Reflect::get(&event, &"detail".into()).ok() else {
                    return;
                };
                let field = |name: &str| {
                    js_sys::Reflect::get(&detail, &name.into())
                        .ok()
                        .and_then(|value| value.as_string())
                        .unwrap_or_default()
                };
                let gateway_url = field("gatewayUrl");
                let gateway_token = field("gatewayToken");
                let host = field("host");
                let port = field("port");
                let username = field("username");
                let fingerprint = field("fingerprint");
                let keyboard_interactive = field("keyboardInteractive") == "true";
                let private_session = field("privateSession") == "true";
                let multiplexer_command = field("multiplexerCommand");
                let password = if keyboard_interactive {
                    String::new()
                } else {
                    field("password")
                };
                window.set_gateway_url(gateway_url.clone().into());
                window.set_gateway_token(gateway_token.clone().into());
                window.set_ssh_host(host.clone().into());
                window.set_ssh_port(port.clone().into());
                window.set_ssh_user(username.clone().into());
                window.set_ssh_fingerprint(fingerprint.clone().into());
                window.set_use_ssh_keyboard_interactive(keyboard_interactive);
                window.set_ssh_private_session(private_session);
                window.set_ssh_password(password.clone().into());
                window.invoke_connect_ssh(
                    gateway_url.into(),
                    gateway_token.into(),
                    host.into(),
                    port.into(),
                    username.into(),
                    fingerprint.into(),
                    password.into(),
                    false,
                    keyboard_interactive,
                    false,
                    "".into(),
                    false,
                    private_session,
                    multiplexer_command.into(),
                );
            }
            "kwing-connection-lookup-host-key" => {
                let Some(detail) = js_sys::Reflect::get(&event, &"detail".into()).ok() else {
                    return;
                };
                let field = |name: &str| {
                    js_sys::Reflect::get(&detail, &name.into())
                        .ok()
                        .and_then(|value| value.as_string())
                        .unwrap_or_default()
                };
                let host = field("host");
                let port = field("port");
                let fingerprint = window.invoke_lookup_host_key(host.into(), port.into());
                let status = if fingerprint.is_empty() {
                    "No saved host key for this host and port."
                } else {
                    "Loaded saved host key."
                };
                window.set_ssh_fingerprint(fingerprint.clone());
                crate::set_status(&window, status.into());
                set_saved_host_key(fingerprint.as_str(), status);
            }
            "kwing-connection-disconnect-request" => {
                if window.get_connecting() {
                    window.invoke_disconnect_session();
                } else {
                    window.invoke_open_disconnect_review();
                }
            }
            "kwing-connection-session-private-toggle" => {
                window.invoke_set_active_session_private(!window.get_active_session_private());
            }
            "kwing-connection-keep" => window.invoke_keep_session(),
            "kwing-connection-confirm-disconnect" => {
                window.invoke_keep_session();
                if window.get_session_active() {
                    window.invoke_disconnect_session();
                }
            }
            "kwing-connection-command-open" => window.invoke_open_command_draft(),
            "kwing-connection-command-close" => window.invoke_close_command_draft(),
            "kwing-connection-command-copy-status" => {
                let status = js_sys::Reflect::get(&event, &"detail".into())
                    .ok()
                    .and_then(|detail| js_sys::Reflect::get(&detail, &"status".into()).ok())
                    .and_then(|value| value.as_string())
                    .unwrap_or_default();
                window.invoke_set_command_draft_status(status.into());
            }
            "kwing-connection-command-review" => window.invoke_review_command_draft(),
            "kwing-connection-command-paste" => window.invoke_paste_command_draft(),
            "kwing-connection-command-transfer-edit" => {
                let json = js_sys::Reflect::get(&event, &"detail".into())
                    .ok()
                    .and_then(|detail| js_sys::Reflect::get(&detail, &"json".into()).ok())
                    .and_then(|value| value.as_string())
                    .unwrap_or_default();
                window.set_command_draft_transfer_json(json.into());
                window.set_command_draft_import_ready(false);
            }
            "kwing-connection-command-transfer-replace" => {
                let replace_matching = js_sys::Reflect::get(&event, &"detail".into())
                    .ok()
                    .and_then(|detail| {
                        js_sys::Reflect::get(&detail, &"replaceMatching".into()).ok()
                    })
                    .and_then(|value| value.as_bool())
                    .unwrap_or(false);
                window.set_command_draft_replace_matching(replace_matching);
                window.set_command_draft_import_ready(false);
            }
            "kwing-connection-command-transfer-export" => {
                window.invoke_export_command_snippets();
            }
            "kwing-connection-command-transfer-review"
            | "kwing-connection-command-transfer-apply" => {
                let Some(detail) = js_sys::Reflect::get(&event, &"detail".into()).ok() else {
                    return;
                };
                let json = js_sys::Reflect::get(&detail, &"json".into())
                    .ok()
                    .and_then(|value| value.as_string())
                    .unwrap_or_default();
                let replace_matching = js_sys::Reflect::get(&detail, &"replaceMatching".into())
                    .ok()
                    .and_then(|value| value.as_bool())
                    .unwrap_or(false);
                if event.type_() == "kwing-connection-command-transfer-review" {
                    window.invoke_review_command_snippet_import(json.into(), replace_matching);
                } else {
                    window.invoke_apply_command_snippet_import(json.into(), replace_matching);
                }
            }
            "kwing-connection-command-search" => {
                let query = js_sys::Reflect::get(&event, &"detail".into())
                    .ok()
                    .and_then(|detail| js_sys::Reflect::get(&detail, &"query".into()).ok())
                    .and_then(|value| value.as_string())
                    .unwrap_or_default();
                window.set_command_draft_query(query.clone().into());
                window.invoke_refresh_command_snippets(query.into());
            }
            "kwing-connection-command-edit" => {
                let Some(detail) = js_sys::Reflect::get(&event, &"detail".into()).ok() else {
                    return;
                };
                let field = |name: &str| {
                    js_sys::Reflect::get(&detail, &name.into())
                        .ok()
                        .and_then(|value| value.as_string())
                        .unwrap_or_default()
                };
                window.invoke_edit_command_draft(
                    field("name").into(),
                    field("text").into(),
                    field("group").into(),
                    field("tags").into(),
                );
            }
            "kwing-connection-command-raw" => {
                let accepted = js_sys::Reflect::get(&event, &"detail".into())
                    .ok()
                    .and_then(|detail| js_sys::Reflect::get(&detail, &"accepted".into()).ok())
                    .and_then(|value| value.as_bool())
                    .unwrap_or(false);
                window.invoke_accept_command_draft_raw(accepted);
            }
            "kwing-connection-command-reveal" => {
                let revealed = js_sys::Reflect::get(&event, &"detail".into())
                    .ok()
                    .and_then(|detail| js_sys::Reflect::get(&detail, &"revealed".into()).ok())
                    .and_then(|value| value.as_bool())
                    .unwrap_or(false);
                window.invoke_reveal_command_draft_secrets(revealed);
            }
            "kwing-connection-command-save" => {
                let Some(detail) = js_sys::Reflect::get(&event, &"detail".into()).ok() else {
                    return;
                };
                let field = |name: &str| {
                    js_sys::Reflect::get(&detail, &name.into())
                        .ok()
                        .and_then(|value| value.as_string())
                        .unwrap_or_default()
                };
                window.invoke_save_command_snippet(
                    field("name").into(),
                    field("text").into(),
                    field("group").into(),
                    field("tags").into(),
                );
            }
            "kwing-connection-command-parameter" => {
                let Some(detail) = js_sys::Reflect::get(&event, &"detail".into()).ok() else {
                    return;
                };
                let index = js_sys::Reflect::get(&detail, &"index".into())
                    .ok()
                    .and_then(|value| value.as_f64())
                    .map(|value| value as i32)
                    .unwrap_or(-1);
                let value = js_sys::Reflect::get(&detail, &"value".into())
                    .ok()
                    .and_then(|value| value.as_string())
                    .unwrap_or_default();
                window.invoke_update_command_parameter(index, value.into());
            }
            "kwing-connection-command-load" | "kwing-connection-command-remove" => {
                let name = js_sys::Reflect::get(&event, &"detail".into())
                    .ok()
                    .and_then(|detail| js_sys::Reflect::get(&detail, &"name".into()).ok())
                    .and_then(|value| value.as_string())
                    .unwrap_or_default();
                if event.type_() == "kwing-connection-command-load" {
                    window.invoke_load_command_snippet(name.into());
                } else {
                    window.invoke_remove_command_snippet(name.into());
                }
            }
            _ => {}
        }
    });
    install_connection_action_events(callback.as_ref().unchecked_ref());
    callback.forget();
}

pub fn sync_connection_controls(window: &super::MainWindow) {
    let quick_select_targets = window.get_quick_select_targets();
    let quick_select_targets_json = serde_json::to_string(
        &(0..quick_select_targets.row_count())
            .filter_map(|index| {
                quick_select_targets
                    .row_data(index)
                    .map(|target| (index, target))
            })
            .map(|(index, target)| {
                serde_json::json!({
                    "index": index,
                    "text": target.text.as_str(),
                    "kind": target.kind.as_str(),
                    "hint": target.hint.as_str(),
                    "url": target.url.as_str(),
                })
            })
            .collect::<Vec<_>>(),
    )
    .unwrap_or_else(|_| "[]".into());
    let quick_select_action_names = window.get_quick_select_action_names();
    let quick_select_action_names_json = serde_json::to_string(
        &(0..quick_select_action_names.row_count())
            .filter_map(|index| quick_select_action_names.row_data(index))
            .map(|name| name.to_string())
            .collect::<Vec<_>>(),
    )
    .unwrap_or_else(|_| "[]".into());
    update_connection_controls(
        window.get_connection_panel_visible(),
        window.get_connecting(),
        window.get_session_active(),
        window.get_disconnect_review(),
        window.get_review_visible(),
        window.get_status().as_str(),
        window.get_port_error(),
        window.get_session_title().as_str(),
        window.get_ssh_host().as_str(),
        window.get_ssh_port().as_str(),
        window.get_ssh_user().as_str(),
        window.get_ssh_fingerprint().as_str(),
        window.get_gateway_url().as_str(),
        window.get_use_ssh_keyboard_interactive(),
        window.get_authentication_prompt_visible(),
        window.get_authentication_name().as_str(),
        window.get_authentication_instructions().as_str(),
        window.get_authentication_prompt().as_str(),
        window.get_authentication_echo(),
        window.get_search_visible(),
        window.get_search_query().as_str(),
        window.get_search_status().as_str(),
        window.get_saved_profile_json().as_str(),
        window.get_selected_profile().as_str(),
        window.get_profile_transfer_json().as_str(),
        window.get_active_session_private(),
        window.get_ssh_private_session(),
        window.get_command_draft_visible(),
        window.get_ssh_multiplexer_enabled(),
        window.get_ssh_multiplexer_provider_value().as_str(),
        window.get_ssh_multiplexer_session_name().as_str(),
        window.get_ssh_multiplexer_command().as_str(),
        window.get_ssh_reconnect_available(),
        window.get_active_workspace_tab_id().to_string().as_str(),
        window.get_quick_select_visible(),
        window.get_session_active() && !window.get_connecting(),
        window.get_quick_select_include_words(),
        &quick_select_targets_json,
        window.get_quick_select_current_index(),
        window.get_quick_select_session_id().to_string().as_str(),
        window.get_quick_select_session_revision().as_str(),
        window.get_link_review_visible(),
        window.get_terminal_link_url().as_str(),
        &quick_select_action_names_json,
    );
    let snippets = window.get_command_snippets();
    let snippets_json = serde_json::to_string(
        &(0..snippets.row_count())
            .filter_map(|index| snippets.row_data(index))
            .map(|snippet| {
                serde_json::json!({
                    "name": snippet.name.as_str(),
                    "group": snippet.group.as_str(),
                    "tags": snippet.tags.as_str(),
                })
            })
            .collect::<Vec<_>>(),
    )
    .unwrap_or_else(|_| "[]".into());
    let parameters = window.get_command_draft_parameters();
    let parameters_json = serde_json::to_string(
        &(0..parameters.row_count())
            .filter_map(|index| parameters.row_data(index))
            .map(|parameter| {
                serde_json::json!({
                    "name": parameter.name.as_str(),
                    "kind": parameter.kind.as_str(),
                    "choices": parameter.choices.as_str(),
                    "value": if parameter.kind.as_str() == "secret" { "" } else { parameter.value.as_str() },
                })
            })
            .collect::<Vec<_>>(),
    )
    .unwrap_or_else(|_| "[]".into());
    update_command_draft_controls(
        window.get_command_draft_visible(),
        window.get_session_active(),
        window.get_active_session_private(),
        window.get_command_draft_name().as_str(),
        window.get_command_draft_text().as_str(),
        window.get_command_draft_group().as_str(),
        window.get_command_draft_tags().as_str(),
        window.get_command_draft_query().as_str(),
        window.get_command_draft_status().as_str(),
        window.get_command_draft_preview().as_str(),
        window.get_command_draft_preview_valid(),
        window.get_command_draft_has_secret(),
        window.get_command_draft_secrets_revealed(),
        window.get_command_draft_raw_accepted(),
        &snippets_json,
        &parameters_json,
        window.get_command_draft_secret_context_id(),
        window.get_command_draft_transfer_json().as_str(),
        window.get_command_draft_replace_matching(),
        window.get_command_draft_import_ready(),
    );
}
