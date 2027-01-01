// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use crate::{MainWindow, WorkspaceAction};
use slint::Model;

struct ActionDefinition {
    id: &'static str,
    label: &'static str,
    description: &'static str,
    shortcut: &'static str,
    search_terms: &'static str,
}

macro_rules! select_tab_action {
    ($number:literal) => {
        ActionDefinition {
            id: concat!("workspace.tab.select-", stringify!($number)),
            label: concat!("Select terminal tab ", stringify!($number)),
            description: concat!(
                "Activate terminal tab ",
                stringify!($number),
                " when it exists."
            ),
            shortcut: concat!("Ctrl+", stringify!($number)),
            search_terms: "switch activate choose numbered tab",
        }
    };
}

const ACTIONS: &[ActionDefinition] = &[
    ActionDefinition {
        id: "appearance.settings",
        label: "Appearance settings",
        description: "Choose the application and terminal theme, and transfer portable preferences.",
        shortcut: "",
        search_terms: "theme color dark light contrast settings preferences named saved local replace profile import export keyboard font",
    },
    ActionDefinition {
        id: "appearance.font.set-default",
        label: "Set current text size as default",
        description: "Save the current terminal text size as the default for this device.",
        shortcut: "",
        search_terms: "font text size typography default save",
    },
    ActionDefinition {
        id: "profiles.export-json",
        label: "Export SSH connection profiles",
        description: "Prepare saved profiles as secret-free JSON in the connection panel.",
        shortcut: "",
        search_terms: "save backup share connection host remote",
    },
    ActionDefinition {
        id: "profiles.import-json",
        label: "Import SSH connection profiles",
        description: "Open the profile JSON editor; review the data and confirm import there.",
        shortcut: "",
        search_terms: "load restore connection host remote",
    },
    ActionDefinition {
        id: "terminal.find",
        label: "Find in scrollback",
        description: "Search the current terminal history.",
        shortcut: "Ctrl+F",
        search_terms: "search history output text",
    },
    ActionDefinition {
        id: "terminal.quick-select",
        label: "Quick Select visible targets",
        description: "Find visible URLs, paths, file and line references, IPv4 and IPv6 addresses, signed/decimal/exponent numbers and hexadecimal IDs. Copy or insert up to 64 ordered targets.",
        shortcut: "",
        search_terms: "quick select visible hint url address path file line ip ipv4 ipv6 number numeric decimal exponent hash copy batch paste",
    },
    ActionDefinition {
        id: "terminal.quick-select.words",
        label: "Quick Select visible words",
        description: "Find visible words and other Quick Select targets, then copy or insert up to 64 ordered targets.",
        shortcut: "",
        search_terms: "quick select word visible hint custom pattern copy batch paste",
    },
    ActionDefinition {
        id: "terminal.command-draft",
        label: "Saved command snippets",
        description: "Save reusable command text, fill typed placeholders, review the exact result and paste it into the active terminal.",
        shortcut: "",
        search_terms: "snippet template draft command recipe reusable saved fill parameters paste",
    },
    ActionDefinition {
        id: "workflow.runbooks",
        label: "Review portable runbooks",
        description: "Edit, export and review versioned runbook definitions before importing them on this device.",
        shortcut: "",
        search_terms: "runbook workflow recipe steps dependencies export import review portable",
    },
    ActionDefinition {
        id: "terminal.search.previous",
        label: "Previous search match",
        description: "Move to the previous match in terminal history.",
        shortcut: "",
        search_terms: "find back earlier previous result",
    },
    ActionDefinition {
        id: "terminal.search.next",
        label: "Next search match",
        description: "Move to the next match in terminal history.",
        shortcut: "",
        search_terms: "find forward later next result",
    },
    ActionDefinition {
        id: "terminal.review",
        label: "Review terminal output",
        description: "Open a read-only terminal selection for search and copy.",
        shortcut: "Ctrl+Shift+C",
        search_terms: "select copy clipboard output text",
    },
    ActionDefinition {
        id: "terminal.paste",
        label: "Paste from clipboard",
        description: "Paste clipboard text into the active terminal and review risky content first.",
        shortcut: "Ctrl+Shift+V",
        search_terms: "clipboard paste input text",
    },
    ActionDefinition {
        id: "terminal.scroll.older",
        label: "Scroll to older output",
        description: "Move one page toward older terminal history.",
        shortcut: "Shift+PageUp",
        search_terms: "scroll up previous history earlier",
    },
    ActionDefinition {
        id: "terminal.scroll.newer",
        label: "Scroll to newer output",
        description: "Move one page toward the live terminal output.",
        shortcut: "Shift+PageDown",
        search_terms: "scroll down next history later",
    },
    ActionDefinition {
        id: "terminal.scroll.latest",
        label: "Return to latest output",
        description: "Follow the current terminal output again.",
        shortcut: "",
        search_terms: "live bottom latest tail prompt",
    },
    ActionDefinition {
        id: "terminal.zoom.in",
        label: "Increase terminal text size",
        description: "Make terminal text larger by half a point.",
        shortcut: "Ctrl++",
        search_terms: "zoom larger font bigger",
    },
    ActionDefinition {
        id: "terminal.zoom.out",
        label: "Decrease terminal text size",
        description: "Make terminal text smaller by half a point.",
        shortcut: "Ctrl+-",
        search_terms: "zoom smaller font",
    },
    ActionDefinition {
        id: "terminal.zoom.reset",
        label: "Reset terminal text size",
        description: "Return terminal text to its saved default size.",
        shortcut: "Ctrl+0",
        search_terms: "zoom normal reset font default",
    },
    ActionDefinition {
        id: "terminal.shortcut-mode",
        label: "Toggle app and terminal shortcuts",
        description: "Choose whether app shortcuts or the terminal receives key combinations.",
        shortcut: "",
        search_terms: "keyboard cli app key mode",
    },
    ActionDefinition {
        id: "session.local",
        label: "Open local shell",
        description: "Start a local terminal session on this device.",
        shortcut: "",
        search_terms: "shell command prompt local",
    },
    ActionDefinition {
        id: "session.attach-multiplexer",
        label: "Attach to a local multiplexer session",
        description: "Review and attach to an existing local tmux, Zellij, or GNU Screen session in a new private tab.",
        shortcut: "",
        search_terms: "tmux zellij screen multiplexer reattach persistent session resume",
    },
    ActionDefinition {
        id: "session.connect-ssh",
        label: "Connect to an SSH host",
        description: "Open the pinned-host SSH connection form.",
        shortcut: "",
        search_terms: "remote server connect login",
    },
    ActionDefinition {
        id: "session.connect-telnet",
        label: "Connect to a Telnet host",
        description: "Open a private legacy Telnet session after reviewing the plaintext warning.",
        shortcut: "",
        search_terms: "remote server console legacy plaintext unencrypted connect login",
    },
    ActionDefinition {
        id: "session.connect-mosh",
        label: "Connect to a Mosh host",
        description: "Open a private roaming terminal through the installed Mosh provider.",
        shortcut: "",
        search_terms: "remote server console mobile shell roaming udp connect login",
    },
    ActionDefinition {
        id: "session.connect-sftp-console",
        label: "Open an interactive SFTP console",
        description: "Open the installed OpenSSH SFTP command line in a private terminal tab.",
        shortcut: "",
        search_terms: "interactive file transfer cli command line terminal connect login",
    },
    ActionDefinition {
        id: "session.reconnect-ssh",
        label: "Reconnect current SSH session",
        description: "Open a new tab with this disconnected session's non-secret route; credentials and any attach command must be reviewed again.",
        shortcut: "",
        search_terms: "retry resume lost closed reconnect remote gateway",
    },
    ActionDefinition {
        id: "session.disconnect",
        label: "Disconnect current session",
        description: "Review and confirm stopping the active session.",
        shortcut: "",
        search_terms: "cancel stop close connection",
    },
    ActionDefinition {
        id: "files.remote-browse",
        label: "Browse remote files",
        description: "Open the SFTP browser to browse remote directories, preview and edit bounded UTF-8 text files, create folders, rename and review deletion of remote items, and transfer files over the active verified SSH connection.",
        shortcut: "",
        search_terms: "remote files sftp browse folder directory server create rename delete remove upload download transfer",
    },
    ActionDefinition {
        id: "ssh.key.import",
        label: "Choose an SSH private key",
        description: "Select a key for one connection attempt. Key text is not saved.",
        shortcut: "",
        search_terms: "identity auth authenticate credentials key file",
    },
    ActionDefinition {
        id: "ssh.key.clear",
        label: "Clear the imported SSH private key",
        description: "Remove the in-memory key selected for the next connection attempt.",
        shortcut: "",
        search_terms: "forget remove erase identity auth",
    },
    ActionDefinition {
        id: "workspace.elevate.tab",
        label: "New elevated tab",
        description: "Review the provider and account before opening a private local session.",
        shortcut: "",
        search_terms: "sudo run0 doas sudoedit root administrator run as user",
    },
    ActionDefinition {
        id: "workspace.elevate.split",
        label: "New elevated split",
        description: "Review the provider and account before opening a private local session.",
        shortcut: "",
        search_terms: "sudo run0 doas sudoedit root administrator run as user",
    },
    ActionDefinition {
        id: "workspace.elevate.edit",
        label: "Edit protected file",
        description: "Review the provider and account before opening a private local session.",
        shortcut: "",
        search_terms: "sudo run0 doas sudoedit root administrator run as user",
    },
    ActionDefinition {
        id: "workspace.tab.new",
        label: "Open a new terminal tab",
        description: "Create an independent terminal session tab.",
        shortcut: "Ctrl+Shift+T",
        search_terms: "new session workspace terminal",
    },
    ActionDefinition {
        id: "workspace.tab.select-previous",
        label: "Select previous terminal tab",
        description: "Activate the session tab immediately to the left.",
        shortcut: "Ctrl+PageUp",
        search_terms: "switch activate choose left back",
    },
    ActionDefinition {
        id: "workspace.tab.select-next",
        label: "Select next terminal tab",
        description: "Activate the session tab immediately to the right.",
        shortcut: "Ctrl+PageDown",
        search_terms: "switch activate choose right forward",
    },
    select_tab_action!(1),
    select_tab_action!(2),
    select_tab_action!(3),
    select_tab_action!(4),
    select_tab_action!(5),
    select_tab_action!(6),
    select_tab_action!(7),
    select_tab_action!(8),
    select_tab_action!(9),
    ActionDefinition {
        id: "workspace.tab.close",
        label: "Close current terminal tab",
        description: "Review and confirm closing the current tab.",
        shortcut: "Ctrl+Shift+W",
        search_terms: "remove tab session",
    },
    ActionDefinition {
        id: "workspace.tab.restore-closed",
        label: "Restore recently closed tab",
        description: "Restore the most recently closed tab with its terminal history; its session stays disconnected.",
        shortcut: "",
        search_terms: "reopen restore undo closed history scrollback",
    },
    ActionDefinition {
        id: "workspace.pane.split-right",
        label: "Split pane right",
        description: "Open a fresh terminal session in a pane to the right of the current pane.",
        shortcut: "",
        search_terms: "split pane side by side horizontal terminal session",
    },
    ActionDefinition {
        id: "workspace.pane.split-down",
        label: "Split pane down",
        description: "Open a fresh terminal session below the current pane.",
        shortcut: "",
        search_terms: "split pane below vertical terminal session",
    },
    ActionDefinition {
        id: "workspace.pane.focus-left",
        label: "Focus pane to the left",
        description: "Move terminal input focus to the nearest pane on the left.",
        shortcut: "",
        search_terms: "navigate select previous pane",
    },
    ActionDefinition {
        id: "workspace.pane.focus-right",
        label: "Focus pane to the right",
        description: "Move terminal input focus to the nearest pane on the right.",
        shortcut: "",
        search_terms: "navigate select next pane",
    },
    ActionDefinition {
        id: "workspace.pane.focus-up",
        label: "Focus pane above",
        description: "Move terminal input focus to the nearest pane above.",
        shortcut: "",
        search_terms: "navigate select previous pane",
    },
    ActionDefinition {
        id: "workspace.pane.focus-down",
        label: "Focus pane below",
        description: "Move terminal input focus to the nearest pane below.",
        shortcut: "",
        search_terms: "navigate select next pane",
    },
    ActionDefinition {
        id: "workspace.pane.resize-horizontal",
        label: "Expand current pane horizontally",
        description: "Move the nearest vertical divider to give the current pane more width.",
        shortcut: "",
        search_terms: "resize pane divider wider columns",
    },
    ActionDefinition {
        id: "workspace.pane.resize-vertical",
        label: "Expand current pane vertically",
        description: "Move the nearest horizontal divider to give the current pane more height.",
        shortcut: "",
        search_terms: "resize pane divider taller rows",
    },
    ActionDefinition {
        id: "workspace.pane.shrink-horizontal",
        label: "Shrink current pane horizontally",
        description: "Move the nearest vertical divider to give the current pane less width.",
        shortcut: "",
        search_terms: "resize pane divider narrower columns",
    },
    ActionDefinition {
        id: "workspace.pane.shrink-vertical",
        label: "Shrink current pane vertically",
        description: "Move the nearest horizontal divider to give the current pane less height.",
        shortcut: "",
        search_terms: "resize pane divider shorter rows",
    },
    ActionDefinition {
        id: "workspace.pane.close",
        label: "Close focused pane",
        description: "Review and close the focused session pane, retaining its terminal output for restoration.",
        shortcut: "",
        search_terms: "close remove pane split session terminal tab",
    },
    ActionDefinition {
        id: "workspace.pane.equalize",
        label: "Equalize pane sizes",
        description: "Balance visible panes while preserving nested split directions.",
        shortcut: "",
        search_terms: "balance panes equal size layout split",
    },
    ActionDefinition {
        id: "workspace.pane.maximize",
        label: "Maximize or restore focused pane",
        description: "Show the focused pane by itself, or restore the previous split layout.",
        shortcut: "",
        search_terms: "maximize expand full screen pane zoom restore split layout",
    },
    ActionDefinition {
        id: "workspace.layout.manage",
        label: "Manage saved pane layouts",
        description: "Save the current split, or open a saved split as fresh sessions.",
        shortcut: "",
        search_terms: "save restore split arrangement workspace layout panes",
    },
    ActionDefinition {
        id: "workspace.window.new",
        label: "Open a new workspace window",
        description: "Create an independent terminal workspace in another desktop window.",
        shortcut: "",
        search_terms: "new window workspace detach session terminal",
    },
    ActionDefinition {
        id: "workspace.window-set.manage",
        label: "Manage saved workspace sets",
        description: "Save, open, remove, or transfer a group of desktop workspace windows.",
        shortcut: "",
        search_terms: "save restore import export copy profile multi window group layout recovery",
    },
    ActionDefinition {
        id: "workspace.tab.move-left",
        label: "Move current tab left",
        description: "Move the current session one position earlier.",
        shortcut: "",
        search_terms: "reorder previous tab",
    },
    ActionDefinition {
        id: "workspace.tab.move-right",
        label: "Move current tab right",
        description: "Move the current session one position later.",
        shortcut: "",
        search_terms: "reorder next tab",
    },
];

