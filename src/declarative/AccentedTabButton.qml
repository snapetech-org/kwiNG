// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Controls as Controls
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Controls.TabButton {
    id: control

    property bool sidebar: false
    property real outerPadding: 0
    property color selectionSurface: Kirigami.Theme.backgroundColor
    readonly property color selectionAccent: checked
        ? WindowColorSchemes.withContrast(WindowColorSchemes.desktopAccent, Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 3)
        : WindowColorSchemes.desktopAccent

    // The KDE desktop style can paint a dialog tab's text without a content item.
    baselineOffset: contentItem ? contentItem.y + contentItem.baselineOffset : 0

    // Keep the marker on the outside edge, opposite terminal progress.
    // It follows selection even when keyboard focus is inside a pane.
    Rectangle {
        objectName: "tabSelectionIndicator"
        readonly property real thickness: control.sidebar ? 4 : 3
        readonly property real inset: Kirigami.Units.smallSpacing
        visible: control.checked
        z: 1
        width: control.sidebar ? thickness : Math.max(0, control.width - 2 * inset)
        height: control.sidebar ? Math.max(0, control.height - 2 * inset) : thickness
        x: control.sidebar ? (control.mirrored ? control.width - width - 1 : 1) : inset
        y: control.sidebar ? inset : control.Controls.TabBar.position === Controls.TabBar.Footer
            ? control.height - height - control.outerPadding : control.outerPadding
        radius: thickness / 2
        color: control.checked
            ? WindowColorSchemes.withContrast(control.selectionAccent, control.selectionSurface, control.Kirigami.Theme.textColor, 3)
            : "transparent"
    }
}
