// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use crate::session::{
    RemoteQueuedTransfer, RemoteTransferDirection, RemoteTransferProgress, SessionTransport,
    TransportState,
};
use crate::{
    MainWindow, WorkspaceDivider, WorkspacePane, WorkspaceTab, host_keys, pane_layout::Direction,
    pane_layout::Orientation, pane_layout::PaneTemplate, private_key_import,
    terminal_core::TerminalCore, terminal_grid, update_history, update_review,
    update_terminal_view, workspace_layouts, workspace_order, workspace_sets,
};
use slint::{ComponentHandle, Model};
use std::cell::{Cell, RefCell};
use std::collections::VecDeque;
use std::rc::{Rc, Weak};
use std::time::{Duration, Instant};
use zeroize::Zeroizing;

const MAX_RECENTLY_CLOSED_TABS: usize = 4;
const MAX_CLOSE_OUTPUT_BYTES: usize = 1024 * 1024;

#[cfg_attr(any(target_os = "android", target_os = "ios"), allow(dead_code))]
enum PendingRemoteFileTransfer {
    Upload {
        parent: String,
        name: String,
        local_path: std::path::PathBuf,
        overwrite: bool,
        cleanup_local: bool,
    },
    Download {
        remote_path: String,
        local_path: std::path::PathBuf,
        overwrite: bool,
        platform_export: bool,
    },
}

fn discard_pending_remote_file_transfer(transfer: PendingRemoteFileTransfer) {
    match transfer {
        PendingRemoteFileTransfer::Upload {
            local_path,
            cleanup_local: true,
            ..
        } => {
            #[cfg(any(target_os = "android", target_os = "ios"))]
            crate::remote_file_picker::cleanup_upload(&local_path);
            #[cfg(not(any(target_os = "android", target_os = "ios")))]
            let _ = std::fs::remove_file(local_path);
        }
        PendingRemoteFileTransfer::Download {
            local_path,
            platform_export: true,
            ..
        } => {
            #[cfg(any(target_os = "android", target_os = "ios"))]
            crate::remote_file_picker::cancel_download(Some(&local_path));
            #[cfg(not(any(target_os = "android", target_os = "ios")))]
            let _ = std::fs::remove_file(local_path);
        }
        _ => {}
    }
}

fn make_queued_transfer(
    transfer: &PendingRemoteFileTransfer,
) -> anyhow::Result<RemoteQueuedTransfer> {
    {
        match transfer {
            PendingRemoteFileTransfer::Upload {
                parent,
                name,
                local_path,
                overwrite,
                ..
            } => {
                let metadata = std::fs::symlink_metadata(local_path)?;
                if !metadata.is_file() || metadata.file_type().is_symlink() {
                    anyhow::bail!("Select a regular local file to upload.");
                }
                crate::remote_files::validate_transfer_size(metadata.len())
                    .map_err(anyhow::Error::msg)?;
                let remote_path = crate::remote_files::entry_from_wire(parent, name, false, None)
                    .ok_or_else(|| anyhow::anyhow!("The remote upload path is invalid."))?
                    .path
                    .to_string();
                let modified_unix_nanos = metadata
                    .modified()
                    .ok()
                    .and_then(|modified| modified.duration_since(std::time::UNIX_EPOCH).ok())
                    .map(|duration| duration.as_nanos());
                Ok(RemoteQueuedTransfer {
                    id: crate::transfer_queue::new_id(),
                    direction: RemoteTransferDirection::Upload,
                    remote_path,
                    local_path: local_path.clone(),
                    overwrite: *overwrite,
                    size_bytes: metadata.len(),
                    modified_unix_nanos,
                    state: "queued".to_owned(),
                    error: None,
                })
            }
            PendingRemoteFileTransfer::Download {
                remote_path,
                local_path,
                overwrite,
                ..
            } => Ok(RemoteQueuedTransfer {
                id: crate::transfer_queue::new_id(),
                direction: RemoteTransferDirection::Download,
                remote_path: remote_path.clone(),
                local_path: local_path.clone(),
                overwrite: *overwrite,
                size_bytes: 0,
                modified_unix_nanos: None,
                state: "queued".to_owned(),
                error: None,
            }),
        }
    }
}

#[cfg(any(target_os = "android", target_os = "ios"))]
enum MobileRemotePickerPurpose {
    Upload { parent: String },
    Download { remote_path: String, name: String },
    KittyImage { tab_id: i32 },
}

#[cfg(any(target_os = "android", target_os = "ios"))]
struct PendingMobileRemotePicker {
    receiver: std::sync::mpsc::Receiver<Result<std::path::PathBuf, String>>,
    purpose: MobileRemotePickerPurpose,
}

#[cfg(any(target_os = "android", target_os = "ios"))]
struct PendingMobileRemoteExport {
    receiver: std::sync::mpsc::Receiver<Result<(), String>>,
    tab_id: i32,
    transfer_id: Option<String>,
    path: std::path::PathBuf,
}

#[cfg(any(target_os = "android", target_os = "ios"))]
fn discard_pending_mobile_remote_picker(pending: PendingMobileRemotePicker) {
    let is_download = matches!(&pending.purpose, MobileRemotePickerPurpose::Download { .. });
    match pending.receiver.try_recv() {
        Ok(Ok(path)) => match pending.purpose {
            MobileRemotePickerPurpose::Upload { .. } => {
                crate::remote_file_picker::cleanup_upload(&path)
            }
            MobileRemotePickerPurpose::Download { .. } => {
                crate::remote_file_picker::cancel_download(Some(&path))
            }
            MobileRemotePickerPurpose::KittyImage { .. } => {
                crate::remote_file_picker::cleanup_upload(&path)
            }
        },
        Ok(Err(_)) | Err(std::sync::mpsc::TryRecvError::Disconnected) => {
            if is_download {
                crate::remote_file_picker::cancel_download(None);
            }
        }
        Err(std::sync::mpsc::TryRecvError::Empty) => {
            if is_download {
                crate::remote_file_picker::cancel_download(None);
            }
        }
    }
}

fn send_kitty_image_to_tab(
    window: &MainWindow,
    workspace: &Rc<RefCell<NativeWorkspace>>,
    send: &dyn Fn(&[u8]),
    tab_id: i32,
    bytes: &[u8],
) {
    if workspace.borrow().active_id() != tab_id {
        crate::set_status(&window,
            crate::appearance::translate(
                "The active terminal changed while the image was being selected. Select the image again.",
            )
            .into(),
        );
        return;
    }
    if !window.get_input_ready() {
        crate::set_status(
            &window,
            crate::appearance::translate("Connect to a terminal before sending an image.").into(),
        );
        return;
    }
    match crate::kitty_transmit::transmit_png(bytes) {
        Ok((command, _, _)) => {
            send(command.as_bytes());
            let error = window.get_input_error();
            crate::set_status(
                &window,
                if error.is_empty() {
                    crate::appearance::translate("Sent the PNG image to the active terminal.")
                        .into()
                } else {
                    error
                },
            );
        }
        Err(error) => crate::set_status(&window, crate::appearance::translate(&error).into()),
    }
}

struct RegisteredWindow {
    window: slint::Weak<MainWindow>,
    workspace: Weak<RefCell<NativeWorkspace>>,
}

thread_local! {
    static NATIVE_WINDOWS: RefCell<Vec<RegisteredWindow>> = const { RefCell::new(Vec::new()) };
    static RECOVERY_PENDING: Cell<bool> = const { Cell::new(false) };
}

fn register_window(window: &MainWindow, workspace: &Rc<RefCell<NativeWorkspace>>) {
    NATIVE_WINDOWS.with(|windows| {
        windows.borrow_mut().push(RegisteredWindow {
            window: window.as_weak(),
            workspace: Rc::downgrade(workspace),
        });
    });
}

fn capture_windows() -> (Vec<workspace_sets::WindowLayout>, usize) {
    NATIVE_WINDOWS.with(|windows| {
        let mut windows = windows.borrow_mut();
        windows.retain(|entry| {
            entry
                .window
                .upgrade()
                .is_some_and(|window| window.window().is_visible())
                && entry.workspace.upgrade().is_some()
        });
        let mut private_windows_excluded = 0;
        let layouts = windows
            .iter()
            .filter_map(|entry| {
                let window = entry.window.upgrade()?;
                if !window.window().is_visible() {
                    return None;
                }
                let workspace = entry.workspace.upgrade()?;
                let workspace = workspace.borrow();
                if workspace.has_private_session() {
                    private_windows_excluded += 1;
                    return None;
                }
                capture_window_layout(&workspace)
            })
            .collect();
        (layouts, private_windows_excluded)
    })
}

fn capture_window_layout(workspace: &NativeWorkspace) -> Option<workspace_sets::WindowLayout> {
    if workspace.has_private_session() {
        return None;
    }
    let pane_ids = workspace.pane_ids();
    let (root, active_pane) = workspace.layout_template();
    let local_shell_panes = pane_ids
        .iter()
        .map(|id| workspace.tab(*id).is_some_and(NativeTab::is_local_shell))
        .collect();
    Some(workspace_sets::WindowLayout {
        root,
        active_pane,
        local_shell_panes,
    })
}

fn workspace_set_save_status(saved_windows: usize, excluded_private_windows: usize) -> String {
    if excluded_private_windows == 0 {
        return "Saved the visible window layouts.".to_string();
    }
    let saved_noun = if saved_windows == 1 {
        "window layout"
    } else {
        "window layouts"
    };
    let excluded_noun = if excluded_private_windows == 1 {
        "private window"
    } else {
        "private windows"
    };
    format!(
        "Saved {saved_windows} non-private {saved_noun}; excluded {excluded_private_windows} {excluded_noun}."
    )
}

fn save_recovery_snapshot() {
    RECOVERY_PENDING.with(|pending| {
        if pending.get() {
            return;
        }
        if !crate::appearance::workspace_recovery_enabled() {
            workspace_sets::clear_recovery();
            return;
        }
        let (windows, _) = capture_windows();
        if windows.is_empty() {
            workspace_sets::clear_recovery();
        } else {
            let _ = workspace_sets::save_recovery(&windows);
        }
    });
}

pub fn set_workspace_recovery_enabled(window: &MainWindow, enabled: bool) -> bool {
    if !crate::appearance::save_workspace_recovery_enabled(enabled) {
        return false;
    }
    if enabled {
        save_recovery_snapshot();
    } else {
        RECOVERY_PENDING.with(|pending| pending.set(false));
        workspace_sets::clear_recovery();
        window.set_workspace_recovery_visible(false);
    }
    true
}

fn refresh_saved_workspace_sets(window: &MainWindow) {
    let names = workspace_sets::list()
        .into_iter()
        .map(|set| set.name.into())
        .collect::<Vec<slint::SharedString>>();
    window.set_saved_workspace_sets(Rc::new(slint::VecModel::from(names)).into());
}

pub struct NativeTab {
    pub id: i32,
    pub session_generation: u64,
    pub title: String,
    pub transport: Option<Box<dyn SessionTransport>>,
    pub terminal: TerminalCore,
    pub previous_state: Option<TransportState>,
    pub previous_size: (u16, u16),
    pub search_query: String,
    pub private_session: bool,
    pub ssh_reconnect: Option<crate::reconnect::ReconnectDetails>,
    remote_preview_line: u32,
    remote_preview_column: u32,
    remote_preview_identity: String,
}

impl NativeTab {
    fn new(
        id: i32,
        title: String,
        transport: Option<Box<dyn SessionTransport>>,
        size: (u16, u16),
        theme: &str,
    ) -> Self {
        Self {
            id,
            session_generation: 0,
            title,
            transport,
            terminal: TerminalCore::new_with_theme(size.0, size.1, theme),
            previous_state: None,
            previous_size: size,
            search_query: String::new(),
            private_session: false,
            ssh_reconnect: None,
            remote_preview_line: 0,
            remote_preview_column: 0,
            remote_preview_identity: String::new(),
        }
    }

    pub fn state(&self) -> Option<TransportState> {
        self.transport.as_ref().map(|transport| transport.state())
    }

    pub fn connected(&self) -> bool {
        self.state() == Some(TransportState::Running)
    }

    pub fn is_local_shell(&self) -> bool {
        self.transport
            .as_ref()
            .is_some_and(|transport| transport.is_local_shell())
    }

    #[cfg(not(any(target_os = "android", target_os = "ios")))]
    pub fn local_working_directory(&self) -> Option<std::path::PathBuf> {
        if !self.is_local_shell() {
            return None;
        }
        self.transport
            .as_ref()
            .and_then(|transport| transport.local_working_directory())
            .or_else(|| self.terminal.local_working_directory())
    }

    fn display_title(&self) -> String {
        let mut title = self.title.clone();
        if self.connected() && self.terminal.context.boundary() {
            let label = self.terminal.context.label();
            title = if label == title {
                format!("[PRIV] {title}")
            } else {
                format!("[PRIV] {label} · {title}")
            };
        }
        if self.private_session {
            title.push_str(" · Private");
        }
        title
    }

    pub fn reset(
        &mut self,
        title: String,
        transport: Option<Box<dyn SessionTransport>>,
        size: (u16, u16),
        theme: &str,
    ) {
        self.session_generation = self.session_generation.wrapping_add(1);
        if let Some(mut old) = self.transport.take() {
            old.close();
        }
        self.title = title;
        self.transport = transport;
        self.terminal = TerminalCore::new_with_theme(size.0, size.1, theme);
        self.previous_state = None;
        self.previous_size = size;
        self.search_query.clear();
        self.private_session = false;
        self.ssh_reconnect = None;
        self.remote_preview_line = 0;
        self.remote_preview_column = 0;
        self.remote_preview_identity.clear();
    }

    fn stop_transport_preserving_output(&mut self) {
        let Some(mut transport) = self.transport.take() else {
            return;
        };
        let mut total = 0usize;
        while total < MAX_CLOSE_OUTPUT_BYTES {
            let chunks = transport.drain_output(MAX_CLOSE_OUTPUT_BYTES - total);
            if chunks.is_empty() {
                break;
            }
            let drained = chunks.iter().map(Vec::len).sum::<usize>();
            for chunk in chunks {
                self.terminal.process(&chunk);
            }
            if drained == 0 {
                break;
            }
            total = total.saturating_add(drained);
        }
        transport.close();
    }
}

pub struct NativeWorkspace {
    tabs: Vec<NativeTab>,
    recently_closed: VecDeque<NativeTab>,
    pane_layout: crate::pane_layout::PaneLayout,
    maximized_layout: Option<crate::pane_layout::PaneLayout>,
    active: usize,
    next_id: i32,
    theme: String,
}

impl NativeWorkspace {
    pub fn new(
        title: String,
        transport: Option<Box<dyn SessionTransport>>,
        size: (u16, u16),
        theme: String,
    ) -> Self {
        Self {
            tabs: vec![NativeTab::new(1, title, transport, size, &theme)],
            recently_closed: VecDeque::new(),
            pane_layout: crate::pane_layout::PaneLayout::new(1),
            maximized_layout: None,
            active: 0,
            next_id: 2,
            theme,
        }
    }

    pub fn active_id(&self) -> i32 {
        self.tabs[self.active].id
    }

    pub fn active_index(&self) -> usize {
        self.active
    }

    pub fn active(&self) -> &NativeTab {
        &self.tabs[self.active]
    }

    pub fn active_mut(&mut self) -> &mut NativeTab {
        &mut self.tabs[self.active]
    }

    pub fn tab(&self, id: i32) -> Option<&NativeTab> {
        self.tabs.iter().find(|tab| tab.id == id)
    }

    pub fn tab_mut(&mut self, id: i32) -> Option<&mut NativeTab> {
        self.tabs.iter_mut().find(|tab| tab.id == id)
    }

    pub fn tabs(&self) -> &[NativeTab] {
        &self.tabs
    }

    pub fn tabs_mut(&mut self) -> &mut [NativeTab] {
        &mut self.tabs
    }

    pub fn has_private_session(&self) -> bool {
        self.tabs.iter().any(|tab| tab.private_session)
    }

    pub fn set_active_private_session(&mut self, private: bool) -> Result<(), String> {
        let active = self.active_mut();
        if !private && active.terminal.context.requested() {
            return Err("Privileged local sessions must stay private.".to_owned());
        }
        let transport = active
            .transport
            .as_mut()
            .ok_or_else(|| "Connect or start a session before changing its privacy.".to_owned())?;
        transport
            .set_transfer_queue_private(private)
            .map_err(|error| error.to_string())?;
        active.private_session = private;
        if let Some(details) = active.ssh_reconnect.as_mut() {
            details.private_session = private;
        }
        Ok(())
    }

    fn needs_close_confirmation(&self) -> bool {
        !self.recently_closed.is_empty() || self.tabs.iter().any(|tab| tab.transport.is_some())
    }

    fn can_restore_closed_tab(&self) -> bool {
        !self.recently_closed.is_empty()
    }

    pub fn select(&mut self, id: i32) -> bool {
        let Some(index) = self.tabs.iter().position(|tab| tab.id == id) else {
            return false;
        };
        self.active = index;
        if self.pane_layout.contains(id) {
            self.pane_layout.focus(id);
        } else {
            self.maximized_layout = None;
            self.pane_layout.show_single(id);
        }
        true
    }

    pub fn move_active(&mut self, direction: i32) -> bool {
        workspace_order::move_active(&mut self.tabs, &mut self.active, direction)
    }

    pub fn set_theme(&mut self, theme: &str) -> anyhow::Result<()> {
        self.theme = theme.to_owned();
        for tab in &mut self.tabs {
            tab.terminal.set_theme(theme)?;
        }
        for tab in &mut self.recently_closed {
            tab.terminal.set_theme(theme)?;
        }
        Ok(())
    }

    pub fn create_tab(
        &mut self,
        title: String,
        transport: Option<Box<dyn SessionTransport>>,
        size: (u16, u16),
    ) -> i32 {
        self.maximized_layout = None;
        let id = self.allocate_tab_id();
        self.tabs
            .push(NativeTab::new(id, title, transport, size, &self.theme));
        self.active = self.tabs.len() - 1;
        self.pane_layout.show_single(id);
        id
    }

    pub fn pane_ids(&self) -> Vec<i32> {
        self.pane_layout.pane_ids()
    }

    pub fn can_split_pane(&self) -> bool {
        self.maximized_layout
            .as_ref()
            .unwrap_or(&self.pane_layout)
            .pane_ids()
            .len()
            < 4
    }

    pub fn pane_placements(&self) -> Vec<(i32, crate::pane_layout::Rect)> {
        self.pane_layout.placements()
    }

    pub fn pane_dividers(&self) -> Vec<crate::pane_layout::Divider> {
        self.pane_layout.dividers()
    }

    pub fn adjust_divider(&mut self, id: usize, amount: f32) -> bool {
        self.pane_layout.adjust_divider(id, amount)
    }

    pub fn layout_template(&self) -> (PaneTemplate, usize) {
        let layout = self.maximized_layout.as_ref().unwrap_or(&self.pane_layout);
        (layout.template(), layout.active_index())
    }

    pub fn is_pane_maximized(&self) -> bool {
        self.maximized_layout.is_some()
    }

    pub fn toggle_pane_maximize(&mut self) -> bool {
        if let Some(layout) = self.maximized_layout.take() {
            self.pane_layout = layout;
            return true;
        }
        if self.pane_layout.pane_ids().len() < 2 {
            return false;
        }
        self.maximized_layout = Some(self.pane_layout.clone());
        self.pane_layout.show_single(self.active_id());
        true
    }

    pub fn restore_layout(
        &mut self,
        template: &PaneTemplate,
        active_pane: usize,
        sessions: Vec<(String, Option<Box<dyn SessionTransport>>)>,
        size: (u16, u16),
    ) -> bool {
        if sessions.len() != template.pane_count() || !(1..=4).contains(&sessions.len()) {
            return false;
        }
        let ids = (0..sessions.len())
            .map(|_| self.allocate_tab_id())
            .collect::<Vec<_>>();
        let Some(layout) =
            crate::pane_layout::PaneLayout::from_template(template, &ids, active_pane)
        else {
            return false;
        };
        let theme = self.theme.clone();
        let restored = sessions
            .into_iter()
            .zip(ids)
            .map(|((title, transport), id)| NativeTab::new(id, title, transport, size, &theme))
            .collect::<Vec<_>>();
        self.maximized_layout = None;
        self.tabs.extend(restored);
        self.pane_layout = layout;
        self.active = self
            .tabs
            .iter()
            .position(|tab| tab.id == self.pane_layout.active_id())
            .unwrap_or(self.active);
        true
    }

    pub fn replace_layout(
        &mut self,
        template: &PaneTemplate,
        active_pane: usize,
        sessions: Vec<(String, Option<Box<dyn SessionTransport>>)>,
        size: (u16, u16),
    ) -> bool {
        for tab in &mut self.tabs {
            if let Some(mut transport) = tab.transport.take() {
                transport.close();
            }
        }
        for tab in &mut self.recently_closed {
            if let Some(mut transport) = tab.transport.take() {
                transport.close();
            }
        }
        self.tabs.clear();
        self.recently_closed.clear();
        self.maximized_layout = None;
        self.next_id = 1;
        self.active = 0;
        self.pane_layout = crate::pane_layout::PaneLayout::new(1);
        self.restore_layout(template, active_pane, sessions, size)
    }

    pub fn split_active(
        &mut self,
        title: String,
        transport: Option<Box<dyn SessionTransport>>,
        size: (u16, u16),
        orientation: Orientation,
    ) -> Option<i32> {
        if let Some(layout) = self.maximized_layout.take() {
            self.pane_layout = layout;
        }
        if self.pane_layout.pane_ids().len() >= 4 {
            return None;
        }
        let id = self.allocate_tab_id();
        if !self.pane_layout.split_active(id, orientation) {
            return None;
        }
        self.tabs
            .push(NativeTab::new(id, title, transport, size, &self.theme));
        self.active = self.tabs.len() - 1;
        Some(id)
    }

    pub fn focus_pane(&mut self, id: i32) -> bool {
        if !self.pane_layout.focus(id) {
            return false;
        }
        self.select(id)
    }

    pub fn focus_pane_direction(&mut self, direction: Direction) -> bool {
        if !self.pane_layout.focus_direction(direction) {
            return false;
        }
        self.focus_pane(self.pane_layout.active_id())
    }

    pub fn adjust_active_pane(&mut self, direction: Direction, amount: f32) -> bool {
        self.pane_layout.adjust_active_split(direction, amount)
    }

    pub fn equalize_panes(&mut self) -> bool {
        self.pane_layout.equalize()
    }

    fn allocate_tab_id(&mut self) -> i32 {
        let id = self.next_id;
        self.next_id = self.next_id.saturating_add(1).max(1);
        id
    }

    fn retain_closed_tab(&mut self, mut tab: NativeTab) {
        tab.stop_transport_preserving_output();
        tab.previous_state = None;
        self.recently_closed.push_front(tab);
        self.recently_closed.truncate(MAX_RECENTLY_CLOSED_TABS);
    }

    pub fn restore_closed_tab(&mut self) -> bool {
        let Some(mut tab) = self.recently_closed.pop_front() else {
            return false;
        };
        self.maximized_layout = None;
        tab.previous_size = (0, 0);
        tab.previous_state = None;
        self.pane_layout.show_single(tab.id);
        self.tabs.push(tab);
        self.active = self.tabs.len() - 1;
        true
    }

    /// Close a tab, retain its terminal history, and select its nearest neighbor.
    /// The final tab is replaced with a clean connection slot.
    pub fn close_tab(&mut self, id: i32, size: (u16, u16)) -> bool {
        let Some(index) = self.tabs.iter().position(|tab| tab.id == id) else {
            return false;
        };
        if let Some(layout) = self.maximized_layout.take() {
            self.pane_layout = layout;
        }
        if self.tabs.len() == 1 {
            let tab = self.tabs.remove(0);
            self.retain_closed_tab(tab);
            let id = self.allocate_tab_id();
            self.tabs.push(NativeTab::new(
                id,
                "New session".to_owned(),
                None,
                size,
                &self.theme,
            ));
            self.active = 0;
            self.pane_layout.show_single(id);
            return true;
        }
        let tab = self.tabs.remove(index);
        if self.pane_layout.contains(id) {
            self.pane_layout.close(id);
        }
        self.retain_closed_tab(tab);
        if self.active > index {
            self.active -= 1;
        } else if self.active == index {
            self.active = index.min(self.tabs.len() - 1);
        }
        if let Some(index) = self
            .tabs
            .iter()
            .position(|tab| tab.id == self.pane_layout.active_id())
            && self.pane_layout.contains(self.tabs[index].id)
        {
            self.active = index;
        }
        true
    }
}

struct RememberedPassword {
    host: String,
    port: u16,
    username: String,
    password: Zeroizing<String>,
}

struct PendingSession {
    transport: Box<dyn SessionTransport>,
    label: String,
    startup_command: Option<String>,
    known_host_pin: Option<(String, u16, String)>,
    target: i32,
    remembered_password: Option<RememberedPassword>,
    private_session: bool,
    previous_private_session: bool,
    reconnect_details: Option<crate::reconnect::ReconnectDetails>,
}

pub fn run(window: &MainWindow) -> anyhow::Result<slint::Timer> {
    run_with_layout(window, None)
}

