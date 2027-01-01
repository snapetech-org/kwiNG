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
    id: root

    required property AppSettings appSettings
    required property ColorSchemeModel terminalPalettes

    objectName: "colorSchemeBrowser"
    property string searchText: ""
    property string selectedId: ""
    property bool schemeApplied: false
    signal browseOnlineRequested()
    readonly property var filteredSchemes: {
        const query = root.searchText.trim().toLocaleLowerCase();
        const recent = root.appSettings.recentColorSchemes;
        const entries = root.terminalPalettes.entries.filter(entry => !query || entry.name.toLocaleLowerCase().includes(query));
        return entries.sort((left, right) => {
            const leftRecent = recent.indexOf(left.id);
            const rightRecent = recent.indexOf(right.id);
            if (leftRecent >= 0 || rightRecent >= 0) {
                if (leftRecent < 0) return 1;
                if (rightRecent < 0) return -1;
                if (leftRecent !== rightRecent) return leftRecent - rightRecent;
            }
            return left.name.localeCompare(right.name);
        });
    }
    readonly property var previewData: root.selectedId ? root.terminalPalettes.schemeData(root.selectedId) : ({})
    readonly property bool selectedIsVisible: root.filteredSchemes.some(entry => entry.id === root.selectedId)

    function selectScheme(id: string): void {
        root.selectedId = id;
        root.appSettings.previewColorScheme = id;
    }

    function restorePreview(): void {
        root.appSettings.previewColorScheme = "";
    }

    parent: Controls.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(Kirigami.Units.gridUnit * 42, parent.width - 2 * margins)
    height: Math.min(Kirigami.Units.gridUnit * 36, parent.height - 2 * margins)
    padding: 0

    title: KI18n.i18nc("@title:window", "Browse Color Schemes")
    modal: true
    focus: true
    closePolicy: Controls.Popup.CloseOnEscape

    onOpened: {
        root.schemeApplied = false;
        root.selectedId = root.appSettings.activeColorScheme;
        root.appSettings.previewColorScheme = root.selectedId;
        searchField.forceActiveFocus(Qt.PopupFocusReason);
    }
    onClosed: {
        if (!root.schemeApplied) root.restorePreview();
    }
    onRejected: {
        root.restorePreview();
        root.terminalPalettes.clearError();
    }
    onAccepted: {
        if (!root.appSettings.applyColorSchemePreview()) {
            root.restorePreview();
            return;
        }
        root.schemeApplied = true;
        root.appSettings.saveChanges();
        root.appSettings.rememberColorScheme(root.selectedId);
        root.terminalPalettes.clearError();
    }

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

            onAccepted: root.accept()
            onRejected: root.reject()

            Controls.Button {
                objectName: "applyColorSchemePreviewButton"
                text: KI18n.i18nc("@action:button", "Apply Scheme")
                icon.name: "dialog-ok-apply"
                enabled: root.selectedIsVisible && root.appSettings.canApplyColorSchemePreview
                Accessible.description: enabled ? "" : KI18n.i18nc("@info:accessibility", "Choose a color scheme and make sure appearance settings are not locked.")
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.AcceptRole
            }
        }
    }

    contentItem: Kirigami.ScrollablePage {
        padding: Kirigami.Units.largeSpacing

        ColumnLayout {
            spacing: Kirigami.Units.largeSpacing

            RowLayout {
                Layout.fillWidth: true

                Controls.TextField {
                    id: searchField

                    objectName: "colorSchemeSearchField"
                    Layout.fillWidth: true
                    placeholderText: KI18n.i18nc("@label:textbox", "Search color schemes")
                    Accessible.name: placeholderText
                    onTextChanged: root.searchText = text
                }

                Controls.Button {
                    objectName: "browseOnlineColorSchemesButton"
                    text: KI18n.i18nc("@action:button", "Browse Online…")
                    icon.name: "download"
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Search the online theme catalog and review one color scheme before importing it.")
                    onClicked: root.browseOnlineRequested()
                }
            }

            ListView {
                id: schemeList

                objectName: "colorSchemeBrowserList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: Kirigami.Units.gridUnit * 9
                clip: true
                model: root.filteredSchemes
                currentIndex: root.filteredSchemes.findIndex(entry => entry.id === root.selectedId)
                Accessible.name: KI18n.i18nc("@list", "Available color schemes")

                delegate: Controls.ItemDelegate {
                    id: schemeDelegate

                    required property var modelData
                    required property int index

                    width: schemeList.width
                    highlighted: modelData.id === root.selectedId
                    Accessible.name: modelData.name + (root.appSettings.recentColorSchemes.includes(modelData.id)
                        ? KI18n.i18nc("@info:accessibility", ", recently used") : "")
                    onClicked: root.selectScheme(modelData.id)

                    contentItem: RowLayout {
                        spacing: Kirigami.Units.largeSpacing

                        Row {
                            spacing: 2

                            Repeater {
                                model: {
                                    const data = root.terminalPalettes.schemeData(schemeDelegate.modelData.id);
                                    return [data.background, data.ansi?.[1], data.ansi?.[2], data.ansi?.[4], data.foreground];
                                }

                                Rectangle {
                                    required property color modelData

                                    width: Kirigami.Units.gridUnit * 0.9
                                    height: Kirigami.Units.gridUnit * 0.9
                                    color: modelData
                                    border.color: Kirigami.Theme.disabledTextColor
                                    Accessible.ignored: true
                                }
                            }
                        }

                        Controls.Label {
                            Layout.fillWidth: true
                            text: schemeDelegate.modelData.name
                            elide: Text.ElideRight
                        }

                        Controls.Label {
                            visible: root.appSettings.recentColorSchemes.includes(schemeDelegate.modelData.id)
                            text: KI18n.i18nc("@info", "Recent")
                            opacity: 0.75
                        }
                    }
                }

                Controls.Label {
                    anchors.centerIn: parent
                    visible: schemeList.count === 0
                    text: KI18n.i18nc("@info", "No color schemes match this search.")
                    wrapMode: Text.Wrap
                }
            }

            Rectangle {
                objectName: "colorSchemeBrowserPreview"
                Layout.fillWidth: true
                implicitHeight: previewContent.implicitHeight + Kirigami.Units.largeSpacing * 2
                color: root.previewData.background ?? Kirigami.Theme.backgroundColor
                border.color: Kirigami.Theme.disabledTextColor
                Accessible.role: Accessible.StaticText
                Accessible.name: KI18n.i18nc("@info:accessibility", "Live terminal color preview for %1", root.previewData.name ?? "")

                ColumnLayout {
                    id: previewContent

                    anchors.fill: parent
                    anchors.margins: Kirigami.Units.largeSpacing
                    spacing: Kirigami.Units.smallSpacing

                    Controls.Label {
                        Layout.fillWidth: true
                        text: KI18n.i18nc("@info color scheme preview. Keep the shell command syntax intact.", "user@host:~/project $ git status --short")
                        color: root.previewData.foreground ?? Kirigami.Theme.textColor
                        font.family: root.appSettings.fontFamily
                        font.features: root.appSettings.terminalFont.features
                        elide: Text.ElideRight
                    }

                    Controls.Label {
                        Layout.fillWidth: true
                        text: KI18n.i18nc("@info color scheme preview", "Changes preview in your terminal windows. Cancel restores the previous scheme.")
                        color: root.previewData.foreground ?? Kirigami.Theme.textColor
                        opacity: 0.8
                        wrapMode: Text.Wrap
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 8

                        Repeater {
                            model: root.previewData.ansi ?? []

                            Rectangle {
                                required property color modelData
                                required property int index

                                Layout.fillWidth: true
                                Layout.preferredHeight: Kirigami.Units.gridUnit * 0.8
                                color: modelData
                                border.color: Kirigami.Theme.disabledTextColor
                                Accessible.name: KI18n.i18nc("@info:accessibility", "ANSI color %1", index + 1)
                            }
                        }
                    }
                }
            }
        }
    }
}
