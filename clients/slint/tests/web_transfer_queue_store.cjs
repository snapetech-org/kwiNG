// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { chromium, firefox, webkit } = require("playwright");

const source = fs.readFileSync(path.join(__dirname, "../src/web_transfer_queue.rs"), "utf8");
const match = source.match(/#\[wasm_bindgen\(inline_js = r#"\n([\s\S]*?)\n"#\)\]/);
assert.ok(match, "IndexedDB transfer queue bridge found");
const script = match[1]
    .replace(/\bexport async function /g, "async function ")
    .replace(/\bexport function /g, "function ")
    + "\nglobalThis.queueApi = { kwingTransferQueueList, kwingTransferQueuePut, kwingTransferQueueBlob, kwingTransferQueueRemove, kwingTransferQueueOwner, kwingTransferQueueAcquire, kwingTransferQueueRenew, kwingTransferQueueRelease };";

async function main() {
    const engineName = process.env.KWING_BROWSER || "chromium";
    const engine = { chromium, firefox, webkit }[engineName];
    assert.ok(engine, `supported browser engine: ${engineName}`);
    let browser;
    let context;
    let persistentProfile;
    try {
        let page;
        if (engineName === "webkit") {
            // Playwright's non-persistent WebKit context cannot store Blob values in IndexedDB.
            persistentProfile = fs.mkdtempSync(path.join(os.tmpdir(), "kwing-webkit-transfer-"));
            context = await engine.launchPersistentContext(persistentProfile, {
                acceptDownloads: true,
                headless: true,
            });
            page = await context.newPage();
        } else {
            browser = await engine.launch({ headless: true });
            page = await browser.newPage({ acceptDownloads: true });
        }
        await page.route("http://127.0.0.1/", route => route.fulfill({ body: "<!doctype html><title>kwiNG queue test</title>" }));
        await page.goto("http://127.0.0.1/");
        await page.addScriptTag({ content: script });
        const result = await page.evaluate(async () => {
            const api = queueApi;
            const endpoint = "test-endpoint";
            const ownerA = api.kwingTransferQueueOwner();
            const ownerB = api.kwingTransferQueueOwner();
            const migratedEntry = {
                id: "q-migrated",
                direction: "upload",
                remote_path: "./legacy.bin",
                local_name: "legacy.bin",
                overwrite: false,
                size_bytes: 6,
                state: "queued",
                error: null,
            };
            await new Promise((resolve, reject) => {
                const request = indexedDB.open("kwing-slint-transfer-queue-v1", 1);
                request.onupgradeneeded = () => {
                    request.result.createObjectStore("entries", { keyPath: "key" });
                };
                request.onerror = () => reject(request.error);
                request.onsuccess = () => {
                    const db = request.result;
                    const transaction = db.transaction("entries", "readwrite");
                    transaction.objectStore("entries").put({
                        key: endpoint + String.fromCharCode(0) + migratedEntry.id,
                        endpoint,
                        id: migratedEntry.id,
                        metadata: JSON.stringify(migratedEntry),
                        blob: new Blob(["legacy"]),
                    });
                    transaction.oncomplete = () => { db.close(); resolve(); };
                    transaction.onerror = () => reject(transaction.error);
                    transaction.onabort = () => reject(transaction.error);
                };
            });
            const migrated = await api.kwingTransferQueueList(endpoint);
            if (migrated.length !== 1 || migrated[0].id !== migratedEntry.id || migrated[0].blob.size !== 6) {
                throw new Error("IndexedDB did not migrate a legacy store without its endpoint index");
            }
            await api.kwingTransferQueueRemove(endpoint, migratedEntry.id);
            const limitEndpoint = "test-limit-endpoint";
            for (let index = 0; index < 128; index += 1) {
                const boundedEntry = {
                    id: `q-limit-${index}`,
                    direction: "download",
                    remote_path: `./file-${index}.bin`,
                    local_name: `file-${index}.bin`,
                    overwrite: false,
                    size_bytes: 0,
                    state: "queued",
                    error: null,
                };
                await api.kwingTransferQueuePut(limitEndpoint, boundedEntry.id, JSON.stringify(boundedEntry), undefined);
            }
            const overflowEntry = {
                id: "q-limit-overflow",
                direction: "download",
                remote_path: "./overflow.bin",
                local_name: "overflow.bin",
                overwrite: false,
                size_bytes: 0,
                state: "queued",
                error: null,
            };
            let rejectedOverflow = false;
            try {
                await api.kwingTransferQueuePut(limitEndpoint, overflowEntry.id, JSON.stringify(overflowEntry), undefined);
            } catch (error) {
                rejectedOverflow = /128 items/.test(String(error));
            }
            if (!rejectedOverflow) throw new Error("the browser transfer queue item limit was not enforced");
            const entry = {
                id: "q-first",
                direction: "upload",
                remote_path: "./remote.bin",
                local_name: "local.bin",
                overwrite: true,
                size_bytes: 7,
                state: "queued",
                error: null,
            };
            await api.kwingTransferQueuePut(endpoint, entry.id, JSON.stringify(entry), new Blob(["payload"]));
            const first = await api.kwingTransferQueueList(endpoint);
            if (first.length !== 1 || first[0].metadata !== JSON.stringify(entry) || first[0].blob.size !== 7) {
                throw new Error("IndexedDB did not round-trip queue metadata and staged bytes");
            }
            const blob = await api.kwingTransferQueueBlob(endpoint, entry.id);
            if (await blob.text() !== "payload") throw new Error("IndexedDB returned different staged bytes");
            const updated = { ...entry, state: "transferring" };
            await api.kwingTransferQueuePut(endpoint, entry.id, JSON.stringify(updated), undefined);
            const preserved = await api.kwingTransferQueueList(endpoint);
            if (preserved[0].metadata !== JSON.stringify(updated) || preserved[0].blob.size !== 7) {
                throw new Error("Queue state updates must preserve staged upload data");
            }
            if (!(await api.kwingTransferQueueAcquire(endpoint, ownerA))) throw new Error("first endpoint lock was not acquired");
            if (await api.kwingTransferQueueAcquire(endpoint, ownerB)) throw new Error("second browser window acquired an active endpoint lock");
            const locked = { ...updated, state: "failed" };
            await api.kwingTransferQueuePut(endpoint, entry.id, JSON.stringify(locked), undefined, ownerA);
            let rejectedForeignWrite = false;
            try {
                await api.kwingTransferQueuePut(endpoint, entry.id, JSON.stringify(entry), undefined, ownerB);
            } catch (error) {
                rejectedForeignWrite = /lock expired/.test(String(error));
            }
            if (!rejectedForeignWrite) throw new Error("queue writes must require the current endpoint lock owner");
            const afterRejectedWrite = await api.kwingTransferQueueList(endpoint);
            if (afterRejectedWrite[0].metadata !== JSON.stringify(locked)) {
                throw new Error("a foreign queue write changed data while another window held the lock");
            }
            let rejectedForeignRemove = false;
            try {
                await api.kwingTransferQueueRemove(endpoint, entry.id, ownerB);
            } catch (error) {
                rejectedForeignRemove = /lock expired/.test(String(error));
            }
            if (!rejectedForeignRemove) throw new Error("queue removal must require the current endpoint lock owner");
            if (!(await api.kwingTransferQueueRenew(endpoint, ownerA))) throw new Error("endpoint lock could not be renewed");
            await api.kwingTransferQueueRelease(endpoint, ownerA);
            if (!(await api.kwingTransferQueueAcquire(endpoint, ownerB))) throw new Error("released endpoint lock was not available");
            await api.kwingTransferQueueRelease(endpoint, ownerB);
            return { engine: navigator.userAgent, endpoint, id: entry.id, ownerA, ownerB };
        });
        await page.evaluate(async ({ endpoint, id }) => {
            const preparedBlob = await queueApi.kwingTransferQueueBlob(endpoint, id);
            const button = document.createElement("button");
            button.id = "queue-export-test";
            button.textContent = "Export queued download";
            globalThis.queueExportTest = new Promise((resolve, reject) => {
                button.addEventListener("click", () => {
                    try {
                        const url = URL.createObjectURL(preparedBlob);
                        const anchor = document.createElement("a");
                        anchor.href = url;
                        anchor.download = "queued-download.txt";
                        document.body.appendChild(anchor);
                        anchor.click();
                        anchor.remove();
                        setTimeout(() => URL.revokeObjectURL(url), 0);
                        resolve(true);
                    } catch (error) {
                        reject(error);
                    }
                }, { once: true });
            });
            document.body.appendChild(button);
        }, { endpoint: result.endpoint, id: result.id, owner: result.ownerA });
        const downloadPromise = page.waitForEvent("download", { timeout: 10000 });
        await page.locator("#queue-export-test").click();
        const download = await downloadPromise;
        assert.equal(download.suggestedFilename(), "queued-download.txt");
        const downloadPath = await download.path();
        assert.equal(fs.readFileSync(downloadPath, "utf8"), "payload");
        await download.delete();
        await page.evaluate(() => queueExportTest);
        const remaining = await page.evaluate(({ endpoint }) => queueApi.kwingTransferQueueList(endpoint), result);
        assert.equal(remaining.length, 1, "export leaves the saved payload until the user confirms it was saved");
        const cleared = await page.evaluate(async ({ endpoint, id, owner }) => {
            if (!(await queueApi.kwingTransferQueueAcquire(endpoint, owner))) {
                throw new Error("queue lock was not available for confirmed removal");
            }
            await queueApi.kwingTransferQueueRemove(endpoint, id, owner);
            await queueApi.kwingTransferQueueRelease(endpoint, owner);
            return (await queueApi.kwingTransferQueueList(endpoint)).length;
        }, { endpoint: result.endpoint, id: result.id, owner: result.ownerA });
        assert.equal(cleared, 0, "confirmed browser export can be removed under the endpoint lock");
        console.log(`browser transfer queue storage passed (${engineName}: ${result.engine})`);
    } finally {
        if (context) await context.close();
        if (browser) await browser.close();
        if (persistentProfile) fs.rmSync(persistentProfile, { force: true, recursive: true });
    }
}

main().catch(error => {
    console.error(error);
    process.exitCode = 1;
});
