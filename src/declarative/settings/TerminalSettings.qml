// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import org.kde.kirigami.forms as Forms
import io.github.snapetech_org.kwing

SettingsPage {
    id: root

    required property AppSettings appSettings
    preferences: appSettings

    objectName: "terminalSettings"
    title: KI18n.i18nc("@title:window", "Terminal")
    defaultsVisible: true
    defaultsEnabled: root.appSettings.canResetTerminal || titleFormatField.text !== root.appSettings.titleFormat || remoteTitleFormatField.text !== root.appSettings.remoteTitleFormat

    onRestoreDefaultsRequested: {
        root.appSettings.resetTerminalDefaults();
        root.appSettings.saveChanges();
        titleFormatField.text = Qt.binding(() => root.appSettings.titleFormat);
        remoteTitleFormatField.text = Qt.binding(() => root.appSettings.remoteTitleFormat);
    }

    property int limitedScrollbackLines: root.appSettings.scrollbackLines > 0 ? root.appSettings.scrollbackLines : 10000

    function setHistory(lines: int): void {
        if (root.appSettings.isScrollbackLinesImmutable) return;
        const old = root.appSettings.scrollbackLines;
        if (old > 0) limitedScrollbackLines = old;
        if (lines >= 0 && (old === -1 || lines < old)) {
            historyReview.lines = lines;
            historyReview.open();
        } else {
            root.appSettings.scrollbackLines = lines;
            root.appSettings.saveChanges();
        }
    }

    Controls.Dialog {
        id: historyReview
        objectName: "historyReductionReview"
        property int lines: 0
        parent: Controls.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: Math.min(parent.width - 24, Kirigami.Units.gridUnit * 26)
        title: KI18n.i18nc("@title:window", "Reduce terminal history?")
        contentItem: ColumnLayout {
            Controls.Label {
                Layout.fillWidth: true
                text: historyReview.lines === 0
                    ? KI18n.i18nc("@info", "Turning off history discards retained output in open terminals.")
                    : KI18n.i18ncp("@info", "Keep only %1 line? Older output will be lost.", "Keep only %1 lines? Older output will be lost.", historyReview.lines)
                wrapMode: Text.WordWrap
            }
        }
        standardButtons: Controls.Dialog.Cancel | Controls.Dialog.Ok
        onOpened: standardButton(Controls.Dialog.Cancel).forceActiveFocus()
        onAccepted: {
            if (root.appSettings.isScrollbackLinesImmutable) return;
            root.appSettings.scrollbackLines = lines;
            root.appSettings.saveChanges();
        }
        onClosed: {
            historyMode.currentIndex = Qt.binding(() => root.appSettings.scrollbackLines === -1 ? 2 : (root.appSettings.scrollbackLines === 0 ? 0 : 1));
            scrollbackLines.value = Qt.binding(() => root.appSettings.scrollbackLines > 0 ? root.appSettings.scrollbackLines : root.limitedScrollbackLines);
        }
    }

    function insertTitlePart(part: string): void {
        const field = titlePartMenu.remote ? remoteTitleFormatField : titleFormatField;
        const start = field.selectionStart;
        const end = field.selectionEnd;

        if (field.length - (end - start) + part.length > field.maximumLength)
            return;

        field.remove(start, end);
        field.insert(start, part);
        field.cursorPosition = start + part.length;

        if (root.appSettings.titleFormatError(field.text).length === 0) {
            if (titlePartMenu.remote)
                root.appSettings.remoteTitleFormat = field.text;
            else
                root.appSettings.titleFormat = field.text;

            root.appSettings.saveChanges();
        }

        field.forceActiveFocus(Qt.OtherFocusReason);
    }

    component TitlePartMenuItem: Controls.MenuItem {
        required property string part

        enabled: {
            const field = titlePartMenu.remote ? remoteTitleFormatField : titleFormatField;
            return field.enabled && field.length - (field.selectionEnd - field.selectionStart) + part.length <= field.maximumLength;
        }

        onTriggered: root.insertTitlePart(part)
    }

    Controls.Menu {
        id: titlePartMenu

        property bool remote: false

        objectName: "titleFormatMenu"

        TitlePartMenuItem {
            objectName: "titleFormatInsertTitle"
            text: KI18n.i18nc("@action:inmenu", "Application title")
            part: "{title}"
        }

        TitlePartMenuItem {
            objectName: "titleFormatInsertCommand"
            text: KI18n.i18nc("@action:inmenu", "Command")
            part: "{command}"
        }

        TitlePartMenuItem {
            objectName: "titleFormatInsertDirectory"
            text: KI18n.i18nc("@action:inmenu", "Directory name")
            part: "{directory}"
        }

        TitlePartMenuItem {
            objectName: "titleFormatInsertPath"
            text: KI18n.i18nc("@action:inmenu", "Directory path")
            part: "{path}"
        }

        Controls.MenuSeparator {}

        TitlePartMenuItem {
            objectName: "titleFormatInsertUser"
            text: KI18n.i18nc("@action:inmenu", "User name")
            part: "{user}"
        }

        TitlePartMenuItem {
            objectName: "titleFormatInsertHost"
            text: KI18n.i18nc("@action:inmenu", "Host name")
            part: "{host}"
        }

        TitlePartMenuItem {
            objectName: "titleFormatInsertShortHost"
            text: KI18n.i18nc("@action:inmenu", "Host name (short)")
            part: "{shortHost}"
        }

        Controls.MenuSeparator {}

        TitlePartMenuItem {
            objectName: "titleFormatInsertOpeningBrace"
            text: KI18n.i18nc("@action:inmenu", "Opening brace: {")
            part: "{{"
        }

        TitlePartMenuItem {
            objectName: "titleFormatInsertClosingBrace"
            text: KI18n.i18nc("@action:inmenu", "Closing brace: }")
            part: "}}"
        }
    }

    Forms.Form {
        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Session Titles")

            Forms.FormEntry {
                title: KI18n.i18nc("@label:textbox", "Tab title format:") + root.lockSuffix(root.appSettings.isTitleFormatImmutable)
                enabled: !root.appSettings.isTitleFormatImmutable
                subtitle: KI18n.i18nc("@info", "Renamed tabs keep their names.")

                contentItem: RowLayout {
                    Layout.fillWidth: true
                    Kirigami.FormData.buddyFor: titleFormatField
                    spacing: Kirigami.Units.smallSpacing

                    Controls.TextField {
                        id: titleFormatField

                        objectName: "titleFormatField"
                        Accessible.description: [root.lockedSettingDescription(root.appSettings.isTitleFormatImmutable), root.appSettings.titleFormatError(text)]
                            .filter(reason => reason.length > 0).join(" ")
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: root.appSettings.titleFormat
                        maximumLength: 256
                        selectByMouse: true
                        persistentSelection: true

                        onTextEdited: {
                            if (root.appSettings.titleFormatError(text).length === 0) {
                                root.appSettings.titleFormat = text;
                                root.appSettings.saveChanges();
                            }
                        }
                    }

                    Controls.Button {
                        id: insertButton

                        objectName: "titleFormatInsert"
                        text: KI18n.i18nc("@action:button", "Insert")
                        icon.name: "list-add"

                        onClicked: {
                            titlePartMenu.remote = false;
                            titlePartMenu.popup(insertButton, 0, insertButton.height);
                        }
                    }
                }
            }

            Forms.FormEntry {
                visible: titleError.text.length > 0
                fullWidth: true

                contentItem: Kirigami.InlineMessage {
                    id: titleError

                    objectName: "titleFormatErrorMessage"
                    visible: true
                    text: TextFormatting.plainTextToHtml(root.appSettings.titleFormatError(titleFormatField.text))
                    Accessible.role: Accessible.StatusBar
                    Accessible.name: root.appSettings.titleFormatError(titleFormatField.text)
                    onTextChanged: if (visible && this.text.length > 0) Accessible.announce(root.appSettings.titleFormatError(titleFormatField.text), Accessible.Polite)
                    type: Kirigami.MessageType.Error
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label", "Preview:")

                contentItem: Controls.Label {
                    objectName: "titleFormatPreview"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: root.appSettings.previewTitleFormat(titleFormatField.text)
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:textbox", "Remote tab title format:") + root.lockSuffix(root.appSettings.isRemoteTitleFormatImmutable)
                enabled: !root.appSettings.isRemoteTitleFormatImmutable

                contentItem: RowLayout {
                    Layout.fillWidth: true
                    Kirigami.FormData.buddyFor: remoteTitleFormatField
                    spacing: Kirigami.Units.smallSpacing

                    Controls.TextField {
                        id: remoteTitleFormatField

                        objectName: "remoteTitleFormatField"
                        Accessible.description: [root.lockedSettingDescription(root.appSettings.isRemoteTitleFormatImmutable), root.appSettings.titleFormatError(text)]
                            .filter(reason => reason.length > 0).join(" ")
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: root.appSettings.remoteTitleFormat
                        maximumLength: 256
                        selectByMouse: true
                        persistentSelection: true

                        onTextEdited: {
                            if (root.appSettings.titleFormatError(text).length === 0) {
                                root.appSettings.remoteTitleFormat = text;
                                root.appSettings.saveChanges();
                            }
                        }
                    }

                    Controls.Button {
                        id: remoteInsertButton

                        objectName: "remoteTitleFormatInsert"
                        text: KI18n.i18nc("@action:button", "Insert")
                        icon.name: "list-add"

                        onClicked: {
                            titlePartMenu.remote = true;
                            titlePartMenu.popup(remoteInsertButton, 0, remoteInsertButton.height);
                        }
                    }
                }
            }

            Forms.FormEntry {
                visible: remoteTitleError.text.length > 0
                fullWidth: true

                contentItem: Kirigami.InlineMessage {
                    id: remoteTitleError

                    objectName: "remoteTitleFormatErrorMessage"
                    visible: true
                    text: TextFormatting.plainTextToHtml(root.appSettings.titleFormatError(remoteTitleFormatField.text))
                    Accessible.role: Accessible.StatusBar
                    Accessible.name: root.appSettings.titleFormatError(remoteTitleFormatField.text)
                    onTextChanged: if (visible && this.text.length > 0) Accessible.announce(root.appSettings.titleFormatError(remoteTitleFormatField.text), Accessible.Polite)
                    type: Kirigami.MessageType.Error
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label", "Preview:")

                contentItem: Controls.Label {
                    objectName: "remoteTitleFormatPreview"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: root.appSettings.previewTitleFormat(remoteTitleFormatField.text, true)
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Local GNU Screen tabs:") + root.lockSuffix(root.appSettings.isScreenTitleModeImmutable)
                subtitle: KI18n.i18nc("@info", "Screen must export its session as “Screen: name”. This setting changes what {title} shows.")

                contentItem: Controls.ComboBox {
                    objectName: "screenTitleModeSetting"
                    enabled: !root.appSettings.isScreenTitleModeImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isScreenTitleModeImmutable)
                    model: [
                        KI18n.i18nc("@item:inlistbox", "Follow application title"),
                        KI18n.i18nc("@item:inlistbox", "Keep Screen session name"),
                        KI18n.i18nc("@item:inlistbox", "Show Screen session and application")
                    ]
                    currentIndex: root.appSettings.screenTitleMode

                    onActivated: index => {
                        root.appSettings.screenTitleMode = index;
                        root.appSettings.saveChanges();
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "windowTitleFromApplication"
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isWindowTitleFromApplicationImmutable)
                    text: KI18n.i18nc("@option:check", "Use application title for the window") + root.lockSuffix(root.appSettings.isWindowTitleFromApplicationImmutable)
                    enabled: !root.appSettings.isWindowTitleFromApplicationImmutable
                    checked: root.appSettings.windowTitleFromApplication

                    onToggled: {
                        root.appSettings.windowTitleFromApplication = checked;
                        root.appSettings.saveChanges();
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Scrollback")

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "History:") + root.lockSuffix(root.appSettings.isScrollbackLinesImmutable)
                enabled: !root.appSettings.isScrollbackLinesImmutable

                contentItem: RowLayout {
                    Kirigami.FormData.buddyFor: historyMode
                    spacing: Kirigami.Units.smallSpacing

                    Controls.ComboBox {
                        id: historyMode

                        objectName: "scrollbackMode"
                        Accessible.description: root.lockedSettingDescription(root.appSettings.isScrollbackLinesImmutable)
                        model: [KI18n.i18nc("@item:inlistbox", "None"), KI18n.i18nc("@item:inlistbox", "Limited"), KI18n.i18nc("@item:inlistbox", "Unlimited")]
                        currentIndex: root.appSettings.scrollbackLines === -1 ? 2 : (root.appSettings.scrollbackLines === 0 ? 0 : 1)

                        onActivated: index => {
                            root.setHistory(index === 2 ? -1 : (index === 0 ? 0 : root.limitedScrollbackLines));
                        }
                    }

                    Controls.SpinBox {
                        id: scrollbackLines

                        objectName: "scrollbackLines"
                        Accessible.name: KI18n.i18nc("@label:spinbox", "Retained lines")
                        Accessible.description: root.appSettings.isScrollbackLinesImmutable
                            ? root.lockedSettingDescription(true)
                            : historyMode.currentIndex !== 1
                                ? KI18n.i18nc("@info:accessibility", "Choose Limited history to set a retained line count.")
                                : ""
                        enabled: historyMode.currentIndex === 1
                        editable: true
                        from: 1
                        to: 100000
                        stepSize: 1000
                        value: root.appSettings.scrollbackLines > 0 ? root.appSettings.scrollbackLines : root.limitedScrollbackLines

                        onValueModified: {
                            root.setHistory(value);
                        }
                    }

                    Controls.Label {
                        text: KI18n.i18ncp("@label unit after the retained-line count", "line", "lines", scrollbackLines.value)
                        enabled: historyMode.currentIndex === 1
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Monitoring")

            Forms.FormEntry {
                title: KI18n.i18nc("@label:spinbox", "Silence timeout (seconds):") + root.lockSuffix(root.appSettings.isSilenceSecondsImmutable)

                contentItem: Controls.SpinBox {
                    objectName: "silenceInterval"
                    enabled: !root.appSettings.isSilenceSecondsImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isSilenceSecondsImmutable)
                    editable: true
                    from: 1
                    to: 3600
                    value: root.appSettings.silenceSeconds

                    onValueModified: {
                        root.appSettings.silenceSeconds = value;
                        root.appSettings.saveChanges();
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Sixel graphics")

            Forms.FormEntry {
                title: KI18n.i18nc("@label:checkbox", "Cursor after an image:")
                subtitle: KI18n.i18nc("@info", "Advance to the image's right edge and wrap to the next line when it passes the right margin.")

                contentItem: Controls.CheckBox {
                    objectName: "sixelScrollsRightSetting"
                    enabled: !root.appSettings.isSixelScrollsRightImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isSixelScrollsRightImmutable)
                    text: KI18n.i18nc("@option:check", "Keep the cursor after the image")
                    checked: root.appSettings.sixelScrollsRight

                    onToggled: {
                        root.appSettings.sixelScrollsRight = checked;
                        root.appSettings.saveChanges();
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Cursor")

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Shape:") + root.lockSuffix(root.appSettings.isCursorStyleImmutable)

                contentItem: Controls.ComboBox {
                    objectName: "cursorStyleSetting"
                    enabled: !root.appSettings.isCursorStyleImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isCursorStyleImmutable)
                    textRole: "text"
                    valueRole: "value"
                    model: [
                        {
                            text: KI18n.i18nc("@item:inlistbox", "Block"),
                            value: "block"
                        },
                        {
                            text: KI18n.i18nc("@item:inlistbox", "Beam"),
                            value: "beam"
                        },
                        {
                            text: KI18n.i18nc("@item:inlistbox", "Underline"),
                            value: "underline"
                        }
                    ]
                    currentIndex: ["block", "beam", "underline"].indexOf(root.appSettings.cursorStyle)

                    onActivated: index => {
                        root.appSettings.cursorStyle = model[index].value;
                        root.appSettings.saveChanges();
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "cursorBlinkingSetting"
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isCursorBlinkingImmutable)
                    text: KI18n.i18nc("@option:check", "Blink cursor") + root.lockSuffix(root.appSettings.isCursorBlinkingImmutable)
                    enabled: !root.appSettings.isCursorBlinkingImmutable
                    checked: root.appSettings.cursorBlinking

                    onToggled: {
                        root.appSettings.cursorBlinking = checked;
                        root.appSettings.saveChanges();
                    }
                }
            }
        }
    }
}
