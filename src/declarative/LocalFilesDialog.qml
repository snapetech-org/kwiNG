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
    objectName: "localFilesDialog"
    required property TabModel sessionModel
    property var directory: ({ok: false, path: "", parent: "", entries: [], truncated: false})
    property var selected: null
    property bool scanning: false
    property string restorePath: ""
    property bool keepCopy: false
    property var preview: null
    property bool editing: false
    property bool confirmingSave: false
    property string message: ""
    readonly property bool dirty: editing && preview !== null && fileEditor.text !== preview.text
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 47)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 34)
    title: KI18n.i18nc("@title:window", "Local Files")
    closePolicy: dirty ? Controls.Popup.NoAutoClose : Controls.Popup.CloseOnEscape

    function reviewClose(): void {
        if (!dirty || discardReview.visible || versions.visible) return;
        confirmingSave = false;
        discardReview.open();
    }
    Controls.Dialog {
        id: discardReview
        objectName: "localDiscardReview"
        parent: Controls.Overlay.overlay
        modal: true
        anchors.centerIn: parent
        closePolicy: Controls.Popup.CloseOnEscape
        title: KI18n.i18nc("@title:window", "Discard file changes?")
        width: Math.min(parent.width - 24, Kirigami.Units.gridUnit * 28)
        contentItem: ColumnLayout {
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Keep editing to save the file or copy the text. Discarding loses your changes.")
                wrapMode: Text.WordWrap
            }
            Controls.Label {
                Layout.fillWidth: true
                text: TextFormatting.escapeBidiControls(dialog.selected?.path ?? "")
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                Accessible.name: text
            }
        }
        footer: Controls.DialogButtonBox {
            Controls.Button {
                id: keepFile
                text: KI18n.i18nc("@action:button", "Keep Editing")
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.RejectRole
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Discard Edits")
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.DestructiveRole
                onClicked: discardReview.accept()
            }
        }
        onOpened: keepFile.forceActiveFocus()
        onRejected: fileEditor.forceActiveFocus()
        onAccepted: {
            dialog.editing = false;
            fileEditor.text = dialog.preview.text;
            fileList.forceActiveFocus(Qt.TabFocusReason);
            dialog.message = "";
        }
    }

    Controls.Dialog {
        id: versions
        objectName: "localVersionReview"
        parent: Controls.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: Math.min(parent.width - 24, Kirigami.Units.gridUnit * 48)
        height: Math.min(parent.height - 24, Kirigami.Units.gridUnit * 32)
        title: KI18n.i18nc("@title:window", "Compare File Versions")
        property var disk: null
        property bool reloadPending: false
        property string feedback: ""
        function inspect(): void {
            dialog.confirmingSave = false;
            disk = dialog.sessionModel.previewLocalFile(dialog.selected.path);
            sourceVersion.currentIndex = disk.ok ? 0 : 1;
            siblingName.text = (dialog.selected.name ?? "") + ".edited";
            open();
        }
        function reload(): void {
            if (!reloadPending) {
                reloadPending = true;
                feedback = KI18n.i18nc("@info", "Reloading replaces your draft with the file on disk. Confirm to discard your changes.");
                return;
            }
            const fresh = dialog.sessionModel.previewLocalFile(dialog.selected.path);
            reloadPending = false;
            if (!fresh.ok || fresh.revision !== disk.revision) {
                disk = fresh;
                feedback = KI18n.i18nc("@info", "The file changed again. Your draft is intact. Check the latest version.");
                return;
            }
            dialog.editing = false;
            dialog.preview = fresh;
            fileEditor.text = fresh.text;
            dialog.message = KI18n.i18nc("@info", "Reloaded the file from disk.");
            accept();
        }
        function saveCopy(): void {
            reloadPending = false;
            const result = dialog.sessionModel.saveLocalCopy(dialog.selected.path, siblingName.text,
                fileEditor.text, !!dialog.preview.crlf, !!dialog.preview.bom);
            if (!result.ok) {
                feedback = result.error;
                return;
            }
            dialog.editing = false;
            dialog.selected = {name: siblingName.text, path: result.path, previewable: true, directory: false};
            dialog.keepCopy = true;
            dialog.scan(dialog.directory.path, "", false, result.path);
            dialog.preview = Object.assign({}, dialog.preview, {text: fileEditor.text, revision: result.revision});
            dialog.message = KI18n.i18nc("@info", "Saved a separate copy. The original is unchanged.");
            accept();
        }
        onOpened: keepDraft.forceActiveFocus()
        onClosed: {
            feedback = "";
            reloadPending = false;
            disk = null;
            siblingName.clear();
            if (dialog.editing) fileEditor.forceActiveFocus();
            else fileList.forceActiveFocus();
        }
        contentItem: ColumnLayout {
            Controls.Label {
                Layout.fillWidth: true
                elide: Text.ElideMiddle
                textFormat: Text.PlainText
                text: TextFormatting.escapeBidiControls(dialog.selected?.path ?? "")
            }
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
                text: !versions.disk?.ok ? (versions.disk?.error ?? "")
                    : versions.disk.revision === dialog.preview?.revision
                    ? KI18n.i18nc("@info", "The file on disk still matches the original.")
                    : KI18n.i18nc("@info", "The file on disk changed since you started editing.")
            }
            GridLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                columns: width >= Kirigami.Units.gridUnit * 34 ? 2 : 1
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Controls.ComboBox {
                        id: sourceVersion
                        model: [KI18n.i18nc("@item", "On disk"), KI18n.i18nc("@item", "Original")]
                        Accessible.name: KI18n.i18nc("@info:accessibility", "Version to compare")
                        onActivated: versions.reloadPending = false
                    }
                    Controls.ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        contentWidth: availableWidth
                        WorkspaceTextArea {
                            objectName: "comparisonSource"
                            readOnly: true
                            textFormat: TextEdit.PlainText
                            wrapMode: TextEdit.WrapAnywhere
                            font.family: "monospace"
                            Accessible.name: sourceVersion.currentText
                            text: sourceVersion.currentIndex === 0 ? (versions.disk?.text ?? "") : (dialog.preview?.text ?? "")
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Controls.Label {
                        Layout.preferredHeight: sourceVersion.implicitHeight
                        verticalAlignment: Text.AlignVCenter
                        text: KI18n.i18nc("@title", "Your draft")
                    }
                    Controls.ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        contentWidth: availableWidth
                        WorkspaceTextArea {
                            objectName: "comparisonDraft"
                            readOnly: true
                            textFormat: TextEdit.PlainText
                            wrapMode: TextEdit.WrapAnywhere
                            font.family: "monospace"
                            Accessible.name: KI18n.i18nc("@info:accessibility", "Your draft")
                            text: versions.visible ? fileEditor.text : ""
                        }
                    }
                }
            }
            RowLayout {
                Controls.TextField {
                    id: siblingName
                    objectName: "localCopyName"
                    Layout.fillWidth: true
                    maximumLength: 255
                    placeholderText: KI18n.i18nc("@info:placeholder", "New filename in this folder")
                    Accessible.name: placeholderText
                    onTextEdited: { versions.reloadPending = false; versions.feedback = ""; }
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Save a Copy")
                    enabled: siblingName.text.trim().length > 0
                    onClicked: versions.saveCopy()
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                text: versions.feedback
                visible: text.length > 0
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                Accessible.role: Accessible.StatusBar
                onTextChanged: if (visible && text.length) Accessible.announce(text, Accessible.Polite)
            }
            RowLayout {
                Controls.Button {
                    id: keepDraft
                    text: KI18n.i18nc("@action:button", "Keep Editing")
                    onClicked: versions.reject()
                }
                Controls.Button {
                    enabled: !!versions.disk?.ok && sourceVersion.currentIndex === 0
                    text: versions.reloadPending ? KI18n.i18nc("@action:button", "Confirm Reload") : KI18n.i18nc("@action:button", "Reload from Disk")
                    onClicked: versions.reload()
                }
            }
        }
    }

    function resetSelection(): void {
        editing = false;
        confirmingSave = false;
        selected = null;
        preview = null;
        fileEditor.clear();
    }
    function scan(path: string, cursor: string, previous: bool, restore: string): void {
        if (dirty) return;
        filterTimer.stop();
        if (!keepCopy) resetSelection();
        restorePath = restore;
        scanning = true;
        sessionModel.scanLocalFiles(path, hiddenFiles.checked, searchField.text, cursor, previous);
    }
    function navigate(path: string): void {
        if (dirty) return;
        if (path !== directory.path) {
            pager.remember();
            searchField.clear();
        }
        scan(path, "", false, "");
    }
    Connections {
        target: dialog.sessionModel
        function onLocalFilesReady(page: var): void {
            dialog.scanning = false;
            if (page.ok) {
                dialog.directory = page;
                pathField.text = page.path;
                const row = page.entries.findIndex(entry => entry.path === dialog.restorePath);
                if (row >= 0) dialog.selected = page.entries[row];
                fileList.currentIndex = Math.max(0, row);
                fileList.positionViewAtIndex(fileList.currentIndex, ListView.Contain);
                if (!dialog.keepCopy) dialog.message = "";
            } else dialog.message = page.error;
            dialog.keepCopy = false;
        }
    }
    Timer {
        id: filterTimer
        interval: 210
        onTriggered: if (dialog.directory.ok) dialog.scan(dialog.directory.path, "", false, "");
    }
    function choose(record: var): void {
        if (dirty) return;
        resetSelection();
        selected = record;
        message = "";
    }
    function openSelected(): void {
        if (!selected || dirty) return;
        if (selected.directory) {
            navigate(selected.path);
        } else if (selected.previewable) {
            const result = sessionModel.previewLocalFile(selected.path);
            if (result.ok) {
                editing = false;
                preview = result;
                fileEditor.text = result.text;
                message = "";
            } else {
                message = result.error;
            }
        }
    }
    onAboutToShow: {
        resetSelection();
        message = "";
        navigate(sessionModel.localBrowserStart());
    }
    onClosed: {
        filterTimer.stop();
        sessionModel.cancelLocalScan();
        scanning = false;
        keepCopy = false;
        restorePath = "";
        pager.clear();
        resetSelection();
        directory = ({ok: false, path: "", parent: "", entries: [], truncated: false});
        pathField.clear();
        searchField.clear();
        message = "";
    }

    contentItem: ColumnLayout {
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Browse files on this machine, not the remote SSH host or container. Preview regular UTF-8 files up to 128 KiB. Editing is explicit and checks for external changes.")
        }
        GridLayout {
            Layout.fillWidth: true
            columns: dialog.width >= Kirigami.Units.gridUnit * 34 ? 4 : 2
            Controls.Button {
                icon.name: "go-up"
                text: KI18n.i18nc("@action:button", "Up")
                enabled: !dialog.dirty && dialog.directory.ok && dialog.directory.path !== dialog.directory.parent
                onClicked: dialog.navigate(dialog.directory.parent)
            }
            Controls.TextField {
                id: pathField
                Layout.fillWidth: true
                enabled: !dialog.dirty
                placeholderText: KI18n.i18nc("@info:placeholder", "Absolute local path")
                Accessible.name: placeholderText
                onAccepted: dialog.navigate(text)
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Go")
                enabled: !dialog.dirty && pathField.text.length > 0
                onClicked: dialog.navigate(pathField.text)
            }
            Controls.Button {
                icon.name: "view-refresh"
                text: KI18n.i18nc("@action:button", "Refresh")
                enabled: !dialog.dirty && dialog.directory.ok
                onClicked: dialog.navigate(dialog.directory.path)
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: searchField
                onTextEdited: {
                    if (dialog.dirty) return;
                    dialog.sessionModel.cancelLocalScan();
                    dialog.scanning = false;
                    dialog.keepCopy = false;
                    dialog.resetSelection();
                    filterTimer.restart();
                }
                onAccepted: if (dialog.directory.ok) dialog.scan(dialog.directory.path, "", false, "")
                enabled: !dialog.dirty && dialog.directory.ok
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "Filter entire folder")
                Accessible.name: placeholderText
            }
            Controls.CheckBox {
                id: hiddenFiles
                text: KI18n.i18nc("@option:check", "Hidden files")
                enabled: !dialog.dirty
                onToggled: if (dialog.directory.ok) dialog.navigate(dialog.directory.path)
            }
        }
        DirectoryPager {
            id: pager
            Layout.fillWidth: true
            enabled: !dialog.dirty
            busy: dialog.scanning
            page: dialog.directory
            location: ({path: page.path, cursor: page.cursor ?? "", previous: !!page.previous,
                        filter: searchField.text, hidden: hiddenFiles.checked, selected: dialog.selected?.path ?? ""})
            onCancel: {
                dialog.sessionModel.cancelLocalScan();
                dialog.scanning = false;
                dialog.keepCopy = false;
                searchField.text = page.filter ?? "";
                hiddenFiles.checked = !!page.hidden;
            }
            onMove: (cursor, previous) => dialog.scan(page.path, cursor, previous, "")
            onRestore: state => {
                hiddenFiles.checked = state.hidden;
                searchField.text = state.filter;
                dialog.scan(state.path, state.cursor, state.previous, state.selected);
            }
        }
        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            columns: dialog.width >= Kirigami.Units.gridUnit * 35 ? 2 : 1
            Controls.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                WorkspaceList {
                    listName: KI18n.i18nc("@region", "Local files")
                    id: fileList
                    clip: true
                    model: dialog.scanning || filterTimer.running ? [] : dialog.directory.entries
                    delegate: Controls.ItemDelegate {
                        id: item
                        Accessible.name: TextFormatting.escapeBidiControls(modelData.name)
                        Accessible.description: modelData.link ? KI18n.i18nc("@info", "Symbolic link")
                            : modelData.directory ? KI18n.i18nc("@info", "Folder")
                            : KI18n.i18nc("@info", "%1 bytes", modelData.size)
                        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) { dialog.choose(modelData); dialog.openSelected(); } }
                        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) { dialog.choose(modelData); dialog.openSelected(); } }
                        required property var modelData
                        width: ListView.view.width
                        enabled: !dialog.dirty
                        highlighted: dialog.selected?.path === modelData.path
                        Accessible.selected: highlighted
                        icon.name: modelData.directory ? "folder" : modelData.link ? "emblem-symbolic-link" : "text-x-generic"
                        contentItem: RowLayout {
                            Kirigami.Icon {
                                source: item.icon.name
                                implicitWidth: Kirigami.Units.iconSizes.smallMedium
                                implicitHeight: implicitWidth
                            }
                            Controls.Label {
                                Layout.fillWidth: true
                                text: TextFormatting.escapeBidiControls(item.modelData.name)
                                textFormat: Text.PlainText
                                elide: Text.ElideMiddle
                            }
                            Controls.Label {
                                text: item.modelData.link ? KI18n.i18nc("@info", "Link") : item.modelData.directory ? "" : KI18n.i18nc("@info", "%1 B", item.modelData.size)
                                textFormat: Text.PlainText
                            }
                        }
                        onClicked: dialog.choose(modelData)
                        onDoubleClicked: {
                            dialog.choose(modelData);
                            dialog.openSelected();
                        }
                    }
                }
            }
            Controls.ScrollView {
                visible: dialog.preview !== null
                Layout.preferredWidth: dialog.width >= Kirigami.Units.gridUnit * 35 ? dialog.width * 0.49 : -1
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                WorkspaceTextArea {
                    id: fileEditor
                    objectName: "localFileEditor"
                    Keys.onEscapePressed: event => {
                        event.accepted = dialog.dirty;
                        if (event.accepted) dialog.reviewClose();
                    }
                    readOnly: !dialog.editing
                    textFormat: TextEdit.PlainText
                    selectByMouse: true
                    font.family: "monospace"
                    wrapMode: TextEdit.Wrap
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Local text file contents")
                    onTextChanged: dialog.confirmingSave = false
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            visible: !!dialog.selected
            text: dialog.selected ? TextFormatting.escapeBidiControls(dialog.selected.path) : ""
        }
        GridLayout {
            Layout.fillWidth: true
            columns: dialog.width >= Kirigami.Units.gridUnit * 40 ? 5 : 2
            Controls.Button {
                text: dialog.editing ? KI18n.i18nc("@action:button", "Compare / Save a Copy…")
                    : dialog.selected?.directory ? KI18n.i18nc("@action:button", "Open Folder") : KI18n.i18nc("@action:button", "Preview")
                enabled: !!dialog.selected && (dialog.selected.directory || dialog.selected.previewable)
                onClicked: {
                    if (dialog.editing) versions.inspect();
                    else dialog.openSelected();
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Copy Path")
                enabled: !!dialog.selected
                onClicked: dialog.message = dialog.sessionModel.copyDraft(dialog.selected.path)
                    ? KI18n.i18nc("@info", "Path copied.") : KI18n.i18nc("@info", "Could not copy this path.")
            }
            Controls.Button {
                text: dialog.editing ? KI18n.i18nc("@action:button", "Copy Draft") : KI18n.i18nc("@action:button", "Edit")
                enabled: !!dialog.preview && dialog.preview.editable
                onClicked: {
                    if (dialog.editing) {
                        fileEditor.selectAll();
                        fileEditor.copy();
                        fileEditor.deselect();
                        fileEditor.forceActiveFocus();
                        return;
                    }
                    dialog.editing = true;
                    fileEditor.forceActiveFocus();
                }
            }
            Controls.Button {
                text: dialog.confirmingSave ? KI18n.i18nc("@action:button", "Confirm Replace") : KI18n.i18nc("@action:button", "Save Changes")
                enabled: dialog.dirty
                onClicked: {
                    if (!dialog.confirmingSave) {
                        dialog.confirmingSave = true;
                        dialog.message = KI18n.i18nc("@info", "Confirm to replace the reviewed file, only if its contents have not changed.");
                        return;
                    }
                    const result = dialog.sessionModel.saveLocalFile(dialog.selected.path, dialog.preview.revision, fileEditor.text);
                    dialog.confirmingSave = false;
                    if (result.ok) {
                        dialog.editing = false;
                        dialog.preview = Object.assign({}, dialog.preview, {text: fileEditor.text, revision: result.revision});
                        dialog.message = KI18n.i18nc("@info", "File replaced successfully.");
                    } else {
                        dialog.message = result.error;
                        if (result.conflict) versions.inspect();
                    }
                }
            }
            Controls.Button {
                visible: dialog.editing
                text: KI18n.i18nc("@action:button", "Discard Edits")
                onClicked: {
                    if (dialog.dirty) dialog.reviewClose();
                    else dialog.editing = false;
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
    footer: Controls.DialogButtonBox {
        Controls.Button {
            text: KI18n.i18nc("@action:button", "Close")
            enabled: !dialog.dirty
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.RejectRole
        }
        Controls.Button {
            text: KI18n.i18nc("@action:button", "New Local Shell Here")
            enabled: !dialog.dirty && dialog.directory.ok
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            onClicked: {
                if (dialog.sessionModel.openLocalShell(dialog.selected?.directory ? dialog.selected.path : dialog.directory.path)) dialog.close();
                else dialog.message = KI18n.i18nc("@info", "Could not open a local shell in that directory.");
            }
        }
    }
}