#[derive(Clone, Copy, Default)]
struct ActionContext {
    session_active: bool,
    search_open: bool,
    search_query_empty: bool,
    connecting: bool,
    local_supported: bool,
    local_multiplexer_supported: bool,
    elevation_supported: bool,
    ssh_supported: bool,
    telnet_supported: bool,
    mosh_supported: bool,
    sftp_console_supported: bool,
    ssh_reconnect_available: bool,
    gateway_supported: bool,
    remote_files_supported: bool,
    ssh_private_key_supported: bool,
    ssh_private_key_selected: bool,
    workspace_tabs_supported: bool,
    workspace_can_move_left: bool,
    workspace_can_move_right: bool,
    workspace_can_restore: bool,
    workspace_can_split: bool,
    workspace_pane_maximized: bool,
    workspace_windows_supported: bool,
    workspace_tab_count: usize,
    workspace_pane_count: usize,
    history_offset: i32,
    history_lines: i32,
    alternate_screen: bool,
    font_points: f32,
    default_font_points: f32,
    app_shortcuts: bool,
    macos: bool,
}

impl ActionContext {
    fn from_window(window: &MainWindow) -> Self {
        Self {
            session_active: window.get_session_active(),
            search_open: window.get_search_visible(),
            search_query_empty: search_query_empty(window.get_search_query().as_str()),
            connecting: window.get_connecting(),
            elevation_supported: window.get_elevation_supported(),
            local_supported: window.get_local_supported(),
            local_multiplexer_supported: window.get_local_multiplexer_supported(),
            ssh_supported: window.get_ssh_supported(),
            telnet_supported: window.get_telnet_supported(),
            mosh_supported: window.get_mosh_supported(),
            sftp_console_supported: window.get_sftp_console_supported(),
            ssh_reconnect_available: window.get_ssh_reconnect_available(),
            gateway_supported: window.get_gateway_supported(),
            remote_files_supported: window.get_remote_files_supported(),
            ssh_private_key_supported: window.get_ssh_private_key_supported(),
            ssh_private_key_selected: window.get_ssh_private_key_selected(),
            workspace_tabs_supported: window.get_workspace_tabs_supported(),
            workspace_can_move_left: window.get_workspace_can_move_left(),
            workspace_can_move_right: window.get_workspace_can_move_right(),
            workspace_can_restore: window.get_workspace_can_restore(),
            workspace_can_split: window.get_workspace_can_split(),
            workspace_pane_maximized: window.get_workspace_pane_maximized(),
            workspace_windows_supported: window.get_workspace_windows_supported(),
            workspace_tab_count: window.get_workspace_tabs().row_count(),
            workspace_pane_count: window.get_workspace_panes().row_count(),
            history_offset: window.get_history_offset(),
            history_lines: window.get_history_lines(),
            alternate_screen: window.get_alternate_screen(),
            font_points: window.get_font_pt(),
            default_font_points: window.get_default_font_pt(),
            app_shortcuts: window.get_app_shortcuts(),
            macos: window.get_macos(),
        }
    }

