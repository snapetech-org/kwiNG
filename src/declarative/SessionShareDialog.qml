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
    objectName: "sessionShareDialog"
    required property TabModel sessionModel
    required property SessionShare sharing
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - 32, Kirigami.Units.gridUnit * 45)
    height: Math.min(parent.height - 32, Kirigami.Units.gridUnit * 35)
    title: KI18n.i18nc("@title:window","Secure Session Sharing")
    standardButtons: Controls.Dialog.Close
    onAboutToShow: { consent.checked = false; invite.clear(); reveal.checked = false; draft.clear(); }
    onClosed: { invite.clear(); reveal.checked = false; consent.checked = false; draft.clear(); }
    contentItem: ColumnLayout {
        Kirigami.InlineMessage {
            Layout.fillWidth: true; visible: true
            type: dialog.sharing.hosting ? Kirigami.MessageType.Warning : Kirigami.MessageType.Information
            text: KI18n.i18nc("@info","Only localhost is accepted. For a remote peer, establish an authenticated SSH port forward first. No Internet listener or relay; no stored transcript. Recent visible and retained text (up to 256 rows) may include credentials. Private panes and alternate screens cannot be shared.")
        }
        RowLayout {
            visible: !dialog.sharing.hosting && !dialog.sharing.joining
            Controls.RadioButton { id: hostMode; text: KI18n.i18nc("@option:radio","Share this pane"); checked: true; onToggled: consent.checked = false }
            Controls.RadioButton { text: KI18n.i18nc("@option:radio","Join a peer"); onToggled: consent.checked = false }
        }
        Controls.CheckBox {
            id: drafts; visible: !dialog.sharing.hosting && !dialog.sharing.joining && hostMode.checked
            text: KI18n.i18nc("@option:check","Allow peer to suggest single-line drafts")
            onToggled: consent.checked = false
        }
        Controls.Label {
            Layout.fillWidth: true; visible: drafts.visible; wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info","View-only by default. Suggested text never enters the terminal automatically; the host must approve it in the original current pane. No Enter is appended.")
        }
        RowLayout {
            visible: !dialog.sharing.hosting && !dialog.sharing.joining && !hostMode.checked
            Controls.SpinBox { id: localPort; from: 1; to: 65535; value: 22222; editable: true; Accessible.name: KI18n.i18nc("@info:accessibility","Forwarded localhost port"); onValueChanged: consent.checked = false }
            Controls.TextField {
                id: invite; Layout.fillWidth: true; maximumLength: 64
                echoMode: TextInput.Password; placeholderText: KI18n.i18nc("@info:placeholder","One-time invitation")
                Accessible.name: placeholderText; inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhHiddenText
                onTextChanged: consent.checked = false
            }
        }
        Controls.CheckBox {
            id: consent; visible: !dialog.sharing.hosting && !dialog.sharing.joining
            text: hostMode.checked ? KI18n.i18nc("@option:check","I reviewed the pane and understand recent text is shared")
                : KI18n.i18nc("@option:check","I established and verified the SSH tunnel or local peer")
        }
        Controls.Button {
            visible: consent.visible
            enabled: consent.checked
            text: hostMode.checked ? KI18n.i18nc("@action:button","Start 10-minute invitation") : KI18n.i18nc("@action:button","Join locally")
            onClicked: {
                if (hostMode.checked) dialog.sharing.host(dialog.sessionModel,drafts.checked,true);
                else dialog.sharing.join(localPort.value,invite.text,true);
                invite.clear(); consent.checked = false;
            }
        }
        ColumnLayout {
            visible: dialog.sharing.hosting && !dialog.sharing.connected
            Controls.Label { Layout.fillWidth: true; text: KI18n.i18nc("@info","Host loopback port: %1",dialog.sharing.port) }
            Controls.Label { Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info","On the peer machine, use your trusted SSH account on this host: ssh -N -L 22222:127.0.0.1:%1 user@host . Join through port 22222. Send the one-time invitation separately.",dialog.sharing.port) }
            Controls.CheckBox { id: reveal; text: KI18n.i18nc("@option:check","Reveal invitation") }
            Controls.TextField { Layout.fillWidth: true; readOnly: true; selectByMouse: true
                echoMode: reveal.checked ? TextInput.Normal : TextInput.Password; text: dialog.sharing.invitation
                Accessible.name: KI18n.i18nc("@info:accessibility","One-time invitation") }
        }
        Controls.ScrollView {
            Layout.fillWidth: true; Layout.fillHeight: true; visible: dialog.sharing.connected
            Controls.TextArea {
                text: dialog.sharing.output; readOnly: true; textFormat: TextEdit.PlainText; wrapMode: TextEdit.WrapAnywhere
                selectByMouse: true; Accessible.name: KI18n.i18nc("@info:accessibility","Recent shared terminal text")
            }
        }
        RowLayout {
            visible: dialog.sharing.connected && dialog.sharing.joining && dialog.sharing.draftsAllowed
            Controls.TextField { id: draft; Layout.fillWidth: true; maximumLength: 2048; placeholderText: KI18n.i18nc("@info:placeholder","Suggest a draft for host review"); Accessible.name: placeholderText }
            Controls.Button { text: KI18n.i18nc("@action:button","Suggest"); enabled: draft.text.length > 0; onClicked: { if(dialog.sharing.suggest(draft.text)) draft.clear(); } }
        }
        ColumnLayout {
            visible: dialog.sharing.hosting && dialog.sharing.pendingDraft.length > 0
            Controls.Label { Layout.fillWidth: true; text: KI18n.i18nc("@info","Incoming draft — review carefully") }
            Controls.TextArea { Layout.fillWidth: true; readOnly: true; textFormat: TextEdit.PlainText; wrapMode: TextEdit.WrapAnywhere; text: dialog.sharing.pendingDraft }
            RowLayout {
                Controls.Button { text: KI18n.i18nc("@action:button","Decline"); onClicked: dialog.sharing.approve(false) }
                Controls.Button { text: KI18n.i18nc("@action:button","Paste reviewed draft only"); onClicked: dialog.sharing.approve(true) }
            }
        }
        Item { Layout.fillHeight: true; visible: !dialog.sharing.connected }
        RowLayout {
            Controls.Label { Layout.fillWidth: true; text: dialog.sharing.message; textFormat: Text.PlainText; wrapMode: Text.WordWrap }
            Controls.Button { visible: dialog.sharing.hosting || dialog.sharing.joining; text: KI18n.i18nc("@action:button","Stop sharing"); onClicked: dialog.sharing.stop() }
        }
    }
}
