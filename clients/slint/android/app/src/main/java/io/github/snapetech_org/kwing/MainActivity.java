// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
package io.github.snapetech_org.kwing;

import android.app.NativeActivity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.view.KeyEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.window.OnBackInvokedDispatcher;
import android.view.inputmethod.InputMethodManager;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;

public final class MainActivity extends NativeActivity {
    private static final int REQUEST_PRIVATE_KEY = 7401;
    private static final int REQUEST_REMOTE_UPLOAD = 7402;
    private static final int REQUEST_REMOTE_DOWNLOAD = 7403;
    private static final int REQUEST_REMOTE_DOWNLOAD_EXPORT = 7404;
    private static final int MAX_PRIVATE_KEY_BYTES = 128 * 1024;
    private static final long MAX_REMOTE_TRANSFER_BYTES = 64L * 1024L * 1024L;
    private final AndroidBackNavigation backNavigation = new AndroidBackNavigation();
    private boolean television;
    private volatile Uri pendingRemoteDownloadUri;
    private String pendingRemoteDownloadTempPath;
    private volatile String pendingRemoteDownloadExportSourcePath;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        // NativeActivity loads android.app.lib_name with dlopen. Load the same
        // library through this class loader as well so these Java native methods
        // can resolve their exported JNI symbols.
        System.loadLibrary("kwing_slint_client");
        television = getPackageManager().hasSystemFeature(PackageManager.FEATURE_LEANBACK);
        installImeVisibilityTracking();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                OnBackInvokedDispatcher.PRIORITY_OVERLAY,
                this::dispatchEscapeToNative
            );
        }
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        int keyCode = TvRemoteNavigation.keyCode(event.getKeyCode(), television);
        if (keyCode == event.getKeyCode()) return super.dispatchKeyEvent(event);
        int metaState = television
            ? TvRemoteNavigation.tabMetaState(event.getKeyCode(), event.getMetaState())
            : event.getMetaState();
        KeyEvent tabEvent = new KeyEvent(
            event.getDownTime(), event.getEventTime(), event.getAction(), keyCode,
            event.getRepeatCount(), metaState, event.getDeviceId(), event.getScanCode(),
            event.getFlags(), event.getSource()
        );
        boolean handled = super.dispatchKeyEvent(tabEvent);
        return handled || event.getKeyCode() == KeyEvent.KEYCODE_BACK;
    }

    @Override
    public void onBackPressed() {
        dispatchEscapeToNative();
    }

    private void dispatchEscapeToNative() {
        boolean keyboardHidden = hideKeyboardIfVisible();
        if (keyboardHidden) return;
        nativeBackPressed();
    }

    private void installImeVisibilityTracking() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) return;
        View decor = getWindow().getDecorView();
        WindowInsets initialInsets = decor.getRootWindowInsets();
        if (initialInsets != null) {
            backNavigation.onImeVisibilityChanged(
                initialInsets.isVisible(WindowInsets.Type.ime())
            );
        }
        decor.setOnApplyWindowInsetsListener((view, insets) -> {
            backNavigation.onImeVisibilityChanged(insets.isVisible(WindowInsets.Type.ime()));
            return insets;
        });
        decor.requestApplyInsets();
    }

    private boolean hideKeyboardIfVisible() {
        View decor = getWindow().getDecorView();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            WindowInsets insets = decor.getRootWindowInsets();
            boolean fallbackVisible = insets != null && insets.isVisible(WindowInsets.Type.ime());
            if (!backNavigation.shouldHideIme(fallbackVisible)) return false;
            WindowInsetsController controller = getWindow().getInsetsController();
            if (controller != null) {
                controller.hide(WindowInsets.Type.ime());
            } else {
                InputMethodManager inputMethod = getSystemService(InputMethodManager.class);
                if (inputMethod != null) {
                    inputMethod.hideSoftInputFromWindow(decor.getWindowToken(), 0);
                }
            }
            return true;
        }
        InputMethodManager inputMethod = getSystemService(InputMethodManager.class);
        return inputMethod != null
            && inputMethod.hideSoftInputFromWindow(decor.getWindowToken(), 0);
    }

    public void choosePrivateKey() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        startActivityForResult(intent, REQUEST_PRIVATE_KEY);
    }

    public void chooseRemoteUploadFile() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        startActivityForResult(intent, REQUEST_REMOTE_UPLOAD);
    }

    public void chooseRemoteDownloadFile(String fileName) {
        Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        intent.putExtra(Intent.EXTRA_TITLE, fileName);
        startActivityForResult(intent, REQUEST_REMOTE_DOWNLOAD);
    }

    public void finishRemoteDownload(String sourcePath) {
        File source = new File(sourcePath);
        if (!source.isFile() || source.length() > MAX_REMOTE_TRANSFER_BYTES) {
            nativeRemoteDownloadExportFinished(false, "The completed download stage is unavailable or exceeds 64 MiB");
            return;
        }
        pendingRemoteDownloadExportSourcePath = sourcePath;
        final Uri destination = pendingRemoteDownloadUri;
        pendingRemoteDownloadUri = null;
        pendingRemoteDownloadTempPath = null;
        if (destination == null) {
            Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
            intent.addCategory(Intent.CATEGORY_OPENABLE);
            intent.setType("*/*");
            intent.putExtra(Intent.EXTRA_TITLE, source.getName());
            startActivityForResult(intent, REQUEST_REMOTE_DOWNLOAD_EXPORT);
            return;
        }
        exportRemoteDownload(destination, sourcePath);
    }

    private void exportRemoteDownload(Uri destination, String sourcePath) {
        new Thread(() -> {
            String failure = null;
            try (InputStream input = new FileInputStream(sourcePath);
                 OutputStream output = getContentResolver().openOutputStream(destination, "wt")) {
                if (output == null) {
                    throw new java.io.IOException("The document provider did not open the destination");
                }
                byte[] buffer = new byte[64 * 1024];
                int count;
                while ((count = input.read(buffer)) >= 0) {
                    if (count == 0) continue;
                    output.write(buffer, 0, count);
                }
                output.flush();
            } catch (Exception error) {
                failure = error.getMessage();
                if (failure == null || failure.isEmpty()) {
                    failure = "The Android document provider could not save the downloaded file";
                }
                try {
                    getContentResolver().delete(destination, null, null);
                } catch (Exception ignored) {
                    // The selected provider may not support deleting an incomplete document.
                }
            } finally {
                pendingRemoteDownloadUri = null;
            }
            if (failure == null) pendingRemoteDownloadExportSourcePath = null;
            nativeRemoteDownloadExportFinished(failure == null, failure == null ? "" : failure);
        }, "kwing-remote-download-export").start();
    }

    public void cancelRemoteDownload() {
        Uri destination = pendingRemoteDownloadUri;
        pendingRemoteDownloadUri = null;
        if (destination != null) {
            new Thread(() -> {
                try {
                    getContentResolver().delete(destination, null, null);
                } catch (Exception ignored) {
                    // Some providers do not allow deleting documents they created.
                }
            }, "kwing-remote-download-cancel").start();
        }
        if (pendingRemoteDownloadTempPath != null) {
            new File(pendingRemoteDownloadTempPath).delete();
            pendingRemoteDownloadTempPath = null;
        }
        pendingRemoteDownloadExportSourcePath = null;
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQUEST_REMOTE_UPLOAD) {
            handleRemoteUploadResult(resultCode, data);
            return;
        }
        if (requestCode == REQUEST_REMOTE_DOWNLOAD) {
            handleRemoteDownloadResult(resultCode, data);
            return;
        }
        if (requestCode == REQUEST_REMOTE_DOWNLOAD_EXPORT) {
            handleRemoteDownloadExportResult(resultCode, data);
            return;
        }
        if (requestCode != REQUEST_PRIVATE_KEY || resultCode != RESULT_OK || data == null) return;
        Uri uri = data.getData();
        if (uri == null) return;
        byte[] contents = new byte[0];
        try (InputStream input = getContentResolver().openInputStream(uri)) {
            if (input == null) {
                nativePrivateKeySelected(contents);
                return;
            }
            byte[] buffer = new byte[MAX_PRIVATE_KEY_BYTES + 1];
            int total = 0;
            while (total < buffer.length) {
                int count = input.read(buffer, total, buffer.length - total);
                if (count <= 0) break;
                total += count;
            }
            if (total <= MAX_PRIVATE_KEY_BYTES) {
                contents = new byte[total];
                System.arraycopy(buffer, 0, contents, 0, total);
            }
            java.util.Arrays.fill(buffer, (byte) 0);
        } catch (Exception ignored) {
            contents = new byte[0];
        }
        nativePrivateKeySelected(contents);
        java.util.Arrays.fill(contents, (byte) 0);
    }

    private void handleRemoteUploadResult(int resultCode, Intent data) {
        if (resultCode != RESULT_OK || data == null || data.getData() == null) {
            nativeRemoteUploadSelected("");
            return;
        }
        File temporaryFile = null;
        try {
            Uri source = data.getData();
            String displayName = documentDisplayName(source);
            if (displayName.isEmpty() || displayName.equals(".") || displayName.equals("..")
                || displayName.contains("/") || displayName.contains("\\")) {
                throw new java.io.IOException("Document provider returned an unsafe file name");
            }
            File temporaryDirectory = new File(
                getCacheDir(), "kwing-remote-upload-" + Long.toHexString(System.nanoTime())
            );
            if (!temporaryDirectory.mkdir()) {
                throw new java.io.IOException("Could not stage the selected file");
            }
            temporaryFile = new File(temporaryDirectory, displayName);
            try (InputStream input = getContentResolver().openInputStream(source);
                 FileOutputStream output = new FileOutputStream(temporaryFile)) {
                if (input == null) throw new java.io.IOException("Document provider returned no stream");
                byte[] buffer = new byte[64 * 1024];
                long total = 0;
                int count;
                while ((count = input.read(buffer)) >= 0) {
                    if (count == 0) continue;
                    total += count;
                    if (total > MAX_REMOTE_TRANSFER_BYTES) {
                        throw new java.io.IOException("Remote file transfers are limited to 64 MiB");
                    }
                    output.write(buffer, 0, count);
                }
                output.flush();
            }
            nativeRemoteUploadSelected(temporaryFile.getAbsolutePath());
        } catch (Exception ignored) {
            if (temporaryFile != null) {
                temporaryFile.delete();
                File parent = temporaryFile.getParentFile();
                if (parent != null) parent.delete();
            }
            nativeRemoteUploadSelected("");
        }
    }

    private String documentDisplayName(Uri uri) {
        try (Cursor cursor = getContentResolver().query(
                uri, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                int column = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (column >= 0) return cursor.getString(column);
            }
        } catch (Exception ignored) {
            // A provider without a display name can still be handled below.
        }
        return "remote-file";
    }

    private void handleRemoteDownloadResult(int resultCode, Intent data) {
        if (resultCode != RESULT_OK || data == null || data.getData() == null) {
            nativeRemoteDownloadSelected("");
            return;
        }
        try {
            File temporaryFile = File.createTempFile("kwing-remote-download-", ".bin", getCacheDir());
            pendingRemoteDownloadUri = data.getData();
            pendingRemoteDownloadTempPath = temporaryFile.getAbsolutePath();
            nativeRemoteDownloadSelected(pendingRemoteDownloadTempPath);
        } catch (Exception ignored) {
            cancelRemoteDownload();
            nativeRemoteDownloadSelected("");
        }
    }

    private void handleRemoteDownloadExportResult(int resultCode, Intent data) {
        String sourcePath = pendingRemoteDownloadExportSourcePath;
        if (sourcePath == null) return;
        if (resultCode != RESULT_OK || data == null || data.getData() == null) {
            nativeRemoteDownloadExportFinished(false, "The export location was cancelled");
            return;
        }
        exportRemoteDownload(data.getData(), sourcePath);
    }

    private static native void nativePrivateKeySelected(byte[] contents);
    private static native void nativeRemoteUploadSelected(String path);
    private static native void nativeRemoteDownloadSelected(String path);
    private static native void nativeRemoteDownloadExportFinished(boolean succeeded, String message);
    private static native void nativeBackPressed();
}