    fn availability(self, id: &str) -> (bool, &'static str) {
        if let Some(index) = id
            .strip_prefix("workspace.tab.select-")
            .and_then(|number| number.parse::<usize>().ok())
            .filter(|number| (1..=9).contains(number))
        {
            return (
                self.workspace_tabs_supported
                    && index <= self.workspace_tab_count
                    && !self.connecting,
                if !self.workspace_tabs_supported {
                    "Session tabs are unavailable on this platform."
                } else if self.connecting {
                    "Wait for the current connection attempt to finish."
                } else if index <= self.workspace_tab_count {
                    ""
                } else {
                    "That numbered session tab does not exist."
                },
            );
        }
        match id {
            "terminal.search.previous" | "terminal.search.next" => (
                self.session_active && self.search_open && !self.search_query_empty,
                if !self.session_active {
                    "Connect to a session first."
                } else if !self.search_open {
                    "Open terminal search first."
                } else if self.search_query_empty {
                    "Enter search text first."
                } else {
                    ""
                },
            ),
            "terminal.review" => (
                self.session_active,
                if self.session_active {
                    ""
                } else {
                    "Connect to a session first."
                },
            ),
            "terminal.quick-select" | "terminal.quick-select.words" => (
                self.session_active,
                if self.session_active {
                    ""
                } else {
                    "Connect to a session first."
                },
            ),
            "terminal.paste" => (
                self.session_active && !self.gateway_supported,
                if self.gateway_supported {
                    "Use the browser's paste shortcut while the terminal input is focused."
                } else if self.session_active {
                    ""
                } else {
                    "Connect to a session first."
                },
            ),
            "terminal.scroll.older" => (
                !self.alternate_screen && self.history_offset < self.history_lines,
                if !self.alternate_screen && self.history_offset < self.history_lines {
                    ""
                } else {
                    "There is no older primary-screen history to show."
                },
            ),
            "terminal.scroll.newer" | "terminal.scroll.latest" => (
                !self.alternate_screen && self.history_offset > 0,
                if !self.alternate_screen && self.history_offset > 0 {
                    ""
                } else {
                    "The terminal is already at its latest output."
                },
            ),
            "terminal.zoom.in" => (
                self.font_points < 72.0,
                if self.font_points < 72.0 {
                    ""
                } else {
                    "Terminal text is already at its largest size."
                },
            ),
            "terminal.zoom.out" => (
                self.font_points > 6.0,
                if self.font_points > 6.0 {
                    ""
                } else {
                    "Terminal text is already at its smallest size."
                },
            ),
            "terminal.zoom.reset" | "appearance.font.set-default" => (
                self.font_points != self.default_font_points,
                if self.font_points != self.default_font_points {
                    ""
                } else {
                    "Terminal text is already at its saved default size."
                },
            ),
            "session.local" => (
                self.local_supported && !self.session_active && !self.connecting,
                if !self.local_supported {
                    "Local shells are unavailable on this platform."
                } else if self.connecting {
                    "Wait for the current connection attempt to finish."
                } else if self.session_active {
                    "Disconnect the current session before opening a local shell."
                } else {
                    ""
                },
            ),
            "session.attach-multiplexer" => (
                self.local_multiplexer_supported && !self.connecting,
                if !self.local_multiplexer_supported {
                    "Local multiplexer attachment is unavailable on this platform."
                } else if self.connecting {
                    "Wait for the current connection attempt to finish."
                } else {
                    ""
                },
            ),
            "session.connect-ssh" => (
                self.ssh_supported
                    && !self.connecting
                    && !(self.gateway_supported && self.session_active),
                if !self.ssh_supported {
                    "SSH connections are unavailable on this platform."
                } else if self.connecting {
                    "Wait for the current connection attempt to finish."
                } else if self.gateway_supported && self.session_active {
                    "Open a new terminal tab before connecting another gateway session."
                } else {
                    ""
                },
            ),
            "session.connect-telnet" => (
                self.telnet_supported && !self.connecting,
                if !self.telnet_supported {
                    "The Telnet provider is unavailable on this platform or not installed."
                } else if self.connecting {
                    "Wait for the current connection attempt to finish."
                } else {
                    ""
                },
            ),
            "session.connect-mosh" => (
                self.mosh_supported && !self.connecting,
                if !self.mosh_supported {
                    "The Mosh provider is unavailable on this platform or not installed."
                } else if self.connecting {
                    "Wait for the current connection attempt to finish."
                } else {
                    ""
                },
            ),
            "session.connect-sftp-console" => (
                self.sftp_console_supported && !self.connecting,
                if !self.sftp_console_supported {
                    "The system SFTP client is unavailable on this platform or not installed."
                } else if self.connecting {
                    "Wait for the current connection attempt to finish."
                } else {
                    ""
                },
            ),
            "session.disconnect" => (
                self.session_active || self.connecting,
                if self.session_active || self.connecting {
                    ""
                } else {
                    "There is no active session or connection attempt."
                },
            ),
            "session.reconnect-ssh" => (
                self.ssh_supported && self.ssh_reconnect_available && !self.connecting,
                if !self.ssh_supported {
                    "SSH connections are unavailable on this platform."
                } else if self.connecting {
                    "Wait for the current connection attempt to finish."
                } else if self.ssh_reconnect_available {
                    ""
                } else {
                    "There is no disconnected SSH route to reconnect."
                },
            ),
            "files.remote-browse" => (
                self.session_active && self.remote_files_supported && !self.connecting,
                if self.connecting {
                    "Wait for the current connection attempt to finish."
                } else if self.remote_files_supported && self.session_active {
                    ""
                } else {
                    "Connect to a native SSH session first."
                },
            ),
            "ssh.key.import" => (
                self.ssh_private_key_supported && !self.connecting,
                if !self.ssh_private_key_supported {
                    "Private-key import is unavailable on this platform."
                } else if self.connecting {
                    "Wait for the current connection attempt to finish."
                } else {
                    ""
                },
            ),
            "ssh.key.clear" => (
                self.ssh_private_key_supported && self.ssh_private_key_selected && !self.connecting,
                if !self.ssh_private_key_supported {
                    "Private-key import is unavailable on this platform."
                } else if self.connecting {
                    "Wait for the current connection attempt to finish."
                } else if !self.ssh_private_key_selected {
                    "There is no imported private key to clear."
                } else {
                    ""
                },
            ),
            "workspace.elevate.tab" | "workspace.elevate.split" | "workspace.elevate.edit" => {
                let available = self.elevation_supported
                    && !self.connecting
                    && (id != "workspace.elevate.split" || self.workspace_can_split);
                (
                    available,
                    if available {
                        ""
                    } else if !self.elevation_supported {
                        "Requires a local Unix desktop."
                    } else if self.connecting {
                        "Wait for the connection to finish."
                    } else {
                        "The pane limit has been reached."
                    },
                )
            }
            "workspace.tab.new" | "workspace.tab.close" => (
                self.workspace_tabs_supported && !self.connecting,
                if !self.workspace_tabs_supported {
                    "Session tabs are unavailable on this platform."
                } else if self.connecting {
                    "Wait for the current connection attempt to finish."
                } else {
                    ""
                },
            ),
            "workspace.tab.restore-closed" => (
                self.workspace_tabs_supported && self.workspace_can_restore && !self.connecting,
                if !self.workspace_tabs_supported {
                    "Session tabs are unavailable on this platform."
                } else if self.connecting {
                    "Wait for the current connection attempt to finish."
                } else if self.workspace_can_restore {
                    ""
                } else {
                    "There are no recently closed tabs to restore."
                },
            ),
            "workspace.pane.split-right" | "workspace.pane.split-down" => (
                self.workspace_tabs_supported && self.workspace_can_split && !self.connecting,
                if !self.workspace_tabs_supported {
                    "Session tabs are unavailable on this platform."
                } else if self.connecting {
                    "Wait for the current connection attempt to finish."
                } else if self.workspace_can_split {
                    ""
                } else {
                    "The workspace already has four visible panes."
                },
            ),
            "workspace.pane.maximize" => {
                let available = self.workspace_tabs_supported
                    && (self.workspace_pane_count > 1 || self.workspace_pane_maximized)
                    && !self.connecting;
                (
                    available,
                    if !self.workspace_tabs_supported {
                        "Session tabs are unavailable on this platform."
                    } else if self.connecting {
                        "Wait for the current connection attempt to finish."
                    } else if available {
                        ""
                    } else {
                        "Split a terminal pane first."
                    },
                )
            }
            "workspace.pane.focus-left"
            | "workspace.pane.focus-right"
            | "workspace.pane.focus-up"
            | "workspace.pane.focus-down"
            | "workspace.pane.resize-horizontal"
            | "workspace.pane.resize-vertical"
            | "workspace.pane.shrink-horizontal"
            | "workspace.pane.shrink-vertical"
            | "workspace.pane.close"
            | "workspace.pane.equalize" => (
                self.workspace_tabs_supported && self.workspace_pane_count > 1 && !self.connecting,
                if !self.workspace_tabs_supported {
                    "Session tabs are unavailable on this platform."
                } else if self.connecting {
                    "Wait for the current connection attempt to finish."
                } else if self.workspace_pane_count > 1 {
                    ""
                } else {
                    "Split a terminal pane first."
                },
            ),
            "workspace.layout.manage" => (
                self.workspace_tabs_supported,
                if self.workspace_tabs_supported {
                    ""
                } else {
                    "Session layouts are unavailable on this platform."
                },
            ),
            "workspace.window.new" => (
                self.workspace_windows_supported,
                if self.workspace_windows_supported {
                    ""
                } else {
                    "Separate workspace windows are unavailable on this platform."
                },
            ),
            "workspace.window-set.manage" => (
                self.workspace_windows_supported,
                if self.workspace_windows_supported {
                    ""
                } else {
                    "Saved multi-window workspaces are unavailable on this platform."
                },
            ),
            "workspace.tab.move-left" | "workspace.tab.select-previous" => (
                self.workspace_tabs_supported && self.workspace_can_move_left && !self.connecting,
                if !self.workspace_tabs_supported {
                    "Session tabs are unavailable on this platform."
                } else if self.connecting {
                    "Wait for the current connection attempt to finish."
                } else if self.workspace_can_move_left {
                    ""
                } else {
                    "There is no previous session tab."
                },
            ),
            "workspace.tab.move-right" | "workspace.tab.select-next" => (
                self.workspace_tabs_supported && self.workspace_can_move_right && !self.connecting,
                if !self.workspace_tabs_supported {
                    "Session tabs are unavailable on this platform."
                } else if self.connecting {
                    "Wait for the current connection attempt to finish."
                } else if self.workspace_can_move_right {
                    ""
                } else {
                    "There is no next session tab."
                },
            ),
            _ => (true, ""),
        }
    }
}

