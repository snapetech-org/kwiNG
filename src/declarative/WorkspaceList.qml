// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls

// One tab stop, even for virtualized lists. Moving the cursor never commits
// a selection. A disabled row remains inspectable without becoming actionable.
ListView {
    id: list
    required property string listName
    property bool readingOnly: false
    property bool nestedControls: false
    readonly property bool hasCursor: activeFocus && currentIndex >= 0
    activeFocusOnTab: count > 0 || activeFocus
    keyNavigationEnabled: false
    onCountChanged: if (!count && activeFocus) nextItemInFocusChain(true)?.forceActiveFocus(Qt.TabFocusReason)
    Accessible.name: listName
    Accessible.role: Accessible.List
    Accessible.focusable: count > 0
    Accessible.description: currentItem?.Accessible.name ?? ""
    onActiveFocusChanged: if (activeFocus) reveal()
    onCurrentIndexChanged: if (activeFocus) reveal()

    function reveal(): void {
        if (!count) return;
        if (currentIndex < 0) {
            currentIndex = 0;
            return;
        }
        positionViewAtIndex(currentIndex, ListView.Contain);
        if (!nestedControls && currentItem?.enabled)
            currentItem.forceActiveFocus(Qt.TabFocusReason);
        else if (!currentItem?.enabled && currentItem)
            list.Accessible.announce([currentItem.Accessible.name, currentItem.Accessible.description].join(" "), Accessible.Polite);
    }
    function moveTo(row: int): void {
        if (!count) return;
        const next = Math.max(0, Math.min(count - 1, row));
        if (currentIndex === next && activeFocus) return;
        currentIndex = next;
        if (!activeFocus) forceActiveFocus(Qt.TabFocusReason);
        if (nestedControls && currentItem) currentItem.forceActiveFocus(Qt.TabFocusReason);
    }
    function activateRow(): void {
        const row = currentItem as Controls.AbstractButton;
        if (row?.enabled && !readingOnly) row.click();
    }
    Keys.onPressed: event => {
        if (event.modifiers !== Qt.NoModifier || !count) return;
        const step = Math.max(1, Math.floor(height / Math.max(1, currentItem?.height ?? height)));
        switch (event.key) {
        case Qt.Key_Home: moveTo(0); break;
        case Qt.Key_End: moveTo(count - 1); break;
        case Qt.Key_PageUp: moveTo(currentIndex - step); break;
        case Qt.Key_PageDown: moveTo(currentIndex + step); break;
        case Qt.Key_Up: moveTo(currentIndex - 1); break;
        case Qt.Key_Down: moveTo(currentIndex + 1); break;
        case Qt.Key_Return:
        case Qt.Key_Enter:
        case Qt.Key_Space:
            if (nestedControls || readingOnly) return;
            if (!event.isAutoRepeat) activateRow();
            break;
        default: return;
        }
        event.accepted = true;
    }
    // Independent of selection, hover, theme-provided delegate highlights and check state.
    Rectangle {
        parent: list.contentItem
        visible: list.hasCursor && !!list.currentItem
        x: list.currentItem?.x ?? 0
        y: list.currentItem?.y ?? 0
        width: list.currentItem?.width ?? 0
        height: list.currentItem?.height ?? 0
        z: 10
        border.width: 2
        border.color: list.palette.text
        color: "transparent"
        Accessible.ignored: true
    }
}