fn run_with_layout(
    window: &MainWindow,
    restore_layout: Option<workspace_sets::WindowLayout>,
) -> anyhow::Result<slint::Timer> {
    #[cfg(all(
        unix,
        not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
    ))]
    use crate::session::spawn_local_multiplexer;
    #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
    use crate::session::spawn_local_shell;
    use crate::session::{AuthenticationMethod, spawn_ssh_session};

    let pending_recovery = if restore_layout.is_none()
        && capture_windows().0.is_empty()
        && crate::appearance::workspace_recovery_enabled()
    {
        workspace_sets::load_recovery()
    } else {
        if !crate::appearance::workspace_recovery_enabled() {
            workspace_sets::clear_recovery();
        }
        None
    };
    if pending_recovery.is_some() {
        RECOVERY_PENDING.with(|pending| pending.set(true));
    }
    let initial_size = terminal_grid(window);
    let (private_key_sender, private_key_receiver) = std::sync::mpsc::sync_channel(1);
    let selected_private_key = Rc::new(RefCell::new(None::<Zeroizing<String>>));
    let workspace = Rc::new(RefCell::new(NativeWorkspace::new(
        "New session".to_owned(),
        None,
        initial_size,
        window.get_theme_name().to_string(),
    )));
    register_window(window, &workspace);
    window.set_remote_files_supported(false);
    window.set_remote_file_transfers_supported(false);
    window.set_remote_files_mobile_staging(cfg!(any(target_os = "android", target_os = "ios")));
    window.set_remote_files_visible(false);
    #[cfg(all(
        not(target_arch = "wasm32"),
        not(target_os = "android"),
        not(target_os = "ios")
    ))]
    window.set_telnet_supported(crate::session::local_telnet_available());
    #[cfg(all(
        unix,
        not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
    ))]
    window.set_mosh_supported(crate::session::local_mosh_available());
    #[cfg(all(
        not(target_arch = "wasm32"),
        not(target_os = "android"),
        not(target_os = "ios")
    ))]
    window.set_sftp_console_supported(crate::session::local_sftp_available());
    #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
    let runbook_execution = install_native_runbook_execution_callbacks(window, &workspace);
    window.set_remote_files_entries(
        Rc::new(slint::VecModel::from(Vec::<crate::RemoteFileEntry>::new())).into(),
    );
    let pending_remote_transfer = Rc::new(RefCell::new(None::<PendingRemoteFileTransfer>));
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let pending_mobile_remote_picker = Rc::new(RefCell::new(None::<PendingMobileRemotePicker>));
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let pending_mobile_remote_export = Rc::new(RefCell::new(None::<PendingMobileRemoteExport>));
    let remote_files_open_pending = Rc::clone(&pending_remote_transfer);
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let remote_files_open_mobile_picker = Rc::clone(&pending_mobile_remote_picker);
    let remote_files_open_window = window.as_weak();
    let remote_files_open_workspace = Rc::clone(&workspace);
    window.on_open_remote_files(move || {
        let Some(window) = remote_files_open_window.upgrade() else {
            return;
        };
        if window.get_connecting() {
            crate::set_status(
                &window,
                "Wait for the current connection attempt to finish.".into(),
            );
            return;
        }
        let mut workspace = remote_files_open_workspace.borrow_mut();
        let Some(transport) = workspace.active_mut().transport.as_mut() else {
            crate::set_status(
                &window,
                "Connect to an SSH session before browsing remote files.".into(),
            );
            return;
        };
        if !transport.supports_remote_files() {
            crate::set_status(
                &window,
                "Remote file browsing is available on native SSH sessions.".into(),
            );
            return;
        }
        if let Some(transfer) = remote_files_open_pending.borrow_mut().take() {
            discard_pending_remote_file_transfer(transfer);
        }
        #[cfg(any(target_os = "android", target_os = "ios"))]
        if let Some(picker) = remote_files_open_mobile_picker.borrow_mut().take() {
            discard_pending_mobile_remote_picker(picker);
        }
        match transport.request_remote_directory(".".to_owned()) {
            Ok(()) => {
                window.set_remote_files_operation_pending(false);
                window.set_remote_files_new_directory_name("".into());
                window.set_remote_files_rename_review_visible(false);
                window.set_remote_files_delete_review_visible(false);
                window.set_remote_files_transfer_review_visible(false);
                window.set_remote_files_path(".".into());
                window.set_remote_files_entries(
                    Rc::new(slint::VecModel::from(Vec::<crate::RemoteFileEntry>::new())).into(),
                );
                window.set_remote_files_status(crate::translate_status(
                    "Connecting to the SFTP subsystem…".into(),
                ));
                window.set_remote_files_visible(true);
            }
            Err(error) => crate::set_status(
                &window,
                format!("Could not open remote files: {error}").into(),
            ),
        }
    });
    let remote_files_browse_window = window.as_weak();
    let remote_files_browse_workspace = Rc::clone(&workspace);
    window.on_request_remote_files_directory(move |path| {
        let Some(window) = remote_files_browse_window.upgrade() else {
            return;
        };
        if !window.get_remote_files_visible() {
            return;
        }
        let result = remote_files_browse_workspace
            .borrow_mut()
            .active_mut()
            .transport
            .as_mut()
            .ok_or_else(|| anyhow::anyhow!("active SSH session is unavailable"))
            .and_then(|transport| transport.request_remote_directory(path.to_string()));
        match result {
            Ok(()) => {
                window.set_remote_files_operation_pending(false);
                window.set_remote_files_status(crate::translate_status(
                    "Loading remote directory…".into(),
                ));
            }
            Err(error) => {
                window.set_remote_files_operation_pending(false);
                window.set_remote_files_status(crate::translate_status(
                    format!("Could not open directory: {error}").into(),
                ))
            }
        }
    });
    let remote_files_parent_window = window.as_weak();
    let remote_files_parent_workspace = Rc::clone(&workspace);
    window.on_request_remote_files_parent(move || {
        let Some(window) = remote_files_parent_window.upgrade() else {
            return;
        };
        if !window.get_remote_files_visible() {
            return;
        }
        let path = window.get_remote_files_path().to_string();
        let parent = path
            .trim_end_matches('/')
            .rsplit_once('/')
            .map(|(parent, _)| if parent.is_empty() { "/" } else { parent })
            .unwrap_or(".");
        let result = remote_files_parent_workspace
            .borrow_mut()
            .active_mut()
            .transport
            .as_mut()
            .ok_or_else(|| anyhow::anyhow!("active SSH session is unavailable"))
            .and_then(|transport| transport.request_remote_directory(parent.to_owned()));
        match result {
            Ok(()) => {
                window.set_remote_files_operation_pending(false);
                window.set_remote_files_status(crate::translate_status(
                    "Loading remote directory…".into(),
                ));
            }
            Err(error) => {
                window.set_remote_files_operation_pending(false);
                window.set_remote_files_status(crate::translate_status(
                    format!("Could not open directory: {error}").into(),
                ))
            }
        }
    });
    let remote_files_create_window = window.as_weak();
    let remote_files_create_workspace = Rc::clone(&workspace);
    window.on_request_remote_files_create_directory(move |name| {
        let Some(window) = remote_files_create_window.upgrade() else {
            return;
        };
        if !window.get_remote_files_visible() || window.get_remote_files_operation_pending() {
            return;
        }
        let parent = window.get_remote_files_path().to_string();
        let result = remote_files_create_workspace
            .borrow_mut()
            .active_mut()
            .transport
            .as_mut()
            .ok_or_else(|| anyhow::anyhow!("active SSH session is unavailable"))
            .and_then(|transport| transport.create_remote_directory(parent, name.to_string()));
        match result {
            Ok(()) => {
                window.set_remote_files_operation_pending(true);
                window.set_remote_files_new_directory_name("".into());
                window.set_remote_files_status(crate::translate_status(
                    "Creating remote folder…".into(),
                ));
            }
            Err(error) => {
                window.set_remote_files_operation_pending(false);
                window.set_remote_files_status(crate::translate_status(
                    format!("Could not create remote folder: {error}").into(),
                ));
            }
        }
    });
    let remote_files_rename_window = window.as_weak();
    let remote_files_rename_workspace = Rc::clone(&workspace);
    window.on_request_remote_files_rename(move |path, name, is_directory| {
        let Some(window) = remote_files_rename_window.upgrade() else {
            return;
        };
        if !window.get_remote_files_visible() || window.get_remote_files_operation_pending() {
            return;
        }
        let path = path.to_string();
        let name = name.to_string();
        let result =
            crate::remote_files::renamed_entry_path(path.as_str(), name.as_str(), is_directory)
                .map(|_| ())
                .map_err(anyhow::Error::msg)
                .and_then(|()| {
                    remote_files_rename_workspace
                        .borrow_mut()
                        .active_mut()
                        .transport
                        .as_mut()
                        .ok_or_else(|| anyhow::anyhow!("active SSH session is unavailable"))
                        .and_then(|transport| {
                            transport.rename_remote_entry(path, name, is_directory)
                        })
                });
        window.set_remote_files_rename_review_visible(false);
        match result {
            Ok(()) => {
                window.set_remote_files_operation_pending(true);
                window.set_remote_files_status(crate::translate_status(
                    "Renaming remote item…".into(),
                ));
            }
            Err(error) => {
                window.set_remote_files_operation_pending(false);
                window.set_remote_files_status(crate::translate_status(
                    format!("Could not rename remote item: {error}").into(),
                ));
            }
        }
    });
    let remote_files_delete_window = window.as_weak();
    let remote_files_delete_workspace = Rc::clone(&workspace);
    window.on_request_remote_files_delete(move |path, is_directory| {
        let Some(window) = remote_files_delete_window.upgrade() else {
            return;
        };
        if !window.get_remote_files_visible() || window.get_remote_files_operation_pending() {
            return;
        }
        let result = remote_files_delete_workspace
            .borrow_mut()
            .active_mut()
            .transport
            .as_mut()
            .ok_or_else(|| anyhow::anyhow!("active SSH session is unavailable"))
            .and_then(|transport| transport.delete_remote_entry(path.to_string(), is_directory));
        match result {
            Ok(()) => {
                window.set_remote_files_operation_pending(true);
                window.set_remote_files_status(crate::translate_status(
                    "Deleting remote item…".into(),
                ));
            }
            Err(error) => {
                window.set_remote_files_operation_pending(false);
                window.set_remote_files_status(crate::translate_status(
                    format!("Could not delete remote item: {error}").into(),
                ));
            }
        }
    });
    let remote_preview_window = window.as_weak();
    let remote_preview_workspace = Rc::clone(&workspace);
    window.on_preview_remote_file(move |path| {
        let Some(window) = remote_preview_window.upgrade() else {
            return;
        };
        if !window.get_remote_files_visible() || window.get_remote_files_operation_pending() {
            return;
        }
        let path = path.to_string();
        let mut workspace = remote_preview_workspace.borrow_mut();
        let active = workspace.active_mut();
        active.remote_preview_line = 0;
        active.remote_preview_column = 0;
        active.remote_preview_identity = active
            .ssh_reconnect
            .as_ref()
            .map(crate::reconnect::ReconnectDetails::remote_preview_identity)
            .unwrap_or_default();
        window
            .set_remote_files_text_preview_identity(active.remote_preview_identity.clone().into());
        let result = active
            .transport
            .as_mut()
            .ok_or_else(|| anyhow::anyhow!("active SSH session is unavailable"))
            .and_then(|transport| transport.preview_remote_text(path.clone()));
        match result {
            Ok(()) => {
                window.set_remote_files_operation_pending(true);
                window.set_remote_files_text_preview_path(path.into());
                window.set_remote_files_text_preview_line(0);
                window.set_remote_files_text_preview_column(0);
                window.set_remote_files_text_preview_byte_offset(-1);
                window.set_remote_files_status(crate::translate_status(
                    "Loading remote text preview…".into(),
                ));
            }
            Err(error) => {
                window.set_remote_files_operation_pending(false);
                window.set_remote_files_status(crate::translate_status(
                    format!("Could not preview remote file: {error}").into(),
                ));
            }
        }
    });
    let remote_text_save_window = window.as_weak();
    let remote_text_save_workspace = Rc::clone(&workspace);
    window.on_save_remote_text_preview(move |path, text| {
        let Some(window) = remote_text_save_window.upgrade() else {
            return;
        };
        if !window.get_remote_files_text_preview_visible()
            || window.get_remote_files_operation_pending()
        {
            return;
        }
        let path = path.to_string();
        let text = text.to_string();
        let result = remote_text_save_workspace
            .borrow_mut()
            .active_mut()
            .transport
            .as_mut()
            .ok_or_else(|| anyhow::anyhow!("active SSH session is unavailable"))
            .and_then(|transport| transport.save_remote_text_preview(path, text));
        match result {
            Ok(()) => {
                window.set_remote_files_operation_pending(true);
                window.set_remote_files_status(crate::translate_status(
                    "Saving the remote text file…".into(),
                ));
            }
            Err(error) => {
                window.set_remote_files_operation_pending(false);
                window.set_remote_files_status(crate::translate_status(
                    format!("Could not save remote text file: {error}").into(),
                ));
            }
        }
    });
    let close_remote_preview_window = window.as_weak();
    let close_remote_preview_workspace = Rc::clone(&workspace);
    window.on_close_remote_file_preview(move || {
        if let Some(window) = close_remote_preview_window.upgrade() {
            let mut workspace = close_remote_preview_workspace.borrow_mut();
            let active = workspace.active_mut();
            active.remote_preview_line = 0;
            active.remote_preview_column = 0;
            active.remote_preview_identity.clear();
            window.set_remote_files_text_preview_visible(false);
            window.set_remote_files_text_preview_identity("".into());
            window.set_remote_files_text_preview_content("".into());
            window.set_remote_files_text_preview_original("".into());
            window.set_remote_files_text_preview_line(0);
            window.set_remote_files_text_preview_column(0);
            window.set_remote_files_text_preview_byte_offset(-1);
            window.set_remote_files_text_discard_review_visible(false);
            window.set_remote_files_transfer_queue_visible(false);
        }
    });
    let remote_upload_window = window.as_weak();
    #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
    let remote_upload_pending = Rc::clone(&pending_remote_transfer);
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let remote_upload_mobile_picker = Rc::clone(&pending_mobile_remote_picker);
    window.on_request_remote_file_upload(move || {
        let Some(window) = remote_upload_window.upgrade() else {
            return;
        };
        if !window.get_remote_file_transfers_supported()
            || !window.get_remote_files_visible()
            || window.get_remote_files_operation_pending()
        {
            return;
        }
        window.set_remote_files_operation_pending(true);
        window.set_remote_files_status(crate::translate_status(
            "Choose a local file to upload…".into(),
        ));
        #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
        {
            let parent = window.get_remote_files_path().to_string();
            let pending = Rc::clone(&remote_upload_pending);
            let task_window = window.as_weak();
            if let Err(error) = slint::spawn_local(async move {
                let file = rfd::AsyncFileDialog::new()
                    .set_title("Choose a file to upload")
                    .pick_file()
                    .await;
                let Some(file) = file else {
                    if let Some(window) = task_window.upgrade() {
                        window.set_remote_files_operation_pending(false);
                        window.set_remote_files_status(crate::translate_status(
                            "Upload cancelled.".into(),
                        ));
                    }
                    return;
                };
                let name = file.file_name();
                if let Err(error) = crate::remote_files::validate_new_directory_name(&name) {
                    if let Some(window) = task_window.upgrade() {
                        window.set_remote_files_operation_pending(false);
                        window.set_remote_files_status(crate::translate_status(
                            format!("Cannot upload this file name: {error}").into(),
                        ));
                    }
                    return;
                }
                let local_path = file.path().to_path_buf();
                let Some(entry) = crate::remote_files::entry_from_wire(&parent, &name, false, None)
                else {
                    if let Some(window) = task_window.upgrade() {
                        window.set_remote_files_operation_pending(false);
                        window.set_remote_files_status(crate::translate_status(
                            "The remote file name or path is too long.".into(),
                        ));
                    }
                    return;
                };
                *pending.borrow_mut() = Some(PendingRemoteFileTransfer::Upload {
                    parent,
                    name,
                    local_path: local_path.clone(),
                    overwrite: true,
                    cleanup_local: false,
                });
                if let Some(window) = task_window.upgrade() {
                    window.set_remote_files_transfer_kind("upload".into());
                    window.set_remote_files_transfer_remote_path(entry.path.into());
                    window.set_remote_files_transfer_local_path(
                        local_path.to_string_lossy().to_string().into(),
                    );
                    window.set_remote_files_transfer_overwrite(true);
                    window.set_remote_files_transfer_review_visible(true);
                }
            }) {
                window.set_remote_files_operation_pending(false);
                window.set_remote_files_status(crate::translate_status(
                    format!("Could not open the upload picker: {error}").into(),
                ));
            }
        }
        #[cfg(any(target_os = "android", target_os = "ios"))]
        {
            let (sender, receiver) = std::sync::mpsc::sync_channel(1);
            *remote_upload_mobile_picker.borrow_mut() = Some(PendingMobileRemotePicker {
                receiver,
                purpose: MobileRemotePickerPurpose::Upload {
                    parent: window.get_remote_files_path().to_string(),
                },
            });
            if let Err(error) = crate::remote_file_picker::request_upload(sender) {
                remote_upload_mobile_picker.borrow_mut().take();
                window.set_remote_files_operation_pending(false);
                window.set_remote_files_status(crate::translate_status(
                    format!("Could not open the file picker: {error}").into(),
                ));
            }
        }
    });
    let remote_download_window = window.as_weak();
    #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
    let remote_download_pending = Rc::clone(&pending_remote_transfer);
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let remote_download_mobile_picker = Rc::clone(&pending_mobile_remote_picker);
    window.on_request_remote_file_download(move |remote_path, name| {
        let Some(window) = remote_download_window.upgrade() else {
            return;
        };
        if !window.get_remote_file_transfers_supported()
            || !window.get_remote_files_visible()
            || window.get_remote_files_operation_pending()
        {
            return;
        }
        let remote_path = remote_path.to_string();
        let name = name.to_string();
        window.set_remote_files_operation_pending(true);
        window.set_remote_files_status(crate::translate_status(
            "Choose where to save the remote file…".into(),
        ));
        #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
        {
            let pending = Rc::clone(&remote_download_pending);
            let task_window = window.as_weak();
            if let Err(error) = slint::spawn_local(async move {
                let file = rfd::AsyncFileDialog::new()
                    .set_title("Save remote file")
                    .set_file_name(name)
                    .save_file()
                    .await;
                let Some(file) = file else {
                    if let Some(window) = task_window.upgrade() {
                        window.set_remote_files_operation_pending(false);
                        window.set_remote_files_status(crate::translate_status(
                            "Download cancelled.".into(),
                        ));
                    }
                    return;
                };
                let local_path = file.path().to_path_buf();
                let overwrite = std::fs::symlink_metadata(&local_path).is_ok();
                *pending.borrow_mut() = Some(PendingRemoteFileTransfer::Download {
                    remote_path: remote_path.clone(),
                    local_path: local_path.clone(),
                    overwrite,
                    platform_export: false,
                });
                if let Some(window) = task_window.upgrade() {
                    window.set_remote_files_transfer_kind("download".into());
                    window.set_remote_files_transfer_remote_path(remote_path.into());
                    window.set_remote_files_transfer_local_path(
                        local_path.to_string_lossy().to_string().into(),
                    );
                    window.set_remote_files_transfer_overwrite(overwrite);
                    window.set_remote_files_transfer_review_visible(true);
                }
            }) {
                window.set_remote_files_operation_pending(false);
                window.set_remote_files_status(crate::translate_status(
                    format!("Could not open the download picker: {error}").into(),
                ));
            }
        }
        #[cfg(any(target_os = "android", target_os = "ios"))]
        {
            let (sender, receiver) = std::sync::mpsc::sync_channel(1);
            *remote_download_mobile_picker.borrow_mut() = Some(PendingMobileRemotePicker {
                receiver,
                purpose: MobileRemotePickerPurpose::Download {
                    remote_path: remote_path.to_string(),
                    name: name.to_string(),
                },
            });
            if let Err(error) = crate::remote_file_picker::request_download(name.as_str(), sender) {
                remote_download_mobile_picker.borrow_mut().take();
                window.set_remote_files_operation_pending(false);
                window.set_remote_files_status(crate::translate_status(
                    format!("Could not open the file picker: {error}").into(),
                ));
            }
        }
    });
    let remote_transfer_confirm_window = window.as_weak();
    let remote_transfer_confirm_workspace = Rc::clone(&workspace);
    let remote_transfer_confirm_pending = Rc::clone(&pending_remote_transfer);
    window.on_confirm_remote_file_transfer(move || {
        let Some(window) = remote_transfer_confirm_window.upgrade() else {
            return;
        };
        let Some(transfer) = remote_transfer_confirm_pending.borrow_mut().take() else {
            window.set_remote_files_transfer_review_visible(false);
            window.set_remote_files_operation_pending(false);
            window.set_remote_files_status(crate::translate_status(
                "The pending file transfer expired. Choose the file again.".into(),
            ));
            return;
        };
        let (result, queued) = {
            let mut workspace = remote_transfer_confirm_workspace.borrow_mut();
            let active = workspace.active_mut();
            let private_session = active.private_session;
            let Some(transport) = active.transport.as_mut() else {
                discard_pending_remote_file_transfer(transfer);
                window.set_remote_files_operation_pending(false);
                window.set_remote_files_transfer_review_visible(false);
                window.set_remote_files_status(crate::translate_status("The active SSH session is unavailable.".into()));
                return;
            };
            let queue_supported =
                !private_session && transport.persistent_transfer_queue_supported();
            if queue_supported {
                match make_queued_transfer(&transfer).and_then(|entry| {
                    transport.enqueue_reviewed_transfer(entry).map(|()| true)
                }) {
                    Ok(queued) => (Ok(()), queued),
                    Err(error) => (Err(error), false),
                }
            } else {
                let result = match &transfer {
                    PendingRemoteFileTransfer::Upload {
                        parent,
                        name,
                        local_path,
                        overwrite,
                        cleanup_local,
                    } => transport.upload_remote_file(
                        parent.clone(),
                        name.clone(),
                        local_path.clone(),
                        *overwrite,
                        *cleanup_local,
                    ),
                    PendingRemoteFileTransfer::Download {
                        remote_path,
                        local_path,
                        overwrite,
                        ..
                    } => transport.download_remote_file(
                        remote_path.clone(),
                        local_path.clone(),
                        *overwrite,
                    ),
                };
                (result, false)
            }
        };
        window.set_remote_files_transfer_review_visible(false);
        match result {
            Ok(()) => {
                if queued {
                    #[cfg(any(target_os = "android", target_os = "ios"))]
                    match &transfer {
                        PendingRemoteFileTransfer::Upload { local_path, .. } => {
                            crate::remote_file_picker::cleanup_upload(local_path);
                        }
                        PendingRemoteFileTransfer::Download { local_path, .. } => {
                            crate::remote_file_picker::cancel_download(Some(local_path));
                        }
                    }
                    window.set_remote_files_operation_pending(false);
                    window.set_remote_files_transfer_kind("".into());
                    window.set_remote_files_status(crate::translate_status("Transfer added to the saved queue. It will stay paused until you start the queue.".into()));
                    refresh_transfer_queue(
                        &window,
                        remote_transfer_confirm_workspace.borrow().active(),
                    );
                } else {
                    window.set_remote_files_status(crate::translate_status(
                        if matches!(transfer, PendingRemoteFileTransfer::Upload { .. }) {
                            "Uploading remote file…".into()
                        } else {
                            "Downloading remote file…".into()
                        },
                    ));
                }
            }
            Err(error) => {
                discard_pending_remote_file_transfer(transfer);
                window.set_remote_files_operation_pending(false);
                window.set_remote_files_status(crate::translate_status(
                    format!("Could not start file transfer: {error}").into(),
                ));
            }
        }
    });
    let remote_transfer_cancel_window = window.as_weak();
    let remote_transfer_cancel_pending = Rc::clone(&pending_remote_transfer);
    window.on_cancel_remote_file_transfer(move || {
        if let Some(transfer) = remote_transfer_cancel_pending.borrow_mut().take() {
            discard_pending_remote_file_transfer(transfer);
        }
        if let Some(window) = remote_transfer_cancel_window.upgrade() {
            window.set_remote_files_transfer_review_visible(false);
            window.set_remote_files_operation_pending(false);
            window.set_remote_files_status(crate::translate_status(
                "File transfer cancelled.".into(),
            ));
        }
    });
    let transfer_queue_open_workspace = Rc::clone(&workspace);
    let transfer_queue_open_window = window.as_weak();
    window.on_open_remote_file_transfer_queue(move || {
        let Some(window) = transfer_queue_open_window.upgrade() else {
            return;
        };
        let workspace = transfer_queue_open_workspace.borrow();
        refresh_transfer_queue(&window, workspace.active());
        if window.get_remote_files_transfer_queue_supported()
            || window.get_remote_files_transfer_queue_recovery_available()
        {
            window.set_remote_files_transfer_queue_visible(true);
        } else {
            window.set_remote_files_status(crate::translate_status(
                window.get_remote_files_transfer_queue_status(),
            ));
        }
    });
    let transfer_queue_start_workspace = Rc::clone(&workspace);
    let transfer_queue_start_window = window.as_weak();
    window.on_start_remote_file_transfer_queue(move || {
        let Some(window) = transfer_queue_start_window.upgrade() else {
            return;
        };
        {
            let result = {
                let mut workspace = transfer_queue_start_workspace.borrow_mut();
                workspace
                    .active_mut()
                    .transport
                    .as_mut()
                    .ok_or_else(|| anyhow::anyhow!("The active SSH session is unavailable."))
                    .and_then(|transport| {
                        if !transport
                            .transfer_queue_entries()
                            .iter()
                            .any(|entry| entry.state == "queued")
                        {
                            anyhow::bail!("No queued transfers are ready to start.");
                        }
                        transport.start_transfer_queue()
                    })
            };
            match result {
                Ok(()) => {
                    window.set_remote_files_operation_pending(true);
                    window.set_remote_files_status(crate::translate_status(
                        "Starting the reviewed transfer queue…".into(),
                    ));
                    refresh_transfer_queue(
                        &window,
                        transfer_queue_start_workspace.borrow().active(),
                    );
                }
                Err(error) => {
                    refresh_transfer_queue(
                        &window,
                        transfer_queue_start_workspace.borrow().active(),
                    );
                    window.set_remote_files_status(crate::translate_status(
                        format!("Could not start the transfer queue: {error}").into(),
                    ));
                }
            }
        }
    });
    let transfer_queue_retry_workspace = Rc::clone(&workspace);
    let transfer_queue_retry_window = window.as_weak();
    window.on_retry_remote_file_transfer(move |id| {
        let Some(window) = transfer_queue_retry_window.upgrade() else {
            return;
        };
        {
            let result = transfer_queue_retry_workspace
                .borrow_mut()
                .active_mut()
                .transport
                .as_mut()
                .ok_or_else(|| anyhow::anyhow!("The active SSH session is unavailable."))
                .and_then(|transport| transport.retry_queued_transfer(id.as_str()));
            match result {
                Ok(()) => {
                    window.set_remote_files_status(crate::translate_status(
                        "Transfer queued for retry. Review the queue and start it to resume."
                            .into(),
                    ));
                    refresh_transfer_queue(
                        &window,
                        transfer_queue_retry_workspace.borrow().active(),
                    );
                }
                Err(error) => {
                    refresh_transfer_queue(
                        &window,
                        transfer_queue_retry_workspace.borrow().active(),
                    );
                    window.set_remote_files_status(crate::translate_status(
                        format!("Could not retry the transfer: {error}").into(),
                    ));
                }
            }
        }
    });
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let transfer_queue_export_workspace = Rc::clone(&workspace);
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let transfer_queue_export_pending = Rc::clone(&pending_mobile_remote_export);
    let transfer_queue_export_window = window.as_weak();
    window.on_export_remote_file_transfer(move |id| {
        let Some(window) = transfer_queue_export_window.upgrade() else {
            return;
        };
        #[cfg(any(target_os = "android", target_os = "ios"))]
        {
            if transfer_queue_export_pending.borrow().is_some() {
                window.set_remote_files_status(crate::translate_status(
                    "A file export is already open.".into(),
                ));
                return;
            }
            let (tab_id, path) = {
                let workspace = transfer_queue_export_workspace.borrow();
                let active = workspace.active();
                let Some(transport) = active.transport.as_ref() else {
                    window.set_remote_files_status(crate::translate_status(
                        "The active SSH session is unavailable.".into(),
                    ));
                    return;
                };
                match transport.queued_download_stage(id.as_str()) {
                    Ok(path) => (active.id, path),
                    Err(error) => {
                        window.set_remote_files_status(crate::translate_status(
                            format!("Could not open the completed download: {error}").into(),
                        ));
                        return;
                    }
                }
            };
            match crate::remote_file_picker::finish_download(&path) {
                Ok(receiver) => {
                    *transfer_queue_export_pending.borrow_mut() = Some(PendingMobileRemoteExport {
                        receiver,
                        tab_id,
                        transfer_id: Some(id.to_string()),
                        path,
                    });
                    window.set_remote_files_operation_pending(true);
                    window.set_remote_files_status(crate::translate_status(
                        "Choose an export location for the completed download.".into(),
                    ));
                }
                Err(error) => window.set_remote_files_status(crate::translate_status(
                    format!("Could not start the file export: {error}").into(),
                )),
            }
        }
        #[cfg(not(any(target_os = "android", target_os = "ios")))]
        let _ = (window, id);
    });
    let transfer_queue_remove_workspace = Rc::clone(&workspace);
    let transfer_queue_remove_window = window.as_weak();
    window.on_remove_remote_file_transfer(move |id| {
        let Some(window) = transfer_queue_remove_window.upgrade() else {
            return;
        };
        {
            let result = transfer_queue_remove_workspace
                .borrow_mut()
                .active_mut()
                .transport
                .as_mut()
                .ok_or_else(|| anyhow::anyhow!("The active SSH session is unavailable."))
                .and_then(|transport| transport.remove_queued_transfer(id.as_str()));
            match result {
                Ok(()) => {
                    window.set_remote_files_status(crate::translate_status(
                        "Queue item removed. Any partial stage was left untouched.".into(),
                    ));
                    refresh_transfer_queue(
                        &window,
                        transfer_queue_remove_workspace.borrow().active(),
                    );
                }
                Err(error) => window.set_remote_files_status(crate::translate_status(
                    format!("Could not remove the queue item: {error}").into(),
                )),
            }
        }
        #[cfg(not(any(target_os = "android", target_os = "ios")))]
        let _ = id;
    });
    let transfer_queue_discard_workspace = Rc::clone(&workspace);
    let transfer_queue_discard_window = window.as_weak();
    window.on_discard_remote_file_transfer_queue(move || {
        let Some(window) = transfer_queue_discard_window.upgrade() else {
            return;
        };
        {
            let result = transfer_queue_discard_workspace
                .borrow_mut()
                .active_mut()
                .transport
                .as_mut()
                .ok_or_else(|| anyhow::anyhow!("The active SSH session is unavailable."))
                .and_then(|transport| transport.discard_unreadable_transfer_queue());
            match result {
                Ok(()) => {
                    window.set_remote_files_transfer_queue_discard_review_visible(false);
                    window.set_remote_files_status(crate::translate_status(
                        "The unreadable queue journal was removed. Partial transfer files remain untouched.".into(),
                    ));
                    refresh_transfer_queue(
                        &window,
                        transfer_queue_discard_workspace.borrow().active(),
                    );
                }
                Err(error) => {
                    window.set_remote_files_status(crate::translate_status(
                        format!("Could not remove the saved transfer queue: {error}").into(),
                    ));
                }
            }
        }
    });
    let transfer_queue_close_window = window.as_weak();
    window.on_close_remote_file_transfer_queue(move || {
        if let Some(window) = transfer_queue_close_window.upgrade() {
            window.set_remote_files_transfer_queue_visible(false);
            window.set_remote_files_transfer_queue_discard_review_visible(false);
        }
    });
    let remote_files_close_pending = Rc::clone(&pending_remote_transfer);
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let remote_files_close_mobile_picker = Rc::clone(&pending_mobile_remote_picker);
    let remote_files_close_window = window.as_weak();
    window.on_close_remote_files(move || {
        if let Some(transfer) = remote_files_close_pending.borrow_mut().take() {
            discard_pending_remote_file_transfer(transfer);
        }
        #[cfg(any(target_os = "android", target_os = "ios"))]
        if let Some(picker) = remote_files_close_mobile_picker.borrow_mut().take() {
            discard_pending_mobile_remote_picker(picker);
        }
        if let Some(window) = remote_files_close_window.upgrade() {
            window.set_remote_files_visible(false);
            window.set_remote_files_text_preview_visible(false);
            window.set_remote_files_text_preview_content("".into());
            window.set_remote_files_text_preview_original("".into());
            window.set_remote_files_text_preview_identity("".into());
            window.set_remote_files_text_discard_review_visible(false);
            window.set_remote_files_rename_review_visible(false);
            window.set_remote_files_delete_review_visible(false);
            window.set_remote_files_transfer_review_visible(false);
            window.set_remote_files_transfer_queue_visible(false);
            window.set_remote_files_transfer_queue_discard_review_visible(false);
            window.set_remote_files_operation_pending(false);
            window.set_remote_files_status(crate::translate_status("".into()));
        }
    });
    #[cfg(all(
        unix,
        not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
    ))]
    {
        use crate::{appearance::store, elevation};
        window.set_elevation_supported(true);
        let provider = store::read("elevation-provider").unwrap_or_default();
        let index = ["auto", "run0", "sudo", "doas"]
            .iter()
            .position(|p| *p == provider)
            .unwrap_or(0);
        window.set_elevation_provider(index as i32);
        window.set_elevation_accent(store::read("elevation-accent").as_deref() != Some("off"));
        window.on_elevation_preview(|provider, user, file| {
            elevation::command(provider.as_str(), user.as_str(), file.as_str())
                .map(|argv| elevation::preview(&argv))
                .unwrap_or_default()
                .into()
        });
        let launch_workspace = Rc::clone(&workspace);
        let launch_window = window.as_weak();
        window.on_open_elevation(move |provider, user, file, mode, reviewed, accent| {
            let Some(window) = launch_window.upgrade() else {
                return;
            };
            let mut workspace = launch_workspace.borrow_mut();
            if window.get_connecting()
                || !(0..=2).contains(&mode)
                || (mode == 2 && file.is_empty())
                || (mode != 2 && !file.is_empty())
                || (mode == 1 && !workspace.can_split_pane())
            {
                window.set_input_error("The local request changed. Review it again.".into());
                return;
            }
            let Some(argv) = elevation::command(provider.as_str(), user.as_str(), file.as_str())
                .filter(|a| elevation::preview(a) == reviewed.as_str())
            else {
                window.set_input_error(
                    "Provider unavailable or changed. Review the local request again.".into(),
                );
                return;
            };
            let size = terminal_grid(&window);
            let transport = match crate::session::spawn_elevation(size.0, size.1, &argv) {
                Ok(transport) => Some(transport),
                Err(error) => {
                    window.set_input_error(format!("Local launch failed: {error}").into());
                    return;
                }
            };
            let helper = if mode == 2 {
                "sudoedit"
            } else {
                argv[0].rsplit('/').next().unwrap_or("")
            };
            let title = format!("Local {helper} → {user}");
            if mode == 1 {
                if workspace
                    .split_active(title.clone(), transport, size, Orientation::Horizontal)
                    .is_none()
                {
                    return;
                }
            } else {
                workspace.create_tab(title.clone(), transport, size);
            }
            let active = workspace.active_mut();
            active.private_session = true;
            active.terminal.context.request(title.clone());
            window.set_session_title(title.into());
            window.set_session_active(active.connected());
            window.set_history_offset(0);
            window.set_elevation_accent(accent);
            let saved = store::write("elevation-accent", if accent { "on" } else { "off" })
                && (mode == 2 || store::write("elevation-provider", provider.as_str()));
            window.set_input_error(if saved {
                "".into()
            } else {
                "Session opened but preferences could not be saved.".into()
            });
            window.invoke_dismiss_review();
            if let Err(error) = update_terminal_view(&window, &mut active.terminal) {
                window.set_input_error(format!("Terminal render failed: {error}").into());
            }
            refresh_tabs(&window, &mut workspace);
        });
    }
    let apply_theme_workspace = Rc::clone(&workspace);
    let apply_theme_window = window.as_weak();
    window.on_apply_terminal_theme(move |theme| {
        let Some(window) = apply_theme_window.upgrade() else {
            return;
        };
        let mut workspace = apply_theme_workspace.borrow_mut();
        if let Err(error) = workspace.set_theme(theme.as_str()) {
            crate::set_status(
                &window,
                format!("Could not apply terminal theme: {error}").into(),
            );
            return;
        }
        let active = workspace.active_mut();
        if let Err(error) = update_terminal_view(&window, &mut active.terminal) {
            crate::set_status(
                &window,
                format!("Could not redraw terminal theme: {error}").into(),
            );
        }
    });
    let pending = Rc::new(RefCell::new(None::<PendingSession>));
    let pending_close_tab = Rc::new(Cell::new(None::<i32>));
    let search_request = Rc::new(RefCell::new(None::<(String, bool)>));
    let pending_recovery = Rc::new(RefCell::new(pending_recovery));

    window.set_workspace_tabs_supported(true);
    window.set_ssh_private_key_supported(true);
    window.set_terminal_image_transmit_supported(true);
    refresh_saved_workspace_sets(window);
    #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
    let child_windows = Rc::new(RefCell::new(
        Vec::<(slint::Weak<MainWindow>, slint::Timer)>::new(),
    ));
    #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
    {
        window.set_workspace_windows_supported(true);
        let child_windows_for_callback = Rc::clone(&child_windows);
        let parent_window = window.as_weak();
        window.on_new_workspace_window(move || {
            let Some(parent) = parent_window.upgrade() else {
                return;
            };
            let _ = open_child_window(&parent, &child_windows_for_callback, None);
        });
    }
    if pending_recovery.borrow().is_some() {
        let message = if window.get_workspace_windows_supported() {
            "A previous session ended with saved window layouts. Restoring creates fresh local shells and disconnected SSH slots; it never reconnects to remote hosts."
        } else {
            "A previous session ended with a saved pane layout. Restoring creates a fresh local shell or a disconnected SSH slot; it never reconnects to a remote host."
        };
        window.set_workspace_recovery_message(message.into());
        window.set_workspace_recovery_visible(true);
    }

    let save_set_window = window.as_weak();
    window.on_save_workspace_set(move |name| {
        let Some(window) = save_set_window.upgrade() else {
            return;
        };
        let (windows, private_windows_excluded) = capture_windows();
        let set = workspace_sets::WorkspaceSet {
            name: name.to_string(),
            windows,
        };
        if set.windows.is_empty() {
            crate::set_workspace_set_status(
                &window,
                "No workspace windows were saved because private sessions are excluded.".into(),
            );
            return;
        }
        let saved_window_count = set.windows.len();
        match workspace_sets::save(set) {
            Ok(()) => {
                refresh_saved_workspace_sets(&window);
                window.set_selected_workspace_set(name.clone());
                let status =
                    workspace_set_save_status(saved_window_count, private_windows_excluded);
                crate::set_workspace_set_status(&window, status.into());
            }
            Err(error) => crate::set_workspace_set_status(&window, error.into()),
        }
    });

    #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
    {
        let restore_set_window = window.as_weak();
        let restore_set_children = Rc::clone(&child_windows);
        window.on_restore_workspace_set(move |name| {
            let Some(window) = restore_set_window.upgrade() else {
                return;
            };
            let Some(set) = workspace_sets::find(name.as_str()) else {
                crate::set_workspace_set_status(&window, "Saved window set was not found.".into());
                refresh_saved_workspace_sets(&window);
                return;
            };
            let mut opened = 0;
            for layout in set.windows {
                if open_child_window(&window, &restore_set_children, Some(layout)).is_none() {
                    crate::set_workspace_set_status(&window,
                        format!("Opened {opened} of the saved windows; a later window could not be opened.")
                            .into(),
                    );
                    return;
                }
                opened += 1;
            }
            window.set_settings_visible(false);
            crate::set_workspace_set_status(&window,
                format!("Opened {opened} fresh workspace windows. Remote sessions remain disconnected.")
                    .into(),
            );
            save_recovery_snapshot();
        });
    }

    let remove_set_window = window.as_weak();
    window.on_remove_workspace_set(move |name| {
        let Some(window) = remove_set_window.upgrade() else {
            return;
        };
        match workspace_sets::remove(name.as_str()) {
            Ok(true) => {
                refresh_saved_workspace_sets(&window);
                window.set_selected_workspace_set("".into());
                crate::set_workspace_set_status(&window, "Removed the saved window set.".into());
            }
            Ok(false) => {
                crate::set_workspace_set_status(&window, "Saved window set was not found.".into())
            }
            Err(error) => crate::set_workspace_set_status(&window, error.into()),
        }
    });

    let export_set_window = window.as_weak();
    window.on_export_workspace_sets(move || {
        let Some(window) = export_set_window.upgrade() else {
            return "".into();
        };
        match workspace_sets::export_json() {
            Ok(json) => {
                window.set_workspace_set_profile_json(json.clone().into());
                window.set_workspace_set_profile_status(crate::translate_status(
                    "Exported window layouts without session data or credentials.".into(),
                ));
                json.into()
            }
            Err(error) => {
                window.set_workspace_set_profile_status(crate::translate_status(error.into()));
                window.get_workspace_set_profile_json()
            }
        }
    });

    let pending_set_import = Rc::new(RefCell::new(None::<String>));
    let preview_set_window = window.as_weak();
    let preview_set_import = Rc::clone(&pending_set_import);
    window.on_preview_workspace_set_import(move |json| {
        let Some(window) = preview_set_window.upgrade() else {
            return;
        };
        match workspace_sets::parse_json(json.as_str()) {
            Ok(incoming) if !incoming.is_empty() => {
                let existing = workspace_sets::list();
                let matching = incoming
                    .iter()
                    .filter(|set| existing.iter().any(|saved| saved.name == set.name))
                    .count();
                window.set_workspace_set_profile_status(crate::translate_status(
                    format!(
                        "Ready to import {} window sets; {matching} name matches may be replaced if selected.",
                        incoming.len(),
                    )
                    .into(),
                ));
                *preview_set_import.borrow_mut() = Some(json.to_string());
                window.set_workspace_set_profile_ready(true);
            }
            Ok(_) => {
                preview_set_import.borrow_mut().take();
                window.set_workspace_set_profile_status(crate::translate_status("The import contains no saved window sets.".into()));
                window.set_workspace_set_profile_ready(false);
            }
            Err(error) => {
                preview_set_import.borrow_mut().take();
                window.set_workspace_set_profile_status(crate::translate_status(error.into()));
                window.set_workspace_set_profile_ready(false);
            }
        }
    });

    let apply_set_window = window.as_weak();
    let apply_set_import = Rc::clone(&pending_set_import);
    window.on_apply_workspace_set_import(move || {
        let Some(window) = apply_set_window.upgrade() else {
            return;
        };
        let Some(json) = apply_set_import.borrow_mut().take() else {
            window.set_workspace_set_profile_status(crate::translate_status(
                "Review a valid window set profile before applying it.".into(),
            ));
            window.set_workspace_set_profile_ready(false);
            return;
        };
        match workspace_sets::import_json(
            json.as_str(),
            window.get_workspace_set_replace_matching(),
        ) {
            Ok(count) => {
                refresh_saved_workspace_sets(&window);
                window.set_workspace_set_profile_status(crate::translate_status(
                    format!("Imported {count} saved window sets on this device.").into(),
                ));
                window.set_workspace_set_profile_ready(false);
            }
            Err(error) => {
                *apply_set_import.borrow_mut() = Some(json);
                window.set_workspace_set_profile_status(crate::translate_status(error.into()));
                window.set_workspace_set_profile_ready(true);
            }
        }
    });

    let restore_recovery_window = window.as_weak();
    let restore_recovery_pending = Rc::clone(&pending_recovery);
    #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
    let restore_recovery_children = Rc::clone(&child_windows);
    let restore_recovery_workspace = Rc::clone(&workspace);
    window.on_restore_workspace_recovery(move || {
        let Some(window) = restore_recovery_window.upgrade() else {
            return;
        };
        let Some(layouts) = restore_recovery_pending.borrow_mut().take() else {
            window.set_workspace_recovery_visible(false);
            return;
        };
        #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
        let mut layouts = layouts;
        let Some(first) = layouts.first().cloned() else {
            workspace_sets::clear_recovery();
            RECOVERY_PENDING.with(|pending| pending.set(false));
            window.set_workspace_recovery_visible(false);
            return;
        };
        let size = terminal_grid(&window);
        let sessions = restored_window_sessions(&window, &first, size);
        if !restore_recovery_workspace.borrow_mut().replace_layout(
            &first.root,
            first.active_pane,
            sessions,
            size,
        ) {
            *restore_recovery_pending.borrow_mut() = Some(layouts);
            crate::set_status(&window, "The recovered workspace window is invalid; recovery was retained.".into());
            return;
        }
        #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
        {
            for layout in layouts.drain(1..) {
                if open_child_window(&window, &restore_recovery_children, Some(layout)).is_none() {
                    crate::set_status(&window, "Some recovered windows could not be opened; the open layouts were restored.".into());
                    break;
                }
            }
        }
        window.set_workspace_recovery_visible(false);
        window.set_settings_visible(false);
        {
            let mut workspace = restore_recovery_workspace.borrow_mut();
            let active = workspace.active();
            window.set_session_title(active.title.clone().into());
            window.set_session_active(active.connected());
            window.set_history_offset(0);
            window.set_search_query(active.search_query.clone().into());
            window.invoke_dismiss_review();
            if let Err(error) = update_terminal_view(&window, &mut workspace.active_mut().terminal) {
                crate::set_status(&window, format!("Terminal render failed: {error}").into());
            }
            refresh_tabs(&window, &mut workspace);
        }
        RECOVERY_PENDING.with(|pending| pending.set(false));
        save_recovery_snapshot();
        crate::set_status(&window,
            "Recovered the workspace layout using fresh local shells and disconnected SSH slots."
                .into(),
        );
    });

    let discard_recovery_window = window.as_weak();
    let discard_recovery_pending = Rc::clone(&pending_recovery);
    window.on_discard_workspace_recovery(move || {
        discard_recovery_pending.borrow_mut().take();
        workspace_sets::clear_recovery();
        RECOVERY_PENDING.with(|pending| pending.set(false));
        if let Some(window) = discard_recovery_window.upgrade() {
            window.set_workspace_recovery_visible(false);
            save_recovery_snapshot();
        }
    });
    let private_key_sender = private_key_sender.clone();
    let import_window = window.as_weak();
    window.on_import_ssh_private_key(move || {
        let Some(window) = import_window.upgrade() else {
            return;
        };
        if window.get_connecting() {
            return;
        }
        crate::set_status(
            &window,
            "Choose an SSH private-key file. It will stay on this device.".into(),
        );
        if let Err(error) = private_key_import::request(private_key_sender.clone()) {
            crate::set_status(&window, error.into());
        }
    });
    let clear_key = Rc::clone(&selected_private_key);
    let clear_key_window = window.as_weak();
    window.on_clear_ssh_private_key(move || {
        clear_key.borrow_mut().take();
        if let Some(window) = clear_key_window.upgrade() {
            window.set_ssh_private_key_selected(false);
            window.set_ssh_private_key_passphrase("".into());
        }
    });

    let initial_transport: Option<Box<dyn SessionTransport>> = {
        #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
        {
            match restore_layout.as_ref() {
                Some(_) => None,
                None => match spawn_local_shell(initial_size.0, initial_size.1) {
                    Ok(transport) => Some(transport),
                    Err(error) => {
                        window.set_input_error(
                            format!("Could not start local shell: {error}").into(),
                        );
                        None
                    }
                },
            }
        }
        #[cfg(any(target_os = "android", target_os = "ios"))]
        {
            None
        }
    };
    if initial_transport.is_some() {
        let mut state = workspace.borrow_mut();
        let tab = state.active_mut();
        tab.title = "Local shell".to_owned();
        tab.transport = initial_transport;
    }
    if let Some(layout) = restore_layout {
        let size = terminal_grid(window);
        let sessions = restored_window_sessions(window, &layout, size);
        if !workspace
            .borrow_mut()
            .replace_layout(&layout.root, layout.active_pane, sessions, size)
        {
            crate::set_status(&window, "The saved workspace window is invalid.".into());
        }
    }
    window.set_session_title(workspace.borrow().active().title.clone().into());
    window.set_session_active(workspace.borrow().active().connected());
    refresh_tabs(window, &mut workspace.borrow_mut());
    #[cfg(any(target_os = "android", target_os = "ios"))]
    crate::set_status(&window, "No session · connect to a remote SSH host".into());

    let save_layout_workspace = Rc::clone(&workspace);
    let save_layout_window = window.as_weak();
    window.on_save_workspace_layout(move |name| {
        let Some(window) = save_layout_window.upgrade() else {
            return;
        };
        let (root, active_pane) = save_layout_workspace.borrow().layout_template();
        let layout = workspace_layouts::Layout {
            name: name.to_string(),
            root,
            active_pane,
        };
        match workspace_layouts::save(layout) {
            Ok(()) => {
                crate::refresh_saved_workspace_layouts(&window);
                window.set_selected_workspace_layout(name.clone());
                window.set_workspace_layout_name(name.clone());
                window.set_workspace_layout_status(crate::translate_status(
                    "Saved the current pane arrangement.".into(),
                ));
            }
            Err(error) => window.set_workspace_layout_status(crate::translate_status(error.into())),
        }
    });

    let restore_layout_workspace = Rc::clone(&workspace);
    let restore_layout_window = window.as_weak();
    window.on_restore_workspace_layout(move |name| {
        let Some(window) = restore_layout_window.upgrade() else {
            return;
        };
        if window.get_connecting() {
            window.set_workspace_layout_status(crate::translate_status(
                "Wait for the connection attempt to finish.".into(),
            ));
            return;
        }
        let Some(layout) = workspace_layouts::find(name.as_str()) else {
            window.set_workspace_layout_status(crate::translate_status(
                "Saved workspace layout was not found.".into(),
            ));
            crate::refresh_saved_workspace_layouts(&window);
            return;
        };
        let size = terminal_grid(&window);
        let mut sessions: Vec<(String, Option<Box<dyn SessionTransport>>)> =
            Vec::with_capacity(layout.root.pane_count());
        for _ in 0..layout.root.pane_count() {
            #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
            let transport = match spawn_local_shell(size.0, size.1) {
                Ok(transport) => Some(transport as Box<dyn SessionTransport>),
                Err(error) => {
                    for (_, mut transport) in sessions {
                        if let Some(transport) = transport.as_mut() {
                            transport.close();
                        }
                    }
                    window.set_workspace_layout_status(crate::translate_status(
                        format!("Could not restore the layout: {error}").into(),
                    ));
                    return;
                }
            };
            #[cfg(any(target_os = "android", target_os = "ios"))]
            let transport: Option<Box<dyn SessionTransport>> = None;
            let title = if transport.is_some() {
                "Local shell"
            } else {
                "New session"
            };
            sessions.push((title.to_owned(), transport));
        }
        let restored = restore_layout_workspace.borrow_mut().restore_layout(
            &layout.root,
            layout.active_pane,
            sessions,
            size,
        );
        if !restored {
            window.set_workspace_layout_status(crate::translate_status(
                "The saved workspace layout is invalid.".into(),
            ));
            return;
        }
        let mut workspace = restore_layout_workspace.borrow_mut();
        let active = workspace.active_mut();
        window.set_session_title(active.title.clone().into());
        window.set_session_active(active.connected());
        window.set_history_offset(0);
        window.set_search_query(active.search_query.clone().into());
        window.invoke_dismiss_review();
        if let Err(error) = update_terminal_view(&window, &mut active.terminal) {
            crate::set_status(&window, format!("Terminal render failed: {error}").into());
        }
        refresh_tabs(&window, &mut workspace);
        window.set_settings_visible(false);
        window.set_workspace_layout_status(crate::translate_status(
            "Opened fresh sessions from the saved layout. No remote connection was resumed.".into(),
        ));
    });

    let remove_layout_window = window.as_weak();
    window.on_remove_workspace_layout(move |name| {
        let Some(window) = remove_layout_window.upgrade() else {
            return;
        };
        match workspace_layouts::remove(name.as_str()) {
            Ok(true) => {
                crate::refresh_saved_workspace_layouts(&window);
                window.set_selected_workspace_layout("".into());
                window.set_workspace_layout_status(crate::translate_status(
                    "Removed the saved layout.".into(),
                ));
            }
            Ok(false) => window.set_workspace_layout_status(crate::translate_status(
                "Saved layout was not found.".into(),
            )),
            Err(error) => window.set_workspace_layout_status(crate::translate_status(error.into())),
        }
    });

    let close_pending = Rc::clone(&pending);
    let close_workspace = Rc::clone(&workspace);
    let close_request_window = window.as_weak();
    window.window().on_close_requested(move || {
        let Some(window) = close_request_window.upgrade() else {
            return slint::CloseRequestResponse::HideWindow;
        };
        if window.get_connecting() || close_workspace.borrow().needs_close_confirmation() {
            window.set_window_close_review_visible(true);
            return slint::CloseRequestResponse::KeepWindowShown;
        }
        save_recovery_snapshot();
        close_sessions(&close_pending, &close_workspace);
        slint::CloseRequestResponse::HideWindow
    });

    let confirm_close_pending = Rc::clone(&pending);
    let confirm_close_workspace = Rc::clone(&workspace);
    let confirm_close_window = window.as_weak();
    window.on_confirm_window_close(move || {
        save_recovery_snapshot();
        close_sessions(&confirm_close_pending, &confirm_close_workspace);
        if let Some(window) = confirm_close_window.upgrade() {
            if let Err(error) = window.hide() {
                crate::set_status(&window, format!("Could not close kwiNG: {error}").into());
            }
        }
    });

    let new_tab_workspace = Rc::clone(&workspace);
    let new_tab_window = window.as_weak();
    window.on_new_workspace_tab(move || {
        let Some(window) = new_tab_window.upgrade() else {
            return;
        };
        if window.get_connecting() {
            return;
        }
        let size = terminal_grid(&window);
        #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
        let next = match spawn_local_shell(size.0, size.1) {
            Ok(transport) => Some(transport as Box<dyn SessionTransport>),
            Err(error) => {
                window.set_input_error(format!("Could not start local shell: {error}").into());
                None
            }
        };
        #[cfg(any(target_os = "android", target_os = "ios"))]
        let next: Option<Box<dyn SessionTransport>> = None;
        let title = if next.is_some() {
            "Local shell"
        } else {
            "New session"
        };
        new_tab_workspace
            .borrow_mut()
            .create_tab(title.to_owned(), next, size);
        let mut workspace = new_tab_workspace.borrow_mut();
        window.set_session_title(workspace.active().title.clone().into());
        window.set_session_active(workspace.active().connected());
        window.set_history_offset(0);
        window.invoke_dismiss_review();
        refresh_tabs(&window, &mut workspace);
        crate::set_status(
            &window,
            if workspace.active().connected() {
                "Local shell · xterm-256color".into()
            } else {
                "New tab · connect to an SSH host".into()
            },
        );
    });

    let select_workspace = Rc::clone(&workspace);
    let select_window = window.as_weak();
    window.on_select_workspace_tab(move |id| {
        let Some(window) = select_window.upgrade() else {
            return;
        };
        if window.get_connecting() || !select_workspace.borrow_mut().select(id) {
            return;
        }
        let mut workspace = select_workspace.borrow_mut();
        let tab = workspace.active();
        window.set_session_title(tab.title.clone().into());
        window.set_session_active(tab.connected());
        window.set_history_offset(tab.terminal.history_state().0.min(i32::MAX as usize) as i32);
        window.set_search_query(tab.search_query.clone().into());
        window.set_search_status(crate::translate_status("".into()));
        window.invoke_dismiss_review();
        refresh_tabs(&window, &mut workspace);
    });

    let move_workspace = Rc::clone(&workspace);
    let move_window = window.as_weak();
    window.on_move_workspace_tab(move |direction| {
        let Some(window) = move_window.upgrade() else {
            return;
        };
        if window.get_connecting() || !move_workspace.borrow_mut().move_active(direction) {
            return;
        }
        refresh_tabs(&window, &mut move_workspace.borrow_mut());
    });

    let split_workspace = Rc::clone(&workspace);
    let split_window = window.as_weak();
    window.on_split_workspace_pane(move |orientation| {
        let Some(window) = split_window.upgrade() else {
            return;
        };
        if window.get_connecting() {
            return;
        }
        let orientation = match orientation {
            0 => Orientation::Horizontal,
            1 => Orientation::Vertical,
            _ => return,
        };
        let size = terminal_grid(&window);
        #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
        let next = match spawn_local_shell(size.0, size.1) {
            Ok(transport) => Some(transport as Box<dyn SessionTransport>),
            Err(error) => {
                window.set_input_error(format!("Could not start local shell: {error}").into());
                None
            }
        };
        #[cfg(any(target_os = "android", target_os = "ios"))]
        let next: Option<Box<dyn SessionTransport>> = None;
        let title = if next.is_some() {
            "Local shell"
        } else {
            "New session"
        };
        let mut workspace = split_workspace.borrow_mut();
        if workspace
            .split_active(title.to_owned(), next, size, orientation)
            .is_none()
        {
            return;
        }
        window.set_session_title(workspace.active().title.clone().into());
        window.set_session_active(workspace.active().connected());
        window.invoke_dismiss_review();
        if let Err(error) = update_terminal_view(&window, &mut workspace.active_mut().terminal) {
            crate::set_status(&window, format!("Terminal render failed: {error}").into());
        }
        refresh_tabs(&window, &mut workspace);
        crate::set_status(&window, "Split pane · new session".into());
    });

    let focus_workspace = Rc::clone(&workspace);
    let focus_window = window.as_weak();
    window.on_focus_workspace_pane(move |direction| {
        let Some(window) = focus_window.upgrade() else {
            return;
        };
        let direction = match direction {
            0 => Direction::Left,
            1 => Direction::Right,
            2 => Direction::Up,
            3 => Direction::Down,
            _ => return,
        };
        let mut workspace = focus_workspace.borrow_mut();
        if !workspace.focus_pane_direction(direction) {
            return;
        }
        let active = workspace.active();
        window.set_session_title(active.title.clone().into());
        window.set_session_active(active.connected());
        window.set_history_offset(active.terminal.history_state().0.min(i32::MAX as usize) as i32);
        window.set_search_query(active.search_query.clone().into());
        window.invoke_dismiss_review();
        if let Err(error) = update_terminal_view(&window, &mut workspace.active_mut().terminal) {
            crate::set_status(&window, format!("Terminal render failed: {error}").into());
        }
        refresh_tabs(&window, &mut workspace);
    });

    let resize_workspace = Rc::clone(&workspace);
    let resize_window = window.as_weak();
    window.on_resize_workspace_pane(move |direction, amount| {
        let Some(window) = resize_window.upgrade() else {
            return;
        };
        let direction = match direction {
            0 => Direction::Right,
            1 => Direction::Down,
            _ => return,
        };
        let mut workspace = resize_workspace.borrow_mut();
        if !workspace.adjust_active_pane(direction, amount) {
            return;
        }
        refresh_tabs(&window, &mut workspace);
    });

    let equalize_workspace = Rc::clone(&workspace);
    let equalize_window = window.as_weak();
    window.on_equalize_workspace_panes(move || {
        let Some(window) = equalize_window.upgrade() else {
            return;
        };
        if window.get_connecting() {
            return;
        }
        let mut workspace = equalize_workspace.borrow_mut();
        if !workspace.equalize_panes() {
            return;
        }
        refresh_tabs(&window, &mut workspace);
        crate::set_status(
            &window,
            crate::appearance::translate("Equalized pane sizes.").into(),
        );
    });

    let maximize_workspace = Rc::clone(&workspace);
    let maximize_window = window.as_weak();
    window.on_toggle_workspace_pane_maximize(move || {
        let Some(window) = maximize_window.upgrade() else {
            return;
        };
        if window.get_connecting() {
            return;
        }
        let mut workspace = maximize_workspace.borrow_mut();
        if !workspace.toggle_pane_maximize() {
            return;
        }
        let message = if workspace.is_pane_maximized() {
            "Maximized the focused pane."
        } else {
            "Restored the pane layout."
        };
        refresh_tabs(&window, &mut workspace);
        crate::set_status(&window, crate::appearance::translate(message).into());
    });

    let drag_workspace = Rc::clone(&workspace);
    let drag_window = window.as_weak();
    window.on_drag_workspace_divider(move |id, amount| {
        let Some(window) = drag_window.upgrade() else {
            return;
        };
        if id < 0 {
            return;
        }
        let mut workspace = drag_workspace.borrow_mut();
        if workspace.adjust_divider(id as usize, amount) {
            refresh_tabs(&window, &mut workspace);
        }
    });

    let restore_workspace = Rc::clone(&workspace);
    let restore_window = window.as_weak();
    window.on_restore_closed_workspace_tab(move || {
        let Some(window) = restore_window.upgrade() else {
            return;
        };
        if window.get_connecting() || !restore_workspace.borrow_mut().restore_closed_tab() {
            return;
        }
        let mut workspace = restore_workspace.borrow_mut();
        let active = workspace.active();
        let title = active.title.clone();
        let history_offset = active.terminal.history_state().0.min(i32::MAX as usize) as i32;
        let search_query = active.search_query.clone();
        window.set_session_title(title.into());
        window.set_session_active(false);
        window.set_history_offset(history_offset);
        window.set_search_query(search_query.into());
        window.set_search_status(crate::translate_status("".into()));
        window.invoke_dismiss_review();
        let render_result = update_terminal_view(&window, &mut workspace.active_mut().terminal);
        if let Err(error) = render_result {
            crate::set_status(&window, format!("Terminal render failed: {error}").into());
        } else {
            crate::set_status(
                &window,
                "Restored tab · session remains disconnected".into(),
            );
        }
        refresh_tabs(&window, &mut workspace);
    });

    let request_close_workspace = Rc::clone(&workspace);
    let request_close_pending = Rc::clone(&pending_close_tab);
    let request_close_window = window.as_weak();
    window.on_request_close_workspace_tab(move |id| {
        let Some(window) = request_close_window.upgrade() else {
            return;
        };
        if window.get_connecting() {
            return;
        }
        let workspace = request_close_workspace.borrow();
        let Some(tab) = workspace.tab(id) else { return };
        let state = tab.state();
        let needs_confirmation = matches!(
            state,
            Some(
                TransportState::Running
                    | TransportState::Connecting
                    | TransportState::AwaitingAuthentication(_)
            )
        );
        if needs_confirmation {
            request_close_pending.set(Some(id));
            window.set_close_tab_title(tab.title.clone().into());
            window.set_close_tab_review_visible(true);
            return;
        }
        drop(workspace);
        request_close_workspace
            .borrow_mut()
            .close_tab(id, terminal_grid(&window));
        let mut workspace = request_close_workspace.borrow_mut();
        window.set_session_title(workspace.active().title.clone().into());
        window.set_session_active(workspace.active().connected());
        window.set_history_offset(
            workspace
                .active()
                .terminal
                .history_state()
                .0
                .min(i32::MAX as usize) as i32,
        );
        refresh_tabs(&window, &mut workspace);
    });

    let confirm_workspace = Rc::clone(&workspace);
    let confirm_tab = Rc::clone(&pending_close_tab);
    let confirm_window = window.as_weak();
    window.on_confirm_close_workspace_tab(move || {
        let Some(window) = confirm_window.upgrade() else {
            return;
        };
        let Some(id) = confirm_tab.take() else { return };
        confirm_workspace
            .borrow_mut()
            .close_tab(id, terminal_grid(&window));
        let mut workspace = confirm_workspace.borrow_mut();
        window.set_session_title(workspace.active().title.clone().into());
        window.set_session_active(workspace.active().connected());
        window.set_history_offset(
            workspace
                .active()
                .terminal
                .history_state()
                .0
                .min(i32::MAX as usize) as i32,
        );
        window.set_input_error("".into());
        refresh_tabs(&window, &mut workspace);
    });

    let key_workspace = Rc::clone(&workspace);
    let encode_workspace = Rc::clone(&workspace);
    let input_window = window.as_weak();
    let send_result = Rc::new(move |bytes: &[u8]| {
        let Some(window) = input_window.upgrade() else {
            return false;
        };
        if bytes.is_empty() || window.get_connection_panel_visible() || window.get_connecting() {
            return false;
        }
        let sent = key_workspace
            .borrow_mut()
            .active_mut()
            .transport
            .as_mut()
            .is_some_and(|transport| {
                transport.state() == TransportState::Running && transport.write_input(bytes).is_ok()
            });
        if sent {
            window.set_history_offset(0);
        }
        window.set_input_error(if sent {
            "".into()
        } else {
            "Input not sent · check the connection and retry".into()
        });
        sent
    });
    let send_result_for_input = Rc::clone(&send_result);
    let send = Rc::new(move |bytes: &[u8]| {
        let _ = send_result_for_input(bytes);
    });
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let terminal_runbook_context = {
        let route_workspace = Rc::clone(&workspace);
        Rc::new(move || {
            let workspace = route_workspace.borrow();
            let tab = workspace.active();
            if !tab.connected()
                || tab.private_session
                || tab.terminal.is_alternate_screen()
                || tab.terminal.context.boundary()
                || tab.terminal.context.requested()
            {
                return None;
            }
            let details = tab.ssh_reconnect.as_ref()?;
            if details.private_session {
                return None;
            }
            Some((
                format!(
                    "{}\n{}\n{}\n{}\n{}",
                    details.gateway_url.as_deref().unwrap_or(""),
                    details.host,
                    details.port,
                    details.username,
                    details.expected_fingerprint
                ),
                format!("native:{}:{}", tab.id, tab.session_generation),
            ))
        })
    };
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let terminal_runbook_state = {
        let context: Rc<dyn Fn() -> Option<(String, String)>> = terminal_runbook_context.clone();
        crate::runbooks::terminal_execution::install_callbacks(window, context)
    };
    let literal = send.clone();
    window.on_send_text(move |text| {
        literal(text.as_str().as_bytes());
    });
    let image_window = window.as_weak();
    let image_workspace = Rc::clone(&workspace);
    #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
    let image_send = Rc::clone(&send);
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let image_mobile_picker = Rc::clone(&pending_mobile_remote_picker);
    window.on_choose_terminal_image(move || {
        let Some(window) = image_window.upgrade() else {
            return;
        };
        if !window.get_input_ready() {
            crate::set_status(
                &window,
                crate::appearance::translate("Connect to a terminal before sending an image.")
                    .into(),
            );
            return;
        }
        let tab_id = image_workspace.borrow().active_id();
        #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
        {
            let picker_window = window.as_weak();
            let picker_workspace = Rc::clone(&image_workspace);
            let picker_send = Rc::clone(&image_send);
            if let Err(error) = slint::spawn_local(async move {
                let file = rfd::AsyncFileDialog::new()
                    .set_title("Choose a PNG image to send to the terminal")
                    .add_filter("PNG image", &["png"])
                    .pick_file()
                    .await;
                let Some(file) = file else {
                    if let Some(window) = picker_window.upgrade() {
                        crate::set_status(
                            &window,
                            crate::appearance::translate("PNG image selection cancelled.").into(),
                        );
                    }
                    return;
                };
                let result = crate::kitty_transmit::read_selected_file(file.path());
                let Some(window) = picker_window.upgrade() else {
                    return;
                };
                match result {
                    Ok(bytes) => send_kitty_image_to_tab(
                        &window,
                        &picker_workspace,
                        picker_send.as_ref(),
                        tab_id,
                        &bytes,
                    ),
                    Err(error) => {
                        crate::set_status(&window, crate::appearance::translate(&error).into())
                    }
                }
            }) {
                crate::set_status(
                    &window,
                    crate::appearance::translate(&format!(
                        "Could not open the PNG image picker: {error}"
                    ))
                    .into(),
                );
            }
        }
        #[cfg(any(target_os = "android", target_os = "ios"))]
        {
            let mut pending_picker = image_mobile_picker.borrow_mut();
            if pending_picker.is_some() {
                crate::set_status(
                    &window,
                    crate::appearance::translate("Another file picker is already open.").into(),
                );
                return;
            }
            let (sender, receiver) = std::sync::mpsc::sync_channel(1);
            *pending_picker = Some(PendingMobileRemotePicker {
                receiver,
                purpose: MobileRemotePickerPurpose::KittyImage { tab_id },
            });
            if let Err(error) = crate::remote_file_picker::request_upload(sender) {
                pending_picker.take();
                crate::set_status(&window, crate::appearance::translate(&error).into());
            } else {
                crate::set_status(
                    &window,
                    crate::appearance::translate("Choose a PNG image to send to the terminal.")
                        .into(),
                );
            }
        }
    });
    let paste_workspace = Rc::clone(&workspace);
    let paste_window = window.as_weak();
    let paste_target = Rc::new(move || {
        let mut workspace = paste_workspace.borrow_mut();
        let tab = workspace.active_mut();
        let revision = tab.terminal.context.revision;
        if let Some(transport) = &tab.transport
            && transport.is_local_shell()
        {
            tab.terminal
                .context
                .observe_helper(transport.foreground_helper());
        }
        let target = tab.terminal.paste_target();
        if revision != target.revision
            && let Some(window) = paste_window.upgrade()
        {
            refresh_tabs(&window, &mut workspace);
        }
        target
    });
    let request_target = Rc::clone(&paste_target);
    let pending_paste = Rc::new(RefCell::new(None::<crate::paste::Review>));
    let request_paste_pending = Rc::clone(&pending_paste);
    let request_paste_send = Rc::clone(&send);
    let request_paste_window = window.as_weak();
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let request_runbook_state = Rc::clone(&terminal_runbook_state);
    window.on_request_terminal_paste(move |text| {
        let Some(window) = request_paste_window.upgrade() else {
            return;
        };
        if !window.get_input_ready() {
            return;
        }
        let pasted = Zeroizing::new(text.to_string());
        #[cfg(any(target_os = "android", target_os = "ios"))]
        let force_review =
            crate::runbooks::terminal_execution::has_pending_send(&request_runbook_state);
        #[cfg(not(any(target_os = "android", target_os = "ios")))]
        let force_review = false;
        match crate::paste::assess(&pasted) {
            crate::paste::PasteAssessment::Empty => {}
            crate::paste::PasteAssessment::Send if !force_review => {
                let target = request_target();
                if let Some(bytes) = crate::paste::Review::new(target, pasted).encode(target) {
                    request_paste_send(&bytes);
                }
            }
            crate::paste::PasteAssessment::Send | crate::paste::PasteAssessment::Review => {
                let mut pending = request_paste_pending.borrow_mut();
                if pending.is_some() {
                    return;
                }
                window.set_terminal_paste_text(crate::paste::review_preview(&pasted).into());
                *pending = Some(crate::paste::Review::new(request_target(), pasted));
                window.set_terminal_paste_review_visible(true);
            }
            crate::paste::PasteAssessment::TooLarge => {
                crate::set_status(
                    &window,
                    "Clipboard text exceeds the 64 KiB paste limit.".into(),
                );
            }
        }
    });
    let confirm_paste_pending = Rc::clone(&pending_paste);
    let confirm_paste_send = Rc::clone(&send_result);
    let confirm_paste_window = window.as_weak();
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let confirm_runbook_state = Rc::clone(&terminal_runbook_state);
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let confirm_runbook_context = Rc::clone(&terminal_runbook_context);
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let confirm_runbook_workspace = Rc::clone(&workspace);
    window.on_confirm_terminal_paste(move || {
        let Some(window) = confirm_paste_window.upgrade() else {
            confirm_paste_pending.borrow_mut().take();
            return;
        };
        let Some(text) = confirm_paste_pending.borrow_mut().take() else {
            return;
        };
        window.set_terminal_paste_text("".into());
        #[cfg(any(target_os = "android", target_os = "ios"))]
        let current_context = confirm_runbook_context();
        #[cfg(any(target_os = "android", target_os = "ios"))]
        let current_route = current_context.as_ref().map(|(route, _)| route.as_str());
        #[cfg(any(target_os = "android", target_os = "ios"))]
        let current_session = current_context.as_ref().map(|(_, session)| session.as_str());
        #[cfg(any(target_os = "android", target_os = "ios"))]
        let session_matches = crate::runbooks::terminal_execution::pending_send_matches_context(
            &confirm_runbook_state, current_route, current_session,
        );
        #[cfg(not(any(target_os = "android", target_os = "ios")))]
        let session_matches = true;
        let send_result = if window.get_input_ready() && session_matches && let Some(bytes) = text.encode(paste_target()) {
            #[cfg(any(target_os = "android", target_os = "ios"))]
            {
                let mut send_bytes = bytes;
                if crate::runbooks::terminal_execution::has_pending_send(&confirm_runbook_state) {
                    let enter = confirm_runbook_workspace.borrow_mut().active_mut().terminal.encode_key("", "enter", false, false, false);
                    send_bytes.extend_from_slice(&enter);
                }
                confirm_paste_send(&send_bytes)
            }
            #[cfg(not(any(target_os = "android", target_os = "ios")))]
            { confirm_paste_send(&bytes) }
        } else {
            crate::set_status(&window, "Paste canceled. The session, privileges or paste mode changed, or no safe text remains.".into());
            false
        };
        #[cfg(any(target_os = "android", target_os = "ios"))]
        crate::runbooks::terminal_execution::finish_pending_send(
            &window, &confirm_runbook_state, send_result, current_route, current_session,
        );
        #[cfg(not(any(target_os = "android", target_os = "ios")))]
        let _ = send_result;
        window.invoke_dismiss_terminal_paste_review();
    });
    let cancel_paste_pending = Rc::clone(&pending_paste);
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let cancel_runbook_state = Rc::clone(&terminal_runbook_state);
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let cancel_runbook_window = window.as_weak();
    #[cfg(any(target_os = "android", target_os = "ios"))]
    window.on_cancel_terminal_paste(move || {
        cancel_paste_pending.borrow_mut().take();
        if let Some(window) = cancel_runbook_window.upgrade() {
            crate::runbooks::terminal_execution::cancel_pending_send(
                &window,
                &cancel_runbook_state,
            );
        }
    });
    #[cfg(not(any(target_os = "android", target_os = "ios")))]
    window.on_cancel_terminal_paste(move || {
        cancel_paste_pending.borrow_mut().take();
    });
    let pressed_workspace = Rc::clone(&encode_workspace);
    let pressed_send = send.clone();
    window.on_send_key(move |text, name, control, alt, shift| {
        let bytes = {
            let mut workspace = pressed_workspace.borrow_mut();
            workspace.active_mut().terminal.encode_key(
                text.as_str(),
                name.as_str(),
                control,
                alt,
                shift,
            )
        };
        pressed_send(&bytes);
    });
    let repeat_workspace = Rc::clone(&encode_workspace);
    let repeated_send = send.clone();
    window.on_send_key_repeat(move |text, name, control, alt, shift| {
        let bytes = repeat_workspace
            .borrow_mut()
            .active_mut()
            .terminal
            .repeat_key(text.as_str(), name.as_str(), control, alt, shift);
        repeated_send(&bytes);
    });
    let release_workspace = Rc::clone(&encode_workspace);
    let released_send = send.clone();
    window.on_send_key_release(move |text, name, control, alt, shift| {
        let bytes = release_workspace
            .borrow_mut()
            .active_mut()
            .terminal
            .release_key(text.as_str(), name.as_str(), control, alt, shift);
        released_send(&bytes);
    });
    let mouse_workspace = Rc::clone(&encode_workspace);
    let mouse_send = send.clone();
    window.on_send_mouse(
        move |x, y, width, height, cell_width, cell_height, action, button, control, alt, shift| {
            let size = ghostty_vt::mouse::EncoderSize {
                screen_width: width.ceil().max(1.0) as u32,
                screen_height: height.ceil().max(1.0) as u32,
                cell_width: cell_width.ceil().max(1.0) as u32,
                cell_height: cell_height.ceil().max(1.0) as u32,
                padding_top: 0,
                padding_bottom: 0,
                padding_right: 0,
                padding_left: 0,
            };
            let bytes = mouse_workspace
                .borrow_mut()
                .active_mut()
                .terminal
                .encode_pointer_event(
                    action,
                    button,
                    ghostty_vt::mouse::Position { x, y },
                    size,
                    control,
                    alt,
                    shift,
                );
            let Some(bytes) = bytes else { return false };
            mouse_send(&bytes);
            true
        },
    );

    #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
    {
        window.set_local_supported(true);
        window.set_local_multiplexer_supported(cfg!(all(
            unix,
            not(any(
                target_arch = "wasm32",
                target_os = "android",
                target_os = "ios"
            ))
        )));
        let local_pending = Rc::clone(&pending);
        let local_workspace = Rc::clone(&workspace);
        let local_window = window.as_weak();
        window.on_open_local(move || {
            let Some(window) = local_window.upgrade() else {
                return;
            };
            if window.get_session_active() || window.get_connecting() {
                return;
            }
            let (rows, cols) = terminal_grid(&window);
            match spawn_local_shell(rows, cols) {
                Ok(shell) => {
                    let id = local_workspace.borrow().active_id();
                    *local_pending.borrow_mut() = Some(PendingSession {
                        transport: shell,
                        label: "Local shell".to_owned(),
                        startup_command: None,
                        known_host_pin: None,
                        target: id,
                        remembered_password: None,
                        private_session: false,
                        previous_private_session: false,
                        reconnect_details: None,
                    });
                    window.set_connecting(true);
                }
                Err(error) => {
                    window.set_input_error(format!("Could not start local shell: {error}").into())
                }
            }
        });
    }

    #[cfg(all(
        unix,
        not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
    ))]
    {
        let attach_workspace = Rc::clone(&workspace);
        let attach_window = window.as_weak();
        window.on_attach_local_multiplexer(move |provider, name, reviewed| {
            let Some(window) = attach_window.upgrade() else {
                return;
            };
            if window.get_connecting() {
                return;
            }
            let (rows, columns) = terminal_grid(&window);
            let transport = match spawn_local_multiplexer(
                rows,
                columns,
                provider.as_str(),
                name.as_str(),
                reviewed.as_str(),
            ) {
                Ok(transport) => transport,
                Err(error) => {
                    crate::set_status(
                        &window,
                        format!("Could not attach to the local multiplexer: {error}").into(),
                    );
                    return;
                }
            };
            let title = format!("{} · {}", provider.as_str(), name.as_str());
            let mut workspace = attach_workspace.borrow_mut();
            workspace.create_tab(title, Some(transport), (rows, columns));
            workspace.active_mut().private_session = true;
            let active = workspace.active();
            window.set_session_title(active.title.clone().into());
            window.set_session_active(true);
            window.set_ssh_reconnect_available(false);
            window.set_history_offset(0);
            window.set_search_query("".into());
            window.invoke_dismiss_review();
            if let Err(error) = update_terminal_view(&window, &mut workspace.active_mut().terminal)
            {
                crate::set_status(&window, format!("Terminal render failed: {error}").into());
            }
            crate::set_active_session_privacy(&window, true);
            refresh_tabs(&window, &mut workspace);
            crate::set_status(
                &window,
                "Attached to the local multiplexer. The new terminal tab is private.".into(),
            );
            save_recovery_snapshot();
        });
    }

    #[cfg(all(
        not(target_arch = "wasm32"),
        not(target_os = "android"),
        not(target_os = "ios")
    ))]
    {
        let telnet_workspace = Rc::clone(&workspace);
        let telnet_window = window.as_weak();
        window.on_connect_telnet(move |host, port, confirmed_plaintext| {
            let Some(window) = telnet_window.upgrade() else {
                return false;
            };
            if !window.get_telnet_supported() {
                window.set_telnet_panel_status(crate::translate_status(
                    crate::appearance::translate(
                        "The Telnet provider is no longer available in PATH.",
                    )
                    .into(),
                ));
                return false;
            }
            if window.get_connecting() {
                window.set_telnet_panel_status(crate::translate_status(
                    crate::appearance::translate(
                        "Wait for the current connection attempt to finish.",
                    )
                    .into(),
                ));
                return false;
            }
            let host = host.to_string();
            let port = port.to_string();
            let (rows, columns) = terminal_grid(&window);
            let transport = match crate::session::spawn_local_telnet(
                rows,
                columns,
                host.as_str(),
                port.as_str(),
                confirmed_plaintext,
            ) {
                Ok(transport) => transport,
                Err(error) => {
                    window.set_telnet_panel_status(crate::translate_status(
                        crate::appearance::translate(&format!(
                            "Could not start the Telnet provider: {error}"
                        ))
                        .into(),
                    ));
                    return false;
                }
            };
            let host = host.trim();
            let port = port.trim();
            let title = format!("Telnet · {host}:{port}");
            let mut workspace = telnet_workspace.borrow_mut();
            workspace.create_tab(title, Some(transport), (rows, columns));
            workspace.active_mut().private_session = true;
            let active = workspace.active();
            window.set_session_title(active.title.clone().into());
            window.set_session_active(true);
            window.set_ssh_reconnect_available(false);
            window.set_history_offset(0);
            window.set_search_query("".into());
            window.set_search_status(crate::translate_status("".into()));
            window.invoke_dismiss_review();
            crate::set_status(&window,
                crate::appearance::translate(
                    "Opened a private Telnet tab. Telnet is unencrypted; use SSH for sensitive data.",
                )
                .into(),
            );
            if let Err(error) = update_terminal_view(&window, &mut workspace.active_mut().terminal)
            {
                crate::set_status(&window, format!("Terminal render failed: {error}").into());
            }
            crate::set_active_session_privacy(&window, true);
            refresh_tabs(&window, &mut workspace);
            drop(workspace);
            save_recovery_snapshot();
            true
        });
    }

    #[cfg(all(
        unix,
        not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
    ))]
    {
        let mosh_workspace = Rc::clone(&workspace);
        let mosh_window = window.as_weak();
        window.on_connect_mosh(move |host, username, ssh_port, server_path, udp_port_range| {
            let Some(window) = mosh_window.upgrade() else {
                return false;
            };
            if !window.get_mosh_supported() {
                window.set_mosh_panel_status(crate::translate_status(
                    crate::appearance::translate(
                        "The Mosh provider is no longer available in PATH.",
                    )
                    .into(),
                ));
                return false;
            }
            if window.get_connecting() {
                window.set_mosh_panel_status(crate::translate_status(
                    crate::appearance::translate(
                        "Wait for the current connection attempt to finish.",
                    )
                    .into(),
                ));
                return false;
            }
            let host = host.to_string();
            let username = username.to_string();
            let ssh_port = ssh_port.to_string();
            let server_path = server_path.to_string();
            let udp_port_range = udp_port_range.to_string();
            let (rows, columns) = terminal_grid(&window);
            let transport = match crate::session::spawn_local_mosh(
                rows,
                columns,
                host.as_str(),
                username.as_str(),
                ssh_port.as_str(),
                server_path.as_str(),
                udp_port_range.as_str(),
            ) {
                Ok(transport) => transport,
                Err(error) => {
                    window.set_mosh_panel_status(crate::translate_status(
                        crate::appearance::translate(&format!(
                            "Could not start the Mosh provider: {error}"
                        ))
                        .into(),
                    ));
                    return false;
                }
            };
            let title = if username.trim().is_empty() {
                format!("Mosh · {}", host.trim())
            } else {
                format!("Mosh · {}@{}", username.trim(), host.trim())
            };
            let mut workspace = mosh_workspace.borrow_mut();
            workspace.create_tab(title, Some(transport), (rows, columns));
            workspace.active_mut().private_session = true;
            let active = workspace.active();
            window.set_session_title(active.title.clone().into());
            window.set_session_active(true);
            window.set_ssh_reconnect_available(false);
            window.set_history_offset(0);
            window.set_search_query("".into());
            window.set_search_status(crate::translate_status("".into()));
            window.invoke_dismiss_review();
            crate::set_status(&window,
                crate::appearance::translate(
                    "Opened a private Mosh tab. Authentication and host-key checks use system OpenSSH.",
                )
                .into(),
            );
            if let Err(error) = update_terminal_view(&window, &mut workspace.active_mut().terminal)
            {
                crate::set_status(&window, format!("Terminal render failed: {error}").into());
            }
            crate::set_active_session_privacy(&window, true);
            refresh_tabs(&window, &mut workspace);
            drop(workspace);
            save_recovery_snapshot();
            true
        });
    }

    #[cfg(all(
        not(target_arch = "wasm32"),
        not(target_os = "android"),
        not(target_os = "ios")
    ))]
    {
        let sftp_workspace = Rc::clone(&workspace);
        let sftp_window = window.as_weak();
        window.on_connect_sftp_console(move |host, username, port| {
            let Some(window) = sftp_window.upgrade() else {
                return false;
            };
            if !window.get_sftp_console_supported() {
                window.set_sftp_console_panel_status(crate::translate_status(
                    crate::appearance::translate(
                        "The system SFTP client is no longer available in PATH.",
                    )
                    .into(),
                ));
                return false;
            }
            if window.get_connecting() {
                window.set_sftp_console_panel_status(crate::translate_status(
                    crate::appearance::translate(
                        "Wait for the current connection attempt to finish.",
                    )
                    .into(),
                ));
                return false;
            }
            let host = host.to_string();
            let username = username.to_string();
            let port = port.to_string();
            let (rows, columns) = terminal_grid(&window);
            let transport = match crate::session::spawn_local_sftp(
                rows,
                columns,
                host.as_str(),
                username.as_str(),
                port.as_str(),
            ) {
                Ok(transport) => transport,
                Err(error) => {
                    window.set_sftp_console_panel_status(crate::translate_status(
                        crate::appearance::translate(&format!(
                            "Could not start the system SFTP client: {error}"
                        ))
                        .into(),
                    ));
                    return false;
                }
            };
            let title = if username.trim().is_empty() {
                format!("SFTP · {}", host.trim())
            } else {
                format!("SFTP · {}@{}", username.trim(), host.trim())
            };
            let mut workspace = sftp_workspace.borrow_mut();
            workspace.create_tab(title, Some(transport), (rows, columns));
            workspace.active_mut().private_session = true;
            let active = workspace.active();
            window.set_session_title(active.title.clone().into());
            window.set_session_active(true);
            window.set_ssh_reconnect_available(false);
            window.set_history_offset(0);
            window.set_search_query("".into());
            window.set_search_status(crate::translate_status("".into()));
            window.invoke_dismiss_review();
            crate::set_status(&window,
                crate::appearance::translate(
                    "Opened a private interactive SFTP tab. OpenSSH handles authentication and host-key checks.",
                )
                .into(),
            );
            if let Err(error) = update_terminal_view(&window, &mut workspace.active_mut().terminal)
            {
                crate::set_status(&window, format!("Terminal render failed: {error}").into());
            }
            crate::set_active_session_privacy(&window, true);
            refresh_tabs(&window, &mut workspace);
            drop(workspace);
            save_recovery_snapshot();
            true
        });
    }

    let connect_pending = Rc::clone(&pending);
    let connect_workspace = Rc::clone(&workspace);
    let connect_private_key = Rc::clone(&selected_private_key);
    let connect_window = window.as_weak();
    let reconnect_workspace = Rc::clone(&workspace);
    let reconnect_window = window.as_weak();
    window.on_request_ssh_reconnect(move || {
        let Some(window) = reconnect_window.upgrade() else {
            return;
        };
        let Some(details) = reconnect_workspace.borrow().active().ssh_reconnect.clone() else {
            crate::set_status(&window, "This session has no saved reconnect route.".into());
            return;
        };
        let size = terminal_grid(&window);
        reconnect_workspace.borrow_mut().create_tab(
            "New session".to_owned(),
            None,
            size,
        );
        window.set_ssh_reconnect_available(false);
        window.set_ssh_host(details.host.into());
        window.set_ssh_port(details.port.to_string().into());
        window.set_ssh_user(details.username.into());
        window.set_ssh_fingerprint(details.expected_fingerprint.into());
        window.set_gateway_url(details.gateway_url.unwrap_or_default().into());
        window.set_ssh_password("".into());
        window.set_gateway_token("".into());
        window.set_ssh_private_session(details.private_session);
        crate::set_status(&window,
            "Reconnect details loaded in a new tab. Enter credentials and confirm the pinned host; terminal input and attach commands are not replayed.".into(),
        );
        window.invoke_open_reconnect_panel(details.private_session);
        refresh_tabs(&window, &mut reconnect_workspace.borrow_mut());
    });
    let load_credential_window = window.as_weak();
    window.on_load_ssh_password(move |host, port, username| {
        let Some(window) = load_credential_window.upgrade() else {
            return;
        };
        let port = port
            .as_str()
            .trim()
            .parse::<u16>()
            .ok()
            .filter(|port| *port != 0);
        let Some(port) = port else {
            crate::set_status(
                &window,
                "Enter a valid SSH port before loading a saved password.".into(),
            );
            return;
        };
        window.set_ssh_password("".into());
        match crate::credentials::load(host.as_str(), port, username.as_str()) {
            Ok(Some(password)) => {
                window.set_ssh_password(password.as_str().into());
                window.set_remember_ssh_password(true);
                crate::set_status(
                    &window,
                    "Loaded the saved SSH password from device credential storage.".into(),
                );
            }
            Ok(None) => {
                window.set_remember_ssh_password(false);
                crate::set_status(
                    &window,
                    "No saved SSH password for this host and user.".into(),
                );
            }
            Err(error) => {
                window.set_remember_ssh_password(false);
                crate::set_status(
                    &window,
                    format!("Could not read the saved SSH password: {error}").into(),
                );
            }
        }
    });
    let forget_credential_window = window.as_weak();
    window.on_forget_ssh_password(move |host, port, username| {
        let Some(window) = forget_credential_window.upgrade() else {
            return;
        };
        let port = port
            .as_str()
            .trim()
            .parse::<u16>()
            .ok()
            .filter(|port| *port != 0);
        let Some(port) = port else {
            crate::set_status(
                &window,
                "Enter a valid SSH port before forgetting a saved password.".into(),
            );
            return;
        };
        match crate::credentials::forget(host.as_str(), port, username.as_str()) {
            Ok(()) => {
                window.set_ssh_password("".into());
                window.set_remember_ssh_password(false);
                crate::set_status(
                    &window,
                    "Forgot the saved SSH password from device credential storage.".into(),
                );
            }
            Err(error) => window.set_status(crate::translate_status(
                format!("Could not forget the saved SSH password: {error}").into(),
            )),
        }
    });
    window.on_connect_ssh(
        move |gateway_url,
              gateway_token,
              host,
              port,
              username,
              expected_fingerprint,
              password,
              use_agent,
              use_keyboard_interactive,
              use_private_key,
              private_key_passphrase,
              remember_password,
              private_session,
              startup_command| {
            let Some(window) = connect_window.upgrade() else {
                return;
            };
            if window.get_connecting() {
                return;
            }
            if [use_agent, use_keyboard_interactive, use_private_key]
                .into_iter()
                .filter(|selected| *selected)
                .count()
                > 1
            {
                crate::set_status(&window, "Choose one SSH authentication method.".into());
                return;
            }
            if use_private_key && connect_private_key.borrow().is_none() {
                crate::set_status(
                    &window,
                    "Choose an SSH private-key file before connecting.".into(),
                );
                return;
            }
            let startup_command = startup_command.to_string();
            if !startup_command.is_empty()
                && !crate::multiplexer::is_reviewed_attach_command(&startup_command)
            {
                crate::set_status(
                    &window,
                    "Review a supported multiplexer and session name.".into(),
                );
                return;
            }
            let private_session = private_session || !startup_command.is_empty();
            window.set_ssh_private_session(private_session);
            window.set_input_error("".into());
            let _ = (gateway_url, gateway_token);
            let port = match port.as_str().trim().parse::<u16>() {
                Ok(port) if port != 0 => port,
                _ => {
                    window.set_port_error(true);
                    return;
                }
            };
            let host = host.to_string();
            let username = username.to_string();
            let expected_fingerprint = expected_fingerprint.to_string();
            let label = format!("SSH · {username}@{host}:{port}");
            let reconnect_details = crate::reconnect::ReconnectDetails {
                gateway_url: None,
                host: host.clone(),
                port,
                username: username.clone(),
                expected_fingerprint: expected_fingerprint.clone(),
                private_session,
            };
            let (rows, cols) = terminal_grid(&window);
            let target = connect_workspace.borrow().active_id();
            let previous_private_session = connect_workspace
                .borrow()
                .tab(target)
                .is_some_and(|tab| tab.private_session);
            let private_key = connect_private_key.borrow_mut().take();
            window.set_ssh_private_key_selected(false);
            let private_key_passphrase = if use_private_key && !private_key_passphrase.is_empty() {
                Some(Zeroizing::new(private_key_passphrase.to_string()))
            } else {
                None
            };
            let remembered_password = (remember_password
                && !private_session
                && !password.is_empty()
                && !use_agent
                && !use_keyboard_interactive
                && !use_private_key)
                .then(|| RememberedPassword {
                    host: host.clone(),
                    port,
                    username: username.clone(),
                    password: Zeroizing::new(password.to_string()),
                });
            match spawn_ssh_session(
                host.clone(),
                port,
                username,
                expected_fingerprint.clone(),
                password.to_string(),
                match (use_agent, use_keyboard_interactive, use_private_key) {
                    (true, false, false) => AuthenticationMethod::Agent,
                    (false, true, false) => AuthenticationMethod::KeyboardInteractive,
                    (false, false, true) => AuthenticationMethod::PrivateKey,
                    (false, false, false) => AuthenticationMethod::Password,
                    _ => unreachable!("authentication methods validated above"),
                },
                private_key,
                private_key_passphrase,
                private_session,
                rows,
                cols,
            ) {
                Ok(next) => {
                    if let Some(tab) = connect_workspace.borrow_mut().tab_mut(target) {
                        tab.private_session = private_session;
                    }
                    *connect_pending.borrow_mut() = Some(PendingSession {
                        transport: next,
                        label,
                        startup_command: (!startup_command.is_empty()).then_some(startup_command),
                        known_host_pin: Some((host, port, expected_fingerprint)),
                        target,
                        remembered_password,
                        private_session,
                        previous_private_session,
                        reconnect_details: Some(reconnect_details),
                    });
                    window.set_connecting(true);
                    window.set_ssh_password("".into());
                    window.set_ssh_private_key_passphrase("".into());
                    window.set_gateway_token("".into());
                    window.set_connection_panel_visible(false);
                    crate::set_status(&window, "SSH · Verifying host and opening shell…".into());
                }
                Err(error) => {
                    window.set_ssh_password("".into());
                    window.set_ssh_private_key_passphrase("".into());
                    window.set_gateway_token("".into());
                    crate::set_status(
                        &window,
                        format!("Could not start SSH session: {error}").into(),
                    );
                }
            }
        },
    );

    let auth_pending = Rc::clone(&pending);
    let auth_window = window.as_weak();
    window.on_submit_ssh_authentication(move |response| {
        let Some(window) = auth_window.upgrade() else {
            return;
        };
        let submitted = auth_pending.borrow_mut().as_mut().map(|pending| {
            pending
                .transport
                .respond_to_authentication(response.to_string())
        });
        match submitted {
            Some(Ok(())) => {
                window.set_authentication_response("".into());
                window.set_authentication_prompt_visible(false);
                crate::set_status(&window, "Waiting for the SSH server…".into());
            }
            Some(Err(error)) => crate::set_status(&window, error.to_string().into()),
            None => crate::set_status(&window, "No SSH authentication challenge is active.".into()),
        }
    });
    let cancel_auth_window = window.as_weak();
    window.on_cancel_ssh_authentication(move || {
        if let Some(window) = cancel_auth_window.upgrade() {
            window.set_authentication_prompt_visible(false);
            window.set_authentication_response("".into());
            window.invoke_disconnect_session();
        }
    });

    let disconnect_pending = Rc::clone(&pending);
    let disconnect_workspace = Rc::clone(&workspace);
    let disconnect_window = window.as_weak();
    window.on_disconnect_session(move || {
        if let Some(mut candidate) = disconnect_pending.borrow_mut().take() {
            candidate.transport.close();
            if let Some(tab) = disconnect_workspace.borrow_mut().tab_mut(candidate.target) {
                tab.private_session = candidate.previous_private_session;
            }
            if let Some(window) = disconnect_window.upgrade() {
                window.set_connecting(false);
                window.set_input_error("Connection cancelled".into());
                refresh_tabs(&window, &mut disconnect_workspace.borrow_mut());
            }
            return;
        }
        let Some(window) = disconnect_window.upgrade() else {
            return;
        };
        let size = terminal_grid(&window);
        let theme = window.get_theme_name();
        disconnect_workspace.borrow_mut().active_mut().reset(
            "New session".to_owned(),
            None,
            size,
            theme.as_str(),
        );
        window.set_session_active(false);
        window.set_session_title("New session".into());
        window.set_input_error("".into());
        window.set_terminal_rows(Default::default());
        window.set_terminal_accessible_text("".into());
        window.set_history_offset(0);
        crate::set_status(&window, "Session disconnected".into());
        refresh_tabs(&window, &mut disconnect_workspace.borrow_mut());
    });

    let privacy_workspace = Rc::clone(&workspace);
    let privacy_window = window.as_weak();
    window.on_set_active_session_private(move |private| {
        let Some(window) = privacy_window.upgrade() else {
            return;
        };
        let mut workspace = privacy_workspace.borrow_mut();
        if let Err(error) = workspace.set_active_private_session(private) {
            crate::set_status(&window, format!("Could not change session privacy: {error}").into());
            return;
        }
        crate::set_active_session_privacy(&window, private);
        if private {
            crate::set_status(&window,
                "Private session enabled. New recovery details will not be saved; existing saved SSH details are unchanged.".into(),
            );
        } else {
            crate::set_status(&window, "Private session disabled.".into());
        }
        refresh_tabs(&window, &mut workspace);
        save_recovery_snapshot();
    });

    let callback_search_request = Rc::clone(&search_request);
    window.on_search_terminal(move |query, backwards| {
        *callback_search_request.borrow_mut() = Some((query.to_string(), backwards));
    });

    let quick_select_workspace = Rc::clone(&workspace);
    let quick_select_window = window.as_weak();
    window.on_open_quick_select(move |include_words| {
        let Some(window) = quick_select_window.upgrade() else {
            return;
        };
        let mut workspace = quick_select_workspace.borrow_mut();
        let session_id = workspace.active_id();
        let active = workspace.active_mut();
        let remote_file_supported = active.connected()
            && active
                .transport
                .as_ref()
                .is_some_and(|transport| transport.supports_remote_files());
        window.set_quick_select_remote_file_supported(remote_file_supported);
        #[cfg(not(any(target_os = "android", target_os = "ios")))]
        window.set_quick_select_file_editor_supported(
            active.is_local_shell() && !active.private_session,
        );
        let terminal = &mut active.terminal;
        if terminal.render().is_err() {
            crate::set_status(
                &window,
                "Could not read the visible terminal output.".into(),
            );
            return;
        }
        let patterns = window.get_quick_select_patterns();
        let hints = terminal.quick_select_hints(include_words, patterns.as_str());
        if hints.is_empty() {
            crate::set_status(&window, "No Quick Select targets are visible.".into());
            return;
        }
        let revision = hints[0].revision.to_string();
        let alphabet = window.get_quick_select_hint_alphabet();
        let hint_offset = window.get_quick_select_hint_offset();
        window.set_quick_select_targets(
            Rc::new(slint::VecModel::from(crate::quick_select_target_model(
                session_id,
                hints,
                alphabet.as_str(),
                hint_offset,
            )))
            .into(),
        );
        window.set_quick_select_selected_target_indices(
            Rc::new(slint::VecModel::from(Vec::<i32>::new())).into(),
        );
        window.set_quick_select_current_index(0);
        window.set_quick_select_action_index(0);
        window.set_quick_select_include_words(include_words);
        window.set_quick_select_session_id(session_id);
        window.set_quick_select_session_revision(revision.into());
        window.set_quick_select_query("".into());
        window.set_quick_select_visible(true);
    });

    let quick_select_current_workspace = Rc::clone(&workspace);
    window.on_quick_select_target_current(move |session_id, revision| {
        let Some(revision) = revision.as_str().parse::<u64>().ok() else {
            return false;
        };
        let workspace = quick_select_current_workspace.borrow();
        let active = workspace.active();
        active.id == session_id && active.terminal.quick_select_revision_is_current(revision)
    });

    let quick_select_url_action_workspace = Rc::clone(&workspace);
    let quick_select_url_action_window = window.as_weak();
    window.on_resolve_quick_select_url_action(
        move |session_id, revision, target_index, action_index, include_words| {
            let Some(revision) = revision.as_str().parse::<u64>().ok() else {
                return "".into();
            };
            let (Ok(target_index), Ok(action_index)) =
                (usize::try_from(target_index), usize::try_from(action_index))
            else {
                return "".into();
            };
            let Some(window) = quick_select_url_action_window.upgrade() else {
                return "".into();
            };
            let patterns = window.get_quick_select_patterns();
            let actions = window.get_quick_select_actions();
            let workspace = quick_select_url_action_workspace.borrow();
            let active = workspace.active();
            if active.id != session_id
                || !active.terminal.quick_select_revision_is_current(revision)
            {
                return "".into();
            }
            let hints = active
                .terminal
                .quick_select_hints(include_words, patterns.as_str());
            let Some(hint) = hints.get(target_index) else {
                return "".into();
            };
            crate::quick_select::resolve_url_action(
                actions.as_str(),
                action_index,
                &hint.text,
                &hint.captures,
            )
            .map(|(_, url)| url)
            .unwrap_or_default()
            .into()
        },
    );

    let quick_select_batch_workspace = Rc::clone(&workspace);
    let quick_select_batch_window = window.as_weak();
    window.on_quick_select_batch(
        move |session_id,
              revision,
              indices,
              joiner,
              selected_index,
              trailing_space,
              include_words| {
            let Some(window) = quick_select_batch_window.upgrade() else {
                return "".into();
            };
            let patterns = window.get_quick_select_patterns();
            let workspace = quick_select_batch_workspace.borrow();
            let active = workspace.active();
            if active.id != session_id {
                return "".into();
            }
            let indices = (0..indices.row_count())
                .filter_map(|index| indices.row_data(index))
                .collect::<Vec<_>>();
            crate::quick_select_batch_text(
                &active.terminal,
                revision.as_str(),
                &indices,
                joiner.as_str(),
                selected_index,
                trailing_space.as_str(),
                include_words,
                patterns.as_str(),
            )
            .unwrap_or_default()
            .into()
        },
    );

    let remote_file_workspace = Rc::clone(&workspace);
    let remote_file_window = window.as_weak();
    window.on_open_quick_select_remote_file(move |session_id, revision, kind, text| {
        let Some(window) = remote_file_window.upgrade() else {
            return false;
        };
        let Some(revision) = revision.as_str().parse::<u64>().ok() else {
            crate::set_status(
                &window,
                "Quick Select target is stale. Open Quick Select again.".into(),
            );
            return false;
        };
        if window.get_remote_files_operation_pending() {
            crate::set_status(
                &window,
                "Wait for the current remote file operation to finish.".into(),
            );
            return false;
        }
        let mut workspace = remote_file_workspace.borrow_mut();
        let active = workspace.active_mut();
        if active.id != session_id || !active.terminal.quick_select_revision_is_current(revision) {
            crate::set_status(
                &window,
                "Terminal output changed. Open Quick Select again.".into(),
            );
            return false;
        }
        let target = match crate::quick_select::remote_file_target(
            text.as_str(),
            kind.as_str(),
            active.terminal.reported_working_directory().as_deref(),
            active
                .ssh_reconnect
                .as_ref()
                .map(|details| details.host.as_str()),
        ) {
            Ok(path) => path,
            Err(error) => {
                crate::set_status(&window, error.into());
                return false;
            }
        };
        let path = target.path;
        let Some(transport) = active.transport.as_mut() else {
            crate::set_status(
                &window,
                "Connect to SSH before previewing a remote file.".into(),
            );
            return false;
        };
        if !transport.supports_remote_files() {
            crate::set_status(
                &window,
                "Remote file preview is unavailable for this session.".into(),
            );
            return false;
        }
        active.remote_preview_line = target.line;
        active.remote_preview_column = target.column;
        active.remote_preview_identity = active
            .ssh_reconnect
            .as_ref()
            .map(crate::reconnect::ReconnectDetails::remote_preview_identity)
            .unwrap_or_default();
        match transport.preview_remote_text(path.clone()) {
            Ok(()) => {
                window.set_remote_files_supported(true);
                window.set_remote_files_path(crate::remote_files::parent_directory(&path).into());
                window.set_remote_files_text_preview_path(path.into());
                window.set_remote_files_text_preview_identity(
                    active.remote_preview_identity.clone().into(),
                );
                window.set_remote_files_text_preview_content("".into());
                window.set_remote_files_text_preview_original("".into());
                window.set_remote_files_text_preview_line(target.line as i32);
                window.set_remote_files_text_preview_column(target.column as i32);
                window.set_remote_files_text_preview_byte_offset(-1);
                window.set_remote_files_text_preview_visible(false);
                window.set_remote_files_operation_pending(true);
                window.set_remote_files_status(crate::translate_status(
                    "Loading remote text preview…".into(),
                ));
                true
            }
            Err(error) => {
                crate::set_status(
                    &window,
                    format!("Could not preview remote file: {error}").into(),
                );
                false
            }
        }
    });

    #[cfg(not(any(target_os = "android", target_os = "ios")))]
    {
        window.set_quick_select_file_editor_supported(true);

        let review_workspace = Rc::clone(&workspace);
        let review_window = window.as_weak();
        window.on_review_quick_select_file(move |session_id, revision, text| {
            let Some(window) = review_window.upgrade() else {
                return false;
            };
            let Some(revision) = revision.as_str().parse::<u64>().ok() else {
                crate::set_status(
                    &window,
                    "Quick Select target is stale. Open Quick Select again.".into(),
                );
                return false;
            };
            let working_directory = {
                let workspace = review_workspace.borrow();
                let active = workspace.active();
                if active.id != session_id
                    || !active.terminal.quick_select_revision_is_current(revision)
                {
                    crate::set_status(
                        &window,
                        "Terminal output changed. Open Quick Select again.".into(),
                    );
                    return false;
                }
                if !active.is_local_shell() {
                    window.set_status(crate::translate_status(
                        "Opening local files is unavailable for SSH sessions.".into(),
                    ));
                    return false;
                }
                if active.private_session {
                    crate::set_status(
                        &window,
                        "Opening a file from a private terminal is disabled.".into(),
                    );
                    return false;
                }
                active.local_working_directory()
            };
            match crate::quick_select_file::review(text.as_str(), working_directory.as_deref()) {
                Ok(review) => {
                    window.set_quick_select_file_review_path(
                        review.path.to_string_lossy().to_string().into(),
                    );
                    window
                        .set_quick_select_file_review_line(review.line.min(i32::MAX as u32) as i32);
                    window.set_quick_select_file_review_column(
                        review.column.min(i32::MAX as u32) as i32
                    );
                    window.set_quick_select_file_review_editor_labels(
                        Rc::new(slint::VecModel::from(
                            review
                                .editors
                                .iter()
                                .map(|editor| slint::SharedString::from(editor.label))
                                .collect::<Vec<_>>(),
                        ))
                        .into(),
                    );
                    window.set_quick_select_file_review_editor_ids(
                        Rc::new(slint::VecModel::from(
                            review
                                .editors
                                .iter()
                                .map(|editor| slint::SharedString::from(editor.id))
                                .collect::<Vec<_>>(),
                        ))
                        .into(),
                    );
                    window.set_quick_select_file_review_editor_index(0);
                    true
                }
                Err(error) => {
                    crate::set_status(&window, error.into());
                    false
                }
            }
        });

        let open_workspace = Rc::clone(&workspace);
        let open_window = window.as_weak();
        window.on_open_quick_select_file(
            move |session_id, revision, text, expected_path, editor_id| {
                let Some(window) = open_window.upgrade() else {
                    return false;
                };
                let Some(revision) = revision.as_str().parse::<u64>().ok() else {
                    crate::set_status(
                        &window,
                        "Quick Select target is stale. Open Quick Select again.".into(),
                    );
                    return false;
                };
                let working_directory = {
                    let workspace = open_workspace.borrow();
                    let active = workspace.active();
                    if active.id != session_id
                        || !active.terminal.quick_select_revision_is_current(revision)
                    {
                        window.set_status(crate::translate_status(
                            "Terminal output changed. Review the target again.".into(),
                        ));
                        return false;
                    }
                    if !active.is_local_shell() {
                        crate::set_status(
                            &window,
                            "Opening local files is unavailable for SSH sessions.".into(),
                        );
                        return false;
                    }
                    if active.private_session {
                        crate::set_status(
                            &window,
                            "Opening a file from a private terminal is disabled.".into(),
                        );
                        return false;
                    }
                    active.local_working_directory()
                };
                match crate::quick_select_file::open(
                    text.as_str(),
                    working_directory.as_deref(),
                    std::path::Path::new(expected_path.as_str()),
                    editor_id.as_str(),
                ) {
                    Ok(()) => true,
                    Err(error) => {
                        crate::set_status(&window, error.into());
                        false
                    }
                }
            },
        );
    }

    let weak_window = window.as_weak();
    let timer_workspace = Rc::clone(&workspace);
    #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
    let timer_runbook_execution = Rc::clone(&runbook_execution);
    let timer_pending = Rc::clone(&pending);
    let timer_search_request = Rc::clone(&search_request);
    let timer_private_key = Rc::clone(&selected_private_key);
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let timer_image_send = Rc::clone(&send);
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let timer_mobile_remote_picker = Rc::clone(&pending_mobile_remote_picker);
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let timer_mobile_remote_export = Rc::clone(&pending_mobile_remote_export);
    #[cfg(any(target_os = "android", target_os = "ios"))]
    let timer_mobile_remote_export_result = Rc::clone(&timer_mobile_remote_export);
    let mut previous_active_id = workspace.borrow().active_id();
    let mut previous_panel_visible = false;
    let mut previous_recovery_save = Instant::now();
    let mut previous_helper_check = None::<Instant>;
    let timer = slint::Timer::default();
    timer.start(
        slint::TimerMode::Repeated,
        Duration::from_millis(24),
        move || {
            let Some(window) = weak_window.upgrade() else {
                return;
            };
            #[cfg(all(
                not(target_os = "android"),
                not(target_os = "ios")
            ))]
            poll_native_runbook_execution(&window, &timer_runbook_execution, &timer_workspace);
            let mut changed = false;
            let mut tabs_changed = false;
            let mut pane_views_changed = false;
            let sample_helpers = previous_helper_check.is_none_or(|t| t.elapsed() >= Duration::from_millis(250));
            if sample_helpers {
                previous_helper_check = Some(Instant::now());
            }
            while let Ok(result) = private_key_receiver.try_recv() {
                match result {
                    Ok(mut bytes) => {
                        match private_key_import::parse_key_file(std::mem::take(&mut *bytes)) {
                            Ok(key) => {
                                *timer_private_key.borrow_mut() = Some(key);
                                window.set_ssh_private_key_selected(true);
                                window.set_use_ssh_private_key(true);
                                crate::set_status(&window,
                                    "SSH private key loaded for the next connection attempt."
                                        .into(),
                                );
                            }
                            Err(error) => {
                                timer_private_key.borrow_mut().take();
                                window.set_ssh_private_key_selected(false);
                                crate::set_status(&window, error.into());
                            }
                        }
                    }
                    Err(error) => crate::set_status(&window, error.into()),
                }
            }

            #[cfg(any(target_os = "android", target_os = "ios"))]
            {
                let export_result = {
                    let mut export = timer_mobile_remote_export_result.borrow_mut();
                    let result = export.as_ref().and_then(|pending| match pending.receiver.try_recv() {
                        Ok(result) => Some(result),
                        Err(std::sync::mpsc::TryRecvError::Disconnected) => Some(Err(
                            "The native file exporter closed before reporting its result.".to_owned(),
                        )),
                        Err(std::sync::mpsc::TryRecvError::Empty) => None,
                    });
                    result.map(|result| {
                        (export.take().expect("pending export was present"), result)
                    })
                };
                if let Some((pending_export, result)) = export_result {
                    let mut queue_status = None;
                    if let Some(transfer_id) = pending_export.transfer_id.as_deref() {
                        let mut workspace = timer_workspace.borrow_mut();
                        let active_id = workspace.active_id();
                        if let Some(tab) = workspace
                            .tabs_mut()
                            .iter_mut()
                            .find(|tab| tab.id == pending_export.tab_id)
                        {
                            if let Some(transport) = tab.transport.as_mut() {
                                let queue_result = match &result {
                                    Ok(()) => Ok(()),
                                    Err(error) => Err(anyhow::anyhow!(error.clone())),
                                };
                                match transport.finish_queued_download_export(
                                    transfer_id,
                                    queue_result,
                                ) {
                                    Ok(()) => {
                                        queue_status = Some(if result.is_ok() {
                                            "The completed download was exported and removed from the queue.".to_owned()
                                        } else {
                                            format!(
                                                "The download remains saved in the queue for another export attempt: {}",
                                                result.as_ref().err().expect("failed export has an error")
                                            )
                                        });
                                    }
                                    Err(error) => queue_status = Some(format!(
                                        "Could not update the saved download after export: {error}"
                                    )),
                                }
                                if tab.id == active_id {
                                    refresh_transfer_queue_for_transport(&window, transport.as_ref());
                                    window.set_remote_files_operation_pending(
                                        transport
                                            .transfer_queue_entries()
                                            .iter()
                                            .any(|entry| entry.state == "transferring"),
                                    );
                                }
                            }
                        }
                    } else {
                        crate::remote_file_picker::cleanup_download(&pending_export.path);
                        queue_status = Some(match result {
                            Ok(()) => "The downloaded file was exported successfully.".to_owned(),
                            Err(error) => format!("The download finished, but export failed: {error}"),
                        });
                        window.set_remote_files_operation_pending(false);
                    }
                    if let Some(status) = queue_status {
                        window.set_remote_files_status(crate::translate_status(status.into()));
                    }
                }

                let mobile_picker_result = {
                    let mut picker = timer_mobile_remote_picker.borrow_mut();
                    let result = picker.as_ref().and_then(|pending| {
                        match pending.receiver.try_recv() {
                            Ok(result) => Some(result),
                            Err(std::sync::mpsc::TryRecvError::Disconnected) => Some(Err(
                                "The native file picker closed before returning a file.".to_owned(),
                            )),
                            Err(std::sync::mpsc::TryRecvError::Empty) => None,
                        }
                    });
                    result.and_then(|result| picker.take().map(|pending| (pending.purpose, result)))
                };
                if let Some((purpose, result)) = mobile_picker_result {
                    match (purpose, result) {
                        (MobileRemotePickerPurpose::KittyImage { tab_id }, Ok(local_path)) => {
                            let image = crate::kitty_transmit::read_selected_file(&local_path);
                            crate::remote_file_picker::cleanup_upload(&local_path);
                            match image {
                                Ok(bytes) => send_kitty_image_to_tab(
                                    &window,
                                    &timer_workspace,
                                    timer_image_send.as_ref(),
                                    tab_id,
                                    &bytes,
                                ),
                                Err(error) => {
                                    crate::set_status(&window, crate::appearance::translate(&error).into())
                                }
                            }
                        }
                        (MobileRemotePickerPurpose::Upload { parent }, Ok(local_path)) => {
                            let name = local_path
                                .file_name()
                                .and_then(|name| name.to_str())
                                .unwrap_or_default()
                                .to_owned();
                            let name_validation =
                                crate::remote_files::validate_new_directory_name(&name);
                            let entry = crate::remote_files::entry_from_wire(
                                &parent,
                                &name,
                                false,
                                None,
                            );
                            if name_validation.is_err() || entry.is_none() {
                                crate::remote_file_picker::cleanup_upload(&local_path);
                                window.set_remote_files_operation_pending(false);
                                window.set_remote_files_status(crate::translate_status(
                                    "The selected file name or remote path is invalid or too long."
                                        .into(),
                                ));
                            } else if let Some(entry) = entry {
                                *pending_remote_transfer.borrow_mut() =
                                    Some(PendingRemoteFileTransfer::Upload {
                                        parent,
                                        name,
                                        local_path: local_path.clone(),
                                        overwrite: true,
                                        cleanup_local: true,
                                    });
                                window.set_remote_files_transfer_kind("upload".into());
                                window.set_remote_files_transfer_remote_path(entry.path.into());
                                window.set_remote_files_transfer_local_path(
                                    "Selected through the device file picker".into(),
                                );
                                window.set_remote_files_transfer_overwrite(true);
                                window.set_remote_files_transfer_review_visible(true);
                            }
                        }
                        (
                            MobileRemotePickerPurpose::Download { remote_path, name },
                            Ok(local_path),
                        ) => {
                            *pending_remote_transfer.borrow_mut() =
                                Some(PendingRemoteFileTransfer::Download {
                                    remote_path: remote_path.clone(),
                                    local_path,
                                    overwrite: cfg!(target_os = "android"),
                                    platform_export: true,
                                });
                            window.set_remote_files_transfer_kind("download".into());
                            window.set_remote_files_transfer_remote_path(remote_path.into());
                            window.set_remote_files_transfer_local_path(
                                if cfg!(target_os = "android") {
                                    "Selected through the Android document provider".into()
                                } else {
                                    "Choose an export location after download".into()
                                },
                            );
                            window.set_remote_files_transfer_overwrite(false);
                            window.set_remote_files_transfer_review_visible(true);
                            window.set_remote_files_status(crate::translate_status(
                                format!("Review the download of {name}.").into(),
                            ));
                        }
                        (MobileRemotePickerPurpose::KittyImage { .. }, Err(error)) => {
                            crate::set_status(&window, crate::appearance::translate(&error).into());
                        }
                        (purpose, Err(error)) => {
                            if matches!(purpose, MobileRemotePickerPurpose::Download { .. }) {
                                crate::remote_file_picker::cancel_download(None);
                            }
                            window.set_remote_files_operation_pending(false);
                            window.set_remote_files_status(crate::translate_status(error.into()));
                        }
                    }
                }
            }

            let (rows, cols) = terminal_grid(&window);
            let panel_visible = window.get_connection_panel_visible();
            changed |= previous_panel_visible && !panel_visible && !window.get_connecting();
            previous_panel_visible = panel_visible;

            let candidate_state = timer_pending
                .borrow()
                .as_ref()
                .map(|pending| pending.transport.state());
            if let Some(state) = candidate_state
                && state != TransportState::Connecting
                && !matches!(state, TransportState::AwaitingAuthentication(_))
                && let Some(PendingSession {
                    mut transport,
                    label,
                    startup_command,
                    known_host_pin,
                    target,
                    remembered_password,
                    private_session,
                    previous_private_session,
                    reconnect_details,
                }) = timer_pending.borrow_mut().take()
            {
                window.set_connecting(false);
                match state {
                    TransportState::Running => {
                        window.set_authentication_prompt_visible(false);
                        window.set_authentication_response("".into());
                        let startup_error = startup_command.and_then(|command| {
                            let mut bytes = command.into_bytes();
                            bytes.push(b'\r');
                            transport.write_input(&bytes).err()
                        });
                        if let Some(error) = startup_error {
                            crate::set_status(&window,
                                format!("Connected, but the reviewed multiplexer command was not sent: {error}").into(),
                            );
                        } else if known_host_pin.is_some() {
                            crate::set_status(&window, if private_session {
                                "Private SSH session established. Session details will not be saved.".into()
                            } else {
                                "SSH connection established.".into()
                            });
                        }
                        if !private_session
                            && let Some((host, port, fingerprint)) = known_host_pin
                        {
                            let _ = host_keys::remember(&host, port, &fingerprint);
                        }
                        if let Some(remembered) = remembered_password
                            && let Err(error) = crate::credentials::save(
                                &remembered.host,
                                remembered.port,
                                &remembered.username,
                                &remembered.password,
                            )
                        {
                            crate::set_status(&window,
                                format!(
                                    "SSH connected, but the password could not be saved: {error}"
                                )
                                .into(),
                            );
                        }
                        let theme = window.get_theme_name();
                        if let Some(tab) = timer_workspace.borrow_mut().tab_mut(target) {
                            tab.reset(label, Some(transport), (rows, cols), theme.as_str());
                            tab.private_session = private_session;
                            tab.ssh_reconnect = reconnect_details;
                            tabs_changed = true;
                            if target == previous_active_id {
                                changed = true;
                            }
                        }
                    }
                    TransportState::Failed(error) => {
                        transport.close();
                        if let Some(tab) = timer_workspace.borrow_mut().tab_mut(target) {
                            tab.private_session = previous_private_session;
                        }
                        window.set_authentication_prompt_visible(false);
                        window.set_authentication_response("".into());
                        window.set_input_error(error.into());
                    }
                    _ => {
                        transport.close();
                        if let Some(tab) = timer_workspace.borrow_mut().tab_mut(target) {
                            tab.private_session = previous_private_session;
                        }
                        window.set_input_error("New session closed during startup".into());
                    }
                }
            }

            let active_id = timer_workspace.borrow().active_id();
            if active_id != previous_active_id {
                previous_active_id = active_id;
                let workspace = timer_workspace.borrow();
                let active = workspace.active();
                window.set_session_title(active.title.clone().into());
                window.set_session_active(active.connected());
                window.set_history_offset(
                    active.terminal.history_state().0.min(i32::MAX as usize) as i32
                );
                window.set_search_query(active.search_query.clone().into());
                window.set_search_status(crate::translate_status("".into()));
                window.invoke_dismiss_review();
                changed = true;
                tabs_changed = true;
            }

            let mut active_state = None;
            {
                let mut workspace = timer_workspace.borrow_mut();
                let active_id = workspace.active_id();
                let placements = workspace.pane_placements();
                let active_size = placements
                    .iter()
                    .find(|(id, _)| *id == active_id)
                    .map(|(_, rect)| crate::pane_terminal_grid(&window, *rect))
                    .unwrap_or((rows, cols));
                let active = workspace.active_mut();
                if active.previous_size != active_size {
                    let resized = active.transport.as_mut().is_none_or(|transport| {
                        transport.resize(active_size.0, active_size.1).is_ok()
                    });
                    if resized {
                        if let Err(error) =
                            active.terminal.resize(active_size.0, active_size.1, 0, 0)
                        {
                            crate::set_status(&window, format!("Terminal resize failed: {error}").into());
                        }
                        active.previous_size = active_size;
                        changed = true;
                        pane_views_changed = true;
                    }
                }

                for tab in workspace.tabs_mut() {
                    if let Some((_, rect)) = placements.iter().find(|(id, _)| *id == tab.id) {
                        let size = crate::pane_terminal_grid(&window, *rect);
                        if tab.previous_size != size {
                            let resized = tab
                                .transport
                                .as_mut()
                                .is_none_or(|transport| transport.resize(size.0, size.1).is_ok());
                            if resized {
                                if let Err(error) = tab.terminal.resize(size.0, size.1, 0, 0) {
                                    crate::set_status(&window,
                                        format!("Terminal pane resize failed: {error}").into(),
                                    );
                                }
                                tab.previous_size = size;
                                pane_views_changed = true;
                            }
                        }
                    }
                    let previous_state = tab.previous_state.clone();
                    let mut state = None;
                    if let Some(transport) = tab.transport.as_mut() {
                        for progress in transport.drain_remote_transfer_progress() {
                            if tab.id == active_id && window.get_remote_files_visible() {
                                window.set_remote_files_status(crate::translate_status(
                                    native_transfer_progress_status(progress).into(),
                                ));
                            }
                        }
                        for update in transport.drain_remote_directory_updates() {
                            match update {
                                Ok(listing) => {
                                    let transfer_completion = listing.transfer_completion.clone();
                                    let queued_transfer_running = transfer_completion
                                        .as_ref()
                                        .is_some_and(|completion| {
                                            transport.transfer_queue_entries().iter().any(|entry| {
                                                entry.state == "transferring"
                                                    && entry.id != completion.id
                                            })
                                        });
                                    if let Some(completion) = &transfer_completion {
                                        if tab.id == active_id {
                                            refresh_transfer_queue_for_transport(
                                                &window,
                                                transport.as_ref(),
                                            );
                                        }
                                        if !completion.succeeded {
                                            if tab.id == active_id
                                                && window.get_remote_files_visible()
                                            {
                                                window.set_remote_files_operation_pending(false);
                                                window.set_remote_files_transfer_kind("".into());
                                                window.set_remote_files_status(crate::translate_status(
                                                    format!(
                                                        "Transfer paused: {}",
                                                        completion.error.as_deref().unwrap_or("unknown error")
                                                    )
                                                    .into(),
                                                ));
                                            }
                                            continue;
                                        }
                                    }
                                    let count = listing.entries.len();
                                    let notice = listing.notice;
                                    let completed_text_preview = listing.completed_text_preview;
                                    #[cfg(any(target_os = "android", target_os = "ios"))]
                                    let queued_transfer_state = transfer_completion
                                        .as_ref()
                                        .filter(|completion| completion.succeeded)
                                        .and_then(|completion| {
                                            transport
                                                .transfer_queue_entries()
                                                .iter()
                                                .find(|entry| entry.id == completion.id)
                                                .map(|entry| entry.state.clone())
                                        });
                                    #[cfg(any(target_os = "android", target_os = "ios"))]
                                    let queued_export_id = queued_transfer_state
                                        .as_deref()
                                        .filter(|state| *state == "export_pending")
                                        .and_then(|_| {
                                            transfer_completion
                                                .as_ref()
                                                .map(|completion| completion.id.clone())
                                        });
                                    #[cfg(any(target_os = "android", target_os = "ios"))]
                                    let platform_export_status = if let Some(path) =
                                        listing.completed_download.as_ref()
                                    {
                                        if queued_transfer_state
                                            .as_deref()
                                            .is_some_and(|state| state != "export_pending")
                                        {
                                            Some("The download completed, but its queue state could not be saved. The private stage remains available for recovery.".to_owned())
                                        } else {
                                            match crate::remote_file_picker::finish_download(path) {
                                                Ok(receiver) => {
                                                    timer_mobile_remote_export_result
                                                        .borrow_mut()
                                                        .replace(PendingMobileRemoteExport {
                                                            receiver,
                                                            tab_id: tab.id,
                                                            transfer_id: queued_export_id.clone(),
                                                            path: path.clone(),
                                                        });
                                                    if tab.id == active_id {
                                                        window.set_remote_files_operation_pending(true);
                                                    }
                                                    Some(if cfg!(target_os = "android") {
                                                        "Choose a destination for the downloaded file.".to_owned()
                                                    } else {
                                                        "Choose an export location for the downloaded file.".to_owned()
                                                    })
                                                }
                                                Err(error) => {
                                                    if let Some(id) = queued_export_id.as_deref() {
                                                        let _ = transport.finish_queued_download_export(
                                                            id,
                                                            Err(anyhow::anyhow!(error.clone())),
                                                        );
                                                    } else {
                                                        crate::remote_file_picker::cleanup_download(path);
                                                    }
                                                    Some(format!("The download finished, but export could not start: {error}"))
                                                }
                                            }
                                        }
                                    } else {
                                        None
                                    };
                                    #[cfg(not(any(target_os = "android", target_os = "ios")))]
                                    let platform_export_status: Option<String> = None;
                                    #[cfg(any(target_os = "android", target_os = "ios"))]
                                    let mobile_export_pending =
                                        timer_mobile_remote_export_result.borrow().is_some();
                                    #[cfg(not(any(target_os = "android", target_os = "ios")))]
                                    let mobile_export_pending = false;
                                    let remote_operation_pending =
                                        queued_transfer_running || mobile_export_pending;
                                    #[cfg(any(target_os = "android", target_os = "ios"))]
                                    if tab.id == active_id && platform_export_status.is_some() {
                                        window.set_remote_files_operation_pending(
                                            remote_operation_pending,
                                        );
                                        window.set_remote_files_transfer_kind("".into());
                                    }
                                    if tab.id == active_id && window.get_remote_files_visible() {
                                        window.set_remote_files_path(listing.path.into());
                                        window.set_remote_files_entries(
                                            Rc::new(slint::VecModel::from(listing.entries)).into(),
                                        );
                                        window.set_remote_files_operation_pending(
                                            remote_operation_pending,
                                        );
                                        if !remote_operation_pending {
                                            window.set_remote_files_transfer_kind("".into());
                                        }
                                        window.set_remote_files_status(crate::translate_status(
                                            if queued_transfer_running {
                                                "Transfer finished. The next queued item has started.".to_owned()
                                            } else if completed_text_preview.is_some() {
                                                if completed_text_preview
                                                    .as_ref()
                                                    .is_some_and(|preview| preview.saved)
                                                {
                                                    "Remote text file saved.".to_owned()
                                                } else {
                                                    "Remote text preview loaded.".to_owned()
                                                }
                                            } else if let Some(status) = platform_export_status {
                                                status
                                            } else if let Some(notice) = notice {
                                                if listing.truncated {
                                                    format!("{notice} Showing the first {count} entries. Narrow the directory for more results.")
                                                } else {
                                                    format!("{notice} {count} remote entries.")
                                                }
                                            } else if listing.truncated {
                                                format!("Showing the first {count} entries. Narrow the directory for more results.")
                                            } else {
                                                format!("{count} remote entries.")
                                            }
                                            .into(),
                                        ));
                                        if let Some(preview) = completed_text_preview {
                                            let line = tab.remote_preview_line;
                                            let column = tab.remote_preview_column;
                                            window.set_remote_files_text_preview_line(line as i32);
                                            window.set_remote_files_text_preview_column(column as i32);
                                            window.set_remote_files_text_preview_byte_offset(
                                                crate::remote_files::text_preview_byte_offset(
                                                    &preview.text,
                                                    line,
                                                    column,
                                                )
                                                .unwrap_or(-1),
                                            );
                                            window.set_remote_files_text_preview_path(
                                                preview.path.into(),
                                            );
                                            window.set_remote_files_text_preview_content(
                                                preview.text.clone().into(),
                                            );
                                            window.set_remote_files_text_preview_original(
                                                preview.text.into(),
                                            );
                                            window.set_remote_files_text_preview_visible(true);
                                            window.set_remote_files_text_discard_review_visible(false);
                                        }
                                    } else if let Some(status) = platform_export_status {
                                        window.set_remote_files_status(crate::translate_status(status.into()));
                                    }
                                }
                                Err(error) => {
                                    #[cfg(any(target_os = "android", target_os = "ios"))]
                                    if window.get_remote_files_transfer_kind() == "download" {
                                        crate::remote_file_picker::cancel_download(None);
                                        window.set_remote_files_transfer_kind("".into());
                                    }
                                    if tab.id == active_id && window.get_remote_files_visible() {
                                        window.set_remote_files_operation_pending(false);
                                        window.set_remote_files_entries(
                                            Rc::new(slint::VecModel::from(
                                                Vec::<crate::RemoteFileEntry>::new(),
                                            )).into(),
                                        );
                                        window.set_remote_files_status(crate::translate_status(error.into()));
                                    }
                                }
                            }
                        }
                        let output = transport.drain_output(256 * 1024);
                        if sample_helpers && transport.is_local_shell() {
                            let revision = tab.terminal.context.revision;
                            tab.terminal.context.observe_helper(transport.foreground_helper());
                            tabs_changed |= revision != tab.terminal.context.revision;
                        }
                        for chunk in output {
                            let old_revision = tab.terminal.context.revision;
                            for event in tab.terminal.process(&chunk) {
                                match event {
                                    ghostty_vt::Event::PtyWrite(bytes) => {
                                        if let Err(error) = transport.write_input(&bytes)
                                            && tab.id == active_id
                                        {
                                            window.set_input_error(
                                                format!("Terminal response failed: {error}").into(),
                                            );
                                        }
                                    }
                                    ghostty_vt::Event::TitleChanged(title) => {
                                        let title = title
                                            .chars()
                                            .filter(|ch| !ch.is_control())
                                            .take(256)
                                            .collect::<String>();
                                        if !title.is_empty() && title != tab.title {
                                            tab.title = title;
                                            tabs_changed = true;
                                        }
                                    }
                                    _ => {}
                                }
                            }
                            if tab.terminal.context.revision != old_revision {
                                tabs_changed = true;
                            }
                            if placements.len() > 1
                                && placements.iter().any(|(id, _)| *id == tab.id)
                            {
                                pane_views_changed = true;
                            }
                            if tab.id == active_id {
                                changed = true;
                            }
                        }
                        state = Some(transport.state());
                    }
                    if tab.terminal.advance_animations() {
                        if tab.id == active_id {
                            changed = true;
                        } else if placements.len() > 1
                            && placements.iter().any(|(id, _)| *id == tab.id)
                        {
                            pane_views_changed = true;
                        }
                    }
                    if state != previous_state {
                        tab.previous_state = state.clone();
                        tabs_changed = true;
                        if tab.id == active_id {
                            changed = true;
                        }
                    }
                    if tab.id == active_id {
                        active_state = state;
                    }
                }

                if let Some(candidate) = timer_pending.borrow().as_ref()
                    && candidate.target == active_id
                    && let TransportState::AwaitingAuthentication(prompt) =
                        candidate.transport.state()
                {
                    active_state = Some(TransportState::AwaitingAuthentication(prompt));
                }

                if let Some((query, backwards)) = timer_search_request.borrow_mut().take() {
                    let active = workspace.active_mut();
                    if query.is_empty() {
                        active.search_query.clear();
                        let _ = active.terminal.navigate_search("", backwards);
                        window.set_search_status(crate::translate_status("".into()));
                    } else {
                        if query != active.search_query {
                            active.search_query = query;
                        }
                        if let Some(found) = active
                            .terminal
                            .navigate_search(&active.search_query, backwards)
                        {
                            window.set_history_offset(found.scrollback_offset as i32);
                            window.set_search_status(crate::translate_status(
                                format!("Match {} of {}", found.index, found.total).into(),
                            ));
                        } else if active.terminal.search_pending() {
                            window.set_search_status(crate::translate_status("Searching…".into()));
                        } else {
                            window.set_search_status(crate::translate_status("No matches".into()));
                        }
                    }
                    changed = true;
                }

                let active = workspace.active_mut();
                if let Some(found) = active.terminal.advance_search() {
                    window.set_history_offset(found.scrollback_offset as i32);
                    window.set_search_status(crate::translate_status(
                        format!("Match {} of {}", found.index, found.total).into(),
                    ));
                    changed = true;
                } else if active.terminal.search_pending() {
                    window.set_search_status(crate::translate_status("Searching…".into()));
                } else if active.terminal.search_has_matches() == Some(false) {
                    window.set_search_status(crate::translate_status("No matches".into()));
                }
                let (actual_scrollback, history_limit, scrolled) =
                    update_history(&window, &mut active.terminal);
                changed |= scrolled;
                update_review(&window, &active.terminal);
                if changed {
                    if let Err(error) = update_terminal_view(&window, &mut active.terminal) {
                        crate::set_status(&window, format!("Terminal render failed: {error}").into());
                    }
                    window.set_session_title(active.title.clone().into());
                    let status = match &active_state {
                        Some(TransportState::Connecting) => {
                            format!("{} · Connecting…", active.title)
                        }
                        Some(TransportState::AwaitingAuthentication(prompt)) => {
                            window.set_authentication_name(prompt.name.clone().into());
                            window.set_authentication_instructions(
                                prompt.instructions.clone().into(),
                            );
                            window.set_authentication_prompt(prompt.prompt.clone().into());
                            window.set_authentication_echo(prompt.echo);
                            window.set_authentication_prompt_visible(true);
                            format!("{} · Additional authentication required", active.title)
                        }
                        Some(TransportState::Running) if actual_scrollback == 0 => {
                            format!("{} · xterm-256color", active.title)
                        }
                        Some(TransportState::Running) => format!(
                            "{} · scrollback {actual_scrollback}/{history_limit} lines",
                            active.title
                        ),
                        Some(TransportState::Closed) => {
                            format!("{} · Session closed", active.title)
                        }
                        Some(TransportState::Failed(error)) => {
                            format!("{} · {error}", active.title)
                        }
                        None => "No session · connect to an SSH host".to_owned(),
                    };
                    window.set_session_active(active_state == Some(TransportState::Running));
                    window.set_ssh_reconnect_available(
                        active.ssh_reconnect.is_some()
                            && matches!(
                                active_state.as_ref(),
                                Some(TransportState::Closed | TransportState::Failed(_))
                            ),
                    );
                    if !window.get_connecting() && !window.get_connection_panel_visible() {
                        crate::set_status(&window, status.into());
                    }
                }
                if changed && placements.len() > 1 {
                    pane_views_changed = true;
                }
            }
            if tabs_changed {
                refresh_tabs(&window, &mut timer_workspace.borrow_mut());
            } else if pane_views_changed {
                refresh_workspace_panes(&window, &mut timer_workspace.borrow_mut());
            }
            if previous_recovery_save.elapsed() >= Duration::from_secs(2) {
                save_recovery_snapshot();
                previous_recovery_save = Instant::now();
            }
        },
    );
    Ok(timer)
}

