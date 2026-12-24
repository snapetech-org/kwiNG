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
    objectName: "outputWatchesDialog"
    required property TerminalSession session
    property TerminalSession target: null
    property var rules: []
    property var recipes: []
    property var reviewedRecipe: null
    property string message: ""
    property string selectedId: ""
    readonly property var selectedRule: rules.find(rule => rule.id === selectedId)
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 39)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 35)
    title: KI18n.i18nc("@title:window", "Output Watches")
    standardButtons: Controls.Dialog.Close

    function refresh(): void {
        rules = target ? target.outputRules() : [];
    }
    function refreshRecipes(): void {
        recipes = target ? target.outputWatchRecipes() : [];
        recipeBox.currentIndex = -1;
        reviewedRecipe = null;
    }
    function loadRecipe(index: int): void {
        const recipe = recipes[index];
        if (!recipe || !target || target.privatePane) return;
        reviewedRecipe = recipe;
        nameField.text = recipe.name;
        phraseField.text = recipe.phrase;
        repeatWatch.checked = recipe.repeat;
        testField.clear();
        message = KI18n.i18nc("@info", "Recipe loaded for review. It is not armed.");
    }
    function saveRecipe(): void {
        if (!target || target.privatePane) return;
        const name = nameField.text.trim();
        const revision = reviewedRecipe?.name === name ? reviewedRecipe.revision : "";
        const ok = target.saveOutputWatchRecipe(name, phraseField.text, repeatWatch.checked, revision);
        if (ok) refreshRecipes();
        message = ok ? KI18n.i18nc("@info", "Recipe saved locally. No watch was armed.")
            : KI18n.i18nc("@info", "Could not save. Check the phrase and name; refresh and review any existing recipe before updating it.");
    }
    onAboutToShow: {
        target = session;
        selectedId = "";
        message = "";
        nameField.clear();
        phraseField.clear();
        testField.clear();
        repeatWatch.checked = false;
        refresh();
        refreshRecipes();
    }
    onClosed: {
        target = null;
        rules = [];
        recipes = [];
        reviewedRecipe = null;
        recipeBox.currentIndex = -1;
        selectedId = "";
        nameField.clear();
        phraseField.clear();
        testField.clear();
        message = "";
    }
    Connections {
        target: dialog.target
        function onOutputRulesChanged(): void { dialog.refresh(); }
        function onPrivatePaneChanged(): void { if (dialog.target.privatePane) dialog.close(); }
    }

    contentItem: ColumnLayout {
        Controls.Label {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            elide: Text.ElideRight
            text: dialog.target ? KI18n.i18nc("@info", "Pane: %1", dialog.target.title) : KI18n.i18nc("@info", "Pane closed")
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Watch a case-sensitive literal phrase in new terminal stream bytes. Matching may include echoed input and is not a shell-command result. A watch only calls attention to this pane; it cannot execute commands. Repeat alerts are rate limited. Active rules and alert counts stay in memory and are removed by private mode. Named recipes save only your entered name, phrase and repeat setting; never save secret phrases.")
        }
        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            ListView {
                clip: true
                model: dialog.rules
                delegate: Controls.ItemDelegate {
                    id: ruleItem
                    required property var modelData
                    width: ListView.view.width
                    highlighted: dialog.selectedId === modelData.id
                    contentItem: ColumnLayout {
                        Controls.Label {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            text: ruleItem.modelData.name
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            text: (ruleItem.modelData.armed ? KI18n.i18nc("@info", "Armed") : KI18n.i18nc("@info", "Disarmed"))
                                + " · " + KI18n.i18nc("@info", "%1 alert(s)", ruleItem.modelData.alerts)
                                + (ruleItem.modelData.lastMatched ? " · " + ruleItem.modelData.lastMatched : "")
                        }
                    }
                    onClicked: dialog.selectedId = modelData.id
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.Button {
                text: dialog.selectedRule?.armed ? KI18n.i18nc("@action:button", "Disarm") : KI18n.i18nc("@action:button", "Arm Again")
                enabled: !!dialog.selectedRule && !!dialog.target && dialog.target.active && !dialog.target.privatePane
                onClicked: dialog.target.armOutputRule(dialog.selectedId, !dialog.selectedRule.armed)
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Remove Watch")
                enabled: !!dialog.selectedRule && !!dialog.target
                onClicked: {
                    if (dialog.target.removeOutputRule(dialog.selectedId)) dialog.selectedId = "";
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                elide: Text.ElideRight
                text: dialog.selectedRule ? dialog.selectedRule.phrase : ""
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.ComboBox {
                id: recipeBox
                Layout.fillWidth: true
                model: dialog.recipes
                textRole: "name"
                displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Load saved recipe…") : currentText
                Accessible.name: KI18n.i18nc("@info:accessibility", "Saved output watch recipe")
                onActivated: dialog.loadRecipe(currentIndex)
            }
            Controls.ToolButton {
                text: KI18n.i18nc("@action:button", "Refresh saved recipes")
                icon.name: "view-refresh"
                display: Controls.AbstractButton.IconOnly
                Accessible.name: text
                Controls.ToolTip.visible: hovered
                Controls.ToolTip.text: text
                onClicked: dialog.refreshRecipes()
            }
            Controls.ToolButton {
                text: KI18n.i18nc("@action:button", "Remove selected recipe")
                icon.name: "edit-delete"
                display: Controls.AbstractButton.IconOnly
                enabled: !!dialog.target && !!dialog.reviewedRecipe
                Accessible.name: text
                Controls.ToolTip.visible: hovered
                Controls.ToolTip.text: text
                onClicked: {
                    const ok = dialog.target.removeOutputWatchRecipe(dialog.reviewedRecipe.name, dialog.reviewedRecipe.revision);
                    dialog.refreshRecipes();
                    dialog.message = ok ? KI18n.i18nc("@info", "Recipe removed. Active watches are unchanged.")
                        : KI18n.i18nc("@info", "Recipe changed or could not be removed. Review the refreshed list.");
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: nameField
                objectName: "outputRecipeName"
                Layout.fillWidth: true
                maximumLength: 100
                placeholderText: KI18n.i18nc("@info:placeholder", "Watch name")
                Accessible.name: placeholderText
            }
            Controls.Button {
                text: dialog.reviewedRecipe?.name === nameField.text.trim()
                    ? KI18n.i18nc("@action:button", "Update Recipe") : KI18n.i18nc("@action:button", "Save New Recipe")
                enabled: !!dialog.target && !dialog.target.privatePane && nameField.text.trim().length > 0 && phraseField.text.length > 0
                onClicked: dialog.saveRecipe()
            }
        }
        Controls.TextField {
            id: phraseField
            objectName: "outputRecipePhrase"
            Layout.fillWidth: true
            maximumLength: 256
            placeholderText: KI18n.i18nc("@info:placeholder", "Literal phrase to find")
            Accessible.name: placeholderText
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: testField
                Layout.fillWidth: true
                maximumLength: 4096
                placeholderText: KI18n.i18nc("@info:placeholder", "Optional sample for a dry run")
                Accessible.name: placeholderText
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Test Phrase")
                enabled: !!dialog.target && phraseField.text.length > 0 && testField.text.length > 0
                onClicked: dialog.message = dialog.target.testOutputRule(phraseField.text, testField.text)
                    ? KI18n.i18nc("@info", "The sample matches. No watch was fired.") : KI18n.i18nc("@info", "No valid match in the sample.")
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.CheckBox {
                id: repeatWatch
                Layout.fillWidth: true
                text: KI18n.i18nc("@option:check", "Repeat (at most once every 5 seconds)")
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Add and Arm Watch")
                enabled: !!dialog.target && dialog.target.active && !dialog.target.privatePane
                    && nameField.text.trim().length > 0 && phraseField.text.length > 0 && dialog.rules.length < 8
                onClicked: {
                    const ok = dialog.target.addOutputRule(nameField.text.trim(), phraseField.text, repeatWatch.checked);
                    dialog.message = ok ? KI18n.i18nc("@info", "Waiting for new output.") : KI18n.i18nc("@info", "Unable to arm watch. Check the pane, watch limit and phrase length (256 UTF-8 bytes).");
                    if (ok) {
                        nameField.clear();
                        phraseField.clear();
                        testField.clear();
                        repeatWatch.checked = false;
                        dialog.reviewedRecipe = null;
                        recipeBox.currentIndex = -1;
                    }
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            visible: text.length > 0
            text: dialog.message
        }
    }
}
