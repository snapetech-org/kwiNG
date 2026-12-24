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
    objectName: "paneMarksDialog"
    required property TerminalSession session
    property TerminalSession target: null
    property var entries: []
    property string message: ""
    property string selectedId: ""
    modal: true
    anchors.centerIn: parent
    title: KI18n.i18nc("@title:window", "Pane Bookmarks and Exit Watch")
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 37)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 31)
    standardButtons: Controls.Dialog.Close

    function refresh(): void {
        entries = target ? target.marks() : [];
    }
    function clearEditor(): void {
        selectedId = "";
        nameField.clear();
        noteField.clear();
    }
    onAboutToShow: {
        target = session;
        message = "";
        clearEditor();
        refresh();
    }
    onClosed: {
        target = null;
        entries = [];
        clearEditor();
        message = "";
    }

    contentItem: ColumnLayout {
        Controls.Label {
            Layout.fillWidth: true
            text: dialog.target ? KI18n.i18nc("@info", "Pane: %1", dialog.target.title) : KI18n.i18nc("@info", "Pane closed")
            textFormat: Text.PlainText
            elide: Text.ElideRight
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Bookmarks mark the selection start, or the first visible row. They exist only in this pane and can expire as scrollback is discarded or resized. Private mode removes bookmarks and notes.")
        }
        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            ListView {
                model: dialog.entries
                clip: true
                delegate: Controls.ItemDelegate {
                    id: entry
                    required property var modelData
                    width: ListView.view.width
                    highlighted: modelData.id === dialog.selectedId
                    contentItem: ColumnLayout {
                        Controls.Label {
                            Layout.fillWidth: true
                            text: entry.modelData.name
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            text: entry.modelData.available ? entry.modelData.note : KI18n.i18nc("@info", "Position no longer retained")
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            opacity: 0.7
                        }
                    }
                    onClicked: {
                        dialog.selectedId = modelData.id;
                        nameField.text = modelData.name;
                        noteField.text = modelData.note;
                    }
                }
            }
        }
        Controls.TextField {
            id: nameField
            Layout.fillWidth: true
            maximumLength: 100
            placeholderText: KI18n.i18nc("@info:placeholder", "Bookmark name")
            Accessible.name: placeholderText
        }
        Controls.TextField {
            id: noteField
            Layout.fillWidth: true
            maximumLength: 1024
            placeholderText: KI18n.i18nc("@info:placeholder", "Optional note")
            Accessible.name: placeholderText
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.Button {
                text: dialog.selectedId.length ? KI18n.i18nc("@action:button", "Save Note") : KI18n.i18nc("@action:button", "Add Bookmark")
                enabled: !!dialog.target && !dialog.target.privatePane && nameField.text.trim().length > 0
                    && (dialog.selectedId.length > 0 || !dialog.target.alternateScreen)
                onClicked: {
                    const ok = dialog.selectedId.length ? dialog.target.editMark(dialog.selectedId, nameField.text, noteField.text)
                        : dialog.target.addMark(nameField.text, noteField.text);
                    dialog.message = ok ? KI18n.i18nc("@info", "Bookmark saved for this pane.") : KI18n.i18nc("@info", "Unable to save bookmark. Check the name and pane state.");
                    if (ok) dialog.clearEditor();
                    dialog.refresh();
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Jump")
                enabled: !!dialog.target && dialog.entries.some(entry => entry.id === dialog.selectedId && entry.available)
                onClicked: {
                    if (dialog.target.jumpToMark(dialog.selectedId)) dialog.close();
                    else {
                        dialog.message = KI18n.i18nc("@info", "This position is no longer retained.");
                        dialog.refresh();
                    }
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Remove")
                enabled: !!dialog.target && dialog.selectedId.length > 0
                onClicked: {
                    if (dialog.target.removeMark(dialog.selectedId)) dialog.clearEditor();
                    dialog.refresh();
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "New")
                onClicked: dialog.clearEditor()
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            text: dialog.message
            visible: text.length > 0
        }
        Controls.Label {
            text: KI18n.i18nc("@label:listbox", "Watch terminal process exit (not individual commands)")
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
        }
        Controls.ComboBox {
            Layout.fillWidth: true
            enabled: !!dialog.target && dialog.target.active && !dialog.target.privatePane
            model: [KI18n.i18nc("@item:inlistbox", "Off"), KI18n.i18nc("@item:inlistbox", "Any exit"),
                KI18n.i18nc("@item:inlistbox", "Successful exit"), KI18n.i18nc("@item:inlistbox", "Unsuccessful exit")]
            currentIndex: dialog.target?.exitWatch ?? 0
            Accessible.name: KI18n.i18nc("@info:accessibility", "Process exit watch")
            onActivated: index => { if (dialog.target) dialog.target.exitWatch = index; }
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "A matched exit calls attention to the pane and retains its output instead of automatically closing it. The watch then disarms.")
        }
    }
}