fn restored_window_sessions(
    _window: &MainWindow,
    layout: &workspace_sets::WindowLayout,
    _size: (u16, u16),
) -> Vec<(String, Option<Box<dyn SessionTransport>>)> {
    layout
        .local_shell_panes
        .iter()
        .map(|_is_local| {
            #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
            let transport: Option<Box<dyn SessionTransport>> = if *_is_local {
                match crate::session::spawn_local_shell(_size.0, _size.1) {
                    Ok(transport) => Some(transport),
                    Err(error) => {
                        crate::set_status(
                            &_window,
                            format!("Could not start a restored local shell: {error}").into(),
                        );
                        None
                    }
                }
            } else {
                None
            };
            #[cfg(any(target_os = "android", target_os = "ios"))]
            let transport: Option<Box<dyn SessionTransport>> = None;
            let title = if transport.is_some() {
                "Local shell"
            } else {
                "New session"
            };
            (title.to_owned(), transport)
        })
        .collect()
}

#[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
fn open_child_window(
    parent: &MainWindow,
    child_windows: &Rc<RefCell<Vec<(slint::Weak<MainWindow>, slint::Timer)>>>,
    layout: Option<workspace_sets::WindowLayout>,
) -> Option<()> {
    child_windows
        .borrow_mut()
        .retain(|(window, _)| window.upgrade().is_some());
    let child = match MainWindow::new() {
        Ok(child) => child,
        Err(error) => {
            crate::set_status(
                &parent,
                format!("Could not open workspace window: {error}").into(),
            );
            return None;
        }
    };
    crate::initialize_window(&child);
    let timer = match run_with_layout(&child, layout) {
        Ok(timer) => timer,
        Err(error) => {
            crate::set_status(
                &parent,
                format!("Could not start the new workspace window: {error}").into(),
            );
            return None;
        }
    };
    if let Err(error) = child.show() {
        crate::set_status(
            &parent,
            format!("Could not show the new workspace window: {error}").into(),
        );
        return None;
    }

    child_windows.borrow_mut().push((child.as_weak(), timer));
    save_recovery_snapshot();
    Some(())
}

