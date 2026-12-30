// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
package io.github.snapetech_org.kwing;

import android.app.NativeActivity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.view.KeyEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.window.OnBackInvokedDispatcher;
import android.view.inputmethod.InputMethodManager;
import java.io.InputStream;

public final class MainActivity extends NativeActivity {
    private static final int REQUEST_PRIVATE_KEY = 7401;
    private static final int MAX_PRIVATE_KEY_BYTES = 128 * 1024;
    private final AndroidBackNavigation backNavigation = new AndroidBackNavigation();
    private boolean television;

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

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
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

    private static native void nativePrivateKeySelected(byte[] contents);
    private static native void nativeBackPressed();
}
