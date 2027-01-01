// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
//! Bounded browser transfer journals backed by IndexedDB.

use serde::{Deserialize, Serialize};
use wasm_bindgen::{JsCast, JsValue, prelude::*};
use wasm_bindgen_futures::JsFuture;
use web_sys::Blob;

const MAX_ITEMS: usize = 128;
const MAX_STAGED_BYTES: u64 = 128 * 1024 * 1024;
const MAX_ITEM_BYTES: u64 = 64 * 1024 * 1024;
const MAX_PATH_BYTES: usize = 4096;
const MAX_METADATA_BYTES: usize = 64 * 1024;

#[derive(Clone, Debug, Deserialize, Eq, PartialEq, Serialize)]
pub(crate) struct Entry {
    pub id: String,
    pub direction: String,
    pub remote_path: String,
    pub local_name: String,
    pub overwrite: bool,
    pub size_bytes: u64,
    pub state: String,
    pub error: Option<String>,
}

impl Entry {
    pub fn validate(&self) -> Result<(), String> {
        if self.id.is_empty()
            || self.id.len() > 128
            || !self
                .id
                .bytes()
                .all(|byte| byte.is_ascii_alphanumeric() || byte == b'-')
            || !matches!(self.direction.as_str(), "upload" | "download")
            || self.remote_path.is_empty()
            || self.remote_path.len() > MAX_PATH_BYTES
            || self.local_name.is_empty()
            || self.local_name.len() > MAX_PATH_BYTES
            || !matches!(
                self.state.as_str(),
                "queued" | "transferring" | "interrupted" | "failed" | "export_pending"
            )
            || self.error.as_ref().is_some_and(|error| error.len() > 2048)
        {
            return Err("The saved browser transfer queue contains an invalid entry.".to_owned());
        }
        crate::remote_files::validate_transfer_size(self.size_bytes).map_err(str::to_owned)?;
        crate::remote_files::validate_requested_path(&self.remote_path)
            .map_err(|error| error.to_owned())?;
        Ok(())
    }
}

