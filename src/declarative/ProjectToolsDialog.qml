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
    readonly property string helpTopic: ["projectToolsAction", "mux", "cloud", "extensions", "extensions"][tabs.currentIndex] ?? "projectToolsAction"
    required property TabModel sessionModel
    ProjectTools { id: tools }
    ProjectTools { id: cloudTools }
    ProjectTools { id: accountTools }
    ProjectTools { id: resourceTools }
    ProjectTools { id: logTools }
    SandboxExtension { id: wasm }
    property var selection: null
    property var manifest: []
    property string status: ""
    property var extensionMetadata: ({})
    property string extensionMetadataPane: ""
    property var extensionState: ({})
    function resetStateReview(): void {
        includeState.checked = false
        grantState.checked = false
        grantStorage.checked = false
        extensionState = ({})
    }
    function paneAction(kind): bool {
        return kind === "paste-draft" || (kind.startsWith("save-") && kind !== "save-state" && kind !== "save-storage") || kind === "open-local-shell" || kind === "connect-ssh"
    }
    function resetExtensionGrants(): void {
        grantCopy.checked = false
        grantPaste.checked = false
        grantHttps.checked = false
        grantFolder.checked = false
        grantSnippet.checked = false
        grantRunbook.checked = false
        grantWatch.checked = false
        grantHost.checked = false
        grantComposedWatch.checked = false
        grantSerial.checked = false
        grantShell.checked = false
        grantSsh.checked = false
        extensionMetadata = ({})
        extensionMetadataPane = ""
        resetStateReview()
    }
    function extensionGrants(): var {
        const result = []
        if (grantCopy.checked) result.push("copy-text")
        if (grantPaste.checked) result.push("paste-draft")
        if (grantHttps.checked) result.push("open-https")
        if (grantFolder.checked) result.push("open-folder")
        if (wasm.protocolVersion >= 3) {
            if (grantSnippet.checked) result.push("save-snippet")
            if (grantRunbook.checked) result.push("save-runbook")
            if (grantWatch.checked) result.push("save-watch")
        }
        if (wasm.protocolVersion >= 4) {
            if (grantHost.checked) result.push("save-host")
            if (grantComposedWatch.checked) result.push("save-composed-watch")
            if (grantSerial.checked) result.push("save-serial-profile")
            if (grantShell.checked) result.push("open-local-shell")
            if (grantSsh.checked) result.push("connect-ssh")
        }
        if (wasm.protocolVersion >= 5 && grantState.checked) result.push("save-state")
        if (wasm.protocolVersion >= 6 && grantStorage.checked) result.push("save-storage")
        return result
    }
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - 32, Kirigami.Units.gridUnit * 44)
    height: Math.min(parent.height - 32, Kirigami.Units.gridUnit * 32)
    title: KI18n.i18nc("@title:window","Projects, Consoles & Extensions")
    standardButtons: Controls.Dialog.Close
    onAboutToShow: { selection = null; manifest = []; status = ""; consent.checked = false; }
    onClosed: { tmuxControl.close(); webReview.close(); accountReview.close(); resourceReview.close(); proposalReview.close(); tools.cancel(); cloudTools.cancel(); cloudPanel.queryKey = ""; cloudScope.clear(); target.clear(); group.clear(); wasm.clear(); wasm.clearCatalog(); wasmContext.clear(); publisherFingerprint.clear(); resetExtensionGrants(); manifest = []; selection = null; }
    TmuxControlDialog { id: tmuxControl; parent: Controls.Overlay.overlay }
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
        onAccepted: { publisherFingerprint.clear(); wasmContext.clear(); dialog.resetExtensionGrants(); wasm.review(selectedFile); consent.checked = false; }
    }
    Dialogs.FolderDialog {
        id: catalogPicker
        title: KI18n.i18nc("@title:window","Choose a local signed extension folder")
        onAccepted: { wasm.scanCatalog(selectedFolder); consent.checked=false; }
    }
    Controls.Dialog {
        id:webReview
        parent:Controls.Overlay.overlay; anchors.centerIn:parent; modal:true
        width:Math.min(parent.width-24,Kirigami.Units.gridUnit*65)
        height:Math.min(parent.height-24,Kirigami.Units.gridUnit*48)
        title:KI18n.i18nc("@title:window","Official cloud console")
        standardButtons:Controls.Dialog.Close
        property string providerId:""
        onAboutToShow:webLoader.setSource(Qt.resolvedUrl("CloudWebConsole.qml"),{providerTools:cloudTools,providerId:providerId})
        onClosed:{webLoader.source="";providerId=""}
        contentItem:ColumnLayout {
            Loader { id:webLoader; Layout.fillWidth:true; Layout.fillHeight:true }
            Controls.Label {
                Layout.fillWidth:true
                visible:webLoader.status===Loader.Error
                wrapMode:Text.WordWrap
                text:KI18n.i18nc("@info","Embedded console could not load. Open the official provider website instead.")
                Accessible.role:Accessible.StatusBar
                Accessible.name:text
                onVisibleChanged:if(visible)Accessible.announce(this.text,Accessible.Polite)
            }
            Controls.Button { visible:webLoader.status===Loader.Error; text:KI18n.i18nc("@action:button","Open in system browser"); onClicked:cloudTools.openCloudWeb(webReview.providerId,true) }
        }
    }
    Controls.Dialog {
        id:accountReview
        parent:Controls.Overlay.overlay; anchors.centerIn:parent; modal:true
        width:Math.min(parent.width-32,Kirigami.Units.gridUnit*30)
        height:Math.min(parent.height-32,Kirigami.Units.gridUnit*22)
        title:KI18n.i18nc("@title:window","Choose provider account or context")
        standardButtons:Controls.Dialog.Cancel
        property string providerId:""
        onClosed:{accountTools.clearResults();providerId=""}
        contentItem:ColumnLayout {
            Controls.Label { Layout.fillWidth:true; wrapMode:Text.WordWrap; text:KI18n.i18nc("@info","Select an existing CLI account or context. This does not change the CLI default or sign in.") }
            Controls.BusyIndicator { visible:running; running:accountTools.busy; Accessible.name:KI18n.i18nc("@info:accessibility","Cloud account query in progress") }
            Controls.Label { Layout.fillWidth:true; text:accountTools.message; wrapMode:Text.WordWrap; textFormat:Text.PlainText
                Accessible.role:Accessible.StatusBar; Accessible.name:this.text; onTextChanged:if(visible&&this.text.length>0)Accessible.announce(this.text,Accessible.Polite) }
            Controls.ScrollView {
                Layout.fillWidth:true; Layout.fillHeight:true
                WorkspaceList {
                    listName: KI18n.i18nc("@region", "Provider accounts")
                    clip:true; model:!accountTools.busy&&accountTools.mode==="accounts/"+accountReview.providerId?accountTools.rows:[]
                    delegate:Controls.ItemDelegate {
                        id:accountRow
                        Accessible.name: accountRowTitle.text
                        required property var modelData
                        width:ListView.view.width
                        contentItem:Controls.Label { id: accountRowTitle; text:accountRow.modelData.name===accountRow.modelData.id?accountRow.modelData.id:accountRow.modelData.name+" · "+accountRow.modelData.id; wrapMode:Text.WrapAnywhere; textFormat:Text.PlainText }
                        onClicked:if(accountReview.providerId===provider.currentValue){cloudScope.text=modelData.id;consent.checked=false;accountReview.close()}
                    }
                }
            }
        }
    }
    Controls.Dialog {
        id:resourceReview
        parent:Controls.Overlay.overlay; anchors.centerIn:parent; modal:true
        width:Math.min(parent.width-32,Kirigami.Units.gridUnit*37)
        height:Math.min(parent.height-32,Kirigami.Units.gridUnit*30)
        title:KI18n.i18nc("@title:window","Inspect cloud resource")
        standardButtons:Controls.Dialog.Close
        property string providerId:""
        property string scope:""
        property string location:""
        property string resource:""
        property string containerName:""
        property bool requestedLogs:false
        onClosed:{resourceTools.clearResults();logTools.clearResults();providerId="";scope="";location="";resource="";containerName="";requestedLogs=false;containerConsent.checked=false;}
        contentItem:ColumnLayout {
            Controls.Label { Layout.fillWidth:true; text:resourceReview.scope+" / "+resourceReview.location+" / "+resourceReview.resource; textFormat:Text.PlainText; wrapMode:Text.WrapAnywhere; font.bold:true }
            Controls.Label { Layout.fillWidth:true; text:KI18n.i18nc("@info","Read-only projected resource fields. Select an exact container to inspect recent logs or launch a separate terminal."); wrapMode:Text.WordWrap }
            Controls.BusyIndicator { visible:running; running:resourceTools.busy||logTools.busy; Accessible.name:KI18n.i18nc("@info:accessibility","Cloud resource or log request in progress") }
            Controls.Label { Layout.fillWidth:true; text:resourceTools.message; textFormat:Text.PlainText; wrapMode:Text.WordWrap
                Accessible.role:Accessible.StatusBar; Accessible.name:this.text; onTextChanged:if(visible&&this.text.length>0)Accessible.announce(this.text,Accessible.Polite) }
            Controls.ScrollView {
                id:resourceScroll
                Layout.fillWidth:true; Layout.fillHeight:true
                ColumnLayout {
                    width:resourceScroll.availableWidth
                    Repeater {
                        model:!resourceTools.busy&&resourceTools.mode==="details/"+resourceReview.providerId?resourceTools.rows:[]
                        delegate:ColumnLayout {
                            id:resourceRow
                            required property var modelData
                            Layout.fillWidth:true
                            Controls.Label { Layout.fillWidth:true; text:resourceRow.modelData.label; font.bold:true; textFormat:Text.PlainText; wrapMode:Text.WrapAnywhere }
                            Controls.Label { Layout.fillWidth:true; visible:!resourceRow.modelData.container; text:resourceRow.modelData.value; textFormat:Text.PlainText; wrapMode:Text.WrapAnywhere }
                            Controls.RadioButton { visible:!!resourceRow.modelData.container; text:resourceRow.modelData.value; checked:resourceReview.containerName===resourceRow.modelData.value
                                enabled:!logTools.busy
                                onClicked:{resourceReview.containerName=resourceRow.modelData.value;resourceReview.requestedLogs=false;logTools.clearResults();containerConsent.checked=false;} }
                        }
                    }
                    Controls.Label { Layout.fillWidth:true; visible:resourceReview.requestedLogs; text:logTools.message; wrapMode:Text.WordWrap; textFormat:Text.PlainText
                        Accessible.role:Accessible.StatusBar; Accessible.name:this.text; onTextChanged:if(visible&&this.text.length>0)Accessible.announce(this.text,Accessible.Polite) }
                    WorkspaceTextArea {
                        Layout.fillWidth:true; readOnly:true; selectByMouse:true; visible:resourceReview.requestedLogs&&!logTools.busy
                        text:visible&&logTools.mode==="cloud-logs"&&logTools.rows.length?logTools.rows[0].value:""
                        textFormat:TextEdit.PlainText; wrapMode:TextEdit.WrapAnywhere
                        Accessible.name:KI18n.i18nc("@info:accessibility","Recent container log output")
                    }
                }
            }
            Controls.Label {
                Layout.fillWidth:true; visible:resourceReview.providerId==="kube"; wrapMode:Text.WrapAnywhere; textFormat:Text.PlainText
                text:resourceReview.containerName.length?resourceTools.previewKubeContainer(resourceReview.scope,resourceReview.resource,resourceReview.location,resourceReview.containerName).join(" "):KI18n.i18nc("@info","Choose a container. Logs may include sensitive application output; nothing is saved automatically.")
            }
            Controls.CheckBox { id:containerConsent; visible:resourceReview.providerId==="kube"; text:KI18n.i18nc("@option:check","I reviewed the exact container and action"); enabled:resourceReview.containerName.length>0&&!logTools.busy }
            RowLayout {
                visible:resourceReview.providerId==="kube"
                Controls.Button {
                    text:KI18n.i18nc("@action:button","Read recent logs"); enabled:containerConsent.checked&&!logTools.busy
                    onClicked:{resourceReview.requestedLogs=logTools.readKubeLogs(resourceReview.scope,resourceReview.resource,resourceReview.location,resourceReview.containerName,true);containerConsent.checked=false;}
                }
                Controls.Button {
                    text:KI18n.i18nc("@action:button","Open container shell"); enabled:containerConsent.checked&&!logTools.busy
                    onClicked:{if(resourceTools.openKubeContainer(dialog.sessionModel,resourceReview.scope,resourceReview.resource,resourceReview.location,resourceReview.containerName,true)){resourceReview.close();dialog.close();}containerConsent.checked=false;}
                }
                Controls.Button { text:KI18n.i18nc("@action:button","Cancel logs"); visible:logTools.busy; onClicked:{logTools.cancel();resourceReview.requestedLogs=false;} }
            }
        }
    }
    Controls.Dialog {
        id: proposalReview
        parent: Controls.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: Math.min(parent.width - 32, Kirigami.Units.gridUnit * 34)
        height: Math.min(parent.height - 32, Kirigami.Units.gridUnit * 24)
        title: KI18n.i18nc("@title:window","Review extension action")
        standardButtons: Controls.Dialog.Cancel
        property var proposal: null
        property string resultRevision: ""
        property string pane: ""
        property string paneTitle: ""
        onOpened: approveProposal.checked=false
        onClosed: { approveProposal.checked=false; proposal=null; resultRevision=""; pane=""; paneTitle="" }
        function describeKind(kind) {
            switch(kind) {
            case "copy-text": return KI18n.i18nc("@info","Copy text to the system clipboard")
            case "paste-draft": return KI18n.i18nc("@info","Paste a single-line draft without Enter into the selected non-private pane")
            case "open-https": return KI18n.i18nc("@info","Open an HTTPS address in your browser")
            case "open-folder": return KI18n.i18nc("@info","Open an existing local directory in your file manager")
            case "save-state": return KI18n.i18nc("@info","Replace only this installed extension’s local non-secret state with the exact value below. If it changed since your review, the write will be refused.")
            case "save-storage": return KI18n.i18nc("@info","Set this exact package-local storage value after review. An empty value removes the key. Changes since review are refused.")
            case "save-snippet": return KI18n.i18nc("@info","Create a new reusable snippet; never paste or replace an existing snippet")
            case "save-runbook": return KI18n.i18nc("@info","Create a new runbook recipe; no steps are executed")
            case "save-watch": return KI18n.i18nc("@info","Create a new output watch recipe; the watch is not armed")
            case "save-host": return KI18n.i18nc("@info","Create a saved SSH destination without connecting or replacing an existing host")
            case "save-composed-watch": return KI18n.i18nc("@info","Save a multi-condition output watch; it will not be armed")
            case "save-serial-profile": return KI18n.i18nc("@info","Save serial framing settings without opening any device")
            case "open-local-shell": return KI18n.i18nc("@info","Open a new local terminal with your configured shell profile in this exact directory")
            case "connect-ssh": return KI18n.i18nc("@info","Start a new SSH session to this exact destination using your local OpenSSH configuration and normal host-key checks")
            default: return KI18n.i18nc("@info","Unsupported action")
            }
        }
        contentItem: ColumnLayout {
            Controls.Label { Layout.fillWidth:true; text:proposalReview.proposal?.label ?? ""; font.bold:true; wrapMode:Text.WrapAnywhere; textFormat:Text.PlainText }
            Controls.Label { Layout.fillWidth:true; wrapMode:Text.WordWrap; text:proposalReview.describeKind(proposalReview.proposal?.kind ?? "") }
            Controls.Label { Layout.fillWidth:true; visible:dialog.paneAction(proposalReview.proposal?.kind ?? ""); wrapMode:Text.WrapAnywhere; textFormat:Text.PlainText
                text:KI18n.i18nc("@info","Target pane: %1",proposalReview.paneTitle) }
            Controls.Label {
                Layout.fillWidth:true; wrapMode:Text.WordWrap
                visible:wasm.protocolVersion>=4&&dialog.paneAction(proposalReview.proposal?.kind ?? "")&&wasm.boundPane!==proposalReview.pane
                text:KI18n.i18nc("@info","This action belongs to another pane. Cancel and return to the original pane, or run the extension again.")
            }
            Controls.ScrollView {
                Layout.fillWidth:true; Layout.fillHeight:true
                WorkspaceTextArea { readOnly:true; text:proposalReview.proposal?.value ?? ""; placeholderText:proposalReview.proposal?.kind === "save-storage" ? KI18n.i18nc("@info","Empty value: remove this key") : ""; textFormat:TextEdit.PlainText; wrapMode:TextEdit.WrapAnywhere
                    Accessible.name:KI18n.i18nc("@info:accessibility","Exact extension action value") }
            }
            Controls.CheckBox { id:approveProposal; text:KI18n.i18nc("@option:check","I reviewed the exact value and destination") }
            Controls.Button {
                text:KI18n.i18nc("@action:button","Apply reviewed action")
                enabled:approveProposal.checked&&!!proposalReview.proposal&&proposalReview.resultRevision===wasm.resultRevision
                    &&(wasm.protocolVersion<4||!dialog.paneAction(proposalReview.proposal?.kind ?? "")||wasm.boundPane===proposalReview.pane)
                onClicked:{
                    if(wasm.applyProposal(dialog.sessionModel,proposalReview.proposal.id,proposalReview.resultRevision,proposalReview.pane,true))proposalReview.close()
                    else approveProposal.checked=false
                }
            }
            Controls.Label { Layout.fillWidth:true; wrapMode:Text.WordWrap; text:wasm.message; textFormat:Text.PlainText
                Accessible.role:Accessible.StatusBar; Accessible.name:this.text; onTextChanged:if(visible&&this.text.length>0)Accessible.announce(this.text,Accessible.Polite) }
        }
    }
    contentItem: ColumnLayout {
        Controls.TabBar {
            id: tabs; Layout.fillWidth: true
            onCurrentIndexChanged: { dialog.selection = null; consent.checked = false; dialog.status = ""; }
            AccentedTabButton { text: KI18n.i18nc("@title:tab","Projects") }
            AccentedTabButton { text: KI18n.i18nc("@title:tab","Multiplexers") }
            AccentedTabButton { text: KI18n.i18nc("@title:tab","Cloud") }
            AccentedTabButton { text: KI18n.i18nc("@title:tab","Extensions") }
            AccentedTabButton { text: KI18n.i18nc("@title:tab","Sandbox") }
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
                    WorkspaceList {
                        listName: KI18n.i18nc("@region", "Projects and issues")
                        clip: true; model: tools.mode === "git" || tools.mode.startsWith("work/") ? tools.rows : []
                        delegate: Controls.ItemDelegate {
                            id: projectRow
                            Accessible.name: projectRowTitle.text
                            required property var modelData
                            width: ListView.view.width
                            highlighted: modelData.path ? dialog.selection?.path === modelData.path : dialog.selection?.url === modelData.url
                            Accessible.selected: highlighted
                            contentItem: Controls.Label { id: projectRowTitle;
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
                Controls.Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: KI18n.i18nc("@info","Discover local tmux panes, Zellij sessions or detached GNU Screen sessions. Attach never forces another client to detach. Control workspace renders the reviewed tmux session in a separate non-resizing client; ordinary tmux pane focus can change existing clients.") }
                Controls.ComboBox { id: muxProvider; Layout.fillWidth: true; model: ["tmux","zellij","screen"]; Accessible.name: KI18n.i18nc("@info","Multiplexer provider")
                    onActivated: { dialog.selection = null; consent.checked = false; } }
                Controls.Button { text: KI18n.i18nc("@action:button","Discover sessions"); enabled: !tools.busy; onClicked: { dialog.selection = null; consent.checked = false; tools.discoverMux(muxProvider.currentText); } }
                Controls.ScrollView {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    WorkspaceList {
                        listName: KI18n.i18nc("@region", "Multiplexer sessions")
                        model: tools.mode === muxProvider.currentText ? tools.rows : []; clip: true
                        delegate: Controls.ItemDelegate {
                            id: muxRow
                            required property var modelData
                            width: ListView.view.width; highlighted: muxProvider.currentText === "tmux" ? dialog.selection?.pane === modelData.pane : dialog.selection?.session === modelData.session
                            Accessible.selected: highlighted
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
                    Controls.Button {
                        text: KI18n.i18nc("@action:button","Control workspace…")
                        visible: muxProvider.currentText === "tmux"
                        enabled: !!dialog.selection?.session && consent.checked && !tools.busy
                        onClicked: { tmuxControl.sessionId = dialog.selection.session; consent.checked = false; tmuxControl.open(); }
                    }
                }
            }
            ColumnLayout {
                id: cloudPanel
                property string queryKey: ""
                readonly property string scopeKey: JSON.stringify([provider.currentValue,cloudScope.text.trim(),group.text.trim()])
                readonly property var command: cloudTools.previewCloud(provider.currentValue,cloudScope.text.trim(),target.text.trim(),group.text.trim())
                Controls.Label { Layout.fillWidth: true; wrapMode: Text.WordWrap
                    text: KI18n.i18nc("@info","Discover up to 50 resources with your installed, authenticated provider CLI. Choose the explicit account and location first. An inventory status is not a connection guarantee.") }
                Controls.ComboBox { id: provider; Layout.fillWidth: true; textRole: "label"; valueRole: "value"
                    model: [{label:"AWS Systems Manager",value:"aws"},{label:"Azure SSH",value:"azure"},{label:"Google Compute SSH",value:"gcp"},{label:"Kubernetes shell",value:"kube"}]
                    Accessible.name: KI18n.i18nc("@info:accessibility","Cloud provider")
                    enabled: !cloudTools.busy
                    onActivated: { cloudPanel.queryKey = ""; cloudScope.clear(); target.clear(); group.clear(); consent.checked = false; } }
                GridLayout {
                    Layout.fillWidth: true; columns: 2
                    Controls.Label {
                        text: provider.currentValue === "aws" ? KI18n.i18nc("@label","AWS CLI profile") : provider.currentValue === "azure" ? KI18n.i18nc("@label","Subscription ID") : provider.currentValue === "gcp" ? KI18n.i18nc("@label","Project ID") : KI18n.i18nc("@label","Kubeconfig context")
                    }
                    Controls.TextField {
                        id: cloudScope; Layout.fillWidth: true; maximumLength:256; enabled:!cloudTools.busy
                        placeholderText: provider.currentValue === "aws" ? "default" : provider.currentValue === "azure" ? "xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx" : provider.currentValue === "gcp" ? "my-project" : "my-cluster"
                        Accessible.name: provider.currentValue === "aws" ? KI18n.i18nc("@info:accessibility","AWS CLI profile name") : provider.currentValue === "azure" ? KI18n.i18nc("@info:accessibility","Azure subscription UUID") : provider.currentValue === "gcp" ? KI18n.i18nc("@info:accessibility","Google Cloud project ID") : KI18n.i18nc("@info:accessibility","Kubernetes context name")
                        onTextChanged: { cloudPanel.queryKey = ""; target.clear(); consent.checked = false; }
                    }
                    Controls.Label {
                        text: provider.currentValue === "aws" ? KI18n.i18nc("@label","Region") : provider.currentValue === "azure" ? KI18n.i18nc("@label","Resource group") : provider.currentValue === "gcp" ? KI18n.i18nc("@label","Zone") : KI18n.i18nc("@label","Namespace")
                    }
                    Controls.TextField { id: group; Layout.fillWidth: true; maximumLength:80; enabled:!cloudTools.busy
                        placeholderText: provider.currentValue === "aws" ? "ca-central-1" : provider.currentValue === "azure" ? "my-resource-group" : provider.currentValue === "gcp" ? "northamerica-northeast1-a" : "default"
                        Accessible.name: provider.currentValue === "aws" ? KI18n.i18nc("@info:accessibility","AWS region") : provider.currentValue === "azure" ? KI18n.i18nc("@info:accessibility","Azure resource group") : provider.currentValue === "gcp" ? KI18n.i18nc("@info:accessibility","Google Cloud zone") : KI18n.i18nc("@info:accessibility","Kubernetes namespace")
                        onTextChanged: { cloudPanel.queryKey = ""; target.clear(); consent.checked = false; }
                    }
                }
                RowLayout {
                    Controls.Button {
                        text: KI18n.i18nc("@action:button","Discover resources")
                        enabled: !cloudTools.busy && consent.checked && cloudScope.text.trim().length>0 && group.text.trim().length>0
                        onClicked: {
                            target.clear(); cloudPanel.queryKey="";
                            if(cloudTools.listCloud(provider.currentValue,cloudScope.text.trim(),group.text.trim(),true)) cloudPanel.queryKey=cloudPanel.scopeKey;
                            consent.checked=false;
                        }
                    }
                    Controls.Button {
                        text:KI18n.i18nc("@action:button","Choose account…"); enabled:consent.checked&&!accountTools.busy&&!cloudTools.busy
                        onClicked:{
                            if(accountTools.listCloudAccounts(provider.currentValue,true)){accountReview.providerId=provider.currentValue;accountReview.open()}
                            consent.checked=false
                        }
                    }
                    Controls.Button { text:KI18n.i18nc("@action:button","Cancel query"); visible:cloudTools.busy; onClicked:cloudTools.cancel() }
                    Controls.BusyIndicator { running:cloudTools.busy; visible:running; Accessible.name:KI18n.i18nc("@info:accessibility","Cloud resource query in progress") }
                }
                Controls.Label { Layout.fillWidth:true; wrapMode:Text.WordWrap; text:cloudTools.message; textFormat:Text.PlainText
                    Accessible.role:Accessible.StatusBar; Accessible.name:this.text; onTextChanged:if(visible&&this.text.length>0)Accessible.announce(this.text,Accessible.Polite) }
                Controls.ScrollView {
                    Layout.fillWidth:true; Layout.fillHeight:true
                    WorkspaceList {
                        listName: KI18n.i18nc("@region", "Cloud targets")
                        model:cloudPanel.queryKey===cloudPanel.scopeKey && cloudTools.mode==="cloud/"+provider.currentValue ? cloudTools.rows : []; clip:true
                        delegate:Controls.ItemDelegate {
                            id:cloudRow
                            required property var modelData
                            width:ListView.view.width; highlighted:target.text===modelData.target
                            Accessible.name:modelData.target+" — "+modelData.status
                            Accessible.selected: highlighted
                            contentItem:Controls.Label { text:cloudRow.modelData.target+" · "+cloudRow.modelData.status; textFormat:Text.PlainText; wrapMode:Text.WrapAnywhere }
                            onClicked:{target.text=modelData.target;consent.checked=false;}
                        }
                    }
                }
                Controls.TextField {
                    id: target; Layout.fillWidth: true; maximumLength:provider.currentValue==="kube"?253:80; enabled:!cloudTools.busy
                    placeholderText: provider.currentValue === "aws" ? "i-… / mi-…" : provider.currentValue === "kube" ? KI18n.i18nc("@info:placeholder","Pod name (select or enter manually)") : KI18n.i18nc("@info:placeholder","VM name (select or enter manually)")
                    Accessible.name: KI18n.i18nc("@info:accessibility","Reviewed console target")
                    onTextChanged:consent.checked=false
                }
                Controls.Label { Layout.fillWidth:true; wrapMode:Text.WrapAnywhere; textFormat:Text.PlainText
                    text:cloudPanel.command.length ? cloudPanel.command.join(" ") : KI18n.i18nc("@info","Enter valid scope and target values to preview the command.") }
                RowLayout {
                    Controls.Button {
                        text:KI18n.i18nc("@action:button","Launch interactive console")
                        enabled:consent.checked && cloudPanel.command.length>0 && !cloudTools.busy
                        onClicked:{
                            if(cloudTools.openScopedCloud(dialog.sessionModel,provider.currentValue,cloudScope.text.trim(),target.text.trim(),group.text.trim(),true))dialog.close();
                            else dialog.status=KI18n.i18nc("@info","Invalid target or missing provider executable.");
                        }
                    }
                    Controls.Button {
                        text:KI18n.i18nc("@action:button","Inspect resource…"); enabled:consent.checked&&cloudPanel.command.length>0&&!resourceTools.busy&&!cloudTools.busy
                        onClicked:{
                            if(resourceTools.inspectCloud(provider.currentValue,cloudScope.text.trim(),target.text.trim(),group.text.trim(),true)){
                                resourceReview.providerId=provider.currentValue;resourceReview.scope=cloudScope.text.trim()
                                resourceReview.location=group.text.trim();resourceReview.resource=target.text.trim();resourceReview.open()
                            }
                            consent.checked=false
                        }
                    }
                }
                RowLayout {
                    visible:provider.currentValue!=="kube"
                    Controls.Button {
                        text:KI18n.i18nc("@action:button","Embedded web console…")
                        visible:cloudTools.embeddedWebAvailable
                        enabled:consent.checked&&!cloudTools.busy
                        onClicked:{webReview.providerId=provider.currentValue;webReview.open();consent.checked=false;}
                    }
                    Controls.Button {
                        text:KI18n.i18nc("@action:button","Open in system browser")
                        enabled:consent.checked&&!cloudTools.busy
                        onClicked:{cloudTools.openCloudWeb(provider.currentValue,true);consent.checked=false;}
                    }
                }
            }
            ColumnLayout {
                Controls.Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: KI18n.i18nc("@info","Version 1 extensions are reviewed JSON actions. They can copy a single-line command draft or open a reviewed HTTPS link. No arbitrary plugin code, background invocation, credentials or direct terminal writes.") }
                Controls.Button { text: KI18n.i18nc("@action:button","Review extension manifest…"); onClicked: extensionPicker.open() }
                Controls.ScrollView {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    WorkspaceList {
                        listName: KI18n.i18nc("@region", "Extensions")
                        clip: true; model: dialog.manifest.length ? dialog.manifest : tools.extensions
                        delegate: Controls.ItemDelegate {
                            required property var modelData
                            width: ListView.view.width; highlighted: dialog.selection?.extension === modelData.extension && dialog.selection?.id === modelData.id
                            Accessible.selected: highlighted
                            id: extensionRow
                            Accessible.name: modelData.name + " · " + modelData.label + " · " + modelData.type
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
            Controls.ScrollView {
                id: extensionScroll
                Layout.fillWidth:true; Layout.fillHeight:true
                clip:true
                ColumnLayout {
                    width:extensionScroll.availableWidth
                    Controls.Label { Layout.fillWidth:true; wrapMode:Text.WordWrap
                        text:wasm.available ? KI18n.i18nc("@info","Signed extensions receive only the context you review. They can return facts and proposed actions; every host action requires separate approval.")
                            : KI18n.i18nc("@info","Install a supported Wasmtime CLI to run extensions. Review and installation can still be performed without it.") }
                    RowLayout {
                        Layout.fillWidth:true
                        Controls.ComboBox {
                            id:installedExtensions; Layout.fillWidth:true; model:wasm.installedPackages
                            Accessible.name:KI18n.i18nc("@info:accessibility","Installed signed extension")
                            enabled:!wasm.busy
                            onActivated:consent.checked=false
                        }
                        Controls.Button { text:KI18n.i18nc("@action:button","Review installed"); enabled:installedExtensions.currentText.length>0&&!wasm.busy
                            onClicked:{publisherFingerprint.clear();wasmContext.clear();dialog.resetExtensionGrants();wasm.loadInstalled(installedExtensions.currentText);consent.checked=false;} }
                        Controls.Button { text:KI18n.i18nc("@action:button","Review file…"); enabled:!wasm.busy; onClicked:wasmPicker.open() }
                    }
                    RowLayout {
                        Layout.fillWidth:true
                        Controls.Button {
                            text:KI18n.i18nc("@action:button","Browse local extension catalog…")
                            enabled:!wasm.busy&&!wasm.catalogBusy
                            onClicked:catalogPicker.open()
                        }
                        Controls.BusyIndicator { visible:wasm.catalogBusy; running:wasm.catalogBusy; Accessible.name:KI18n.i18nc("@info:accessibility","Sandboxed extension catalog loading") }
                        Controls.Button {
                            text:KI18n.i18nc("@action:button","Clear catalog")
                            visible:!!wasm.catalogStatus
                            onClicked:wasm.clearCatalog()
                        }
                    }
                    Controls.Label { Layout.fillWidth:true; visible:!!wasm.catalogStatus; text:wasm.catalogStatus
                        wrapMode:Text.WordWrap; textFormat:Text.PlainText }
                    RowLayout {
                        Layout.fillWidth:true; visible:wasm.catalog.length>0
                        Controls.ComboBox {
                            id:catalogChoices; Layout.fillWidth:true
                            model:wasm.catalog; textRole:"title"
                            Accessible.name:KI18n.i18nc("@info:accessibility","Discovered signed extension")
                        }
                        Controls.Button {
                            text:KI18n.i18nc("@action:button","Review catalog package")
                            enabled:catalogChoices.currentIndex>=0&&!wasm.busy&&!wasm.catalogBusy
                            onClicked:{
                                const row=wasm.catalog[catalogChoices.currentIndex]
                                publisherFingerprint.clear(); wasmContext.clear(); dialog.resetExtensionGrants()
                                consent.checked=false; wasm.reviewCatalogEntry(row.path,row.revision)
                            }
                        }
                    }
                    Controls.Label {
                        Layout.fillWidth:true; visible:wasm.catalog.length>0&&catalogChoices.currentIndex>=0
                        text: {
                            const row=wasm.catalog[catalogChoices.currentIndex]
                            return row ? KI18n.i18nc("@info","File: %1 · protocol %2\nPublisher fingerprint (untrusted): %3\nPackage SHA-256: %4",row.filename,row.protocol,row.fingerprint,row.revision) : ""
                        }
                        wrapMode:Text.WrapAnywhere; textFormat:Text.PlainText
                    }

                    Controls.Button {
                        text:KI18n.i18nc("@action:button","Remove damaged installed entry")
                        visible:installedExtensions.currentText.length>0&&!wasm.revision
                        enabled:consent.checked&&!wasm.busy
                        onClicked:{wasm.removeDamagedInstalled(installedExtensions.currentText,true);consent.checked=false;}
                    }
                    Controls.Label {
                        Layout.fillWidth:true; visible:!!wasm.revision
                        text:wasm.signedPackage?wasm.packageTitle:KI18n.i18nc("@info","Unsigned development module")
                        font.bold:true; textFormat:Text.PlainText; wrapMode:Text.WrapAnywhere
                    }
                    Controls.Label { Layout.fillWidth:true; wrapMode:Text.WrapAnywhere; text:wasm.revision?"SHA-256: "+wasm.revision:""; textFormat:Text.PlainText }
                    Controls.Label { Layout.fillWidth:true; visible:wasm.signedPackage; wrapMode:Text.WrapAnywhere; textFormat:Text.PlainText
                        text:KI18n.i18nc("@info","Publisher fingerprint: %1",wasm.publisherFingerprint) }
                    Controls.Label { Layout.fillWidth:true; visible:wasm.signedPackage&&!wasm.publisherVerified; wrapMode:Text.WordWrap
                        text:KI18n.i18nc("@info","Match this fingerprint against a separately trusted publisher identity. Signatures alone do not authorize installation or running.") }
                    RowLayout {
                        visible:wasm.signedPackage&&!wasm.publisherVerified; Layout.fillWidth:true
                        Controls.TextField { id:publisherFingerprint; Layout.fillWidth:true; maximumLength:64
                            placeholderText:KI18n.i18nc("@info:placeholder","Trusted 64-character fingerprint"); Accessible.name:placeholderText
                            onTextChanged:consent.checked=false; enabled:!wasm.busy }
                        Controls.Button { text:KI18n.i18nc("@action:button","Verify publisher"); enabled:publisherFingerprint.text.length===64&&!wasm.busy
                            onClicked:{wasm.verifyPublisher(publisherFingerprint.text,true);consent.checked=false;} }
                    }
                    Controls.Label {
                        Layout.fillWidth:true; visible:wasm.signedPackage&&!!wasm.registryInfo.exists
                        wrapMode:Text.WrapAnywhere; textFormat:Text.PlainText
                        text: !wasm.registryInfo.valid
                            ? KI18n.i18nc("@info","The installed entry is damaged; it must be reviewed or removed before replacing it.")
                            : KI18n.i18nc("@info","Installed: %1 (%2)",wasm.registryInfo.currentTitle,
                                wasm.registryInfo.enabled?KI18n.i18nc("@info","enabled"):KI18n.i18nc("@info","disabled"))
                    }
                    Controls.Label {
                        Layout.fillWidth:true; visible:!!wasm.registryInfo.currentRevision&&!wasm.installed
                        wrapMode:Text.WrapAnywhere; textFormat:Text.PlainText
                        text: KI18n.i18nc("@info","Currently installed SHA-256: %1",wasm.registryInfo.currentRevision ?? "")
                    }
                    Controls.Label {
                        Layout.fillWidth:true; visible:!!wasm.registryInfo.currentRevision&&!wasm.installed
                            && wasm.registryInfo.currentProtocol!==wasm.protocolVersion
                        wrapMode:Text.WordWrap
                        text:KI18n.i18nc("@info","Capability change: installed protocol %1 → reviewed protocol %2. All grants must be chosen again.",wasm.registryInfo.currentProtocol ?? "—", wasm.protocolVersion)
                    }
                    Flow {
                        visible:wasm.signedPackage&&wasm.publisherVerified; Layout.fillWidth:true
                        spacing:Kirigami.Units.smallSpacing
                        Controls.Button {
                            text:wasm.registryInfo.currentRevision?KI18n.i18nc("@action:button","Install reviewed update"):KI18n.i18nc("@action:button","Install reviewed revision")
                            enabled:consent.checked&&!wasm.installed&&!wasm.busy
                            onClicked:{wasm.installReviewed(wasm.revision,true);dialog.resetExtensionGrants();consent.checked=false;}
                        }
                        Controls.Button {
                            text:wasm.registryInfo.enabled?KI18n.i18nc("@action:button","Disable extension"):KI18n.i18nc("@action:button","Enable extension")
                            visible:wasm.installed
                            enabled:consent.checked&&!wasm.busy
                            onClicked:{wasm.setInstalledEnabled(wasm.revision,!wasm.registryInfo.enabled,true);dialog.resetExtensionGrants();consent.checked=false;}
                        }
                        Controls.Button { text: KI18n.i18nc("@action:button","Remove installed revision"); enabled:consent.checked&&wasm.installed&&!wasm.busy
                            onClicked:{wasm.removeInstalled(wasm.revision,true);dialog.resetExtensionGrants();consent.checked=false;} }
                    }
                    Controls.Label {
                        Layout.fillWidth:true; visible:wasm.installed&&!!wasm.registryInfo.previousRevision
                        wrapMode:Text.WrapAnywhere; textFormat:Text.PlainText
                        text:KI18n.i18nc("@info","Rollback candidate: %1 · SHA-256: %2",wasm.registryInfo.previousTitle ?? "",wasm.registryInfo.previousRevision ?? "")
                    }
                    Controls.Label {
                        Layout.fillWidth:true; visible:wasm.installed&&!!wasm.registryInfo.previousRevision
                        wrapMode:Text.WordWrap
                        text:KI18n.i18nc("@info","Previous release uses extension protocol %1.",wasm.registryInfo.previousProtocol ?? "—")
                    }
                    Controls.Button {
                        visible:wasm.installed&&!!wasm.registryInfo.previousRevision
                        text:KI18n.i18nc("@action:button","Restore reviewed previous revision")
                        enabled:consent.checked&&!wasm.busy
                        onClicked:{wasm.rollbackInstalled(wasm.revision,wasm.registryInfo.previousRevision,true);wasmContext.clear();dialog.resetExtensionGrants();consent.checked=false;}
                    }
                    Controls.Label { Layout.fillWidth:true; visible:!!wasm.revision; text:wasm.protocolVersion>=6
                        ? KI18n.i18nc("@info","All earlier actions plus reviewed, bounded local non-secret text and key/value storage for this installed extension. No guest filesystem access.")
                        : wasm.protocolVersion>=5
                        ? KI18n.i18nc("@info","All earlier actions plus separately reviewed, local non-secret state for this installed extension. No guest filesystem access.")
                        : wasm.protocolVersion>=4
                        ? KI18n.i18nc("@info","Pane-bound actions, optionally reviewed grid metadata, compound watches, serial profiles, saved hosts, and separately approved local or SSH sessions, in addition to earlier capabilities.")
                        : wasm.protocolVersion>=3
                        ? KI18n.i18nc("@info","Capabilities: facts, copy, paste draft, HTTPS and folder proposals, plus create-only snippets, runbooks and output watch recipes.")
                        : wasm.actionProtocol
                        ? KI18n.i18nc("@info","Capabilities: reviewed facts, copy, paste draft, HTTPS browser and local folder proposals.")
                        : KI18n.i18nc("@info","Capabilities: plain message and copy-only draft."); wrapMode:Text.WordWrap }
                    Controls.Button {
                        text:KI18n.i18nc("@action:button","Preview recent output from current pane")
                        enabled:!!wasm.revision&&!wasm.busy&&!!dialog.sessionModel.currentSession&&!dialog.sessionModel.currentSession.privatePane
                        onClicked:{
                            const excerpt=wasm.previewPaneContext(dialog.sessionModel,dialog.sessionModel.currentPaneId(),true)
                            if(excerpt.length)wasmContext.text=excerpt
                            else dialog.status=KI18n.i18nc("@info","No safe complete recent output available in the selected normal-screen pane.")
                            consent.checked=false
                        }
                    }
                    Controls.Label { Layout.fillWidth:true; wrapMode:Text.WordWrap; text:KI18n.i18nc("@info","Review and redact context before sending it. Private pane output is never sampled; nothing is sent on preview.") }
                    WorkspaceTextArea {
                        id:wasmContext; Layout.fillWidth:true; Layout.preferredHeight:Kirigami.Units.gridUnit*6
                        placeholderText:KI18n.i18nc("@info","Optional non-secret context to send to the extension")
                        Accessible.name:placeholderText; enabled:!wasm.busy; textFormat:TextEdit.PlainText; wrapMode:TextEdit.Wrap
                        onTextChanged:consent.checked=false
                    }
                    RowLayout {
                        Layout.fillWidth:true; visible:wasm.protocolVersion>=4 && !!wasm.revision
                        Controls.Button {
                            text:KI18n.i18nc("@action:button","Preview pane metadata")
                            enabled:!wasm.busy&&!!dialog.sessionModel.currentSession&&!dialog.sessionModel.currentSession.privatePane
                            onClicked:{
                                dialog.extensionMetadataPane=dialog.sessionModel.currentPaneId()
                                dialog.extensionMetadata=wasm.previewPaneMetadata(dialog.sessionModel,dialog.extensionMetadataPane,true)
                                consent.checked=false
                            }
                        }
                        Controls.Button {
                            text:KI18n.i18nc("@action:button","Exclude metadata")
                            enabled:!wasm.busy&&Object.keys(dialog.extensionMetadata).length>0
                            onClicked:{dialog.extensionMetadata=({});dialog.extensionMetadataPane="";consent.checked=false}
                        }
                    }
                    Controls.Label {
                        Layout.fillWidth:true; wrapMode:Text.WrapAnywhere; textFormat:Text.PlainText
                        visible:wasm.protocolVersion>=4&&Object.keys(dialog.extensionMetadata).length>0
                        text:KI18n.i18nc("@info","Reviewed metadata (no names, host addresses, paths or output): %1",JSON.stringify(dialog.extensionMetadata))
                    }
                    Controls.Label {
                        Layout.fillWidth:true; visible:wasm.actionProtocol && !!wasm.revision
                        wrapMode:Text.WordWrap
                        text:KI18n.i18nc("@info","Allow proposal types for this run only. Leave all unchecked for information only. Every returned action still needs separate approval.")
                    }
                    ColumnLayout {
                        Layout.fillWidth:true; visible:wasm.installed&&(wasm.protocolVersion>=5||wasm.registryInfo.hasSavedState===true)
                        Controls.Label {
                            Layout.fillWidth:true; wrapMode:Text.WordWrap
                            text:KI18n.i18nc("@info","Extension storage stays on this device, isolated by installed package ID and publisher. Do not store passwords or tokens. Preview it before authorizing a read or change; uninstalling removes it. Key/value storage is limited to 16 keys, 64 characters per key, 2,048 UTF-16 units per value and 16 KiB total.")
                        }
                        RowLayout {
                            Layout.fillWidth:true
                            Controls.Button {
                                text:KI18n.i18nc("@action:button","Review saved state")
                                enabled:!wasm.busy&&wasm.publisherVerified
                                onClicked:{
                                    dialog.resetStateReview()
                                    dialog.extensionState=wasm.previewSavedState(wasm.revision,true)
                                    if (!dialog.extensionState.revision) dialog.status=KI18n.i18nc("@info","Load the current installed extension to review its local state.")
                                    consent.checked=false
                                }
                            }
                            Controls.Button {
                                text:KI18n.i18nc("@action:button","Hide state")
                                visible:!!dialog.extensionState.revision
                                onClicked:{dialog.resetStateReview();consent.checked=false}
                            }
                        }
                        Controls.Label {
                            Layout.fillWidth:true; visible:!!dialog.extensionState.revision
                            text:wasm.protocolVersion>=6
                                ? KI18n.i18nc("@info","Exact current text state (not sent unless included below):")
                                : KI18n.i18nc("@info","Exact current local state (not sent unless included below):")
                        }
                        Controls.ScrollView {
                            Layout.fillWidth:true; Layout.preferredHeight:Kirigami.Units.gridUnit*5
                            visible:!!dialog.extensionState.revision
                            WorkspaceTextArea {
                                readOnly:true; textFormat:TextEdit.PlainText; wrapMode:TextEdit.WrapAnywhere
                                text:dialog.extensionState.text ?? ""
                                placeholderText:KI18n.i18nc("@info","No saved state")
                                Accessible.name:KI18n.i18nc("@info:accessibility","Reviewed current extension state")
                            }
                        }
                        Controls.Label {
                            Layout.fillWidth:true; visible:wasm.protocolVersion>=6&&!!dialog.extensionState.revision
                            text:KI18n.i18nc("@info","Exact current key/value entries (not sent unless included below):")
                        }
                        Controls.ScrollView {
                            Layout.fillWidth:true; Layout.preferredHeight:Kirigami.Units.gridUnit*5
                            visible:wasm.protocolVersion>=6&&!!dialog.extensionState.revision
                            WorkspaceTextArea {
                                readOnly:true; textFormat:TextEdit.PlainText; wrapMode:TextEdit.WrapAnywhere
                                text:JSON.stringify(dialog.extensionState.values ?? ({}), null, 2)
                                placeholderText:KI18n.i18nc("@info","No saved key/value entries")
                                Accessible.name:KI18n.i18nc("@info:accessibility","Reviewed current extension key/value storage")
                            }
                        }
                        Controls.CheckBox {
                            id:includeState; visible:wasm.protocolVersion>=5&&!!dialog.extensionState.revision
                            enabled:!wasm.busy&&wasm.reviewedEnabled
                            text:wasm.protocolVersion>=6
                                ? KI18n.i18nc("@option:check","Include reviewed storage in the next run")
                                : KI18n.i18nc("@option:check","Include this state in the next run")
                            onToggled:consent.checked=false
                        }
                        Controls.CheckBox {
                            id:grantState; visible:wasm.protocolVersion>=5&&!!dialog.extensionState.revision
                            enabled:!wasm.busy&&wasm.reviewedEnabled
                            text:wasm.protocolVersion>=6
                                ? KI18n.i18nc("@option:check","Allow a proposal to replace legacy text state")
                                : KI18n.i18nc("@option:check","Allow a proposal to replace this state")
                            onToggled:consent.checked=false
                        }
                        Controls.CheckBox {
                            id:grantStorage; visible:wasm.protocolVersion>=6&&!!dialog.extensionState.revision
                            enabled:!wasm.busy&&wasm.reviewedEnabled
                            text:KI18n.i18nc("@option:check","Allow proposals to set or remove package-local keys")
                            onToggled:consent.checked=false
                        }
                        Controls.Button {
                            text:wasm.protocolVersion>=6
                                ? KI18n.i18nc("@action:button","Clear all reviewed storage")
                                : KI18n.i18nc("@action:button","Clear reviewed state")
                            visible:!!dialog.extensionState.revision
                            enabled:!wasm.busy&&consent.checked
                            onClicked:{
                                if (wasm.clearSavedState(wasm.revision,dialog.extensionState.revision,true)) dialog.resetStateReview()
                                consent.checked=false
                            }
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth:true; visible:wasm.actionProtocol && !!wasm.revision
                        Controls.CheckBox { id:grantCopy; text:KI18n.i18nc("@option:check","Copy text proposals"); enabled:!wasm.busy; onToggled:consent.checked=false }
                        Controls.CheckBox { id:grantPaste; text:KI18n.i18nc("@option:check","Paste a single-line draft to a reviewed pane"); enabled:!wasm.busy; onToggled:consent.checked=false }
                        Controls.CheckBox { id:grantHttps; text:KI18n.i18nc("@option:check","Open HTTPS links"); enabled:!wasm.busy; onToggled:consent.checked=false }
                        Controls.CheckBox { id:grantFolder; text:KI18n.i18nc("@option:check","Open existing local folders"); enabled:!wasm.busy; onToggled:consent.checked=false }
                        Controls.CheckBox { id:grantSnippet; visible:wasm.protocolVersion>=3; text:KI18n.i18nc("@option:check","Propose new reusable snippets"); enabled:!wasm.busy; onToggled:consent.checked=false }
                        Controls.CheckBox { id:grantRunbook; visible:wasm.protocolVersion>=3; text:KI18n.i18nc("@option:check","Propose new runbook recipes (never run automatically)"); enabled:!wasm.busy; onToggled:consent.checked=false }
                        Controls.CheckBox { id:grantWatch; visible:wasm.protocolVersion>=3; text:KI18n.i18nc("@option:check","Propose new output watch recipes (never arm automatically)"); enabled:!wasm.busy; onToggled:consent.checked=false }
                        Controls.CheckBox { id:grantHost; visible:wasm.protocolVersion>=4; text:KI18n.i18nc("@option:check","Propose saved SSH destinations"); enabled:!wasm.busy; onToggled:consent.checked=false }
                        Controls.CheckBox { id:grantComposedWatch; visible:wasm.protocolVersion>=4; text:KI18n.i18nc("@option:check","Propose compound output watch recipes"); enabled:!wasm.busy; onToggled:consent.checked=false }
                        Controls.CheckBox { id:grantSerial; visible:wasm.protocolVersion>=4; text:KI18n.i18nc("@option:check","Propose serial port profiles (no device access)"); enabled:!wasm.busy; onToggled:consent.checked=false }
                        Controls.CheckBox { id:grantShell; visible:wasm.protocolVersion>=4; text:KI18n.i18nc("@option:check","Propose opening a local terminal"); enabled:!wasm.busy; onToggled:consent.checked=false }
                        Controls.CheckBox { id:grantSsh; visible:wasm.protocolVersion>=4; text:KI18n.i18nc("@option:check","Propose opening an SSH session"); enabled:!wasm.busy; onToggled:consent.checked=false }
                    }
                    Controls.Label {
                        Layout.fillWidth:true; wrapMode:Text.WrapAnywhere; textFormat:Text.PlainText
                        visible:wasm.protocolVersion>=4&&dialog.extensionGrants().some(kind => dialog.paneAction(kind))
                        text:KI18n.i18nc("@info","Pane actions will be bound to the current non-private pane. Switch to the intended pane before running.")
                    }
                    Controls.Button {
                        text:KI18n.i18nc("@action:button","Run reviewed module")
                        enabled:!!wasm.revision&&wasm.publisherVerified&&wasm.reviewedEnabled&&wasm.available&&consent.checked&&!wasm.busy&&wasmContext.length<=8192
                        onClicked:{
                            const grants=dialog.extensionGrants()
                            const hasMetadata=Object.keys(dialog.extensionMetadata).length>0
                            const needsPane=wasm.protocolVersion>=4&&(hasMetadata||grants.some(kind => dialog.paneAction(kind)))
                            const pane=needsPane?(hasMetadata?dialog.extensionMetadataPane:dialog.sessionModel.currentPaneId()):""
                            if (wasm.protocolVersion>=5&&(includeState.checked||grantState.checked||grantStorage.checked)) {
                                wasm.runWithState(dialog.sessionModel,wasm.revision,wasmContext.text,grants,pane,dialog.extensionMetadata,dialog.extensionState.revision ?? "",includeState.checked,true)
                            } else if (needsPane) {
                                wasm.runForPane(dialog.sessionModel,wasm.revision,wasmContext.text,grants,pane,dialog.extensionMetadata,true)
                            } else wasm.runWithGrants(wasm.revision,wasmContext.text,grants,true)
                            dialog.resetExtensionGrants();consent.checked=false
                        }
                    }
                    Controls.BusyIndicator { visible:wasm.busy; running:wasm.busy; Accessible.name:KI18n.i18nc("@info:accessibility","Sandboxed extension running") }
                    Controls.Label { Layout.fillWidth:true; wrapMode:Text.WrapAnywhere; text:wasm.message; textFormat:Text.PlainText
                        Accessible.role:Accessible.StatusBar; Accessible.name:this.text; onTextChanged:if(visible&&this.text.length>0)Accessible.announce(this.text,Accessible.Polite) }
                    Repeater {
                        model:wasm.facts
                        delegate:ColumnLayout {
                            id:factRow
                            required property var modelData
                            Layout.fillWidth:true
                            Controls.Label { Layout.fillWidth:true; text:factRow.modelData.label; font.bold:true; textFormat:Text.PlainText; wrapMode:Text.WrapAnywhere }
                            Controls.Label { Layout.fillWidth:true; text:factRow.modelData.value; textFormat:Text.PlainText; wrapMode:Text.WrapAnywhere }
                        }
                    }
                    Repeater {
                        model:wasm.proposals
                        delegate:Controls.ItemDelegate {
                            id:actionRow
                            focusPolicy: Qt.StrongFocus
                            Accessible.name: modelData.label + " · " + proposalReview.describeKind(modelData.kind)
                            required property var modelData
                            Layout.fillWidth:true
                            contentItem:ColumnLayout {
                                Controls.Label { Layout.fillWidth:true; text:actionRow.modelData.label; font.bold:true; textFormat:Text.PlainText; wrapMode:Text.WrapAnywhere }
                                Controls.Label { Layout.fillWidth:true; text:proposalReview.describeKind(actionRow.modelData.kind); wrapMode:Text.WordWrap }
                            }
                            onClicked:{
                                proposalReview.proposal=actionRow.modelData; proposalReview.resultRevision=wasm.resultRevision
                                proposalReview.pane=dialog.sessionModel.currentPaneId()
                                proposalReview.paneTitle=dialog.sessionModel.currentSession?.title ?? KI18n.i18nc("@info","No pane")
                                proposalReview.open()
                            }
                        }
                    }
                    Controls.TextField { Layout.fillWidth:true; visible:!!wasm.draft; readOnly:true; text:wasm.draft; Accessible.name:KI18n.i18nc("@info","Proposed command draft") }
                    Controls.Button { visible:!!wasm.draft; text:KI18n.i18nc("@action:button","Copy proposed draft"); onClicked:wasm.copyResultDraft(dialog.sessionModel,wasm.resultRevision,true) }
                    Controls.Button { text:KI18n.i18nc("@action:button","Clear module and context"); onClicked:{wasm.clear();wasmContext.clear();publisherFingerprint.clear();dialog.resetExtensionGrants();consent.checked=false;} }
                }
            }
        }
        Controls.CheckBox { id: consent; text: KI18n.i18nc("@option:check","I reviewed the target and requested action") }
        Controls.Label {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            text: dialog.status || tools.message
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
        }
    }
}