fn native_transfer_progress_status(progress: RemoteTransferProgress) -> String {
    let action = match progress.direction {
        RemoteTransferDirection::Upload => "Uploading to the remote host",
        RemoteTransferDirection::Download => "Downloading from the remote host",
    };
    match progress.total_bytes {
        Some(total) => format!("{action}: {} of {total} bytes.", progress.transferred_bytes),
        None => format!("{action}: {} bytes.", progress.transferred_bytes),
    }
}

#[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
struct NativeRunbookWorker {
    indices: Vec<usize>,
    rollback: bool,
    cancels: Vec<std::sync::Arc<std::sync::atomic::AtomicBool>>,
    receiver: std::sync::mpsc::Receiver<NativeRunbookWorkerResult>,
}

#[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
enum NativeRunbookWorkerResult {
    Commands {
        results: Vec<(
            usize,
            Result<crate::runbooks::execution::CommandOutcome, String>,
        )>,
        lost: Vec<usize>,
    },
    Wait {
        index: usize,
        cancelled: bool,
    },
}

#[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
struct NativeRunbookExecution {
    execution: Option<crate::runbooks::execution::Execution>,
    worker: Option<NativeRunbookWorker>,
    sequence_active: bool,
    selected_index: Option<usize>,
    session_id: Option<i32>,
    status: String,
    output: String,
}

