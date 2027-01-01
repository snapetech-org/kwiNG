// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use std::path::{Path, PathBuf};
use std::sync::{Mutex, OnceLock, mpsc};

type PickerResult = Result<PathBuf, String>;

static UPLOAD_SENDER: OnceLock<Mutex<Option<mpsc::SyncSender<PickerResult>>>> = OnceLock::new();
static DOWNLOAD_SENDER: OnceLock<Mutex<Option<mpsc::SyncSender<PickerResult>>>> = OnceLock::new();
static EXPORT_SENDER: OnceLock<Mutex<Option<mpsc::SyncSender<Result<(), String>>>>> =
    OnceLock::new();

pub(crate) fn request_upload(sender: mpsc::SyncSender<PickerResult>) -> Result<(), String> {
    replace_sender(&UPLOAD_SENDER, sender)?;
    #[cfg(target_os = "android")]
    let result = call_android("chooseRemoteUploadFile", "()V", &[]);
    #[cfg(target_os = "ios")]
    let result = {
        unsafe { kwing_pick_remote_upload_file() };
        Ok(())
    };
    if let Err(error) = result {
        clear_sender(&UPLOAD_SENDER);
        return Err(error);
    }
    Ok(())
}

pub(crate) fn request_download(
    suggested_name: &str,
    sender: mpsc::SyncSender<PickerResult>,
) -> Result<(), String> {
    replace_sender(&DOWNLOAD_SENDER, sender)?;
    #[cfg(target_os = "android")]
    {
        let result = call_android_string("chooseRemoteDownloadFile", suggested_name);
        if let Err(error) = result {
            clear_sender(&DOWNLOAD_SENDER);
            return Err(error);
        }
    }
    #[cfg(target_os = "ios")]
    let result = (|| {
        use std::sync::atomic::{AtomicU64, Ordering};
        static SEQUENCE: AtomicU64 = AtomicU64::new(1);
        let name = Path::new(suggested_name)
            .file_name()
            .and_then(|name| name.to_str())
            .filter(|name| !name.is_empty())
            .ok_or_else(|| "Could not determine a local name for the remote file.".to_owned())?;
        let directory = std::env::temp_dir().join(format!(
            "kwing-remote-download-{}-{}",
            std::process::id(),
            SEQUENCE.fetch_add(1, Ordering::Relaxed)
        ));
        std::fs::create_dir(&directory)
            .map_err(|error| format!("Could not stage the remote download: {error}"))?;
        let path = directory.join(name);
        let previous = IOS_DOWNLOAD_PATH
            .get_or_init(|| Mutex::new(None))
            .lock()
            .map_err(|_| "Remote download picker state is unavailable.".to_owned())?
            .replace(path.clone());
        if let Some(previous) = previous {
            let _ = std::fs::remove_file(&previous);
            if let Some(parent) = previous.parent() {
                let _ = std::fs::remove_dir(parent);
            }
        }
        let path_string = path.to_string_lossy().to_string();
        deliver(&DOWNLOAD_SENDER, path_string);
        Ok::<(), String>(())
    })();
    #[cfg(target_os = "ios")]
    if let Err(error) = result {
        clear_sender(&DOWNLOAD_SENDER);
        cleanup_ios_download();
        return Err(error);
    }
    Ok(())
}

pub(crate) fn finish_download(path: &Path) -> Result<mpsc::Receiver<Result<(), String>>, String> {
    let (sender, receiver) = mpsc::sync_channel(1);
    replace_export_sender(sender)?;
    #[cfg(target_os = "android")]
    let result = { call_android_string("finishRemoteDownload", &path.to_string_lossy()) };
    #[cfg(target_os = "ios")]
    let result = {
        use std::ffi::CString;
        match CString::new(path.to_string_lossy().as_bytes()) {
            Ok(path) => {
                unsafe { kwing_export_remote_download(path.as_ptr()) };
                Ok(())
            }
            Err(_) => Err("The temporary download path is invalid.".to_owned()),
        }
    };
    if let Err(error) = result {
        clear_export_sender();
        return Err(error);
    }
    Ok(receiver)
}

pub(crate) fn cancel_download(path: Option<&Path>) {
    #[cfg(target_os = "android")]
    {
        let _ = call_android("cancelRemoteDownload", "()V", &[]);
        if let Some(path) = path {
            cleanup_download(path);
        }
    }
    #[cfg(target_os = "ios")]
    {
        if let Some(path) = path {
            let _ = std::fs::remove_file(path);
            if let Some(parent) = path.parent() {
                let _ = std::fs::remove_dir(parent);
            }
        }
        cleanup_ios_download();
    }
}

