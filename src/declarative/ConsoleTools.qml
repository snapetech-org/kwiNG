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
    readonly property bool serial: modeBox.currentValue === "serial"
    readonly property bool telnet: modeBox.currentValue === "telnet"
    readonly property bool available: sessionModel.consoleProviderAvailable(modeBox.currentValue ?? "")
    property var devices: []
    property var profiles: []
    property var loadedProfile: null

    function refreshProfiles(): void {
        profiles = sessionModel.serialProfiles();
        profileBox.currentIndex = -1;
        loadedProfile = null;
    }

    function loadProfile(index: int): void {
        const profile = profiles[index];
        if (!profile) return;
        loadedProfile = profile;
        profileName.text = profile.name;
        baud.value = profile.baud;
        dataBits.currentIndex = profile.dataBits - 5;
        stopBits.currentIndex = profile.stopBits - 1;
        parity.currentIndex = parity.indexOfValue(profile.parity);
        flow.currentIndex = flow.indexOfValue(profile.flow);
        message = KI18n.i18nc("@info", "Framing loaded. Choose and review a serial device before connecting.");
    }

    function saveProfile(): void {
        const name = profileName.text.trim();
        const revision = loadedProfile?.name === name ? loadedProfile.revision : "";
        const ok = sessionModel.saveSerialProfile(name, baud.value, dataBits.currentIndex + 5,
            stopBits.currentIndex + 1, parity.currentValue, flow.currentValue, revision);
        if (ok) {
            refreshProfiles();
            profileName.clear();
            message = KI18n.i18nc("@info", "Saved framing profile. No device or connection was saved.");
        } else {
            message = KI18n.i18nc("@info", "Could not save. Check the name, or refresh and review the existing profile before replacing it.");
        }
    }

    function announceStatus(text: string): void {
        if (visible && text.length > 0) Accessible.announce(text, Accessible.Polite);
    }

    ConsoleProbe {
        id: probe
        onChanged: dialog.announceStatus(message)
    }

    function refreshDevices(): void {
        const current = sessionModel.serialDevices();
        if (current.join("\n") !== devices.join("\n")) {
            devices = current;
            deviceBox.currentIndex = devices.indexOf(deviceField.text);
        }
    }
    Timer {
        interval: 2000
        repeat: true
        running: dialog.visible && dialog.serial
        onTriggered: dialog.refreshDevices()
    }
    property string message: ""
    onMessageChanged: announceStatus(message)

    objectName: "consoleTools"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 37)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 29)
    title: KI18n.i18nc("@title:window", "Console Tools")

    onAboutToShow: {
        modeBox.currentIndex = 0;
        muxName.text = "";
        create.checked = false;
        devices = sessionModel.serialDevices();
        deviceBox.currentIndex = -1;
        deviceField.clear();
        refreshProfiles();
        profileName.clear();
        baud.value = 115200;
        dataBits.currentIndex = 3;
        stopBits.currentIndex = 0;
        parity.currentIndex = 0;
        flow.currentIndex = 0;
        telnetHost.clear();
        telnetPort.value = 23;
        consent.checked = false;
        message = "";
    }
    onClosed: {
        devices = [];
        probe.cancel();
        telnetHost.clear();
        consent.checked = false;
        deviceField.clear();
        profiles = [];
        loadedProfile = null;
        profileBox.currentIndex = -1;
        profileName.clear();
        muxName.clear();
        message = "";
    }

    contentItem: Controls.ScrollView {
        id: scroll
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth
            spacing: Kirigami.Units.smallSpacing

            Controls.ComboBox {
                id: modeBox
                objectName: "consoleMode"
                Layout.fillWidth: true
                textRole: "label"
                valueRole: "value"
                model: [
                    {label: KI18n.i18nc("@item", "Persistent local tmux session"), value: "tmux"},
                    {label: KI18n.i18nc("@item", "Serial console (%1)",dialog.sessionModel.serialProvider()||KI18n.i18nc("@item","unavailable")), value: "serial"},
                    {label: KI18n.i18nc("@item", "Legacy Telnet (unencrypted)"), value: "telnet"}
                ]
                Accessible.name: KI18n.i18nc("@info:accessibility", "Console tool")
                onActivated: {
                    dialog.message = "";
                    consent.checked = false;
                    if (!dialog.mux) probe.cancel();
                    if (dialog.serial) dialog.refreshDevices();
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: !dialog.available
                    ? KI18n.i18nc("@info", "Install the selected provider locally to use this tool.")
                    : dialog.mux
                        ? KI18n.i18nc("@info", "Attach a tmux session by its exact name. You can detach with tmux's prefix, then d. Closing a client tab does not kill a detached tmux server.")
                        : dialog.serial
                            ? (dialog.sessionModel.serialProvider()==="plink"?KI18n.i18nc("@info","Open a detected Windows COM port using installed Plink with the selected framing. Close other applications using the port first."):KI18n.i18nc("@info", "Open a recognized serial device using picocom with the selected framing. kwiNG uses existing permissions. Ctrl+A then Ctrl+H shows picocom commands."))
                            : KI18n.i18nc("@info", "Telnet sends data without encryption. Use SSH whenever possible; do not send passwords or sensitive data over an untrusted network.")
            }

            RowLayout {
                visible: dialog.mux
                Layout.fillWidth: true
                Controls.ComboBox {
                    id: muxSessions
                    Layout.fillWidth: true
                    model: probe.sessions
                    textRole: "name"
                    displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Discover local sessions…")
                        : KI18n.i18nc("@info", "%1 · %2 window(s) · %3 attached", currentText, probe.sessions[currentIndex]?.windows ?? 0, probe.sessions[currentIndex]?.attached ?? 0)
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Discovered tmux sessions")
                    onActivated: {
                        muxName.text = currentText;
                        create.checked = false;
                    }
                }
                Controls.Button {
                    text: probe.busy ? KI18n.i18nc("@info", "Discovering…") : KI18n.i18nc("@action:button", "Discover")
                    enabled: dialog.available && !probe.busy
                    onClicked: {
                        muxSessions.currentIndex = -1;
                        probe.discoverTmux();
                    }
                }
            }
            Controls.Label {
                visible: dialog.mux && probe.message.length > 0
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: probe.message
                Accessible.role: Accessible.StatusBar
                Accessible.name: text
                onTextChanged: if (visible && text.length > 0) Accessible.announce(text, Accessible.Polite)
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
                visible: dialog.serial
                Layout.fillWidth: true
                Controls.ComboBox {
                    id: profileBox
                    Layout.fillWidth: true
                    model: dialog.profiles
                    textRole: "name"
                    displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Load saved framing…") : currentText
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Saved serial framing profile")
                    onActivated: dialog.loadProfile(currentIndex)
                }
                Controls.ToolButton {
                    text: KI18n.i18nc("@action:button", "Refresh profiles")
                    icon.name: "view-refresh"
                    display: Controls.AbstractButton.IconOnly
                    Accessible.name: text
                    Controls.ToolTip.visible: hovered || activeFocus
                    Controls.ToolTip.text: text
                    onClicked: {
                        dialog.refreshProfiles();
                        profileName.clear();
                    }
                }
                Controls.ToolButton {
                    text: KI18n.i18nc("@action:button", "Remove selected framing profile")
                    icon.name: "edit-delete"
                    display: Controls.AbstractButton.IconOnly
                    enabled: !!dialog.loadedProfile
                    Accessible.name: text
                    Accessible.description: enabled ? "" : KI18n.i18nc("@info", "Load a saved framing profile before removing it.")
                    Controls.ToolTip.visible: hovered || activeFocus
                    Controls.ToolTip.text: text
                    onClicked: {
                        const ok = dialog.sessionModel.removeSerialProfile(dialog.loadedProfile.name, dialog.loadedProfile.revision);
                        dialog.refreshProfiles();
                        profileName.clear();
                        dialog.message = ok ? KI18n.i18nc("@info", "Framing profile removed.")
                            : KI18n.i18nc("@info", "Profile changed or could not be removed. Review the refreshed list.");
                    }
                }
            }
            RowLayout {
                visible: dialog.serial
                Layout.fillWidth: true
                Controls.ComboBox {
                    id: deviceBox
                    Layout.fillWidth: true
                    model: dialog.devices
                    displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Detected serial devices…") : currentText
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Detected serial device")
                    onActivated: deviceField.text = currentText
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Refresh")
                    onClicked: dialog.refreshDevices()
                }
            }
            Controls.TextField {
                id: deviceField
                objectName: "serialDevice"
                visible: dialog.serial
                Layout.fillWidth: true
                placeholderText: dialog.sessionModel.serialProvider()==="plink"?"COM3":Qt.platform.os==="osx"?"/dev/cu.usbserial-…":KI18n.i18nc("@info:placeholder", "/dev/ttyUSB0 or /dev/serial/by-id/…")
                Accessible.name: KI18n.i18nc("@info:accessibility", "Serial device path")
            }
            RowLayout {
                visible: dialog.serial
                Controls.Label { text: KI18n.i18nc("@label:spinbox", "Baud rate") }
                Controls.SpinBox {
                    id: baud
                    objectName: "serialBaud"
                    from: 50
                    to: 4000000
                    value: 115200
                    stepSize: 9600
                    editable: true
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Serial baud rate")
                }
            }
            RowLayout {
                visible: dialog.serial
                Layout.fillWidth: true
                Controls.Label { text: KI18n.i18nc("@label", "Data bits") }
                Controls.ComboBox {
                    id: dataBits
                    model: ["5", "6", "7", "8"]
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Data bits")
                }
                Controls.Label { text: KI18n.i18nc("@label", "Stop bits") }
                Controls.ComboBox {
                    id: stopBits
                    model: ["1", "2"]
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Stop bits")
                }
                Item { Layout.fillWidth: true }
            }
            RowLayout {
                visible: dialog.serial
                Layout.fillWidth: true
                Controls.Label { text: KI18n.i18nc("@label", "Parity") }
                Controls.ComboBox {
                    id: parity
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [{label: KI18n.i18nc("@item", "None"), value: "n"}, {label: KI18n.i18nc("@item", "Even"), value: "e"}, {label: KI18n.i18nc("@item", "Odd"), value: "o"}]
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Serial parity")
                }
                Controls.Label { text: KI18n.i18nc("@label", "Flow") }
                Controls.ComboBox {
                    id: flow
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [{label: KI18n.i18nc("@item", "None"), value: "n"}, {label: KI18n.i18nc("@item", "RTS/CTS"), value: "h"}, {label: KI18n.i18nc("@item", "XON/XOFF"), value: "x"}]
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Serial flow control")
                }
            }
            RowLayout {
                visible: dialog.serial
                Layout.fillWidth: true
                Controls.TextField {
                    id: profileName
                    Layout.fillWidth: true
                    maximumLength: 100
                    placeholderText: KI18n.i18nc("@info:placeholder", "Name this framing profile")
                    Accessible.name: placeholderText
                }
                Controls.Button {
                    text: dialog.loadedProfile?.name === profileName.text.trim()
                        ? KI18n.i18nc("@action:button", "Update Profile") : KI18n.i18nc("@action:button", "Save New Profile")
                    enabled: profileName.text.trim().length > 0
                    onClicked: dialog.saveProfile()
                }
            }
            Controls.Label {
                visible: dialog.serial
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "Save framing only (baud, data, stop, parity and flow). Devices are always selected separately.")
            }
            RowLayout {
                visible: dialog.telnet
                Layout.fillWidth: true
                Controls.TextField {
                    id: telnetHost
                    Layout.fillWidth: true
                    maximumLength: 255
                    placeholderText: KI18n.i18nc("@info:placeholder", "Host or address")
                    Accessible.name: placeholderText
                    onTextEdited: consent.checked = false
                }
                Controls.SpinBox {
                    id: telnetPort
                    from: 1
                    to: 65535
                    value: 23
                    editable: true
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Telnet port")
                    onValueModified: consent.checked = false
                }
            }
            Controls.CheckBox {
                id: consent
                visible: dialog.telnet
                Layout.fillWidth: true
                text: KI18n.i18nc("@option:check", "I intend to open this unencrypted connection")
            }
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                visible: dialog.message.length > 0
                text: dialog.message
                textFormat: Text.PlainText
                Accessible.role: Accessible.StatusBar
                Accessible.name: text
                onTextChanged: if (visible && text.length > 0) Accessible.announce(text, Accessible.Polite)
            }
        }
    }

    footer: Controls.DialogButtonBox {
        Controls.Button {
            text: KI18n.i18nc("@action:button", "Cancel")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.RejectRole
        }
        Controls.Button {
            text: dialog.mux ? KI18n.i18nc("@action:button", "Open tmux Client")
                : dialog.serial ? KI18n.i18nc("@action:button", "Open Serial Console") : KI18n.i18nc("@action:button", "Open Telnet Console")
            enabled: dialog.available && (dialog.mux ? muxName.text.trim().length > 0
                : dialog.serial ? deviceField.text.trim().length > 0 : telnetHost.text.trim().length > 0 && consent.checked)
            Accessible.description: !dialog.available
                ? KI18n.i18nc("@info", "Install the selected console provider locally first.")
                : dialog.mux && muxName.text.trim().length === 0
                    ? KI18n.i18nc("@info", "Enter an exact tmux session name.")
                    : dialog.serial && deviceField.text.trim().length === 0
                        ? KI18n.i18nc("@info", "Choose or enter a serial device.")
                        : dialog.telnet && telnetHost.text.trim().length === 0
                            ? KI18n.i18nc("@info", "Enter a Telnet host.")
                            : dialog.telnet && !consent.checked
                                ? KI18n.i18nc("@info", "Review the warning and confirm before opening this unencrypted connection.") : ""
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            onClicked: {
                const ok = dialog.mux ? dialog.sessionModel.openMux(muxName.text.trim(), create.checked)
                    : dialog.serial ? dialog.sessionModel.openSerial(deviceField.text.trim(), baud.value, dataBits.currentIndex + 5, stopBits.currentIndex + 1, parity.currentValue, flow.currentValue)
                    : dialog.sessionModel.openTelnet(telnetHost.text.trim(), telnetPort.value, consent.checked);
                if (ok) {
                    dialog.close();
                } else {
                    dialog.message = KI18n.i18nc("@info", "Could not open the console. Check the provider, name, or serial device access.");
                }
            }
        }
    }
}
