// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

import Qt.labs.platform as Platform
import org.kde.kirigami as Kirigami

Platform.MenuItem {
    id: root

    required property Kirigami.Action action
    property string labelOverride: ""
    property bool hasIconOverride: false
    property string iconNameOverride: ""
    property url iconSourceOverride: ""

    text: labelOverride.length > 0 ? labelOverride : action?.text ?? ""
    icon.name: hasIconOverride ? iconNameOverride : action?.icon.name ?? ""
    icon.source: hasIconOverride ? iconSourceOverride : action?.icon.source ?? ""
    shortcut: action?.shortcut ?? ""
    enabled: action?.enabled ?? false
    visible: action?.visible ?? true
    checkable: action?.checkable ?? false
    checked: action?.checked ?? false
    separator: action?.separator ?? false
    role: Platform.MenuItem.NoRole

    onTriggered: action?.trigger()
}
