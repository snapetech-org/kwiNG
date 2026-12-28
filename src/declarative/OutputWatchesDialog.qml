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

    function selectedTerms(): var {
        // Each additional field is a literal phrase; preserve spaces.
        if (conditionMode.currentIndex === 0) return [phraseField.text];
        return [phraseField.text].concat(extraTerms.text.split("\n").filter(term => term.length > 0));
    }
    function condition(): string {
        return ["any", "any", "all", "ordered"][conditionMode.currentIndex];
    }
    function paneActionReason(): string {
        if (!target) return KI18n.i18nc("@info:accessibility", "Open a terminal pane first.");
        if (target.privatePane) return KI18n.i18nc("@info:accessibility", "Output watches are unavailable in a private pane.");
        if (!target.active) return KI18n.i18nc("@info:accessibility", "The target pane must have a running process.");
        return "";
    }
    function addWatchReason(): string {
        const paneReason = paneActionReason();
        if (paneReason.length > 0) return paneReason;
        if (nameField.text.trim().length === 0) return KI18n.i18nc("@info:accessibility", "Enter a name for the watch.");
        if (phraseField.text.length === 0) return KI18n.i18nc("@info:accessibility", "Enter a phrase to watch for.");
        if (rules.length >= 8) return KI18n.i18nc("@info:accessibility", "This pane already has the maximum of eight watches.");
        return "";
    }
    function selectedWatchReason(): string {
        if (!selectedRule) return KI18n.i18nc("@info:accessibility", "Select a watch first.");
        return paneActionReason();
    }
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
        const terms = recipe.terms ?? [recipe.phrase];
        conditionMode.currentIndex = terms.length <= 1 ? 0 : recipe.mode === "all" ? 2 : recipe.mode === "ordered" ? 3 : 1;
        extraTerms.text = terms.slice(1).join("\n");
        repeatWatch.checked = recipe.repeat;
        testField.clear();
        message = KI18n.i18nc("@info", "Recipe loaded for review. It is not armed.");
    }
    function saveRecipe(): void {
        if (!target || target.privatePane) return;
        const name = nameField.text.trim();
        const revision = reviewedRecipe?.name === name ? reviewedRecipe.revision : "";
        const ok = target.saveComposedOutputWatchRecipe(name, selectedTerms(), condition(), repeatWatch.checked, revision);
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
        conditionMode.currentIndex = 0;
        extraTerms.clear();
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
        conditionMode.currentIndex = 0;
        extraTerms.clear();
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
            text: KI18n.i18nc("@info", "Watch literal phrases in new incoming bytes, including echoed input. Combine up to four terms using any, all, or ordered matching within 4 KiB. Watches only call attention; they never execute commands. Named recipes save your terms locally. Private mode removes active rules; never save secret phrases.")
        }
        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            WorkspaceList {
                listName: KI18n.i18nc("@region", "Output rules")
                clip: true
                model: dialog.rules
                delegate: Controls.ItemDelegate {
                    id: ruleItem
                    Accessible.name: modelData.name
                    Accessible.description: modelData.armed ? KI18n.i18nc("@info", "Armed") : KI18n.i18nc("@info", "Disarmed")
                    required property var modelData
                    width: ListView.view.width
                    highlighted: dialog.selectedId === modelData.id
                    Accessible.selected: highlighted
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
                Accessible.description: enabled ? "" : dialog.selectedWatchReason()
                onClicked: dialog.target.armOutputRule(dialog.selectedId, !dialog.selectedRule.armed)
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Remove Watch")
                enabled: !!dialog.selectedRule && !!dialog.target
                Accessible.description: enabled ? "" : (!dialog.selectedRule
                    ? KI18n.i18nc("@info:accessibility", "Select a watch first.")
                    : KI18n.i18nc("@info:accessibility", "The target pane is no longer available."))
                onClicked: {
                    if (dialog.target.removeOutputRule(dialog.selectedId)) dialog.selectedId = "";
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                elide: Text.ElideRight
                text: dialog.selectedRule ? (dialog.selectedRule.terms ?? [dialog.selectedRule.phrase]).join(" · ") : ""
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
                Controls.ToolTip.visible: hovered || activeFocus
                Controls.ToolTip.text: text
                onClicked: dialog.refreshRecipes()
            }
            Controls.ToolButton {
                text: KI18n.i18nc("@action:button", "Remove selected recipe")
                icon.name: "edit-delete"
                display: Controls.AbstractButton.IconOnly
                enabled: !!dialog.target && !!dialog.reviewedRecipe
                Accessible.name: text
                Controls.ToolTip.visible: hovered || activeFocus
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
                Accessible.description: enabled ? "" : !dialog.target
                    ? KI18n.i18nc("@info:accessibility", "Open a terminal pane first.")
                    : dialog.target.privatePane ? KI18n.i18nc("@info:accessibility", "Recipes cannot be saved from a private pane.")
                    : nameField.text.trim().length === 0 ? KI18n.i18nc("@info:accessibility", "Enter a recipe name.")
                    : KI18n.i18nc("@info:accessibility", "Enter a phrase to watch for.")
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
        Controls.ComboBox {
            id: conditionMode
            Layout.fillWidth: true
            model: [KI18n.i18nc("@item", "Single phrase"), KI18n.i18nc("@item", "Any term (OR)"),
                KI18n.i18nc("@item", "All terms within 4 KiB (AND)"), KI18n.i18nc("@item", "Terms in order within 4 KiB")]
            Accessible.name: KI18n.i18nc("@label", "Watch condition")
        }
        WorkspaceTextArea {
            id: extraTerms
            visible: conditionMode.currentIndex > 0
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 3
            placeholderText: KI18n.i18nc("@info:placeholder", "Up to three additional literal terms, one per line")
            Accessible.name: placeholderText
            onTextChanged: if (text.length > 768) text = text.slice(0, 768)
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
                Accessible.description: enabled ? "" : !dialog.target
                    ? KI18n.i18nc("@info:accessibility", "Open a terminal pane first.")
                    : phraseField.text.length === 0 ? KI18n.i18nc("@info:accessibility", "Enter a phrase to watch for.")
                    : KI18n.i18nc("@info:accessibility", "Enter sample text for a dry run.")
                onClicked: dialog.message = dialog.target.testComposedOutputRule(dialog.selectedTerms(), dialog.condition(), testField.text)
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
                Accessible.description: enabled ? "" : dialog.addWatchReason()
                onClicked: {
                    const ok = dialog.target.addComposedOutputRule(nameField.text.trim(), dialog.selectedTerms(), dialog.condition(), repeatWatch.checked);
                    dialog.message = ok ? KI18n.i18nc("@info", "Waiting for new output.") : KI18n.i18nc("@info", "Unable to arm watch. Check the pane, watch limit and phrase length (256 UTF-8 bytes).");
                    if (ok) {
                        nameField.clear();
                        phraseField.clear();
                        conditionMode.currentIndex = 0;
                        extraTerms.clear();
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
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
        }
    }
}
