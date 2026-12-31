// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
const assert = require("node:assert/strict");
const fs = require("node:fs");
const http = require("node:http");
const path = require("node:path");
const { chromium, firefox, webkit } = require("playwright");

const webRoot = path.resolve(__dirname, "../web");
const mimeTypes = new Map([
    [".html", "text/html; charset=utf-8"],
    [".js", "text/javascript; charset=utf-8"],
    [".json", "application/json; charset=utf-8"],
    [".wasm", "application/wasm"],
]);

function serveWebClient() {
    const server = http.createServer((request, response) => {
        let pathname;
        try {
            pathname = decodeURIComponent(new URL(request.url, "http://localhost").pathname);
        } catch {
            response.writeHead(400).end("bad request");
            return;
        }
        if (pathname === "/favicon.ico") {
            response.writeHead(204).end();
            return;
        }
        const relative = pathname === "/" ? "index.html" : pathname.slice(1);
        const filename = path.resolve(webRoot, relative);
        if (filename !== webRoot && !filename.startsWith(`${webRoot}${path.sep}`)) {
            response.writeHead(403).end("forbidden");
            return;
        }
        fs.readFile(filename, (error, body) => {
            if (error) {
                response.writeHead(error.code === "ENOENT" ? 404 : 500).end("not found");
                return;
            }
            response.writeHead(200, {
                "Content-Type": mimeTypes.get(path.extname(filename)) ?? "application/octet-stream",
                "Cache-Control": "no-store",
                "X-Content-Type-Options": "nosniff",
            });
            response.end(body);
        });
    });
    return new Promise((resolve, reject) => {
        server.once("error", reject);
        server.listen(0, "127.0.0.1", () => {
            const address = server.address();
            resolve({ server, url: `http://127.0.0.1:${address.port}/` });
        });
    });
}

