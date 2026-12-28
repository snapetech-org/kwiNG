// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Kirigami.Icon {
    required property bool pending
    property color surface: Kirigami.Theme.backgroundColor
    readonly property string description: pending ? KI18n.i18nc("@info:status", "Terminal bell") : ""

    visible: pending
    Layout.preferredWidth: Kirigami.Units.iconSizes.small
    Layout.preferredHeight: Kirigami.Units.iconSizes.small
    source: pending ? "notification-active" : ""
    fallback: "notifications"
    isMask: true
    color: !pending ? "transparent" : selected ? Kirigami.Theme.highlightedTextColor
        : WindowColorSchemes.withContrast(Kirigami.Theme.neutralTextColor, surface, Kirigami.Theme.textColor, 3)
    // The parent names the bell together with the tab or pane it belongs to.
    Accessible.ignored: true
}
