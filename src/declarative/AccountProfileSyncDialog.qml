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
    required property TabModel sessionModel
    required property AccountProfileSync sync
    required property bool folderSyncActive
    property string selectedName: ""
    readonly property var selected: sync.profiles.find(row => row.name === selectedName)
    function connectAccountReason(): string {
        if (!sync.available) return KI18n.i18nc("@info:accessibility", "The encrypted account sync provider is unavailable.");
        if (folderSyncActive) return KI18n.i18nc("@info:accessibility", "Stop single-profile folder sync before connecting an account.");
        if (sync.busy) return KI18n.i18nc("@info:accessibility", "Wait for the current account sync operation to finish.");
        if (!allowed.checked) return KI18n.i18nc("@info:accessibility", "Review and allow future profile sync first.");
        if (origin.text.length === 0) return KI18n.i18nc("@info:accessibility", "Enter the trusted HTTPS relay origin.");
        if (account.text.length === 0) return KI18n.i18nc("@info:accessibility", "Enter the dedicated account or team identifier.");
        if (token.text.length !== 97) return KI18n.i18nc("@info:accessibility", "Enter the complete 97-character device writer token.");
        if (passphrase.text.length < 12) return KI18n.i18nc("@info:accessibility", "Enter a recovery passphrase with at least 12 characters.");
        return "";
    }
    function unlockReason(): string {
        if (folderSyncActive) return KI18n.i18nc("@info:accessibility", "Stop single-profile folder sync before reconnecting the account.");
        if (sync.busy) return KI18n.i18nc("@info:accessibility", "Wait for the current account sync operation to finish.");
        return "";
    }
    modal: true; anchors.centerIn: parent
    width: Math.min(parent.width-24,Kirigami.Units.gridUnit*48)
    height: Math.min(parent.height-24,Kirigami.Units.gridUnit*36)
    title: KI18n.i18nc("@title:window","Account Profile Sync & Device Recovery")
    standardButtons: Controls.Dialog.Close
    onClosed: { token.clear(); passphrase.clear(); reveal.checked=false; allowed.checked=false; reviewed.checked=false; remember.checked=false; }
    onSelectedNameChanged: { if(reviewed) reviewed.checked=false; }
    onSelectedChanged: { if(reviewed) reviewed.checked=false; }
    Controls.Dialog {
        id:forgetConfirmation
        parent:Controls.Overlay.overlay; anchors.centerIn:parent; modal:true
        title:KI18n.i18nc("@title:window","Forget saved account?")
        standardButtons:Controls.Dialog.Cancel|Controls.Dialog.Ok
        onAccepted:dialog.sync.forgetRemembered(true)
        contentItem:Controls.Label {
            text:KI18n.i18nc("@info","Stop syncing on this device and remove its saved token and recovery passphrase. The encrypted relay history and local profiles are not deleted. Keep your separate recovery backup.")
            wrapMode:Text.WordWrap; width:Kirigami.Units.gridUnit*25
        }
    }
    Controls.Dialog {
        id:resetConfirmation
        parent:Controls.Overlay.overlay; anchors.centerIn:parent; modal:true
        title:KI18n.i18nc("@title:window","Clear the local account marker?")
        standardButtons:Controls.Dialog.Cancel|Controls.Dialog.Ok
        onAccepted:dialog.sync.resetSavedPreference(true)
        contentItem:Controls.Label {
            text:KI18n.i18nc("@info","Only continue after verifying the kwiNG account-sync entry is absent in your system credential manager. This clears only the local reconnect preference; it cannot delete any remaining secret. Local profiles and encrypted relay history remain unchanged.")
            wrapMode:Text.WordWrap; width:Kirigami.Units.gridUnit*25
        }
    }
    contentItem: ColumnLayout {
        Controls.Label {
            Layout.fillWidth:true; wrapMode:Text.WordWrap
            text: KI18n.i18nc("@info","Synchronize every editable launch profile through a dedicated account/team on your trusted HTTPS relay. On another device, use the same origin, account name and recovery passphrase with its own writer token. Review missing profiles before restoring them. Environment variables, credentials, session content and local deletions are not synchronized.")
        }
        Kirigami.InlineMessage {
            Layout.fillWidth:true
            visible: dialog.folderSyncActive && !dialog.sync.active
            type: Kirigami.MessageType.Warning
            text: KI18n.i18nc("@info","Stop single-profile folder sync first to avoid competing channels.")
        }
        GridLayout {
            Layout.fillWidth:true; columns:2; visible:!dialog.sync.active && !dialog.sync.remembered
            Controls.Label { text:KI18n.i18nc("@label","Relay origin") }
            Controls.TextField {
                id:origin; Layout.fillWidth:true; placeholderText:"https://relay.example.org"
                Accessible.name:KI18n.i18nc("@info:accessibility","Trusted HTTPS relay origin")
                onTextChanged:allowed.checked=false
            }
            Controls.Label { text:KI18n.i18nc("@label","Account") }
            Controls.TextField {
                id:account; Layout.fillWidth:true; maximumLength:64; placeholderText:"my-devices"
                Accessible.name:KI18n.i18nc("@info:accessibility","Dedicated relay team identifier")
                onTextChanged:allowed.checked=false
            }
            Controls.Label { text:KI18n.i18nc("@label","Device writer token") }
            Controls.TextField {
                id:token; Layout.fillWidth:true; maximumLength:97; echoMode:TextInput.Password
                inputMethodHints:Qt.ImhSensitiveData|Qt.ImhNoPredictiveText|Qt.ImhHiddenText
                Accessible.name:KI18n.i18nc("@info:accessibility","Scoped device writer token")
                onTextChanged:allowed.checked=false
            }
            Controls.Label { text:KI18n.i18nc("@label","Recovery passphrase") }
            RowLayout {
                Layout.fillWidth:true
                Controls.TextField {
                    id:passphrase; Layout.fillWidth:true; maximumLength:1024; echoMode:reveal.checked?TextInput.Normal:TextInput.Password
                    inputMethodHints:Qt.ImhSensitiveData|Qt.ImhNoPredictiveText|Qt.ImhHiddenText
                    Accessible.name:KI18n.i18nc("@info:accessibility","Separate long account recovery passphrase")
                    onTextChanged:allowed.checked=false
                }
                Controls.CheckBox { id:reveal; text:KI18n.i18nc("@option:check","Show") }
                Controls.Button {
                    text:KI18n.i18nc("@action:button","Generate new")
                    Accessible.description:KI18n.i18nc("@info","Only for a new empty relay account. Save the generated secret in your private password manager.")
                    enabled:passphrase.text.length===0 && dialog.sync.available
                    onClicked:{passphrase.text=dialog.sync.newRecoveryPassphrase();reveal.checked=true;}
                }
            }
            Controls.Label {
                Layout.columnSpan:2; Layout.fillWidth:true; wrapMode:Text.WordWrap
                text:KI18n.i18nc("@info","Keep a separate recovery passphrase backup. It cannot be recovered from the relay. By default kwiNG retains it only until disconnect; remembering the account below is optional.")
            }
        }
        Controls.CheckBox {
            id:allowed; visible:!dialog.sync.active&&!dialog.sync.remembered
            text:KI18n.i18nc("@option:check","Allow future launch settings of all editable profiles to sync automatically")
        }
        Controls.CheckBox {
            id:remember; visible:!dialog.sync.active&&!dialog.sync.remembered
            enabled:dialog.sync.keychainAvailable
            text:KI18n.i18nc("@option:check","Remember this account in the system credential store and reconnect when kwiNG opens")
            Accessible.description: dialog.sync.keychainAvailable
                ? KI18n.i18nc("@info","The account origin, token and recovery passphrase remain together in a separate non-pasteable system credential. Other users of this machine must not share your unlocked OS account.")
                : KI18n.i18nc("@info","The system credential store is unavailable, so kwiNG cannot remember this account.")
        }
        Controls.Label {
            Layout.fillWidth:true; visible:dialog.sync.remembered
            text:dialog.sync.autoReconnectEnabled?KI18n.i18nc("@info","Account saved in the system credential store. Sync continues across windows and reconnects at launch."):
                KI18n.i18nc("@info","An account credential is saved, but automatic reconnection is disabled.")
            wrapMode:Text.WordWrap
        }
        Controls.Button {
            visible:dialog.sync.canResetSavedPreference
            text:KI18n.i18nc("@action:button","Credential already removed? Clear local marker…")
            onClicked:resetConfirmation.open()
        }
        RowLayout {
            Controls.Button {
                text:KI18n.i18nc("@action:button","Connect account")
                visible:!dialog.sync.active&&!dialog.sync.remembered
                enabled:dialog.sync.available&&!dialog.folderSyncActive&&!dialog.sync.busy&&allowed.checked&&origin.text.length>0&&account.text.length>0&&token.text.length===97&&passphrase.text.length>=12
                Accessible.description:enabled?"":dialog.connectAccountReason()
                onClicked:{
                    if (dialog.sync.connectAccount(dialog.sessionModel,origin.text.trim(),account.text.trim(),token.text,passphrase.text,true,remember.checked)) {
                        token.clear();passphrase.clear();reveal.checked=false;allowed.checked=false;remember.checked=false;
                    }
                }
            }
            Controls.Button {
                text:KI18n.i18nc("@action:button","Unlock & reconnect")
                visible:!dialog.sync.active && dialog.sync.remembered
                enabled:!dialog.folderSyncActive&&!dialog.sync.busy
                Accessible.description:enabled?"":dialog.unlockReason()
                onClicked:dialog.sync.resumeRemembered(dialog.sessionModel,true)
            }
            Controls.Button {
                text:KI18n.i18nc("@action:button","Forget saved account")
                visible:dialog.sync.remembered; enabled:!dialog.sync.keychainBusy
                Accessible.description:enabled?"":KI18n.i18nc("@info:accessibility","Wait for the credential store operation to finish.")
                onClicked:forgetConfirmation.open()
            }
            Controls.Button {
                text:KI18n.i18nc("@action:button","Sync now")
                visible:dialog.sync.active; enabled:!dialog.sync.busy
                Accessible.description:enabled?"":KI18n.i18nc("@info:accessibility","Wait for the current account sync operation to finish.")
                onClicked:dialog.sync.poll()
            }
            Controls.Button {
                text:KI18n.i18nc("@action:button","Stop & lock")
                visible:dialog.sync.active&&!dialog.sync.remembered; enabled:!dialog.sync.keychainBusy; onClicked:dialog.sync.stop()
                Accessible.description:enabled?"":KI18n.i18nc("@info:accessibility","Wait for the credential store operation to finish.")
            }
            Controls.Button {
                text:KI18n.i18nc("@action:button","Cancel unlocking")
                visible:!dialog.sync.active&&dialog.sync.keychainBusy
                onClicked:dialog.sync.stop()
            }
            Controls.BusyIndicator {
                running: dialog.sync.busy
                visible: running
                Accessible.name: KI18n.i18nc("@info:accessibility", "Account profile synchronization in progress")
            }
            Controls.Label { Layout.fillWidth:true; text:dialog.sync.active?KI18n.i18nc("@info","%1 profiles",dialog.sync.profiles.length):"" }
        }
        GridLayout {
            Layout.fillWidth:true; Layout.fillHeight:true
            columns:width<Kirigami.Units.gridUnit*35?1:2
            visible:dialog.sync.active
            Controls.ScrollView {
                Layout.fillWidth:true; Layout.fillHeight:true
                WorkspaceList {
                    listName: KI18n.i18nc("@region", "Synchronized profiles")
                    clip:true; model:dialog.sync.profiles
                    delegate:Controls.ItemDelegate {
                        id:profileRow
                        required property var modelData
                        width:ListView.view.width; highlighted:dialog.selectedName===modelData.name
                        Accessible.name:modelData.name + ": " + modelData.status
                        Accessible.selected:highlighted
                        onClicked:dialog.selectedName=modelData.name
                        contentItem:ColumnLayout {
                            Controls.Label { Layout.fillWidth:true; font.bold:true; text:profileRow.modelData.name; textFormat:Text.PlainText; elide:Text.ElideRight }
                            Controls.Label { Layout.fillWidth:true; wrapMode:Text.WordWrap; text:profileRow.modelData.status; textFormat:Text.PlainText }
                        }
                    }
                }
            }
            ColumnLayout {
                Layout.fillWidth:true; Layout.fillHeight:true
                visible:!!dialog.selected
            Controls.Label {
                Layout.fillWidth:true
                text:dialog.selected?.status??""
                textFormat:Text.PlainText
                wrapMode:Text.WordWrap
                Accessible.role:Accessible.StatusBar
                Accessible.name:text
                onTextChanged:if(visible&&this.text.length>0)Accessible.announce(this.text,Accessible.Polite)
            }
                Controls.ScrollView {
                    Layout.fillWidth:true; Layout.fillHeight:true
                    visible:(dialog.selected?.detail??"").length>0
                    WorkspaceTextArea {
                        text:dialog.selected?.detail??""; textFormat:TextEdit.PlainText; readOnly:true; wrapMode:TextEdit.WrapAnywhere
                        Accessible.name:KI18n.i18nc("@info:accessibility","Review account revisions before recovery or conflict resolution")
                    }
                }
                Controls.ComboBox {
                    id:branch; Layout.fillWidth:true
                    visible:(dialog.selected?.choices??[]).length>0
                    model:dialog.selected?.choices??[]; textRole:"label"; valueRole:"id"
                    Accessible.name:KI18n.i18nc("@info:accessibility","Reviewed revision")
                    onActivated:reviewed.checked=false
                }
                Controls.CheckBox {
                    id:reviewed; visible:branch.visible
                    text:KI18n.i18nc("@option:check","I reviewed these launch settings")
                }
                Controls.Button {
                    visible:branch.visible; enabled:reviewed.checked&&!dialog.sync.busy&&branch.currentIndex>=0
                    text:KI18n.i18nc("@action:button","Apply reviewed version")
                    onClicked:{dialog.sync.choose(dialog.selectedName,branch.currentValue,true);reviewed.checked=false;}
                }
            }
        }
        Controls.Label {
            Layout.fillWidth:true
            text:dialog.sync.message
            wrapMode:Text.WordWrap
            textFormat:Text.PlainText
            Accessible.name: text
            Accessible.role:Accessible.StatusBar
            onTextChanged:if(visible&&this.text.length>0)Accessible.announce(this.text,Accessible.Polite)
        }
        Item { Layout.fillHeight:true; visible:!dialog.sync.active }
    }
}
