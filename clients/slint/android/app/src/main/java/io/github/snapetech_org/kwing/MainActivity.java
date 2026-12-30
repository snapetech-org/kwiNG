// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
package io.github.snapetech_org.kwing;

import android.app.NativeActivity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Bundle;
import android.view.KeyEvent;
import java.io.InputStream;

public final class MainActivity extends NativeActivity {
    private static final int REQUEST_PRIVATE_KEY = 7401;
    private static final int MAX_PRIVATE_KEY_BYTES = 128 * 1024;
    private boolean television;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        television = getPackageManager().hasSystemFeature(PackageManager.FEATURE_LEANBACK);
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (!television) return super.dispatchKeyEvent(event);
        int keyCode = TvRemoteNavigation.tabKeyCode(event.getKeyCode());
        if (keyCode == event.getKeyCode()) return super.dispatchKeyEvent(event);
        int metaState = TvRemoteNavigation.tabMetaState(event.getKeyCode(), event.getMetaState());
        KeyEvent tabEvent = new KeyEvent(
            event.getDownTime(), event.getEventTime(), event.getAction(), keyCode,
            event.getRepeatCount(), metaState, event.getDeviceId(), event.getScanCode(),
            event.getFlags(), event.getSource()
        );
        return super.dispatchKeyEvent(tabEvent);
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
}
