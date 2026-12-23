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
                        {label: i18nc("Escape key", "Esc"), key: Qt.Key_Escape},
                        {label: i18nc("Tab key", "Tab"), key: Qt.Key_Tab},
                        {label: "←", key: Qt.Key_Left, repeat: true},
                        {label: "↑", key: Qt.Key_Up, repeat: true},
                        {label: "↓", key: Qt.Key_Down, repeat: true},
                        {label: "→", key: Qt.Key_Right, repeat: true},
                        {label: "|", key: Qt.Key_Bar, text: "|"},
                        {label: "~", key: Qt.Key_AsciiTilde, text: "~"},
                        {label: i18nc("Keyboard shortcut", "Ctrl+C"), key: Qt.Key_C, modifiers: Qt.ControlModifier},
                        {label: i18nc("Keyboard shortcut", "Ctrl+D"), key: Qt.Key_D, modifiers: Qt.ControlModifier},
                    ]
                    delegate: Controls.ToolButton {
                        required property var modelData

                        enabled: root.terminal !== null
                        text: modelData.label
                        autoRepeat: modelData.repeat ?? false
                        focusPolicy: Qt.TabFocus
                        implicitWidth: Math.max(implicitContentWidth + 2 * Kirigami.Units.smallSpacing, 2 * Kirigami.Units.gridUnit)
                        implicitHeight: 2 * Kirigami.Units.gridUnit
                        onClicked: root.terminal?.sendKey(modelData.key, modelData.modifiers ?? Qt.NoModifier, modelData.text ?? "")
                    }
                }
            }
        }

        Controls.ToolButton {
            enabled: root.terminal !== null
            focusPolicy: Qt.TabFocus
            icon.name: "input-keyboard-virtual"
            text: i18n("Toggle Virtual Keyboard")
            display: Controls.AbstractButton.IconOnly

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