#[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
impl Drop for NativeRunbookExecution {
    fn drop(&mut self) {
        if let Some(worker) = &self.worker {
            for cancel in &worker.cancels {
                cancel.store(true, std::sync::atomic::Ordering::Release);
            }
        }
    }
}

#[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
fn native_runbook_context(workspace: &NativeWorkspace) -> bool {
    let tab = workspace.active();
    let elevated_helper = tab
        .transport
        .as_ref()
        .is_some_and(|transport| !transport.foreground_helper().is_empty());
    tab.connected()
        && tab.is_local_shell()
        && !tab.private_session
        && !tab.terminal.is_alternate_screen()
        && !tab.terminal.context.boundary()
        && !tab.terminal.context.requested()
        && !elevated_helper
}

#[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
fn parse_runbook_bindings(
    json: &str,
) -> Result<std::collections::BTreeMap<String, String>, &'static str> {
    if json.len() > 64 * 1024 {
        return Err("Runbook input JSON exceeds 64 KiB.");
    }
    if json.trim().is_empty() {
        return Ok(std::collections::BTreeMap::new());
    }
    serde_json::from_str(json)
        .map_err(|_| "Runbook inputs must be a JSON object whose values are strings.")
}

#[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
fn refresh_native_runbook_ui(window: &MainWindow, state: &Rc<RefCell<NativeRunbookExecution>>) {
    let state = state.borrow();
    window.set_runbook_execution_open(state.execution.is_some());
    window.set_runbook_execution_busy(state.worker.is_some());
    window.set_runbook_execution_sequence_active(state.sequence_active);
    window.set_runbook_execution_status(crate::translate_status(state.status.clone().into()));
    window.set_runbook_execution_output(state.output.clone().into());
    let Some(execution) = state.execution.as_ref() else {
        window.set_runbook_execution_step_rows(
            Rc::new(slint::VecModel::from(
                Vec::<crate::RunbookExecutionStepRow>::new(),
            ))
            .into(),
        );
        window.set_runbook_execution_selected_step(-1);
        window.set_runbook_execution_selected_kind(-1);
        window.set_runbook_execution_has_rollback(false);
        window.set_runbook_execution_rollback_reviewed(false);
        window.set_runbook_execution_command("".into());
        return;
    };
    let progress = execution.progress();
    let rows = progress
        .iter()
        .map(|row| crate::RunbookExecutionStepRow {
            index: row.index.min(i32::MAX as usize) as i32,
            label: row.label.clone().into(),
            kind_index: crate::runbooks::kind_index(row.kind),
            state: format!("{:?}", row.state).to_lowercase().into(),
            exit_code: row.exit_code,
            blocked_by: row.blocked_by.join(", ").into(),
            has_rollback: row.has_rollback,
            rollback_state: row.rollback_state.label().into(),
        })
        .collect::<Vec<_>>();
    window.set_runbook_execution_step_rows(Rc::new(slint::VecModel::from(rows)).into());
    let selected = state
        .selected_index
        .filter(|index| *index < progress.len())
        .or_else(|| execution.next_index())
        .or_else(|| (!progress.is_empty()).then_some(0));
    let Some(index) = selected else {
        window.set_runbook_execution_selected_step(-1);
        window.set_runbook_execution_selected_kind(-1);
        window.set_runbook_execution_has_rollback(false);
        window.set_runbook_execution_rollback_reviewed(false);
        window.set_runbook_execution_command("".into());
        return;
    };
    let step = &execution.runbook().steps[index];
    window.set_runbook_execution_selected_step(index.min(i32::MAX as usize) as i32);
    window.set_runbook_execution_selected_kind(crate::runbooks::kind_index(step.kind));
    window.set_runbook_execution_has_rollback(step.rollback.is_some());
    window.set_runbook_execution_command(step.text.clone().into());
}

