// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

#[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
use std::io::Read;
#[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
use std::path::Path;
use std::sync::mpsc;
#[cfg(any(target_os = "android", target_os = "ios"))]
use std::sync::{Mutex, OnceLock};
use zeroize::Zeroizing;

const MAX_PRIVATE_KEY_BYTES: usize = 128 * 1024;
pub(crate) type ImportResult = Result<Zeroizing<Vec<u8>>, &'static str>;
#[cfg(any(target_os = "android", target_os = "ios"))]
static IMPORT_SENDER: OnceLock<Mutex<Option<mpsc::SyncSender<ImportResult>>>> = OnceLock::new();

pub fn parse_key_file(bytes: Vec<u8>) -> Result<Zeroizing<String>, &'static str> {
    let mut bytes = Zeroizing::new(bytes);
    if bytes.is_empty() || bytes.len() > MAX_PRIVATE_KEY_BYTES {
        return Err("select an SSH private-key file smaller than 128 KiB");
    }
    let text =
        std::str::from_utf8(&bytes).map_err(|_| "the SSH private-key file is not UTF-8 text")?;
    let trimmed = text.trim_start();
    if text.contains('\0')
        || !(trimmed.starts_with("-----BEGIN ") || trimmed.starts_with("PuTTY-User-Key-File-"))
    {
        return Err("the selected file is not a supported SSH private key");
    }
    // UTF-8 was checked above; move the zeroizing byte buffer without making
    // an extra copy of secret key text.
    let text = unsafe { String::from_utf8_unchecked(std::mem::take(&mut *bytes)) };
    Ok(Zeroizing::new(text))
}

pub fn request(sender: mpsc::SyncSender<ImportResult>) -> Result<(), &'static str> {
    #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
    {
        slint::spawn_local(async move {
            let file = rfd::AsyncFileDialog::new()
                .set_title("Select SSH private key")
                .pick_file()
                .await;
            if let Some(file) = file {
                let result = read_key_file(file.path());
                let _ = sender.try_send(result);
            }
        })
        .map_err(|_| "could not start the SSH private-key picker")?;
        Ok(())
    }

    #[cfg(target_os = "android")]
    {
        *IMPORT_SENDER
            .get_or_init(|| Mutex::new(None))
            .lock()
            .map_err(|_| "SSH key import is unavailable")? = Some(sender);
        let context = ndk_context::android_context();
        let vm = unsafe { jni::JavaVM::from_raw(context.vm().cast()) }
            .map_err(|_| "could not access the Android activity")?;
        let mut env = vm
            .attach_current_thread()
            .map_err(|_| "could not access the Android activity")?;
        let activity = std::mem::ManuallyDrop::new(unsafe {
            jni::objects::JObject::from_raw(context.context().cast())
        });
        env.call_method(&*activity, "choosePrivateKey", "()V", &[])
            .map_err(|_| "could not open the Android document picker")?;
        Ok(())
    }

    #[cfg(target_os = "ios")]
    {
        *IMPORT_SENDER
            .get_or_init(|| Mutex::new(None))
            .lock()
            .map_err(|_| "SSH key import is unavailable")? = Some(sender);
        unsafe { kwing_pick_private_key() };
        Ok(())
    }
}

#[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
fn read_key_file(path: &Path) -> ImportResult {
    let file = std::fs::File::open(path).map_err(|_| "could not read the selected SSH key file")?;
    let mut bytes = Zeroizing::new(Vec::with_capacity(MAX_PRIVATE_KEY_BYTES.min(8192)));
    file.take((MAX_PRIVATE_KEY_BYTES + 1) as u64)
        .read_to_end(&mut bytes)
        .map_err(|_| "could not read the selected SSH key file")?;
    if bytes.len() > MAX_PRIVATE_KEY_BYTES {
        return Err("select an SSH private-key file smaller than 128 KiB");
    }
    Ok(bytes)
}

#[cfg(any(target_os = "android", target_os = "ios"))]
fn deliver_import(bytes: Vec<u8>) {
    if let Some(sender) = IMPORT_SENDER
        .get()
        .and_then(|sender| sender.lock().ok())
        .and_then(|sender| sender.clone())
    {
        let _ = sender.try_send(Ok(Zeroizing::new(bytes)));
    }
}

#[cfg(target_os = "android")]
#[unsafe(no_mangle)]
pub unsafe extern "system" fn Java_io_github_snapetech_1org_kwing_MainActivity_nativePrivateKeySelected(
    env: *mut jni::sys::JNIEnv,
    _class: jni::sys::jclass,
    contents: jni::sys::jbyteArray,
) {
    let Ok(env) = (unsafe { jni::JNIEnv::from_raw(env) }) else {
        return;
    };
    let contents = unsafe { jni::objects::JByteArray::from_raw(contents) };
    if let Ok(bytes) = env.convert_byte_array(contents) {
        deliver_import(bytes);
    }
}

#[cfg(target_os = "ios")]
unsafe extern "C" {
    fn kwing_pick_private_key();
}

#[cfg(target_os = "ios")]
#[unsafe(no_mangle)]
pub unsafe extern "C" fn kwing_slint_private_key_selected(bytes: *const u8, length: usize) {
    if bytes.is_null() || length == 0 || length > MAX_PRIVATE_KEY_BYTES {
        return;
    }
    let bytes = unsafe { std::slice::from_raw_parts(bytes, length) }.to_vec();
    deliver_import(bytes);
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn private_key_import_accepts_openssh_and_putty_text() {
        let openssh =
            b"-----BEGIN OPENSSH PRIVATE KEY-----\nYQ==\n-----END OPENSSH PRIVATE KEY-----\n"
                .to_vec();
        assert!(parse_key_file(openssh).is_ok());
        assert!(parse_key_file(b"PuTTY-User-Key-File-3: ssh-ed25519\n".to_vec()).is_ok());
    }

    #[test]
    fn private_key_import_rejects_invalid_or_unbounded_files() {
        assert!(parse_key_file(Vec::new()).is_err());
        assert!(parse_key_file(b"ssh-ed25519 AAAA\n".to_vec()).is_err());
        assert!(parse_key_file(vec![b'a'; MAX_PRIVATE_KEY_BYTES + 1]).is_err());
        assert!(parse_key_file(b"-----BEGIN OPENSSH PRIVATE KEY-----\0".to_vec()).is_err());
    }
}
