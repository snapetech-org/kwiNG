// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
pragma ComponentBehavior: Bound

import QtQuick
import QtCore as Core
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Controls.Dialog {
    id: dialog
    objectName: "tmuxControlDialog"
    property string sessionId: ""
    Core.Settings {
        id: releaseSettings
        category: "TmuxInput"
        property bool useF12: false
    }
    readonly property bool armed: mux.directInput
    readonly property string releaseKey: releaseSettings.useF12 ? "Ctrl+Alt+Shift+F12" : "Ctrl+Alt+Shift+Space"
    onArmedChanged: if (opened) {
        releaseButton.Accessible.announce(armed
            ? KI18n.i18nc("@info", "Direct input to pane %1. Press %2 to release.", mux.selectedPane, releaseKey)
            : KI18n.i18nc("@info", "Direct input released."), Accessible.Assertive);
    }
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 62)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 44)
    title: KI18n.i18nc("@title:window", "tmux Control Workspace")
    standardButtons: Controls.Dialog.Close

    TmuxControl { id: mux; objectName: "tmuxControl" }
    property string reviewedPane: ""
    property string feedback: ""
    function resetInput(): void {
        pasteReview.close();
        reviewedPane = mux.selectedPane;
        consent.checked = false;
        draft.clear();
        feedback = "";
        copyQuery.clear();
        searchRegex.checked = false;
        copyConsent.checked = false;
    }
    Connections {
        target: mux
        function onChanged(): void {
            if (dialog.reviewedPane !== mux.selectedPane || !mux.active) dialog.resetInput();
            if (pasteReview.visible && !mux.inputCapabilities.bracketedPaste) pasteConsent.checked = false;
        }
        function onLayoutChanged(): void {
            // Review the new topology before sending any draft, even if the
            // selected pane ID survived. Preserve the unsent draft itself.
            consent.checked = false;
            copyConsent.checked = false;
            if (pasteReview.visible) pasteConsent.checked = false;
        }
    }

    function itemIndex(items: var, id: string): int {
        for (let index = 0; index < items.length; ++index) {
            if (items[index].id === id) return index;
        }
        return -1;
    }

    onAboutToShow: { enableInput.checked = false; attachConsent.checked = false; resetInput(); }
    onClosed: { pasteReview.close(); mux.stop(); resetInput(); sessionId = ""; }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Open existing tmux session %1 as a control client. Screen content may include secrets. No scrollback is saved and no other client is detached or resized.", TextFormatting.escapeBidiControls(dialog.sessionId))
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
        }
        ColumnLayout {
            visible: !mux.active
            Layout.fillWidth: true
            Controls.CheckBox {
                id: enableInput
                text: KI18n.i18nc("@option:check", "Allow reviewed input to selected panes")
                onToggled: attachConsent.checked = false
            }
            Controls.CheckBox {
                id: attachConsent
                text: KI18n.i18nc("@option:check", "I reviewed the session and its visible output")
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Connect in control mode")
                enabled: attachConsent.checked && dialog.sessionId.length > 0
                onClicked: {
                    if (!mux.start(dialog.sessionId, enableInput.checked, true))
                        dialog.feedback = KI18n.i18nc("@info", "Could not start control mode. Check tmux and the session, then retry.")
                    else dialog.feedback = "";
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: mux.active
            Controls.ComboBox {
                id: windows
                Layout.fillWidth: true
                model: mux.windows
                textRole: "label"
                valueRole: "id"
                currentIndex: dialog.itemIndex(mux.windows, mux.selectedWindow)
                Accessible.name: KI18n.i18nc("@label", "tmux window")
                onActivated: mux.selectWindow(currentValue)
            }
            Controls.ComboBox {
                Layout.fillWidth: true
                model: mux.panes
                textRole: "id"
                valueRole: "id"
                currentIndex: dialog.itemIndex(mux.panes, mux.selectedPane)
                Accessible.name: KI18n.i18nc("@label", "tmux pane")
                onActivated: mux.selectPane(currentValue)
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Disconnect")
                onClicked: mux.stop()
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: mux.status.length > 0
            text: mux.status
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
        }
        Controls.TabBar {
            id: pages
            onCurrentIndexChanged: if (currentIndex !== 0) mux.disarmDirect()
            visible: mux.active
            Layout.fillWidth: true
            AccentedTabButton { text: KI18n.i18nc("@title:tab", "Graphical layout") }
            AccentedTabButton { text: KI18n.i18nc("@title:tab", "Selected pane text") }
        }
        StackLayout {
            visible: mux.active
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: pages.currentIndex
            Item {
                id: area
                Rectangle {
                    id: layout
                    anchors.centerIn: parent
                    readonly property real cellAspect: 0.55
                    readonly property real cellScale: Math.min(area.width / Math.max(1,mux.gridWidth * cellAspect), area.height / Math.max(1,mux.gridHeight))
                    width: Math.max(0, mux.gridWidth * cellAspect * cellScale)
                    height: Math.max(0, mux.gridHeight * cellScale)
                    color: Kirigami.Theme.backgroundColor
                    clip: true
                    Repeater {
                        model: mux.panes
                        delegate: Rectangle {
                            id: pane
                            required property var modelData
                            x: modelData.left * layout.cellAspect * layout.cellScale
                            y: modelData.top * layout.cellScale
                            width: modelData.width * layout.cellAspect * layout.cellScale
                            height: modelData.height * layout.cellScale
                            color: "black"
                            TmuxPaneView {
                                id: paneView
                                onInputRejected: {
                                    dialog.feedback = KI18n.i18nc("@info", "tmux could not send this input. Check the pane and connection before retrying.")
                                }
                                releaseWithF12: releaseSettings.useF12
                                onInputReleased: if (releaseButton.enabled) releaseButton.forceActiveFocus(Qt.ShortcutFocusReason)
                                anchors.fill: parent
                                control: mux
                                paneId: pane.modelData.id
                                Accessible.name: KI18n.i18nc("@info:accessibility", "Graphical tmux pane %1", pane.modelData.id)
                            }
                            Controls.Label {
                                anchors.centerIn: parent
                                visible: !paneView.hasImage
                                text: KI18n.i18nc("@info", "Waiting for screen…")
                                color: "white"
                            }
                            Rectangle {
                                anchors.fill: parent
                                color: "transparent"
                                border.width: mux.selectedPane === pane.modelData.id ? 3 : 1
                                border.color: mux.selectedPane === pane.modelData.id ? Kirigami.Theme.highlightColor : Kirigami.Theme.disabledTextColor
                            }

                        }
                    }
                }
            }
            Controls.ScrollView {
                contentWidth: availableWidth
                WorkspaceTextArea {
                    readOnly: true
                    selectByMouse: true
                    font.family: "monospace"
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.NoWrap
                    text: TextFormatting.escapeBidiControls(mux.selectedText)
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Text of selected tmux pane")
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: mux.active
            text: mux.writable
                ? KI18n.i18nc("@info", "Selected pane %1 · choose direct input or review individual input below. Live output is reconciled with tmux’s styled screen captures.", mux.selectedPane)
                : KI18n.i18nc("@info", "Read-only control client · select a pane to inspect its live screen or text.")
            wrapMode: Text.WordWrap
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: mux.active && (mux.inputCapabilities.keyMode ?? "").length > 0
            wrapMode: Text.WordWrap
            text: mux.inputCapabilities.inputOff
                ? KI18n.i18nc("@info","tmux has disabled input for this pane.")
                : KI18n.i18nc("@info","Keyboard reporting: %1 · %2", mux.inputCapabilities.keyMode ?? "—", mux.inputCapabilities.keyFormat || "—")
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: mux.active && (mux.inputCapabilities.imageCount ?? 0) > 0
            text: KI18n.i18nc("@info","%1 live graphics placements. Historical image data is not restored from text captures.",mux.inputCapabilities.imageCount ?? 0)
            wrapMode: Text.WordWrap
        }
        RowLayout {
            visible: mux.active && mux.writable
            Layout.fillWidth: true
            Controls.ComboBox {
                visible: !mux.directInput
                model: ["Ctrl+Alt+Shift+Space", "Ctrl+Alt+Shift+F12"]
                currentIndex: releaseSettings.useF12 ? 1 : 0
                Accessible.name: KI18n.i18nc("@label", "Release direct input shortcut")
                onActivated: index => releaseSettings.useF12 = index === 1
                Controls.ToolTip.visible: hovered || activeFocus
                Controls.ToolTip.text: Accessible.name
            }
            Controls.Button {
                id: releaseButton
                text: mux.directInput ? KI18n.i18nc("@action:button", "Release direct input") : KI18n.i18nc("@action:button", "Enable direct input")
                enabled: mux.directInput || mux.canSend
                onClicked: {
                    if (mux.directInput) mux.disarmDirect();
                    else if (mux.armDirect(true)) {
                        consent.checked = false;
                        pages.currentIndex = 0;
                    }
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                text: mux.directInput
                    ? KI18n.i18nc("@info", "Direct input armed for %1. Focus that pane to type. Press %2 to release. Focus or topology changes release input.", mux.selectedPane, dialog.releaseKey)
                    : KI18n.i18nc("@info", "Direct input forwards keystrokes and application-requested SGR, UTF-8 or classic mouse reports (including both wheel axes) to one selected pane. Extended keys use the pane’s negotiated tmux mode. Use Attach for graphics unavailable through the control stream.")
                wrapMode: Text.WordWrap
            }
        }
        Flow {
            Layout.fillWidth: true
            visible: mux.active && mux.writable && !mux.directInput
            spacing: Kirigami.Units.smallSpacing
            Controls.Button {
                text: mux.copyMode ? KI18n.i18nc("@action:button", "Exit tmux copy mode") : KI18n.i18nc("@action:button", "Enter tmux copy mode")
                enabled: !mux.busy && (mux.copyMode || mux.canSend)
                onClicked: mux.copyModeAction(mux.copyMode ? "cancel" : "enter",true)
            }
            Repeater {
                model: [{key:"history-top",label:KI18n.i18nc("@action:button","History top")},
                    {key:"page-up",label:KI18n.i18nc("@action:button","Page up")},
                    {key:"page-down",label:KI18n.i18nc("@action:button","Page down")},
                    {key:"history-bottom",label:KI18n.i18nc("@action:button","History bottom")},
                    {key:"cursor-up",label:KI18n.i18nc("@action:button","Up")},
                    {key:"cursor-down",label:KI18n.i18nc("@action:button","Down")},
                    {key:"cursor-left",label:KI18n.i18nc("@action:button","Left")},
                    {key:"cursor-right",label:KI18n.i18nc("@action:button","Right")}]
                delegate: Controls.Button {
                    required property var modelData
                    visible: mux.copyMode
                    enabled: !mux.busy
                    text: modelData.label
                    onClicked: mux.copyModeAction(modelData.key,true)
                }
            }
        }
        ColumnLayout {
            visible: mux.active && mux.writable && mux.copyMode
            Layout.fillWidth: true
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "Historical graphics may be incomplete. tmux provides text and attributes for copy-mode captures; kwiNG can restore images only from matching pane output observed since attach.")
            }
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: mux.copyState.historyFallback
                    ? KI18n.i18nc("@info", "This tmux version shows a retained history slice; native search and selection highlights may not be visible.")
                    : !mux.copyState.screenAvailable
                        ? KI18n.i18nc("@info", "The native copy-mode screen is unavailable. You can still navigate or leave copy mode.")
                        : KI18n.i18nc("@info", "Native tmux copy mode. Search and selection operate on this pane’s retained history.")
            }
            Controls.Label {
                Layout.fillWidth: true
                visible: (mux.copyState.copyScroll ?? -1) >= 0 || (mux.copyState.searchCount ?? -1) >= 0
                text: ((mux.copyState.copyScroll ?? -1) >= 0 ? KI18n.i18nc("@info","%1 lines above the latest output",mux.copyState.copyScroll) : "")
                    + ((mux.copyState.searchCount ?? -1) >= 0 ? " · " + KI18n.i18nc("@info","%1 matches (tmux-reported)",mux.copyState.searchCount) : "")
            }
            RowLayout {
                Layout.fillWidth: true
                Controls.TextField {
                    id: copyQuery
                    Layout.fillWidth: true
                    maximumLength: searchRegex.checked ? 128 : 256
                    placeholderText: KI18n.i18nc("@info:placeholder","Find in tmux history…")
                    Accessible.name: placeholderText
                    onAccepted: if (!mux.busy && text.length) mux.copyModeSearch(text,true,searchRegex.checked,true)
                }
                Controls.CheckBox { id: searchRegex; text: KI18n.i18nc("@option:check","Regex") }
                Controls.Button {
                    text: KI18n.i18nc("@action:button","Find earlier")
                    enabled: !mux.busy && copyQuery.length>0
                    onClicked: if(!mux.copyModeSearch(copyQuery.text,true,searchRegex.checked,true)) dialog.feedback=KI18n.i18nc("@info","Search was refused. Refresh and review the pane.")
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button","Find later")
                    enabled: !mux.busy && copyQuery.length>0
                    onClicked: if(!mux.copyModeSearch(copyQuery.text,false,searchRegex.checked,true)) dialog.feedback=KI18n.i18nc("@info","Search was refused. Refresh and review the pane.")
                }
            }
            Flow {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing
                Repeater {
                    model: [{key:"search-again",label:KI18n.i18nc("@action:button","Repeat search")},
                        {key:"search-reverse",label:KI18n.i18nc("@action:button","Reverse search")},
                        {key:"begin-selection",label:KI18n.i18nc("@action:button","Start selection")},
                        {key:"rectangle-toggle",label:KI18n.i18nc("@action:button","Toggle block")},
                        {key:"clear-selection",label:KI18n.i18nc("@action:button","Clear selection")}]
                    delegate: Controls.Button {
                        required property var modelData
                        text: modelData.label
                        enabled: !mux.busy
                        onClicked: {copyConsent.checked=false; mux.copyModeAction(modelData.key,true)}
                    }
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                visible: mux.copyState.selectionActive === 1 && mux.copyState.selection !== 1
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "Selection started. Move the copy-mode cursor to include some text.")
            }
            RowLayout {
                Layout.fillWidth: true
                Controls.CheckBox {
                    id: copyConsent
                    Layout.fillWidth: true
                    enabled: mux.copyState.selection === 1
                    text: KI18n.i18nc("@option:check","Copy selection to the shared tmux paste buffer")
                    Accessible.description: KI18n.i18nc("@info","Other clients of this tmux server may access its paste buffers. System clipboard is not changed.")
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button","Copy to tmux")
                    enabled: !mux.busy && copyConsent.checked && mux.copyState.selection === 1
                    onClicked: {mux.copyModeAction("copy-selection",true);copyConsent.checked=false}
                }
            }
        }
        Controls.CheckBox {
            id: consent
            visible: mux.active && mux.writable && !mux.copyMode
            enabled: mux.selectedPane.length > 0 && !mux.directInput
            text: KI18n.i18nc("@option:check", "I reviewed the selected pane and authorize the following input")
        }
        RowLayout {
            Layout.fillWidth: true
            visible: mux.active && mux.writable && !mux.copyMode
            Controls.TextField {
                id: draft
                Layout.fillWidth: true
                maximumLength: 512
                placeholderText: KI18n.i18nc("@info:placeholder", "Text to send (without Enter)")
                Accessible.name: KI18n.i18nc("@label", "Reviewed text for selected pane")
                enabled: consent.checked
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Send text")
                enabled: consent.checked && mux.canSend && draft.text.length > 0
                onClicked: {
                    if (mux.sendText(dialog.reviewedPane, draft.text, true)) draft.clear();
                    else dialog.feedback = KI18n.i18nc("@info", "Input was refused. Review the pane and retry after refresh.");
                    consent.checked = false;
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: mux.active && mux.writable && !mux.copyMode
            Controls.Button {
                text: KI18n.i18nc("@action:button","Review multiline paste…")
                enabled: mux.canSend && !!mux.inputCapabilities.bracketedPaste
                onClicked: pasteReview.open()
            }
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: mux.inputCapabilities.bracketedPaste
                    ? KI18n.i18nc("@info","The foreground application requests bracketed paste.")
                    : KI18n.i18nc("@info","Multiline paste is available only when the foreground application requests bracketed paste.")
            }
        }
        Flow {
            Layout.fillWidth: true
            visible: mux.active && mux.writable && !mux.copyMode
            spacing: Kirigami.Units.smallSpacing
            Repeater {
                model: [{key:"Enter",label:KI18n.i18nc("@action:button","Enter")},{key:"Escape",label:KI18n.i18nc("@action:button","Esc")},
                    {key:"Tab",label:KI18n.i18nc("@action:button","Tab")},{key:"BSpace",label:KI18n.i18nc("@action:button","Backspace")},
                    {key:"Up",label:KI18n.i18nc("@action:button","Up")},{key:"Down",label:KI18n.i18nc("@action:button","Down")},
                    {key:"Left",label:KI18n.i18nc("@action:button","Left")},{key:"Right",label:KI18n.i18nc("@action:button","Right")},
                    {key:"C-c",label:KI18n.i18nc("@action:button","Ctrl+C")}]
                delegate: Controls.Button {
                    required property var modelData
                    text: modelData.label
                    enabled: consent.checked && mux.canSend
                    onClicked: {
                        if (!mux.sendKey(dialog.reviewedPane, modelData.key, true))
                            dialog.feedback = KI18n.i18nc("@info", "Input was refused. Review the pane and retry after refresh.");
                        consent.checked = false;
                    }
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.feedback.length > 0
            text: dialog.feedback
            onTextChanged: if (text.length > 0) Accessible.announce(text, Accessible.Assertive)
            wrapMode: Text.WordWrap
        }
        Item { Layout.fillHeight: true; visible: !mux.active }
    }
    Controls.Dialog {
        id: pasteReview
        parent: Controls.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: Math.min(parent.width - 24, Kirigami.Units.gridUnit * 40)
        height: Math.min(parent.height - 24, Kirigami.Units.gridUnit * 27)
        title: KI18n.i18nc("@title:window","Review bracketed paste")
        standardButtons: Controls.Dialog.Cancel
        property string targetPane: ""
        onAboutToShow: {
            targetPane = mux.selectedPane
            pasteDraft.clear()
            pasteStatus.text = ""
            pasteConsent.checked = false
        }
        onClosed: { pasteDraft.clear(); pasteConsent.checked = false; targetPane = "" }
        contentItem: ColumnLayout {
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info","Review exact text for tmux pane %1. The foreground program must still request bracketed paste. No shared paste buffer is created and no Enter is appended.",pasteReview.targetPane)
            }
            Controls.ScrollView {
                Layout.fillWidth: true; Layout.fillHeight: true
                contentWidth: availableWidth
                WorkspaceTextArea {
                    id: pasteDraft
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.WrapAnywhere
                    font.family: "monospace"
                    placeholderText: KI18n.i18nc("@info:placeholder","Type or paste multiline text for review")
                    Accessible.name: placeholderText
                    onTextChanged: pasteConsent.checked = false
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: pasteDraft.length > 0 && mux.pasteByteCount(pasteDraft.text) === 0
                    ? KI18n.i18nc("@info","Use up to 2,048 UTF-8 bytes; line feeds and tabs are allowed, other control characters are refused.")
                    : KI18n.i18nc("@info","%1 / 2,048 UTF-8 bytes",mux.pasteByteCount(pasteDraft.text))
            }
            Controls.Label {
                id: pasteStatus
                Layout.fillWidth: true
                visible: text.length > 0
                wrapMode: Text.WordWrap
            }
            Controls.CheckBox {
                id: pasteConsent
                Layout.fillWidth: true
                text: KI18n.i18nc("@option:check","I reviewed the exact text and selected pane")
            }
            Controls.Button {
                enabled: pasteConsent.checked && mux.canSend && mux.selectedPane === pasteReview.targetPane
                    && !!mux.inputCapabilities.bracketedPaste && mux.pasteByteCount(pasteDraft.text) > 0
                text: KI18n.i18nc("@action:button","Send bracketed paste")
                onClicked: {
                    if (mux.pasteText(pasteReview.targetPane, pasteDraft.text, true)) pasteReview.close()
                    else { pasteConsent.checked = false; pasteStatus.text = KI18n.i18nc("@info","Paste refused. Review the active pane and mode."); }
                }
            }
        }
    }

}
