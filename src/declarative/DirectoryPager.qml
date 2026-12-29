// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n

RowLayout {
    id: pager
    required property var page
    required property bool busy
    required property var location
    property var past: []
    property var future: []
    signal restore(var state)
    signal move(string cursor, bool previous)
    signal cancel()
    function clear(): void { past = []; future = []; }
    function remember(): void {
        if (location.path) past = past.slice(-31).concat([location]);
        future = [];
    }
    function travel(back: bool): void {
        const list = back ? past : future;
        if (!list.length || busy) return;
        const target = list[list.length - 1];
        if (back) {
            future = future.concat([location]);
            past = past.slice(0, -1);
        } else {
            past = past.concat([location]);
            future = future.slice(0, -1);
        }
        restore(target);
    }
    Controls.ToolButton {
        icon.name: "go-previous"
        text: KI18n.i18nc("@action:button", "Back")
        display: Controls.AbstractButton.IconOnly
        enabled: !pager.busy && pager.past.length > 0
        onClicked: pager.travel(true)
        Controls.ToolTip.text: text
        Controls.ToolTip.visible: hovered || activeFocus
    }
    Controls.ToolButton {
        icon.name: "go-next"
        text: KI18n.i18nc("@action:button", "Forward")
        display: Controls.AbstractButton.IconOnly
        enabled: !pager.busy && pager.future.length > 0
        onClicked: pager.travel(false)
        Controls.ToolTip.text: text
        Controls.ToolTip.visible: hovered || activeFocus
    }
    Controls.Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        elide: Text.ElideRight
        Accessible.role: Accessible.StatusBar
        text: pager.busy ? KI18n.i18nc("@info", "Reading folder…")
            : !pager.page.total ? KI18n.i18nc("@info", "No matching entries")
            : KI18n.i18nc("@info", "%1–%2 of %3", pager.page.before + 1, pager.page.total - pager.page.after, pager.page.total)
    }
    Controls.Button {
        visible: pager.busy
        text: KI18n.i18nc("@action:button", "Cancel")
        onClicked: pager.cancel()
    }
    Controls.Button {
        visible: !pager.busy && (pager.page.before > 0 || pager.page.after > 0)
        enabled: pager.page.before > 0
        text: KI18n.i18nc("@action:button", "Previous")
        onClicked: pager.move(pager.page.first, true)
    }
    Controls.Button {
        visible: !pager.busy && (pager.page.before > 0 || pager.page.after > 0)
        enabled: pager.page.after > 0
        text: KI18n.i18nc("@action:button", "Next")
        onClicked: pager.move(pager.page.last, false)
    }
}
