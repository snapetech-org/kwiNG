// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Dialogs as Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.ki18n
import io.github.snapetech_org.kwing

Controls.Dialog {
    id: dialog
    objectName: "workflowTransferDialog"
    required property TabModel sessionModel
    readonly property string kind: kindBox.currentValue ?? "snippets"
    readonly property bool eligible: !!sessionModel.currentSession && !sessionModel.currentSession.privatePane
    onEligibleChanged: {
        if (!eligible && visible) {
            openFile.close();
            saveFile.close();
            close();
        }
    }
    property var localEntries: []
    property var incoming: []
    property var selectedNames: []
    property var detail: null
    property string revision: ""
    property url sourceFile: ""
    property string message: ""

    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 44)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 31)
    title: KI18n.i18nc("@title:window", "Import and Export Workflows")
    standardButtons: Controls.Dialog.Close

    function resetReview(): void {
        incoming = [];
        selectedNames = [];
        detail = null;
        sourceFile = "";
        revision = "";
        replaceCheck.checked = false;
    }
    function refreshLocal(): void {
        localEntries = eligible ? sessionModel.portableWorkflowEntries(kind) : [];
    }
    function formatValue(raw: string): string {
        if (["snippets", "hosts"].includes(kind)) return raw;
        // The local importer validates the schema before supplying a preview.
        // A pretty-printed inert document exposes exactly what will be saved.
        try { return JSON.stringify(JSON.parse(raw), null, 2); }
        catch (_) { return raw; }
    }
    function formatSnippetMetadata(group: string, tags: var): string {
        const groupLabel = group.length > 0 ? group : KI18n.i18nc("@info", "Ungrouped");
        const tagLabel = tags && tags.length > 0 ? tags.join(", ") : KI18n.i18nc("@info", "No tags");
        return KI18n.i18nc("@info", "Group: %1\nTags: %2", groupLabel, tagLabel);
    }
    function formatHostMetadata(groupPath: string, tags: var, settings: var): string {
        const groupLabel = groupPath.length > 0 ? groupPath : KI18n.i18nc("@info", "Ungrouped");
        const tagLabel = tags && tags.length > 0 ? tags.join(", ") : KI18n.i18nc("@info", "No tags");
        const user = settings?.user ? KI18n.i18nc("@info", "%1 (from %2)", settings.user, settings.userSource) : KI18n.i18nc("@info", "OpenSSH config");
        const port = settings?.port > 0 ? KI18n.i18nc("@info", "%1 (from %2)", settings.port, settings.portSource) : KI18n.i18nc("@info", "OpenSSH config");
        const jump = settings?.jumpHost ? KI18n.i18nc("@info", "%1 (from %2)", settings.jumpHost, settings.jumpHostSource) : KI18n.i18nc("@info", "OpenSSH config");
        const identity = settings?.identityFile ? KI18n.i18nc("@info", "%1 (from %2)", settings.identityFile, settings.identityFileSource)
            : settings?.identityFileSource ? KI18n.i18nc("@info", "OpenSSH defaults (from %1)", settings.identityFileSource)
            : KI18n.i18nc("@info", "OpenSSH config");
        const proxy = settings?.proxyType ? KI18n.i18nc("@info", "%1 %2:%3 (from %4)", settings.proxyType,
            settings.proxyHost, settings.proxyPort, settings.proxySource)
            : settings?.proxySource ? KI18n.i18nc("@info", "Direct connection (from %1)", settings.proxySource)
            : KI18n.i18nc("@info", "OpenSSH config");
        const environment = (settings?.environment ?? []).map(assignment => {
            const equals = assignment.indexOf("=");
            const name = equals > 0 ? assignment.slice(0, equals) : assignment;
            const source = settings?.environmentSources?.[name] ?? KI18n.i18nc("@info", "group profile");
            return KI18n.i18nc("@info", "%1 (from %2)", assignment, source);
        });
        const environmentLabel = environment.length > 0 ? environment.join(", ") : KI18n.i18nc("@info", "OpenSSH config");
        return KI18n.i18nc("@info", "Group: %1\nTags: %2\nResolved user: %3\nResolved SSH port: %4\nResolved jump host: %5\nResolved identity file: %6\nResolved proxy: %7\nResolved environment: %8",
            groupLabel, tagLabel, user, port, jump, identity, proxy, environmentLabel);
    }
    function review(url: url): void {
        resetReview();
        const result = sessionModel.reviewPortableWorkflow(kind, url);
        if (!result.valid) {
            message = result.error;
            return;
        }
        sourceFile = url;
        incoming = result.entries;
        revision = result.revision;
        message = KI18n.i18nc("@info", "Review entries and select those to import. Nothing is selected automatically.");
    }
    onAboutToShow: {
        kindBox.currentIndex = 0;
        message = "";
        resetReview();
        refreshLocal();
    }
    onClosed: {
        resetReview();
        localEntries = [];
        message = "";
    }

    Dialogs.FileDialog {
        id: openFile
        title: KI18n.i18nc("@title:window", "Choose Workflow Document")
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: [KI18n.i18nc("@item:inlistbox", "JSON documents (*.json)")]
        onAccepted: dialog.review(selectedFile)
    }
    Dialogs.FileDialog {
        id: saveFile
        title: KI18n.i18nc("@title:window", "Export Workflow Document")
        fileMode: Dialogs.FileDialog.SaveFile
        nameFilters: [KI18n.i18nc("@item:inlistbox", "JSON documents (*.json)")]
        defaultSuffix: "json"
        onAccepted: dialog.message = dialog.sessionModel.exportPortableWorkflow(dialog.kind, selectedFile)
            ? KI18n.i18nc("@info", "Local workflow document exported.") : KI18n.i18nc("@info", "Export failed. Check the destination and local store.")
    }
    contentItem: ColumnLayout {
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Portable local JSON contains saved recipes, snippets or connection settings. Nothing is armed, pasted, connected or run on import. Credential-store secrets and captured output are excluded. SSH identity file paths may be included, but key bytes are never exported; check user-authored text and local paths before sharing.")
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.ComboBox {
                id: kindBox
                Layout.fillWidth: true
                textRole: "label"
                valueRole: "value"
                model: [
                    {label: KI18n.i18nc("@item:inlistbox", "Command snippets"), value: "snippets"},
                    {label: KI18n.i18nc("@item:inlistbox", "Saved SSH hosts"), value: "hosts"},
                    {label: KI18n.i18nc("@item:inlistbox", "Serial framing"), value: "serial"},
                    {label: KI18n.i18nc("@item:inlistbox", "Output watches"), value: "watches"},
                    {label: KI18n.i18nc("@item:inlistbox", "Macros and runbooks"), value: "macros"},
                    {label: KI18n.i18nc("@item:inlistbox", "Terminal Workgroups"), value: "workgroups"}
                ]
                Accessible.name: KI18n.i18nc("@info:accessibility", "Workflow type")
                onActivated: {
                    dialog.resetReview();
                    dialog.refreshLocal();
                    dialog.message = "";
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Export %1 Entry(s)…", dialog.localEntries.length)
                enabled: dialog.eligible && dialog.localEntries.length > 0
                onClicked: saveFile.open()
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Review Import…")
                enabled: dialog.eligible
                onClicked: openFile.open()
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: !dialog.eligible
            text: KI18n.i18nc("@info", "Switch to a normal pane to import or export workflows.")
            wrapMode: Text.WordWrap
        }
        Controls.Label {
            Layout.fillWidth: true
            text: dialog.revision.length ? KI18n.i18nc("@info", "%1 incoming entry(s)", dialog.incoming.length)
                : KI18n.i18nc("@info", "%1 local entry(s). Choose a document to review imported values.", dialog.localEntries.length)
            wrapMode: Text.WordWrap
        }
        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            columns: dialog.width >= Kirigami.Units.gridUnit * 34 ? 2 : 1
            Controls.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                WorkspaceList {
                    listName: KI18n.i18nc("@region", "Workflow entries")
                    clip: true
                    model: dialog.revision.length ? dialog.incoming : dialog.localEntries
                    delegate: Controls.CheckDelegate {
                        id: row
                        Accessible.name: modelData.name
                        Accessible.description: !dialog.revision.length ? "" : modelData.status === "same" ? KI18n.i18nc("@info", "Already identical")
                            : modelData.status === "conflict" ? KI18n.i18nc("@info", "Name conflict") : KI18n.i18nc("@info", "New")
                        required property var modelData
                        width: ListView.view.width
                        checkable: !!dialog.revision.length && modelData.status !== "same"
                            && (modelData.status !== "conflict" || replaceCheck.checked)
                        checked: dialog.selectedNames.includes(modelData.name)
                        highlighted: dialog.detail?.name === modelData.name
                        Accessible.selected: highlighted
                        contentItem: ColumnLayout {
                            Controls.Label {
                                Layout.fillWidth: true
                                text: row.modelData.name
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                            }
                            Controls.Label {
                                visible: !!dialog.revision.length
                                Layout.fillWidth: true
                                text: row.modelData.status === "same" ? KI18n.i18nc("@info", "Already identical")
                                    : row.modelData.status === "conflict" ? KI18n.i18nc("@info", "Name conflict") : KI18n.i18nc("@info", "New")
                            }
                        }
                        onClicked: dialog.detail = modelData
                        onToggled: {
                            dialog.selectedNames = checked ? dialog.selectedNames.concat([modelData.name])
                                : dialog.selectedNames.filter(name => name !== modelData.name);
                        }
                    }
                }
            }
            Controls.ScrollView {
                visible: dialog.detail !== null
                Layout.preferredWidth: dialog.width >= Kirigami.Units.gridUnit * 34 ? dialog.width * 0.50 : -1
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                ColumnLayout {
                    width: parent.width
                    Controls.Label {
                        Layout.fillWidth: true
                        text: dialog.revision.length ? KI18n.i18nc("@label", "Incoming value") : KI18n.i18nc("@label", "Local value")
                    }
                    WorkspaceTextArea {
                        Layout.fillWidth: true
                        text: dialog.detail ? dialog.formatValue(dialog.revision.length ? dialog.detail.incoming : dialog.detail.value) : ""
                        readOnly: true
                        textFormat: TextEdit.PlainText
                        wrapMode: TextEdit.Wrap
                        selectByMouse: true
                        Accessible.name: dialog.revision.length ? KI18n.i18nc("@info:accessibility", "Incoming workflow value")
                                                                 : KI18n.i18nc("@info:accessibility", "Local workflow value")
                    }
                    Controls.Label {
                        visible: dialog.kind === "snippets"
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap
                        text: dialog.detail ? dialog.formatSnippetMetadata(
                            dialog.revision.length ? dialog.detail.incomingGroup : dialog.detail.group,
                            dialog.revision.length ? dialog.detail.incomingTags : dialog.detail.tags) : ""
                        Accessible.name: KI18n.i18nc("@info:accessibility", "Snippet group and tags")
                    }
                    Controls.Label {
                        visible: dialog.kind === "hosts"
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap
                        text: dialog.detail ? dialog.formatHostMetadata(
                            dialog.revision.length ? dialog.detail.incomingGroupPath : dialog.detail.groupPath,
                            dialog.revision.length ? dialog.detail.incomingTags : dialog.detail.tags,
                            dialog.revision.length ? dialog.detail.incomingConnectionSettings
                                : ({user: dialog.detail.connectionUser, userSource: dialog.detail.connectionUserSource,
                                    port: dialog.detail.connectionPort, portSource: dialog.detail.connectionPortSource,
                                    jumpHost: dialog.detail.connectionJumpHost, jumpHostSource: dialog.detail.connectionJumpHostSource,
                                    identityFile: dialog.detail.connectionIdentityFile,
                                    identityFileSource: dialog.detail.connectionIdentityFileSource,
                                    proxyType: dialog.detail.connectionProxyType, proxyHost: dialog.detail.connectionProxyHost,
                                    proxyPort: dialog.detail.connectionProxyPort, proxySource: dialog.detail.connectionProxySource})) : ""
                        Accessible.name: KI18n.i18nc("@info:accessibility", "SSH group, tags and resolved connection settings")
                    }
                    Controls.Label {
                        visible: dialog.detail?.status === "conflict"
                        Layout.fillWidth: true
                        text: KI18n.i18nc("@label", "Existing value (would be replaced)")
                    }
                    WorkspaceTextArea {
                        visible: dialog.detail?.status === "conflict"
                        Layout.fillWidth: true
                        text: dialog.formatValue(dialog.detail?.existing ?? "")
                        readOnly: true
                        textFormat: TextEdit.PlainText
                        wrapMode: TextEdit.Wrap
                        selectByMouse: true
                        Accessible.name: KI18n.i18nc("@info:accessibility", "Existing workflow value that would be replaced")
                    }
                    Controls.Label {
                        visible: dialog.kind === "snippets" && dialog.detail?.status === "conflict"
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap
                        text: dialog.detail ? dialog.formatSnippetMetadata(dialog.detail.existingGroup, dialog.detail.existingTags) : ""
                        Accessible.name: KI18n.i18nc("@info:accessibility", "Existing snippet group and tags")
                    }
                    Controls.Label {
                        visible: dialog.kind === "hosts" && dialog.detail?.status === "conflict"
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap
                        text: dialog.detail ? dialog.formatHostMetadata(dialog.detail.existingGroupPath, dialog.detail.existingTags,
                            dialog.detail.existingConnectionSettings) : ""
                        Accessible.name: KI18n.i18nc("@info:accessibility", "Existing SSH group, tags and resolved connection settings")
                    }
                }
            }
        }
        GridLayout {
            visible: !!dialog.revision.length
            Layout.fillWidth: true
            columns: dialog.width >= Kirigami.Units.gridUnit * 36 ? 3 : 1
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Select New Only")
                onClicked: dialog.selectedNames = dialog.incoming.filter(entry => entry.status === "new").map(entry => entry.name)
            }
            Controls.CheckBox {
                id: replaceCheck
                Layout.fillWidth: true
                text: KI18n.i18nc("@option:check", "Allow selected replacements")
                onToggled: {
                    if (!checked) dialog.selectedNames = dialog.selectedNames.filter(name => dialog.incoming.some(entry => entry.name === name && entry.status === "new"));
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Import %1 Selected", dialog.selectedNames.length)
                enabled: dialog.eligible && dialog.selectedNames.length > 0
                onClicked: {
                    const ok = dialog.sessionModel.importPortableWorkflow(dialog.kind, dialog.sourceFile, dialog.revision, dialog.selectedNames, replaceCheck.checked);
                    dialog.resetReview();
                    dialog.refreshLocal();
                    dialog.message = ok ? KI18n.i18nc("@info", "Selected entries imported. No commands or connections were started.")
                        : KI18n.i18nc("@info", "Import rejected. The document or local store may have changed. Review it again.");
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            visible: text.length > 0
            text: dialog.message
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
        }
    }
}
