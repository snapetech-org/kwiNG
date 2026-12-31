// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

import QtQuick
import org.kde.ki18n
import org.kde.kirigami.actioncollection as AC

AC.ActionCollectionManager {
    pageRow: null
    standardCollection.text: KI18n.i18nc("@title:group", "Application")
    standardCollection.actions: [
        AC.StandardActionData { standardAction: AC.StandardActionData.ConfigureNotifications },
        AC.ActionData { name: "getting_started"; text: KI18n.i18nc("@action", "Getting Started…"); icon.name: "help-contextual" },
        AC.ActionData { name: "workflow_help"; text: KI18n.i18nc("@action", "Workspace Tools Help…"); icon.name: "help-contents" },
        AC.ActionData { name: "menu"; text: KI18n.i18nc("@action", "Application Menu"); icon.name: "application-menu"; defaultShortcut: "Shift+F10" },
        AC.ActionData { name: "quit"; text: KI18n.i18nc("@action", "Quit"); icon.name: "window-close"; defaultShortcut: "Ctrl+Shift+Q" }
    ]

    AC.ActionCollection {
        name: "io.github.snapetech_org.kwing.tabs"
        text: KI18n.i18nc("@title:group", "Windows and Tabs")

        AC.ActionData { name: "new_window"; text: KI18n.i18nc("@action", "New Window"); icon.name: "window-new"; defaultShortcut: "Ctrl+Shift+N" }
        AC.ActionData { name: "auto_hide_tab_bar"; text: KI18n.i18nc("@action", "Hide Tab Bar for Single Tabs"); icon.name: "tab"; defaultShortcut: "Ctrl+Shift+M" }
        AC.ActionData { name: "fullscreen"; text: KI18n.i18nc("@action", "Full Screen"); icon.name: "view-fullscreen"; defaultShortcut: "Ctrl+Shift+F11" }
        AC.ActionData { name: "focus_mode"; text: KI18n.i18nc("@action", "Focus Mode"); icon.name: "view-visible"; defaultShortcut: "Ctrl+F12" }
        AC.ActionData { name: "new_tab"; text: KI18n.i18nc("@action", "New Tab"); icon.name: "tab-new"; defaultShortcut: "Ctrl+Shift+T" }
        AC.ActionData { name: "duplicate_tab"; text: KI18n.i18nc("@action", "Duplicate Tab"); icon.name: "tab-duplicate" }
        AC.ActionData { name: "close_tab"; text: KI18n.i18nc("@action", "Close Tab"); icon.name: "tab-close" }
        AC.ActionData { name: "close_other_tabs"; text: KI18n.i18nc("@action", "Close Other Tabs"); icon.name: "tab-close-other" }
        AC.ActionData { name: "close_tabs_after"; text: KI18n.i18nc("@action", "Close Tabs After Current"); icon.name: "tab-close-other" }
        AC.ActionData { name: "rename_tab"; text: KI18n.i18nc("@action", "Rename Tab…"); icon.name: "edit-rename"; defaultShortcut: "Ctrl+Alt+S" }
        AC.ActionData { name: "next_tab"; text: KI18n.i18nc("@action", "Next Tab"); icon.name: "go-next"; defaultShortcut: "Shift+Right"; defaultAlternateShortcut: "Ctrl+PgDown" }
        AC.ActionData { name: "previous_tab"; text: KI18n.i18nc("@action", "Previous Tab"); icon.name: "go-previous"; defaultShortcut: "Shift+Left"; defaultAlternateShortcut: "Ctrl+PgUp" }
        AC.ActionData { name: "last_used_tab"; text: KI18n.i18nc("@action", "Last Used Tabs"); icon.name: "tab-duplicate"; defaultShortcut: "Ctrl+Tab" }
        AC.ActionData { name: "last_used_tab_reverse"; text: KI18n.i18nc("@action", "Last Used Tabs (Reverse)"); icon.name: "tab-duplicate"; defaultShortcut: "Ctrl+Shift+Tab" }
        AC.ActionData { name: "move_tab_left"; text: KI18n.i18nc("@action", "Move Tab Left"); icon.name: "go-previous"; defaultShortcut: "Ctrl+Alt+Left" }
        AC.ActionData { name: "move_tab_right"; text: KI18n.i18nc("@action", "Move Tab Right"); icon.name: "go-next"; defaultShortcut: "Ctrl+Alt+Right" }
        AC.ActionData { name: "detach_tab"; text: KI18n.i18nc("@action", "Detach Tab"); icon.name: "window-new" }
        AC.ActionData { name: "action_picker"; text: KI18n.i18nc("@action", "Find an Action…"); icon.name: "edit-find"; defaultShortcut: "Ctrl+Shift+P" }
        AC.ActionData { name: "workspaces"; text: KI18n.i18nc("@action", "Workspaces…"); icon.name: "document-open" }
        AC.ActionData { name: "previous_workspace"; text: KI18n.i18nc("@action", "Switch to Previous Workspace"); icon.name: "go-previous" }
        AC.ActionData { name: "ssh_connections"; text: KI18n.i18nc("@action", "Connections and Tunnels…"); icon.name: "network-connect" }
        AC.ActionData { name: "console_tools"; text: KI18n.i18nc("@action", "Console Tools…"); icon.name: "utilities-terminal" }
        AC.ActionData { name: "search_panes"; text: KI18n.i18nc("@action", "Find a Pane…"); icon.name: "view-grid" }
        AC.ActionData { name: "search_tabs"; text: KI18n.i18nc("@action", "Search Tabs…"); icon.name: "tab-search"; defaultShortcut: "Ctrl+Shift+O" }
        AC.ActionData { name: "tab_1"; text: KI18n.i18nc("@action", "Switch to Tab %1", 1); icon.name: "tab"; defaultShortcut: "Alt+1" }
        AC.ActionData { name: "tab_2"; text: KI18n.i18nc("@action", "Switch to Tab %1", 2); icon.name: "tab"; defaultShortcut: "Alt+2" }
        AC.ActionData { name: "tab_3"; text: KI18n.i18nc("@action", "Switch to Tab %1", 3); icon.name: "tab"; defaultShortcut: "Alt+3" }
        AC.ActionData { name: "tab_4"; text: KI18n.i18nc("@action", "Switch to Tab %1", 4); icon.name: "tab"; defaultShortcut: "Alt+4" }
        AC.ActionData { name: "tab_5"; text: KI18n.i18nc("@action", "Switch to Tab %1", 5); icon.name: "tab"; defaultShortcut: "Alt+5" }
        AC.ActionData { name: "tab_6"; text: KI18n.i18nc("@action", "Switch to Tab %1", 6); icon.name: "tab"; defaultShortcut: "Alt+6" }
        AC.ActionData { name: "tab_7"; text: KI18n.i18nc("@action", "Switch to Tab %1", 7); icon.name: "tab"; defaultShortcut: "Alt+7" }
        AC.ActionData { name: "tab_8"; text: KI18n.i18nc("@action", "Switch to Tab %1", 8); icon.name: "tab"; defaultShortcut: "Alt+8" }
        AC.ActionData { name: "tab_9"; text: KI18n.i18nc("@action", "Switch to Tab %1", 9); icon.name: "tab"; defaultShortcut: "Alt+9" }
    }

    component PresetAction: AC.ActionCollection {
        id: preset

        required property string presetId
        required property string label

        name: "io.github.snapetech_org.kwing.presets." + presetId
        text: KI18n.i18nc("@title:group", "Presets")

        AC.ActionData { name: "new_tab_with_preset"; text: preset.label.replace(/&/g, "&&"); icon.name: "utilities-terminal" }
    }

    AC.ActionCollection {
        name: "io.github.snapetech_org.kwing.panes"
        text: KI18n.i18nc("@title:group", "Panes")

        AC.ActionData { name: "group_input"; text: KI18n.i18nc("@action", "Send Text to Selected Panes…"); icon.name: "edit-paste" }
        AC.ActionData { name: "split_right"; text: KI18n.i18nc("@action", "Split Right"); icon.name: "view-split-left-right"; defaultShortcut: "Ctrl+(" }
        AC.ActionData { name: "split_below"; text: KI18n.i18nc("@action", "Split Below"); icon.name: "view-split-top-bottom"; defaultShortcut: "Ctrl+)" }
        AC.ActionData { name: "split_left"; text: KI18n.i18nc("@action", "Split Left"); icon.name: "view-split-left-right" }
        AC.ActionData { name: "split_above"; text: KI18n.i18nc("@action", "Split Above"); icon.name: "view-split-top-bottom" }
        AC.ActionData { name: "split_automatically"; text: KI18n.i18nc("@action", "Split Automatically"); defaultShortcut: "Ctrl+*" }
        AC.ActionData { name: "duplicate_pane"; text: KI18n.i18nc("@action", "Duplicate Pane"); icon.name: "tab-duplicate" }
        AC.ActionData { name: "duplicate_pane_right"; text: KI18n.i18nc("@action", "Duplicate Pane Right"); icon.name: "tab-duplicate" }
        AC.ActionData { name: "duplicate_pane_down"; text: KI18n.i18nc("@action", "Duplicate Pane Below"); icon.name: "tab-duplicate" }
        AC.ActionData { name: "duplicate_pane_left"; text: KI18n.i18nc("@action", "Duplicate Pane Left"); icon.name: "tab-duplicate" }
        AC.ActionData { name: "duplicate_pane_up"; text: KI18n.i18nc("@action", "Duplicate Pane Above"); icon.name: "tab-duplicate" }
        AC.ActionData { name: "close_pane"; text: KI18n.i18nc("@action", "Close Pane"); icon.name: "tab-close-other"; defaultShortcut: "Ctrl+Shift+W" }
        AC.ActionData { name: "maximize_pane"; text: KI18n.i18nc("@action", "Maximize Pane"); icon.name: "view-fullscreen"; defaultShortcut: "Ctrl+Shift+E" }
        AC.ActionData { name: "equalize_panes"; text: KI18n.i18nc("@action", "Equalize Panes"); icon.name: "view-grid"; defaultShortcut: "Ctrl+Shift+\\" }
        AC.ActionData { name: "undo_pane_layout"; text: KI18n.i18nc("@action", "Undo Pane Layout Change"); icon.name: "edit-undo" }
        AC.ActionData { name: "redo_pane_layout"; text: KI18n.i18nc("@action", "Redo Pane Layout Change"); icon.name: "edit-redo" }
        AC.ActionData { name: "save_pane_layout_template"; text: KI18n.i18nc("@action", "Save Pane Layout as Template"); icon.name: "document-save" }
        AC.ActionData { name: "stack_panes"; text: KI18n.i18nc("@action", "Stack Panes"); icon.name: "view-list-details" }
        AC.ActionData { name: "float_pane"; text: KI18n.i18nc("@action", "Float Pane"); icon.name: "window-new" }
        AC.ActionData { name: "toggle_floating_panes"; text: KI18n.i18nc("@action", "Show or Hide Floating Panes"); icon.name: "view-visible" }
        AC.ActionData { name: "pin_floating_pane"; text: KI18n.i18nc("@action", "Pin Floating Pane"); icon.name: "pin" }
        AC.ActionData { name: "move_floating_pane_left"; text: KI18n.i18nc("@action", "Move Floating Pane Left"); icon.name: "go-previous" }
        AC.ActionData { name: "move_floating_pane_right"; text: KI18n.i18nc("@action", "Move Floating Pane Right"); icon.name: "go-next" }
        AC.ActionData { name: "move_floating_pane_up"; text: KI18n.i18nc("@action", "Move Floating Pane Up"); icon.name: "go-up" }
        AC.ActionData { name: "move_floating_pane_down"; text: KI18n.i18nc("@action", "Move Floating Pane Down"); icon.name: "go-down" }
        AC.ActionData { name: "resize_floating_pane_left"; text: KI18n.i18nc("@action", "Shrink Floating Pane from the Left"); icon.name: "arrow-left" }
        AC.ActionData { name: "resize_floating_pane_right"; text: KI18n.i18nc("@action", "Expand Floating Pane to the Right"); icon.name: "arrow-right" }
        AC.ActionData { name: "resize_floating_pane_up"; text: KI18n.i18nc("@action", "Shrink Floating Pane from the Top"); icon.name: "arrow-up" }
        AC.ActionData { name: "resize_floating_pane_down"; text: KI18n.i18nc("@action", "Expand Floating Pane to the Bottom"); icon.name: "arrow-down" }
        AC.ActionData { name: "arrange_panes_columns"; text: KI18n.i18nc("@action", "Arrange Panes as Columns"); icon.name: "view-split-left-right" }
        AC.ActionData { name: "arrange_panes_rows"; text: KI18n.i18nc("@action", "Arrange Panes as Rows"); icon.name: "view-split-top-bottom" }
        AC.ActionData { name: "arrange_panes_grid"; text: KI18n.i18nc("@action", "Arrange Panes as Grid"); icon.name: "view-grid" }
        AC.ActionData { name: "arrange_panes_main_left"; text: KI18n.i18nc("@action", "Arrange Panes with Main on Left"); icon.name: "go-previous" }
        AC.ActionData { name: "arrange_panes_main_top"; text: KI18n.i18nc("@action", "Arrange Panes with Main on Top"); icon.name: "go-up" }
        AC.ActionData { name: "detach_pane"; text: KI18n.i18nc("@action", "Detach Pane"); icon.name: "window-new"; defaultShortcut: "Ctrl+Shift+H" }
        AC.ActionData { name: "pane_to_tab"; text: KI18n.i18nc("@action", "Move Pane to New Tab"); icon.name: "tab-new" }
        AC.ActionData { name: "next_pane"; text: KI18n.i18nc("@action", "Next Pane"); icon.name: "go-next"; defaultShortcut: "Ctrl+F11" }
        AC.ActionData { name: "previous_pane"; text: KI18n.i18nc("@action", "Previous Pane"); icon.name: "go-previous" }
        AC.ActionData { name: "focus_pane_left"; text: KI18n.i18nc("@action", "Focus Pane Left"); icon.name: "go-previous"; defaultShortcut: "Ctrl+Shift+Left" }
        AC.ActionData { name: "focus_pane_right"; text: KI18n.i18nc("@action", "Focus Pane Right"); icon.name: "go-next"; defaultShortcut: "Ctrl+Shift+Right" }
        AC.ActionData { name: "focus_pane_up"; text: KI18n.i18nc("@action", "Focus Pane Up"); icon.name: "go-up"; defaultShortcut: "Ctrl+Shift+Up" }
        AC.ActionData { name: "focus_pane_down"; text: KI18n.i18nc("@action", "Focus Pane Down"); icon.name: "go-down"; defaultShortcut: "Ctrl+Shift+Down" }
        AC.ActionData { name: "focus_pane_divider"; text: KI18n.i18nc("@action", "Focus Pane Divider"); icon.name: "focus-windows" }
        AC.ActionData { name: "resize_pane_left"; text: KI18n.i18nc("@action", "Move Divider Left"); icon.name: "go-previous" }
        AC.ActionData { name: "resize_pane_right"; text: KI18n.i18nc("@action", "Move Divider Right"); icon.name: "go-next" }
        AC.ActionData { name: "resize_pane_up"; text: KI18n.i18nc("@action", "Move Divider Up"); icon.name: "go-up" }
        AC.ActionData { name: "resize_pane_down"; text: KI18n.i18nc("@action", "Move Divider Down"); icon.name: "go-down" }
    }

    AC.ActionCollection {
        name: "io.github.snapetech_org.kwing.keyboard_modes"
        text: KI18n.i18nc("@title:group", "Keyboard Modes")

        AC.ActionData { name: "enter_pane_mode"; text: KI18n.i18nc("@action", "Enter Pane Mode"); icon.name: "view-grid" }
        AC.ActionData { name: "enter_tab_mode"; text: KI18n.i18nc("@action", "Enter Tab Mode"); icon.name: "tab" }
        AC.ActionData { name: "exit_keyboard_mode"; text: KI18n.i18nc("@action", "Exit Shortcut Mode"); icon.name: "dialog-cancel"; defaultShortcut: "Esc" }
    }

    AC.ActionCollection {
        name: "io.github.snapetech_org.kwing.keyboard_modes.panes"
        text: KI18n.i18nc("@title:group", "Pane Mode")

        AC.ActionData { name: "pane_focus_left"; text: KI18n.i18nc("@action", "Pane Mode: Focus Left"); icon.name: "go-previous"; defaultShortcut: "H" }
        AC.ActionData { name: "pane_focus_right"; text: KI18n.i18nc("@action", "Pane Mode: Focus Right"); icon.name: "go-next"; defaultShortcut: "L" }
        AC.ActionData { name: "pane_focus_up"; text: KI18n.i18nc("@action", "Pane Mode: Focus Up"); icon.name: "go-up"; defaultShortcut: "K" }
        AC.ActionData { name: "pane_focus_down"; text: KI18n.i18nc("@action", "Pane Mode: Focus Down"); icon.name: "go-down"; defaultShortcut: "J" }
        AC.ActionData { name: "pane_resize_left"; text: KI18n.i18nc("@action", "Pane Mode: Resize Left"); icon.name: "go-previous"; defaultShortcut: "Shift+H" }
        AC.ActionData { name: "pane_resize_right"; text: KI18n.i18nc("@action", "Pane Mode: Resize Right"); icon.name: "go-next"; defaultShortcut: "Shift+L" }
        AC.ActionData { name: "pane_resize_up"; text: KI18n.i18nc("@action", "Pane Mode: Resize Up"); icon.name: "go-up"; defaultShortcut: "Shift+K" }
        AC.ActionData { name: "pane_resize_down"; text: KI18n.i18nc("@action", "Pane Mode: Resize Down"); icon.name: "go-down"; defaultShortcut: "Shift+J" }
        AC.ActionData { name: "pane_split_right"; text: KI18n.i18nc("@action", "Pane Mode: Split Right"); icon.name: "view-split-left-right"; defaultShortcut: "R" }
        AC.ActionData { name: "pane_split_below"; text: KI18n.i18nc("@action", "Pane Mode: Split Below"); icon.name: "view-split-top-bottom"; defaultShortcut: "D" }
        AC.ActionData { name: "pane_maximize"; text: KI18n.i18nc("@action", "Pane Mode: Maximize"); icon.name: "view-fullscreen"; defaultShortcut: "M" }
        AC.ActionData { name: "pane_close"; text: KI18n.i18nc("@action", "Pane Mode: Close Pane"); icon.name: "tab-close-other"; defaultShortcut: "X" }
    }

    AC.ActionCollection {
        name: "io.github.snapetech_org.kwing.keyboard_modes.tabs"
        text: KI18n.i18nc("@title:group", "Tab Mode")

        AC.ActionData { name: "tab_previous"; text: KI18n.i18nc("@action", "Tab Mode: Previous Tab"); icon.name: "go-previous"; defaultShortcut: "[" }
        AC.ActionData { name: "tab_next"; text: KI18n.i18nc("@action", "Tab Mode: Next Tab"); icon.name: "go-next"; defaultShortcut: "]" }
        AC.ActionData { name: "tab_move_left"; text: KI18n.i18nc("@action", "Tab Mode: Move Tab Left"); icon.name: "go-previous"; defaultShortcut: "Shift+[" }
        AC.ActionData { name: "tab_move_right"; text: KI18n.i18nc("@action", "Tab Mode: Move Tab Right"); icon.name: "go-next"; defaultShortcut: "Shift+]" }
        AC.ActionData { name: "tab_new"; text: KI18n.i18nc("@action", "Tab Mode: New Tab"); icon.name: "tab-new"; defaultShortcut: "T" }
        AC.ActionData { name: "tab_close"; text: KI18n.i18nc("@action", "Tab Mode: Close Tab"); icon.name: "tab-close"; defaultShortcut: "C" }
        AC.ActionData { name: "tab_rename"; text: KI18n.i18nc("@action", "Tab Mode: Rename Tab"); icon.name: "edit-rename"; defaultShortcut: "E" }
    }

    AC.ActionCollection {
        name: "io.github.snapetech_org.kwing.terminal"
        text: KI18n.i18nc("@title:group", "Terminal")

        AC.ActionData { name: "copy"; text: KI18n.i18nc("@action", "Copy"); icon.name: "edit-copy"; defaultShortcut: "Ctrl+Shift+C" }
        AC.ActionData { name: "copy_with_styles"; text: KI18n.i18nc("@action", "Copy with Styles"); icon.name: "edit-copy" }
        AC.ActionData { name: "copy_with_control_sequences"; text: KI18n.i18nc("@action", "Copy with Control Sequences"); icon.name: "edit-copy" }
        AC.ActionData { name: "render_selection_natively"; text: KI18n.i18nc("@action", "Render Selection Natively"); icon.name: "text-markdown" }
        AC.ActionData { name: "inline_document"; text: KI18n.i18nc("@action", "View Last Inline Document"); icon.name: "document-preview" }
        AC.ActionData { name: "terminal_downloads"; text: KI18n.i18nc("@action", "Terminal Downloads…"); icon.name: "folder-download" }
        AC.ActionData { name: "paste"; text: KI18n.i18nc("@action", "Paste"); icon.name: "edit-paste"; defaultShortcut: "Ctrl+Shift+V"; defaultAlternateShortcut: "Shift+Ins" }
        AC.ActionData { name: "paste_slow"; text: KI18n.i18nc("@action", "Paste Slowly"); icon.name: "edit-paste" }
        AC.ActionData { name: "paste_advanced"; text: KI18n.i18nc("@action", "Advanced Paste"); icon.name: "document-edit" }
        AC.ActionData { name: "paste_escape_special"; text: KI18n.i18nc("@action", "Paste Escaping Special Characters"); icon.name: "edit-paste" }
        AC.ActionData { name: "paste_file_base64"; text: KI18n.i18nc("@action", "Paste File Base64-Encoded"); icon.name: "document-send" }
        AC.ActionData { name: "paste_faster"; text: KI18n.i18nc("@action", "Paste Faster"); icon.name: "go-up" }
        AC.ActionData { name: "paste_slower"; text: KI18n.i18nc("@action", "Paste Slower"); icon.name: "go-down" }
        AC.ActionData { name: "paste_slow_faster"; text: KI18n.i18nc("@action", "Paste Slowly Faster"); icon.name: "go-up" }
        AC.ActionData { name: "paste_slow_slower"; text: KI18n.i18nc("@action", "Paste Slowly Slower"); icon.name: "go-down" }
        AC.ActionData { name: "cancel_slow_paste"; text: KI18n.i18nc("@action", "Cancel Slow Paste"); icon.name: "edit-delete" }
        AC.ActionData { name: "paste_selection"; text: KI18n.i18nc("@action", "Paste Selection"); icon.name: "edit-paste"; defaultShortcut: "Ctrl+Shift+Ins" }
        AC.ActionData { name: "paste_history"; text: KI18n.i18nc("@action", "Paste History…"); icon.name: "edit-paste" }
        AC.ActionData { name: "select_all"; text: KI18n.i18nc("@action", "Select All"); icon.name: "edit-select-all" }
        AC.ActionData { name: "selection_mode"; text: KI18n.i18nc("@action", "Keyboard Selection Mode"); icon.name: "edit-select"; defaultShortcut: "Ctrl+Shift+D" }
        AC.ActionData { name: "local_system"; text: KI18n.i18nc("@action", "Local System Overview…"); icon.name: "utilities-system-monitor" }
        AC.ActionData { name: "workflow_transfer"; text: KI18n.i18nc("@action", "Import and Export Workflows…"); icon.name: "document-import" }
        AC.ActionData { name: "output_watches"; text: KI18n.i18nc("@action", "Output Watches…"); icon.name: "notifications" }
        AC.ActionData { name: "pane_marks"; text: KI18n.i18nc("@action", "Bookmarks and Exit Watch…"); icon.name: "bookmark-new" }
        AC.ActionData { name: "local_files"; text: KI18n.i18nc("@action", "Browse Local Files…"); icon.name: "folder-open" }
        AC.ActionData { name: "recordings"; text: KI18n.i18nc("@action", "Terminal Recordings…"); icon.name: "media-record" }
        AC.ActionData { name: "save_output"; text: KI18n.i18nc("@action", "Save Output As…"); icon.name: "document-save-as"; defaultShortcut: "Ctrl+Shift+S" }
        AC.ActionData { name: "print_selection"; text: KI18n.i18nc("@action", "Print Selected Text…"); icon.name: "document-print" }
        AC.ActionData { name: "save_selected_output"; text: KI18n.i18nc("@action", "Save Selected Text As…"); icon.name: "document-save-as" }
        AC.ActionData { name: "save_redacted_output"; text: KI18n.i18nc("@action", "Save Redacted Output…"); icon.name: "document-save-as" }
        AC.ActionData { name: "clear_history"; text: KI18n.i18nc("@action", "Clear Scrollback"); icon.name: "edit-clear-history" }
        AC.ActionData { name: "reset_terminal"; text: KI18n.i18nc("@action", "Reset Terminal"); icon.name: "view-refresh"; defaultShortcut: "Ctrl+Shift+K"}
        AC.ActionData { name: "find"; text: KI18n.i18nc("@action", "Find…"); icon.name: "edit-find"; defaultShortcut: "Ctrl+Shift+F" }
        AC.StandardActionData { standardAction: AC.StandardActionData.FindNext }
        AC.StandardActionData { standardAction: AC.StandardActionData.FindPrev }
        AC.StandardActionData { standardAction: AC.StandardActionData.ZoomIn; defaultAlternateShortcut: "Ctrl+=" }
        AC.StandardActionData { standardAction: AC.StandardActionData.ZoomOut }
        AC.ActionData { name: "reset_zoom"; text: KI18n.i18nc("@action", "Reset Zoom"); icon.name: "zoom-original"; defaultShortcut: "Ctrl+0" }
        AC.ActionData { name: "scroll_line_up"; text: KI18n.i18nc("@action", "Scroll Up One Line"); icon.name: "go-up"; defaultShortcut: "Shift+Up" }
        AC.ActionData { name: "scroll_line_down"; text: KI18n.i18nc("@action", "Scroll Down One Line"); icon.name: "go-down"; defaultShortcut: "Shift+Down" }
        AC.ActionData { name: "scroll_page_up"; text: KI18n.i18nc("@action", "Scroll Up One Page"); icon.name: "go-up"; defaultShortcut: "Shift+PgUp" }
        AC.ActionData { name: "scroll_page_down"; text: KI18n.i18nc("@action", "Scroll Down One Page"); icon.name: "go-down"; defaultShortcut: "Shift+PgDown" }
        AC.ActionData { name: "previous_prompt"; text: KI18n.i18nc("@action", "Previous Prompt"); icon.name: "go-up" }
        AC.ActionData { name: "next_prompt"; text: KI18n.i18nc("@action", "Next Prompt"); icon.name: "go-down" }
        AC.ActionData { name: "copy_command_output"; text: KI18n.i18nc("@action", "Copy Last Command Output"); icon.name: "edit-copy" }
        AC.ActionData { name: "open_directory"; text: KI18n.i18nc("@action", "Open Current Directory"); icon.name: "folder-open" }
        AC.ActionData { name: "open_link_chooser"; text: KI18n.i18nc("@action", "Open Link…"); icon.name: "insert-link" }
        AC.ActionData { name: "quick_select_text"; text: KI18n.i18nc("@action", "Quick Select Visible Text…"); icon.name: "edit-select-all"; defaultShortcut: "Ctrl+Shift+Space" }
        AC.ActionData { name: "quick_select_words"; text: KI18n.i18nc("@action", "Quick Select a Word…"); icon.name: "edit-select-all" }
        AC.ActionData { name: "pane_history_search"; text: KI18n.i18nc("@action", "Find Across Panes…"); icon.name: "edit-find" }
        AC.ActionData { name: "private_pane"; text: KI18n.i18nc("@action", "Private Workspace Pane"); icon.name: "security-high" }
        AC.ActionData { name: "activity_once"; text: KI18n.i18nc("@action", "Monitor Next Activity"); icon.name: "notifications" }
        AC.ActionData { name: "silence_once"; text: KI18n.i18nc("@action", "Monitor Next Period of Silence"); icon.name: "notifications" }
        AC.ActionData { name: "run_macros"; text: KI18n.i18nc("@action", "Run Macros and Runbooks…"); icon.name: "system-run" }
        AC.ActionData { name: "command_draft"; text: KI18n.i18nc("@action", "Draft Command…"); icon.name: "document-edit" }
        AC.ActionData { name: "session_details"; text: KI18n.i18nc("@action", "Session Details…"); icon.name: "document-properties" }
        AC.ActionData { name: "read_only"; text: KI18n.i18nc("@action", "Read-Only Terminal"); icon.name: "object-locked" }
        AC.ActionData { name: "toggle_background_opacity"; text: KI18n.i18nc("@action", "Toggle Background Transparency"); icon.name: "visibility" }
        AC.ActionData { name: "toggle_retro_effect"; text: KI18n.i18nc("@action", "Toggle CRT Effect"); icon.name: "video-display" }
        AC.ActionData { name: "monitor_activity"; text: KI18n.i18nc("@action", "Monitor for Activity"); icon.name: "notifications" }
        AC.ActionData { name: "monitor_silence"; text: KI18n.i18nc("@action", "Monitor for Silence"); icon.name: "notifications" }
    }
}