#[wasm_bindgen(inline_js = r#"
    const DB_NAME = "kwing-slint-transfer-queue-v1";
    const STORE_NAME = "entries";
    const MAX_ITEMS = 128;
    const MAX_STAGED_BYTES = 128 * 1024 * 1024;
    const MAX_ITEM_BYTES = 64 * 1024 * 1024;
    const MAX_METADATA_BYTES = 64 * 1024;
    const LOCK_MILLISECONDS = 90000;

    function openQueueDatabase() {
        return new Promise((resolve, reject) => {
            if (typeof indexedDB === "undefined") {
                reject(new Error("IndexedDB is unavailable in this browser."));
                return;
            }
            let request;
            try { request = indexedDB.open(DB_NAME, 2); }
            catch { reject(new Error("Could not open the private browser transfer queue.")); return; }
            request.onupgradeneeded = () => {
                const db = request.result;
                let store;
                if (!db.objectStoreNames.contains(STORE_NAME)) {
                    store = db.createObjectStore(STORE_NAME, { keyPath: "key" });
                } else {
                    store = request.transaction.objectStore(STORE_NAME);
                }
                if (!store.indexNames.contains("endpoint")) {
                    store.createIndex("endpoint", "endpoint", { unique: false });
                }
                if (!db.objectStoreNames.contains("locks")) db.createObjectStore("locks", { keyPath: "endpoint" });
            };
            request.onsuccess = () => resolve(request.result);
            request.onerror = () => reject(request.error || new Error("Could not open the private browser transfer queue."));
            request.onblocked = () => reject(new Error("Close older kwiNG tabs to update the browser transfer queue."));
        });
    }

    function transactionError(transaction) {
        return transaction.error || new Error("The private browser transfer queue could not be updated.");
    }

    export async function kwingTransferQueueList(endpoint) {
        const db = await openQueueDatabase();
        try {
            return await new Promise((resolve, reject) => {
                const transaction = db.transaction(STORE_NAME, "readonly");
                const request = transaction.objectStore(STORE_NAME).index("endpoint").openCursor(IDBKeyRange.only(endpoint));
                const entries = [];
                request.onsuccess = () => {
                    const cursor = request.result;
                    if (!cursor) return;
                    const value = cursor.value;
                    entries.push({ id: value.id, metadata: value.metadata, blob: value.blob || null });
                    cursor.continue();
                };
                request.onerror = () => reject(request.error || transactionError(transaction));
                transaction.oncomplete = () => resolve(entries);
                transaction.onerror = () => reject(transactionError(transaction));
                transaction.onabort = () => reject(transactionError(transaction));
            });
        } finally { db.close(); }
    }

    export async function kwingTransferQueuePut(endpoint, id, metadata, blob, owner) {
        if (metadata.length > MAX_METADATA_BYTES) throw new Error("The browser transfer queue entry is too large.");
        if (blob && (typeof blob.size !== "number" || blob.size > MAX_ITEM_BYTES)) {
            throw new Error("Browser transfers are limited to 64 MiB per file.");
        }
        const db = await openQueueDatabase();
        try {
            await new Promise((resolve, reject) => {
                const locked = typeof owner === "string" && owner.length > 0;
                const transaction = db.transaction(locked ? [STORE_NAME, "locks"] : STORE_NAME, "readwrite");
                const store = transaction.objectStore(STORE_NAME);
                const request = store.index("endpoint").openCursor(IDBKeyRange.only(endpoint));
                const values = [];
                request.onsuccess = () => {
                    const cursor = request.result;
                    if (cursor) {
                        values.push(cursor.value);
                        cursor.continue();
                        return;
                    }
                    const save = () => {
                        const key = endpoint + "\u0000" + id;
                        const existing = values.find((value) => value.key === key);
                        const count = values.length + (existing ? 0 : 1);
                        let stagedBytes = 0;
                        for (const value of values) {
                            if (value.key !== key && value.blob) stagedBytes += value.blob.size || 0;
                        }
                        const savedBlob = blob === undefined ? existing?.blob : (blob || undefined);
                        stagedBytes += savedBlob?.size || 0;
                        if (count > MAX_ITEMS) {
                            transaction.abort();
                            reject(new Error("The browser transfer queue is limited to 128 items."));
                            return;
                        }
                        if (stagedBytes > MAX_STAGED_BYTES) {
                            transaction.abort();
                            reject(new Error("The browser transfer queue can stage at most 128 MiB."));
                            return;
                        }
                        const value = { key, endpoint, id, metadata };
                        if (savedBlob) value.blob = savedBlob;
                        store.put(value);
                    };
                    if (!locked) {
                        save();
                        return;
                    }
                    const lockRequest = transaction.objectStore("locks").get(endpoint);
                    lockRequest.onsuccess = () => {
                        const lock = lockRequest.result;
                        if (lock?.owner !== owner || !Number.isFinite(lock.expiresAt) || lock.expiresAt <= Date.now()) {
                            transaction.abort();
                            reject(new Error("The browser transfer queue lock expired; review before retrying."));
                            return;
                        }
                        save();
                    };
                    lockRequest.onerror = () => reject(lockRequest.error || transactionError(transaction));
                };
                request.onerror = () => reject(request.error || transactionError(transaction));
                transaction.oncomplete = () => resolve(true);
                transaction.onerror = () => reject(transactionError(transaction));
                transaction.onabort = () => reject(transactionError(transaction));
            });
        } finally { db.close(); }
    }

    export async function kwingTransferQueueBlob(endpoint, id) {
        const db = await openQueueDatabase();
        try {
            return await new Promise((resolve, reject) => {
                const transaction = db.transaction(STORE_NAME, "readonly");
                const request = transaction.objectStore(STORE_NAME).get(endpoint + "\u0000" + id);
                request.onsuccess = () => resolve(request.result?.blob || null);
                request.onerror = () => reject(request.error || transactionError(transaction));
            });
        } finally { db.close(); }
    }

    export async function kwingTransferQueueRemove(endpoint, id, owner) {
        const db = await openQueueDatabase();
        try {
            await new Promise((resolve, reject) => {
                const locked = typeof owner === "string" && owner.length > 0;
                const transaction = db.transaction(locked ? [STORE_NAME, "locks"] : STORE_NAME, "readwrite");
                const remove = () => transaction.objectStore(STORE_NAME).delete(endpoint + "\u0000" + id);
                if (locked) {
                    const request = transaction.objectStore("locks").get(endpoint);
                    request.onsuccess = () => {
                        const lock = request.result;
                        if (lock?.owner !== owner || !Number.isFinite(lock.expiresAt) || lock.expiresAt <= Date.now()) {
                            transaction.abort();
                            reject(new Error("The browser transfer queue lock expired; review before retrying."));
                            return;
                        }
                        remove();
                    };
                    request.onerror = () => reject(request.error || transactionError(transaction));
                } else {
                    remove();
                }
                transaction.oncomplete = () => resolve(true);
                transaction.onerror = () => reject(transactionError(transaction));
                transaction.onabort = () => reject(transactionError(transaction));
            });
        } finally { db.close(); }
    }

    export function kwingTransferQueueOwner() {
        try { if (crypto.randomUUID) return crypto.randomUUID(); } catch {}
        return Date.now().toString(36) + "-" + Math.random().toString(36).slice(2);
    }

    export async function kwingTransferQueueAcquire(endpoint, owner) {
        const db = await openQueueDatabase();
        try {
            return await new Promise((resolve, reject) => {
                const transaction = db.transaction("locks", "readwrite");
                const store = transaction.objectStore("locks");
                const request = store.get(endpoint);
                let acquired = false;
                request.onsuccess = () => {
                    const current = request.result;
                    const active = current
                        && typeof current.owner === "string"
                        && Number.isFinite(current.expiresAt)
                        && current.expiresAt > Date.now();
                    if (!active || current.owner === owner) {
                        store.put({ endpoint, owner, expiresAt: Date.now() + LOCK_MILLISECONDS });
                        acquired = true;
                    }
                };
                request.onerror = () => reject(request.error || transactionError(transaction));
                transaction.oncomplete = () => resolve(acquired);
                transaction.onerror = () => reject(transactionError(transaction));
                transaction.onabort = () => reject(transactionError(transaction));
            });
        } finally { db.close(); }
    }

    export async function kwingTransferQueueRenew(endpoint, owner) {
        const db = await openQueueDatabase();
        try {
            return await new Promise((resolve, reject) => {
                const transaction = db.transaction("locks", "readwrite");
                const store = transaction.objectStore("locks");
                const request = store.get(endpoint);
                let renewed = false;
                request.onsuccess = () => {
                    const current = request.result;
                    if (current?.owner === owner) {
                        current.expiresAt = Date.now() + LOCK_MILLISECONDS;
                        store.put(current);
                        renewed = true;
                    }
                };
                request.onerror = () => reject(request.error || transactionError(transaction));
                transaction.oncomplete = () => resolve(renewed);
                transaction.onerror = () => reject(transactionError(transaction));
                transaction.onabort = () => reject(transactionError(transaction));
            });
        } finally { db.close(); }
    }

    export async function kwingTransferQueueRelease(endpoint, owner) {
        const db = await openQueueDatabase();
        try {
            await new Promise((resolve, reject) => {
                const transaction = db.transaction("locks", "readwrite");
                const store = transaction.objectStore("locks");
                const request = store.get(endpoint);
                request.onsuccess = () => {
                    if (request.result?.owner === owner) store.delete(endpoint);
                };
                request.onerror = () => reject(request.error || transactionError(transaction));
                transaction.oncomplete = () => resolve(true);
                transaction.onerror = () => reject(transactionError(transaction));
                transaction.onabort = () => reject(transactionError(transaction));
            });
        } finally { db.close(); }
    }
