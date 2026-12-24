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
    objectName: "projectToolsDialog"
    required property TabModel sessionModel
    ProjectTools { id: tools }
    SandboxExtension { id: wasm }
    property var selection: null
    property var manifest: []
    property string status: ""
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - 32, Kirigami.Units.gridUnit * 44)
    height: Math.min(parent.height - 32, Kirigami.Units.gridUnit * 32)
    title: KI18n.i18nc("@title:window","Projects, Consoles & Extensions")
    standardButtons: Controls.Dialog.Close
    onAboutToShow: { selection = null; manifest = []; status = ""; consent.checked = false; }
    onClosed: { tools.cancel(); wasm.clear(); wasmContext.clear(); publisherFingerprint.clear(); manifest = []; selection = null; }
    Dialogs.FolderDialog {
        id: projectPicker
        title: KI18n.i18nc("@title:window","Choose a local Git working directory")
        onAccepted: { dialog.selection = null; consent.checked = false; tools.inspect(selectedFolder); }
    }
    Dialogs.FileDialog {
        id: extensionPicker
        title: KI18n.i18nc("@title:window","Review a declarative extension manifest")
        nameFilters: ["JSON (*.json)"]
        onAccepted: { dialog.manifest = tools.reviewExtension(selectedFile); consent.checked = false;
            dialog.status = dialog.manifest.length ? "" : KI18n.i18nc("@info","Invalid or unsupported extension manifest."); }
    }
    Dialogs.FileDialog {
        id: wasmPicker
        title: KI18n.i18nc("@title:window","Review sandboxed WebAssembly extension")
        nameFilters: ["Extension packages (*.kwiext *.wasm)", "Signed packages (*.kwiext)", "Raw WebAssembly (*.wasm)"]
        onAccepted: { publisherFingerprint.clear(); wasm.review(selectedFile); consent.checked = false; }
    }
    contentItem: ColumnLayout {
        Controls.TabBar {
            id: tabs; Layout.fillWidth: true
            onCurrentIndexChanged: { dialog.selection = null; consent.checked = false; dialog.status = ""; }
            Controls.TabButton { text: KI18n.i18nc("@title:tab","Projects") }
            Controls.TabButton { text: KI18n.i18nc("@title:tab","Multiplexers") }
            Controls.TabButton { text: KI18n.i18nc("@title:tab","Cloud") }
            Controls.TabButton { text: KI18n.i18nc("@title:tab","Extensions") }
            Controls.TabButton { text: KI18n.i18nc("@title:tab","Sandbox") }
        }
        StackLayout {
            Layout.fillWidth: true; Layout.fillHeight: true; currentIndex: tabs.currentIndex
            ColumnLayout {
                id: projectPanel
                property bool workItems: tools.mode.startsWith("work/")
                Controls.Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: projectPanel.workItems
                    ? KI18n.i18nc("@info","Open issues and pull requests from the selected repository, using the installed provider CLI and its existing authentication. No repository changes.")
                    : KI18n.i18nc("@info","Discover Git worktrees, open shells or installed IDEs, and review open project work using your authenticated GitHub or GitLab CLI.") }
                RowLayout {
                    Controls.Button { text: KI18n.i18nc("@action:button","Choose Git repository…"); enabled: !tools.busy; onClicked: projectPicker.open() }
                    Controls.Button { text: KI18n.i18nc("@action:button","Back to worktrees"); visible: tools.mode.startsWith("work/"); enabled: !tools.busy
                        onClicked: { dialog.selection = null; consent.checked = false; tools.returnToProject(); } }
                }
                Controls.ScrollView {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    ListView {
                        clip: true; model: tools.mode === "git" || tools.mode.startsWith("work/") ? tools.rows : []
                        delegate: Controls.ItemDelegate {
                            id: projectRow
                            required property var modelData
                            width: ListView.view.width
                            highlighted: modelData.path ? dialog.selection?.path === modelData.path : dialog.selection?.url === modelData.url
                            contentItem: Controls.Label {
                                text: projectRow.modelData.path ? (projectRow.modelData.branch ?? "") + "\n" + projectRow.modelData.path
                                    : "#" + projectRow.modelData.number + " · " + projectRow.modelData.title + "\n" + projectRow.modelData.url
                                textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere
                            }
                            onClicked: { dialog.selection = modelData; consent.checked = false; }
                        }
                    }
                }
                RowLayout {
                    visible: tools.mode === "git"
                    Controls.ComboBox { id: editor; Layout.fillWidth: true; model: ["shell","files","code","codium","kate","idea"]; Accessible.name: KI18n.i18nc("@info:accessibility","Open with"); onActivated: consent.checked = false }
                    Controls.Button { text: KI18n.i18nc("@action:button","Open reviewed worktree"); enabled: !!dialog.selection?.path && consent.checked && !tools.busy
                        onClicked: { if (tools.openProject(dialog.sessionModel,dialog.selection.path,editor.currentText,true)) { consent.checked = false; dialog.close(); }
                            else dialog.status = KI18n.i18nc("@info","Could not open the selected project."); } }
                }
                RowLayout {
                    visible: tools.mode === "git"
                    Controls.ComboBox { id: tracker; Layout.fillWidth: true; textRole: "label"; valueRole: "value"
                        model: [{label:"GitHub issues",value:"github-issues"},{label:"GitHub pull requests",value:"github-pulls"},{label:"GitLab issues",value:"gitlab-issues"}]
                        Accessible.name: KI18n.i18nc("@info:accessibility","Project tracker")
                        onActivated: consent.checked = false }
                    Controls.Button { text: KI18n.i18nc("@action:button","List open work"); enabled: !!dialog.selection?.path && consent.checked && !tools.busy
                        onClicked: { if (tools.listWorkItems(dialog.selection.path,tracker.currentValue,true)) dialog.selection = null; consent.checked = false; } }
                }
                Controls.Button { text: KI18n.i18nc("@action:button","Open reviewed issue or pull request"); visible: tools.mode.startsWith("work/")
                    enabled: !!dialog.selection?.url && consent.checked && !tools.busy
                    onClicked: { tools.openWorkItem(dialog.selection.url,true); consent.checked = false; } }
            }
            ColumnLayout {
                Controls.Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: KI18n.i18nc("@info","Discover local tmux panes, Zellij sessions or detached GNU Screen sessions. Attach never forces another client to detach. tmux pane focus can change existing clients.") }
                Controls.ComboBox { id: muxProvider; Layout.fillWidth: true; model: ["tmux","zellij","screen"]; Accessible.name: KI18n.i18nc("@info","Multiplexer provider")
                    onActivated: { dialog.selection = null; consent.checked = false; } }
                Controls.Button { text: KI18n.i18nc("@action:button","Discover sessions"); enabled: !tools.busy; onClicked: { dialog.selection = null; consent.checked = false; tools.discoverMux(muxProvider.currentText); } }
                Controls.ScrollView {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    ListView {
                        model: tools.mode === muxProvider.currentText ? tools.rows : []; clip: true
                        delegate: Controls.ItemDelegate {
                            required property var modelData
                            width: ListView.view.width; highlighted: muxProvider.currentText === "tmux" ? dialog.selection?.pane === modelData.pane : dialog.selection?.session === modelData.session
                            text: muxProvider.currentText === "tmux" ? modelData.session + " / " + modelData.window + " / " + modelData.pane + " · " + modelData.command + (modelData.active ? " · active" : "") : modelData.session
                            onClicked: { dialog.selection = modelData; consent.checked = false; }
                        }
                    }
                }
                RowLayout {
                    Controls.Button { text: KI18n.i18nc("@action:button","Focus selected pane"); enabled: !!dialog.selection?.pane && consent.checked && !tools.busy
                        onClicked: { tools.focusMux(dialog.selection.pane,true); consent.checked = false; dialog.selection = null; } }
                    Controls.Button { text: KI18n.i18nc("@action:button","Attach session"); enabled: !!dialog.selection?.session && consent.checked
                        onClicked: { if (tools.attachMux(dialog.sessionModel,dialog.selection.session,true)) dialog.close(); } }
                }
            }
            ColumnLayout {
                Controls.Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: KI18n.i18nc("@info","Use an installed provider's authentication and current account or Kubernetes context. kwiNG does not collect cloud tokens or bypass provider access controls.") }
                Controls.ComboBox { id: provider; Layout.fillWidth: true; textRole: "label"; valueRole: "value"
                    model: [{label:"AWS Systems Manager",value:"aws"},{label:"Azure SSH",value:"azure"},{label:"Google Compute SSH",value:"gcp"},{label:"Kubernetes shell",value:"kube"}]
                    onActivated: { target.clear(); group.clear(); consent.checked = false; } }
                Controls.TextField { id: target; Layout.fillWidth: true; placeholderText: provider.currentValue === "aws" ? "i-… / mi-…" : provider.currentValue === "kube" ? "Pod name" : "VM name"
                    Accessible.name: placeholderText; onTextChanged: consent.checked = false }
                Controls.TextField { id: group; visible: provider.currentValue !== "aws"; Layout.fillWidth: true
                    placeholderText: provider.currentValue === "azure" ? "Resource group" : provider.currentValue === "gcp" ? "Zone" : "Namespace"
                    Accessible.name: placeholderText; onTextChanged: consent.checked = false }
                Controls.Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: provider.currentValue === "aws" ? "aws ssm start-session --target " + target.text
                    : provider.currentValue === "azure" ? "az ssh vm --resource-group " + group.text + " --name " + target.text
                    : provider.currentValue === "gcp" ? "gcloud compute ssh " + target.text + " --zone " + group.text
                    : "kubectl exec -it -n " + group.text + " " + target.text + " -- sh"; textFormat: Text.PlainText }
                RowLayout {
                    Controls.Button { text: KI18n.i18nc("@action:button","Launch interactive console"); enabled: consent.checked && target.text.length > 0
                        onClicked: { if (tools.openCloud(dialog.sessionModel,provider.currentValue,target.text,group.text,true)) dialog.close();
                            else dialog.status = KI18n.i18nc("@info","Invalid target or missing provider executable."); } }
                    Controls.Button { text: KI18n.i18nc("@action:button","Open official web console"); visible: provider.currentValue !== "kube"; enabled: consent.checked
                        onClicked: { tools.openCloudWeb(provider.currentValue,true); consent.checked = false; } }
                }
                Item { Layout.fillHeight: true }
            }
            ColumnLayout {
                Controls.Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: KI18n.i18nc("@info","Version 1 extensions are reviewed JSON actions. They can copy a single-line command draft or open a reviewed HTTPS link. No arbitrary plugin code, background invocation, credentials or direct terminal writes.") }
                Controls.Button { text: KI18n.i18nc("@action:button","Review extension manifest…"); onClicked: extensionPicker.open() }
                Controls.ScrollView {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    ListView {
                        clip: true; model: dialog.manifest.length ? dialog.manifest : tools.extensions
                        delegate: Controls.ItemDelegate {
                            required property var modelData
                            width: ListView.view.width; highlighted: dialog.selection?.extension === modelData.extension && dialog.selection?.id === modelData.id
                            id: extensionRow
                            contentItem: Controls.Label { text: extensionRow.modelData.name + " · " + extensionRow.modelData.label + "\n" + extensionRow.modelData.type + ": " + extensionRow.modelData.value; textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere }
                            onClicked: { dialog.selection = modelData; consent.checked = false; }
                        }
                    }
                }
                RowLayout {
                    Controls.Button { text: KI18n.i18nc("@action:button","Cancel review"); visible: dialog.manifest.length > 0; onClicked: { dialog.manifest = []; dialog.selection = null; consent.checked = false; } }
                    Controls.Button { text: KI18n.i18nc("@action:button","Install or update reviewed extension"); visible: dialog.manifest.length > 0; enabled: consent.checked
                        onClicked: { if (tools.installExtension(dialog.manifest[0].revision,true)) { dialog.manifest = []; dialog.selection = null; consent.checked = false; } } }
                    Controls.Button { text: KI18n.i18nc("@action:button","Invoke reviewed action"); visible: !dialog.manifest.length; enabled: !!dialog.selection && consent.checked
                        onClicked: { if (tools.invokeExtension(dialog.sessionModel,dialog.selection.extension,dialog.selection.id,dialog.selection.revision,true)) dialog.status = KI18n.i18nc("@info","Action requested. Drafts are copied, never executed."); consent.checked = false; } }
                    Controls.Button { text: KI18n.i18nc("@action:button","Remove extension"); visible: !dialog.manifest.length; enabled: !!dialog.selection && consent.checked
                        onClicked: { tools.removeExtension(dialog.selection.extension,true); dialog.selection = null; consent.checked = false; } }
                }
            }
            ColumnLayout {
                Controls.Label { Layout.fillWidth: true; wrapMode: Text.WordWrap
                    text: wasm.available ? KI18n.i18nc("@info","Run a reviewed WebAssembly action. The module gets only the context you enter below; no terminal input, credentials, filesystem or network.")
                        : KI18n.i18nc("@info","Install a current Wasmtime CLI from a trusted source to enable sandboxed extensions.") }
                Controls.Button { text: KI18n.i18nc("@action:button","Review extension package or .wasm…"); enabled: wasm.available && !wasm.busy; onClicked: wasmPicker.open() }
                Controls.Label { Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; text: wasm.revision ? "SHA-256: " + wasm.revision : ""; textFormat: Text.PlainText }
                Controls.Label {
                    Layout.fillWidth:true; visible:wasm.signedPackage; text:wasm.packageTitle; font.bold:true; textFormat:Text.PlainText
                }
                Controls.Label {
                    Layout.fillWidth:true; visible:wasm.signedPackage; wrapMode:Text.WrapAnywhere; textFormat:Text.PlainText
                    text:KI18n.i18nc("@info","Publisher fingerprint: %1",wasm.publisherFingerprint)
                }
                Controls.Label {
                    Layout.fillWidth:true; visible:wasm.signedPackage&&!wasm.publisherVerified; wrapMode:Text.WordWrap
                    text:KI18n.i18nc("@info","Obtain the publisher fingerprint separately from a trusted source. A self-described signature alone does not establish publisher trust.")
                }
                RowLayout {
                    visible:wasm.signedPackage; Layout.fillWidth:true
                    Controls.TextField {
                        id:publisherFingerprint; Layout.fillWidth:true; maximumLength:64
                        placeholderText:KI18n.i18nc("@info:placeholder","Trusted 64-character fingerprint")
                        Accessible.name:placeholderText
                        onTextChanged:{ if(wasm.signedPackage&&wasm.publisherVerified)wasm.verifyPublisher("",false); consent.checked=false; }
                        enabled:!wasm.busy
                    }
                    Controls.Button {
                        text:KI18n.i18nc("@action:button","Verify publisher")
                        enabled:publisherFingerprint.text.length===64&&!wasm.busy
                        onClicked:{wasm.verifyPublisher(publisherFingerprint.text,true);consent.checked=false;}
                    }
                }
                Controls.ScrollView {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    Controls.TextArea { id: wasmContext; placeholderText: KI18n.i18nc("@info","Optional non-secret context to send to the extension")
                        Accessible.name: placeholderText; enabled: !wasm.busy; wrapMode: TextEdit.Wrap; onTextChanged: consent.checked = false }
                }
                Controls.Button { text: KI18n.i18nc("@action:button","Run reviewed module"); enabled: !!wasm.revision && wasm.publisherVerified && consent.checked && !wasm.busy
                    onClicked: { wasm.run(wasm.revision,wasmContext.text,true); consent.checked = false; } }
                Controls.Label { Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; text: wasm.message; textFormat: Text.PlainText; maximumLineCount: 6 }
                Controls.TextField { Layout.fillWidth: true; visible: !!wasm.draft; readOnly: true; text: wasm.draft; Accessible.name: KI18n.i18nc("@info","Proposed command draft") }
                Controls.Button { visible: !!wasm.draft; text: KI18n.i18nc("@action:button","Copy proposed draft"); onClicked: dialog.sessionModel.copyDraft(wasm.draft) }
                Controls.Button { text: KI18n.i18nc("@action:button","Clear module and context"); onClicked: { wasm.clear(); wasmContext.clear(); publisherFingerprint.clear(); consent.checked = false; } }
            }
        }
        Controls.CheckBox { id: consent; text: KI18n.i18nc("@option:check","I reviewed the target and requested action") }
        Controls.Label { Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.WordWrap; text: dialog.status || tools.message }
    }
}
