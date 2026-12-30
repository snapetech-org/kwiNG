// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick.Dialogs as Dialogs
import org.kde.ki18n

Dialogs.FileDialog {
    objectName: "saveOutputDialog"

    required property var appWindow
    property var targetSession: null
    property string selectionRevision: ""

    title: selectionRevision.length > 0 ? KI18n.i18nc("@title:window", "Save Selected Terminal Text")
        : KI18n.i18nc("@title:window", "Save Terminal Output")
    fileMode: Dialogs.FileDialog.SaveFile
    defaultSuffix: selectedNameFilter.index === 1 ? "jsonl" : "txt"
    nameFilters: [KI18n.i18nc("@item:inlistbox", "Plain text (*.txt)"),
        KI18n.i18nc("@item:inlistbox", "Structured text, export timestamp (*.jsonl)"), KI18n.i18nc("@item:inlistbox", "All files (*)")]

    onAccepted: {
        appWindow.desktopIntegration.exportOutput(selectedFile, targetSession, selectedNameFilter.index === 1, selectionRevision);
        targetSession = null;
        selectionRevision = "";
        appWindow.focusTerminal();
    }

    onRejected: {
        targetSession = null;
        selectionRevision = "";
        appWindow.focusTerminal();
    }
}
