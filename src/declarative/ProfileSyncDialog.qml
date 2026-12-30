// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing
Controls.Dialog {
    id: dialog
    required property TabModel sessionModel
    required property ProfileSync sync
    required property bool accountSyncActive
    property url folder
    function startReason(): string {
        if (!sync.available) return KI18n.i18nc("@info:accessibility", "The profile sync provider is unavailable.");
        if (accountSyncActive) return KI18n.i18nc("@info:accessibility", "Stop account-wide sync before starting profile sync.");
        if (sync.busy) return KI18n.i18nc("@info:accessibility", "Wait for the current profile sync operation to finish.");
        if (!consent.checked) return KI18n.i18nc("@info:accessibility", "Review and allow automatic profile updates first.");
        if (names.currentText.length === 0) return KI18n.i18nc("@info:accessibility", "Choose a user-owned profile.");
        if (channel.text.length === 0) return KI18n.i18nc("@info:accessibility", "Enter a shared channel name.");
        if (dialog.folder.toString().length === 0) return KI18n.i18nc("@info:accessibility", "Choose a shared folder.");
        if (pass.text.length < 12) return KI18n.i18nc("@info:accessibility", "Enter a passphrase with at least 12 characters.");
        return "";
    }
    function resolveReason(): string {
        if (sync.busy) return KI18n.i18nc("@info:accessibility", "Wait for the current profile sync operation to finish.");
        if (!review.checked) return KI18n.i18nc("@info:accessibility", "Review and confirm the selected conflict version first.");
        if (choice.currentIndex < 0) return KI18n.i18nc("@info:accessibility", "Choose a reviewed conflict version.");
        return "";
    }
    modal: true; anchors.centerIn: parent
    width: Math.min(parent.width-24,Kirigami.Units.gridUnit*44)
    height: Math.min(parent.height-24,Kirigami.Units.gridUnit*34)
    title: KI18n.i18nc("@title:window","Continuous Encrypted Profile Sync")
    standardButtons: Controls.Dialog.Close
    onAboutToShow: { names.model = sessionModel.syncableProfiles(); consent.checked=false; pass.clear(); }
    onClosed: { pass.clear(); consent.checked=false; review.checked=false; }
    Dialogs.FolderDialog { id: shared; title: KI18n.i18nc("@title:window","Choose an existing synchronized folder"); onAccepted: {dialog.folder=selectedFolder;consent.checked=false;} }
    contentItem: ColumnLayout {
        Controls.Label { Layout.fillWidth: true; wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info","Choose one user-owned launch profile and the same channel name, shared folder, profile name and passphrase on each device. Sync runs every 30 seconds while kwiNG is running, even when the dialog closes. Independent launch, appearance and key mapping edits merge automatically; competing edits require review. No profile executes automatically. Local environment variables and credentials are never synchronized.") }
        Kirigami.InlineMessage { Layout.fillWidth:true; visible:dialog.accountSyncActive&&!dialog.sync.active; type:Kirigami.MessageType.Warning; text:KI18n.i18nc("@info","Stop account-wide sync before starting a separate profile channel.") }
        GridLayout {
            Layout.fillWidth: true; columns: 2; visible: !dialog.sync.active
            Controls.Label { text: KI18n.i18nc("@label","Profile") }
            Controls.ComboBox { id: names; Layout.fillWidth:true; Accessible.name: KI18n.i18nc("@info:accessibility","User-owned profile"); onActivated: consent.checked=false }
            Controls.Label { text: KI18n.i18nc("@label","Channel") }
            Controls.TextField { id: channel; Layout.fillWidth:true; placeholderText:"engineering-shell"; maximumLength:40
                Accessible.name:KI18n.i18nc("@info:accessibility","Shared channel name"); onTextChanged: consent.checked=false }
            Controls.Label { text: KI18n.i18nc("@label","Shared folder") }
            RowLayout {
                Layout.fillWidth:true
                Controls.Label { Layout.fillWidth:true; text: dialog.folder.toString(); elide:Text.ElideMiddle; textFormat:Text.PlainText }
                Controls.Button { text:KI18n.i18nc("@action:button","Choose…"); onClicked: shared.open() }
            }
            Controls.Label { text:KI18n.i18nc("@label","Passphrase") }
            Controls.TextField { id:pass; Layout.fillWidth:true; echoMode:TextInput.Password; maximumLength:1024
                Accessible.name:KI18n.i18nc("@info:accessibility","Independent sync passphrase"); inputMethodHints:Qt.ImhSensitiveData|Qt.ImhNoPredictiveText|Qt.ImhHiddenText; onTextChanged:consent.checked=false }
        }
        Controls.CheckBox { id:consent; visible:!dialog.sync.active; text:KI18n.i18nc("@option:check","Allow automatic updates to this profile's launch, appearance and key mappings, including inserted mapping text") }
        RowLayout {
            Controls.Button { text:KI18n.i18nc("@action:button","Start continuous sync"); visible:!dialog.sync.active
                enabled:dialog.sync.available&&!dialog.accountSyncActive&&!dialog.sync.busy&&consent.checked&&names.currentText.length>0&&channel.text.length>0&&dialog.folder.toString().length>0&&pass.text.length>=12
                Accessible.description:enabled?"":dialog.startReason()
                onClicked:{ if(dialog.sync.start(dialog.sessionModel,dialog.folder,channel.text,names.currentText,pass.text,true))pass.clear();consent.checked=false; } }
            Controls.Button { text:KI18n.i18nc("@action:button","Sync now"); visible:dialog.sync.active; enabled:!dialog.sync.busy
                Accessible.description:enabled?"":KI18n.i18nc("@info:accessibility","Wait for the current profile sync operation to finish.")
                onClicked:dialog.sync.poll() }
            Controls.Button { text:KI18n.i18nc("@action:button","Stop synchronization"); visible:dialog.sync.active; onClicked:dialog.sync.stop() }
            Controls.BusyIndicator { running:dialog.sync.busy; visible:running; Accessible.name:KI18n.i18nc("@info:accessibility","Profile synchronization in progress") }
        }
        Controls.ScrollView {
            Layout.fillWidth:true; Layout.fillHeight:true; visible:dialog.sync.conflict.length>0
            Controls.TextArea { readOnly:true; textFormat:TextEdit.PlainText; text:dialog.sync.conflict; wrapMode:TextEdit.WrapAnywhere; Accessible.name:KI18n.i18nc("@info:accessibility","Conflicting local and remote launch profiles") }
        }
        RowLayout {
            visible:dialog.sync.conflict.length>0
            Controls.ComboBox { id:choice; Layout.fillWidth:true; textRole:"label";valueRole:"id";model:dialog.sync.choices; onActivated:review.checked=false; Accessible.name:KI18n.i18nc("@info:accessibility","Choose reviewed version") }
            Controls.CheckBox { id:review; text:KI18n.i18nc("@option:check","Reviewed conflict") }
            Controls.Button { text:KI18n.i18nc("@action:button","Resolve"); enabled:review.checked&&!dialog.sync.busy&&choice.currentIndex>=0
                Accessible.description:enabled?"":dialog.resolveReason()
                onClicked:{dialog.sync.resolve(choice.currentValue,true);review.checked=false;} }
        }
        Controls.Label {
            Layout.fillWidth:true
            text:dialog.sync.message
            textFormat:Text.PlainText
            wrapMode:Text.WordWrap
            Accessible.role:Accessible.StatusBar
            Accessible.name:text
            onTextChanged:if(visible&&text.length>0)Accessible.announce(text,Accessible.Polite)
        }
        Item { Layout.fillHeight:true; visible:dialog.sync.conflict.length===0 }
    }
}
