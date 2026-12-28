// SPDX-FileCopyrightText: 2021 Felipe Kinoshita <kinofhek@gmail.com>
// SPDX-FileCopyrightText: 2023 Michael Lang <criticaltemp@protonmail.com>
// SPDX-FileCopyrightText: 2025 Devin Lin <devin@kde.org>
// SPDX-FileCopyrightText: 2026 Kwi contributors
// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Templates as T
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing.terminal as Terminal

T.ProgressBar {
    id: root

    required property Terminal.Session session
    readonly property bool hasProgress: session && !session.finished && session.progressState !== Terminal.Session.None
    readonly property string description: {
        if (!hasProgress)
            return "";

        switch (session.progressState) {
        case Terminal.Session.Normal:
            return session.progressPercent >= 0 ? KI18n.i18nc("@info:tooltip", "Progress: %1%", session.progressPercent) : KI18n.i18nc("@info:tooltip", "In progress");
        case Terminal.Session.Error:
            return session.progressPercent >= 0 ? KI18n.i18nc("@info:tooltip", "Error: %1%", session.progressPercent) : KI18n.i18nc("@info:tooltip", "Error");
        case Terminal.Session.Indeterminate:
            return KI18n.i18nc("@info:tooltip", "In progress");
        case Terminal.Session.Paused:
            return session.progressPercent >= 0 ? KI18n.i18nc("@info:tooltip", "Paused: %1%", session.progressPercent) : KI18n.i18nc("@info:tooltip", "Paused");
        default:
            return "";
        }
    }

    implicitHeight: Kirigami.Units.smallSpacing
    visible: hasProgress
    from: 0
    to: 100
    value: Math.max(0, session ? session.progressPercent : -1)
    indeterminate: hasProgress && (session.progressState === Terminal.Session.Indeterminate || (session.progressPercent < 0 && session.progressState !== Terminal.Session.Paused))
    Accessible.description: description
    palette.highlight: session && session.progressState === Terminal.Session.Error ? Kirigami.Theme.negativeTextColor : session && session.progressState === Terminal.Session.Paused ? Kirigami.Theme.neutralTextColor : Kirigami.Theme.highlightColor

    background: Rectangle {
        color: root.palette.highlight
        opacity: 0.3
    }

    contentItem: Item {
        id: progressContent

        clip: root.indeterminate
        scale: root.mirrored ? -1 : 1

        Rectangle {
            property real phase: 0

            x: root.indeterminate ? (progressContent.width + width) * (Kirigami.Units.longDuration > 0 ? phase : 0.5) - width : 0
            width: progressContent.width * (root.indeterminate ? 0.25 : root.position)
            height: progressContent.height
            color: root.palette.highlight

            NumberAnimation on phase {
                from: 0
                to: 1
                duration: 1200
                loops: Animation.Infinite
                running: root.visible && root.indeterminate && Kirigami.Units.longDuration > 0
            }
        }
    }
}
