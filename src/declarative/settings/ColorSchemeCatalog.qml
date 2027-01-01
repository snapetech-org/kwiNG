// SPDX-FileCopyrightText: 2027 SnapeTech contributors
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

    required property ColorSchemeModel terminalPalettes
    property string searchText: ""
    property string selectedPath: ""

    readonly property var filteredThemes: {
        const query = root.searchText.trim().toLocaleLowerCase();
        return root.terminalPalettes.remoteThemes.filter(theme => !query || theme.name.toLocaleLowerCase().includes(query));
    }
    readonly property bool selectedIsVisible: root.filteredThemes.some(theme => theme.path === root.selectedPath)

    objectName: "colorSchemeCatalog"
    parent: Controls.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(Kirigami.Units.gridUnit * 38, parent.width - 2 * margins)
    height: Math.min(Kirigami.Units.gridUnit * 32, parent.height - 2 * margins)
    padding: 0
    title: KI18n.i18nc("@title:window", "Online Color Schemes")
    modal: true
    focus: true
    closePolicy: Controls.Popup.CloseOnEscape

    onOpened: {
        root.searchText = "";
        root.selectedPath = "";
        root.terminalPalettes.loadRemoteThemeCatalog(false);
        searchField.forceActiveFocus(Qt.PopupFocusReason);
    }
    onClosed: {
        if (root.terminalPalettes.remoteThemeDownloading) root.terminalPalettes.cancelRemoteThemeDownload();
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
            onRejected: root.reject()

            Controls.Button {
                objectName: "reviewOnlineColorSchemeButton"
                text: root.terminalPalettes.remoteThemeDownloading
                    ? KI18n.i18nc("@action:button", "Downloading…")
                    : KI18n.i18nc("@action:button", "Review Color Scheme")
                icon.name: root.terminalPalettes.remoteThemeDownloading ? "content-loading" : "document-import"
                enabled: root.selectedIsVisible && !root.terminalPalettes.remoteCatalogLoading && !root.terminalPalettes.remoteThemeDownloading
                Accessible.description: enabled
                    ? KI18n.i18nc("@info:accessibility", "Download the selected color scheme and review its color values before importing.")
                    : KI18n.i18nc("@info:accessibility", "Choose a catalog entry after the catalog has loaded.")
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.AcceptRole
                onClicked: root.terminalPalettes.downloadRemoteTheme(root.selectedPath)
            }
        }
    }

    contentItem: Kirigami.ScrollablePage {
        padding: Kirigami.Units.largeSpacing

        ColumnLayout {
            spacing: Kirigami.Units.largeSpacing

            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Browse the public iTerm2 Color Schemes catalog. A selected file is downloaded only after you request review; kwiNG reads its allowlisted color values and ignores other settings.")
                wrapMode: Text.WordWrap
            }

            RowLayout {
                Layout.fillWidth: true

                Controls.TextField {
                    id: searchField
                    objectName: "onlineColorSchemeSearchField"
                    Layout.fillWidth: true
                    placeholderText: KI18n.i18nc("@label:textbox", "Search online color schemes")
                    Accessible.name: placeholderText
                    onTextChanged: root.searchText = text
                }

                Controls.Button {
                    objectName: "refreshOnlineColorSchemeCatalogButton"
                    text: KI18n.i18nc("@action:button", "Refresh")
                    icon.name: "view-refresh"
                    enabled: !root.terminalPalettes.remoteCatalogLoading && !root.terminalPalettes.remoteThemeDownloading
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Fetch the latest catalog listing from the public theme repository.")
                    onClicked: root.terminalPalettes.loadRemoteThemeCatalog(true)
                }
            }

            Controls.Label {
                Layout.fillWidth: true
                visible: root.terminalPalettes.remoteCatalogLoading
                text: KI18n.i18nc("@info", "Loading the online theme catalog…")
                Accessible.role: Accessible.StatusBar
            }

            ListView {
                id: themeList
                objectName: "onlineColorSchemeList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: Kirigami.Units.gridUnit * 8
                clip: true
                model: root.filteredThemes
                currentIndex: root.filteredThemes.findIndex(theme => theme.path === root.selectedPath)
                Accessible.name: KI18n.i18nc("@list", "Online color schemes")

                delegate: Controls.ItemDelegate {
                    id: themeDelegate
                    required property var modelData
                    width: themeList.width
                    highlighted: modelData.path === root.selectedPath
                    Accessible.name: modelData.name
                    onClicked: root.selectedPath = modelData.path
                    contentItem: RowLayout {
                        Controls.Label {
                            Layout.fillWidth: true
                            text: themeDelegate.modelData.name
                            elide: Text.ElideRight
                        }
                        Controls.Label {
                            text: themeDelegate.modelData.path
                            opacity: 0.7
                            elide: Text.ElideMiddle
                        }
                    }
                }

                Controls.Label {
                    anchors.centerIn: parent
                    visible: themeList.count === 0 && !root.terminalPalettes.remoteCatalogLoading
                    text: root.searchText.length > 0
                        ? KI18n.i18nc("@info", "No online color schemes match this search.")
                        : KI18n.i18nc("@info", "The online catalog is empty.")
                    wrapMode: Text.Wrap
                }
            }

            Kirigami.InlineMessage {
                Layout.fillWidth: true
                visible: root.terminalPalettes.remoteCatalogError.length > 0
                text: root.terminalPalettes.remoteCatalogError
                type: Kirigami.MessageType.Error
            }

            Kirigami.InlineMessage {
                Layout.fillWidth: true
                visible: root.terminalPalettes.remoteThemeError.length > 0
                text: root.terminalPalettes.remoteThemeError
                type: Kirigami.MessageType.Error
            }
        }
    }
}