fn search_query_empty(query: &str) -> bool {
    query.trim().is_empty()
}

pub fn search(query: &str, window: &MainWindow) -> Vec<WorkspaceAction> {
    search_with_preferences(
        query,
        ActionContext::from_window(window),
        &crate::action_preferences::load(),
    )
}

#[cfg(test)]
fn search_with_context(query: &str, context: ActionContext) -> Vec<WorkspaceAction> {
    search_with_preferences(
        query,
        context,
        &crate::action_preferences::ActionPreferences::default(),
    )
}

fn search_with_preferences(
    query: &str,
    context: ActionContext,
    preferences: &crate::action_preferences::ActionPreferences,
) -> Vec<WorkspaceAction> {
    let query = query.trim().to_lowercase();
    let mut results: Vec<_> = ACTIONS
        .iter()
        .enumerate()
        .map(|action| {
            let (index, action) = action;
            (
                index,
                action,
                crate::appearance::translate(action.label),
                crate::appearance::translate(action.description),
            )
        })
        .filter(|(_, action, label, description)| {
            query.is_empty()
                || query.split_whitespace().all(|term| {
                    label.to_lowercase().contains(term)
                        || description.to_lowercase().contains(term)
                        || action.id.contains(term)
                        || action.search_terms.contains(term)
                })
        })
        .map(|(index, action, label, description)| {
            let (enabled, reason) = context.availability(action.id);
            let shortcut = if action.id == "terminal.paste" && context.macos {
                "⌘+V".to_owned()
            } else if action.id == "terminal.paste" {
                action.shortcut.to_owned()
            } else if !context.app_shortcuts && action.shortcut.starts_with("Ctrl+") {
                String::new()
            } else if context.macos && action.id == "workspace.tab.new" {
                "⌘+T".to_owned()
            } else if context.macos && action.id == "workspace.tab.close" {
                "⌘+W".to_owned()
            } else if context.macos && action.shortcut.starts_with("Ctrl+") {
                action.shortcut.replacen("Ctrl+", "⌘+", 1)
            } else {
                action.shortcut.to_owned()
            };
            let pinned = preferences.pinned.iter().any(|id| id == action.id);
            let recent = preferences.recent.iter().any(|id| id == action.id);
            (
                index,
                WorkspaceAction {
                    id: action.id.into(),
                    label: label.into(),
                    description: description.into(),
                    shortcut: shortcut.into(),
                    enabled,
                    unavailable_reason: crate::appearance::translate(reason).into(),
                    pinned,
                    recent,
                },
            )
        })
        .collect();
    results.sort_by_key(|(catalog_index, action)| {
        if let Some(index) = preferences
            .pinned
            .iter()
            .position(|id| id == action.id.as_str())
        {
            (0, index, *catalog_index)
        } else if let Some(index) = preferences
            .recent
            .iter()
            .position(|id| id == action.id.as_str())
        {
            (1, index, *catalog_index)
        } else {
            (2, *catalog_index, *catalog_index)
        }
    });
    results.into_iter().map(|(_, action)| action).collect()
}

