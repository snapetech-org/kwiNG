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
    onAboutToShow: { consent.checked = false; resumeConsent.checked=false; invite.clear(); reveal.checked = false; draft.clear(); if(!sharing.hosting&&!sharing.joining){drafts.checked=false;alternate.checked=false;history.checked=false;} }
    onClosed: { invite.clear(); reveal.checked = false; consent.checked = false; resumeConsent.checked=false; draft.clear(); }
    contentItem: ColumnLayout {
        Kirigami.InlineMessage {
            Layout.fillWidth: true; visible: true
            type: dialog.sharing.hosting ? Kirigami.MessageType.Warning : Kirigami.MessageType.Information
            text: KI18n.i18nc("@info","Only localhost is accepted. For a remote peer, establish an authenticated SSH port forward first. No Internet listener or relay; no stored transcript. The graphical viewport and optionally retained text (up to 256 rows) can contain credentials and images. Private panes are never shared. Alternate-screen apps require separate consent. Up to eight guests may join using distinct one-time invitations.")
        }
        RowLayout {
            visible: !dialog.sharing.hosting && !dialog.sharing.joining
            Controls.RadioButton { id: hostMode; text: KI18n.i18nc("@option:radio","Share this pane"); checked: true; onToggled: consent.checked = false }
            Controls.RadioButton { text: KI18n.i18nc("@option:radio","Join a peer"); onToggled: consent.checked = false }
        }
        Controls.CheckBox {
            id: drafts; visible: !dialog.sharing.hosting && !dialog.sharing.joining && hostMode.checked
            text: KI18n.i18nc("@option:check","Allow single-line draft suggestions for new guests (adjust per guest)")
            onToggled: consent.checked = false
        }
        Controls.CheckBox {
            id: alternate
            visible: drafts.visible
            text: KI18n.i18nc("@option:check","Include alternate-screen apps (editors, TUIs)")
            onToggled: consent.checked = false
        }
        Controls.CheckBox {
            id:history; visible:drafts.visible
            text:KI18n.i18nc("@option:check","Include retained terminal history (not just current viewport)")
            onToggled:consent.checked=false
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
            text: hostMode.checked ? KI18n.i18nc("@option:check","I reviewed the pane and selected what to share")
                : KI18n.i18nc("@option:check","I established and verified the SSH tunnel or local peer")
        }
        Controls.Button {
            visible: consent.visible
            enabled: consent.checked
            text: hostMode.checked ? KI18n.i18nc("@action:button","Start 10-minute invitation") : KI18n.i18nc("@action:button","Join locally")
            Accessible.description: enabled ? "" : hostMode.checked
                ? KI18n.i18nc("@info:accessibility", "Review what will be shared and confirm before starting the invitation.")
                : KI18n.i18nc("@info:accessibility", "Verify the local peer and tunnel, then confirm before joining.")
            onClicked: {
                if (hostMode.checked) dialog.sharing.hostWithScope(dialog.sessionModel,drafts.checked,alternate.checked,history.checked,true);
                else dialog.sharing.join(localPort.value,invite.text,true);
                invite.clear(); consent.checked = false;
            }
        }
        ColumnLayout {
            visible: dialog.sharing.hosting && dialog.sharing.invitation.length > 0
            Controls.Label { Layout.fillWidth: true; text: KI18n.i18nc("@info","Host loopback port: %1",dialog.sharing.port) }
            Controls.Label { Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info","On the peer machine, use your trusted SSH account on this host: ssh -N -L 22222:127.0.0.1:%1 user@host . Join through port 22222. Send a distinct one-time invitation separately to each guest.",dialog.sharing.port) }
            Controls.CheckBox { id: reveal; text: KI18n.i18nc("@option:check","Reveal invitation") }
            Controls.TextField { Layout.fillWidth: true; readOnly: true; selectByMouse: true
                echoMode: reveal.checked ? TextInput.Normal : TextInput.Password; text: dialog.sharing.invitation
                Accessible.name: KI18n.i18nc("@info:accessibility","One-time invitation") }
        }
        RowLayout {
            visible: dialog.sharing.hosting
            Controls.Label { text: KI18n.i18nc("@info", "%1 of 8 guests", dialog.sharing.peerCount); Layout.fillWidth: true }
            Controls.Button { text: KI18n.i18nc("@action:button","Pause stream"); visible:!dialog.sharing.paused; onClicked:dialog.sharing.setPaused(true,true) }
            Controls.Button { text: KI18n.i18nc("@action:button","New one-time invitation"); enabled: dialog.sharing.peerCount < 8 && !dialog.sharing.paused
                Accessible.description: enabled ? "" : dialog.sharing.paused
                    ? KI18n.i18nc("@info:accessibility", "Resume the reviewed sharing stream before creating another invitation.")
                    : KI18n.i18nc("@info:accessibility", "The maximum of eight guests has already joined.")
                onClicked: { reveal.checked = false; dialog.sharing.inviteNext(); } }
        }
        Controls.CheckBox {
            id:resumeConsent
            visible:dialog.sharing.hosting&&dialog.sharing.paused
            text:KI18n.i18nc("@option:check","I reviewed the current viewport for resumed sharing (no retained history)")
            onVisibleChanged:checked=false
        }
        Controls.Button {
            visible:resumeConsent.visible; enabled:resumeConsent.checked
            text:KI18n.i18nc("@action:button","Resume viewport sharing")
            Accessible.description: enabled ? "" : KI18n.i18nc("@info:accessibility", "Review the current viewport and confirm before resuming sharing.")
            onClicked:{dialog.sharing.setPaused(false,true);resumeConsent.checked=false;}
        }
        Controls.ScrollView {
            visible: dialog.sharing.hosting && dialog.sharing.peerCount > 0
            Layout.fillWidth: true; Layout.preferredHeight: Math.min(Kirigami.Units.gridUnit * 5, guestList.implicitHeight)
            contentWidth: availableWidth
            ColumnLayout {
                id: guestList; width: parent.width
                Repeater {
                    model: dialog.sharing.peers
                    delegate: RowLayout {
                        id: guestRow
                        required property var modelData
                        Controls.Label { Layout.fillWidth: true; text: guestRow.modelData.label; textFormat: Text.PlainText }
                        Controls.Button {
                            text:guestRow.modelData.drafts?KI18n.i18nc("@action:button","Make view-only"):KI18n.i18nc("@action:button","Allow draft suggestions")
                            Accessible.name: KI18n.i18nc("@action:button", "%1: %2", guestRow.modelData.label, text)
                            enabled:!dialog.sharing.paused
                            Accessible.description: enabled ? "" : KI18n.i18nc("@info:accessibility", "Resume sharing after reviewing the viewport to change this guest's draft access.")
                            onClicked:dialog.sharing.setGuestDrafts(guestRow.modelData.id,!guestRow.modelData.drafts,true)
                        }
                        Controls.Button {
                            text: KI18n.i18nc("@action:button","Revoke")
                            Accessible.name: KI18n.i18nc("@action:button", "Revoke access for %1", guestRow.modelData.label)
                            onClicked: dialog.sharing.revoke(guestRow.modelData.id)
                        }
                    }
                }
            }
        }
        Controls.TabBar {
            id: displayMode; Layout.fillWidth: true; visible: dialog.sharing.connected
            AccentedTabButton { text: KI18n.i18nc("@title:tab","Graphical viewport") }
            AccentedTabButton { text: KI18n.i18nc("@title:tab","Accessible text") }
        }
        SharedScreenView {
            sharing: dialog.sharing
            Layout.fillWidth: true; Layout.fillHeight: true
            visible: dialog.sharing.connected && !dialog.sharing.paused && displayMode.currentIndex === 0 && dialog.sharing.hasScreen
            Accessible.name: KI18n.i18nc("@info:accessibility","Read-only shared terminal; accessible text in adjacent tab")
            Accessible.role: Accessible.Graphic
        }
        Controls.ScrollView {
            Layout.fillWidth: true; Layout.fillHeight: true
            visible: dialog.sharing.connected && !dialog.sharing.paused && (displayMode.currentIndex === 1 || !dialog.sharing.hasScreen)
            WorkspaceTextArea {
                text: dialog.sharing.output; readOnly: true; textFormat: TextEdit.PlainText; wrapMode: TextEdit.WrapAnywhere
                selectByMouse: true; Accessible.name: KI18n.i18nc("@info:accessibility","Recent shared terminal text")
            }
        }
        RowLayout {
            visible: dialog.sharing.connected && dialog.sharing.joining && dialog.sharing.draftsAllowed && !dialog.sharing.paused
            Controls.TextField { id: draft; Layout.fillWidth: true; maximumLength: 2048; placeholderText: KI18n.i18nc("@info:placeholder","Suggest a draft for host review"); Accessible.name: placeholderText }
            Controls.Button { text: KI18n.i18nc("@action:button","Suggest"); enabled: draft.text.length > 0
                Accessible.description: enabled ? "" : KI18n.i18nc("@info:accessibility", "Enter a draft for the host to review.")
                onClicked: { if(dialog.sharing.suggest(draft.text)) draft.clear(); } }
        }
        ColumnLayout {
            visible: dialog.sharing.hosting && dialog.sharing.pendingDraft.length > 0
            Controls.Label { Layout.fillWidth: true; text: KI18n.i18nc("@info","Incoming draft from %1 — review carefully",dialog.sharing.pendingPeer) }
            WorkspaceTextArea {
                Layout.fillWidth: true
                readOnly: true
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.WrapAnywhere
                text: dialog.sharing.pendingDraft
                Accessible.name: KI18n.i18nc("@info:accessibility", "Incoming draft for review")
            }
            RowLayout {
                Controls.Button { text: KI18n.i18nc("@action:button","Decline"); onClicked: dialog.sharing.approve(false) }
                Controls.Button { text: KI18n.i18nc("@action:button","Paste reviewed draft only"); onClicked: dialog.sharing.approve(true) }
            }
        }
        Controls.Label { Layout.fillWidth:true; visible:dialog.sharing.paused; wrapMode:Text.WordWrap
            text:KI18n.i18nc("@info","Stream paused. Previously received content cannot be recalled. Resume only after reviewing the current screen.") }
        Item { Layout.fillHeight: true; visible: !dialog.sharing.connected || dialog.sharing.paused }
        RowLayout {
        Controls.Label {
            Layout.fillWidth: true
            text: dialog.sharing.message
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
        }
            Controls.Button { visible: dialog.sharing.hosting || dialog.sharing.joining; text: KI18n.i18nc("@action:button","Stop sharing"); onClicked: dialog.sharing.stop() }
        }
    }
}