"#)]
extern "C" {
    #[wasm_bindgen(js_name = kwingTransferQueueList)]
    fn list_raw(endpoint: &str) -> js_sys::Promise;
    #[wasm_bindgen(js_name = kwingTransferQueuePut)]
    fn put_raw(
        endpoint: &str,
        id: &str,
        metadata: &str,
        blob: JsValue,
        owner: JsValue,
    ) -> js_sys::Promise;
    #[wasm_bindgen(js_name = kwingTransferQueueBlob)]
    fn blob_raw(endpoint: &str, id: &str) -> js_sys::Promise;
    #[wasm_bindgen(js_name = kwingTransferQueueRemove)]
    fn remove_raw(endpoint: &str, id: &str, owner: JsValue) -> js_sys::Promise;
    #[wasm_bindgen(js_name = kwingTransferQueueOwner)]
    fn owner_raw() -> String;
    #[wasm_bindgen(js_name = kwingTransferQueueAcquire)]
    fn acquire_raw(endpoint: &str, owner: &str) -> js_sys::Promise;
    #[wasm_bindgen(js_name = kwingTransferQueueRenew)]
    fn renew_raw(endpoint: &str, owner: &str) -> js_sys::Promise;
    #[wasm_bindgen(js_name = kwingTransferQueueRelease)]
    fn release_raw(endpoint: &str, owner: &str) -> js_sys::Promise;
}

