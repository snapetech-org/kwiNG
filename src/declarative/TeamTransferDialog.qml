// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Dialogs as Dialogs
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing
Controls.Dialog {
    id: dialog
    objectName: "teamTransferDialog"
    required property TabModel sessionModel
    required property TabModel syncModel
    required property ProfileSync profileSync
    required property AccountProfileSync accountSync
    TeamTransfer { id: transfer }
    property url sourceFile
    property string message: ""
    readonly property string itemKind: kinds.currentValue ?? "preset"
    readonly property bool importing: transfer.incoming
    function decryptReason(): string {
        if (!transfer.available) return KI18n.i18nc("@info:accessibility", "Encrypted workflow transfer is unavailable.");
        if (transfer.busy) return KI18n.i18nc("@info:accessibility", "Wait for the current workflow transfer to finish.");
        if (dialog.sourceFile.toString().length === 0) return KI18n.i18nc("@info:accessibility", "Choose an encrypted package first.");
        if (password.text.length < 12) return KI18n.i18nc("@info:accessibility", "Enter a passphrase with at least 12 characters.");
        return "";
    }
    function encryptReason(): string {
        if (transfer.busy) return KI18n.i18nc("@info:accessibility", "Wait for the current workflow transfer to finish.");
        if (dialog.importing) return KI18n.i18nc("@info:accessibility", "Switch to export mode to create an encrypted package.");
        if (transfer.preview.length === 0) return KI18n.i18nc("@info:accessibility", "Choose and prepare an item to export.");
        if (!consent.checked) return KI18n.i18nc("@info:accessibility", "Review the item and intended destination first.");
        if (password.text.length < 12) return KI18n.i18nc("@info:accessibility", "Enter a passphrase with at least 12 characters.");
        return "";
    }
    function applyReason(): string {
        if (transfer.busy) return KI18n.i18nc("@info:accessibility", "Wait for the current workflow transfer to finish.");
        if (!dialog.importing) return KI18n.i18nc("@info:accessibility", "Switch to import mode to apply an incoming package.");
        if (transfer.preview.length === 0) return KI18n.i18nc("@info:accessibility", "Decrypt and review a package first.");
        if (!consent.checked) return KI18n.i18nc("@info:accessibility", "Review the item and intended destination first.");
        if (transfer.conflict && !replace.checked) return KI18n.i18nc("@info:accessibility", "Review and confirm replacement of the conflicting local item.");
        return "";
    }
    function resetReview(): void {
        transfer.clear(); consent.checked = false; replace.checked = false;
        command.checked = false; directory.checked = false; container.checked = false; appearance.checked = false;
        password.clear(); message = "";
    }
    function refreshPreparedExport(): void {
        consent.checked = false;
        if (!dialog.importing && transfer.preview.length > 0)
            dialog.message = transfer.prepare(dialog.sessionModel, dialog.itemKind, names.currentText,
                command.checked, directory.checked, container.checked, appearance.checked)
                ? "" : KI18n.i18nc("@info", "Cannot review this item.");
    }
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 42)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 33)
    title: KI18n.i18nc("@title:window", "Encrypted Team Workflows")
    standardButtons: Controls.Dialog.Close
    onAboutToShow: { resetReview(); names.model = sessionModel.teamNames(itemKind); sourceFile = ""; }
    onClosed: { resetReview(); sourceFile = ""; }
    ProfileSyncDialog { id: continuous; parent: Controls.Overlay.overlay; sessionModel: dialog.syncModel; sync: dialog.profileSync; accountSyncActive: dialog.accountSync.active || dialog.accountSync.busy }
    Loader {
        id: accountLoader
        active:false
        sourceComponent: Component {
            AccountProfileSyncDialog { parent: Controls.Overlay.overlay; sessionModel: dialog.syncModel; sync: dialog.accountSync; folderSyncActive: dialog.profileSync.active || dialog.profileSync.busy }
        }
        onLoaded: item.open()
    }
    TeamSyncDialog {
        id: relayDialog
        parent: Controls.Overlay.overlay
        onPackageDownloaded: file => {
            dialog.resetReview();
            dialog.sourceFile = file;
            relayDialog.close();
        }
    }
    Dialogs.FolderDialog { id: folderPicker; title: KI18n.i18nc("@title:window", "Choose a Shared or Synchronized Folder"); onAccepted: transfer.watchFolder(selectedFolder) }
    Dialogs.FileDialog {
        id: openFile
        title: KI18n.i18nc("@title:window", "Choose Encrypted Package")
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: ["kwiNG encrypted package (*.kwisync)"]
        onAccepted: { dialog.resetReview(); dialog.sourceFile = selectedFile; }
    }
    Dialogs.FileDialog {
        id: saveFile
        title: KI18n.i18nc("@title:window", "Save a New Encrypted Package")
        fileMode: Dialogs.FileDialog.SaveFile
        nameFilters: ["kwiNG encrypted package (*.kwisync)"]
        defaultSuffix: "kwisync"
        onAccepted: {
            if (!transfer.exportEncrypted(selectedFile,password.text,consent.checked)) dialog.message = KI18n.i18nc("@info", "Choose a new file and passphrase of at least 12 bytes.");
            password.clear(); consent.checked = false;
        }
        onRejected: password.clear()
    }
    contentItem: ColumnLayout {
        Controls.Label { Layout.fillWidth: true; wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Share encrypted, individually reviewed profiles, snippets, hosts or layouts through your existing synchronized folder. AES-256-GCM authenticates each package. Use a shared folder or your authenticated team relay. No background application, transcript, environment variables or vault secrets.")
        }
        Kirigami.InlineMessage { Layout.fillWidth: true; visible: !transfer.available; type: Kirigami.MessageType.Warning; text: KI18n.i18nc("@info", "This build lacks OpenSSL encryption support. No plaintext fallback is available.") }
        RowLayout {
            Layout.fillWidth: true
            Controls.Button { text: KI18n.i18nc("@action:button", "Shared folder…"); enabled: !transfer.busy; onClicked: folderPicker.open() }
            Controls.Button { text: KI18n.i18nc("@action:button", "Team relay…"); enabled: transfer.available && !transfer.busy; onClicked: relayDialog.open() }
            Controls.Button { text: dialog.profileSync.active ? KI18n.i18nc("@action:button","Active profile sync…") : KI18n.i18nc("@action:button","Continuous sync…"); onClicked: continuous.open() }
            Controls.Label { Layout.fillWidth: true; text: transfer.folder || KI18n.i18nc("@info", "No folder selected"); textFormat: Text.PlainText; elide: Text.ElideMiddle }
        }
        Controls.Button { text: dialog.accountSync.active ? KI18n.i18nc("@action:button","Active account sync…") : KI18n.i18nc("@action:button","Synchronize all profiles & recover devices…"); onClicked: { if(accountLoader.active) accountLoader.item.open(); else accountLoader.active=true; } }
        RowLayout {
            Layout.fillWidth: true
            Controls.ComboBox {
                Layout.fillWidth: true; model: transfer.packages; textRole: "name"; enabled: !transfer.busy
                displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Encrypted packages…") : currentText
                Accessible.name: displayText
                onActivated: { dialog.resetReview(); dialog.sourceFile = model[currentIndex].url; }
            }
            Controls.Button { text: KI18n.i18nc("@action:button", "Open file…"); enabled: !transfer.busy; onClicked: openFile.open() }
        }
        Controls.Label { Layout.fillWidth: true; visible: dialog.sourceFile.toString().length > 0; elide: Text.ElideMiddle; textFormat: Text.PlainText; text: dialog.sourceFile.toString() }
        RowLayout {
            Layout.fillWidth: true
            Controls.ComboBox {
                id: kinds
                enabled: !transfer.busy
                textRole: "label"; valueRole: "kind"
                model: [{label:KI18n.i18nc("@item","Preset"),kind:"preset"},{label:KI18n.i18nc("@item","Workspace"),kind:"workspace"},{label:KI18n.i18nc("@item","SSH host"),kind:"host"},{label:KI18n.i18nc("@item","Snippet"),kind:"snippet"}]
                Accessible.name: KI18n.i18nc("@info:accessibility", "Item type to share")
                onActivated: { dialog.resetReview(); names.model = dialog.sessionModel.teamNames(dialog.itemKind); dialog.sourceFile = ""; }
            }
            Controls.ComboBox { id: names; Layout.fillWidth: true; enabled: !transfer.busy; Accessible.name: KI18n.i18nc("@info:accessibility","Local item to share"); onActivated: { dialog.resetReview(); dialog.sourceFile = ""; } }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Review export")
                enabled: transfer.available && !transfer.busy && names.currentText.length > 0
                Accessible.description: !transfer.available
                    ? KI18n.i18nc("@info", "This build lacks OpenSSL encryption support.")
                    : transfer.busy
                        ? KI18n.i18nc("@info", "Wait for the current transfer to finish.")
                        : names.currentText.length === 0
                            ? KI18n.i18nc("@info", "Choose a local item to share first.") : ""
                onClicked: { dialog.sourceFile = ""; consent.checked = false; dialog.message = transfer.prepare(dialog.sessionModel,dialog.itemKind,names.currentText,command.checked,directory.checked,container.checked,appearance.checked) ? "" : KI18n.i18nc("@info","Cannot review this item."); }
            }
        }
        RowLayout {
            visible: dialog.importing ? transfer.kind === "preset" : dialog.itemKind === "preset"
            Controls.CheckBox { id: command; text: KI18n.i18nc("@option:check","Command"); onToggled: dialog.refreshPreparedExport() }
            Controls.CheckBox { id: directory; text: KI18n.i18nc("@option:check","Directory"); onToggled: dialog.refreshPreparedExport() }
            Controls.CheckBox { id: container; text: KI18n.i18nc("@option:check","Container"); onToggled: dialog.refreshPreparedExport() }
            Controls.CheckBox { id: appearance; text: KI18n.i18nc("@option:check","Appearance"); onToggled: dialog.refreshPreparedExport() }
        }
        Controls.ScrollView {
            Layout.fillWidth: true; Layout.fillHeight: true
            WorkspaceTextArea { readOnly: true; selectByMouse: true; textFormat: TextEdit.PlainText; wrapMode: TextEdit.WrapAnywhere; text: transfer.preview; Accessible.name: KI18n.i18nc("@info:accessibility","Exact package and conflict review") }
        }
        Controls.CheckBox { id: replace; visible: dialog.importing && transfer.conflict && transfer.kind !== "preset"; text: KI18n.i18nc("@option:check","Replace the reviewed conflicting local item"); onToggled: consent.checked = false }
        Controls.Label { Layout.fillWidth: true; visible: dialog.importing && transfer.conflict && transfer.kind === "preset"; wrapMode: Text.WordWrap; text: KI18n.i18nc("@info","This preset name already exists. Existing launch presets are never overwritten; rename or remove the local one first.") }
        Controls.TextField {
            id: password
            Layout.fillWidth: true
            enabled: !transfer.busy
            echoMode: TextInput.Password
            inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhHiddenText
            placeholderText: KI18n.i18nc("@info:placeholder", "Shared passphrase (at least 12 bytes)")
            Accessible.name: placeholderText; maximumLength: 1024
        }
        Controls.CheckBox { id: consent; text: KI18n.i18nc("@option:check","I reviewed this item and intended destination"); enabled: !transfer.busy; visible: transfer.preview.length > 0 }
        RowLayout {
            Controls.Button {
                text: KI18n.i18nc("@action:button","Decrypt and review")
                enabled: transfer.available && !transfer.busy && dialog.sourceFile.toString().length > 0 && password.text.length >= 12
                Accessible.description: enabled ? "" : dialog.decryptReason()
                onClicked: { if(!transfer.openEncrypted(dialog.sessionModel,dialog.sourceFile,password.text)) dialog.message=KI18n.i18nc("@info","Cannot open this package."); password.clear(); consent.checked = false; }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button","Encrypt and save…")
                enabled: !transfer.busy && !dialog.importing && transfer.preview.length > 0 && consent.checked && password.text.length >= 12
                Accessible.description: enabled ? "" : dialog.encryptReason()
                onClicked: saveFile.open()
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button","Apply reviewed item")
                enabled: !transfer.busy && dialog.importing && transfer.preview.length > 0 && consent.checked && (!transfer.conflict || replace.checked)
                Accessible.description: enabled ? "" : dialog.applyReason()
                onClicked: { transfer.apply(replace.checked,command.checked,directory.checked,container.checked,appearance.checked,consent.checked); consent.checked = false; }
            }
            Controls.BusyIndicator { visible: transfer.busy; running: visible; Accessible.name: KI18n.i18nc("@info:accessibility", "Encrypted workflow operation in progress") }
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: dialog.message || transfer.message
            visible: text.length > 0
            Accessible.name: text
            Accessible.role: Accessible.StatusBar
            onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
        }
    }
}
