// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Controls.Dialog {
    id: dialog
    objectName: "workgroupsDialog"
    required property TabModel sessionModel
    required property PresetCatalog terminalPresets
    property var recipeRows: []
    property string selectedName: ""
    property string selectedRevision: ""
    property string statusText: ""
    property bool autoReviewWhenIdle: false
    property bool autoSendClippingsWhenIdle: false
    property var mainToolbarItems: ["peer-switcher", "git-navigator", "clippings"]
    property var mainToolbarShortcuts: ({})
    property string mainFileCommand: ""
    property string mainUsageCommand: ""
    property int mainUsageInterval: 60
    property int reviewPeerCount: 0

    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - 32, Kirigami.Units.gridUnit * 58)
    height: Math.min(parent.height - 32, Kirigami.Units.gridUnit * 38)
    title: KI18n.i18nc("@title:window", "Terminal Workgroups")
    standardButtons: Controls.Dialog.Close

    function refreshRecipes(): void {
        recipeRows = sessionModel.workgroupRecipes()
    }

    function beginNew(): void {
        selectedName = ""
        selectedRevision = ""
        nameField.text = ""
        statusText = ""
        autoReviewWhenIdle = false
        autoSendClippingsWhenIdle = false
        mainToolbarItems = ["peer-switcher", "git-navigator", "clippings"]
        mainToolbarShortcuts = ({})
        mainFileCommand = ""
        mainUsageCommand = ""
        mainUsageInterval = 60
        reviewPeerCount = 0
        sessions.clear()
    }

    function defaultToolbarItems(kind: string, mode: string): var {
        const items = ["git-navigator", "clippings"]
        if (kind === "peer") items.unshift("peer-switcher")
        if (mode === "code-review") items.push("review-prompt")
        return items
    }

    function updateReviewPeerCount(): void {
        let count = 0
        for (let index = 0; index < sessions.count; ++index)
            if (sessions.get(index).mode === "code-review") ++count
        reviewPeerCount = count
        if (count !== 1) {
            autoReviewWhenIdle = false
            autoSendClippingsWhenIdle = false
        }
    }

    function loadRecipe(recipe: var): void {
        selectedName = recipe.name
        selectedRevision = recipe.revision
        nameField.text = recipe.name
        statusText = ""
        autoReviewWhenIdle = recipe.autoReviewWhenIdle ?? false
        autoSendClippingsWhenIdle = recipe.autoSendClippingsWhenIdle ?? false
        mainToolbarItems = recipe.mainToolbarItems ?? ["peer-switcher", "git-navigator", "clippings"]
        mainToolbarShortcuts = recipe.mainToolbarShortcuts ?? ({})
        mainFileCommand = recipe.mainFileCommand ?? ""
        mainUsageCommand = recipe.mainUsageCommand ?? ""
        mainUsageInterval = recipe.mainUsageInterval ?? 60
        reviewPeerCount = 0
        sessions.clear()
        for (const item of recipe.sessions) {
            sessions.append({
                kind: item.kind,
                sessionId: item.id,
                name: item.name,
                command: item.command,
                fileCommand: item.fileCommand ?? "",
                presetName: item.presetName ?? "",
                shortcut: item.shortcut ?? "",
                mode: item.mode ?? "regular",
                toolbarItems: item.toolbarItems ?? dialog.defaultToolbarItems(item.kind, item.mode ?? "regular"),
                toolbarShortcuts: item.toolbarShortcuts ?? ({}),
                usageCommand: item.usageCommand ?? "",
                usageInterval: item.usageInterval ?? 60,
                parentId: item.parentId ?? "main",
                side: item.side ?? "right",
                ratio: item.ratio ?? 0.5
            })
        }
        updateReviewPeerCount()
    }

    function addSession(kind: string): void {
        const id = "session-" + Date.now().toString(36) + "-" + Math.random().toString(36).slice(2, 9)
        const index = sessions.count + 1
        sessions.append({
            kind: kind,
            sessionId: id,
            name: kind === "peer" ? KI18n.i18nc("@item:inlistbox", "Peer %1", index)
                : kind === "split" ? KI18n.i18nc("@item:inlistbox", "Split %1", index)
                : KI18n.i18nc("@item:inlistbox", "Tab %1", index),
            command: "",
            fileCommand: "",
            presetName: "",
            shortcut: "",
            mode: "regular",
            toolbarItems: defaultToolbarItems(kind, "regular"),
            toolbarShortcuts: ({}),
            usageCommand: "",
            usageInterval: 60,
            parentId: "main",
            side: "right",
            ratio: 0.5
        })
    }

    function parentChoices(beforeIndex: int): var {
        const choices = [{ id: "main", label: KI18n.i18nc("@item:inlistbox", "Main session") }]
        for (let index = 0; index < beforeIndex; ++index) {
            const item = sessions.get(index)
            if (item.kind === "split" || item.kind === "tab")
                choices.push({ id: item.sessionId, label: item.name })
        }
        return choices
    }

    function presetChoices(): var {
        const choices = [{ name: "", label: KI18n.i18nc("@item:inlistbox", "Main session preset") }]
        for (const preset of terminalPresets.entries)
            choices.push({ name: preset.name, label: preset.label })
        return choices
    }

    function modeChoices(): var {
        return [
            { value: "regular", label: KI18n.i18nc("@item:inlistbox", "Regular — start immediately") },
            { value: "diff", label: KI18n.i18nc("@item:inlistbox", "Diff — wait for repository changes") },
            { value: "code-review", label: KI18n.i18nc("@item:inlistbox", "Code Review — ask for a review prompt") }
        ]
    }

    function selectedNeedsReviewPrompt(): bool {
        for (const recipe of recipeRows) {
            if (recipe.name === selectedName)
                return recipe.sessions.some(item => item.mode === "code-review")
        }
        return false
    }

    function saveRecipe(): void {
        if (nameField.text.trim().length === 0 || sessions.count === 0) {
            statusText = KI18n.i18nc("@info", "Give the Workgroup a name and add at least one companion session.")
            return
        }
        if (selectedName.length > 0 && nameField.text !== selectedName) {
            statusText = KI18n.i18nc("@info", "Use New to save a Workgroup under a different name.")
            return
        }
        if ((autoReviewWhenIdle || autoSendClippingsWhenIdle) && reviewPeerCount !== 1) {
            statusText = KI18n.i18nc("@info", "Automatic review and clipping delivery need exactly one Code Review companion.")
            return
        }
        const entries = []
        for (let index = 0; index < sessions.count; ++index) {
            const item = sessions.get(index)
            if (!presetChoices().some(preset => preset.name === item.presetName)) {
                statusText = KI18n.i18nc("@info", "A selected terminal preset is no longer available. Choose an available preset before saving.")
                return
            }
            if (item.mode === "diff" && item.command.trim().length === 0) {
                statusText = KI18n.i18nc("@info", "Diff mode needs a command to run after the repository changes.")
                return
            }
            if (item.mode === "code-review" && item.command.trim().length === 0) {
                statusText = KI18n.i18nc("@info", "Code Review mode needs a command to run after you enter a review prompt.")
                return
            }
            const entry = { kind: item.kind, id: item.sessionId, name: item.name, command: item.command, presetName: item.presetName }
            entry.toolbarItems = item.toolbarItems
            if (Object.keys(item.toolbarShortcuts).length > 0) entry.toolbarShortcuts = item.toolbarShortcuts
            if (item.toolbarItems.includes("ai-usage")) {
                if (item.usageCommand.trim().length > 0) entry.usageCommand = item.usageCommand.trim()
                entry.usageInterval = item.usageInterval
            }
            if (item.fileCommand.trim().length > 0) entry.fileCommand = item.fileCommand
            if (item.kind === "peer" && item.shortcut.length > 0) entry.shortcut = item.shortcut
            if (item.mode !== "regular") entry.mode = item.mode
            if (item.kind === "split") {
                entry.parentId = item.parentId
                entry.side = item.side
                entry.ratio = item.ratio
            }
            entries.push(entry)
        }
        if (!sessionModel.saveWorkgroupRecipe(nameField.text.trim(), entries, selectedRevision,
                                               autoReviewWhenIdle, autoSendClippingsWhenIdle,
                                               mainToolbarItems, true, mainToolbarShortcuts, mainFileCommand,
                                               mainUsageCommand.trim(), mainUsageInterval)) {
            statusText = KI18n.i18nc("@info", "The definition is invalid or changed elsewhere. Review toolbar items and shortcuts, file commands, peer shortcuts, session names, parent sessions, and split settings.")
            refreshRecipes()
            return
        }
        selectedName = nameField.text.trim()
        refreshRecipes()
        for (const recipe of recipeRows) {
            if (recipe.name === selectedName) selectedRevision = recipe.revision
        }
        statusText = KI18n.i18nc("@info", "Workgroup saved.")
    }

    function removeRecipe(): void {
        if (selectedName.length === 0) return
        if (!sessionModel.removeWorkgroupRecipe(selectedName, selectedRevision)) {
            statusText = KI18n.i18nc("@info", "The Workgroup changed elsewhere. Refresh the list before removing it.")
            refreshRecipes()
            return
        }
        refreshRecipes()
        beginNew()
    }

    onAboutToShow: {
        refreshRecipes()
        if (sessionModel.activeWorkgroup(sessionModel.currentSession).length > 0)
            statusText = KI18n.i18nc("@info", "A Workgroup is active. Exit it before entering another definition.")
    }
    Connections {
        target: dialog.sessionModel
        function onWorkgroupsChanged(): void { dialog.refreshRecipes() }
        function onWorkgroupChanged(): void {
            if (!dialog.visible) return
            if (dialog.sessionModel.activeWorkgroup(dialog.sessionModel.currentSession).length > 0)
                dialog.accept()
            else
                dialog.statusText = ""
        }
    }

    ListModel { id: sessions }

    contentItem: RowLayout {
        spacing: Kirigami.Units.largeSpacing

        ColumnLayout {
            Layout.preferredWidth: Kirigami.Units.gridUnit * 14
            Layout.fillHeight: true
            Controls.Label { text: KI18n.i18nc("@title:group", "Saved Workgroups"); font.bold: true }
            WorkspaceList {
                id: recipeList
                listName: KI18n.i18nc("@region", "Saved Workgroups")
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: dialog.recipeRows
                delegate: Controls.ItemDelegate {
                    required property var modelData
                    width: ListView.view.width
                    text: modelData.name
                    onClicked: dialog.loadRecipe(modelData)
                }
            }
            RowLayout {
                Controls.Button { text: KI18n.i18nc("@action:button", "New"); onClicked: dialog.beginNew() }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Remove")
                    enabled: dialog.selectedName.length > 0
                    onClicked: dialog.removeRecipe()
                }
            }
        }

        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            ColumnLayout {
                width: parent.width
                spacing: Kirigami.Units.smallSpacing
                Controls.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: KI18n.i18nc("@info", "A Workgroup keeps the current terminal as its main session. Peers switch in one pane; splits and tabs start companion sessions in the main session’s directory.")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: KI18n.i18nc("@info", "Regular commands start on entry. Diff commands wait for Git changes. Code Review peers ask for a prompt and show the exact command before starting.")
                }
                Controls.Label { text: KI18n.i18nc("@label", "Workgroup name") }
                Controls.TextField {
                    id: nameField
                    objectName: "workgroupName"
                    Layout.fillWidth: true
                    maximumLength: 100
                    Accessible.name: KI18n.i18nc("@label", "Workgroup name")
                }
                RowLayout {
                    Controls.Label { text: KI18n.i18nc("@title:group", "Companion sessions"); font.bold: true }
                    Item { Layout.fillWidth: true }
                    Controls.Button { text: KI18n.i18nc("@action:button", "Add peer"); onClicked: dialog.addSession("peer") }
                    Controls.Button { text: KI18n.i18nc("@action:button", "Add split"); onClicked: dialog.addSession("split") }
                    Controls.Button { text: KI18n.i18nc("@action:button", "Add tab"); onClicked: dialog.addSession("tab") }
                }
                ListView {
                    id: sessionList
                    objectName: "workgroupSessions"
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(contentHeight, Kirigami.Units.gridUnit * 17)
                    clip: true
                    model: sessions
                    delegate: Controls.Frame {
                        id: sessionFrame
                        required property int index
                        required property string kind
                        required property string sessionId
                        required property string name
                        required property string command
                        required property string fileCommand
                        required property string presetName
                        required property string shortcut
                        required property string mode
                        required property var toolbarItems
                        required property var toolbarShortcuts
                        required property string usageCommand
                        required property int usageInterval
                        required property string parentId
                        required property string side
                        required property real ratio
                        width: ListView.view.width
                        ColumnLayout {
                            anchors.fill: parent
                            RowLayout {
                                Controls.ComboBox {
                                    model: ["peer", "split", "tab"]
                                    currentIndex: model.indexOf(sessionFrame.kind)
                                    Accessible.name: KI18n.i18nc("@label", "Session layout type")
                                    onActivated: sessions.setProperty(sessionFrame.index, "kind", currentValue)
                                }
                                Controls.TextField {
                                    Layout.fillWidth: true
                                    text: sessionFrame.name
                                    placeholderText: KI18n.i18nc("@label", "Session name")
                                    onEditingFinished: sessions.setProperty(sessionFrame.index, "name", text)
                                }
                                Controls.ToolButton {
                                    text: KI18n.i18nc("@action:button", "Remove")
                                    Accessible.name: KI18n.i18nc("@action:button", "Remove companion session")
                                    onClicked: {
                                        sessions.remove(sessionFrame.index)
                                        dialog.updateReviewPeerCount()
                                    }
                                }
                            }
                            Controls.TextField {
                                Layout.fillWidth: true
                                text: sessionFrame.command
                                placeholderText: sessionFrame.mode === "diff"
                                    ? KI18n.i18nc("@label", "Command to run after repository changes")
                                    : sessionFrame.mode === "code-review"
                                        ? KI18n.i18nc("@label", "Available: \\(codeReviewPrompt), \\(codeReviewModelFlag), \\(codeReviewSystemPromptFile), \\(codeReviewSettingsFile)")
                                        : KI18n.i18nc("@label", "Command (leave blank for the preset shell)")
                                onEditingFinished: sessions.setProperty(sessionFrame.index, "command", text)
                            }
                            Controls.TextField {
                                visible: sessionFrame.toolbarItems.includes("git-navigator")
                                Layout.fillWidth: true
                                text: sessionFrame.fileCommand
                                maximumLength: 1024
                                placeholderText: KI18n.i18nc("@label", "Per-file command (use \\(file) and optionally \\(gitBase))")
                                Accessible.name: KI18n.i18nc("@label", "Changed-file command")
                                onEditingFinished: sessions.setProperty(sessionFrame.index, "fileCommand", text.trim())
                            }
                            Controls.ComboBox {
                                Layout.fillWidth: true
                                model: dialog.presetChoices()
                                textRole: "label"
                                valueRole: "name"
                                currentIndex: Math.max(0, indexOfValue(sessionFrame.presetName))
                                Accessible.name: KI18n.i18nc("@label", "Terminal preset for this companion")
                                onActivated: sessions.setProperty(sessionFrame.index, "presetName", currentValue)
                            }
                            Controls.ComboBox {
                                Layout.fillWidth: true
                                model: dialog.modeChoices()
                                textRole: "label"
                                valueRole: "value"
                                currentIndex: Math.max(0, indexOfValue(sessionFrame.mode))
                                Accessible.name: KI18n.i18nc("@label", "Workgroup session mode")
                                onActivated: {
                                    sessions.setProperty(sessionFrame.index, "mode", currentValue)
                                    if (currentValue === "code-review" && !sessionFrame.toolbarItems.includes("review-prompt")) {
                                        const nextItems = sessionFrame.toolbarItems.slice()
                                        nextItems.push("review-prompt")
                                        sessions.setProperty(sessionFrame.index, "toolbarItems", nextItems)
                                    }
                                    dialog.updateReviewPeerCount()
                                }
                            }
                            Controls.Label { text: KI18n.i18nc("@label", "Session toolbar items") }
                            WorkgroupToolbarItemsEditor {
                                Layout.fillWidth: true
                                itemIds: sessionFrame.toolbarItems
                                onEdited: nextItemIds => {
                                    sessions.setProperty(sessionFrame.index, "toolbarItems", nextItemIds)
                                    if (!nextItemIds.includes("git-navigator"))
                                        sessions.setProperty(sessionFrame.index, "fileCommand", "")
                                }
                                shortcutMap: sessionFrame.toolbarShortcuts
                                onShortcutsEdited: nextShortcuts => sessions.setProperty(sessionFrame.index, "toolbarShortcuts", nextShortcuts)
                                usageCommand: sessionFrame.usageCommand
                                usageInterval: sessionFrame.usageInterval
                                onUsageSettingsEdited: (command, interval) => {
                                    sessions.setProperty(sessionFrame.index, "usageCommand", command)
                                    sessions.setProperty(sessionFrame.index, "usageInterval", interval)
                                }
                            }
                            Controls.TextField {
                                visible: sessionFrame.kind === "peer"
                                Layout.fillWidth: true
                                text: sessionFrame.shortcut
                                maximumLength: 64
                                placeholderText: KI18n.i18nc("@label", "Peer shortcut (optional, for example Ctrl+Alt+R)")
                                Accessible.name: KI18n.i18nc("@label", "Optional shortcut for this peer")
                                onEditingFinished: sessions.setProperty(sessionFrame.index, "shortcut", text.trim())
                            }
                            RowLayout {
                                visible: sessionFrame.kind === "split"
                                Controls.Label { text: KI18n.i18nc("@label", "Parent") }
                                Controls.ComboBox {
                                    model: dialog.parentChoices(sessionFrame.index)
                                    textRole: "label"
                                    valueRole: "id"
                                    currentIndex: Math.max(0, indexOfValue(sessionFrame.parentId))
                                    Accessible.name: KI18n.i18nc("@label", "Split parent")
                                    onActivated: sessions.setProperty(sessionFrame.index, "parentId", currentValue)
                                }
                                Controls.ComboBox {
                                    model: ["left", "right", "top", "bottom"]
                                    currentIndex: model.indexOf(sessionFrame.side)
                                    Accessible.name: KI18n.i18nc("@label", "Split side")
                                    onActivated: sessions.setProperty(sessionFrame.index, "side", currentValue)
                                }
                                Controls.SpinBox {
                                    from: 10
                                    to: 90
                                    value: Math.round(sessionFrame.ratio * 100)
                                    textFromValue: function(value, locale) { return value + "%" }
                                    valueFromText: function(text, locale) { return Number(text.replace("%", "")) }
                                    Accessible.name: KI18n.i18nc("@label", "Split size")
                                    onValueModified: sessions.setProperty(sessionFrame.index, "ratio", value / 100)
                                }
                            }
                        }
                    }
                }
                Controls.Label { text: KI18n.i18nc("@title:group", "Main session toolbar"); font.bold: true }
                WorkgroupToolbarItemsEditor {
                    objectName: "workgroupMainToolbarItems"
                    Layout.fillWidth: true
                    itemIds: dialog.mainToolbarItems
                    onEdited: nextItemIds => {
                        dialog.mainToolbarItems = nextItemIds
                        if (!nextItemIds.includes("git-navigator")) dialog.mainFileCommand = ""
                    }
                    shortcutMap: dialog.mainToolbarShortcuts
                    onShortcutsEdited: nextShortcuts => dialog.mainToolbarShortcuts = nextShortcuts
                    usageCommand: dialog.mainUsageCommand
                    usageInterval: dialog.mainUsageInterval
                    onUsageSettingsEdited: (command, interval) => {
                        dialog.mainUsageCommand = command
                        dialog.mainUsageInterval = interval
                    }
                }
                Controls.TextField {
                    objectName: "workgroupMainFileCommand"
                    visible: dialog.mainToolbarItems.includes("git-navigator")
                    Layout.fillWidth: true
                    text: dialog.mainFileCommand
                    maximumLength: 1024
                    placeholderText: KI18n.i18nc("@label", "Main-session file command (use \\(file) and optionally \\(gitBase))")
                    Accessible.name: KI18n.i18nc("@label", "Main-session changed-file command")
                    onEditingFinished: dialog.mainFileCommand = text.trim()
                }
                Controls.CheckBox {
                    objectName: "workgroupAutoReviewWhenIdle"
                    text: KI18n.i18nc("@label", "Automatically request a review when the main session becomes idle")
                    checked: dialog.autoReviewWhenIdle
                    enabled: dialog.reviewPeerCount === 1
                    onToggled: dialog.autoReviewWhenIdle = checked
                }
                Controls.CheckBox {
                    objectName: "workgroupAutoSendClippingsWhenIdle"
                    text: KI18n.i18nc("@label", "Automatically send review clippings to the main session when review becomes idle")
                    checked: dialog.autoSendClippingsWhenIdle
                    enabled: dialog.reviewPeerCount === 1
                    onToggled: dialog.autoSendClippingsWhenIdle = checked
                }
                Controls.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: KI18n.i18nc("@info", "Automatic review uses the most recently saved prompt or a built-in request. Automatic idle actions currently apply to local sessions; SSH sessions use manual review prompting and container main sessions are not supported yet.")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: dialog.statusText.length > 0
                    text: dialog.statusText
                    wrapMode: Text.WordWrap
                    textFormat: Text.PlainText
                    Accessible.role: Accessible.StatusBar
                    Accessible.name: text
                }
                RowLayout {
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Save Workgroup")
                        icon.name: "document-save"
                        onClicked: dialog.saveRecipe()
                    }
                    Item { Layout.fillWidth: true }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Enter Workgroup")
                        icon.name: "go-next"
                        enabled: dialog.selectedName.length > 0 && dialog.sessionModel.currentSession
                            && dialog.sessionModel.activeWorkgroup(dialog.sessionModel.currentSession).length === 0
                        onClicked: {
                            if (dialog.selectedNeedsReviewPrompt()) {
                                if (dialog.sessionModel.enterWorkgroup(dialog.sessionModel.currentSession, dialog.selectedName))
                                    dialog.accept()
                            } else if (dialog.sessionModel.enterWorkgroup(dialog.sessionModel.currentSession, dialog.selectedName)) {
                                dialog.accept()
                            } else {
                                dialog.statusText = KI18n.i18nc("@info", "The Workgroup could not start. Check its definition and the current remote directory.")
                            }
                        }
                    }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Exit Workgroup")
                        enabled: dialog.sessionModel.activeWorkgroup(dialog.sessionModel.currentSession).length > 0
                        onClicked: {
                            if (dialog.sessionModel.exitWorkgroup(dialog.sessionModel.currentSession)) dialog.accept()
                        }
                    }
                }
            }
        }
    }
}
