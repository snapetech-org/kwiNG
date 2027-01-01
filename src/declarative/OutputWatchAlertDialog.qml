// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Controls.Dialog {
    id: dialog
    objectName: "outputWatchAlertDialog"
    required property TabModel sessionModel
    property TerminalSession activeSession: null
    property var pendingAlerts: []
    property int suppressedCount: 0
    property string alertTitle: ""
    property string alertMessage: ""

    modal: true
    focus: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 32)
    title: dialog.alertTitle || KI18n.i18nc("@title:window", "Output Watch Alert")
    standardButtons: Controls.Dialog.Ok

    function openForWatch(session: TerminalSession, alertTitle: string, message: string): void {
        if (session && (session.privatePane || dialog.sessionModel.indexOf(session) < 0)) return;
        const request = { session: session, title: alertTitle, message: message };
        if (dialog.visible || dialog.activeSession || dialog.suppressedCount > 0) {
            if (dialog.pendingAlerts.length < 8) {
                dialog.pendingAlerts = dialog.pendingAlerts.concat([request]);
            } else {
                ++dialog.suppressedCount;
            }
            return;
        }
        dialog.present(request);
    }

    function present(request: var): void {
        if (request.session && (request.session.privatePane || dialog.sessionModel.indexOf(request.session) < 0)) {
            Qt.callLater(dialog.advance);
            return;
        }
        if (request.session) dialog.sessionModel.activateSession(request.session);
        dialog.activeSession = request.session;
        dialog.alertTitle = request.title;
        dialog.alertMessage = request.message;
        dialog.open();
    }

    function advance(): void {
        if (dialog.visible) return;
        dialog.activeSession = null;
        while (dialog.pendingAlerts.length > 0) {
            const request = dialog.pendingAlerts[0];
            dialog.pendingAlerts = dialog.pendingAlerts.slice(1);
            if (!request.session || (!request.session.privatePane && dialog.sessionModel.indexOf(request.session) >= 0)) {
                dialog.present(request);
                return;
            }
        }
        if (dialog.suppressedCount > 0) {
            const count = dialog.suppressedCount;
            dialog.suppressedCount = 0;
            dialog.alertTitle = KI18n.i18nc("@title:window", "Additional Output Watch Alerts");
            dialog.alertMessage = KI18n.i18np("%1 alert was suppressed while this dialog was open.",
                "%1 alerts were suppressed while this dialog was open.", count);
            dialog.open();
        }
    }

    function discardSession(session: TerminalSession): void {
        dialog.pendingAlerts = dialog.pendingAlerts.filter(request => request.session !== session);
        if (dialog.activeSession === session) dialog.reject();
    }

    onClosed: {
        dialog.activeSession = null;
        Qt.callLater(dialog.advance);
    }

    Connections {
        target: dialog.activeSession
        ignoreUnknownSignals: true
        function onPrivatePaneChanged(): void {
            if (dialog.activeSession?.privatePane) dialog.reject();
        }
    }

    contentItem: ColumnLayout {
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "An output watch matched and opened this alert.")
            wrapMode: Text.WordWrap
        }
        Controls.TextArea {
            objectName: "outputWatchAlertMessage"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight + Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 12)
            readOnly: true
            selectByMouse: true
            wrapMode: TextEdit.Wrap
            text: dialog.alertMessage
            textFormat: Text.PlainText
            Accessible.name: KI18n.i18nc("@info:accessibility", "Output watch alert message")
        }
    }
}