#[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
fn set_native_runbook_status(
    window: &slint::Weak<MainWindow>,
    state: &Rc<RefCell<NativeRunbookExecution>>,
    message: impl Into<String>,
) {
    let message = message.into();
    state.borrow_mut().status = message.clone();
    if let Some(window) = window.upgrade() {
        window.set_runbook_execution_status(crate::translate_status(message.into()));
    }
}

#[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
fn start_next_native_runbook_sequence_step(
    controller: &Rc<RefCell<NativeRunbookExecution>>,
    workspace: &Rc<RefCell<NativeWorkspace>>,
    window: &slint::Weak<MainWindow>,
) -> bool {
    let active_id = {
        let workspace = workspace.borrow();
        if !native_runbook_context(&workspace) {
            controller.borrow_mut().sequence_active = false;
            set_native_runbook_status(
                window,
                controller,
                "Sequential execution stopped because the active shell context is no longer eligible.",
            );
            if let Some(window) = window.upgrade() {
                refresh_native_runbook_ui(&window, controller);
            }
            return false;
        }
        workspace.active_id()
    };

    let start =
        (|| -> Result<Option<(usize, crate::runbooks::execution::CommandInvocation)>, String> {
            let mut state = controller.borrow_mut();
            if state.worker.is_some() {
                return Err(
                    "Wait for the active runbook step before continuing the sequence.".into(),
                );
            }
            let Some(execution) = state.execution.as_ref() else {
                return Err("Open a reviewed checkpoint before running a sequence.".into());
            };
            let current = state.session_id == Some(active_id)
                && crate::runbooks::list().ok().is_some_and(|items| {
                    items.iter().any(|item| {
                        item.name == execution.runbook().name
                            && crate::runbooks::revision(item).as_deref()
                                == Some(execution.revision())
                    })
                });
            if !current {
                return Err(
                    "The active shell or saved recipe revision changed. Review it again.".into(),
                );
            }
            let Some(index) = execution.next_index() else {
                return Ok(None);
            };
            let (step_state, blocked_by, kind) = {
                let progress = execution.progress();
                let row = &progress[index];
                (
                    row.state,
                    row.blocked_by.clone(),
                    execution.runbook().steps[index].kind,
                )
            };
            state.selected_index = Some(index);
            if step_state != crate::runbooks::execution::StepState::Pending {
                return Err(format!(
                    "Sequence paused at step {} in {} state. Resolve it, then start the next sequence segment.",
                    index + 1,
                    format!("{step_state:?}").to_lowercase()
                ));
            }
            if !blocked_by.is_empty() {
                return Err(format!(
                    "Sequence paused at step {} because these prerequisites are not done: {}.",
                    index + 1,
                    blocked_by.join(", ")
                ));
            }
            if kind != crate::runbooks::StepKind::Command {
                return Err(format!(
                    "Sequence paused at step {} ({}). Handle this step explicitly, then start the next sequence segment.",
                    index + 1,
                    format!("{kind:?}").to_lowercase()
                ));
            }
            let step = state
                .execution
                .as_mut()
                .expect("execution was checked above")
                .begin_step(index)
                .map_err(str::to_owned)?;
            let invocation = match state
                .execution
                .as_ref()
                .expect("execution was checked above")
                .command_invocation(index, &step)
            {
                Ok(invocation) => invocation,
                Err(error) => {
                    let _ = state
                        .execution
                        .as_mut()
                        .expect("execution was checked above")
                        .fail_step(index);
                    return Err(error.into());
                }
            };
            Ok(Some((index, invocation)))
        })();

    let (index, invocation) = match start {
        Ok(Some(start)) => start,
        Ok(None) => {
            controller.borrow_mut().sequence_active = false;
            set_native_runbook_status(window, controller, "Runbook sequence is complete.");
            if let Some(window) = window.upgrade() {
                refresh_native_runbook_ui(&window, controller);
            }
            return false;
        }
        Err(error) => {
            controller.borrow_mut().sequence_active = false;
            set_native_runbook_status(window, controller, error);
            if let Some(window) = window.upgrade() {
                refresh_native_runbook_ui(&window, controller);
            }
            return false;
        }
    };

    let cancel = std::sync::Arc::new(std::sync::atomic::AtomicBool::new(false));
    let worker_cancel = std::sync::Arc::clone(&cancel);
    let (sender, receiver) = std::sync::mpsc::channel();
    match std::thread::Builder::new()
        .name("kwing-runbook-sequence".into())
        .spawn(move || {
            let result = invocation.run(&worker_cancel).map_err(str::to_owned);
            let _ = sender.send(NativeRunbookWorkerResult::Commands {
                results: vec![(index, result)],
                lost: Vec::new(),
            });
        }) {
        Ok(_) => {
            let mut state = controller.borrow_mut();
            state.worker = Some(NativeRunbookWorker {
                indices: vec![index],
                rollback: false,
                cancels: vec![cancel],
                receiver,
            });
            state.status = format!(
                "Sequential command step {} launched. The sequence stops at a failure, an unresolved step, or a manual-review step.",
                index + 1
            );
            state.output.clear();
        }
        Err(_) => {
            let mut state = controller.borrow_mut();
            if let Some(execution) = state.execution.as_mut() {
                let _ = execution.fail_step(index);
            }
            state.sequence_active = false;
            state.status = "Could not start the sequential command worker.".into();
        }
    }
    if let Some(window) = window.upgrade() {
        refresh_native_runbook_ui(&window, controller);
    }
    true
}

