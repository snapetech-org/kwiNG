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
    objectName: "teamSyncDialog"
    signal packageDownloaded(url file)
    TeamSyncClient { id: client; onDownloaded: file => dialog.packageDownloaded(file) }
    property var selected: null
    property url outgoing
    function connectReason(): string {
        if (client.busy) return KI18n.i18nc("@info:accessibility", "Wait for the current relay operation to finish.");
        if (origin.text.length === 0) return KI18n.i18nc("@info:accessibility", "Enter the verified HTTPS relay origin.");
        if (team.text.length === 0) return KI18n.i18nc("@info:accessibility", "Enter the team identifier.");
        if (token.text.length === 0) return KI18n.i18nc("@info:accessibility", "Enter the scoped member token.");
        return "";
    }
    function choosePackageReason(): string {
        if (!client.connected) return KI18n.i18nc("@info:accessibility", "Connect to the relay first.");
        if (!client.writable) return KI18n.i18nc("@info:accessibility", "The connected member is read-only.");
        if (client.busy) return KI18n.i18nc("@info:accessibility", "Wait for the current relay operation to finish.");
        return "";
    }
    function publishReason(): string {
        const chooseReason = dialog.choosePackageReason();
        if (chooseReason.length > 0) return chooseReason;
        if (!approved.checked) return KI18n.i18nc("@info:accessibility", "Review and approve the encrypted package before publishing.");
        if (dialog.outgoing.toString().length === 0) return KI18n.i18nc("@info:accessibility", "Choose an encrypted package to publish.");
        return "";
    }
    function downloadReason(): string {
        if (!client.connected) return KI18n.i18nc("@info:accessibility", "Connect to the relay first.");
        if (client.busy) return KI18n.i18nc("@info:accessibility", "Wait for the current relay operation to finish.");
        if (!dialog.selected) return KI18n.i18nc("@info:accessibility", "Select a package first.");
        if (!approved.checked) return KI18n.i18nc("@info:accessibility", "Review and approve the selected package before downloading it.");
        return "";
    }
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - 24, 700)
    height: Math.min(parent.height - 24, 620)
    title: KI18n.i18nc("@title:window","Encrypted Team Relay")
    standardButtons: Controls.Dialog.Close
    onAboutToShow: { selected = null; outgoing = ""; approved.checked = false; }
    onClosed: { client.disconnectTeam(); token.clear(); selected = null; outgoing = ""; }
    Dialogs.FileDialog {
        id: upload
        title: KI18n.i18nc("@title:window","Select already encrypted package")
        nameFilters: ["kwiNG encrypted package (*.kwisync)"]
        onAccepted: { dialog.outgoing = selectedFile; approved.checked = false; }
    }
    Dialogs.FileDialog {
        id: download
        title: KI18n.i18nc("@title:window","Save a new encrypted package")
        fileMode: Dialogs.FileDialog.SaveFile
        defaultSuffix: "kwisync"; nameFilters: ["kwiNG encrypted package (*.kwisync)"]
        onAccepted: { if(dialog.selected && approved.checked) client.download(dialog.selected.id,selectedFile,true); approved.checked = false; }
    }
    contentItem: ColumnLayout {
        Controls.Label {
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info","Connect to your independently deployed kwiNG relay with a scoped member token. HTTPS protects the connection; a separate encryption passphrase protects package contents. Only ciphertext is uploaded. The relay lists packages while connected, but never applies incoming items.")
        }
        Controls.TextField { id: origin; Layout.fillWidth: true; enabled: !client.busy && !client.connected
            placeholderText: "https://team.example.org"; Accessible.name: KI18n.i18nc("@info:accessibility","Verified HTTPS relay origin") }
        RowLayout {
            Controls.TextField { id: team; Layout.fillWidth: true; enabled: !client.busy && !client.connected
                placeholderText: KI18n.i18nc("@info:placeholder","Team identifier"); Accessible.name: placeholderText; maximumLength: 64 }
            Controls.TextField { id: token; Layout.fillWidth: true; enabled: !client.busy && !client.connected
                placeholderText: KI18n.i18nc("@info:placeholder","Member token"); Accessible.name: placeholderText
                maximumLength: 97; echoMode: TextInput.Password; inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhHiddenText }
        }
        RowLayout {
            Controls.Button { text: client.connected ? KI18n.i18nc("@action:button","Disconnect") : KI18n.i18nc("@action:button","Connect")
                enabled: client.connected || (!client.busy && origin.text.length > 0 && team.text.length > 0 && token.text.length > 0)
                Accessible.description: enabled ? "" : dialog.connectReason()
                onClicked: { if(client.connected) client.disconnectTeam(); else { client.connectTeam(origin.text.trim(),team.text.trim(),token.text); token.clear(); }
                    dialog.selected = null; approved.checked = false; } }
            Controls.Button { text: KI18n.i18nc("@action:button","Refresh"); enabled: client.connected && !client.busy
                Accessible.description: enabled ? "" : !client.connected ? KI18n.i18nc("@info:accessibility", "Connect to the relay first.") : KI18n.i18nc("@info:accessibility", "Wait for the current relay operation to finish.")
                onClicked: client.refresh() }
            Controls.Label { Layout.fillWidth: true; text: client.connected ? (client.writable ? KI18n.i18nc("@info","Reader + writer") : KI18n.i18nc("@info","Read-only member")) : ""; textFormat: Text.PlainText }
        }
        Controls.ScrollView {
            Layout.fillWidth: true; Layout.fillHeight: true
            WorkspaceList {
                listName: KI18n.i18nc("@region", "Team packages")
                clip: true; model: client.packages
                delegate: Controls.ItemDelegate {
                    id: packageRow
                    required property var modelData
                    width: ListView.view.width; highlighted: dialog.selected?.id === modelData.id
                    Accessible.name: modelData.id + ", " + modelData.uploader + ", " + modelData.size + " bytes"
                    Accessible.selected: highlighted
                    contentItem: ColumnLayout {
                        Controls.Label { Layout.fillWidth: true; text: packageRow.modelData.id; elide: Text.ElideMiddle; textFormat: Text.PlainText }
                        Controls.Label { Layout.fillWidth: true; text: packageRow.modelData.uploader + " · " + packageRow.modelData.size + " B · " + new Date(packageRow.modelData.created * 1000).toLocaleString(); textFormat: Text.PlainText; wrapMode: Text.WordWrap }
                    }
                    onClicked: { dialog.selected = modelData; dialog.outgoing = ""; approved.checked = false; }
                }
            }
        }
        Controls.Label { visible: dialog.outgoing.toString().length > 0; Layout.fillWidth: true; text: dialog.outgoing.toString(); textFormat: Text.PlainText; elide: Text.ElideMiddle }
        Controls.CheckBox { id: approved; text: KI18n.i18nc("@option:check","I reviewed the encrypted file or selected package"); visible: client.connected }
        RowLayout {
            Controls.Button { text: KI18n.i18nc("@action:button","Choose encrypted package…"); enabled: client.connected && client.writable && !client.busy
                Accessible.description: enabled ? "" : dialog.choosePackageReason()
                onClicked: { dialog.selected = null; approved.checked = false; upload.open(); } }
            Controls.Button { text: KI18n.i18nc("@action:button","Publish"); enabled: client.connected && client.writable && !client.busy && approved.checked && dialog.outgoing.toString().length > 0
                Accessible.description: enabled ? "" : dialog.publishReason()
                onClicked: { if(client.publish(dialog.outgoing,true)) dialog.outgoing = ""; approved.checked = false; } }
            Controls.Button { text: KI18n.i18nc("@action:button","Download for review…"); enabled: client.connected && !client.busy && !!dialog.selected && approved.checked
                Accessible.description: enabled ? "" : dialog.downloadReason()
                onClicked: download.open() }
            Controls.BusyIndicator { visible: client.busy; running: visible; Accessible.name: KI18n.i18nc("@info:accessibility", "Team relay operation in progress") }
        }
        Controls.Label {
            Layout.fillWidth: true
            text: client.message
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
        }
    }
}
