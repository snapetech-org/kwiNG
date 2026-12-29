// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import org.kde.kirigami.actioncollection as AC
import io.github.snapetech_org.kwing

Kirigami.Page {
    id: root

    required property WindowManager windowManager
    required property AppSettings appSettings
    property AC.ShortcutsEditor editor: editorComponent.createObject(editorHost) as AC.ShortcutsEditor
    property var pendingEdits: ({})
    property var diagnostics: []
    property bool rebuilding: false
    property bool captureArmed: false
    property string lastKeyEventDetails: ""

    objectName: "keyboardSettings"
    title: editor.title
    actions: editor.actions
    padding: 0

    function updateDiagnostics(): void {
        if (!editor || rebuilding) return;
        pendingEdits = windowManager.pendingShortcutEdits(editor.model);
        diagnostics = windowManager.shortcutDiagnostics(editor.model, probe.text);
    }

    // ActionModel does not notify views when collections change. Restore only
    // edits made by the user, keyed by actual collection/action identity.
    function refresh(): void {
        const previous = editor;
        const edits = pendingEdits;
        rebuilding = true;
        editor = editorComponent.createObject(editorHost) as AC.ShortcutsEditor;
        windowManager.restoreShortcutEdits(editor.model, edits);
        previous.destroy();
        rebuilding = false;
        updateDiagnostics();
    }

    Component.onCompleted: updateDiagnostics()
    Connections {
        target: root.windowManager
        function onPresetActionsChanged(): void { root.refresh(); }
    }
    Connections {
        target: root.editor ? root.editor.model : null
        function onDataChanged(): void { root.updateDiagnostics(); }
        function onModelReset(): void { root.updateDiagnostics(); }
        function onRowsInserted(): void { root.updateDiagnostics(); }
        function onRowsRemoved(): void { root.updateDiagnostics(); }
    }
    Connections {
        target: root.windowManager
        function onKeyboardEventCaptureStateChanged(window, armed): void {
            if (window === root.Window.window)
                root.captureArmed = armed;
        }
        function onKeyboardEventCaptured(window, event): void {
            if (window !== root.Window.window)
                return;
            const hex = value => "0x" + Number(value).toString(16).toUpperCase();
            root.lastKeyEventDetails = [
                KI18n.i18nc("@info", "Key: %1", event.key.length ? event.key : KI18n.i18nc("@info", "Unmapped")),
                KI18n.i18nc("@info", "Qt key code: %1", hex(event.qtKey)),
                KI18n.i18nc("@info", "Native scan code: %1", hex(event.nativeScanCode)),
                KI18n.i18nc("@info", "Native virtual key: %1", hex(event.nativeVirtualKey)),
                KI18n.i18nc("@info", "Native modifiers: %1", hex(event.nativeModifiers)),
                KI18n.i18nc("@info", "Text code points: %1", event.textCodePoints.length ? event.textCodePoints : KI18n.i18nc("@info", "none")),
                KI18n.i18nc("@info", "Auto-repeat: %1 · count: %2 · timestamp: %3", event.autoRepeat ? KI18n.i18nc("@info", "yes") : KI18n.i18nc("@info", "no"), event.count, event.timestamp),
            ].join("\n");
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@label:spinbox", "Shortcut mode timeout:")
                Accessible.description: KI18n.i18nc("@info:accessibility", "How long a pane or tab shortcut mode remains active before it exits automatically.")
            }
            Controls.SpinBox {
                id: keyModeTimeout
                objectName: "keyModeTimeout"
                from: 250
                to: 10000
                stepSize: 250
                editable: true
                value: root.appSettings.keyModeTimeoutMs
                textFromValue: value => KI18n.i18nc("@label", "%1 ms", value)
                valueFromText: text => Number(text.replace(/[^0-9]/g, ""))
                Accessible.name: KI18n.i18nc("@label:spinbox", "Shortcut mode timeout in milliseconds")
                Accessible.description: KI18n.i18nc("@info:accessibility", "Pane and tab shortcut modes exit after this many milliseconds unless a mode action is used first.")
                onValueModified: {
                    root.appSettings.keyModeTimeoutMs = value;
                    root.appSettings.saveChanges();
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            Controls.Button {
                objectName: "captureKeyEventButton"
                text: root.captureArmed
                    ? KI18n.i18nc("@action:button", "Cancel key capture")
                    : KI18n.i18nc("@action:button", "Capture one key event")
                onClicked: {
                    const captureWindow = root.Window.window;
                    if (root.captureArmed)
                        root.windowManager.cancelKeyEventCapture(captureWindow);
                    else
                        root.windowManager.captureNextKeyEvent(captureWindow);
                }
                Accessible.description: KI18n.i18nc("@info:accessibility", "Capture and consume one non-modifier key press, showing Qt and native key codes without sending the key to the terminal or triggering an application shortcut.")
            }
            Controls.Label {
                objectName: "keyEventCaptureStatus"
                Layout.fillWidth: true
                text: root.captureArmed
                    ? KI18n.i18nc("@info", "Press a non-modifier key. The captured press will be consumed.")
                    : root.lastKeyEventDetails.length
                        ? root.lastKeyEventDetails
                        : KI18n.i18nc("@info", "No key captured. Captures are temporary and are not saved.")
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                Accessible.role: Accessible.StatusBar
                Accessible.name: text
                Accessible.description: KI18n.i18nc("@info:accessibility", "The one-shot key diagnostic displays physical scan and virtual codes, Qt key identity, modifiers and Unicode code points. It does not retain literal text.")
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            Controls.Button {
                id: toggle
                checkable: true
                text: KI18n.i18nc("@action:button", "Shortcut routing (%1)", root.diagnostics.length)
                icon.name: "dialog-information"
                Accessible.description: toggle.checked
                    ? KI18n.i18nc("@info:accessibility", "Inspect duplicate, overlapping chord and terminal key routes. Press Space to hide the inspector.")
                    : KI18n.i18nc("@info:accessibility", "Inspect duplicate, overlapping chord and terminal key routes. Press Space to show the inspector.")
            }
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Review overlaps before saving.")
                wrapMode: Text.WordWrap
            }
        }
        ColumnLayout {
            visible: toggle.checked
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            Controls.TextField {
                id: probe
                objectName: "shortcutRouteProbe"
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "Inspect a sequence, e.g. Ctrl+K, Ctrl+C")
                Accessible.name: KI18n.i18nc("@label:textbox", "Shortcut sequence to inspect")
                Accessible.description: KI18n.i18nc("@info:accessibility", "Enter or paste a shortcut sequence to check likely conflicts. Inspection does not change any binding.")
                maximumLength: 128
                onTextChanged: root.updateDiagnostics()
            }
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "Identical bindings and chord prefixes may compete. The inspector checks registered KDE desktop shortcuts when available and flags known operating-system, terminal, shell and multiplexer routes. Other compositor shortcuts may not be exposed, and remote programs can differ. These are route clues, not proof of what received a key. Inspection never changes a binding.")
            }
            Controls.ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(Kirigami.Units.gridUnit * 11, Math.max(Kirigami.Units.gridUnit * 2, resultList.contentHeight))
                contentWidth: availableWidth
                Accessible.name: KI18n.i18nc("@region", "Shortcut routing results")
                ListView {
                    id: resultList
                    clip: true
                    model: root.diagnostics
                    delegate: Controls.ItemDelegate {
                        required property var modelData
                        width: ListView.view.width
                        Accessible.name: modelData.key + ", " + modelData.first + (modelData.second ? ", " + modelData.second : "") + ". "
                            + (modelData.kind === "exact" ? KI18n.i18nc("@info", "Identical binding")
                            : modelData.kind === "prefix" ? KI18n.i18nc("@info", "Overlapping chord prefix")
                            : modelData.kind === "terminal" ? KI18n.i18nc("@info", "Potential terminal routing conflict")
                            : modelData.kind === "global" ? KI18n.i18nc("@info", "Registered desktop shortcut")
                            : modelData.kind === "multiplexer" ? KI18n.i18nc("@info", "Possible multiplexer route")
                            : modelData.kind === "system" ? KI18n.i18nc("@info", "Possible operating-system or window-manager route")
                            : modelData.kind === "shell" ? KI18n.i18nc("@info", "Possible shell route")
                            : KI18n.i18nc("@info", "Check the sequence"))
                        contentItem: Controls.Label {
                            text: modelData.key + " · " + modelData.first + (modelData.second ? " / " + modelData.second : "") + "\n"
                                + (modelData.kind === "exact" ? KI18n.i18nc("@info", "Identical binding")
                                : modelData.kind === "prefix" ? KI18n.i18nc("@info", "Overlapping chord prefix")
                                : modelData.kind === "terminal" ? KI18n.i18nc("@info", "Potential terminal routing conflict")
                                : modelData.kind === "global" ? KI18n.i18nc("@info", "Registered desktop shortcut")
                                : modelData.kind === "multiplexer" ? KI18n.i18nc("@info", "Possible multiplexer route")
                                : modelData.kind === "system" ? KI18n.i18nc("@info", "Possible operating-system or window-manager route")
                                : modelData.kind === "shell" ? KI18n.i18nc("@info", "Possible shell route")
                                : KI18n.i18nc("@info", "Check the sequence"))
                            textFormat: Text.PlainText
                            wrapMode: Text.WordWrap
                        }
                    }
                    Controls.Label {
                        anchors.centerIn: parent
                        visible: resultList.count === 0
                        text: KI18n.i18nc("@info", "No known matching routes.")
                    }
                }
            }
        }
        Item {
            id: editorHost
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }

    Component {
        id: editorComponent
        AC.ShortcutsEditor {
            anchors.fill: parent
            function closeDialog(): void { root.Window.window.close(); }
        }
    }
}