#[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
fn start_native_runbook_parallel_batch(
    controller: &Rc<RefCell<NativeRunbookExecution>>,
    workspace: &Rc<RefCell<NativeWorkspace>>,
    window: &slint::Weak<MainWindow>,
) {
    let active_id = {
        let workspace = workspace.borrow();
        if !native_runbook_context(&workspace) {
            set_native_runbook_status(
                window,
                controller,
                "Parallel execution requires the same eligible local shell context.",
            );
            return;
        }
        workspace.active_id()
    };

    let batch =
        (|| -> Result<Vec<(usize, crate::runbooks::execution::CommandInvocation)>, String> {
            let mut state = controller.borrow_mut();
            if state.worker.is_some() {
                return Err(
                    "Wait for the active runbook work before starting a parallel batch.".into(),
                );
            }
            let Some(execution) = state.execution.as_ref() else {
                return Err("Open a reviewed checkpoint before starting a parallel batch.".into());
            };
            let current = state.session_id == Some(active_id)
                && crate::runbooks::list().ok().is_some_and(|items| {
                    items.iter().any(|item| {
                        item.name == execution.runbook().name
                            && crate::runbooks::revision(item).as_deref()
                                == Some(execution.revision())
                    })
                });
            if !current {
                return Err(
                    "The active shell or saved recipe revision changed. Review it again.".into(),
                );
            }
            if !execution
                .runbook()
                .steps
                .iter()
                .any(|step| step.id.is_some() || step.requires.is_some())
            {
                return Err(
                "Parallel execution requires a dependency graph with each independent step declared.".into(),
            );
            }
            let progress = execution.progress();
            let ready = progress
                .iter()
                .filter(|row| {
                    row.state == crate::runbooks::execution::StepState::Pending
                        && row.blocked_by.is_empty()
                        && execution.runbook().steps[row.index].kind
                            == crate::runbooks::StepKind::Command
                })
                .take(4)
                .map(|row| row.index)
                .collect::<Vec<_>>();
            if ready.is_empty() {
                return Err(
                "No ready command steps are available. Resolve or complete the next manual, blocked, or failed step first.".into(),
            );
            }
            let invocations = ready
                .iter()
                .map(|index| {
                    let step = execution
                        .runbook()
                        .steps
                        .get(*index)
                        .ok_or("The selected runbook step no longer exists.")?;
                    execution
                        .command_invocation(*index, step)
                        .map(|invocation| (*index, invocation))
                        .map_err(str::to_owned)
                })
                .collect::<Result<Vec<_>, _>>()?;
            let mut started = Vec::new();
            for index in &ready {
                let result = state
                    .execution
                    .as_mut()
                    .expect("execution was checked above")
                    .begin_step(*index);
                if let Err(error) = result {
                    for started_index in started {
                        let _ = state
                            .execution
                            .as_mut()
                            .expect("execution was checked above")
                            .fail_step(started_index);
                    }
                    return Err(error.into());
                }
                started.push(*index);
            }
            Ok(invocations)
        })();

    let invocations = match batch {
        Ok(invocations) => invocations,
        Err(error) => {
            set_native_runbook_status(window, controller, error);
            if let Some(window) = window.upgrade() {
                refresh_native_runbook_ui(&window, controller);
            }
            return;
        }
    };
    let indices = invocations
        .iter()
        .map(|(index, _)| *index)
        .collect::<Vec<_>>();
    let cancels = (0..invocations.len())
        .map(|_| std::sync::Arc::new(std::sync::atomic::AtomicBool::new(false)))
        .collect::<Vec<_>>();
    let worker_cancels = cancels.clone();
    let (sender, receiver) = std::sync::mpsc::channel();
    let spawn = std::thread::Builder::new()
        .name("kwing-runbook-parallel".into())
        .spawn(move || {
            let mut workers = Vec::new();
            let mut results = Vec::new();
            let mut lost = Vec::new();
            for ((index, invocation), cancel) in invocations.into_iter().zip(worker_cancels) {
                let worker_cancel = std::sync::Arc::clone(&cancel);
                match std::thread::Builder::new()
                    .name(format!("kwing-runbook-step-{index}"))
                    .spawn(move || {
                        let result = invocation.run(&worker_cancel).map_err(str::to_owned);
                        (index, result)
                    }) {
                    Ok(worker) => workers.push((index, worker)),
                    Err(error) => results.push((
                        index,
                        Err(format!("Could not start this parallel command: {error}")),
                    )),
                }
            }
            for (index, worker) in workers {
                match worker.join() {
                    Ok(result) => results.push(result),
                    Err(_) => lost.push(index),
                }
            }
            let _ = sender.send(NativeRunbookWorkerResult::Commands { results, lost });
        });
    match spawn {
        Ok(_) => {
            let mut state = controller.borrow_mut();
            state.sequence_active = false;
            state.output.clear();
            state.status = format!(
                "Started {} ready command step(s) in parallel. This batch will not schedule additional steps.",
                indices.len()
            );
            state.worker = Some(NativeRunbookWorker {
                indices,
                rollback: false,
                cancels,
                receiver,
            });
        }
        Err(_) => {
            let mut state = controller.borrow_mut();
            state.sequence_active = false;
            for index in indices {
                if let Some(execution) = state.execution.as_mut() {
                    let _ = execution.fail_step(index);
                }
            }
            state.status = "Could not start the parallel runbook worker.".into();
        }
    }
    if let Some(window) = window.upgrade() {
        refresh_native_runbook_ui(&window, controller);
    }
}

#[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
fn install_native_runbook_execution_callbacks(
    window: &MainWindow,
    workspace: &Rc<RefCell<NativeWorkspace>>,
) -> Rc<RefCell<NativeRunbookExecution>> {
    use crate::runbooks::execution::{Execution, StepState, review_token};
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::sync::{Arc, mpsc};

    let state = Rc::new(RefCell::new(NativeRunbookExecution {
        execution: None,
        worker: None,
        sequence_active: false,
        selected_index: None,
        session_id: None,
        status: "No checkpoint is open. Review a saved runbook before starting.".into(),
        output: String::new(),
    }));
    window.set_runbook_execution_supported(true);
    window.set_runbook_execution_directory(
        std::env::current_dir()
            .unwrap_or_else(|_| std::path::PathBuf::from("."))
            .to_string_lossy()
            .into_owned()
            .into(),
    );

    let directory_window = window.as_weak();
    window.on_choose_runbook_execution_directory(move || {
        let Some(window) = directory_window.upgrade() else {
            return;
        };
        let initial_directory =
            std::path::PathBuf::from(window.get_runbook_execution_directory().as_str());
        let picker_window = window.as_weak();
        if let Err(error) = slint::spawn_local(async move {
            let mut picker =
                rfd::AsyncFileDialog::new().set_title("Choose runbook working directory");
            if initial_directory.is_dir() {
                picker = picker.set_directory(initial_directory);
            }
            let Some(directory) = picker.pick_folder().await else {
                if let Some(window) = picker_window.upgrade() {
                    window.set_runbook_execution_status(crate::translate_status(
                        "Working directory selection cancelled.".into(),
                    ));
                }
                return;
            };
            if let Some(window) = picker_window.upgrade() {
                window.set_runbook_execution_directory(
                    directory.path().to_string_lossy().into_owned().into(),
                );
                window.set_runbook_execution_review_token("".into());
                window.set_runbook_execution_status(crate::translate_status(
                    "Working directory selected. Review the checkpoint before opening it.".into(),
                ));
            }
        }) {
            window.set_runbook_execution_status(crate::translate_status(
                format!("Could not open the working directory picker: {error}").into(),
            ));
        }
    });

    let review_state = Rc::clone(&state);
    let review_window = window.as_weak();
    window.on_review_runbook_execution(move |name, directory, input_json| {
        let bindings = match parse_runbook_bindings(input_json.as_str()) {
            Ok(bindings) => bindings,
            Err(error) => {
                set_native_runbook_status(&review_window, &review_state, error);
                return "".into();
            }
        };
        let Some(runbook) = crate::runbooks::list()
            .ok()
            .and_then(|items| items.into_iter().find(|item| item.name == name.as_str()))
        else {
            set_native_runbook_status(
                &review_window,
                &review_state,
                "Save and select the exact runbook revision before execution.",
            );
            return "".into();
        };
        let preview = match Execution::checkpoint_preview(name.as_str()) {
            Ok(preview) => preview,
            Err(error) => {
                set_native_runbook_status(&review_window, &review_state, error);
                return "".into();
            }
        };
        let token = match review_token(
            &runbook,
            std::path::Path::new(directory.as_str()),
            &bindings,
        ) {
            Ok(token) => token,
            Err(error) => {
                set_native_runbook_status(&review_window, &review_state, error);
                return "".into();
            }
        };
        let mut state = review_state.borrow_mut();
        state.status = if preview.as_ref().is_some_and(|record| !record.valid) {
            "The checkpoint is unreadable. Review it before archiving; it cannot be resumed.".into()
        } else if preview.is_some() {
            "Checkpoint reviewed. Open it to resume; interrupted work will require a decision."
                .into()
        } else {
            "No checkpoint exists. Open to create a progress-only checkpoint; no step will run."
                .into()
        };
        state.output.clear();
        let checkpoint_exists = preview.is_some();
        let checkpoint_valid = preview.as_ref().is_none_or(|record| record.valid);
        let checkpoint_summary = match preview {
            Some(record) => {
                if record.valid {
                    let uncertain = record
                        .states
                        .iter()
                        .filter(|state| **state == StepState::Uncertain)
                        .count();
                    let uncertain_rollbacks = record
                        .rollback_states
                        .iter()
                        .filter(|state| {
                            **state == crate::runbooks::execution::RollbackState::Uncertain
                        })
                        .count();
                    format!(
                        "Saved binding: recipe revision {} · directory {} · shell {} · {} step(s), {uncertain} uncertain step(s), {uncertain_rollbacks} uncertain rollback(s)",
                        &record.revision[..12],
                        record.directory,
                        record.shell,
                        record.states.len(),
                    )
                } else {
                    "Existing checkpoint: unreadable".to_owned()
                }
            }
            None => crate::runbooks::execution::default_shell()
                .map(|shell| format!("New checkpoint binding: shell {}", shell.display()))
                .unwrap_or_else(|_| "No checkpoint exists.".to_owned()),
        };
        drop(state);
        if let Some(window) = review_window.upgrade() {
            window.set_runbook_execution_checkpoint_exists(checkpoint_exists);
            window.set_runbook_execution_checkpoint_valid(checkpoint_valid);
            window.set_runbook_execution_discard_ready(checkpoint_exists);
            window.set_runbook_execution_checkpoint_summary(checkpoint_summary.into());
            window.set_runbook_execution_status(crate::translate_status(review_state.borrow().status.clone().into()));
        }
        token.into()
    });

    let open_state = Rc::clone(&state);
    let open_workspace = Rc::clone(workspace);
    let open_window = window.as_weak();
    window.on_open_runbook_execution(move |name, directory, input_json, reviewed_token| {
        if reviewed_token.is_empty() || open_state.borrow().execution.is_some() {
            set_native_runbook_status(&open_window, &open_state, "Review this exact runbook before opening its checkpoint.");
            return false;
        }
        if !native_runbook_context(&open_workspace.borrow()) {
            set_native_runbook_status(&open_window, &open_state, "Execution requires a non-private local shell outside alternate-screen or elevated contexts.");
            return false;
        }
        let bindings = match parse_runbook_bindings(input_json.as_str()) {
            Ok(bindings) => bindings,
            Err(error) => {
                set_native_runbook_status(&open_window, &open_state, error);
                return false;
            }
        };
        let Some(runbook) = crate::runbooks::list()
            .ok()
            .and_then(|items| items.into_iter().find(|item| item.name == name.as_str()))
        else {
            set_native_runbook_status(&open_window, &open_state, "The saved runbook changed or was removed. Review it again.");
            return false;
        };
        let current_token = match review_token(
            &runbook,
            std::path::Path::new(directory.as_str()),
            &bindings,
        ) {
            Ok(token) => token,
            Err(error) => {
                set_native_runbook_status(&open_window, &open_state, error);
                return false;
            }
        };
        if current_token != reviewed_token.as_str() {
            set_native_runbook_status(&open_window, &open_state, "The runbook, checkpoint, directory or inputs changed. Review again.");
            if let Some(window) = open_window.upgrade() {
                window.set_runbook_execution_review_token("".into());
                window.invoke_refresh_runbook_execution(name);
            }
            return false;
        }
        match Execution::open(
            runbook,
            std::path::Path::new(directory.as_str()),
            bindings,
            reviewed_token.as_str(),
        ) {
            Ok((execution, recovered)) => {
                let mut state = open_state.borrow_mut();
                state.sequence_active = false;
                state.selected_index = execution.next_index().or(Some(0));
                state.session_id = Some(open_workspace.borrow().active_id());
                state.status = if recovered {
                    "Recovered interrupted work as uncertain. Inspect effects before retrying or resolving it.".into()
                } else {
                    "Checkpoint opened. No step ran automatically.".into()
                };
                state.output.clear();
                state.execution = Some(execution);
                if let Some(window) = open_window.upgrade() {
                    window.set_runbook_author_name(name);
                    window.set_runbook_execution_review_token("".into());
                    window.set_runbook_execution_input_json("{}".into());
                    window.set_runbook_execution_checkpoint_summary("".into());
                    window.set_runbook_execution_checkpoint_exists(false);
                    window.set_runbook_execution_discard_ready(false);
                    refresh_native_runbook_ui(&window, &open_state);
                }
                true
            }
            Err(error) => {
                set_native_runbook_status(&open_window, &open_state, error);
                if let Some(window) = open_window.upgrade() {
                    window.set_runbook_execution_review_token("".into());
                    window.invoke_refresh_runbook_execution(name);
                }
                false
            }
        }
    });

    let refresh_state = Rc::clone(&state);
    let refresh_window = window.as_weak();
    window.on_refresh_runbook_execution(move |name| {
        let Some(window) = refresh_window.upgrade() else {
            return;
        };
        match Execution::checkpoint_preview(name.as_str()) {
            Ok(Some(record)) => {
                window.set_runbook_execution_checkpoint_exists(true);
                window.set_runbook_execution_checkpoint_valid(record.valid);
                window.set_runbook_execution_checkpoint_summary(if record.valid {
                    let uncertain = record
                        .states
                        .iter()
                        .filter(|state| **state == StepState::Uncertain)
                        .count();
                    let uncertain_rollbacks = record
                        .rollback_states
                        .iter()
                        .filter(|state| **state == crate::runbooks::execution::RollbackState::Uncertain)
                        .count();
                    format!(
                        "Existing checkpoint: {} step(s), {uncertain} uncertain step(s), {uncertain_rollbacks} uncertain rollback(s)",
                        record.states.len()
                    )
                    .into()
                } else {
                    "Existing checkpoint is unreadable and must be archived.".into()
                });
            }
            Ok(None) => {
                window.set_runbook_execution_checkpoint_exists(false);
                window.set_runbook_execution_checkpoint_valid(true);
                window.set_runbook_execution_checkpoint_summary("".into());
            }
            Err(error) => window.set_runbook_execution_status(crate::translate_status(error.into())),
        }
        if refresh_state.borrow().execution.is_some() {
            refresh_native_runbook_ui(&window, &refresh_state);
        }
    });

    let select_state = Rc::clone(&state);
    let select_window = window.as_weak();
    window.on_select_runbook_execution_step(move |index| {
        let Ok(index) = usize::try_from(index) else {
            return;
        };
        let mut state = select_state.borrow_mut();
        state.selected_index = Some(index);
        state.output.clear();
        if let Some(window) = select_window.upgrade() {
            window.set_runbook_execution_output("".into());
            window.set_runbook_execution_rollback_reviewed(false);
            if let Some(execution) = state.execution.as_ref()
                && let Some(step) = execution.runbook().steps.get(index)
            {
                window.set_runbook_execution_command(step.text.clone().into());
                window.set_runbook_execution_selected_kind(crate::runbooks::kind_index(step.kind));
                window.set_runbook_execution_has_rollback(step.rollback.is_some());
            } else {
                window.set_runbook_execution_has_rollback(false);
            }
        }
    });

    let rollback_review_state = Rc::clone(&state);
    let rollback_review_workspace = Rc::clone(workspace);
    let rollback_review_window = window.as_weak();
    window.on_review_runbook_rollback(move |index| {
        let Ok(index) = usize::try_from(index) else {
            return "".into();
        };
        let workspace = rollback_review_workspace.borrow();
        if !native_runbook_context(&workspace) {
            set_native_runbook_status(
                &rollback_review_window,
                &rollback_review_state,
                "Rollback review requires the same eligible local shell context.",
            );
            return "".into();
        }
        let result = {
            let state = rollback_review_state.borrow();
            if let Some(execution) = state.execution.as_ref() {
                let current = state.session_id == Some(workspace.active_id())
                    && crate::runbooks::list().ok().is_some_and(|items| {
                        items.iter().any(|item| {
                            item.name == execution.runbook().name
                                && crate::runbooks::revision(item).as_deref()
                                    == Some(execution.revision())
                        })
                    });
                if current {
                    execution.rollback_command(index).map(str::to_owned)
                } else {
                    Err("The active shell or saved recipe revision changed. Review it again.")
                }
            } else {
                Err("Open a reviewed checkpoint before reviewing a rollback.")
            }
        };
        match result {
            Ok(command) => {
                rollback_review_state.borrow_mut().output.clear();
                if let Some(window) = rollback_review_window.upgrade() {
                    window.set_runbook_execution_output("".into());
                }
                set_native_runbook_status(
                    &rollback_review_window,
                    &rollback_review_state,
                    "Review this rollback command. It runs only after a separate confirmation.",
                );
                command.into()
            }
            Err(error) => {
                set_native_runbook_status(&rollback_review_window, &rollback_review_state, error);
                "".into()
            }
        }
    });

    let sequence_state = Rc::clone(&state);
    let sequence_workspace = Rc::clone(workspace);
    let sequence_window = window.as_weak();
    window.on_run_runbook_sequence(move || {
        if sequence_state.borrow().worker.is_some() {
            set_native_runbook_status(
                &sequence_window,
                &sequence_state,
                "Wait for the active runbook step before starting a sequence.",
            );
            return;
        }
        sequence_state.borrow_mut().sequence_active = true;
        start_next_native_runbook_sequence_step(
            &sequence_state,
            &sequence_workspace,
            &sequence_window,
        );
    });

    let stop_sequence_state = Rc::clone(&state);
    let stop_sequence_window = window.as_weak();
    window.on_stop_runbook_sequence(move || {
        let mut state = stop_sequence_state.borrow_mut();
        state.sequence_active = false;
        state.status = if state.worker.is_some() {
            "Sequence stopped. The active step may finish; no next step will start.".into()
        } else {
            "Sequence stopped. No step ran from this request.".into()
        };
        drop(state);
        if let Some(window) = stop_sequence_window.upgrade() {
            refresh_native_runbook_ui(&window, &stop_sequence_state);
        }
    });

    let parallel_state = Rc::clone(&state);
    let parallel_workspace = Rc::clone(workspace);
    let parallel_window = window.as_weak();
    window.on_run_parallel_runbook_commands(move || {
        start_native_runbook_parallel_batch(&parallel_state, &parallel_workspace, &parallel_window);
    });

    let run_state = Rc::clone(&state);
    let run_workspace = Rc::clone(workspace);
    let run_window = window.as_weak();
    window.on_run_runbook_step(move |index| {
        let Ok(index) = usize::try_from(index) else { return };
        if run_state.borrow().worker.is_some() {
            run_state.borrow_mut().status = "Wait for the active step before starting another one.".into();
            if let Some(window) = run_window.upgrade() {
                refresh_native_runbook_ui(&window, &run_state);
            }
            return;
        }
        run_state.borrow_mut().sequence_active = false;
        if !native_runbook_context(&run_workspace.borrow()) {
            run_state.borrow_mut().status = "Execution stopped: the active session is private, remote, elevated or in alternate-screen mode.".into();
            if let Some(window) = run_window.upgrade() { refresh_native_runbook_ui(&window, &run_state); }
            return;
        }
        let runbook_is_fresh = {
            let state = run_state.borrow();
            let Some(execution) = state.execution.as_ref() else { return };
            state.session_id == Some(run_workspace.borrow().active_id())
                && crate::runbooks::list().ok().is_some_and(|items| {
                    items.iter().any(|item| item.name == execution.runbook().name
                        && crate::runbooks::revision(item).as_deref() == Some(execution.revision()))
                })
        };
        if !runbook_is_fresh {
            run_state.borrow_mut().status = "The active shell or saved recipe revision changed. Review it again before continuing.".into();
            if let Some(window) = run_window.upgrade() { refresh_native_runbook_ui(&window, &run_state); }
            return;
        }
        let step = {
            let mut state = run_state.borrow_mut();
            let Some(execution) = state.execution.as_mut() else { return };
            match execution.begin_step(index) {
                Ok(step) => step,
                Err(error) => {
                    state.status = error.into();
                    if let Some(window) = run_window.upgrade() { refresh_native_runbook_ui(&window, &run_state); }
                    return;
                }
            }
        };
        {
            let mut state = run_state.borrow_mut();
            state.selected_index = Some(index);
            state.output.clear();
            match step.kind {
                crate::runbooks::StepKind::Note => {
                    let result = state.execution.as_mut().expect("opened runbook").finish_step(index, 0);
                    state.status = result.map_or_else(|error| error.into(), |_| "Note acknowledged.".into());
                }
                crate::runbooks::StepKind::Draft | crate::runbooks::StepKind::Copy => {
                    let result = state.execution.as_mut().expect("opened runbook").mark_awaiting_review(index);
                    state.output = step.text;
                    state.status = result.map_or_else(|error| error.into(), |_| "Review or copy this text, then mark the step done after checking its effect.".into());
                }
                crate::runbooks::StepKind::Wait => {
                    let seconds = match step.text.parse::<u16>() {
                        Ok(seconds) if (1..=3600).contains(&seconds) => seconds,
                        _ => {
                            let _ = state.execution.as_mut().expect("opened runbook").fail_step(index);
                            state.status = "The wait duration is invalid.".into();
                            if let Some(window) = run_window.upgrade() { refresh_native_runbook_ui(&window, &run_state); }
                            return;
                        }
                    };
                    let cancel = Arc::new(AtomicBool::new(false));
                    let worker_cancel = Arc::clone(&cancel);
                    let (sender, receiver) = mpsc::channel();
                    match std::thread::Builder::new().name("kwing-runbook-wait".into()).spawn(move || {
                        let until = std::time::Instant::now() + Duration::from_secs(seconds as u64);
                        while std::time::Instant::now() < until && !worker_cancel.load(Ordering::Acquire) {
                            std::thread::sleep(Duration::from_millis(50));
                        }
                        let _ = sender.send(NativeRunbookWorkerResult::Wait {
                            index,
                            cancelled: worker_cancel.load(Ordering::Acquire),
                        });
                    }) {
                        Ok(_) => {
                            state.worker = Some(NativeRunbookWorker {
                                indices: vec![index],
                                rollback: false,
                                cancels: vec![cancel],
                                receiver,
                            });
                            state.status = format!("Wait step running for {seconds} seconds.");
                        }
                        Err(_) => {
                            let _ = state.execution.as_mut().expect("opened runbook").fail_step(index);
                            state.status = "Could not start the runbook wait.".into();
                        }
                    }
                }
                crate::runbooks::StepKind::Command => {
                    let invocation = match state.execution.as_ref().expect("opened runbook").command_invocation(index, &step) {
                        Ok(invocation) => invocation,
                        Err(error) => {
                            let _ = state.execution.as_mut().expect("opened runbook").fail_step(index);
                            state.status = error.into();
                            if let Some(window) = run_window.upgrade() { refresh_native_runbook_ui(&window, &run_state); }
                            return;
                        }
                    };
                    let cancel = Arc::new(AtomicBool::new(false));
                    let worker_cancel = Arc::clone(&cancel);
                    let (sender, receiver) = mpsc::channel();
                    match std::thread::Builder::new().name("kwing-runbook-command".into()).spawn(move || {
                        let result = invocation.run(&worker_cancel).map_err(str::to_owned);
                        let _ = sender.send(NativeRunbookWorkerResult::Commands {
                            results: vec![(index, result)],
                            lost: Vec::new(),
                        });
                    }) {
                        Ok(_) => {
                            state.worker = Some(NativeRunbookWorker {
                                indices: vec![index],
                                rollback: false,
                                cancels: vec![cancel],
                                receiver,
                            });
                            state.status = "Command launched in a separate local process. Inspect output and effects before resolving failures.".into();
                            state.output.clear();
                        }
                        Err(_) => {
                            let _ = state.execution.as_mut().expect("opened runbook").fail_step(index);
                            state.status = "Could not start the command worker.".into();
                        }
                    }
                }
            }
        }
        if let Some(window) = run_window.upgrade() { refresh_native_runbook_ui(&window, &run_state); }
    });

    let rollback_state = Rc::clone(&state);
    let rollback_workspace = Rc::clone(workspace);
    let rollback_window = window.as_weak();
    window.on_run_runbook_rollback(move |index, reviewed_text| {
        let Ok(index) = usize::try_from(index) else {
            return;
        };
        if reviewed_text.is_empty() {
            set_native_runbook_status(
                &rollback_window,
                &rollback_state,
                "Review the rollback command before running it.",
            );
            return;
        }
        if rollback_state.borrow().worker.is_some() {
            set_native_runbook_status(
                &rollback_window,
                &rollback_state,
                "Wait for the active step before starting a rollback.",
            );
            return;
        }
        rollback_state.borrow_mut().sequence_active = false;
        let workspace_snapshot = rollback_workspace.borrow();
        if !native_runbook_context(&workspace_snapshot) {
            drop(workspace_snapshot);
            set_native_runbook_status(
                &rollback_window,
                &rollback_state,
                "Rollback execution requires the same eligible local shell context.",
            );
            return;
        }
        let active_id = workspace_snapshot.active_id();
        drop(workspace_snapshot);
        let result = {
            let mut state = rollback_state.borrow_mut();
            let session_matches = state.session_id == Some(active_id);
            if let Some(execution) = state.execution.as_mut() {
                let current = session_matches
                    && crate::runbooks::list().ok().is_some_and(|items| {
                        items.iter().any(|item| {
                            item.name == execution.runbook().name
                                && crate::runbooks::revision(item).as_deref()
                                    == Some(execution.revision())
                        })
                    });
                if !current {
                    Err("The active shell or saved recipe revision changed. Review it again.")
                } else {
                    (|| {
                        if execution.rollback_command(index)? != reviewed_text.as_str() {
                            return Err("The rollback command changed after review.");
                        }
                        let invocation = execution.rollback_invocation(index)?;
                        execution.begin_rollback(index)?;
                        Ok(invocation)
                    })()
                }
            } else {
                Err("Open a reviewed checkpoint before running a rollback.")
            }
        };
        let invocation = match result {
            Ok(invocation) => invocation,
            Err(error) => {
                set_native_runbook_status(&rollback_window, &rollback_state, error);
                return;
            }
        };
        let cancel = Arc::new(AtomicBool::new(false));
        let worker_cancel = Arc::clone(&cancel);
        let (sender, receiver) = mpsc::channel();
        match std::thread::Builder::new()
            .name("kwing-runbook-rollback".into())
            .spawn(move || {
                let result = invocation.run(&worker_cancel).map_err(str::to_owned);
                let _ = sender.send(NativeRunbookWorkerResult::Commands {
                    results: vec![(index, result)],
                    lost: Vec::new(),
                });
            })
        {
            Ok(_) => {
                let mut state = rollback_state.borrow_mut();
                state.selected_index = Some(index);
                state.output.clear();
                state.status = "Reviewed rollback command launched. Inspect output and effects before resolving it.".into();
                state.worker = Some(NativeRunbookWorker {
                    indices: vec![index],
                    rollback: true,
                    cancels: vec![cancel],
                    receiver,
                });
            }
            Err(_) => {
                if let Some(execution) = rollback_state.borrow_mut().execution.as_mut() {
                    let _ = execution.fail_rollback(index);
                }
                set_native_runbook_status(
                    &rollback_window,
                    &rollback_state,
                    "Could not start the rollback worker.",
                );
            }
        }
        if let Some(window) = rollback_window.upgrade() {
            refresh_native_runbook_ui(&window, &rollback_state);
            window.set_runbook_execution_command(reviewed_text);
            window.set_runbook_execution_rollback_reviewed(false);
        }
    });

    let resolve_state = Rc::clone(&state);
    let resolve_window = window.as_weak();
    window.on_resolve_runbook_step(move |index, decision| {
        let Ok(index) = usize::try_from(index) else {
            return;
        };
        let mut state = resolve_state.borrow_mut();
        if state.worker.is_some() {
            state.status = "Wait for the active step to stop before resolving it.".into();
        } else if let Some(execution) = state.execution.as_mut() {
            state.status = match execution.resolve(index, decision.as_str()) {
                Ok(()) => "Resolution recorded. No additional step ran.".into(),
                Err(error) => error.into(),
            };
        }
        drop(state);
        if let Some(window) = resolve_window.upgrade() {
            refresh_native_runbook_ui(&window, &resolve_state);
        }
    });

    let rollback_resolve_state = Rc::clone(&state);
    let rollback_resolve_window = window.as_weak();
    window.on_resolve_runbook_rollback(move |index, decision| {
        let Ok(index) = usize::try_from(index) else {
            return;
        };
        let mut state = rollback_resolve_state.borrow_mut();
        if state.worker.is_some() {
            state.status = "Wait for the rollback to stop before resolving it.".into();
        } else if let Some(execution) = state.execution.as_mut() {
            state.status = match execution.resolve_rollback(index, decision.as_str()) {
                Ok(()) => "Rollback resolution recorded. No additional command ran.".into(),
                Err(error) => error.into(),
            };
        }
        drop(state);
        if let Some(window) = rollback_resolve_window.upgrade() {
            window.set_runbook_execution_rollback_reviewed(false);
            refresh_native_runbook_ui(&window, &rollback_resolve_state);
        }
    });

    let cancel_state = Rc::clone(&state);
    let cancel_window = window.as_weak();
    window.on_cancel_runbook_step(move || {
        let cancel = cancel_state
            .borrow()
            .worker
            .as_ref()
            .map(|worker| worker.cancels.clone());
        if let Some(cancels) = cancel {
            for cancel in cancels {
                cancel.store(true, Ordering::Release);
            }
            let mut state = cancel_state.borrow_mut();
            state.sequence_active = false;
            state.status = "Stopping the runner-owned command or wait.".into();
            drop(state);
            if let Some(window) = cancel_window.upgrade() {
                window.set_runbook_execution_status(crate::translate_status(
                    cancel_state.borrow().status.clone().into(),
                ));
            }
        }
    });

    let release_state = Rc::clone(&state);
    let release_window = window.as_weak();
    window.on_release_runbook_execution(move || {
        let mut state = release_state.borrow_mut();
        if state.worker.is_some() {
            state.status =
                "Stop the active step and wait for its result before releasing this checkpoint."
                    .into();
        } else {
            state.sequence_active = false;
            state.execution.take();
            state.session_id = None;
            state.selected_index = None;
            state.output.clear();
            state.status = "Checkpoint released. Saved progress remains on this device.".into();
        }
        drop(state);
        if let Some(window) = release_window.upgrade() {
            refresh_native_runbook_ui(&window, &release_state);
        }
    });

    let discard_window = window.as_weak();
    let discard_state = Rc::clone(&state);
    window.on_discard_runbook_checkpoint(move |name, token| {
        let Some(window) = discard_window.upgrade() else {
            return;
        };
        if let Some(record) = discard_state.borrow().execution.as_ref()
            && record.runbook().name == name.as_str()
        {
            window.set_runbook_execution_status(crate::translate_status(
                "Release the open checkpoint before discarding it.".into(),
            ));
            return;
        }
        match Execution::discard(name.as_str(), token.as_str()) {
            Ok(archived) => {
                window.set_runbook_execution_status(crate::translate_status(if archived {
                    "Unreadable checkpoint archived. No terminal work was undone.".into()
                } else {
                    "Checkpoint discarded. No terminal work was undone.".into()
                }))
            }
            Err(error) => {
                window.set_runbook_execution_status(crate::translate_status(error.into()))
            }
        }
        window.set_runbook_execution_review_token("".into());
        window.set_runbook_execution_discard_ready(false);
        window.invoke_refresh_runbook_execution(name);
    });

    let close_state = Rc::clone(&state);
    let close_window = window.as_weak();
    window.on_close_runbooks(move || {
        let mut state = close_state.borrow_mut();
        if state.worker.is_some() {
            state.status =
                "Stop the active runbook step and wait for it to finish before closing.".into();
            drop(state);
            if let Some(window) = close_window.upgrade() {
                window.set_runbook_execution_status(crate::translate_status(
                    close_state.borrow().status.clone().into(),
                ));
            }
            return;
        }
        state.execution.take();
        state.sequence_active = false;
        state.session_id = None;
        state.selected_index = None;
        state.output.clear();
        state.status = "Checkpoint released. Saved progress remains on this device.".into();
        drop(state);
        if let Some(window) = close_window.upgrade() {
            window.set_runbook_visible(false);
            window.set_runbook_import_ready(false);
            window.set_runbook_review_token("".into());
            window.set_runbook_remove_name("".into());
            window.set_runbook_remove_token("".into());
            window.set_runbook_execution_input_json("{}".into());
            window.set_runbook_execution_review_token("".into());
            refresh_native_runbook_ui(&window, &close_state);
        }
    });
    state
}

