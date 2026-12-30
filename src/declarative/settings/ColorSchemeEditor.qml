// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick as Quick
import QtQuick.Controls as Controls
import QtQuick.Dialogs as Dialogs
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Controls.Dialog {
    id: root

    required property AppSettings appSettings
    required property ColorSchemeModel terminalPalettes

    objectName: "colorSchemeEditor"

    property var originalScheme
    property bool creatingCopy: false
    property color foregroundColor: "white"
    property color selectionForegroundColor
    property color boldForegroundColor
    property color backgroundColor: "black"
    property color selectionBackgroundColor
    property color cursorColor
    property color cursorTextColor
    property var ansi: []
    property var faintColors: ({})
    property bool showExtendedAnsiColors: false
    readonly property var colorNames: [KI18n.i18nc("@label:color", "Black"), KI18n.i18nc("@label:color", "Red"), KI18n.i18nc("@label:color", "Green"), KI18n.i18nc("@label:color", "Yellow"), KI18n.i18nc("@label:color", "Blue"), KI18n.i18nc("@label:color", "Magenta"), KI18n.i18nc("@label:color", "Cyan"), KI18n.i18nc("@label:color", "White")]
    readonly property var brightColorNames: [KI18n.i18nc("@label:color", "Bright Black"), KI18n.i18nc("@label:color", "Bright Red"), KI18n.i18nc("@label:color", "Bright Green"), KI18n.i18nc("@label:color", "Bright Yellow"), KI18n.i18nc("@label:color", "Bright Blue"), KI18n.i18nc("@label:color", "Bright Magenta"), KI18n.i18nc("@label:color", "Bright Cyan"), KI18n.i18nc("@label:color", "Bright White")]
    readonly property var faintColorNames: [KI18n.i18nc("@label:color", "Faint Black"), KI18n.i18nc("@label:color", "Faint Red"), KI18n.i18nc("@label:color", "Faint Green"), KI18n.i18nc("@label:color", "Faint Yellow"), KI18n.i18nc("@label:color", "Faint Blue"), KI18n.i18nc("@label:color", "Faint Magenta"), KI18n.i18nc("@label:color", "Faint Cyan"), KI18n.i18nc("@label:color", "Faint White")]

    component PaletteColorButton: Controls.Button {
        id: button

        required property color color
        property string dialogTitle
        property bool usesNormalColor: false

        signal accepted(color color)

        Accessible.description: usesNormalColor ? KI18n.i18nc("@info:accessibility", "Uses the normal color, %1. Opens a color chooser.", color)
                                                : KI18n.i18nc("@info:accessibility", "Current color: %1. Opens a color chooser.", color)

        onActiveFocusChanged: if (activeFocus) root.revealControl(this)

        implicitWidth: Kirigami.Units.gridUnit * 3

        Rectangle {
            anchors.centerIn: parent
            width: Math.max(0, button.width - Kirigami.Units.smallSpacing * 2)
            height: Math.max(0, button.height - Kirigami.Units.smallSpacing * 2)
            color: button.color
            border.color: Kirigami.Theme.disabledTextColor
        }

        onClicked: {
            picker.selectedColor = color;
            picker.open();
        }

        Dialogs.ColorDialog {
            id: picker

            title: button.dialogTitle

            onAccepted: button.accepted(selectedColor)
        }
    }

    component OptionalColorControl: RowLayout {
        id: optionalEntry

        required property string colorId
        required property string colorName
        required property color normalColor
        required property color customColor
        readonly property bool inherited: !customColor.valid || (customColor == normalColor)

        signal accepted(color color)

        Layout.maximumWidth: implicitWidth
        spacing: Kirigami.Units.smallSpacing

        PaletteColorButton {
            objectName: "scheme" + optionalEntry.colorId + "Button"
            Layout.preferredWidth: colorForm.colorColumnWidth
            color: optionalEntry.inherited ? optionalEntry.normalColor : optionalEntry.customColor
            dialogTitle: optionalEntry.colorName
            usesNormalColor: optionalEntry.inherited
            Accessible.name: dialogTitle
            Controls.ToolTip.text: KI18n.i18nc("@info:tooltip", "Uses the normal color")
            Controls.ToolTip.visible: (hovered || activeFocus) && usesNormalColor
            Controls.ToolTip.delay: Kirigami.Units.toolTipDelay

            onAccepted: color => optionalEntry.accepted(color)
        }

        Controls.ToolButton {
            objectName: "schemeReset" + optionalEntry.colorId + "Button"
            text: KI18n.i18nc("@action:button %1 is a color name", "Use normal color for %1", optionalEntry.colorName)
            icon.name: "edit-undo"
            display: Controls.AbstractButton.IconOnly
            enabled: !optionalEntry.inherited
            Controls.ToolTip.text: text
            Controls.ToolTip.visible: hovered || activeFocus
            Controls.ToolTip.delay: Kirigami.Units.toolTipDelay

            onActiveFocusChanged: if (activeFocus) root.revealControl(this)
            onClicked: optionalEntry.accepted(new Quick.color())
        }
    }

    component FaintColorControl: OptionalColorControl {
        required property string group

        colorId: "Faint" + group
        customColor: root.faintColors[group] ?? new Quick.color()

        onAccepted: color => root.setFaintColor(group, color.valid ? color : null)
    }

    component AnsiColorRow: RowLayout {
        id: colorEntry

        required property int colorIndex
        readonly property string colorName: root.colorNames[colorIndex]

        Kirigami.FormData.label: KI18n.i18nc("@label:color", "%1:", colorName)
        Layout.maximumWidth: implicitWidth
        spacing: Kirigami.Units.largeSpacing

        PaletteColorButton {
            objectName: "schemeAnsiButton" + colorEntry.colorIndex
            Layout.preferredWidth: colorForm.colorColumnWidth
            color: root.ansi.length >= 16 ? root.ansi[colorEntry.colorIndex] : "black"
            dialogTitle: colorEntry.colorName
            Accessible.name: colorEntry.colorName

            onAccepted: color => root.setAnsiColor(colorEntry.colorIndex, color)
        }

        PaletteColorButton {
            objectName: "schemeAnsiButton" + (colorEntry.colorIndex + 8)
            Layout.preferredWidth: colorForm.colorColumnWidth
            color: root.ansi.length >= 16 ? root.ansi[colorEntry.colorIndex + 8] : "black"
            dialogTitle: root.brightColorNames[colorEntry.colorIndex]
            Accessible.name: dialogTitle

            onAccepted: color => root.setAnsiColor(colorEntry.colorIndex + 8, color)
        }

        FaintColorControl {
            group: "Color" + colorEntry.colorIndex
            colorName: root.faintColorNames[colorEntry.colorIndex]
            normalColor: root.ansi.length >= 16 ? root.ansi[colorEntry.colorIndex] : "black"
        }
    }

    function edit(id: string, createCopy: bool): void {
        const scheme = root.terminalPalettes.schemeData(id);

        if (!scheme.id)
            return;

        originalScheme = scheme;
        creatingCopy = createCopy;
        nameField.text = root.terminalPalettes.editingName(id, createCopy);
        foregroundColor = scheme.foreground;
	boldForegroundColor = scheme.boldForeground;
        selectionForegroundColor = scheme.selectionForeground;
	backgroundColor = scheme.background;
        selectionBackgroundColor = scheme.selectionBackground;
        cursorColor = scheme.cursor;
        cursorTextColor = scheme.cursorText;
        ansi = scheme.ansi;
        faintColors = scheme.faintColors;
        showExtendedAnsiColors = false;
        root.terminalPalettes.clearError();
        open();
    }

    function setAnsiColor(index: int, color: color): void {
        const updated = ansi.slice();
        updated[index] = color;
        ansi = updated;
    }

    function faintColor(group: string, normalColor: color): color {
        return faintColors[group] ?? normalColor;
    }

    function setFaintColor(group: string, value: var): void {
        const updated = Object.assign({}, faintColors);
        updated[group] = value;
        faintColors = updated;
    }

    function revealControl(item: Item): void {
        const position = item.mapToItem(editorContent, 0, 0);
        editorPage.ensureVisible(item,
                               position.x - item.x + editorPage.leftPadding,
                               position.y - item.y + editorPage.topPadding);
    }

    function save(): void {
        const copy = creatingCopy || !originalScheme.editable;
        if (root.terminalPalettes.saveScheme(originalScheme.id, nameField.text, foregroundColor, backgroundColor, selectionForegroundColor, selectionBackgroundColor, ansi, boldForegroundColor, copy, faintColors, cursorColor, cursorTextColor))
            accept();
    }

    parent: Controls.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(Kirigami.Units.gridUnit * 34, parent.width - 2 * margins)
    height: Math.min(implicitHeight, parent.height - 2 * margins)
    padding: 0

    footer: Controls.ToolBar {
        position: Controls.ToolBar.Footer
        padding: 0

        background: Item {
            Kirigami.Separator {
                width: parent.width
                anchors.top: parent.top
            }
        }

        contentItem: Controls.DialogButtonBox {
            background: null
            standardButtons: Controls.DialogButtonBox.Cancel

            onAccepted: root.save()
            onRejected: root.reject()

            Controls.Button {
                objectName: "schemeSaveButton"
                text: KI18n.i18nc("@action:button", "Save")
                icon.name: "document-save"
                enabled: nameField.text.trim().length > 0
                Accessible.description: enabled
                    ? ""
                    : KI18n.i18nc("@info:accessibility", "Enter a color scheme name before saving.")
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.AcceptRole
            }
        }
    }

    title: creatingCopy ? KI18n.i18nc("@title:window", "Duplicate Color Scheme") : KI18n.i18nc("@title:window", "Edit Color Scheme")
    modal: true
    focus: true
    closePolicy: Controls.Popup.CloseOnEscape

    onOpened: nameField.forceActiveFocus(Qt.PopupFocusReason)
    onRejected: root.terminalPalettes.clearError()

    contentItem: Kirigami.ScrollablePage {
        id: editorPage

        padding: Kirigami.Units.largeSpacing

        ColumnLayout {
            id: editorContent

            spacing: Kirigami.Units.largeSpacing

            Kirigami.InlineMessage {
                Layout.fillWidth: true
                visible: text.length > 0

                text: TextFormatting.plainTextToHtml(root.terminalPalettes.errorString)
                Accessible.role: Accessible.StatusBar
                Accessible.name: root.terminalPalettes.errorString
                onTextChanged: if (visible && text.length > 0) Accessible.announce(root.terminalPalettes.errorString, Accessible.Polite)
                type: Kirigami.MessageType.Error
            }

            Kirigami.Heading {
                objectName: "schemePreviewHeading"
                text: KI18n.i18nc("@title:group", "Preview")
                level: 2
            }

            Rectangle {
                objectName: "schemePreview"
                Layout.fillWidth: true
                implicitHeight: preview.implicitHeight + Kirigami.Units.largeSpacing * 2
                color: root.backgroundColor
                border.color: Kirigami.Theme.disabledTextColor
                Accessible.role: Accessible.StaticText
                Accessible.name: KI18n.i18nc("@info:accessibility", "Color scheme preview")

                ColumnLayout {
                    id: preview

                    anchors.fill: parent
                    anchors.margins: Kirigami.Units.largeSpacing
                    spacing: Kirigami.Units.smallSpacing

                    Controls.Label {
                        Layout.fillWidth: true
                        text: KI18n.i18nc("@info color scheme preview. Keep the shell command syntax intact.", "user@host:~/Documents $ echo \"Hello, world\"")
                        color: root.foregroundColor
                        font.family: root.appSettings.fontFamily
                        font.features: root.appSettings.terminalFont.features
                        elide: Text.ElideRight
                    }

                    Controls.Label {
                        objectName: "schemePreviewBold"
                        Layout.fillWidth: true
                        text: KI18n.i18nc("@info color scheme preview", "Bold text")
                        color: root.boldForegroundColor.valid ? root.boldForegroundColor : root.foregroundColor
                        font.family: root.appSettings.fontFamily
                        font.features: root.appSettings.terminalFont.features
                        font.bold: true
                        elide: Text.ElideRight
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 8

                        Repeater {
                            model: root.ansi.length >= 16 ? 24 : 0

                            Controls.Label {
                                required property int index

                                objectName: "schemePreviewSample" + index
                                Layout.fillWidth: true
                                text: KI18n.i18nc("@info short color sample", "Aa")
                                color: index < 16 ? root.ansi[index] : root.faintColor("Color" + (index - 16), root.ansi[index - 16])
                                font.family: root.appSettings.fontFamily
                                font.features: root.appSettings.terminalFont.features
                                font.bold: index >= 8 && index < 16
                                Accessible.name: index < 8 ? root.colorNames[index] : index < 16 ? root.brightColorNames[index - 8] : root.faintColorNames[index - 16]
                            }
                        }
                    }
                }
            }

            Kirigami.FormLayout {
                id: colorForm

                Layout.fillWidth: true

                readonly property real colorColumnWidth: Math.max(Kirigami.Units.gridUnit * 3,
                                                                   normalHeading.implicitWidth,
                                                                   brightHeading.implicitWidth,
                                                                   faintHeading.implicitWidth)

                Controls.TextField {
                    id: nameField

                    objectName: "schemeNameField"
                    Kirigami.FormData.label: KI18n.i18nc("@label:textbox", "Name:")
                    Layout.fillWidth: true
                    maximumLength: 80

                    onActiveFocusChanged: if (activeFocus) root.revealControl(this)
                    onAccepted: root.save()
                }

                PaletteColorButton {
                    objectName: "schemeForegroundButton"
                    Kirigami.FormData.label: KI18n.i18nc("@label:color", "Text:")
                    Layout.preferredWidth: colorForm.colorColumnWidth
                    color: root.foregroundColor
                    dialogTitle: KI18n.i18nc("@title:window", "Text Color")
                    Accessible.name: KI18n.i18nc("@label:color", "Text")

                    onAccepted: color => root.foregroundColor = color
                }

                OptionalColorControl {
                    Kirigami.FormData.label: KI18n.i18nc("@label:color", "Bold text:")
                    colorId: "BoldForeground"
                    colorName: KI18n.i18nc("@label:color", "Bold Text")
                    normalColor: root.foregroundColor
                    customColor: root.boldForegroundColor

                    onAccepted: color => root.boldForegroundColor = color
                }

                FaintColorControl {
                    Kirigami.FormData.label: KI18n.i18nc("@label:color", "Faint text:")
                    group: "Foreground"
                    colorName: KI18n.i18nc("@label:color", "Faint Text")
                    normalColor: root.foregroundColor
	        }

		OptionalColorControl {
	            Kirigami.FormData.label: KI18n.i18nc("@label:color", "Selection Text:")
                    colorId: "SelectionForeground"
		    colorName: KI18n.i18nc("@label:color", "Selection Text")
		    normalColor: root.palette.highlightedText
                    customColor: root.selectionForegroundColor

                    onAccepted: color => root.selectionForegroundColor = color.valid ? color : root.palette.highlightedText
		}

                PaletteColorButton {
                    objectName: "schemeBackgroundButton"
                    Kirigami.FormData.label: KI18n.i18nc("@label:color", "Background:")
                    Layout.preferredWidth: colorForm.colorColumnWidth
                    color: root.backgroundColor
                    dialogTitle: KI18n.i18nc("@title:window", "Background Color")
                    Accessible.name: KI18n.i18nc("@label:color", "Background")

                    onAccepted: color => root.backgroundColor = color
	        }

	        OptionalColorControl {
	            Kirigami.FormData.label: KI18n.i18nc("@label:color", "Selection Background:")
                    colorId: "SelectionBackground"
		    colorName: KI18n.i18nc("@label:color", "Selection Background")
		    normalColor: root.palette.highlight
                    customColor: root.selectionBackgroundColor

                    onAccepted: color => root.selectionBackgroundColor = color.valid ? color : root.palette.highlight
		}

                FaintColorControl {
                    Kirigami.FormData.label: KI18n.i18nc("@label:color", "Faint background:")
                    group: "Background"
                    colorName: KI18n.i18nc("@label:color", "Faint Background")
                    normalColor: root.backgroundColor
                }

                OptionalColorControl {
                    Kirigami.FormData.label: KI18n.i18nc("@label:color", "Cursor:")
                    colorId: "Cursor"
                    colorName: KI18n.i18nc("@label:color", "Cursor")
                    normalColor: root.foregroundColor
                    customColor: root.cursorColor

                    onAccepted: color => root.cursorColor = color
                }

                OptionalColorControl {
                    Kirigami.FormData.label: KI18n.i18nc("@label:color", "Text under cursor:")
                    colorId: "CursorText"
                    colorName: KI18n.i18nc("@label:color", "Text Under Cursor")
                    normalColor: root.backgroundColor
                    customColor: root.cursorTextColor

                    onAccepted: color => root.cursorTextColor = color
                }

                Kirigami.Separator {
                    Kirigami.FormData.label: KI18n.i18nc("@title:group", "Terminal Colors")
                    Kirigami.FormData.isSection: true
                    Layout.fillWidth: true
                }

                RowLayout {
                    Layout.maximumWidth: implicitWidth
                    spacing: Kirigami.Units.largeSpacing

                    Controls.Label {
                        id: normalHeading

                        Layout.preferredWidth: colorForm.colorColumnWidth
                        horizontalAlignment: Text.AlignHCenter
                        text: KI18n.i18nc("@label:column", "Normal")
                    }

                    Controls.Label {
                        id: brightHeading

                        Layout.preferredWidth: colorForm.colorColumnWidth
                        horizontalAlignment: Text.AlignHCenter
                        text: KI18n.i18nc("@label:column", "Bright")
                    }

                    Controls.Label {
                        id: faintHeading

                        Layout.preferredWidth: colorForm.colorColumnWidth
                        horizontalAlignment: Text.AlignHCenter
                        text: KI18n.i18nc("@label:column", "Faint")
                    }
                }

                Repeater {
                    model: 8

                    AnsiColorRow {
                        required property int index

                        colorIndex: index
                    }
                }
            }

            Controls.CheckBox {
                objectName: "showExtendedAnsiColorsCheckBox"
                text: KI18n.i18nc("@option:check", "Edit extended ANSI colors (16–255)")
                visible: root.ansi.length >= 256
                checked: root.showExtendedAnsiColors
                onToggled: root.showExtendedAnsiColors = checked
            }

            GridLayout {
                objectName: "extendedAnsiColorsGrid"
                Layout.fillWidth: true
                columns: 8

                Repeater {
                    model: root.showExtendedAnsiColors && root.ansi.length >= 256 ? 240 : 0

                    PaletteColorButton {
                        required property int index

                        objectName: "schemeExtendedAnsiButton" + (index + 16)
                        color: root.ansi[index + 16]
                        dialogTitle: KI18n.i18nc("@title:window ANSI color index", "ANSI color %1", index + 16)
                        Accessible.name: dialogTitle

                        onAccepted: color => root.setAnsiColor(index + 16, color)
                    }
                }
            }
        }
    }
}