pub(crate) fn cleanup_download(path: &Path) {
    let _ = std::fs::remove_file(path);
    if path
        .parent()
        .and_then(Path::file_name)
        .and_then(|name| name.to_str())
        .is_some_and(|name| name.starts_with("kwing-remote-download-"))
        && let Some(parent) = path.parent()
    {
        let _ = std::fs::remove_dir(parent);
    }
}

pub(crate) fn cleanup_upload(path: &Path) {
    let _ = std::fs::remove_file(path);
    if path
        .parent()
        .and_then(Path::file_name)
        .and_then(|name| name.to_str())
        .is_some_and(|name| name.starts_with("kwing-remote-upload-"))
        && let Some(parent) = path.parent()
    {
        let _ = std::fs::remove_dir(parent);
    }
}

fn replace_sender(
    target: &'static OnceLock<Mutex<Option<mpsc::SyncSender<PickerResult>>>>,
    sender: mpsc::SyncSender<PickerResult>,
) -> Result<(), String> {
    let mut slot = target
        .get_or_init(|| Mutex::new(None))
        .lock()
        .map_err(|_| "Remote file picker state is unavailable.".to_owned())?;
    if slot.is_some() {
        return Err("Another file picker is already open.".to_owned());
    }
    *slot = Some(sender);
    Ok(())
}

fn clear_sender(target: &'static OnceLock<Mutex<Option<mpsc::SyncSender<PickerResult>>>>) {
    if let Some(sender) = target.get() {
        if let Ok(mut sender) = sender.lock() {
            sender.take();
        }
    }
}

fn replace_export_sender(sender: mpsc::SyncSender<Result<(), String>>) -> Result<(), String> {
    let mut slot = EXPORT_SENDER
        .get_or_init(|| Mutex::new(None))
        .lock()
        .map_err(|_| "Remote file export state is unavailable.".to_owned())?;
    if slot.is_some() {
        return Err("Another file export is already open.".to_owned());
    }
    *slot = Some(sender);
    Ok(())
}

fn clear_export_sender() {
    if let Some(sender) = EXPORT_SENDER.get() {
        if let Ok(mut sender) = sender.lock() {
            sender.take();
        }
    }
}

fn deliver_export_result(result: Result<(), String>) {
    let sender = EXPORT_SENDER
        .get()
        .and_then(|value| value.lock().ok())
        .and_then(|mut value| value.take());
    if let Some(sender) = sender {
        let _ = sender.try_send(result);
    }
}

fn deliver(target: &'static OnceLock<Mutex<Option<mpsc::SyncSender<PickerResult>>>>, path: String) {
    let sender = target
        .get()
        .and_then(|value| value.lock().ok())
        .and_then(|mut value| value.take());
    if let Some(sender) = sender {
        let result = if path.is_empty() {
            Err("The file selection was cancelled or could not be read.".to_owned())
        } else {
            Ok(PathBuf::from(path))
        };
        if let Err(error) = sender.try_send(result) {
            let result = match error {
                mpsc::TrySendError::Full(result) | mpsc::TrySendError::Disconnected(result) => {
                    result
                }
            };
            if let Ok(path) = result {
                if std::ptr::eq(target, &UPLOAD_SENDER) {
                    cleanup_upload(&path);
                } else {
                    cancel_download(Some(&path));
                }
            }
        }
    }
}

#[cfg(target_os = "android")]
fn call_android(
    method: &str,
    signature: &str,
    args: &[jni::objects::JValue<'_, '_>],
) -> Result<(), String> {
    let context = ndk_context::android_context();
    let vm = unsafe { jni::JavaVM::from_raw(context.vm().cast()) }
        .map_err(|_| "Could not access the Android activity.".to_owned())?;
    let mut env = vm
        .attach_current_thread()
        .map_err(|_| "Could not access the Android activity.".to_owned())?;
    let activity = std::mem::ManuallyDrop::new(unsafe {
        jni::objects::JObject::from_raw(context.context().cast())
    });
    env.call_method(&*activity, method, signature, args)
        .map(|_| ())
        .map_err(|_| format!("Could not call Android file provider method {method}."))
}

#[cfg(target_os = "android")]
fn call_android_string(method: &str, value: &str) -> Result<(), String> {
    use jni::objects::{JObject, JValue};
    let context = ndk_context::android_context();
    let vm = unsafe { jni::JavaVM::from_raw(context.vm().cast()) }
        .map_err(|_| "Could not access the Android activity.".to_owned())?;
    let mut env = vm
        .attach_current_thread()
        .map_err(|_| "Could not access the Android activity.".to_owned())?;
    let activity =
        std::mem::ManuallyDrop::new(unsafe { JObject::from_raw(context.context().cast()) });
    let value = env
        .new_string(value)
        .map_err(|_| "Could not pass the remote file name to Android.".to_owned())?;
    env.call_method(
        &*activity,
        method,
        "(Ljava/lang/String;)V",
        &[JValue::Object(&value)],
    )
    .map(|_| ())
    .map_err(|_| format!("Could not call Android file provider method {method}."))
}