#[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
fn poll_native_runbook_execution(
    window: &MainWindow,
    controller: &Rc<RefCell<NativeRunbookExecution>>,
    workspace: &Rc<RefCell<NativeWorkspace>>,
) {
    let completed = {
        let state = controller.borrow();
        state
            .worker
            .as_ref()
            .and_then(|worker| match worker.receiver.try_recv() {
                Ok(result) => Some((worker.indices.clone(), worker.rollback, result)),
                Err(std::sync::mpsc::TryRecvError::Disconnected) => Some((
                    worker.indices.clone(),
                    worker.rollback,
                    NativeRunbookWorkerResult::Commands {
                        results: Vec::new(),
                        lost: worker.indices.clone(),
                    },
                )),
                Err(std::sync::mpsc::TryRecvError::Empty) => None,
            })
    };
    let Some((indices, rollback, result)) = completed else {
        return;
    };
    let mut state = controller.borrow_mut();
    state.worker.take();
    let NativeRunbookExecution {
        execution,
        output,
        status,
        sequence_active,
        ..
    } = &mut *state;
    let mut completed_indices = Vec::new();
    if let Some(execution) = execution.as_mut() {
        match result {
            NativeRunbookWorkerResult::Commands { results, lost } => {
                let mut messages = Vec::new();
                let mut output_chunks = Vec::new();
                for (index, result) in results {
                    completed_indices.push(index);
                    match result {
                        Ok(outcome) => {
                            let body = format!(
                                "{}{}{}",
                                outcome.stdout,
                                if outcome.stdout.is_empty() || outcome.stderr.is_empty() {
                                    ""
                                } else {
                                    "\n"
                                },
                                outcome.stderr,
                            );
                            if !body.is_empty() {
                                output_chunks.push(format!("Step {} output:\n{body}", index + 1));
                            }
                            let finish = if rollback {
                                if outcome.output_incomplete {
                                    execution.mark_rollback_uncertain(index)
                                } else if outcome.timed_out || outcome.cancelled {
                                    execution.fail_rollback(index)
                                } else {
                                    execution.finish_rollback(index, outcome.exit_code)
                                }
                            } else if outcome.output_incomplete {
                                execution.mark_uncertain(index)
                            } else if outcome.timed_out || outcome.cancelled {
                                execution.fail_step(index)
                            } else {
                                execution.finish_step(index, outcome.exit_code)
                            };
                            let message = if rollback {
                                match finish {
                                    Ok(()) if outcome.output_incomplete => "Rollback output remained open after its owned process group ended. Rollback state is uncertain; inspect detached descendants and effects.".into(),
                                    Ok(()) if outcome.timed_out => "Rollback reached its reviewed timeout. Inspect effects before retrying or resolving.".into(),
                                    Ok(()) if outcome.cancelled => "Rollback was stopped. Its side effects may be partial; inspect before resolving.".into(),
                                    Ok(()) if outcome.exit_code == 0 => "Rollback finished with exit code 0.".into(),
                                    Ok(()) => format!("Rollback finished with exit code {}. Inspect effects before retrying or resolving.", outcome.exit_code),
                                    Err(error) => error.into(),
                                }
                            } else {
                                match finish {
                                    Ok(()) if outcome.output_incomplete => "Command output remained open after its owned process group ended. The step is uncertain; inspect for detached descendants before resolving it.".into(),
                                    Ok(()) if outcome.timed_out => "Command reached its reviewed timeout. Inspect effects before retrying or resolving.".into(),
                                    Ok(()) if outcome.cancelled => "Command was stopped. Its side effects may be partial; inspect before resolving.".into(),
                                    Ok(()) if outcome.exit_code == 0 => "Command finished with exit code 0.".into(),
                                    Ok(()) => format!("Command finished with exit code {}. Inspect effects before retrying or resolving.", outcome.exit_code),
                                    Err(error) => error.into(),
                                }
                            };
                            messages.push(format!("Step {}: {message}", index + 1));
                        }
                        Err(error) => {
                            if rollback {
                                let _ = execution.fail_rollback(index);
                            } else {
                                let _ = execution.fail_step(index);
                            }
                            messages.push(format!("Step {}: {error}", index + 1));
                        }
                    }
                }
                for index in lost {
                    completed_indices.push(index);
                    if rollback {
                        let _ = execution.mark_rollback_uncertain(index);
                    } else {
                        let _ = execution.mark_uncertain(index);
                    }
                    messages.push(format!(
                        "Step {} stopped unexpectedly; its outcome is uncertain.",
                        index + 1
                    ));
                }
                *output = output_chunks.join("\n\n");
                *status = if messages.is_empty() {
                    "The runbook worker returned no step results.".into()
                } else {
                    messages.join(" ")
                };
            }
            NativeRunbookWorkerResult::Wait { index, cancelled } => {
                completed_indices.push(index);
                let result = if cancelled {
                    execution.fail_step(index)
                } else {
                    execution.finish_step(index, 0)
                };
                *status = match result {
                    Ok(()) if cancelled => {
                        "Wait was cancelled. Resolve the step before continuing.".into()
                    }
                    Ok(()) => "Wait finished.".into(),
                    Err(error) => error.into(),
                };
            }
        }
    }
    let continue_sequence = *sequence_active
        && !rollback
        && execution.as_ref().is_some_and(|execution| {
            !completed_indices.is_empty()
                && completed_indices.iter().all(|index| {
                    execution.progress().get(*index).is_some_and(|progress| {
                        progress.state == crate::runbooks::execution::StepState::Done
                    })
                })
                && indices.len() == 1
        });
    if *sequence_active && !continue_sequence {
        *sequence_active = false;
    }
    drop(state);
    refresh_native_runbook_ui(window, controller);
    if continue_sequence {
        start_next_native_runbook_sequence_step(controller, workspace, &window.as_weak());
    }
}

fn close_sessions(
    pending: &Rc<RefCell<Option<PendingSession>>>,
    workspace: &Rc<RefCell<NativeWorkspace>>,
) {
    if let Some(mut candidate) = pending.borrow_mut().take() {
        candidate.transport.close();
    }
    for tab in workspace.borrow_mut().tabs_mut() {
        if let Some(mut transport) = tab.transport.take() {
            transport.close();
        }
    }
}

fn refresh_tabs(window: &MainWindow, workspace: &mut NativeWorkspace) {
    let active_id = workspace.active_id();
    let tabs: Vec<WorkspaceTab> = workspace
        .tabs()
        .iter()
        .map(|tab| WorkspaceTab {
            id: tab.id,
            title: tab.display_title().into(),
            active: tab.id == active_id,
            connected: tab.connected(),
        })
        .collect();
    window.set_workspace_tabs(Rc::new(slint::VecModel::from(tabs)).into());
    window.set_active_workspace_tab_id(active_id);
    let active = workspace.active();
    window.set_context_label(if active.connected() {
        active.terminal.context.label().into()
    } else {
        "".into()
    });
    window.set_privilege_boundary(active.connected() && active.terminal.context.boundary());
    window.set_elevation_private(active.terminal.context.requested());
    crate::set_active_session_privacy(window, active.private_session);
    refresh_transfer_queue(window, workspace.active());
    window.set_active_workspace_tab_index(workspace.active_index() as i32);
    window.set_workspace_can_move_left(workspace.active_index() > 0);
    window.set_workspace_can_move_right(workspace.active_index() + 1 < workspace.tabs().len());
    window.set_workspace_can_restore(workspace.can_restore_closed_tab());
    window.set_workspace_can_split(workspace.can_split_pane());
    let remote_files_supported = active
        .transport
        .as_ref()
        .is_some_and(|transport| transport.supports_remote_files());
    window.set_remote_files_supported(remote_files_supported);
    window.set_remote_file_transfers_supported(remote_files_supported);
    window.set_remote_files_text_preview_identity(active.remote_preview_identity.clone().into());
    if !remote_files_supported {
        window.set_remote_files_visible(false);
        window.set_remote_files_transfer_queue_visible(false);
        window.set_remote_files_transfer_queue_discard_review_visible(false);
        window.set_remote_files_text_preview_visible(false);
        window.set_remote_files_text_preview_content("".into());
        window.set_remote_files_text_preview_original("".into());
        window.set_remote_files_text_preview_identity("".into());
        window.set_remote_files_text_discard_review_visible(false);
    }
    refresh_workspace_panes(window, workspace);
}

fn refresh_transfer_queue(window: &MainWindow, active: &NativeTab) {
    if active.private_session {
        window.set_remote_files_transfer_queue_supported(false);
        window.set_remote_files_transfer_queue_startable(false);
        window.set_remote_files_transfer_queue_recovery_available(false);
        window.set_remote_files_transfer_queue_status(crate::translate_status(
            "Private session: the saved transfer queue is disabled.".into(),
        ));
        window.set_remote_files_transfer_queue(
            Rc::new(slint::VecModel::from(
                Vec::<crate::RemoteTransferQueueItem>::new(),
            ))
            .into(),
        );
        return;
    }
    let Some(transport) = active.transport.as_ref() else {
        window.set_remote_files_transfer_queue_supported(false);
        window.set_remote_files_transfer_queue_startable(false);
        window.set_remote_files_transfer_queue_recovery_available(false);
        window.set_remote_files_transfer_queue_status(crate::translate_status("".into()));
        window.set_remote_files_transfer_queue(
            Rc::new(slint::VecModel::from(
                Vec::<crate::RemoteTransferQueueItem>::new(),
            ))
            .into(),
        );
        return;
    };
    refresh_transfer_queue_for_transport(window, transport.as_ref());
}

fn refresh_transfer_queue_for_transport(window: &MainWindow, transport: &dyn SessionTransport) {
    let supported = transport.persistent_transfer_queue_supported();
    let recovery_available = transport.transfer_queue_recovery_available();
    let entries = transport.transfer_queue_entries();
    let items = entries
        .iter()
        .map(|entry| {
            #[cfg(any(target_os = "android", target_os = "ios"))]
            let local_path = "Private app storage".to_owned();
            #[cfg(not(any(target_os = "android", target_os = "ios")))]
            let local_path = entry.local_path.to_string_lossy().to_string();
            crate::RemoteTransferQueueItem {
                id: entry.id.clone().into(),
                direction: match entry.direction {
                    RemoteTransferDirection::Upload => "upload",
                    RemoteTransferDirection::Download => "download",
                }
                .into(),
                remote_path: entry.remote_path.clone().into(),
                local_path: local_path.into(),
                state: entry.state.clone().into(),
                error: entry.error.clone().unwrap_or_default().into(),
                overwrite: entry.overwrite,
            }
        })
        .collect::<Vec<_>>();
    let status = transport.transfer_queue_status().unwrap_or_else(|| {
        if entries.is_empty() {
            String::new()
        } else {
            format!(
                "{} saved transfer(s) for this endpoint. Recovered work stays paused until you start it.",
                entries.len()
            )
        }
    });
    let startable = entries.iter().any(|entry| entry.state == "queued")
        && !entries.iter().any(|entry| entry.state == "export_pending");
    window.set_remote_files_transfer_queue_supported(supported);
    window.set_remote_files_transfer_queue_startable(startable);
    window.set_remote_files_transfer_queue_recovery_available(recovery_available);
    window.set_remote_files_transfer_queue_status(crate::translate_status(status.into()));
    window.set_remote_files_transfer_queue(Rc::new(slint::VecModel::from(items)).into());
}

fn refresh_workspace_panes(window: &MainWindow, workspace: &mut NativeWorkspace) {
    window.set_workspace_pane_maximized(workspace.is_pane_maximized());
    let placements = workspace.pane_placements();
    let dividers = workspace
        .pane_dividers()
        .into_iter()
        .map(|divider| WorkspaceDivider {
            id: divider.id as i32,
            vertical: matches!(divider.orientation, Orientation::Horizontal),
            x: divider.rect.x,
            y: divider.rect.y,
            width: divider.rect.width,
            height: divider.rect.height,
            extent: divider.extent,
        })
        .collect::<Vec<_>>();
    window.set_workspace_dividers(Rc::new(slint::VecModel::from(dividers)).into());
    if placements.len() < 2 {
        window.set_workspace_panes(
            Rc::new(slint::VecModel::from(Vec::<WorkspacePane>::new())).into(),
        );
        return;
    }
    let active_id = workspace.active_id();
    let mut panes = Vec::with_capacity(placements.len());
    for (id, rect) in placements {
        let Some(tab) = workspace.tab_mut(id) else {
            continue;
        };
        let size = crate::pane_terminal_grid(window, rect);
        if tab.previous_size != size {
            let resized = tab
                .transport
                .as_mut()
                .is_none_or(|transport| transport.resize(size.0, size.1).is_ok());
            if resized {
                if let Err(error) = tab.terminal.resize(size.0, size.1, 0, 0) {
                    crate::set_status(
                        &window,
                        format!("Terminal pane resize failed: {error}").into(),
                    );
                    continue;
                }
                tab.previous_size = size;
            }
        }
        if let Err(error) = tab.terminal.set_cell_pixel_size(
            window.get_cell_width().ceil().max(1.0) as u32,
            window.get_cell_height().ceil().max(1.0) as u32,
        ) {
            crate::set_status(
                &window,
                format!("Terminal pane render failed: {error}").into(),
            );
            continue;
        }
        let Ok((_, rows, images)) = tab.terminal.render() else {
            crate::set_status(&window, "Terminal pane render failed.".into());
            continue;
        };
        panes.push(WorkspacePane {
            id,
            title: tab.display_title().into(),
            active: id == active_id,
            x: rect.x,
            y: rect.y,
            width: rect.width,
            height: rect.height,
            rows: Rc::new(slint::VecModel::from(rows)).into(),
            images: Rc::new(slint::VecModel::from(images)).into(),
        });
    }
    window.set_workspace_panes(Rc::new(slint::VecModel::from(panes)).into());
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::Arc;
    use std::sync::atomic::{AtomicUsize, Ordering};

    struct TestTransport(TransportState);

    impl SessionTransport for TestTransport {
        fn write_input(&mut self, _bytes: &[u8]) -> anyhow::Result<()> {
            Ok(())
        }

        fn resize(&mut self, _rows: u16, _columns: u16) -> anyhow::Result<()> {
            Ok(())
        }

        fn drain_output(&mut self, _max_bytes: usize) -> Vec<Vec<u8>> {
            Vec::new()
        }

        fn state(&self) -> TransportState {
            self.0.clone()
        }

        fn close(&mut self) {}
    }

    struct CloseCountingTransport(Arc<AtomicUsize>);

    impl SessionTransport for CloseCountingTransport {
        fn write_input(&mut self, _bytes: &[u8]) -> anyhow::Result<()> {
            Ok(())
        }

        fn resize(&mut self, _rows: u16, _columns: u16) -> anyhow::Result<()> {
            Ok(())
        }

        fn drain_output(&mut self, _max_bytes: usize) -> Vec<Vec<u8>> {
            Vec::new()
        }

        fn state(&self) -> TransportState {
            TransportState::Running
        }

        fn close(&mut self) {
            self.0.fetch_add(1, Ordering::SeqCst);
        }
    }

    fn workspace_with_transport(state: Option<TransportState>) -> NativeWorkspace {
        let transport =
            state.map(|state| Box::new(TestTransport(state)) as Box<dyn SessionTransport>);
        NativeWorkspace::new("Test session".into(), transport, (24, 80), "Dark".into())
    }

    #[test]
    fn window_close_review_covers_connected_and_retained_sessions() {
        assert!(!workspace_with_transport(None).needs_close_confirmation());
        assert!(workspace_with_transport(Some(TransportState::Running)).needs_close_confirmation());
        assert!(
            workspace_with_transport(Some(TransportState::Connecting)).needs_close_confirmation()
        );
        assert!(
            workspace_with_transport(Some(TransportState::AwaitingAuthentication(
                crate::session::AuthenticationPrompt {
                    name: "keyboard-interactive".into(),
                    instructions: "".into(),
                    prompt: "Password".into(),
                    echo: false,
                    round: 0,
                    index: 0,
                },
            )))
            .needs_close_confirmation()
        );
        assert!(workspace_with_transport(Some(TransportState::Closed)).needs_close_confirmation());
        assert!(
            workspace_with_transport(Some(TransportState::Failed("lost".into())))
                .needs_close_confirmation()
        );
    }

    #[test]
    fn private_sessions_are_excluded_from_workspace_recovery() {
        let mut workspace = workspace_with_transport(Some(TransportState::Running));
        assert!(capture_window_layout(&workspace).is_some());
        assert!(workspace.set_active_private_session(true).is_ok());
        assert!(capture_window_layout(&workspace).is_none());
        assert!(workspace.set_active_private_session(false).is_ok());
        assert!(capture_window_layout(&workspace).is_some());
    }

    #[test]
    fn workspace_set_save_status_describes_private_window_exclusions() {
        assert_eq!(
            workspace_set_save_status(1, 0),
            "Saved the visible window layouts."
        );
        assert_eq!(
            workspace_set_save_status(1, 1),
            "Saved 1 non-private window layout; excluded 1 private window."
        );
        assert_eq!(
            workspace_set_save_status(2, 3),
            "Saved 2 non-private window layouts; excluded 3 private windows."
        );
    }

    #[test]
    fn recently_closed_tab_restores_output_without_its_transport() {
        let close_count = Arc::new(AtomicUsize::new(0));
        let transport = Box::new(CloseCountingTransport(Arc::clone(&close_count)));
        let mut workspace = NativeWorkspace::new(
            "Production".into(),
            Some(transport),
            (24, 80),
            "Dark".into(),
        );
        let closed_id = workspace.active_id();
        workspace
            .active_mut()
            .terminal
            .process(b"retained scrollback marker");

        assert!(workspace.close_tab(closed_id, (24, 80)));
        assert_eq!(close_count.load(Ordering::SeqCst), 1);
        assert_ne!(workspace.active_id(), closed_id);
        assert!(workspace.can_restore_closed_tab());
        assert!(workspace.needs_close_confirmation());

        assert!(workspace.restore_closed_tab());
        assert_eq!(workspace.active_id(), closed_id);
        assert_eq!(workspace.active().title, "Production");
        assert!(workspace.active().transport.is_none());
        assert!(
            workspace
                .active_mut()
                .terminal
                .render()
                .unwrap()
                .0
                .contains("retained scrollback marker")
        );
        assert!(!workspace.can_restore_closed_tab());
    }

    #[test]
    fn recently_closed_tabs_are_bounded_and_restore_newest_first() {
        let mut workspace = workspace_with_transport(None);
        let first = workspace.active_id();
        for index in 0..MAX_RECENTLY_CLOSED_TABS + 2 {
            let id = workspace.active_id();
            assert!(workspace.close_tab(id, (24, 80)));
            if index < MAX_RECENTLY_CLOSED_TABS + 1 {
                workspace.create_tab(format!("tab {index}"), None, (24, 80));
            }
        }
        assert_eq!(workspace.recently_closed.len(), MAX_RECENTLY_CLOSED_TABS);
        assert!(workspace.restore_closed_tab());
        assert_ne!(workspace.active_id(), first);
        assert_eq!(workspace.active().title, "tab 4");
    }

    #[test]
    fn splitting_focuses_and_closing_a_pane_preserves_its_sibling() {
        let mut workspace = workspace_with_transport(None);
        let first = workspace.active_id();
        let second = workspace
            .split_active(
                "Second pane".into(),
                None,
                (24, 80),
                Orientation::Horizontal,
            )
            .expect("split active pane");
        assert_eq!(workspace.pane_ids(), vec![first, second]);
        assert_eq!(workspace.active_id(), second);

        assert!(workspace.focus_pane(first));
        assert_eq!(workspace.active_id(), first);
        assert!(workspace.close_tab(first, (24, 80)));
        assert_eq!(workspace.pane_ids(), vec![second]);
        assert_eq!(workspace.active_id(), second);
    }

    #[test]
    fn maximizing_a_pane_preserves_layout_for_restore_and_close() {
        let mut workspace = workspace_with_transport(None);
        let first = workspace.active_id();
        let second = workspace
            .split_active("Second pane".into(), None, (24, 80), Orientation::Vertical)
            .expect("split active pane");
        let (saved_template, saved_active) = workspace.layout_template();

        assert!(workspace.toggle_pane_maximize());
        assert!(workspace.is_pane_maximized());
        assert_eq!(workspace.pane_ids(), vec![second]);
        assert_eq!(
            workspace.layout_template(),
            (saved_template.clone(), saved_active)
        );
        assert!(workspace.can_split_pane());
        let invalid_template = PaneTemplate::Split {
            orientation: Orientation::Horizontal,
            ratio: 1.25,
            first: Box::new(PaneTemplate::Pane),
            second: Box::new(PaneTemplate::Pane),
        };
        assert!(!workspace.restore_layout(
            &invalid_template,
            0,
            vec![("Invalid 1".into(), None), ("Invalid 2".into(), None)],
            (24, 80),
        ));
        assert!(workspace.is_pane_maximized());
        assert_eq!(workspace.pane_ids(), vec![second]);

        assert!(workspace.toggle_pane_maximize());
        assert!(!workspace.is_pane_maximized());
        assert_eq!(workspace.pane_ids(), vec![first, second]);

        assert!(workspace.toggle_pane_maximize());
        assert!(workspace.close_tab(second, (24, 80)));
        assert!(!workspace.is_pane_maximized());
        assert_eq!(workspace.pane_ids(), vec![first]);
        assert_eq!(workspace.active_id(), first);
    }
}
