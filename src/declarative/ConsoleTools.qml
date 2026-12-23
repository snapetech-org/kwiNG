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

    required property TabModel sessionModel
    readonly property bool mux: modeBox.currentValue === "tmux"
    readonly property bool available: sessionModel.consoleProviderAvailable(mux ? "tmux" : "serial")
    property string message: ""

    objectName: "consoleTools"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 32)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 20)
    title: KI18n.i18nc("@title:window", "Console Tools")

    onAboutToShow: {
        modeBox.currentIndex = 0;
        muxName.text = "";
        create.checked = false;
        deviceBox.model = sessionModel.serialDevices();
        deviceBox.currentIndex = -1;
        deviceField.clear();
        baud.value = 115200;
        message = "";
    }
    onClosed: {
        deviceBox.model = [];
        deviceField.clear();
        muxName.clear();
        message = "";
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        Controls.ComboBox {
            id: modeBox
            Layout.fillWidth: true
            textRole: "label"
            valueRole: "value"
            model: [
                {label: KI18n.i18nc("@item", "Persistent local tmux session"), value: "tmux"},
                {label: KI18n.i18nc("@item", "Linux serial console (picocom)"), value: "serial"}
            ]
            Accessible.name: KI18n.i18nc("@info:accessibility", "Console tool")
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: !dialog.available
                ? KI18n.i18nc("@info", "Install the selected provider locally to use this tool.")
                : dialog.mux
                    ? KI18n.i18nc("@info", "Attach a tmux session by its exact name. You can detach with tmux's prefix, then d. Closing a client tab does not kill a detached tmux server.")
                    : KI18n.i18nc("@info", "Open a serial device using picocom. Only recognized Linux serial devices are allowed. kwiNG does not change device permissions or request elevated access.")
        }

        Controls.TextField {
            id: muxName
            visible: dialog.mux
            Layout.fillWidth: true
            maximumLength: 64
            placeholderText: KI18n.i18nc("@info:placeholder", "tmux session name")
            Accessible.name: KI18n.i18nc("@info:accessibility", "tmux session name")
            enabled: dialog.available
        }
        Controls.CheckBox {
            id: create
            visible: dialog.mux
            Layout.fillWidth: true
            text: KI18n.i18nc("@option:check", "Create it if it does not exist")
        }

        RowLayout {
            visible: !dialog.mux
            Layout.fillWidth: true
            Controls.ComboBox {
                id: deviceBox
                Layout.fillWidth: true
                displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Detected serial devices…") : currentText
                Accessible.name: KI18n.i18nc("@info:accessibility", "Detected serial device")
                onActivated: deviceField.text = currentText
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Refresh")
                onClicked: {
                    deviceBox.model = dialog.sessionModel.serialDevices();
                    deviceBox.currentIndex = -1;
                }
            }
        }
        Controls.TextField {
            id: deviceField
            visible: !dialog.mux
            Layout.fillWidth: true
            placeholderText: KI18n.i18nc("@info:placeholder", "/dev/ttyUSB0 or /dev/serial/by-id/…")
            Accessible.name: KI18n.i18nc("@info:accessibility", "Serial device path")
        }
        RowLayout {
            visible: !dialog.mux
            Controls.Label { text: KI18n.i18nc("@label:spinbox", "Baud rate") }
            Controls.SpinBox {
                id: baud
                from: 50
                to: 4000000
                value: 115200
                stepSize: 9600
                editable: true
                Accessible.name: KI18n.i18nc("@info:accessibility", "Serial baud rate")
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            visible: dialog.message.length > 0
            text: dialog.message
            textFormat: Text.PlainText
        }
        Item { Layout.fillHeight: true }
    }

    footer: Controls.DialogButtonBox {
        Controls.Button {
            text: KI18n.i18nc("@action:button", "Cancel")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.RejectRole
        }
        Controls.Button {
            text: dialog.mux ? KI18n.i18nc("@action:button", "Open tmux Client") : KI18n.i18nc("@action:button", "Open Serial Console")
            enabled: dialog.available && (dialog.mux ? muxName.text.trim().length > 0 : deviceField.text.trim().length > 0)
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            onClicked: {
                const ok = dialog.mux ? dialog.sessionModel.openMux(muxName.text.trim(), create.checked) : dialog.sessionModel.openSerial(deviceField.text.trim(), baud.value);
                if (ok) {
                    dialog.close();
                } else {
                    dialog.message = KI18n.i18nc("@info", "Could not open the console. Check the provider, name, or serial device access.");
                }
            }
        }
    }
}
