// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import org.kde.kirigami.delegates as KirigamiDelegates
import io.github.snapetech_org.kwing

Controls.Dialog {
    id: dialog

    required property TabModel sessionModel
    property var results: ({})
    property string initialQuery: ""
    signal paneChosen(string paneId, string query)

    objectName: "paneHistorySearch"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 40)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 27)
    title: KI18n.i18nc("@title:window", "Find Across Panes")

    function refresh(): void {
        results = sessionModel.searchPaneHistory(queryField.text, caseSensitive.checked, wholeWord.checked);
    }

    onAboutToShow: {
        queryField.text = initialQuery;
        results = ({});
    }
    onOpened: {
        queryField.forceActiveFocus();
        queryField.selectAll();
        if (queryField.text.length > 0)
            refresh();
    }
    onClosed: {
        results = ({});
        queryField.clear();
        initialQuery = "";
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Search a recent snapshot (up to 256 rows and 128 KiB per pane, at most 16 panes in this window). Private and full-screen panes are excluded. Use the normal Find bar for deeper history.")
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: queryField
                objectName: "paneHistoryQuery"
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "Search recent output…")
                maximumLength: 256
                Accessible.name: KI18n.i18nc("@label:textbox", "Find across panes")
                onTextEdited: dialog.results = ({})
                onAccepted: dialog.refresh()
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Search")
                icon.name: "edit-find"
                enabled: queryField.text.length > 0
                onClicked: dialog.refresh()
            }
        }

        RowLayout {
            Controls.CheckBox {
                id: caseSensitive
                text: KI18n.i18nc("@option:check", "Match case")
                onToggled: dialog.results = ({})
            }
            Controls.CheckBox {
                id: wholeWord
                text: KI18n.i18nc("@option:check", "Whole word")
                onToggled: dialog.results = ({})
            }
        }

        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: dialog.results.valid
                ? KI18n.i18nc("@info", "%1 matching panes · %2 searched · %3 excluded", dialog.results.hits.length,
                    dialog.results.searched, dialog.results.excluded) + (dialog.results.limited ? KI18n.i18nc("@info", " · Some output was not sampled") : "")
                : KI18n.i18nc("@info", "Enter literal text and choose Search. Results remain here only until you close this dialog.")
        }

        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            ListView {
                clip: true
                model: dialog.results.hits ?? []
                delegate: Controls.ItemDelegate {
                    id: hit
                    required property var modelData
                    width: ListView.view.width
                    text: TextFormatting.escapeBidiControls(modelData.label)
                    Accessible.description: TextFormatting.escapeBidiControls(modelData.preview)
                    contentItem: ColumnLayout {
                        Controls.Label {
                            Layout.fillWidth: true
                            text: hit.text
                            font.bold: true
                            textFormat: Text.PlainText
                            wrapMode: Text.WordWrap
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            text: hit.modelData.count >= 500 ? KI18n.i18nc("@info", "500 or more matches in sampled output") : KI18n.i18ncp("@info", "%1 match in sampled output", "%1 matches in sampled output", hit.modelData.count)
                            textFormat: Text.PlainText
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WrapAnywhere
                            textFormat: Text.PlainText
                            text: TextFormatting.escapeBidiControls(hit.modelData.preview)
                        }
                    }
                    onClicked: {
                        const id = modelData.id;
                        const query = queryField.text;
                        dialog.close();
                        dialog.paneChosen(id, query);
                    }
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Choose a matching pane to open its normal Find bar. Snapshots may change as new output arrives.")
            wrapMode: Text.WordWrap
        }
    }

    standardButtons: Controls.Dialog.Close
}
