// SPDX-FileCopyrightText: 2019-2020 Jonah Brüchert <jbb@kaidan.im>
// SPDX-FileCopyrightText: 2021 Devin Lin <espidev@gmail.com>
//
// SPDX-License-Identifier: GPL-2.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as Controls
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing.terminal as TerminalComponents

Controls.ToolBar {
    id: root

    property TerminalComponents.TerminalView terminal
    Accessible.name: i18n("Terminal key toolbar")
    Accessible.description: terminal
        ? i18nc("@info:accessibility", "Send common keys to the active terminal.")
        : i18nc("@info:accessibility", "Open a terminal tab before sending keys.")

    contentItem: RowLayout {
        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: keys.implicitHeight
            contentHeight: availableHeight
            clip: true
            Controls.ScrollBar.vertical.policy: Controls.ScrollBar.AlwaysOff

            Row {
                id: keys
                spacing: Kirigami.Units.smallSpacing

                Repeater {
                    model: [
                        {label: i18nc("Escape key", "Esc"), accessibleLabel: i18nc("@info:accessibility", "Escape"), key: Qt.Key_Escape},
                        {label: i18nc("Tab key", "Tab"), accessibleLabel: i18nc("@info:accessibility", "Tab"), key: Qt.Key_Tab},
                        {label: "←", accessibleLabel: i18nc("@info:accessibility", "Left arrow"), key: Qt.Key_Left, repeat: true},
                        {label: "↑", accessibleLabel: i18nc("@info:accessibility", "Up arrow"), key: Qt.Key_Up, repeat: true},
                        {label: "↓", accessibleLabel: i18nc("@info:accessibility", "Down arrow"), key: Qt.Key_Down, repeat: true},
                        {label: "→", accessibleLabel: i18nc("@info:accessibility", "Right arrow"), key: Qt.Key_Right, repeat: true},
                        {label: "|", accessibleLabel: i18nc("@info:accessibility", "Vertical bar character"), key: Qt.Key_Bar, text: "|"},
                        {label: "~", accessibleLabel: i18nc("@info:accessibility", "Tilde character"), key: Qt.Key_AsciiTilde, text: "~"},
                        {label: i18nc("Keyboard shortcut", "Ctrl+C"), accessibleLabel: i18nc("@info:accessibility", "Control+C"), key: Qt.Key_C, modifiers: Qt.ControlModifier},
                        {label: i18nc("Keyboard shortcut", "Ctrl+D"), accessibleLabel: i18nc("@info:accessibility", "Control+D"), key: Qt.Key_D, modifiers: Qt.ControlModifier},
                    ]
                    delegate: Controls.ToolButton {
                        Kirigami.MnemonicData.enabled: false
                        required property var modelData

                        enabled: root.terminal !== null
                        text: modelData.label
                        autoRepeat: modelData.repeat ?? false
                        focusPolicy: Qt.TabFocus
                        Accessible.name: modelData.accessibleLabel
                        Accessible.description: enabled
                            ? i18nc("@info:accessibility", "Send this key to the active terminal.")
                            : i18nc("@info:accessibility", "Open a terminal tab before sending keys.")
                        Controls.ToolTip.text: modelData.accessibleLabel
                        Controls.ToolTip.visible: hovered || activeFocus
                        Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
                        implicitWidth: Math.max(implicitContentWidth + 2 * Kirigami.Units.smallSpacing, 2 * Kirigami.Units.gridUnit)
                        implicitHeight: 2 * Kirigami.Units.gridUnit
                        onClicked: root.terminal?.sendKey(modelData.key, modelData.modifiers ?? Qt.NoModifier, modelData.text ?? "")
                    }
                }
            }
        }

        Controls.ToolButton {
            Kirigami.MnemonicData.enabled: false
            enabled: root.terminal !== null
            focusPolicy: Qt.TabFocus
            icon.name: "input-keyboard-virtual"
            text: i18n("Toggle Virtual Keyboard")
            display: Controls.AbstractButton.IconOnly
            Accessible.name: text
            Accessible.description: enabled
                ? i18nc("@info:accessibility", "Show or hide the virtual keyboard.")
                : i18nc("@info:accessibility", "Open a terminal tab before showing the virtual keyboard.")
            Controls.ToolTip.text: text
            Controls.ToolTip.visible: hovered || activeFocus
            Controls.ToolTip.delay: Kirigami.Units.toolTipDelay

            onClicked: {
                if (Qt.inputMethod.visible) {
                    Qt.inputMethod.hide();
                } else {
                    root.terminal.forceActiveFocus();
                    Qt.inputMethod.show();
                }
            }
        }
    }
}