pub fn contains_action_id(id: &str) -> bool {
    ACTIONS.iter().any(|action| action.id == id)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn catalog_search_is_case_insensitive_and_keeps_stable_action_ids() {
        let matches = search_with_context("  SSH REMOTE LOGIN  ", ActionContext::default());
        assert_eq!(matches.len(), 1);
        assert_eq!(matches[0].id.as_str(), "session.connect-ssh");
        assert_eq!(matches[0].label.as_str(), "Connect to an SSH host");

        let by_id = search_with_context("TERMINAL.ZOOM.RESET", ActionContext::default());
        assert_eq!(by_id.len(), 1);
        assert_eq!(by_id[0].id.as_str(), "terminal.zoom.reset");

        let settings = search_with_context("portable settings profile", ActionContext::default());
        assert_eq!(settings.len(), 1);
        assert_eq!(settings[0].id.as_str(), "appearance.settings");

        let named_settings =
            search_with_context("named settings profile", ActionContext::default());
        assert_eq!(named_settings.len(), 1);
        assert_eq!(named_settings[0].id.as_str(), "appearance.settings");

        let mux = search_with_context("reattach persistent tmux", ActionContext::default());
        assert_eq!(mux.len(), 1);
        assert_eq!(mux[0].id.as_str(), "session.attach-multiplexer");
        assert!(!mux[0].enabled);
    }

    #[test]
    fn pinned_and_recent_actions_keep_their_saved_order_ahead_of_other_results() {
        let preferences = crate::action_preferences::ActionPreferences {
            version: 1,
            pinned: vec![
                "session.connect-ssh".to_owned(),
                "appearance.settings".to_owned(),
            ],
            recent: vec!["terminal.find".to_owned(), "session.connect-ssh".to_owned()],
        };
        let actions = search_with_preferences("", ActionContext::default(), &preferences);
        assert_eq!(actions[0].id.as_str(), "session.connect-ssh");
        assert!(actions[0].pinned && actions[0].recent);
        assert_eq!(actions[1].id.as_str(), "appearance.settings");
        assert!(actions[1].pinned);
        assert_eq!(actions[2].id.as_str(), "terminal.find");
        assert!(!actions[2].pinned && actions[2].recent);

        let filtered = search_with_preferences(
            "session.connect-ssh",
            ActionContext::default(),
            &preferences,
        );
        assert_eq!(filtered.len(), 1);
        assert_eq!(filtered[0].id.as_str(), "session.connect-ssh");
    }

    #[test]
    fn ssh_reconnect_requires_a_disconnected_route_and_idle_connection_state() {
        let disconnected = search_with_context("reconnect current ssh", ActionContext::default())
            .into_iter()
            .next()
            .expect("SSH reconnect action");
        assert_eq!(disconnected.id.as_str(), "session.reconnect-ssh");
        assert!(!disconnected.enabled);
        assert_eq!(
            disconnected.unavailable_reason.as_str(),
            "SSH connections are unavailable on this platform."
        );

        let available = ActionContext {
            ssh_supported: true,
            ssh_reconnect_available: true,
            ..Default::default()
        }
        .availability("session.reconnect-ssh");
        assert_eq!(available, (true, ""));

        let connecting = ActionContext {
            ssh_supported: true,
            ssh_reconnect_available: true,
            connecting: true,
            ..Default::default()
        }
        .availability("session.reconnect-ssh");
        assert_eq!(
            connecting,
            (false, "Wait for the current connection attempt to finish.")
        );
    }

    #[test]
    fn telnet_action_requires_an_installed_native_provider_and_idle_workspace() {
        let unavailable = search_with_context("connect telnet", ActionContext::default())
            .into_iter()
            .next()
            .expect("Telnet action");
        assert_eq!(unavailable.id.as_str(), "session.connect-telnet");
        assert!(!unavailable.enabled);
        assert_eq!(
            unavailable.unavailable_reason.as_str(),
            "The Telnet provider is unavailable on this platform or not installed."
        );

        let available = search_with_context(
            "connect telnet",
            ActionContext {
                telnet_supported: true,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("available Telnet action");
        assert!(available.enabled);

        let connecting = search_with_context(
            "connect telnet",
            ActionContext {
                telnet_supported: true,
                connecting: true,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("connecting Telnet action");
        assert!(!connecting.enabled);
        assert_eq!(
            connecting.unavailable_reason.as_str(),
            "Wait for the current connection attempt to finish."
        );
    }

    #[test]
    fn mosh_action_requires_an_installed_unix_desktop_provider_and_idle_workspace() {
        let unavailable = search_with_context("connect mosh", ActionContext::default())
            .into_iter()
            .next()
            .expect("Mosh action");
        assert_eq!(unavailable.id.as_str(), "session.connect-mosh");
        assert!(!unavailable.enabled);
        assert_eq!(
            unavailable.unavailable_reason.as_str(),
            "The Mosh provider is unavailable on this platform or not installed."
        );

        let available = search_with_context(
            "connect mosh",
            ActionContext {
                mosh_supported: true,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("available Mosh action");
        assert!(available.enabled);

        let connecting = search_with_context(
            "connect mosh",
            ActionContext {
                mosh_supported: true,
                connecting: true,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("connecting Mosh action");
        assert!(!connecting.enabled);
        assert_eq!(
            connecting.unavailable_reason.as_str(),
            "Wait for the current connection attempt to finish."
        );
    }

    #[test]
    fn sftp_console_action_requires_an_installed_native_provider_and_idle_workspace() {
        let unavailable = search_with_context("interactive sftp", ActionContext::default())
            .into_iter()
            .next()
            .expect("interactive SFTP action");
        assert_eq!(unavailable.id.as_str(), "session.connect-sftp-console");
        assert!(!unavailable.enabled);
        assert_eq!(
            unavailable.unavailable_reason.as_str(),
            "The system SFTP client is unavailable on this platform or not installed."
        );

        let available = search_with_context(
            "interactive sftp",
            ActionContext {
                sftp_console_supported: true,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("available interactive SFTP action");
        assert!(available.enabled);

        let connecting = search_with_context(
            "interactive sftp",
            ActionContext {
                sftp_console_supported: true,
                connecting: true,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("connecting interactive SFTP action");
        assert!(!connecting.enabled);
        assert_eq!(
            connecting.unavailable_reason.as_str(),
            "Wait for the current connection attempt to finish."
        );
    }

    #[test]
    fn elevation_requires_a_supported_idle_desktop_and_split_capacity() {
        let unsupported = search_with_context("run0", ActionContext::default());
        assert_eq!(unsupported.len(), 3);
        assert!(unsupported.iter().all(|action| !action.enabled));
        let desktop = ActionContext {
            elevation_supported: true,
            ..Default::default()
        };
        assert!(desktop.availability("workspace.elevate.tab").0);
        assert!(desktop.availability("workspace.elevate.edit").0);
        assert!(!desktop.availability("workspace.elevate.split").0);
        assert!(
            ActionContext {
                workspace_can_split: true,
                ..desktop
            }
            .availability("workspace.elevate.split")
            .0
        );
        let busy = ActionContext {
            connecting: true,
            ..desktop
        };
        assert!(
            search_with_context("sudo", busy)
                .iter()
                .all(|action| !action.enabled)
        );
    }

    #[test]
    fn unavailable_actions_include_a_reason_and_follow_live_context() {
        let context = ActionContext::default();
        let local = search_with_context("local shell", context)
            .into_iter()
            .next()
            .expect("local shell action");
        assert!(!local.enabled);
        assert_eq!(
            local.unavailable_reason.as_str(),
            "Local shells are unavailable on this platform."
        );

        let local = search_with_context(
            "local shell",
            ActionContext {
                local_supported: true,
                ..context
            },
        )
        .into_iter()
        .next()
        .expect("local shell action");
        assert!(local.enabled);
        assert_eq!(local.unavailable_reason.as_str(), "");

        let mux = search_with_context("attach to local multiplexer", context)
            .into_iter()
            .next()
            .expect("multiplexer attach action");
        assert!(!mux.enabled);
        assert_eq!(
            mux.unavailable_reason.as_str(),
            "Local multiplexer attachment is unavailable on this platform."
        );
        let available_mux = search_with_context(
            "attach to local multiplexer",
            ActionContext {
                local_multiplexer_supported: true,
                ..context
            },
        );
        assert!(available_mux[0].enabled);
        let busy_mux = search_with_context(
            "attach to local multiplexer",
            ActionContext {
                local_multiplexer_supported: true,
                connecting: true,
                ..context
            },
        );
        assert!(!busy_mux[0].enabled);
    }

    #[test]
    fn search_match_actions_require_an_open_search_and_query() {
        let unavailable = search_with_context("previous search match", ActionContext::default())
            .into_iter()
            .next()
            .expect("previous search action");
        assert_eq!(unavailable.id.as_str(), "terminal.search.previous");
        assert!(!unavailable.enabled);
        assert_eq!(
            unavailable.unavailable_reason.as_str(),
            "Connect to a session first."
        );

        let available = search_with_context(
            "next search match",
            ActionContext {
                session_active: true,
                search_open: true,
                search_query_empty: false,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("next search action");
        assert_eq!(available.id.as_str(), "terminal.search.next");
        assert!(available.enabled);
        assert_eq!(available.unavailable_reason.as_str(), "");
    }

    #[test]
    fn whitespace_only_search_text_does_not_enable_match_navigation() {
        assert!(search_query_empty(" \t\n"));
        assert!(!search_query_empty("  prompt  "));
    }

    #[test]
    fn shortcuts_follow_the_active_platform_and_app_mode() {
        let default = search_with_context("find", ActionContext::default())
            .into_iter()
            .next()
            .expect("find action");
        assert_eq!(default.shortcut.as_str(), "");

        let app_mode = search_with_context(
            "find",
            ActionContext {
                app_shortcuts: true,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("find action");
        assert_eq!(app_mode.shortcut.as_str(), "Ctrl+F");

        let macos = search_with_context(
            "find",
            ActionContext {
                app_shortcuts: true,
                macos: true,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("find action");
        assert_eq!(macos.shortcut.as_str(), "⌘+F");

        let previous_tab = search_with_context(
            "select previous tab",
            ActionContext {
                app_shortcuts: true,
                workspace_tabs_supported: true,
                workspace_can_move_left: true,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("previous tab action");
        assert_eq!(previous_tab.shortcut.as_str(), "Ctrl+PageUp");

        let next_tab = search_with_context(
            "select next tab",
            ActionContext {
                app_shortcuts: true,
                macos: true,
                workspace_tabs_supported: true,
                workspace_can_move_right: true,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("next tab action");
        assert_eq!(next_tab.shortcut.as_str(), "⌘+PageDown");

        let new_tab = search_with_context(
            "open a new terminal tab",
            ActionContext {
                app_shortcuts: true,
                macos: true,
                workspace_tabs_supported: true,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("new tab action");
        assert_eq!(new_tab.shortcut.as_str(), "⌘+T");

        let close_tab = search_with_context(
            "close current terminal tab",
            ActionContext {
                app_shortcuts: true,
                macos: true,
                workspace_tabs_supported: true,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("close tab action");
        assert_eq!(close_tab.shortcut.as_str(), "⌘+W");

        let tab_three = search_with_context(
            "select terminal tab 3",
            ActionContext {
                app_shortcuts: true,
                macos: true,
                workspace_tabs_supported: true,
                workspace_tab_count: 3,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("numbered tab action");
        assert_eq!(tab_three.id.as_str(), "workspace.tab.select-3");
        assert_eq!(tab_three.shortcut.as_str(), "⌘+3");
        assert!(tab_three.enabled);

        let missing_tab = search_with_context(
            "select terminal tab 4",
            ActionContext {
                app_shortcuts: true,
                workspace_tabs_supported: true,
                workspace_tab_count: 3,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("numbered tab action");
        assert!(!missing_tab.enabled);
        assert!(missing_tab.unavailable_reason.contains("does not exist"));
    }

    #[test]
    fn paste_action_uses_platform_shortcuts_and_explains_gateway_route() {
        let native = search_with_context(
            "paste clipboard",
            ActionContext {
                session_active: true,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("paste action");
        assert_eq!(native.id.as_str(), "terminal.paste");
        assert!(native.enabled);
        assert_eq!(native.shortcut.as_str(), "Ctrl+Shift+V");

        let macos = search_with_context(
            "paste clipboard",
            ActionContext {
                session_active: true,
                macos: true,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("paste action");
        assert_eq!(macos.shortcut.as_str(), "⌘+V");

        let browser = search_with_context(
            "paste clipboard",
            ActionContext {
                session_active: true,
                gateway_supported: true,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("paste action");
        assert!(!browser.enabled);
        assert!(
            browser
                .unavailable_reason
                .contains("browser's paste shortcut")
        );
    }

    #[test]
    fn gateway_connections_require_an_idle_tab() {
        let connecting = search_with_context(
            "connect ssh login",
            ActionContext {
                ssh_supported: true,
                gateway_supported: true,
                session_active: true,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("SSH connection action");
        assert!(!connecting.enabled);
        assert!(connecting.unavailable_reason.contains("new terminal tab"));

        let idle = search_with_context(
            "connect ssh login",
            ActionContext {
                ssh_supported: true,
                gateway_supported: true,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("SSH connection action");
        assert!(idle.enabled);
    }

    #[test]
    fn font_actions_follow_the_saved_default_size() {
        let changed = ActionContext {
            font_points: 14.0,
            default_font_points: 10.5,
            ..ActionContext::default()
        };
        let reset = search_with_context("reset font", changed)
            .into_iter()
            .next()
            .expect("reset text size action");
        assert_eq!(reset.id.as_str(), "terminal.zoom.reset");
        assert!(reset.enabled);

        let save = search_with_context("save current font default", changed)
            .into_iter()
            .next()
            .expect("save default text size action");
        assert_eq!(save.id.as_str(), "appearance.font.set-default");
        assert!(save.enabled);

        let default = ActionContext {
            font_points: 10.5,
            default_font_points: 10.5,
            ..ActionContext::default()
        };
        assert!(!search_with_context("reset font", default)[0].enabled);
        assert!(!search_with_context("save current font default", default)[0].enabled);
    }

    #[test]
    fn private_key_actions_follow_platform_and_selection_state() {
        let unavailable = search_with_context("choose ssh private key", ActionContext::default())
            .into_iter()
            .next()
            .expect("private key import action");
        assert!(!unavailable.enabled);

        let selected = ActionContext {
            ssh_private_key_supported: true,
            ssh_private_key_selected: true,
            ..ActionContext::default()
        };
        let clear = search_with_context("clear imported private key", selected)
            .into_iter()
            .next()
            .expect("private key clear action");
        assert!(clear.enabled);

        let connecting = ActionContext {
            connecting: true,
            ..selected
        };
        assert!(!search_with_context("clear imported private key", connecting)[0].enabled);
    }

    #[test]
    fn remote_file_action_requires_an_active_session_with_file_support() {
        let unavailable = search_with_context("remote file browser", ActionContext::default())
            .into_iter()
            .next()
            .expect("remote file browser action");
        assert_eq!(unavailable.id.as_str(), "files.remote-browse");
        assert!(!unavailable.enabled);

        let available = ActionContext {
            session_active: true,
            remote_files_supported: true,
            ..ActionContext::default()
        };
        assert!(search_with_context("remote file browser", available)[0].enabled);

        let gateway = ActionContext {
            session_active: true,
            gateway_supported: true,
            remote_files_supported: false,
            ..ActionContext::default()
        };
        assert!(!search_with_context("remote file browser", gateway)[0].enabled);

        let gateway_with_remote_files = ActionContext {
            remote_files_supported: true,
            ..gateway
        };
        assert!(search_with_context("remote file browser", gateway_with_remote_files)[0].enabled);
    }

    #[test]
    fn tab_selection_actions_follow_workspace_edges() {
        let context = ActionContext {
            workspace_tabs_supported: true,
            workspace_can_move_right: true,
            ..ActionContext::default()
        };
        let previous = search_with_context("select previous tab", context)
            .into_iter()
            .next()
            .expect("previous tab action");
        assert_eq!(previous.id.as_str(), "workspace.tab.select-previous");
        assert!(!previous.enabled);

        let next = search_with_context("select next tab", context)
            .into_iter()
            .next()
            .expect("next tab action");
        assert_eq!(next.id.as_str(), "workspace.tab.select-next");
        assert!(next.enabled);

        let connecting = ActionContext {
            connecting: true,
            ..context
        };
        assert!(!search_with_context("select next tab", connecting)[0].enabled);
    }

    #[test]
    fn restoring_closed_tab_requires_retained_history_and_idle_connection_state() {
        let unavailable = search_with_context(
            "restore recently closed tab",
            ActionContext {
                workspace_tabs_supported: true,
                ..ActionContext::default()
            },
        )
        .into_iter()
        .next()
        .expect("restore tab action");
        assert_eq!(unavailable.id.as_str(), "workspace.tab.restore-closed");
        assert!(!unavailable.enabled);
        assert_eq!(
            unavailable.unavailable_reason.as_str(),
            "There are no recently closed tabs to restore."
        );

        let available_context = ActionContext {
            workspace_tabs_supported: true,
            workspace_can_restore: true,
            ..ActionContext::default()
        };
        assert!(search_with_context("restore recently closed tab", available_context)[0].enabled);
        assert!(
            !search_with_context(
                "restore recently closed tab",
                ActionContext {
                    connecting: true,
                    ..available_context
                }
            )[0]
            .enabled
        );
    }

    #[test]
    fn pane_actions_follow_split_capacity_and_visible_panes() {
        let single = ActionContext {
            workspace_tabs_supported: true,
            workspace_can_split: true,
            ..ActionContext::default()
        };
        assert!(search_with_context("split pane right", single)[0].enabled);
        assert!(!search_with_context("focus pane left", single)[0].enabled);

        let split = ActionContext {
            workspace_pane_count: 2,
            ..single
        };
        assert!(search_with_context("focus pane left", split)[0].enabled);
        assert!(search_with_context("expand current pane horizontally", split)[0].enabled);
        assert!(search_with_context("close focused pane", split)[0].enabled);
        assert!(search_with_context("equalize pane sizes", split)[0].enabled);
        assert!(search_with_context("maximize focused pane", split)[0].enabled);
        assert!(!search_with_context("maximize focused pane", single)[0].enabled);

        let maximized = ActionContext {
            workspace_pane_count: 1,
            workspace_pane_maximized: true,
            ..single
        };
        assert!(search_with_context("maximize focused pane", maximized)[0].enabled);

        let full = ActionContext {
            workspace_can_split: false,
            ..split
        };
        assert!(!search_with_context("split pane right", full)[0].enabled);
    }
}
