// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import org.kde.kirigami.forms as Forms
import io.github.snapetech_org.kwing

SettingsPage {
    id: root

    required property AutomationGrantStore automationGrantStore
    property string generatedToken: ""
    property string generatedName: ""
    property string errorMessage: ""

    objectName: "automationSettings"
    title: KI18n.i18nc("@title:window", "Automation")

    Component.onDestruction: root.generatedToken = ""

    Forms.Form {
        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Local automation grants")

            Forms.FormEntry {
                fullWidth: true
                contentItem: Controls.Label {
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@info", "Read-only session discovery is available to clients in your desktop user session. Focusing a pane requires a named grant. Each token is shown once, stored only as a salted hash, and can be revoked here.")
                    wrapMode: Text.Wrap
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:textbox", "Grant name:")

                contentItem: RowLayout {
                    Controls.TextField {
                        id: grantName
                        objectName: "automationGrantName"
                        Layout.fillWidth: true
                        maximumLength: 80
                        placeholderText: KI18n.i18nc("@placeholder", "For example, editor focus")
                        selectByMouse: true
                    }

                    Controls.Button {
                        objectName: "createFocusGrantButton"
                        text: KI18n.i18nc("@action:button", "Create focus grant")
                        icon.name: "dialog-password"
                        enabled: grantName.text.trim().length > 0

                        onClicked: {
                            const result = root.automationGrantStore.createGrant(grantName.text, ["focusSession"]);
                            if (result.ok) {
                                root.errorMessage = "";
                                root.generatedName = grantName.text.trim();
                                root.generatedToken = result.token;
                                grantName.clear();
                            } else {
                                root.errorMessage = KI18n.i18nc("@info", "Could not save the automation grant. Check the name and available settings storage.");
                            }
                        }
                    }
                }
            }

            Forms.FormEntry {
                visible: root.errorMessage.length > 0
                fullWidth: true

                contentItem: Kirigami.InlineMessage {
                    text: root.errorMessage
                    type: Kirigami.MessageType.Error
                }
            }

            Forms.FormEntry {
                visible: root.generatedToken.length > 0
                fullWidth: true

                contentItem: Controls.Frame {
                    Layout.fillWidth: true

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: Kirigami.Units.smallSpacing

                        Controls.Label {
                            Layout.fillWidth: true
                            text: KI18n.i18nc("@info", "Copy this token now for %1. kwiNG will not show it again.", root.generatedName)
                            wrapMode: Text.Wrap
                        }

                        Controls.TextArea {
                            objectName: "newAutomationGrantToken"
                            Layout.fillWidth: true
                            readOnly: true
                            selectByMouse: true
                            persistentSelection: true
                            wrapMode: TextEdit.WrapAnywhere
                            text: root.generatedToken
                            Accessible.name: KI18n.i18nc("@label", "One-time automation grant token")
                        }
                    }
                }
            }

            Forms.FormEntry {
                visible: root.automationGrantStore.grants.length === 0
                contentItem: Controls.Label {
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@info", "No focus grants are active. Existing focus API calls will report authorization_required until a grant is created.")
                    wrapMode: Text.Wrap
                }
            }

            Forms.FormEntry {
                fullWidth: true

                contentItem: RowLayout {
                    Controls.ComboBox {
                        id: activeGrantSelector
                        objectName: "automationGrantSelector"
                        Layout.fillWidth: true
                        textRole: "name"
                        valueRole: "id"
                        model: root.automationGrantStore.grants
                        Accessible.name: KI18n.i18nc("@label:listbox", "Active automation grant")
                    }

                    Controls.Button {
                        objectName: "revokeAutomationGrantButton"
                        text: KI18n.i18nc("@action:button", "Revoke")
                        icon.name: "edit-delete"
                        enabled: activeGrantSelector.currentIndex >= 0
                        onClicked: {
                            if (!root.automationGrantStore.revokeGrant(activeGrantSelector.currentValue))
                                root.errorMessage = KI18n.i18nc("@info", "Could not revoke this grant. The stored grant remains active.");
                            else
                                root.errorMessage = "";
                        }
                    }
                }
            }
        }
    }
}