async function main() {
    const { server, url } = await serveWebClient();
    let browser;
    try {
        const browserName = process.env.KWING_BROWSER ?? "chromium";
        const browserType = { chromium, firefox, webkit }[browserName];
        assert.ok(browserType, `unsupported browser engine: ${browserName}`);
        const launchOptions = { headless: true };
        if (browserName === "chromium") {
            launchOptions.args = ["--no-sandbox", "--use-gl=swiftshader", "--enable-unsafe-swiftshader"];
        }
        if (browserName === "firefox") {
            // Firefox's own headless mode does not expose WebGL 2 on some GPU-less CI hosts.
            // Use a hidden Xvfb display there so Mesa can provide its software GL implementation.
            if (process.env.KWING_FIREFOX_XVFB === "1") {
                assert.ok(process.env.DISPLAY, "Firefox Xvfb mode requires a display");
                launchOptions.headless = false;
            }
            launchOptions.firefoxUserPrefs = {
                "webgl.disabled": false,
                "webgl.force-enabled": true,
                "webgl.disable-fail-if-major-performance-caveat": true,
            };
        }
        if (browserName === "chromium" && process.env.KWING_CHROMIUM_EXECUTABLE_PATH) {
            launchOptions.executablePath = process.env.KWING_CHROMIUM_EXECUTABLE_PATH;
        }
        browser = await browserType.launch(launchOptions);
        const pageErrors = [];
        const browserErrors = [];
        const httpErrors = [];
        const failedRequests = [];
        const startupFailureMessage = "Using exceptions for control flow, don't mind me. This isn't actually an error!";
        const isExpectedWinitControlFlow = error => error.message === startupFailureMessage;
        const unsupportedWebglPage = await browser.newPage({ viewport: { width: 1280, height: 800 } });
        const unsupportedWebglRequests = [];
        await unsupportedWebglPage.addInitScript(() => {
            const getContext = HTMLCanvasElement.prototype.getContext;
            HTMLCanvasElement.prototype.getContext = function (type, ...options) {
                if (String(type).toLowerCase() === "webgl2") return null;
                return getContext.call(this, type, ...options);
            };
        });
        unsupportedWebglPage.on("request", request => unsupportedWebglRequests.push(request.url()));
        await unsupportedWebglPage.goto(url, { waitUntil: "commit" });
        const unsupportedWebglAlert = unsupportedWebglPage.getByRole("alert", { name: "WebGL 2 is required" });
        await unsupportedWebglAlert.waitFor({ state: "visible" });
        assert.match(await unsupportedWebglAlert.textContent(), /WebGL 2 available/);
        assert.equal(await unsupportedWebglPage.locator("#canvas").isHidden(), true);
        assert.equal(await unsupportedWebglPage.locator("#kwing-browser-controls").isHidden(), true);
        assert.equal(unsupportedWebglRequests.some(request => request.endsWith("kwing_slint_client.js")
            || request.endsWith("kwing_slint_client_bg.wasm")), false,
            "the unsupported browser must not download the Slint WebAssembly runtime");
        await unsupportedWebglPage.close();

        const page = await browser.newPage({ viewport: { width: 1280, height: 800 } });
        await page.addInitScript(() => { Error.stackTraceLimit = 100; });
        page.on("pageerror", error => {
            if (!isExpectedWinitControlFlow(error)) pageErrors.push(error.stack ?? error.message);
        });
        const startupFailure = new Promise(resolve => page.on("pageerror", error => {
            if (!isExpectedWinitControlFlow(error)) resolve(error);
        }));
        page.on("console", message => {
            if (message.type() === "error") browserErrors.push(message.text());
        });
        page.on("response", response => {
            if (response.status() >= 400) httpErrors.push(`${response.status()} ${response.url()}`);
        });
        page.on("requestfailed", request => failedRequests.push(`${request.url()}: ${request.failure()?.errorText}`));
        await page.goto(url, { waitUntil: "commit" });
        try {
            await Promise.race([
                page.waitForFunction(() => {
                    const canvas = document.getElementById("canvas");
                    return canvas && canvas.width >= 640 && canvas.height >= 400;
                }, null, { timeout: 45_000 }),
                page.waitForFunction(() => {
                    const alert = document.getElementById("kwing-webgl-error");
                    return alert && !alert.hidden ? alert.textContent : false;
                }, null, { timeout: 45_000 }).then(message => {
                    throw new Error(`startup error panel shown: ${message}`);
                }),
                startupFailure.then(error => { throw error; }),
            ]);
        } catch (error) {
            const state = await page.locator("#canvas").evaluate(element => ({
                width: element.width,
                height: element.height,
                clientWidth: element.clientWidth,
                clientHeight: element.clientHeight,
            })).catch(() => null);
            const startupAlert = await page.locator("#kwing-webgl-error").evaluate(element => ({
                hidden: element.hidden,
                text: element.textContent,
            })).catch(() => null);
            throw new Error(`${browserName} startup: ${error.message}; canvas=${JSON.stringify(state)}; startupAlert=${JSON.stringify(startupAlert)}; pageErrors=${JSON.stringify(pageErrors)}; browserErrors=${JSON.stringify(browserErrors)}; httpErrors=${JSON.stringify(httpErrors)}; failedRequests=${JSON.stringify(failedRequests)}`);
        }

        const canvas = page.getByRole("application", { name: "kwiNG terminal" });
        await canvas.waitFor({ state: "visible" });
        const initialCanvas = await canvas.evaluate(element => ({
            width: element.width,
            height: element.height,
            clientWidth: element.clientWidth,
            clientHeight: element.clientHeight,
        }));
        assert.ok(initialCanvas.clientWidth >= 640, `canvas layout width: ${JSON.stringify(initialCanvas)}`);
        assert.ok(initialCanvas.clientHeight >= 400, `canvas layout height: ${JSON.stringify(initialCanvas)}`);

        await page.getByRole("button", { name: "Connect SSH" }).click();
        const dialog = page.getByRole("dialog", { name: "Connect to SSH" });
        await dialog.waitFor({ state: "visible" });
        await page.waitForFunction(() => document.activeElement?.id === "kwing-ssh-host");
        assert.equal(await canvas.evaluate(element => element.inert), true);
        await page.keyboard.press("Escape");
        await dialog.waitFor({ state: "hidden" });
        await page.waitForFunction(() => document.activeElement?.id === "canvas");
        assert.equal(await canvas.evaluate(element => element.inert), false);

        await page.setViewportSize({ width: 390, height: 844 });
        try {
            await page.waitForFunction(() => {
                const element = document.getElementById("canvas");
                return element && element.clientWidth >= 320 && element.clientWidth <= window.innerWidth
                    && element.clientHeight >= 700 && element.clientHeight <= window.innerHeight;
            }, null, { timeout: 5_000 });
        } catch (error) {
            const dimensions = await canvas.evaluate(element => ({
                width: element.width,
                height: element.height,
                clientWidth: element.clientWidth,
                clientHeight: element.clientHeight,
                viewportWidth: window.innerWidth,
                viewportHeight: window.innerHeight,
            }));
            throw new Error(`${error.message}; resized canvas=${JSON.stringify(dimensions)}`);
        }
        await page.getByRole("button", { name: "Connect SSH" }).click();
        await dialog.waitFor({ state: "visible" });
        const narrowDialog = await dialog.evaluate(element => {
            const bounds = element.getBoundingClientRect();
            return {
                left: bounds.left,
                right: bounds.right,
                top: bounds.top,
                bottom: bounds.bottom,
                viewportWidth: window.innerWidth,
                viewportHeight: window.innerHeight,
                scrollHeight: element.scrollHeight,
                clientHeight: element.clientHeight,
            };
        });
        assert.ok(narrowDialog.left >= 0 && narrowDialog.right <= narrowDialog.viewportWidth,
            `connection dialog fits narrow viewport: ${JSON.stringify(narrowDialog)}`);
        assert.ok(narrowDialog.top >= 0 && narrowDialog.bottom <= narrowDialog.viewportHeight,
            `connection dialog stays in narrow viewport: ${JSON.stringify(narrowDialog)}`);
        assert.ok(narrowDialog.scrollHeight >= narrowDialog.clientHeight,
            `connection dialog content can scroll: ${JSON.stringify(narrowDialog)}`);
        await page.keyboard.press("Escape");
        await dialog.waitFor({ state: "hidden" });

        await page.route("https://gateway.example/api/ticket", async route => {
            const headers = {
                "Access-Control-Allow-Origin": new URL(url).origin,
                "Access-Control-Allow-Headers": "authorization",
                "Access-Control-Allow-Methods": "POST, OPTIONS",
            };
            if (route.request().method() === "OPTIONS") {
                await route.fulfill({ status: 204, headers });
            } else {
                await route.fulfill({
                    status: 200,
                    headers: { ...headers, "Content-Type": "application/json" },
                    body: JSON.stringify({ ticket: "one-use-browser-test-ticket" }),
                });
            }
        });
        await page.evaluate(() => {
            class MockGatewaySocket extends EventTarget {
                static CONNECTING = 0;
                static OPEN = 1;
                static CLOSING = 2;
                static CLOSED = 3;

                constructor(socketUrl) {
                    super();
                    this.url = socketUrl;
                    window.__kwingGatewaySocket = this;
                    this.readyState = MockGatewaySocket.CONNECTING;
                    this.bufferedAmount = 0;
                    this.binaryType = "arraybuffer";
                    setTimeout(() => {
                        this.readyState = MockGatewaySocket.OPEN;
                        this.onopen?.(new Event("open"));
                    }, 0);
                }

                send(value) {
                    if (typeof value !== "string") {
                        const bytes = value instanceof ArrayBuffer
                            ? new Uint8Array(value)
                            : ArrayBuffer.isView(value) ? new Uint8Array(value.buffer, value.byteOffset, value.byteLength) : null;
                        if (bytes) {
                            window.__kwingGatewayInput ??= [];
                            window.__kwingGatewayInput.push(new TextDecoder().decode(bytes));
                        }
                        return;
                    }
                    const request = JSON.parse(value);
                    if (request.host) {
                        window.__kwingGatewayConnectRequest = request;
                        this.onmessage?.(new MessageEvent("message", {
                            data: JSON.stringify({
                                type: "status",
                                state: "authentication",
                                message: "SSH requires an additional authentication response",
                                name: "Multi-factor authentication",
                                instructions: "Enter the one-time code from your authenticator.",
                                prompt: "Verification code:",
                                echo: false,
                            }),
                        }));
                    } else if (request.type === "auth-response") {
                        window.__kwingGatewayAuthResponse = request;
                        setTimeout(() => this.onmessage?.(new MessageEvent("message", {
                            data: JSON.stringify({
                                type: "status",
                                state: "running",
                                message: "SSH host key matched and authentication succeeded",
                            }),
                        })), 0);
                    }
                }

                close() {
                    this.readyState = MockGatewaySocket.CLOSED;
                    this.onclose?.(new CloseEvent("close"));
                }
            }

            window.WebSocket = MockGatewaySocket;
        });
        await page.getByRole("button", { name: "Connect SSH" }).click();
        await dialog.waitFor({ state: "visible" });
        await page.locator("#kwing-gateway-url").fill("https://gateway.example");
        await page.locator("#kwing-gateway-token").fill("browser-gateway-test-token-000000000000");
        await page.locator("#kwing-ssh-host").fill("ssh.example");
        await page.locator("#kwing-ssh-port").fill("22");
        await page.locator("#kwing-ssh-user").fill("browser-test");
        await page.locator("#kwing-ssh-fingerprint").fill(`SHA256:${"a".repeat(43)}`);
        await page.locator("#kwing-ssh-password").fill("must-not-reach-the-gateway");
        await page.getByRole("checkbox", { name: "Use keyboard-interactive / MFA" }).check();
        await page.getByRole("checkbox", { name: "Attach to an existing multiplexer session after SSH login" }).check();
        await page.locator("#kwing-ssh-multiplexer-provider").selectOption("tmux");
        await page.locator("#kwing-ssh-multiplexer-session").fill("browser-restore");
        await page.waitForFunction(() => {
            const command = document.getElementById("kwing-ssh-multiplexer-command");
            const privateSession = document.getElementById("kwing-ssh-private-session");
            return command?.value === "tmux attach-session -t browser-restore"
                && privateSession?.checked === true
                && privateSession?.disabled === true;
        });
        assert.match(await page.locator("#kwing-ssh-multiplexer-status").textContent(), /send this command once/);
        await page.waitForFunction(() => document.getElementById("kwing-save-profile")?.disabled === true);
        await page.waitForFunction(() => {
            const password = document.getElementById("kwing-ssh-password");
            return password?.value === "" && password.closest("label")?.hidden === true;
        });
        await page.getByRole("button", { name: "Connect", exact: true }).click();
        const authenticationDialog = page.getByRole("dialog", { name: "SSH authentication challenge" });
        await authenticationDialog.waitFor({ state: "visible" });
        const authenticationResponse = page.getByRole("textbox", { name: "Verification code:" });
        await authenticationResponse.waitFor({ state: "visible" });
        assert.equal(await authenticationResponse.getAttribute("type"), "password");
        await authenticationResponse.fill("843921");
        await page.getByRole("button", { name: "Continue" }).click();
        await page.waitForFunction(() => window.__kwingGatewayAuthResponse?.response === "843921");
        await page.waitForFunction(() => window.__kwingGatewayConnectRequest?.authentication === "keyboard-interactive");
        assert.equal(await page.evaluate(() => window.__kwingGatewayConnectRequest.password), "");
        assert.deepEqual(await page.evaluate(() => window.__kwingGatewayAuthResponse), {
            type: "auth-response",
            response: "843921",
        });
        await page.waitForFunction(() => window.__kwingGatewayInput?.length === 1);
        assert.deepEqual(await page.evaluate(() => window.__kwingGatewayInput), ["tmux attach-session -t browser-restore\r"]);
        assert.equal(Object.hasOwn(await page.evaluate(() => window.__kwingGatewayConnectRequest), "multiplexerCommand"), false);
        await authenticationDialog.waitFor({ state: "hidden" });
        assert.match(await page.locator("#kwing-session-status").textContent(), /Private session/);
        assert.equal(await page.evaluate(() => localStorage.getItem("kwing-slint.known-host-keys")), null);
        const privateToggle = page.getByRole("button", { name: "Private session", exact: true });
        await privateToggle.waitFor({ state: "visible" });
        assert.equal(await privateToggle.getAttribute("aria-pressed"), "true");
        await privateToggle.click();
        try {
            await page.waitForFunction(() => {
                const toggle = document.getElementById("kwing-toggle-private-session");
                return toggle && !toggle.hidden && toggle.textContent === "Mark session private"
                    && toggle.getAttribute("aria-pressed") === "false";
            });
        } catch (error) {
            const privateToggleState = await page.locator("#kwing-toggle-private-session").evaluate(toggle => ({
                hidden: toggle.hidden,
                text: toggle.textContent,
                pressed: toggle.getAttribute("aria-pressed"),
                html: toggle.outerHTML,
            })).catch(() => null);
            throw new Error(`${error.message}; private session toggle state=${JSON.stringify(privateToggleState)}`);
        }
        const publicToggle = page.getByRole("button", { name: "Mark session private", exact: true });
        await publicToggle.waitFor({ state: "visible" });
        assert.equal(await publicToggle.getAttribute("aria-pressed"), "false");
        await publicToggle.click();
        try {
            await page.waitForFunction(() => {
                const toggle = document.getElementById("kwing-toggle-private-session");
                return toggle && !toggle.hidden && toggle.textContent === "Private session"
                    && toggle.getAttribute("aria-pressed") === "true";
            });
        } catch (error) {
            const privateToggleState = await page.locator("#kwing-toggle-private-session").evaluate(toggle => ({
                hidden: toggle.hidden,
                text: toggle.textContent,
                pressed: toggle.getAttribute("aria-pressed"),
                html: toggle.outerHTML,
            })).catch(() => null);
            throw new Error(`${error.message}; private session toggle state=${JSON.stringify(privateToggleState)}`);
        }
        const restoredPrivateToggle = page.getByRole("button", { name: "Private session", exact: true });
        await restoredPrivateToggle.waitFor({ state: "visible" });
        assert.equal(await restoredPrivateToggle.getAttribute("aria-pressed"), "true");

        await page.getByRole("button", { name: "Snippets" }).click();
        const commandDraft = page.getByRole("dialog", { name: "Command snippets" });
        await commandDraft.waitFor({ state: "visible" });
        await page.locator("#kwing-command-snippet-name").fill("Safe path search");
        await page.locator("#kwing-command-snippet-group").fill("Ops");
        await page.locator("#kwing-command-snippet-tags").fill("audit, files");
        await page.locator("#kwing-command-draft-editor").fill("find {{path}} -maxdepth 2");
        const pathParameter = page.locator("#kwing-command-draft-parameter-0");
        await pathParameter.waitFor({ state: "visible" });
        await pathParameter.fill("reports and logs");
        try {
            await page.waitForFunction(() => document.getElementById("kwing-command-draft-preview")?.value
                === "find 'reports and logs' -maxdepth 2");
        } catch (error) {
            const draftState = await page.evaluate(() => ({
                parameter: document.getElementById("kwing-command-draft-parameter-0")?.value,
                preview: document.getElementById("kwing-command-draft-preview")?.value,
                status: document.getElementById("kwing-command-draft-status")?.textContent,
                visible: document.getElementById("kwing-command-draft-panel")?.hidden,
            }));
            throw new Error(`${error.message}; command draft state=${JSON.stringify(draftState)}; page=${pageErrors}; console=${browserErrors}`);
        }
        await page.getByRole("button", { name: "Save / Replace" }).click();
        await page.waitForFunction(() => {
            const stored = localStorage.getItem("kwing-slint.command-snippets");
            return stored && JSON.parse(stored).snippets?.length === 1;
        });
        const savedDraft = await page.evaluate(() => JSON.parse(localStorage.getItem("kwing-slint.command-snippets")));
        assert.equal(savedDraft.snippets[0].text, "find {{path}} -maxdepth 2");
        assert.equal(JSON.stringify(savedDraft).includes("reports and logs"), false,
            "filled values are not persisted with the reusable snippet");
        await page.getByRole("button", { name: "Copy Only" }).click();
        await page.waitForFunction(() => document.getElementById("kwing-command-draft-status")?.textContent
            === "Copied reviewed text. No terminal input was sent.");
        const snippetTransfer = page.locator("#kwing-command-snippet-transfer");
        await snippetTransfer.locator("summary").click();
        await snippetTransfer.getByRole("button", { name: "Export snippet JSON" }).click();
        const snippetJson = page.locator("#kwing-command-snippet-transfer-json");
        try {
            await page.waitForFunction(() => document.getElementById("kwing-command-snippet-transfer-json")?.value
                .includes('"template_version":1'), null, { timeout: 5_000 });
        } catch (error) {
            const transferState = await page.evaluate(() => ({
                json: document.getElementById("kwing-command-snippet-transfer-json")?.value,
                status: document.getElementById("kwing-command-draft-status")?.textContent,
                stored: localStorage.getItem("kwing-slint.command-snippets"),
                button: document.getElementById("kwing-command-snippet-export")?.outerHTML,
            }));
            throw new Error(`${error.message}; snippet transfer state=${JSON.stringify(transferState)}; page=${pageErrors}; console=${browserErrors}`);
        }
        const exportedSnippets = JSON.parse(await snippetJson.inputValue());
        assert.equal(exportedSnippets.snippets[0].text, "find {{path}} -maxdepth 2");
        assert.equal(JSON.stringify(exportedSnippets).includes("reports and logs"), false,
            "portable snippets exclude entered placeholder values");
        exportedSnippets.snippets[0].text = "find {{path}} -maxdepth 3";
        await snippetJson.fill(JSON.stringify(exportedSnippets));
        await snippetTransfer.getByRole("button", { name: "Review snippet JSON import" }).click();
        await page.waitForFunction(() => document.getElementById("kwing-command-draft-status")?.textContent
            .includes("Select Replace matching snippets to continue"));
        assert.equal(await page.locator("#kwing-command-snippet-apply-import").isDisabled(), true);
        await page.getByRole("checkbox", { name: "Replace matching snippets during import" }).check();
        await snippetTransfer.getByRole("button", { name: "Review snippet JSON import" }).click();
        await page.getByRole("button", { name: "Apply reviewed snippet import" }).waitFor({ state: "visible" });
        await page.waitForFunction(() => document.getElementById("kwing-command-snippet-apply-import")?.disabled === false);
        await snippetTransfer.getByRole("button", { name: "Apply reviewed snippet import" }).click();
        await page.waitForFunction(() => {
            const stored = localStorage.getItem("kwing-slint.command-snippets");
            return stored && JSON.parse(stored).snippets?.[0]?.text === "find {{path}} -maxdepth 3";
        });
        await page.getByRole("button", { name: "Paste reviewed text" }).click();
        await commandDraft.waitFor({ state: "hidden" });

        await page.getByRole("button", { name: "Snippets" }).click();
        await commandDraft.waitFor({ state: "visible" });
        await page.getByRole("button", { name: "Safe path search · Ops" }).click();
        await page.locator("#kwing-command-draft-editor").fill("login --token {{token:secret}}");
        const secretParameter = page.locator("#kwing-command-draft-parameter-0");
        await secretParameter.waitFor({ state: "visible" });
        await secretParameter.fill("do-not-store-this-token");
        await page.waitForFunction(() => document.getElementById("kwing-command-draft-parameter-0")?.type === "password");
        assert.equal(await secretParameter.getAttribute("type"), "password");
        await page.getByRole("checkbox", { name: "Reveal secret values only in a private terminal session" }).check();
        await page.waitForFunction(() => document.getElementById("kwing-command-draft-preview")?.value
            === "login --token 'do-not-store-this-token'");
        await page.waitForFunction(() => document.getElementById("kwing-command-draft-copy")?.disabled === true);
        await page.evaluate(() => window.dispatchEvent(new CustomEvent("kwing-connection-session-private-toggle")));
        try {
            await page.waitForFunction(() => {
                const secret = document.getElementById("kwing-command-draft-parameter-0");
                const preview = document.getElementById("kwing-command-draft-preview");
                const reveal = document.getElementById("kwing-command-draft-reveal-secret");
                return secret?.value === "" && preview?.value === "" && reveal?.checked === false;
            });
        } catch (error) {
            const state = await page.evaluate(() => ({
                session: document.getElementById("kwing-toggle-private-session")?.outerHTML,
                secret: document.getElementById("kwing-command-draft-parameter-0")?.value,
                preview: document.getElementById("kwing-command-draft-preview")?.value,
                reveal: document.getElementById("kwing-command-draft-reveal-secret")?.checked,
                status: document.getElementById("kwing-command-draft-status")?.textContent,
            }));
            throw new Error(`${error.message}; privacy transition state=${JSON.stringify(state)}`);
        }
        assert.equal(await page.locator("#kwing-command-draft-paste").isDisabled(), true,
            "leaving a private session clears the secret draft and blocks paste");
        await page.getByRole("button", { name: "Save / Replace" }).click();
        await page.waitForFunction(() => {
            const stored = localStorage.getItem("kwing-slint.command-snippets");
            return stored && JSON.parse(stored).snippets?.[0]?.text === "login --token {{token:secret}}";
        });
        const savedSecretTemplate = await page.evaluate(() => localStorage.getItem("kwing-slint.command-snippets"));
        assert.equal(savedSecretTemplate.includes("do-not-store-this-token"), false,
            "masked secret values never enter saved snippets");
        const removeSnippet = page.locator("#kwing-command-snippet-list button[data-command-delete]");
        await removeSnippet.click();
        assert.equal(await removeSnippet.textContent(), "Confirm");
        await removeSnippet.click();
        await page.waitForFunction(() => {
            const stored = localStorage.getItem("kwing-slint.command-snippets");
            return stored && JSON.parse(stored).snippets?.length === 0;
        });
        await page.getByRole("button", { name: "Close", exact: true }).click();
        await commandDraft.waitFor({ state: "hidden" });

        await page.evaluate(() => window.dispatchEvent(new CustomEvent("kwing-connection-session-private-toggle")));
        await page.waitForFunction(() => document.getElementById("kwing-toggle-private-session")?.getAttribute("aria-pressed") === "true");
        await page.evaluate(() => window.__kwingGatewaySocket.close());
        const reconnectButton = page.getByRole("button", { name: "Reconnect SSH", exact: true });
        await reconnectButton.waitFor({ state: "visible" });
        await reconnectButton.click();
        const reconnectDialog = page.getByRole("dialog", { name: "Connect to SSH" });
        await reconnectDialog.waitFor({ state: "visible" });
        assert.equal(await page.locator("#kwing-gateway-url").inputValue(), "https://gateway.example");
        assert.equal(await page.locator("#kwing-ssh-host").inputValue(), "ssh.example");
        assert.equal(await page.locator("#kwing-ssh-port").inputValue(), "22");
        assert.equal(await page.locator("#kwing-ssh-user").inputValue(), "browser-test");
        assert.equal(await page.locator("#kwing-ssh-fingerprint").inputValue(), `SHA256:${"a".repeat(43)}`);
        assert.equal(await page.locator("#kwing-ssh-password").inputValue(), "");
        assert.equal(await page.locator("#kwing-gateway-token").inputValue(), "");
        assert.equal(await page.getByRole("checkbox", { name: "Start this as a private session" }).isChecked(), true);
        assert.equal(await page.getByRole("checkbox", { name: "Attach to an existing multiplexer session after SSH login" }).isChecked(), false,
            "a reviewed one-shot attach command is not replayed on reconnect");
        await page.keyboard.press("Escape");
        await reconnectDialog.waitFor({ state: "hidden" });

        const tvPage = await browser.newPage({
            viewport: { width: 1280, height: 800 },
            userAgent: "Mozilla/5.0 (SMART-TV; Tizen 8.0)",
        });
        tvPage.on("pageerror", error => {
            if (!isExpectedWinitControlFlow(error)) pageErrors.push(error.stack ?? error.message);
        });
        tvPage.on("console", message => {
            if (message.type() === "error") browserErrors.push(message.text());
        });
        tvPage.on("response", response => {
            if (response.status() >= 400) httpErrors.push(`${response.status()} ${response.url()}`);
        });
        tvPage.on("requestfailed", request => failedRequests.push(`${request.url()}: ${request.failure()?.errorText}`));
        await tvPage.addInitScript(() => { Error.stackTraceLimit = 100; });
        await tvPage.goto(url, { waitUntil: "commit" });
        await tvPage.getByRole("application", { name: "kwiNG terminal" }).waitFor({ state: "visible" });
        await tvPage.waitForFunction(() => document.activeElement?.id === "kwing-open-connection");
        await tvPage.keyboard.press("ArrowRight");
        await tvPage.waitForFunction(() => document.activeElement?.id === "kwing-history-older");
        await tvPage.keyboard.press("ArrowLeft");
        await tvPage.waitForFunction(() => document.activeElement?.id === "kwing-open-connection");
        await tvPage.keyboard.press("Enter");
        const tvDialog = tvPage.getByRole("dialog", { name: "Connect to SSH" });
        await tvDialog.waitFor({ state: "visible" });
        const backPrevented = await tvPage.evaluate(() => {
            const event = new KeyboardEvent("keydown", { key: "Back", keyCode: 10009, bubbles: true, cancelable: true });
            window.dispatchEvent(event);
            return event.defaultPrevented;
        });
        assert.equal(backPrevented, true, "TV Back dismisses the connection dialog");
        await tvDialog.waitFor({ state: "hidden" });
        await tvPage.getByRole("button", { name: "Snippets" }).click();
        const tvDraft = tvPage.getByRole("dialog", { name: "Command snippets" });
        await tvDraft.waitFor({ state: "visible" });
        const tvSnippetTransfer = tvPage.locator("#kwing-command-snippet-transfer");
        await tvSnippetTransfer.locator("summary").click();
        await tvSnippetTransfer.getByRole("button", { name: "Export snippet JSON" }).click();
        await tvPage.waitForFunction(() => document.getElementById("kwing-command-snippet-transfer-json")?.value
            .includes('"template_version":1'));
        const tvExport = JSON.parse(await tvPage.locator("#kwing-command-snippet-transfer-json").inputValue());
        assert.equal(tvExport.snippets.length, 0, "TV snippet export uses the portable versioned format");
        const draftBackPrevented = await tvPage.evaluate(() => {
            const event = new KeyboardEvent("keydown", { key: "Back", keyCode: 10009, bubbles: true, cancelable: true });
            window.dispatchEvent(event);
            return event.defaultPrevented;
        });
        assert.equal(draftBackPrevented, true, "TV Back dismisses the command snippet dialog");
        await tvDraft.waitFor({ state: "hidden" });
        await tvPage.close();

        const failedStartupPage = await browser.newPage({ viewport: { width: 1280, height: 800 } });
        const startupErrors = [];
        await failedStartupPage.route("**/pkg/kwing_slint_client.js", route => route.abort());
        failedStartupPage.on("pageerror", error => startupErrors.push(error.stack ?? error.message));
        await failedStartupPage.goto(url, { waitUntil: "commit" });
        const startupAlert = failedStartupPage.getByRole("alert", { name: "kwiNG could not start" });
        await startupAlert.waitFor({ state: "visible" });
        assert.match(await startupAlert.textContent(), /client failed to load/);
        assert.equal(startupErrors.length, 1, `startup error remains visible to browser diagnostics: ${startupErrors}`);
        await failedStartupPage.close();

        assert.deepEqual(pageErrors, [], `browser page errors: ${pageErrors.join("; ")}`);
        assert.deepEqual(browserErrors, [], `browser console errors: ${browserErrors.join("; ")}`);
        assert.deepEqual(httpErrors, [], `browser HTTP errors: ${httpErrors.join("; ")}`);
        assert.deepEqual(failedRequests, [], `failed browser requests: ${failedRequests.join("; ")}`);
        process.stdout.write(`${browserName} Slint browser smoke passed: WebAssembly canvas resize, modal focus and Escape, narrow viewport, TV D-pad and Back.\n`);
    } finally {
        if (browser) await browser.close();
        await new Promise(resolve => server.close(resolve));
    }
}

main().catch(error => {
    console.error(error);
    process.exitCode = 1;
});
