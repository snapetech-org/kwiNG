// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami

Controls.Frame {
    id: editor
    property var itemIds: []
    property var shortcutMap: ({})
    signal edited(var nextItemIds)
    signal shortcutsEdited(var nextShortcuts)

    function labelFor(itemId: string): string {
        switch (itemId) {
        case "peer-switcher": return KI18n.i18nc("@label", "Peer switcher")
        case "git-navigator": return KI18n.i18nc("@label", "Git navigator")
        case "clippings": return KI18n.i18nc("@label", "Clippings")
        case "review-prompt": return KI18n.i18nc("@label", "Review prompt and model")
        case "auto-review": return KI18n.i18nc("@label", "Auto-Request Review When Idle")
        case "auto-send-clippings": return KI18n.i18nc("@label", "Auto-Send Clippings When Idle")
        case "spacer": return KI18n.i18nc("@label", "Flexible spacer")
        default: return itemId
        }
    }

    function addSelected(): void {
        const itemId = itemPicker.currentValue
        if (itemId.length === 0 || itemIds.includes(itemId)) return
        const next = itemIds.slice()
        next.push(itemId)
        edited(next)
    }

    function removeAt(index: int): void {
        const next = itemIds.slice()
        const removed = next.splice(index, 1)[0]
        edited(next)
        if (removed === "git-navigator") shortcutsEdited({})
    }

    function setShortcut(action: string, value: string): void {
        const next = Object.assign({}, shortcutMap)
        if (value.trim().length === 0) delete next[action]
        else next[action] = value.trim()
        shortcutsEdited(next)
    }

    function move(index: int, offset: int): void {
        const target = index + offset
        if (target < 0 || target >= itemIds.length) return
        const next = itemIds.slice()
        const selected = next[index]
        next[index] = next[target]
        next[target] = selected
        edited(next)
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        RowLayout {
            Controls.ComboBox {
                id: itemPicker
                Layout.fillWidth: true
                model: [
                    { value: "peer-switcher", label: KI18n.i18nc("@label", "Peer switcher") },
                    { value: "git-navigator", label: KI18n.i18nc("@label", "Git navigator") },
                    { value: "clippings", label: KI18n.i18nc("@label", "Clippings") },
                    { value: "review-prompt", label: KI18n.i18nc("@label", "Review prompt and model") },
                    { value: "auto-review", label: KI18n.i18nc("@label", "Auto-Request Review When Idle") },
                    { value: "auto-send-clippings", label: KI18n.i18nc("@label", "Auto-Send Clippings When Idle") },
                    { value: "spacer", label: KI18n.i18nc("@label", "Flexible spacer") }
                ]
                textRole: "label"
                valueRole: "value"
                Accessible.name: KI18n.i18nc("@label", "Available Workgroup toolbar items")
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Add")
                icon.name: "list-add"
                enabled: !editor.itemIds.includes(itemPicker.currentValue)
                onClicked: editor.addSelected()
            }
        }

        Repeater {
            model: editor.itemIds
            delegate: ColumnLayout {
                required property string modelData
                required property int index

                RowLayout {
                    Controls.Label {
                        Layout.fillWidth: true
                        text: editor.labelFor(modelData)
                    }
                    Controls.ToolButton {
                        text: "↑"
                        Accessible.name: KI18n.i18nc("@action:button", "Move %1 earlier", editor.labelFor(modelData))
                        enabled: index > 0
                        onClicked: editor.move(index, -1)
                    }
                    Controls.ToolButton {
                        text: "↓"
                        Accessible.name: KI18n.i18nc("@action:button", "Move %1 later", editor.labelFor(modelData))
                        enabled: index + 1 < editor.itemIds.length
                        onClicked: editor.move(index, 1)
                    }
                    Controls.ToolButton {
                        icon.name: "edit-delete"
                        Accessible.name: KI18n.i18nc("@action:button", "Remove %1 from toolbar", editor.labelFor(modelData))
                        onClicked: editor.removeAt(index)
                    }
                }

                RowLayout {
                    visible: modelData === "git-navigator"
                    Controls.TextField {
                        Layout.fillWidth: true
                        text: editor.shortcutMap["git-previous"] ?? ""
                        maximumLength: 64
                        placeholderText: KI18n.i18nc("@label", "Previous file shortcut")
                        Accessible.name: KI18n.i18nc("@label:textbox", "Optional Git Navigator shortcut for the previous changed file")
                        onEditingFinished: editor.setShortcut("git-previous", text)
                    }
                    Controls.TextField {
                        Layout.fillWidth: true
                        text: editor.shortcutMap["git-next"] ?? ""
                        maximumLength: 64
                        placeholderText: KI18n.i18nc("@label", "Next file shortcut")
                        Accessible.name: KI18n.i18nc("@label:textbox", "Optional Git Navigator shortcut for the next changed file")
                        onEditingFinished: editor.setShortcut("git-next", text)
                    }
                    Controls.TextField {
                        Layout.fillWidth: true
                        text: editor.shortcutMap["git-refresh"] ?? ""
                        maximumLength: 64
                        placeholderText: KI18n.i18nc("@label", "Refresh shortcut")
                        Accessible.name: KI18n.i18nc("@label:textbox", "Optional Git Navigator shortcut to refresh Git status")
                        onEditingFinished: editor.setShortcut("git-refresh", text)
                    }
                }
            }
        }
    }
}
