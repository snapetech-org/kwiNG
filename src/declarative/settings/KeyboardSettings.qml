// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import org.kde.kirigami as Kirigami
import org.kde.kirigami.actioncollection as AC
import io.github.snapetech_org.kwing

Kirigami.Page {
    id: root

    required property WindowManager windowManager
    property AC.ShortcutsEditor editor: editorComponent.createObject(contentItem) as AC.ShortcutsEditor

    objectName: "keyboardSettings"
    title: editor.title
    actions: editor.actions
    padding: 0

    // HACK: Kirigami's ActionModel doesn't notify views when collections change.
    // Until we fix this upstream, rebuild the editor and keep unsaved shortcuts for the remaining actions.
    function refresh(): void {
        const previous = editor;
        editor = editorComponent.createObject(contentItem) as AC.ShortcutsEditor;
        const model = editor.model;

        for (let row = 0; row < model.rowCount(); ++row) {
            const index = model.index(row, 0);
            const oldIndex = previous.model.index(row, 0);

            for (const role of [AC.ActionModel.ShortcutRole, AC.ActionModel.AlternateShortcutRole]) {
                const pending = previous.model.data(oldIndex, role);

                if (String(pending) !== String(model.data(index, role)))
                    model.setData(index, pending, role);
            }
        }

        previous.destroy();
    }

    Connections {
        target: root.windowManager

        function onPresetActionsChanged(): void {
            root.refresh();
        }
    }

    Component {
        id: editorComponent

        AC.ShortcutsEditor {
            anchors.fill: parent

            // The shortcut editor calls this PageRow hook even when hosted in ConfigurationView.
            function closeDialog(): void {
                root.Window.window.close();
            }
        }
    }
}