#[cfg(target_os = "ios")]
static IOS_DOWNLOAD_PATH: OnceLock<Mutex<Option<PathBuf>>> = OnceLock::new();

#[cfg(target_os = "ios")]
fn cleanup_ios_download() {
    if let Some(path) = IOS_DOWNLOAD_PATH
        .get()
        .and_then(|slot| slot.lock().ok())
        .and_then(|mut slot| slot.take())
    {
        let _ = std::fs::remove_file(&path);
        if let Some(parent) = path.parent() {
            let _ = std::fs::remove_dir(parent);
        }
    }
}

#[cfg(target_os = "ios")]
#[unsafe(no_mangle)]
pub unsafe extern "C" fn kwing_slint_remote_upload_selected(path: *const std::ffi::c_char) {
    if path.is_null() {
        deliver(&UPLOAD_SENDER, String::new());
        return;
    }
    let path = unsafe { std::ffi::CStr::from_ptr(path) }
        .to_string_lossy()
        .into_owned();
    deliver(&UPLOAD_SENDER, path);
}

#[cfg(target_os = "ios")]
#[unsafe(no_mangle)]
pub extern "C" fn kwing_slint_remote_download_export_finished() {
    cleanup_ios_download();
    deliver_export_result(Ok(()));
}

#[cfg(target_os = "ios")]
#[unsafe(no_mangle)]
pub unsafe extern "C" fn kwing_slint_remote_download_export_failed(error: *const std::ffi::c_char) {
    let error = if error.is_null() {
        "The file export was cancelled.".to_owned()
    } else {
        unsafe { std::ffi::CStr::from_ptr(error) }
            .to_string_lossy()
            .into_owned()
    };
    cleanup_ios_download();
    deliver_export_result(Err(error));
}

#[cfg(target_os = "android")]
#[unsafe(no_mangle)]
pub unsafe extern "system" fn Java_io_github_snapetech_1org_kwing_MainActivity_nativeRemoteUploadSelected(
    env: *mut jni::sys::JNIEnv,
    _class: jni::sys::jclass,
    path: jni::sys::jstring,
) {
    let Ok(mut env) = (unsafe { jni::JNIEnv::from_raw(env) }) else {
        return;
    };
    let path = unsafe { jni::objects::JString::from_raw(path) };
    let path = env
        .get_string(&path)
        .map(|value| value.into())
        .unwrap_or_default();
    deliver(&UPLOAD_SENDER, path);
}

#[cfg(target_os = "android")]
#[unsafe(no_mangle)]
pub unsafe extern "system" fn Java_io_github_snapetech_1org_kwing_MainActivity_nativeRemoteDownloadSelected(
    env: *mut jni::sys::JNIEnv,
    _class: jni::sys::jclass,
    path: jni::sys::jstring,
) {
    let Ok(mut env) = (unsafe { jni::JNIEnv::from_raw(env) }) else {
        return;
    };
    let path = unsafe { jni::objects::JString::from_raw(path) };
    let path = env
        .get_string(&path)
        .map(|value| value.into())
        .unwrap_or_default();
    deliver(&DOWNLOAD_SENDER, path);
}

#[cfg(target_os = "android")]
#[unsafe(no_mangle)]
pub unsafe extern "system" fn Java_io_github_snapetech_1org_kwing_MainActivity_nativeRemoteDownloadExportFinished(
    env: *mut jni::sys::JNIEnv,
    _class: jni::sys::jclass,
    succeeded: jni::sys::jboolean,
    message: jni::sys::jstring,
) {
    let Ok(mut env) = (unsafe { jni::JNIEnv::from_raw(env) }) else {
        return;
    };
    let message = if message.is_null() {
        String::new()
    } else {
        let message = unsafe { jni::objects::JString::from_raw(message) };
        env.get_string(&message)
            .map(|value| value.into())
            .unwrap_or_default()
    };
    if succeeded != 0 {
        deliver_export_result(Ok(()));
    } else {
        deliver_export_result(Err(if message.is_empty() {
            "The Android document provider could not save the downloaded file.".to_owned()
        } else {
            message
        }));
    }
}

#[cfg(target_os = "ios")]
unsafe extern "C" {
    fn kwing_pick_remote_upload_file();
    fn kwing_export_remote_download(path: *const std::ffi::c_char);
}
