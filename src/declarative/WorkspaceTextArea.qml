// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
import QtQuick
import QtQuick.Controls as Controls
import org.kde.ki18n

// Workspace forms must allow reaching the next control without editing text.
// Keep literal indentation available to editors and multiline drafts.
Controls.TextArea {
    id: field
    property int maximumLength: -1
    Accessible.description: readOnly ? "" : KI18n.i18nc("@info", "Tab moves focus. Ctrl+Tab inserts a tab.")
    onTextChanged: {
        if (field.maximumLength >= 0 && field.text.length > field.maximumLength)
            field.remove(field.maximumLength, field.text.length);
    }
    Keys.priority: Keys.BeforeItem
    Keys.onShortcutOverride: event => {
        if (!field.readOnly && event.key === Qt.Key_Tab && event.modifiers === Qt.ControlModifier)
            event.accepted = true;
    }
    Keys.onTabPressed: event => {
        if (!field.readOnly && event.modifiers === Qt.ControlModifier) {
            const start = field.selectionStart;
            field.remove(start, field.selectionEnd);
            field.insert(start, "\t");
            field.cursorPosition = start + 1;
        } else {
            field.nextItemInFocusChain(true)?.forceActiveFocus(Qt.TabFocusReason);
        }
        event.accepted = true;
    }
    Keys.onBacktabPressed: event => {
        field.nextItemInFocusChain(false)?.forceActiveFocus(Qt.BacktabFocusReason);
        event.accepted = true;
    }
}