pub(crate) async fn list(endpoint: &str) -> Result<Vec<(Entry, Option<Blob>)>, String> {
    let value = JsFuture::from(list_raw(endpoint)).await.map_err(js_error)?;
    let records = js_sys::Array::from(&value);
    if records.length() > MAX_ITEMS as u32 {
        return Err("The saved browser transfer queue exceeds its item limit.".to_owned());
    }
    let mut entries = Vec::with_capacity(records.length() as usize);
    let mut staged_bytes = 0_u64;
    for record in records.iter() {
        let id = property(&record, "id")?
            .as_string()
            .ok_or_else(|| "The saved browser transfer queue is damaged.".to_owned())?;
        let metadata = property(&record, "metadata")?
            .as_string()
            .filter(|value| value.len() <= MAX_METADATA_BYTES)
            .ok_or_else(|| "The saved browser transfer queue is damaged.".to_owned())?;
        let entry: Entry = serde_json::from_str(&metadata).map_err(|_| {
            "The saved browser transfer queue is damaged or unsupported.".to_owned()
        })?;
        if entry.id != id {
            return Err("The saved browser transfer queue contains a mismatched entry.".to_owned());
        }
        entry.validate()?;
        let blob_value = property(&record, "blob")?;
        let blob = if blob_value.is_null() || blob_value.is_undefined() {
            None
        } else if blob_value.is_instance_of::<Blob>() {
            let blob: Blob = blob_value.unchecked_into();
            let size = blob.size() as u64;
            if size > MAX_ITEM_BYTES {
                return Err(
                    "The saved browser transfer queue contains an oversized file.".to_owned(),
                );
            }
            staged_bytes = staged_bytes.saturating_add(size);
            Some(blob)
        } else {
            return Err(
                "The saved browser transfer queue contains an invalid staged file.".to_owned(),
            );
        };
        entries.push((entry, blob));
    }
    if staged_bytes > MAX_STAGED_BYTES {
        return Err("The saved browser transfer queue exceeds its storage limit.".to_owned());
    }
    Ok(entries)
}

pub(crate) async fn put(endpoint: &str, entry: &Entry, blob: Option<&Blob>) -> Result<(), String> {
    put_with_owner(endpoint, entry, blob, None).await
}

pub(crate) async fn put_locked(
    endpoint: &str,
    entry: &Entry,
    blob: Option<&Blob>,
    owner: &str,
) -> Result<(), String> {
    put_with_owner(endpoint, entry, blob, Some(owner)).await
}

async fn put_with_owner(
    endpoint: &str,
    entry: &Entry,
    blob: Option<&Blob>,
    owner: Option<&str>,
) -> Result<(), String> {
    entry.validate()?;
    let metadata = serde_json::to_string(entry)
        .map_err(|_| "The browser transfer queue entry could not be encoded.".to_owned())?;
    let blob = blob.map_or(JsValue::UNDEFINED, JsValue::from);
    let owner = owner.map_or(JsValue::UNDEFINED, JsValue::from_str);
    JsFuture::from(put_raw(endpoint, &entry.id, &metadata, blob, owner))
        .await
        .map(|_| ())
        .map_err(js_error)
}

pub(crate) async fn blob(endpoint: &str, id: &str) -> Result<Blob, String> {
    let value = JsFuture::from(blob_raw(endpoint, id))
        .await
        .map_err(js_error)?;
    if value.is_instance_of::<Blob>() {
        let blob: Blob = value.unchecked_into();
        if blob.size() as u64 <= MAX_ITEM_BYTES {
            return Ok(blob);
        }
    }
    Err("The staged browser file is unavailable or exceeds 64 MiB.".to_owned())
}

pub(crate) async fn remove_locked(endpoint: &str, id: &str, owner: &str) -> Result<(), String> {
    remove_with_owner(endpoint, id, Some(owner)).await
}

async fn remove_with_owner(endpoint: &str, id: &str, owner: Option<&str>) -> Result<(), String> {
    let owner = owner.map_or(JsValue::UNDEFINED, JsValue::from_str);
    JsFuture::from(remove_raw(endpoint, id, owner))
        .await
        .map(|_| ())
        .map_err(js_error)
}

pub(crate) fn owner() -> String {
    owner_raw()
}

pub(crate) async fn acquire(endpoint: &str, owner: &str) -> Result<bool, String> {
    let value = JsFuture::from(acquire_raw(endpoint, owner))
        .await
        .map_err(js_error)?;
    value
        .as_bool()
        .ok_or_else(|| "The browser transfer queue lock returned an invalid result.".to_owned())
}

pub(crate) async fn renew(endpoint: &str, owner: &str) -> Result<bool, String> {
    let value = JsFuture::from(renew_raw(endpoint, owner))
        .await
        .map_err(js_error)?;
    value
        .as_bool()
        .ok_or_else(|| "The browser transfer queue lock returned an invalid result.".to_owned())
}

pub(crate) async fn release(endpoint: &str, owner: &str) -> Result<(), String> {
    JsFuture::from(release_raw(endpoint, owner))
        .await
        .map(|_| ())
        .map_err(js_error)
}

fn property(value: &JsValue, name: &str) -> Result<JsValue, String> {
    js_sys::Reflect::get(value, &JsValue::from_str(name)).map_err(js_error)
}

fn js_error(error: JsValue) -> String {
    error
        .as_string()
        .or_else(|| {
            js_sys::Reflect::get(&error, &JsValue::from_str("message"))
                .ok()
                .and_then(|message| message.as_string())
        })
        .unwrap_or_else(|| "The private browser transfer queue is unavailable.".to_owned())
}
