// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use crate::{
    MainWindow, WorkspaceDivider, WorkspacePane, WorkspaceTab, host_keys, pane_layout::Direction,
    pane_layout::Orientation, pane_layout::PaneTemplate, terminal_core::TerminalCore,
    terminal_grid, update_history, update_review, update_terminal_view, web_accessibility,
    workspace_layouts, workspace_order,
};
use base64::Engine;
use base64::engine::general_purpose::STANDARD as BASE64;
use js_sys::{ArrayBuffer, Promise};
use slint::{ComponentHandle, Model};
use std::cell::RefCell;
use std::collections::VecDeque;
use std::rc::Rc;
use std::time::Duration;
use wasm_bindgen::JsCast;
use wasm_bindgen::closure::Closure;
use wasm_bindgen_futures::{JsFuture, spawn_local};
use web_sys::{
    AbortController, BinaryType, Blob, CloseEvent, Event, File, Headers, HtmlInputElement,
    MessageEvent, Request, RequestInit, Response, Url, WebSocket,
};
use zeroize::{Zeroize, Zeroizing};

const MAX_QUEUED_OUTPUT: usize = 1024 * 1024;
const MAX_RECENTLY_CLOSED_TABS: usize = 4;

#[derive(Clone, Debug, PartialEq, Eq)]
enum BrowserState {
    Idle,
    Connecting,
    Running,
    Closed,
    Failed(String),
}

#[derive(serde::Deserialize)]
struct GatewayStatus {
    #[serde(rename = "type")]
    kind: String,
    state: String,
    #[serde(default)]
    message: String,
    #[serde(default)]
    name: String,
    #[serde(default)]
    instructions: String,
    #[serde(default)]
    prompt: String,
    #[serde(default)]
    echo: Option<bool>,
    #[serde(default)]
    remote_files: Option<bool>,
}

#[derive(Clone, Debug, serde::Deserialize)]
struct GatewayRemoteFileEntry {
    name: String,
    path: String,
    is_directory: bool,
    size_bytes: i32,
    detail: String,
}

#[derive(serde::Deserialize)]
struct GatewayRemoteFilesMessage {
    #[serde(rename = "type")]
    kind: String,
    id: u64,
    state: String,
    #[serde(default)]
    message: String,
    #[serde(default)]
    path: String,
    #[serde(default)]
    entries: Vec<GatewayRemoteFileEntry>,
    #[serde(default)]
    truncated: bool,
    #[serde(default)]
    notice: Option<String>,
    #[serde(rename = "final", default)]
    final_batch: bool,
    #[serde(default)]
    name: String,
    #[serde(default)]
    size: u64,
    #[serde(default)]
    index: u32,
    #[serde(default)]
    data: String,
    #[serde(default)]
    direction: String,
    #[serde(default)]
    transferred: u64,
    #[serde(default)]
    total: Option<u64>,
    #[serde(default)]
    text: String,
}

enum BrowserPendingTransfer {
    Upload {
        file: File,
        parent: String,
        name: String,
        overwrite: bool,
    },
    Download {
        remote_path: String,
    },
}

struct BrowserDownload {
    name: String,
    size: u64,
    next_index: u32,
    total: u64,
    chunks: Vec<Vec<u8>>,
    queue_id: Option<String>,
}

#[derive(serde::Serialize)]
struct AuthenticationResponse<'a> {
    #[serde(rename = "type")]
    kind: &'static str,
    response: &'a str,
}

#[derive(Clone)]
struct BrowserAuthenticationPrompt {
    name: String,
    instructions: String,
    prompt: String,
    echo: bool,
}

struct WebSocketHandlers {
    _open: Closure<dyn FnMut(Event)>,
    _message: Closure<dyn FnMut(MessageEvent)>,
    _close: Closure<dyn FnMut(CloseEvent)>,
    _error: Closure<dyn FnMut(Event)>,
}

struct BrowserTab {
    id: i32,
    session_generation: u64,
    title: String,
    state: BrowserState,
    socket: Option<WebSocket>,
    handlers: Option<WebSocketHandlers>,
    output: VecDeque<Vec<u8>>,
    queued_bytes: usize,
    terminal: TerminalCore,
    authentication: Option<BrowserAuthenticationPrompt>,
    search_query: String,
    previous_state: BrowserState,
    reported_size: Option<(u16, u16)>,
    abort: Option<AbortController>,
    private_session: bool,
    reconnect_details: Option<crate::reconnect::ReconnectDetails>,
    remote_files_supported: bool,
    remote_files_path: String,
    remote_files_entries: Vec<GatewayRemoteFileEntry>,
    remote_files_status: String,
    remote_text_preview_path: String,
    remote_text_preview_content: String,
    remote_text_preview_original: String,
    remote_text_preview_line: u32,
    remote_text_preview_column: u32,
    remote_text_preview_identity: String,
    remote_text_preview_visible: bool,
    remote_files_pending_id: Option<u64>,
    remote_files_next_id: u64,
    remote_files_listing_entries: Vec<GatewayRemoteFileEntry>,
    pending_remote_transfer: Option<BrowserPendingTransfer>,
    remote_download: Option<BrowserDownload>,
    upload_input: Option<HtmlInputElement>,
    upload_handler: Option<Closure<dyn FnMut(Event)>>,
    transfer_queue_endpoint: Option<String>,
    transfer_queue_owner: String,
    transfer_queue_entries: Vec<crate::web_transfer_queue::Entry>,
    transfer_queue_payloads: Vec<(String, Blob)>,
    transfer_queue_ready: bool,
    transfer_queue_loading: bool,
    transfer_queue_active_id: Option<String>,
    transfer_queue_lock_held: bool,
    transfer_queue_operation_pending: bool,
    transfer_queue_status: String,
    transfer_queue_last_renewal: f64,
}

impl BrowserTab {
    fn display_title(&self) -> slint::SharedString {
        let mut title = self.title.clone();
        if self.state == BrowserState::Running && self.terminal.context.boundary() {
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
        title.into()
    }

    fn new(id: i32, title: String, size: (u16, u16), theme: &str) -> Self {
        Self {
            id,
            session_generation: 0,
            title,
            state: BrowserState::Idle,
            socket: None,
            handlers: None,
            output: VecDeque::new(),
            queued_bytes: 0,
            terminal: TerminalCore::new_with_theme(size.0, size.1, theme),
            authentication: None,
            search_query: String::new(),
            previous_state: BrowserState::Idle,
            reported_size: None,
            abort: None,
            private_session: false,
            reconnect_details: None,
            remote_files_supported: false,
            remote_files_path: ".".to_owned(),
            remote_files_entries: Vec::new(),
            remote_files_status: String::new(),
            remote_text_preview_path: String::new(),
            remote_text_preview_content: String::new(),
            remote_text_preview_original: String::new(),
            remote_text_preview_line: 0,
            remote_text_preview_column: 0,
            remote_text_preview_identity: String::new(),
            remote_text_preview_visible: false,
            remote_files_pending_id: None,
            remote_files_next_id: 1,
            remote_files_listing_entries: Vec::new(),
            pending_remote_transfer: None,
            remote_download: None,
            upload_input: None,
            upload_handler: None,
            transfer_queue_endpoint: None,
            transfer_queue_owner: crate::web_transfer_queue::owner(),
            transfer_queue_entries: Vec::new(),
            transfer_queue_payloads: Vec::new(),
            transfer_queue_ready: false,
            transfer_queue_loading: false,
            transfer_queue_active_id: None,
            transfer_queue_lock_held: false,
            transfer_queue_operation_pending: false,
            transfer_queue_status: String::new(),
            transfer_queue_last_renewal: 0.0,
        }
    }

    fn shutdown(&mut self) {
        if self.transfer_queue_lock_held
            && let Some(endpoint) = self.transfer_queue_endpoint.clone()
        {
            let owner = self.transfer_queue_owner.clone();
            spawn_local(async move {
                let _ = crate::web_transfer_queue::release(&endpoint, &owner).await;
            });
        }
        self.transfer_queue_lock_held = false;
        self.transfer_queue_active_id = None;
        self.transfer_queue_operation_pending = false;
        self.transfer_queue_payloads.clear();
        if let Some(controller) = self.abort.take() {
            controller.abort();
        }
        if let Some(socket) = self.socket.take() {
            detach(socket);
        }
        self.handlers.take();
        if let Some(input) = self.upload_input.take() {
            input.set_onchange(None);
            input.remove();
        }
        self.upload_handler.take();
        self.pending_remote_transfer.take();
        self.remote_download.take();
        self.remote_files_pending_id = None;
        self.remote_files_supported = false;
        self.remote_files_entries.clear();
        self.remote_files_listing_entries.clear();
        self.remote_text_preview_visible = false;
        self.remote_text_preview_content.clear();
        self.remote_text_preview_original.clear();
        self.remote_text_preview_line = 0;
        self.remote_text_preview_column = 0;
        self.remote_text_preview_identity.clear();
    }

    fn apply_queued_output(&mut self) {
        while let Some(chunk) = self.output.pop_front() {
            self.queued_bytes = self.queued_bytes.saturating_sub(chunk.len());
            self.terminal.process(&chunk);
        }
    }

    fn reset(&mut self, title: String, state: BrowserState, size: (u16, u16), theme: &str) {
        self.session_generation = self.session_generation.wrapping_add(1);
        self.shutdown();
        self.title = title;
        self.state = state.clone();
        self.previous_state = state;
        self.output.clear();
        self.queued_bytes = 0;
        self.terminal = TerminalCore::new_with_theme(size.0, size.1, theme);
        self.authentication = None;
        self.search_query.clear();
        self.reported_size = None;
        self.private_session = false;
        self.reconnect_details = None;
        self.transfer_queue_endpoint = None;
        self.transfer_queue_owner = crate::web_transfer_queue::owner();
        self.transfer_queue_entries.clear();
        self.transfer_queue_payloads.clear();
        self.transfer_queue_ready = false;
        self.transfer_queue_loading = false;
        self.transfer_queue_operation_pending = false;
        self.transfer_queue_status.clear();
        self.transfer_queue_last_renewal = 0.0;
    }
}

struct BrowserWorkspace {
    tabs: Vec<Rc<RefCell<BrowserTab>>>,
    recently_closed: VecDeque<Rc<RefCell<BrowserTab>>>,
    pane_layout: crate::pane_layout::PaneLayout,
    maximized_layout: Option<crate::pane_layout::PaneLayout>,
    active: usize,
    next_id: i32,
    theme: String,
}

impl BrowserWorkspace {
    fn new(size: (u16, u16), theme: String) -> Self {
        Self {
            tabs: vec![Rc::new(RefCell::new(BrowserTab::new(
                1,
                "No session".to_owned(),
                size,
                &theme,
            )))],
            recently_closed: VecDeque::new(),
            pane_layout: crate::pane_layout::PaneLayout::new(1),
            maximized_layout: None,
            active: 0,
            next_id: 2,
            theme,
        }
    }

    fn active(&self) -> Rc<RefCell<BrowserTab>> {
        Rc::clone(&self.tabs[self.active])
    }

    fn active_id(&self) -> i32 {
        self.tabs[self.active].borrow().id
    }

    fn is_active(&self, tab: &Rc<RefCell<BrowserTab>>) -> bool {
        Rc::ptr_eq(&self.tabs[self.active], tab)
    }

    fn active_index(&self) -> usize {
        self.active
    }

    fn find(&self, id: i32) -> Option<Rc<RefCell<BrowserTab>>> {
        self.tabs.iter().find(|tab| tab.borrow().id == id).cloned()
    }

    fn select(&mut self, id: i32) -> bool {
        let Some(index) = self.tabs.iter().position(|tab| tab.borrow().id == id) else {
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

    fn move_active(&mut self, direction: i32) -> bool {
        workspace_order::move_active(&mut self.tabs, &mut self.active, direction)
    }

    fn set_theme(&mut self, theme: &str) -> anyhow::Result<()> {
        self.theme = theme.to_owned();
        for tab in &self.tabs {
            tab.borrow_mut().terminal.set_theme(theme)?;
        }
        for tab in &self.recently_closed {
            tab.borrow_mut().terminal.set_theme(theme)?;
        }
        Ok(())
    }

    fn allocate_tab_id(&mut self) -> i32 {
        let id = self.next_id;
        self.next_id = self.next_id.saturating_add(1).max(1);
        id
    }

    fn create_tab(&mut self, size: (u16, u16)) {
        self.maximized_layout = None;
        let id = self.allocate_tab_id();
        self.tabs.push(Rc::new(RefCell::new(BrowserTab::new(
            id,
            "New session".to_owned(),
            size,
            &self.theme,
        ))));
        self.active = self.tabs.len() - 1;
        self.pane_layout.show_single(id);
    }

    fn pane_ids(&self) -> Vec<i32> {
        self.pane_layout.pane_ids()
    }

    fn can_split_pane(&self) -> bool {
        match &self.maximized_layout {
            Some(layout) => layout.pane_ids().len() < 4,
            None => self.pane_ids().len() < 4,
        }
    }

    fn pane_placements(&self) -> Vec<(i32, crate::pane_layout::Rect)> {
        self.pane_layout.placements()
    }

    fn pane_dividers(&self) -> Vec<crate::pane_layout::Divider> {
        self.pane_layout.dividers()
    }

    fn adjust_divider(&mut self, id: usize, amount: f32) -> bool {
        self.pane_layout.adjust_divider(id, amount)
    }

    fn layout_template(&self) -> (PaneTemplate, usize) {
        let layout = self.maximized_layout.as_ref().unwrap_or(&self.pane_layout);
        (layout.template(), layout.active_index())
    }

    fn is_pane_maximized(&self) -> bool {
        self.maximized_layout.is_some()
    }

    fn toggle_pane_maximize(&mut self) -> bool {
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

    fn restore_layout(
        &mut self,
        template: &PaneTemplate,
        active_pane: usize,
        size: (u16, u16),
    ) -> bool {
        let count = template.pane_count();
        if !(1..=4).contains(&count) {
            return false;
        }
        let ids = (0..count)
            .map(|_| self.allocate_tab_id())
            .collect::<Vec<_>>();
        let Some(layout) =
            crate::pane_layout::PaneLayout::from_template(template, &ids, active_pane)
        else {
            return false;
        };
        let mut restored = Vec::with_capacity(count);
        for id in &ids {
            restored.push(Rc::new(RefCell::new(BrowserTab::new(
                *id,
                "New session".to_owned(),
                size,
                &self.theme,
            ))));
        }
        self.maximized_layout = None;
        self.tabs.extend(restored);
        self.pane_layout = layout;
        self.active = self
            .tabs
            .iter()
            .position(|tab| tab.borrow().id == self.pane_layout.active_id())
            .unwrap_or(self.active);
        true
    }

    fn split_active(&mut self, size: (u16, u16), orientation: Orientation) -> Option<i32> {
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
        self.tabs.push(Rc::new(RefCell::new(BrowserTab::new(
            id,
            "New session".to_owned(),
            size,
            &self.theme,
        ))));
        self.active = self.tabs.len() - 1;
        Some(id)
    }

    fn focus_pane(&mut self, id: i32) -> bool {
        if !self.pane_layout.focus(id) {
            return false;
        }
        self.select(id)
    }

    fn focus_pane_direction(&mut self, direction: Direction) -> bool {
        if !self.pane_layout.focus_direction(direction) {
            return false;
        }
        self.focus_pane(self.pane_layout.active_id())
    }

    fn adjust_active_pane(&mut self, direction: Direction, amount: f32) -> bool {
        self.pane_layout.adjust_active_split(direction, amount)
    }

    fn equalize_panes(&mut self) -> bool {
        self.pane_layout.equalize()
    }

    fn can_restore_closed_tab(&self) -> bool {
        !self.recently_closed.is_empty()
    }

    fn restore_closed_tab(&mut self) -> bool {
        let Some(tab) = self.recently_closed.pop_front() else {
            return false;
        };
        self.maximized_layout = None;
        self.pane_layout.show_single(tab.borrow().id);
        tab.borrow_mut().reported_size = None;
        self.tabs.push(tab);
        self.active = self.tabs.len() - 1;
        true
    }

    fn close_tab(&mut self, id: i32, size: (u16, u16)) -> bool {
        let Some(index) = self.tabs.iter().position(|tab| tab.borrow().id == id) else {
            return false;
        };
        if let Some(layout) = self.maximized_layout.take() {
            self.pane_layout = layout;
        }
        let tab = self.tabs.remove(index);
        {
            let mut tab_state = tab.borrow_mut();
            tab_state.apply_queued_output();
            if matches!(
                tab_state.state,
                BrowserState::Connecting | BrowserState::Running
            ) {
                tab_state.state = BrowserState::Closed;
                tab_state.previous_state = BrowserState::Closed;
            }
            tab_state.shutdown();
            tab_state.output.clear();
            tab_state.queued_bytes = 0;
        }
        self.recently_closed.push_front(tab);
        self.recently_closed.truncate(MAX_RECENTLY_CLOSED_TABS);
        if self.tabs.is_empty() {
            let id = self.allocate_tab_id();
            self.tabs.push(Rc::new(RefCell::new(BrowserTab::new(
                id,
                "New session".to_owned(),
                size,
                &self.theme,
            ))));
            self.active = 0;
            self.pane_layout.show_single(id);
            return true;
        }
        if self.pane_layout.contains(id) {
            self.pane_layout.close(id);
        }
        if self.active > index {
            self.active -= 1;
        } else if self.active == index {
            self.active = index.min(self.tabs.len() - 1);
        }
        if let Some(index) = self
            .tabs
            .iter()
            .position(|tab| tab.borrow().id == self.pane_layout.active_id())
            && self.pane_layout.contains(self.tabs[index].borrow().id)
        {
            self.active = index;
        }
        true
    }
}

fn detach(socket: WebSocket) {
    socket.set_onopen(None);
    socket.set_onmessage(None);
    socket.set_onclose(None);
    socket.set_onerror(None);
    let _ = socket.close();
}

fn refresh_tabs(window: &MainWindow, workspace: &BrowserWorkspace) {
    let active_id = workspace.active_id();
    let active = workspace.active();
    let active = active.borrow();
    let remote_files_supported =
        active.state == BrowserState::Running && active.remote_files_supported;
    window.set_remote_files_supported(remote_files_supported);
    window.set_remote_file_transfers_supported(remote_files_supported);
    if !remote_files_supported {
        window.set_remote_files_visible(false);
    }
    let tabs: Vec<WorkspaceTab> = workspace
        .tabs
        .iter()
        .map(|tab| {
            let tab = tab.borrow();
            WorkspaceTab {
                id: tab.id,
                title: tab.display_title(),
                active: tab.id == active_id,
                connected: tab.state == BrowserState::Running,
            }
        })
        .collect();
    window.set_workspace_tabs(Rc::new(slint::VecModel::from(tabs)).into());
    window.set_active_workspace_tab_id(active_id);
    {
        let active = workspace.active();
        let tab = active.borrow();
        let connected = tab.state == BrowserState::Running;
        window.set_context_label(if connected {
            tab.terminal.context.label().into()
        } else {
            "".into()
        });
        window.set_privilege_boundary(connected && tab.terminal.context.boundary());
        crate::set_active_session_privacy(window, tab.private_session);
    }
    window.set_active_workspace_tab_index(workspace.active_index() as i32);
    window.set_workspace_can_move_left(workspace.active_index() > 0);
    window.set_workspace_can_move_right(workspace.active_index() + 1 < workspace.tabs.len());
    window.set_workspace_can_restore(workspace.can_restore_closed_tab());
    window.set_workspace_can_split(workspace.can_split_pane());
    refresh_workspace_panes(window, workspace);
}

fn refresh_workspace_panes(window: &MainWindow, workspace: &BrowserWorkspace) {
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
        let Some(tab) = workspace.find(id) else {
            continue;
        };
        let mut tab = tab.borrow_mut();
        let size = crate::pane_terminal_grid(window, rect);
        if tab.terminal.size() != size {
            if let Err(error) = tab.terminal.resize(size.0, size.1, 0, 0) {
                crate::set_status(
                    &window,
                    format!("Terminal pane resize failed: {error}").into(),
                );
                continue;
            }
            tab.reported_size = None;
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
            title: tab.display_title(),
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

fn show_active_tab(window: &MainWindow, tab: &mut BrowserTab) {
    tab.remote_text_preview_visible = false;
    tab.remote_text_preview_content.clear();
    tab.remote_text_preview_original.clear();
    tab.remote_text_preview_line = 0;
    tab.remote_text_preview_column = 0;
    tab.remote_text_preview_identity.clear();
    window.set_session_title(tab.title.clone().into());
    crate::set_active_session_privacy(window, tab.private_session);
    sync_browser_transfer_queue(window, tab);
    window.set_connecting(tab.state == BrowserState::Connecting || tab.authentication.is_some());
    window.set_session_active(tab.state == BrowserState::Running);
    if let Some(prompt) = &tab.authentication {
        window.set_authentication_name(prompt.name.clone().into());
        window.set_authentication_instructions(prompt.instructions.clone().into());
        window.set_authentication_prompt(prompt.prompt.clone().into());
        window.set_authentication_echo(prompt.echo);
        window.set_authentication_response("".into());
        window.set_authentication_prompt_visible(true);
    } else {
        window.set_authentication_prompt_visible(false);
        window.set_authentication_response("".into());
    }
    window.set_history_offset(tab.terminal.history_state().0.min(i32::MAX as usize) as i32);
    window.set_search_query(tab.search_query.clone().into());
    window.set_search_status(crate::translate_status("".into()));
    let remote_files_supported = tab.state == BrowserState::Running && tab.remote_files_supported;
    window.set_remote_files_supported(remote_files_supported);
    window.set_remote_file_transfers_supported(remote_files_supported);
    window.set_remote_files_visible(false);
    window.set_remote_files_rename_review_visible(false);
    window.set_remote_files_path(tab.remote_files_path.clone().into());
    window.set_remote_files_entries(
        Rc::new(slint::VecModel::from(
            tab.remote_files_entries
                .iter()
                .map(|entry| crate::RemoteFileEntry {
                    name: entry.name.clone().into(),
                    path: entry.path.clone().into(),
                    is_directory: entry.is_directory,
                    size_bytes: entry.size_bytes,
                    detail: entry.detail.clone().into(),
                })
                .collect::<Vec<_>>(),
        ))
        .into(),
    );
    window.set_remote_files_status(crate::translate_status(
        tab.remote_files_status.clone().into(),
    ));
    window.set_remote_files_operation_pending(tab.remote_files_pending_id.is_some());
    window.set_remote_files_text_preview_path(tab.remote_text_preview_path.clone().into());
    window.set_remote_files_text_preview_content(tab.remote_text_preview_content.clone().into());
    window.set_remote_files_text_preview_original(tab.remote_text_preview_original.clone().into());
    window.set_remote_files_text_preview_line(tab.remote_text_preview_line as i32);
    window.set_remote_files_text_preview_column(tab.remote_text_preview_column as i32);
    window.set_remote_files_text_preview_identity(tab.remote_text_preview_identity.clone().into());
    window.set_remote_files_text_preview_byte_offset(
        crate::remote_files::text_preview_byte_offset(
            &tab.remote_text_preview_content,
            tab.remote_text_preview_line,
            tab.remote_text_preview_column,
        )
        .unwrap_or(-1),
    );
    window.set_remote_files_text_preview_visible(false);
    window.set_remote_files_text_discard_review_visible(false);
    window.set_remote_files_transfer_review_visible(false);
    if let Err(error) = update_terminal_view(window, &mut tab.terminal) {
        crate::set_status(&window, format!("Terminal render failed: {error}").into());
    }
    window.invoke_dismiss_review();
    web_accessibility::update(window.get_terminal_accessible_text().as_str());
}

fn send_remote_request(
    tab: &mut BrowserTab,
    kind: &str,
    fields: serde_json::Value,
) -> Result<u64, String> {
    if tab.state != BrowserState::Running || !tab.remote_files_supported {
        return Err("Connect through a gateway with remote file support first.".to_owned());
    }
    if tab.remote_files_pending_id.is_some() {
        return Err("Another remote file operation is in progress.".to_owned());
    }
    let id = tab.remote_files_next_id;
    tab.remote_files_next_id = tab.remote_files_next_id.wrapping_add(1).max(1);
    let mut request = match fields {
        serde_json::Value::Object(fields) => fields,
        _ => serde_json::Map::new(),
    };
    request.insert("type".to_owned(), kind.into());
    request.insert("id".to_owned(), id.into());
    let message = serde_json::Value::Object(request).to_string();
    let socket = tab
        .socket
        .as_ref()
        .filter(|socket| socket.ready_state() == WebSocket::OPEN)
        .ok_or_else(|| "The secure gateway connection is unavailable.".to_owned())?;
    socket
        .send_with_str(&message)
        .map_err(|_| "The remote file request could not reach the gateway.".to_owned())?;
    tab.remote_files_pending_id = Some(id);
    tab.remote_files_listing_entries.clear();
    Ok(id)
}

fn browser_transfer_queue_endpoint(
    host: &str,
    port: u16,
    username: &str,
    fingerprint: &str,
) -> String {
    let identity = serde_json::to_vec(&(host, port, username, fingerprint))
        .expect("the browser transfer endpoint is JSON serializable");
    BASE64.encode(identity)
}

fn browser_queue_entries_and_payloads(
    records: Vec<(crate::web_transfer_queue::Entry, Option<Blob>)>,
) -> (Vec<crate::web_transfer_queue::Entry>, Vec<(String, Blob)>) {
    let mut entries = Vec::with_capacity(records.len());
    let mut payloads = Vec::new();
    for (entry, blob) in records {
        if entry.state == "export_pending"
            && let Some(blob) = blob
        {
            payloads.push((entry.id.clone(), blob));
        }
        entries.push(entry);
    }
    (entries, payloads)
}

fn load_browser_transfer_queue(
    tab_ref: Rc<RefCell<BrowserTab>>,
    workspace: Rc<RefCell<BrowserWorkspace>>,
    window: slint::Weak<MainWindow>,
    force: bool,
) {
    let (endpoint, owner) = {
        let mut tab = tab_ref.borrow_mut();
        if tab.private_session
            || tab.transfer_queue_endpoint.is_none()
            || tab.transfer_queue_loading
            || (!force && tab.transfer_queue_ready)
            || tab.transfer_queue_lock_held
        {
            return;
        }
        let endpoint = tab
            .transfer_queue_endpoint
            .clone()
            .expect("checked transfer queue endpoint");
        tab.transfer_queue_loading = true;
        (endpoint, tab.transfer_queue_owner.clone())
    };
    spawn_local(async move {
        let result = crate::web_transfer_queue::list(&endpoint).await;
        let mut other_window_active = false;
        let (mut entries, payloads) = match result {
            Ok(records) => browser_queue_entries_and_payloads(records),
            Err(error) => {
                let mut tab = tab_ref.borrow_mut();
                tab.transfer_queue_loading = false;
                tab.transfer_queue_ready = false;
                tab.transfer_queue_status = error;
                if workspace.borrow().is_active(&tab_ref)
                    && let Some(window) = window.upgrade()
                {
                    sync_browser_transfer_queue(&window, &tab);
                }
                return;
            }
        };
        if entries.iter().any(|entry| entry.state == "transferring") {
            match crate::web_transfer_queue::acquire(&endpoint, &owner).await {
                Ok(true) => {
                    for entry in &mut entries {
                        if entry.state == "transferring" {
                            entry.state = "interrupted".to_owned();
                            entry.error = Some(
                                "The browser closed while this transfer was running.".to_owned(),
                            );
                            if let Err(error) = crate::web_transfer_queue::put_locked(
                                &endpoint, entry, None, &owner,
                            )
                            .await
                            {
                                entry.state = "failed".to_owned();
                                entry.error = Some(error);
                            }
                        }
                    }
                    let _ = crate::web_transfer_queue::release(&endpoint, &owner).await;
                }
                Ok(false) => other_window_active = true,
                Err(error) => {
                    let mut tab = tab_ref.borrow_mut();
                    tab.transfer_queue_loading = false;
                    tab.transfer_queue_ready = false;
                    tab.transfer_queue_status = error;
                    if workspace.borrow().is_active(&tab_ref)
                        && let Some(window) = window.upgrade()
                    {
                        sync_browser_transfer_queue(&window, &tab);
                    }
                    return;
                }
            }
        }
        let mut tab = tab_ref.borrow_mut();
        if tab.transfer_queue_endpoint.as_deref() != Some(endpoint.as_str()) {
            return;
        }
        tab.transfer_queue_entries = entries;
        tab.transfer_queue_payloads = payloads;
        tab.transfer_queue_loading = false;
        tab.transfer_queue_ready = true;
        tab.transfer_queue_status = if other_window_active {
            "Another kwiNG window is using this endpoint's transfer queue. Try again after its transfer finishes.".to_owned()
        } else if tab.transfer_queue_entries.is_empty() {
            String::new()
        } else {
            format!(
                "{} saved browser transfer(s) for this endpoint. Recovered work stays paused until you start it.",
                tab.transfer_queue_entries.len()
            )
        };
        if workspace.borrow().is_active(&tab_ref)
            && let Some(window) = window.upgrade()
        {
            sync_browser_transfer_queue(&window, &tab);
        }
    });
}

fn sync_browser_transfer_queue(window: &MainWindow, tab: &BrowserTab) {
    let supported = tab.transfer_queue_ready && !tab.private_session && tab.remote_files_supported;
    let startable = tab
        .transfer_queue_entries
        .iter()
        .any(|entry| entry.state == "queued")
        && !tab
            .transfer_queue_entries
            .iter()
            .any(|entry| entry.state == "export_pending" || entry.state == "transferring")
        && !tab.transfer_queue_lock_held
        && tab.remote_files_pending_id.is_none()
        && !tab.transfer_queue_operation_pending;
    let items = tab
        .transfer_queue_entries
        .iter()
        .map(|entry| crate::RemoteTransferQueueItem {
            id: entry.id.clone().into(),
            direction: entry.direction.clone().into(),
            remote_path: entry.remote_path.clone().into(),
            local_path: format!("Browser storage · {}", entry.local_name).into(),
            state: entry.state.clone().into(),
            error: entry.error.clone().unwrap_or_default().into(),
            overwrite: entry.overwrite,
        })
        .collect::<Vec<_>>();
    window.set_remote_files_transfer_queue_supported(supported);
    window.set_remote_files_transfer_queue_startable(supported && startable);
    window.set_remote_files_transfer_queue_recovery_available(false);
    window.set_remote_files_transfer_queue_status(crate::translate_status(
        tab.transfer_queue_status.clone().into(),
    ));
    window.set_remote_files_transfer_queue(Rc::new(slint::VecModel::from(items)).into());
}

fn persist_browser_queue_entry(
    tab_ref: Rc<RefCell<BrowserTab>>,
    workspace: Rc<RefCell<BrowserWorkspace>>,
    window: slint::Weak<MainWindow>,
    endpoint: String,
    entry: crate::web_transfer_queue::Entry,
    blob: Option<Blob>,
    start_after_save: bool,
) {
    spawn_local(async move {
        let result = crate::web_transfer_queue::put(&endpoint, &entry, blob.as_ref()).await;
        let mut tab = tab_ref.borrow_mut();
        if tab.transfer_queue_endpoint.as_deref() != Some(endpoint.as_str()) {
            return;
        }
        tab.transfer_queue_operation_pending = false;
        match result {
            Ok(()) => {
                if let Some(saved) = tab
                    .transfer_queue_entries
                    .iter_mut()
                    .find(|saved| saved.id == entry.id)
                {
                    *saved = entry;
                } else {
                    tab.transfer_queue_entries.push(entry);
                }
                tab.transfer_queue_status.clear();
            }
            Err(error) => {
                tab.transfer_queue_status = format!("The transfer was not saved: {error}");
                tab.remote_files_status = tab.transfer_queue_status.clone();
                if workspace.borrow().is_active(&tab_ref)
                    && let Some(window) = window.upgrade()
                {
                    sync_remote_file_panel(&window, &tab);
                }
                return;
            }
        }
        let active = workspace.borrow().is_active(&tab_ref);
        if active && let Some(window) = window.upgrade() {
            sync_remote_file_panel(&window, &tab);
        }
        drop(tab);
        if start_after_save {
            start_browser_transfer_queue(tab_ref, workspace, window);
        }
    });
}

fn release_browser_queue_lock(tab_ref: &Rc<RefCell<BrowserTab>>, endpoint: &str, owner: &str) {
    let endpoint = endpoint.to_owned();
    let owner = owner.to_owned();
    let tab_ref = Rc::clone(tab_ref);
    spawn_local(async move {
        let result = crate::web_transfer_queue::release(&endpoint, &owner).await;
        let mut tab = tab_ref.borrow_mut();
        if tab.transfer_queue_endpoint.as_deref() == Some(endpoint.as_str())
            && tab.transfer_queue_owner == owner
        {
            tab.transfer_queue_lock_held = false;
            if let Err(error) = result {
                tab.transfer_queue_status = error;
            }
        }
    });
}

fn renew_browser_queue_lock(
    tab_ref: &Rc<RefCell<BrowserTab>>,
    workspace: &Rc<RefCell<BrowserWorkspace>>,
    window: slint::Weak<MainWindow>,
) {
    let values = {
        let mut tab = tab_ref.borrow_mut();
        let now = js_sys::Date::now();
        if !tab.transfer_queue_lock_held
            || tab.transfer_queue_active_id.is_none()
            || now - tab.transfer_queue_last_renewal < 20000.0
        {
            None
        } else {
            tab.transfer_queue_last_renewal = now;
            match (
                tab.transfer_queue_endpoint.clone(),
                tab.transfer_queue_active_id.clone(),
            ) {
                (Some(endpoint), Some(id)) => {
                    Some((endpoint, tab.transfer_queue_owner.clone(), id))
                }
                _ => None,
            }
        }
    };
    let Some((endpoint, owner, id)) = values else {
        return;
    };
    let tab_ref = Rc::clone(tab_ref);
    let workspace = Rc::clone(workspace);
    spawn_local(async move {
        let result = crate::web_transfer_queue::renew(&endpoint, &owner).await;
        if result == Ok(true) {
            return;
        }
        finish_browser_queue_transfer(
            tab_ref,
            workspace,
            window,
            endpoint,
            owner,
            id,
            Err(result.err().unwrap_or_else(|| {
                "The browser transfer queue lock expired. Review before retrying.".to_owned()
            })),
        );
    });
}

fn finish_browser_queue_transfer(
    tab_ref: Rc<RefCell<BrowserTab>>,
    workspace: Rc<RefCell<BrowserWorkspace>>,
    window: slint::Weak<MainWindow>,
    endpoint: String,
    owner: String,
    id: String,
    result: Result<(), String>,
) {
    spawn_local(async move {
        let entry = {
            let tab = tab_ref.borrow();
            tab.transfer_queue_entries
                .iter()
                .find(|entry| entry.id == id)
                .cloned()
        };
        let Some(mut entry) = entry else {
            release_browser_queue_lock(&tab_ref, &endpoint, &owner);
            return;
        };
        let succeeded = result.is_ok();
        let saved = if succeeded {
            crate::web_transfer_queue::remove_locked(&endpoint, &id, &owner).await
        } else {
            entry.state = "failed".to_owned();
            entry.error = result.err();
            crate::web_transfer_queue::put_locked(&endpoint, &entry, None, &owner).await
        };
        let mut tab = tab_ref.borrow_mut();
        tab.transfer_queue_active_id = None;
        tab.remote_files_pending_id = None;
        tab.transfer_queue_operation_pending = false;
        if succeeded && saved.is_ok() {
            tab.transfer_queue_entries.retain(|entry| entry.id != id);
            tab.transfer_queue_status.clear();
        } else {
            if succeeded {
                entry.state = "failed".to_owned();
                entry.error = saved.as_ref().err().cloned();
            }
            if let Some(existing) = tab
                .transfer_queue_entries
                .iter_mut()
                .find(|existing| existing.id == id)
            {
                *existing = entry.clone();
            }
            tab.transfer_queue_status = entry
                .error
                .clone()
                .unwrap_or_else(|| "Could not update the saved transfer queue.".to_owned());
        }
        tab.transfer_queue_payloads
            .retain(|(payload_id, _)| payload_id != &id);
        let active = workspace.borrow().is_active(&tab_ref);
        if active && let Some(window) = window.upgrade() {
            tab.remote_files_status = if succeeded && saved.is_ok() {
                "Queued upload finished.".to_owned()
            } else {
                format!(
                    "Transfer failed and remains in the queue: {}",
                    entry.error.as_deref().unwrap_or("queue update failed")
                )
            };
            sync_remote_file_panel(&window, &tab);
        }
        if succeeded && saved.is_ok() {
            drop(tab);
            start_browser_transfer_queue(tab_ref, workspace, window);
        } else {
            tab.transfer_queue_lock_held = false;
            drop(tab);
            let _ = crate::web_transfer_queue::release(&endpoint, &owner).await;
        }
    });
}

fn start_browser_transfer_queue(
    tab_ref: Rc<RefCell<BrowserTab>>,
    workspace: Rc<RefCell<BrowserWorkspace>>,
    window: slint::Weak<MainWindow>,
) {
    let (endpoint, owner, already_locked) = {
        let mut tab = tab_ref.borrow_mut();
        if tab.private_session
            || !tab.transfer_queue_ready
            || tab.remote_files_pending_id.is_some()
            || tab.transfer_queue_active_id.is_some()
            || tab.transfer_queue_operation_pending
        {
            return;
        }
        let Some(endpoint) = tab.transfer_queue_endpoint.clone() else {
            return;
        };
        tab.transfer_queue_operation_pending = true;
        (
            endpoint,
            tab.transfer_queue_owner.clone(),
            tab.transfer_queue_lock_held,
        )
    };
    spawn_local(async move {
        if !already_locked {
            match crate::web_transfer_queue::acquire(&endpoint, &owner).await {
                Ok(true) => {}
                Ok(false) => {
                    let mut tab = tab_ref.borrow_mut();
                    tab.transfer_queue_operation_pending = false;
                    tab.transfer_queue_status =
                        "Another kwiNG window is using this endpoint's transfer queue.".to_owned();
                    if workspace.borrow().is_active(&tab_ref)
                        && let Some(window) = window.upgrade()
                    {
                        sync_remote_file_panel(&window, &tab);
                    }
                    return;
                }
                Err(error) => {
                    let mut tab = tab_ref.borrow_mut();
                    tab.transfer_queue_operation_pending = false;
                    tab.transfer_queue_status = error;
                    if workspace.borrow().is_active(&tab_ref)
                        && let Some(window) = window.upgrade()
                    {
                        sync_remote_file_panel(&window, &tab);
                    }
                    return;
                }
            }
        }
        let listed = crate::web_transfer_queue::list(&endpoint).await;
        let (mut entries, payloads) = match listed {
            Ok(records) => browser_queue_entries_and_payloads(records),
            Err(error) => {
                let _ = crate::web_transfer_queue::release(&endpoint, &owner).await;
                let mut tab = tab_ref.borrow_mut();
                tab.transfer_queue_lock_held = false;
                tab.transfer_queue_operation_pending = false;
                tab.transfer_queue_status = error;
                return;
            }
        };
        let mut changed = false;
        for entry in &mut entries {
            if entry.state == "transferring" {
                entry.state = "interrupted".to_owned();
                entry.error =
                    Some("The browser closed while this transfer was running.".to_owned());
                if let Err(error) =
                    crate::web_transfer_queue::put_locked(&endpoint, entry, None, &owner).await
                {
                    entry.state = "failed".to_owned();
                    entry.error = Some(error);
                }
                changed = true;
            }
        }
        if entries.iter().any(|entry| entry.state == "export_pending") {
            let mut tab = tab_ref.borrow_mut();
            tab.transfer_queue_entries = entries;
            tab.transfer_queue_operation_pending = false;
            tab.transfer_queue_status =
                "Export the completed download before starting more queued transfers.".to_owned();
            tab.transfer_queue_lock_held = false;
            if workspace.borrow().is_active(&tab_ref)
                && let Some(window) = window.upgrade()
            {
                sync_remote_file_panel(&window, &tab);
            }
            drop(tab);
            let _ = crate::web_transfer_queue::release(&endpoint, &owner).await;
            return;
        }
        let next = entries
            .iter()
            .find(|entry| entry.state == "queued")
            .cloned();
        {
            let mut tab = tab_ref.borrow_mut();
            tab.transfer_queue_entries = entries;
            tab.transfer_queue_payloads = payloads;
            tab.transfer_queue_lock_held = true;
            tab.transfer_queue_last_renewal = js_sys::Date::now();
            tab.transfer_queue_status.clear();
            if workspace.borrow().is_active(&tab_ref)
                && let Some(window) = window.upgrade()
            {
                sync_remote_file_panel(&window, &tab);
            }
        }
        let Some(mut entry) = next else {
            release_browser_queue_lock(&tab_ref, &endpoint, &owner);
            return;
        };
        if changed {
            let mut tab = tab_ref.borrow_mut();
            if let Some(existing) = tab
                .transfer_queue_entries
                .iter_mut()
                .find(|existing| existing.id == entry.id)
            {
                entry = existing.clone();
            }
        }
        if entry.direction == "upload" {
            let blob = match crate::web_transfer_queue::blob(&endpoint, &entry.id).await {
                Ok(blob) if blob.size() as u64 == entry.size_bytes => blob,
                Ok(_) => {
                    finish_browser_queue_transfer(
                        tab_ref,
                        workspace,
                        window,
                        endpoint,
                        owner,
                        entry.id,
                        Err("The staged upload size changed. Select the file again.".to_owned()),
                    );
                    return;
                }
                Err(error) => {
                    finish_browser_queue_transfer(
                        tab_ref,
                        workspace,
                        window,
                        endpoint,
                        owner,
                        entry.id,
                        Err(error),
                    );
                    return;
                }
            };
            let Some((parent, name)) = split_remote_file_path(&entry.remote_path) else {
                finish_browser_queue_transfer(
                    tab_ref,
                    workspace,
                    window,
                    endpoint,
                    owner,
                    entry.id,
                    Err("The saved remote upload path is invalid.".to_owned()),
                );
                return;
            };
            entry.state = "transferring".to_owned();
            entry.error = None;
            if let Err(error) =
                crate::web_transfer_queue::put_locked(&endpoint, &entry, None, &owner).await
            {
                finish_browser_queue_transfer(
                    tab_ref,
                    workspace,
                    window,
                    endpoint,
                    owner,
                    entry.id,
                    Err(error),
                );
                return;
            }
            let request = {
                let mut tab = tab_ref.borrow_mut();
                tab.transfer_queue_active_id = Some(entry.id.clone());
                if let Some(existing) = tab
                    .transfer_queue_entries
                    .iter_mut()
                    .find(|existing| existing.id == entry.id)
                {
                    *existing = entry.clone();
                }
                let request = send_remote_request(
                    &mut tab,
                    "remote-upload-start",
                    serde_json::json!({ "parent": parent, "name": name, "overwrite": entry.overwrite }),
                )
                .and_then(|id| {
                    tab.socket
                        .clone()
                        .map(|socket| (id, socket))
                        .ok_or_else(|| "The secure gateway connection is unavailable.".to_owned())
                });
                if request.is_ok() {
                    tab.transfer_queue_operation_pending = false;
                    tab.remote_files_status = "Uploading through the secure gateway…".to_owned();
                    if workspace.borrow().is_active(&tab_ref)
                        && let Some(window) = window.upgrade()
                    {
                        sync_remote_file_panel(&window, &tab);
                    }
                }
                request
            };
            match request {
                Ok((gateway_id, socket)) => {
                    let progress_tab = Rc::clone(&tab_ref);
                    let progress_workspace = Rc::clone(&workspace);
                    let progress_window = window.clone();
                    let progress_endpoint = endpoint.clone();
                    let progress_owner = owner.clone();
                    let queue_id = entry.id.clone();
                    if let Err(error) = send_browser_upload_chunks(
                        socket.clone(),
                        gateway_id,
                        blob,
                        move |completed, total| {
                            let mut tab = progress_tab.borrow_mut();
                            if tab.transfer_queue_active_id.as_deref() != Some(queue_id.as_str()) {
                                return;
                            }
                            tab.remote_files_status = format!(
                                "Uploading through the secure gateway: {completed} of {total} bytes."
                            );
                            let should_renew = js_sys::Date::now() - tab.transfer_queue_last_renewal >= 20000.0;
                            if should_renew { tab.transfer_queue_last_renewal = js_sys::Date::now(); }
                            if progress_workspace.borrow().is_active(&progress_tab)
                                && let Some(window) = progress_window.upgrade()
                            {
                                sync_remote_file_panel(&window, &tab);
                            }
                            drop(tab);
                            if should_renew {
                                let tab_ref = Rc::clone(&progress_tab);
                                let endpoint = progress_endpoint.clone();
                                let owner = progress_owner.clone();
                                spawn_local(async move {
                                    if !crate::web_transfer_queue::renew(&endpoint, &owner).await.unwrap_or(false) {
                                        tab_ref.borrow_mut().transfer_queue_status =
                                            "The browser transfer queue lock expired. Review before retrying.".to_owned();
                                    }
                                });
                            }
                        },
                    )
                    .await
                    {
                        let _ = socket.send_with_str(
                            &serde_json::json!({ "type": "remote-upload-cancel", "id": gateway_id })
                                .to_string(),
                        );
                        finish_browser_queue_transfer(
                            tab_ref,
                            workspace,
                            window,
                            endpoint,
                            owner,
                            entry.id,
                            Err(error),
                        );
                    }
                }
                Err(error) => finish_browser_queue_transfer(
                    tab_ref,
                    workspace,
                    window,
                    endpoint,
                    owner,
                    entry.id,
                    Err(error),
                ),
            }
        } else {
            entry.state = "transferring".to_owned();
            entry.error = None;
            if let Err(error) =
                crate::web_transfer_queue::put_locked(&endpoint, &entry, None, &owner).await
            {
                finish_browser_queue_transfer(
                    tab_ref,
                    workspace,
                    window,
                    endpoint,
                    owner,
                    entry.id,
                    Err(error),
                );
                return;
            }
            let request = {
                let mut tab = tab_ref.borrow_mut();
                tab.transfer_queue_active_id = Some(entry.id.clone());
                if let Some(existing) = tab
                    .transfer_queue_entries
                    .iter_mut()
                    .find(|existing| existing.id == entry.id)
                {
                    *existing = entry.clone();
                }
                let request = send_remote_request(
                    &mut tab,
                    "remote-download",
                    serde_json::json!({ "path": entry.remote_path }),
                );
                if request.is_ok() {
                    tab.transfer_queue_operation_pending = false;
                    tab.remote_files_status = "Downloading through the secure gateway…".to_owned();
                    if workspace.borrow().is_active(&tab_ref)
                        && let Some(window) = window.upgrade()
                    {
                        sync_remote_file_panel(&window, &tab);
                    }
                }
                request
            };
            if let Err(error) = request {
                finish_browser_queue_transfer(
                    tab_ref,
                    workspace,
                    window,
                    endpoint,
                    owner,
                    entry.id,
                    Err(error),
                );
            }
        }
    });
}

fn split_remote_file_path(path: &str) -> Option<(String, String)> {
    let (parent, name) = path.rsplit_once('/')?;
    if name.is_empty() {
        return None;
    }
    Some((
        if parent.is_empty() { "/" } else { parent }.to_owned(),
        name.to_owned(),
    ))
}

fn sync_remote_file_panel(window: &MainWindow, tab: &BrowserTab) {
    let supported = tab.state == BrowserState::Running && tab.remote_files_supported;
    window.set_remote_files_supported(supported);
    window.set_remote_file_transfers_supported(supported);
    if !supported {
        window.set_remote_files_visible(false);
    }
    window.set_remote_files_path(tab.remote_files_path.clone().into());
    window.set_remote_files_entries(
        Rc::new(slint::VecModel::from(
            tab.remote_files_entries
                .iter()
                .map(|entry| crate::RemoteFileEntry {
                    name: entry.name.clone().into(),
                    path: entry.path.clone().into(),
                    is_directory: entry.is_directory,
                    size_bytes: entry.size_bytes,
                    detail: entry.detail.clone().into(),
                })
                .collect::<Vec<_>>(),
        ))
        .into(),
    );
    window.set_remote_files_status(crate::translate_status(
        tab.remote_files_status.clone().into(),
    ));
    window.set_remote_files_operation_pending(
        tab.remote_files_pending_id.is_some() || tab.transfer_queue_operation_pending,
    );
    window.set_remote_files_text_preview_path(tab.remote_text_preview_path.clone().into());
    window.set_remote_files_text_preview_content(tab.remote_text_preview_content.clone().into());
    window.set_remote_files_text_preview_original(tab.remote_text_preview_original.clone().into());
    window.set_remote_files_text_preview_line(tab.remote_text_preview_line as i32);
    window.set_remote_files_text_preview_column(tab.remote_text_preview_column as i32);
    window.set_remote_files_text_preview_byte_offset(
        crate::remote_files::text_preview_byte_offset(
            &tab.remote_text_preview_content,
            tab.remote_text_preview_line,
            tab.remote_text_preview_column,
        )
        .unwrap_or(-1),
    );
    window.set_remote_files_text_preview_visible(supported && tab.remote_text_preview_visible);
    sync_browser_transfer_queue(window, tab);
}

fn receive_remote_files_message(
    tab: &mut BrowserTab,
    message: GatewayRemoteFilesMessage,
) -> Option<String> {
    if message.kind != "remote-files" || tab.remote_files_pending_id != Some(message.id) {
        return None;
    }
    match message.state.as_str() {
        "upload-ready" => None,
        "transfer-progress" => {
            let action = if message.direction == "upload" {
                "Uploading to the remote host"
            } else {
                "Downloading from the remote host"
            };
            tab.remote_files_status = match message.total {
                Some(total) => format!("{action}: {} of {total} bytes.", message.transferred),
                None => format!("{action}: {} bytes.", message.transferred),
            };
            Some(tab.remote_files_status.clone())
        }
        "text-preview" | "text-saved" => {
            match crate::remote_files::decode_text_preview(message.text.as_bytes()) {
                Ok(text) => {
                    tab.remote_text_preview_path = message.path;
                    tab.remote_text_preview_content = text.clone();
                    tab.remote_text_preview_original = text;
                    tab.remote_text_preview_visible = true;
                    tab.remote_files_status = if message.state == "text-saved" {
                        "Remote text file saved.".to_owned()
                    } else {
                        "Remote text preview loaded.".to_owned()
                    };
                }
                Err(error) => {
                    tab.remote_files_status = error.to_owned();
                }
            }
            tab.remote_files_pending_id = None;
            Some(tab.remote_files_status.clone())
        }
        "listing" => {
            tab.remote_files_listing_entries.extend(message.entries);
            if !message.final_batch {
                return None;
            }
            tab.remote_files_entries = std::mem::take(&mut tab.remote_files_listing_entries);
            tab.remote_files_path = message.path;
            tab.remote_files_pending_id = None;
            tab.pending_remote_transfer = None;
            tab.remote_files_status = if let Some(notice) = message.notice {
                format!(
                    "{notice} {} remote entries.",
                    tab.remote_files_entries.len()
                )
            } else if message.truncated {
                format!(
                    "Showing the first {} entries. Narrow the directory for more results.",
                    tab.remote_files_entries.len()
                )
            } else {
                format!("{} remote entries.", tab.remote_files_entries.len())
            };
            Some(tab.remote_files_status.clone())
        }
        "error" => {
            tab.remote_files_pending_id = None;
            tab.remote_download = None;
            tab.pending_remote_transfer = None;
            tab.remote_files_status = if message.message.is_empty() {
                "The remote file operation failed.".to_owned()
            } else {
                message.message
            };
            Some(tab.remote_files_status.clone())
        }
        "download-start" => {
            if message.size > crate::remote_files::MAX_REMOTE_TRANSFER_BYTES {
                tab.remote_download = None;
                tab.remote_files_pending_id = None;
                tab.remote_files_status =
                    "Remote file transfers are limited to 64 MiB per file.".to_owned();
            } else {
                tab.remote_download = Some(BrowserDownload {
                    name: message.name,
                    size: message.size,
                    next_index: 0,
                    total: 0,
                    chunks: Vec::new(),
                    queue_id: tab.transfer_queue_active_id.clone(),
                });
                tab.remote_files_status =
                    format!("Receiving the remote file: 0 of {} bytes.", message.size);
            }
            Some(tab.remote_files_status.clone())
        }
        "download-chunk" => {
            let Some(download) = tab.remote_download.as_mut() else {
                return None;
            };
            let bytes = match BASE64.decode(message.data) {
                Ok(bytes)
                    if message.index == download.next_index
                        && !bytes.is_empty()
                        && bytes.len() <= 32 * 1024
                        && download.total.saturating_add(bytes.len() as u64) <= download.size =>
                {
                    bytes
                }
                _ => {
                    tab.remote_download = None;
                    tab.remote_files_pending_id = None;
                    tab.remote_files_status =
                        "The gateway sent an invalid download chunk.".to_owned();
                    return Some(tab.remote_files_status.clone());
                }
            };
            let previous_total = download.total;
            download.total += bytes.len() as u64;
            download.next_index = download.next_index.saturating_add(1);
            download.chunks.push(bytes);
            if download.total == download.size
                || download.total / (1024 * 1024) > previous_total / (1024 * 1024)
            {
                tab.remote_files_status = format!(
                    "Receiving the remote file: {} of {} bytes.",
                    download.total, download.size
                );
                Some(tab.remote_files_status.clone())
            } else {
                None
            }
        }
        "download-complete" => {
            let Some(download) = tab.remote_download.take() else {
                tab.remote_files_pending_id = None;
                tab.remote_files_status =
                    "The gateway closed the download before it completed.".to_owned();
                return Some(tab.remote_files_status.clone());
            };
            tab.remote_files_pending_id = None;
            tab.remote_files_status = if download.total != download.size {
                "The downloaded file did not match its advertised size.".to_owned()
            } else {
                match save_browser_download(&download.name, &download.chunks) {
                    Ok(()) => format!("Downloaded {} through the browser.", download.name),
                    Err(error) => {
                        format!("The download finished, but the browser could not save it: {error}")
                    }
                }
            };
            Some(tab.remote_files_status.clone())
        }
        _ => None,
    }
}

fn handle_browser_remote_file_message(
    tab_ref: Rc<RefCell<BrowserTab>>,
    workspace: Rc<RefCell<BrowserWorkspace>>,
    window: slint::Weak<MainWindow>,
    message: GatewayRemoteFilesMessage,
) {
    let state = message.state.clone();
    if !matches!(state.as_str(), "listing" | "error" | "download-complete") {
        renew_browser_queue_lock(&tab_ref, &workspace, window.clone());
    }
    let queued_download = {
        let mut tab = tab_ref.borrow_mut();
        if message.kind != "remote-files" || tab.remote_files_pending_id != Some(message.id) {
            return;
        }
        if state == "download-complete"
            && let Some(download) = tab.remote_download.as_ref()
            && let Some(queue_id) = download.queue_id.clone()
        {
            let download = tab.remote_download.take().expect("download was present");
            tab.remote_files_pending_id = None;
            let entry = tab
                .transfer_queue_entries
                .iter()
                .find(|entry| entry.id == queue_id)
                .cloned();
            match (entry, download.total == download.size) {
                (Some(entry), true) => Some((entry, download)),
                (Some(entry), false) => {
                    tab.transfer_queue_active_id = None;
                    tab.remote_files_status =
                        "The downloaded file did not match its advertised size.".to_owned();
                    Some((entry, download))
                }
                (None, _) => {
                    tab.remote_files_status =
                        "The queued download is missing from browser storage.".to_owned();
                    None
                }
            }
        } else {
            None
        }
    };
    if let Some((mut entry, download)) = queued_download {
        let blob = if download.total == download.size {
            let parts = js_sys::Array::new();
            for chunk in &download.chunks {
                parts.push(&js_sys::Uint8Array::from(chunk.as_slice()));
            }
            web_sys::Blob::new_with_u8_array_sequence(&parts)
                .map_err(|_| "Could not assemble the downloaded file.".to_owned())
        } else {
            Err("The downloaded file did not match its advertised size.".to_owned())
        };
        let Some((endpoint, owner)) = ({
            let tab = tab_ref.borrow();
            tab.transfer_queue_endpoint
                .clone()
                .map(|endpoint| (endpoint, tab.transfer_queue_owner.clone()))
        }) else {
            return;
        };
        match blob {
            Ok(blob) => {
                entry.state = "export_pending".to_owned();
                entry.error = None;
                entry.size_bytes = download.total;
                spawn_local(async move {
                    let saved = crate::web_transfer_queue::put_locked(
                        &endpoint,
                        &entry,
                        Some(&blob),
                        &owner,
                    )
                    .await;
                    let mut tab = tab_ref.borrow_mut();
                    tab.transfer_queue_active_id = None;
                    tab.remote_files_status = match &saved {
                        Ok(()) => {
                            "Download finished. Choose Export to save it from browser storage."
                                .to_owned()
                        }
                        Err(error) => {
                            format!("The download could not be saved in browser storage: {error}")
                        }
                    };
                    if saved.is_ok() {
                        if let Some(existing) = tab
                            .transfer_queue_entries
                            .iter_mut()
                            .find(|existing| existing.id == entry.id)
                        {
                            *existing = entry.clone();
                        }
                        tab.transfer_queue_payloads
                            .retain(|(payload_id, _)| payload_id != &entry.id);
                        tab.transfer_queue_payloads
                            .push((entry.id.clone(), blob.clone()));
                    } else if let Some(existing) = tab
                        .transfer_queue_entries
                        .iter_mut()
                        .find(|existing| existing.id == entry.id)
                    {
                        existing.state = "failed".to_owned();
                        existing.error = saved.err();
                    }
                    tab.transfer_queue_lock_held = false;
                    if workspace.borrow().is_active(&tab_ref)
                        && let Some(window) = window.upgrade()
                    {
                        sync_remote_file_panel(&window, &tab);
                    }
                    drop(tab);
                    let _ = crate::web_transfer_queue::release(&endpoint, &owner).await;
                });
            }
            Err(error) => finish_browser_queue_transfer(
                tab_ref,
                workspace,
                window,
                endpoint,
                owner,
                entry.id,
                Err(error),
            ),
        }
        return;
    }

    let (status, completion) = {
        let mut tab = tab_ref.borrow_mut();
        let status = receive_remote_files_message(&mut tab, message);
        let completion =
            if tab.remote_files_pending_id.is_none() && tab.transfer_queue_active_id.is_some() {
                tab.transfer_queue_active_id.take().map(|id| {
                    let result = if state == "listing" {
                        Ok(())
                    } else {
                        Err(tab.remote_files_status.clone())
                    };
                    (id, result)
                })
            } else {
                None
            };
        (status, completion)
    };
    if let Some((id, result)) = completion {
        let pair = {
            let tab = tab_ref.borrow();
            tab.transfer_queue_endpoint
                .clone()
                .map(|endpoint| (endpoint, tab.transfer_queue_owner.clone()))
        };
        if let Some((endpoint, owner)) = pair {
            finish_browser_queue_transfer(
                Rc::clone(&tab_ref),
                Rc::clone(&workspace),
                window.clone(),
                endpoint,
                owner,
                id,
                result,
            );
        }
    }
    if let Some(status) = status
        && workspace.borrow().active_id() == tab_ref.borrow().id
        && let Some(window) = window.upgrade()
    {
        let tab = tab_ref.borrow();
        sync_remote_file_panel(&window, &tab);
        window.set_remote_files_status(crate::translate_status(status.into()));
        if tab.remote_files_pending_id.is_none() {
            window.set_remote_files_transfer_review_visible(false);
            window.set_remote_files_transfer_kind("".into());
        }
    }
}

fn save_browser_download(name: &str, chunks: &[Vec<u8>]) -> Result<(), String> {
    let parts = js_sys::Array::new();
    for chunk in chunks {
        parts.push(&js_sys::Uint8Array::from(chunk.as_slice()));
    }
    let blob = web_sys::Blob::new_with_u8_array_sequence(&parts)
        .map_err(|_| "Could not assemble the downloaded file.".to_owned())?;
    save_browser_download_blob(name, &blob)
}

fn save_browser_download_blob(name: &str, blob: &Blob) -> Result<(), String> {
    let window = web_sys::window().ok_or_else(|| "Browser window is unavailable.".to_owned())?;
    let document = window
        .document()
        .ok_or_else(|| "Browser document is unavailable.".to_owned())?;
    let url = Url::create_object_url_with_blob(&blob)
        .map_err(|_| "Could not create a browser download URL.".to_owned())?;
    let anchor = document
        .create_element("a")
        .map_err(|_| "Could not prepare the browser download.".to_owned())?
        .dyn_into::<web_sys::HtmlAnchorElement>()
        .map_err(|_| "Could not prepare the browser download.".to_owned())?;
    anchor.set_href(&url);
    anchor.set_download(name);
    anchor.set_hidden(true);
    let body = document
        .body()
        .ok_or_else(|| "Browser document has no body.".to_owned())?;
    body.append_child(&anchor)
        .map_err(|_| "Could not prepare the browser download.".to_owned())?;
    anchor.click();
    anchor.remove();
    let revoke_url = url.clone();
    let callback = Closure::once_into_js(move || {
        let _ = Url::revoke_object_url(&revoke_url);
    });
    let _ = window
        .set_timeout_with_callback_and_timeout_and_arguments_0(callback.unchecked_ref(), 1_000);
    Ok(())
}

fn request_browser_remote_directory(tab: &mut BrowserTab, path: &str) -> Result<(), String> {
    let path = crate::remote_files::validate_requested_path(path)
        .map_err(str::to_owned)?
        .to_owned();
    send_remote_request(tab, "remote-list", serde_json::json!({ "path": path }))?;
    tab.remote_files_status = "Loading remote directory…".to_owned();
    Ok(())
}

fn request_browser_remote_text_preview(
    tab: &mut BrowserTab,
    path: &str,
    line: u32,
    column: u32,
) -> Result<(), String> {
    let path = crate::remote_files::validate_preview_path(path)
        .map_err(str::to_owned)?
        .to_owned();
    send_remote_request(tab, "remote-preview", serde_json::json!({ "path": path }))?;
    tab.remote_text_preview_path = path;
    tab.remote_text_preview_content.clear();
    tab.remote_text_preview_original.clear();
    tab.remote_text_preview_line = line;
    tab.remote_text_preview_column = column;
    tab.remote_text_preview_identity = tab
        .reconnect_details
        .as_ref()
        .map(crate::reconnect::ReconnectDetails::remote_preview_identity)
        .unwrap_or_default();
    tab.remote_text_preview_visible = false;
    tab.remote_files_status = "Loading remote text preview…".to_owned();
    Ok(())
}

fn open_browser_upload_picker(
    tab_ref: &Rc<RefCell<BrowserTab>>,
    workspace: &Rc<RefCell<BrowserWorkspace>>,
    window: &MainWindow,
) -> Result<(), String> {
    let document = web_sys::window()
        .and_then(|window| window.document())
        .ok_or_else(|| "Browser document is unavailable.".to_owned())?;
    let input = document
        .create_element("input")
        .map_err(|_| "Could not open the browser file picker.".to_owned())?
        .dyn_into::<HtmlInputElement>()
        .map_err(|_| "Could not open the browser file picker.".to_owned())?;
    input.set_type("file");
    input.set_hidden(true);
    let body = document
        .body()
        .ok_or_else(|| "Browser document has no body.".to_owned())?;
    body.append_child(&input)
        .map_err(|_| "Could not open the browser file picker.".to_owned())?;

    let tab_id = tab_ref.borrow().id;
    let parent = window.get_remote_files_path().to_string();
    let weak_tab = Rc::downgrade(tab_ref);
    let weak_workspace = Rc::downgrade(workspace);
    let weak_window = window.as_weak();
    let picker_input = input.clone();
    let handler = Closure::<dyn FnMut(Event)>::new(move |_| {
        let Some(file) = picker_input.files().and_then(|files| files.get(0)) else {
            return;
        };
        let Some(tab_ref) = weak_tab.upgrade() else {
            return;
        };
        let Some(workspace) = weak_workspace.upgrade() else {
            return;
        };
        let Some(window) = weak_window.upgrade() else {
            return;
        };
        if workspace.borrow().active_id() != tab_id || !window.get_remote_files_visible() {
            return;
        }
        if file.size() > crate::remote_files::MAX_REMOTE_TRANSFER_BYTES as f64 {
            window.set_remote_files_status(crate::translate_status(
                "Remote file transfers are limited to 64 MiB per file.".into(),
            ));
            return;
        }
        let name = match crate::remote_files::validate_new_directory_name(&file.name()) {
            Ok(name) => name.to_owned(),
            Err(error) => {
                window.set_remote_files_status(crate::translate_status(error.into()));
                return;
            }
        };
        if crate::remote_files::entry_from_wire(&parent, &name, false, None).is_none() {
            window.set_remote_files_status(crate::translate_status(
                "The remote file name or path is too long.".into(),
            ));
            return;
        }
        let mut tab = tab_ref.borrow_mut();
        let existing = tab
            .remote_files_entries
            .iter()
            .find(|entry| entry.name == name);
        if existing.is_some_and(|entry| entry.is_directory) {
            window.set_remote_files_status(crate::translate_status(
                "A remote folder already uses this name. Choose another local file name.".into(),
            ));
            return;
        }
        let overwrite = existing.is_some();
        tab.pending_remote_transfer = Some(BrowserPendingTransfer::Upload {
            file,
            parent: parent.clone(),
            name: name.clone(),
            overwrite,
        });
        window.set_remote_files_transfer_kind("upload".into());
        window.set_remote_files_transfer_remote_path(
            crate::remote_files::entry_from_wire(&parent, &name, false, None)
                .map(|entry| entry.path)
                .unwrap_or_default(),
        );
        window.set_remote_files_transfer_local_path("Selected in the browser".into());
        window.set_remote_files_transfer_overwrite(overwrite);
        window.set_remote_files_transfer_review_visible(true);
        window.set_remote_files_operation_pending(true);
    });
    input.set_onchange(Some(handler.as_ref().unchecked_ref()));
    {
        let mut tab = tab_ref.borrow_mut();
        if let Some(previous) = tab.upload_input.take() {
            previous.set_onchange(None);
            previous.remove();
        }
        tab.upload_handler.take();
        tab.upload_input = Some(input.clone());
        tab.upload_handler = Some(handler);
    }
    input.click();
    Ok(())
}

async fn send_browser_upload_chunks<F>(
    socket: WebSocket,
    id: u64,
    file: Blob,
    mut report_progress: F,
) -> Result<(), String>
where
    F: FnMut(u64, u64),
{
    let size = file.size();
    let mut offset = 0.0;
    let mut reported_megabyte = 0.0;
    while offset < size {
        let end = (offset + 32.0 * 1024.0).min(size);
        let blob = file
            .slice_with_f64_and_f64(offset, end)
            .map_err(|_| "Could not read the selected browser file.".to_owned())?;
        let value = JsFuture::from(blob.array_buffer())
            .await
            .map_err(|_| "Could not read the selected browser file.".to_owned())?;
        let bytes = js_sys::Uint8Array::new(&value).to_vec();
        let message = serde_json::json!({
            "type": "remote-upload-chunk",
            "id": id,
            "data": BASE64.encode(bytes),
        })
        .to_string();
        socket
            .send_with_str(&message)
            .map_err(|_| "The browser upload could not reach the gateway.".to_owned())?;
        offset = end;
        wait_for_websocket_capacity(&socket).await?;
        if offset == size || offset - reported_megabyte >= 1024.0 * 1024.0 {
            report_progress(offset as u64, size as u64);
            reported_megabyte = offset;
        }
    }
    if size == 0.0 {
        report_progress(0, 0);
    }
    socket
        .send_with_str(&serde_json::json!({ "type": "remote-upload-finish", "id": id }).to_string())
        .map_err(|_| "The browser upload could not finish at the gateway.".to_owned())
}

async fn wait_for_websocket_capacity(socket: &WebSocket) -> Result<(), String> {
    while socket.buffered_amount() > 1024 * 1024 {
        let window =
            web_sys::window().ok_or_else(|| "Browser window is unavailable.".to_owned())?;
        let promise = Promise::new(&mut |resolve, _reject| {
            let resolver = resolve.clone();
            let callback = Closure::once_into_js(move || {
                let _ = resolver.call0(&wasm_bindgen::JsValue::UNDEFINED);
            });
            if window
                .set_timeout_with_callback_and_timeout_and_arguments_0(callback.unchecked_ref(), 10)
                .is_err()
            {
                let _ = resolve.call0(&wasm_bindgen::JsValue::UNDEFINED);
            }
        });
        JsFuture::from(promise)
            .await
            .map_err(|_| "Could not wait for the browser upload queue.".to_owned())?;
    }
    Ok(())
}

pub fn run(window: &MainWindow) -> slint::Timer {
    web_accessibility::install_review_close(window);
    web_accessibility::install_connection_events(window);

    let workspace = Rc::new(RefCell::new(BrowserWorkspace::new(
        terminal_grid(window),
        window.get_theme_name().to_string(),
    )));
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
        let active = workspace.active();
        if let Err(error) = update_terminal_view(&window, &mut active.borrow_mut().terminal) {
            crate::set_status(
                &window,
                format!("Could not redraw terminal theme: {error}").into(),
            );
        }
    });
    let search_request = Rc::new(RefCell::new(None::<(String, bool)>));
    let pending_close_tab = Rc::new(RefCell::new(None::<i32>));
    window.set_workspace_tabs_supported(true);
    window.set_session_title("No session".into());

    let remote_open_workspace = Rc::clone(&workspace);
    let remote_open_window = window.as_weak();
    window.on_open_remote_files(move || {
        let Some(window) = remote_open_window.upgrade() else {
            return;
        };
        let tab_ref = remote_open_workspace.borrow().active();
        let mut tab = tab_ref.borrow_mut();
        if tab.state != BrowserState::Running || !tab.remote_files_supported {
            crate::set_status(
                &window,
                "Connect through a gateway with remote file support first.".into(),
            );
            return;
        }
        window.set_remote_files_visible(true);
        if let Err(error) = request_browser_remote_directory(&mut tab, ".") {
            tab.remote_files_status = error;
        }
        sync_remote_file_panel(&window, &tab);
    });

    let remote_browse_workspace = Rc::clone(&workspace);
    let remote_browse_window = window.as_weak();
    window.on_request_remote_files_directory(move |path| {
        let Some(window) = remote_browse_window.upgrade() else {
            return;
        };
        if !window.get_remote_files_visible() {
            return;
        }
        let tab_ref = remote_browse_workspace.borrow().active();
        let mut tab = tab_ref.borrow_mut();
        if let Err(error) = request_browser_remote_directory(&mut tab, path.as_str()) {
            tab.remote_files_status = error;
        }
        sync_remote_file_panel(&window, &tab);
    });

    let remote_parent_workspace = Rc::clone(&workspace);
    let remote_parent_window = window.as_weak();
    window.on_request_remote_files_parent(move || {
        let Some(window) = remote_parent_window.upgrade() else {
            return;
        };
        let tab_ref = remote_parent_workspace.borrow().active();
        let parent =
            crate::remote_files::parent_directory(&tab_ref.borrow().remote_files_path).to_owned();
        let mut tab = tab_ref.borrow_mut();
        if let Err(error) = request_browser_remote_directory(&mut tab, &parent) {
            tab.remote_files_status = error;
        }
        sync_remote_file_panel(&window, &tab);
    });

    let remote_create_workspace = Rc::clone(&workspace);
    let remote_create_window = window.as_weak();
    window.on_request_remote_files_create_directory(move |name| {
        let Some(window) = remote_create_window.upgrade() else {
            return;
        };
        let tab_ref = remote_create_workspace.borrow().active();
        let mut tab = tab_ref.borrow_mut();
        let parent = window.get_remote_files_path().to_string();
        let name = match crate::remote_files::validate_new_directory_name(name.as_str()) {
            Ok(name) => name.to_owned(),
            Err(error) => {
                tab.remote_files_status = error.to_owned();
                sync_remote_file_panel(&window, &tab);
                return;
            }
        };
        if crate::remote_files::entry_from_wire(&parent, &name, true, None).is_none() {
            tab.remote_files_status = "The remote folder name or path is too long.".to_owned();
        } else if let Err(error) = send_remote_request(
            &mut tab,
            "remote-mkdir",
            serde_json::json!({ "parent": parent, "name": name }),
        ) {
            tab.remote_files_status = error;
        } else {
            tab.remote_files_status = "Creating remote folder…".to_owned();
        }
        sync_remote_file_panel(&window, &tab);
    });

    let remote_rename_workspace = Rc::clone(&workspace);
    let remote_rename_window = window.as_weak();
    window.on_request_remote_files_rename(move |path, name, is_directory| {
        let Some(window) = remote_rename_window.upgrade() else {
            return;
        };
        let tab_ref = remote_rename_workspace.borrow().active();
        let mut tab = tab_ref.borrow_mut();
        let path = match crate::remote_files::validate_renamable_path(path.as_str()) {
            Ok(path) => path.to_owned(),
            Err(error) => {
                tab.remote_files_status = error.to_owned();
                window.set_remote_files_rename_review_visible(false);
                sync_remote_file_panel(&window, &tab);
                return;
            }
        };
        let name = match crate::remote_files::validate_new_entry_name(name.as_str()) {
            Ok(name) => name.to_owned(),
            Err(error) => {
                tab.remote_files_status = error.to_owned();
                window.set_remote_files_rename_review_visible(false);
                sync_remote_file_panel(&window, &tab);
                return;
            }
        };
        if crate::remote_files::renamed_entry_path(path.as_str(), name.as_str(), is_directory)
            .is_err()
        {
            tab.remote_files_status =
                "The new remote file name or path is too long or invalid.".to_owned();
        } else if let Err(error) = send_remote_request(
            &mut tab,
            "remote-rename",
            serde_json::json!({ "path": path, "name": name, "is_directory": is_directory }),
        ) {
            tab.remote_files_status = error;
        } else {
            tab.remote_files_status = "Renaming the reviewed remote item…".to_owned();
        }
        window.set_remote_files_rename_review_visible(false);
        sync_remote_file_panel(&window, &tab);
    });

    let remote_delete_workspace = Rc::clone(&workspace);
    let remote_delete_window = window.as_weak();
    window.on_request_remote_files_delete(move |path, is_directory| {
        let Some(window) = remote_delete_window.upgrade() else {
            return;
        };
        let tab_ref = remote_delete_workspace.borrow().active();
        let mut tab = tab_ref.borrow_mut();
        let path = match crate::remote_files::validate_deletable_path(path.as_str()) {
            Ok(path) => path.to_owned(),
            Err(error) => {
                tab.remote_files_status = error.to_owned();
                sync_remote_file_panel(&window, &tab);
                return;
            }
        };
        if let Err(error) = send_remote_request(
            &mut tab,
            "remote-delete",
            serde_json::json!({ "path": path, "is_directory": is_directory }),
        ) {
            tab.remote_files_status = error;
        } else {
            tab.remote_files_status = "Deleting the reviewed remote item…".to_owned();
        }
        window.set_remote_files_delete_review_visible(false);
        sync_remote_file_panel(&window, &tab);
    });

    let remote_preview_workspace = Rc::clone(&workspace);
    let remote_preview_window = window.as_weak();
    window.on_preview_remote_file(move |path| {
        let Some(window) = remote_preview_window.upgrade() else {
            return;
        };
        let tab_ref = remote_preview_workspace.borrow().active();
        let mut tab = tab_ref.borrow_mut();
        match request_browser_remote_text_preview(&mut tab, path.as_str(), 0, 0) {
            Ok(_) => {
                window.set_remote_files_visible(true);
            }
            Err(error) => tab.remote_files_status = error,
        }
        sync_remote_file_panel(&window, &tab);
    });

    let remote_text_save_workspace = Rc::clone(&workspace);
    let remote_text_save_window = window.as_weak();
    window.on_save_remote_text_preview(move |path, text| {
        let Some(window) = remote_text_save_window.upgrade() else {
            return;
        };
        let path = match crate::remote_files::validate_deletable_path(path.as_str()) {
            Ok(path) => path.to_owned(),
            Err(error) => {
                window.set_remote_files_status(crate::translate_status(error.into()));
                return;
            }
        };
        let text = text.to_string();
        if let Err(error) = crate::remote_files::decode_text_preview(text.as_bytes()) {
            window.set_remote_files_status(crate::translate_status(error.into()));
            return;
        }
        let tab_ref = remote_text_save_workspace.borrow().active();
        let mut tab = tab_ref.borrow_mut();
        match send_remote_request(
            &mut tab,
            "remote-text-save",
            serde_json::json!({ "path": path, "text": text }),
        ) {
            Ok(_) => tab.remote_files_status = "Saving the remote text file…".to_owned(),
            Err(error) => tab.remote_files_status = error,
        }
        sync_remote_file_panel(&window, &tab);
    });

    let remote_preview_close_workspace = Rc::clone(&workspace);
    let remote_preview_close_window = window.as_weak();
    window.on_close_remote_file_preview(move || {
        let Some(window) = remote_preview_close_window.upgrade() else {
            return;
        };
        let tab_ref = remote_preview_close_workspace.borrow().active();
        let mut tab = tab_ref.borrow_mut();
        tab.remote_text_preview_visible = false;
        tab.remote_text_preview_content.clear();
        tab.remote_text_preview_original.clear();
        tab.remote_text_preview_line = 0;
        tab.remote_text_preview_column = 0;
        tab.remote_text_preview_identity.clear();
        window.set_remote_files_text_discard_review_visible(false);
        sync_remote_file_panel(&window, &tab);
    });

    let remote_upload_workspace = Rc::clone(&workspace);
    let remote_upload_window = window.as_weak();
    window.on_request_remote_file_upload(move || {
        let Some(window) = remote_upload_window.upgrade() else {
            return;
        };
        let tab_ref = remote_upload_workspace.borrow().active();
        if let Err(error) = open_browser_upload_picker(&tab_ref, &remote_upload_workspace, &window)
        {
            window.set_remote_files_status(crate::translate_status(error.into()));
        }
    });

    let remote_download_workspace = Rc::clone(&workspace);
    let remote_download_window = window.as_weak();
    window.on_request_remote_file_download(move |remote_path, _name| {
        let Some(window) = remote_download_window.upgrade() else {
            return;
        };
        let remote_path = match crate::remote_files::validate_deletable_path(remote_path.as_str()) {
            Ok(path) => path.to_owned(),
            Err(error) => {
                window.set_remote_files_status(crate::translate_status(error.into()));
                return;
            }
        };
        let tab_ref = remote_download_workspace.borrow().active();
        let mut tab = tab_ref.borrow_mut();
        if let Some(entry) = tab
            .remote_files_entries
            .iter()
            .find(|entry| entry.path == remote_path)
        {
            if entry.is_directory {
                window.set_remote_files_status(crate::translate_status(
                    "Only regular remote files can be downloaded.".into(),
                ));
                return;
            }
            if entry.size_bytes >= 0
                && entry.size_bytes as u64 > crate::remote_files::MAX_REMOTE_TRANSFER_BYTES
            {
                window.set_remote_files_status(crate::translate_status(
                    "Remote file transfers are limited to 64 MiB per file.".into(),
                ));
                return;
            }
        }
        tab.pending_remote_transfer = Some(BrowserPendingTransfer::Download {
            remote_path: remote_path.clone(),
        });
        window.set_remote_files_transfer_kind("download".into());
        window.set_remote_files_transfer_remote_path(remote_path.into());
        window.set_remote_files_transfer_local_path("Browser download".into());
        window.set_remote_files_transfer_overwrite(false);
        window.set_remote_files_transfer_review_visible(true);
        window.set_remote_files_operation_pending(true);
        window.set_remote_files_status(crate::translate_status(
            "Review the remote download.".into(),
        ));
    });

    let remote_transfer_workspace = Rc::clone(&workspace);
    let remote_transfer_window = window.as_weak();
    window.on_confirm_remote_file_transfer(move || {
        let Some(window) = remote_transfer_window.upgrade() else {
            return;
        };
        let tab_ref = remote_transfer_workspace.borrow().active();
        let transfer = tab_ref.borrow_mut().pending_remote_transfer.take();
        let Some(transfer) = transfer else {
            window.set_remote_files_transfer_review_visible(false);
            window.set_remote_files_operation_pending(false);
            window.set_remote_files_status(crate::translate_status(
                "The pending file transfer expired.".into(),
            ));
            return;
        };
        let queue_item = {
            let mut tab = tab_ref.borrow_mut();
            if tab.private_session || !tab.transfer_queue_ready {
                None
            } else {
                if let Some(endpoint) = tab.transfer_queue_endpoint.clone() {
                    match &transfer {
                        BrowserPendingTransfer::Upload {
                            file,
                            parent,
                            name,
                            overwrite,
                        } => {
                            let remote_path = if parent == "." {
                                name.clone()
                            } else if parent == "/" {
                                format!("/{name}")
                            } else {
                                format!("{parent}/{name}")
                            };
                            let entry = crate::web_transfer_queue::Entry {
                                id: format!("q{}", crate::web_transfer_queue::owner()),
                                direction: "upload".to_owned(),
                                remote_path,
                                local_name: name.clone(),
                                overwrite: *overwrite,
                                size_bytes: file.size() as u64,
                                state: "queued".to_owned(),
                                error: None,
                            };
                            let blob = file.clone().unchecked_into::<Blob>();
                            tab.transfer_queue_operation_pending = true;
                            Some((endpoint, entry, Some(blob)))
                        }
                        BrowserPendingTransfer::Download { remote_path } => {
                            let local_name = remote_path
                                .rsplit('/')
                                .next()
                                .filter(|name| !name.is_empty())
                                .unwrap_or("remote-download")
                                .to_owned();
                            let size_bytes = tab
                                .remote_files_entries
                                .iter()
                                .find(|candidate| candidate.path == *remote_path)
                                .map(|candidate| candidate.size_bytes.max(0) as u64)
                                .unwrap_or(0);
                            if size_bytes > crate::remote_files::MAX_REMOTE_TRANSFER_BYTES {
                                window.set_remote_files_status(crate::translate_status(
                                    "Remote file transfers are limited to 64 MiB per file.".into(),
                                ));
                                None
                            } else {
                                let entry = crate::web_transfer_queue::Entry {
                                    id: format!("q{}", crate::web_transfer_queue::owner()),
                                    direction: "download".to_owned(),
                                    remote_path: remote_path.clone(),
                                    local_name,
                                    overwrite: false,
                                    size_bytes,
                                    state: "queued".to_owned(),
                                    error: None,
                                };
                                tab.transfer_queue_operation_pending = true;
                                Some((endpoint, entry, None))
                            }
                        }
                    }
                } else {
                    tab.transfer_queue_status =
                        "The browser transfer queue is not available for this endpoint.".to_owned();
                    None
                }
            }
        };
        if let Some((endpoint, entry, blob)) = queue_item {
            window.set_remote_files_transfer_review_visible(false);
            window.set_remote_files_transfer_kind("".into());
            window.set_remote_files_status(crate::translate_status(
                "Saving the reviewed transfer in browser storage…".into(),
            ));
            persist_browser_queue_entry(
                Rc::clone(&tab_ref),
                Rc::clone(&remote_transfer_workspace),
                remote_transfer_window.clone(),
                endpoint,
                entry,
                blob,
                true,
            );
            return;
        }
        let result = {
            let mut tab = tab_ref.borrow_mut();
            match transfer {
                BrowserPendingTransfer::Upload {
                    file,
                    parent,
                    name,
                    overwrite,
                } => {
                    let result = send_remote_request(
                        &mut tab,
                        "remote-upload-start",
                        serde_json::json!({
                            "parent": parent,
                            "name": name,
                            "overwrite": overwrite,
                        }),
                    );
                    match result {
                        Ok(id) => tab.socket.clone().map(|socket| (id, socket, file)),
                        Err(error) => {
                            tab.remote_files_status = error;
                            None
                        }
                    }
                }
                BrowserPendingTransfer::Download { remote_path } => {
                    if let Err(error) = send_remote_request(
                        &mut tab,
                        "remote-download",
                        serde_json::json!({ "path": remote_path }),
                    ) {
                        tab.remote_files_status = error;
                    } else {
                        tab.remote_files_status =
                            "Downloading through the secure gateway…".to_owned();
                    }
                    None
                }
            }
        };
        window.set_remote_files_transfer_review_visible(false);
        window.set_remote_files_transfer_kind("".into());
        {
            let tab = tab_ref.borrow();
            sync_remote_file_panel(&window, &tab);
        }
        if let Some((id, socket, file)) = result {
            let weak_tab = Rc::downgrade(&tab_ref);
            let weak_workspace = Rc::downgrade(&remote_transfer_workspace);
            let weak_window = remote_transfer_window.clone();
            spawn_local(async move {
                let progress_tab = weak_tab.clone();
                let progress_workspace = weak_workspace.clone();
                let progress_window = weak_window.clone();
                if let Err(error) = send_browser_upload_chunks(
                    socket.clone(),
                    id,
                    file.unchecked_into::<Blob>(),
                    move |completed, total| {
                        let status = if total == 0 {
                            "Uploading an empty file through the secure gateway…".to_owned()
                        } else {
                            format!(
                                "Uploading through the secure gateway: {} of {} bytes.",
                                completed, total
                            )
                        };
                        let Some(tab_ref) = progress_tab.upgrade() else {
                            return;
                        };
                        let mut tab = tab_ref.borrow_mut();
                        if tab.remote_files_pending_id != Some(id) {
                            return;
                        }
                        tab.remote_files_status = status;
                        if progress_workspace
                            .upgrade()
                            .is_some_and(|workspace| workspace.borrow().is_active(&tab_ref))
                            && let Some(window) = progress_window.upgrade()
                        {
                            sync_remote_file_panel(&window, &tab);
                        }
                    },
                )
                .await
                {
                    let _ = socket.send_with_str(
                        &serde_json::json!({ "type": "remote-upload-cancel", "id": id })
                            .to_string(),
                    );
                    if let Some(tab_ref) = weak_tab.upgrade() {
                        let mut tab = tab_ref.borrow_mut();
                        if tab.remote_files_pending_id == Some(id) {
                            tab.remote_files_pending_id = None;
                            tab.remote_files_status = error;
                        }
                        if weak_workspace
                            .upgrade()
                            .is_some_and(|workspace| workspace.borrow().is_active(&tab_ref))
                            && let Some(window) = weak_window.upgrade()
                        {
                            sync_remote_file_panel(&window, &tab);
                        }
                    }
                }
            });
        }
    });

    let transfer_queue_open_workspace = Rc::clone(&workspace);
    let transfer_queue_open_window = window.as_weak();
    window.on_open_remote_file_transfer_queue(move || {
        let Some(window) = transfer_queue_open_window.upgrade() else {
            return;
        };
        let tab_ref = transfer_queue_open_workspace.borrow().active();
        let supported = tab_ref.borrow().transfer_queue_ready;
        load_browser_transfer_queue(
            Rc::clone(&tab_ref),
            Rc::clone(&transfer_queue_open_workspace),
            transfer_queue_open_window.clone(),
            true,
        );
        window.set_remote_files_transfer_queue_visible(supported);
        if !supported {
            let tab = tab_ref.borrow();
            window.set_remote_files_status(crate::translate_status(
                if tab.transfer_queue_loading {
                    "Loading the private browser transfer queue…".into()
                } else if tab.transfer_queue_status.is_empty() {
                    "The browser transfer queue is not available for this session.".into()
                } else {
                    tab.transfer_queue_status.clone().into()
                },
            ));
        }
    });

    let transfer_queue_start_workspace = Rc::clone(&workspace);
    let transfer_queue_start_window = window.as_weak();
    window.on_start_remote_file_transfer_queue(move || {
        start_browser_transfer_queue(
            transfer_queue_start_workspace.borrow().active(),
            Rc::clone(&transfer_queue_start_workspace),
            transfer_queue_start_window.clone(),
        );
    });

    let transfer_queue_retry_workspace = Rc::clone(&workspace);
    let transfer_queue_retry_window = window.as_weak();
    window.on_retry_remote_file_transfer(move |id| {
        let tab_ref = transfer_queue_retry_workspace.borrow().active();
        let (endpoint, owner, id) = {
            let mut tab = tab_ref.borrow_mut();
            if tab.transfer_queue_lock_held || tab.transfer_queue_operation_pending {
                return;
            }
            let Some(endpoint) = tab.transfer_queue_endpoint.clone() else {
                return;
            };
            let Some(entry) = tab
                .transfer_queue_entries
                .iter()
                .find(|entry| entry.id == id.as_str())
            else {
                return;
            };
            if !matches!(entry.state.as_str(), "failed" | "interrupted") {
                tab.transfer_queue_status =
                    "Only failed or interrupted browser transfers can be retried.".to_owned();
                if let Some(window) = transfer_queue_retry_window.upgrade() {
                    sync_remote_file_panel(&window, &tab);
                }
                return;
            }
            tab.transfer_queue_operation_pending = true;
            (endpoint, tab.transfer_queue_owner.clone(), id.to_string())
        };
        let tab_ref = Rc::clone(&tab_ref);
        let workspace = Rc::clone(&transfer_queue_retry_workspace);
        let weak_window = transfer_queue_retry_window.clone();
        spawn_local(async move {
            let acquired = crate::web_transfer_queue::acquire(&endpoint, &owner).await;
            let result = if matches!(acquired, Ok(true)) {
                let result = async {
                    let (mut entries, payloads) = browser_queue_entries_and_payloads(
                        crate::web_transfer_queue::list(&endpoint).await?,
                    );
                    let Some(index) = entries.iter().position(|entry| entry.id == id) else {
                        return Err(
                            "The saved browser transfer was removed in another window.".to_owned()
                        );
                    };
                    if !matches!(entries[index].state.as_str(), "failed" | "interrupted") {
                        return Err(
                            "Only failed or interrupted browser transfers can be retried."
                                .to_owned(),
                        );
                    }
                    entries[index].state = "queued".to_owned();
                    entries[index].error = None;
                    crate::web_transfer_queue::put_locked(&endpoint, &entries[index], None, &owner)
                        .await?;
                    Ok((entries, payloads))
                }
                .await;
                let released = crate::web_transfer_queue::release(&endpoint, &owner).await;
                match (result, released) {
                    (Ok(entries), Ok(())) => Ok(entries),
                    (Err(error), _) => Err(error),
                    (Ok(_), Err(error)) => Err(error),
                }
            } else {
                Err(match acquired {
                    Ok(false) => {
                        "Another kwiNG window is using this endpoint's transfer queue.".to_owned()
                    }
                    Err(error) => error,
                    Ok(true) => String::new(),
                })
            };
            let mut tab = tab_ref.borrow_mut();
            tab.transfer_queue_operation_pending = false;
            match result {
                Ok((entries, payloads)) => {
                    tab.transfer_queue_entries = entries;
                    tab.transfer_queue_payloads = payloads;
                    tab.transfer_queue_status.clear();
                }
                Err(error) => tab.transfer_queue_status = error,
            }
            if workspace.borrow().is_active(&tab_ref)
                && let Some(window) = weak_window.upgrade()
            {
                sync_remote_file_panel(&window, &tab);
            }
        });
    });

    let transfer_queue_remove_workspace = Rc::clone(&workspace);
    let transfer_queue_remove_window = window.as_weak();
    window.on_remove_remote_file_transfer(move |id| {
        let tab_ref = transfer_queue_remove_workspace.borrow().active();
        let (endpoint, owner, id) = {
            let mut tab = tab_ref.borrow_mut();
            if tab.transfer_queue_lock_held || tab.transfer_queue_operation_pending {
                return;
            }
            let Some(endpoint) = tab.transfer_queue_endpoint.clone() else {
                return;
            };
            let Some(entry) = tab
                .transfer_queue_entries
                .iter()
                .find(|entry| entry.id == id.as_str())
                .cloned()
            else {
                return;
            };
            if entry.state == "transferring"
                || tab.transfer_queue_active_id.as_deref() == Some(id.as_str())
            {
                return;
            }
            tab.transfer_queue_operation_pending = true;
            (endpoint, tab.transfer_queue_owner.clone(), id.to_string())
        };
        let tab_ref = Rc::clone(&tab_ref);
        let workspace = Rc::clone(&transfer_queue_remove_workspace);
        let weak_window = transfer_queue_remove_window.clone();
        spawn_local(async move {
            let acquired = crate::web_transfer_queue::acquire(&endpoint, &owner).await;
            let result = if matches!(acquired, Ok(true)) {
                let result = async {
                    let (mut entries, mut payloads) = browser_queue_entries_and_payloads(
                        crate::web_transfer_queue::list(&endpoint).await?,
                    );
                    if entries
                        .iter()
                        .any(|entry| entry.id == id && entry.state == "transferring")
                    {
                        return Err(
                            "This transfer is active or waiting for recovery in another window."
                                .to_owned(),
                        );
                    }
                    crate::web_transfer_queue::remove_locked(&endpoint, &id, &owner).await?;
                    entries.retain(|entry| entry.id != id);
                    payloads.retain(|(payload_id, _)| payload_id != &id);
                    Ok((entries, payloads))
                }
                .await;
                let released = crate::web_transfer_queue::release(&endpoint, &owner).await;
                match (result, released) {
                    (Ok(entries), Ok(())) => Ok(entries),
                    (Err(error), _) => Err(error),
                    (Ok(_), Err(error)) => Err(error),
                }
            } else {
                Err(match acquired {
                    Ok(false) => {
                        "Another kwiNG window is using this endpoint's transfer queue.".to_owned()
                    }
                    Err(error) => error,
                    Ok(true) => String::new(),
                })
            };
            let mut tab = tab_ref.borrow_mut();
            tab.transfer_queue_operation_pending = false;
            match result {
                Ok((entries, payloads)) => {
                    tab.transfer_queue_entries = entries;
                    tab.transfer_queue_payloads = payloads;
                }
                Err(error) => tab.transfer_queue_status = error,
            }
            let active = workspace.borrow().is_active(&tab_ref);
            if active && let Some(window) = weak_window.upgrade() {
                sync_remote_file_panel(&window, &tab);
            }
        });
    });

    let transfer_queue_export_workspace = Rc::clone(&workspace);
    let transfer_queue_export_window = window.as_weak();
    window.on_export_remote_file_transfer(move |id| {
        let tab_ref = transfer_queue_export_workspace.borrow().active();
        let (entry, blob) = {
            let mut tab = tab_ref.borrow_mut();
            if tab.transfer_queue_operation_pending {
                return;
            }
            if tab.transfer_queue_endpoint.is_none() {
                return;
            }
            let Some(entry) = tab
                .transfer_queue_entries
                .iter()
                .find(|entry| entry.id == id.as_str())
                .filter(|entry| entry.state == "export_pending")
                .cloned()
            else {
                return;
            };
            let Some(blob) = tab
                .transfer_queue_payloads
                .iter()
                .find(|(payload_id, _)| payload_id == &entry.id)
                .map(|(_, blob)| blob.clone())
            else {
                tab.transfer_queue_status =
                    "The saved browser download is unavailable. Remove this item and retry the download."
                        .to_owned();
                if let Some(window) = transfer_queue_export_window.upgrade() {
                    sync_remote_file_panel(&window, &tab);
                }
                return;
            };
            (entry, blob)
        };
        let result = save_browser_download_blob(&entry.local_name, &blob);
        let mut tab = tab_ref.borrow_mut();
        tab.transfer_queue_status = match result {
            Ok(()) => {
                "The browser download was requested. Confirm that the file was saved, then remove this queue item."
                    .to_owned()
            }
            Err(error) => error,
        };
        if transfer_queue_export_workspace.borrow().is_active(&tab_ref)
            && let Some(window) = transfer_queue_export_window.upgrade()
        {
            sync_remote_file_panel(&window, &tab);
        }
    });

    let transfer_queue_close_window = window.as_weak();
    window.on_close_remote_file_transfer_queue(move || {
        if let Some(window) = transfer_queue_close_window.upgrade() {
            window.set_remote_files_transfer_queue_visible(false);
        }
    });

    let remote_cancel_workspace = Rc::clone(&workspace);
    let remote_cancel_window = window.as_weak();
    window.on_cancel_remote_file_transfer(move || {
        let Some(window) = remote_cancel_window.upgrade() else {
            return;
        };
        let tab_ref = remote_cancel_workspace.borrow().active();
        let mut tab = tab_ref.borrow_mut();
        tab.pending_remote_transfer = None;
        window.set_remote_files_transfer_review_visible(false);
        window.set_remote_files_transfer_kind("".into());
        window.set_remote_files_operation_pending(false);
        tab.remote_files_status = "File transfer cancelled.".to_owned();
        sync_remote_file_panel(&window, &tab);
    });

    let remote_close_workspace = Rc::clone(&workspace);
    let remote_close_window = window.as_weak();
    window.on_close_remote_files(move || {
        if let Some(window) = remote_close_window.upgrade() {
            let tab_ref = remote_close_workspace.borrow().active();
            let mut tab = tab_ref.borrow_mut();
            tab.pending_remote_transfer = None;
            tab.remote_text_preview_visible = false;
            tab.remote_text_preview_content.clear();
            tab.remote_text_preview_original.clear();
            tab.remote_text_preview_line = 0;
            tab.remote_text_preview_column = 0;
            tab.remote_text_preview_identity.clear();
            window.set_remote_files_visible(false);
            window.set_remote_files_text_preview_visible(false);
            window.set_remote_files_text_preview_content("".into());
            window.set_remote_files_text_preview_original("".into());
            window.set_remote_files_text_preview_identity("".into());
            window.set_remote_files_text_preview_line(0);
            window.set_remote_files_text_preview_column(0);
            window.set_remote_files_text_preview_byte_offset(-1);
            window.set_remote_files_text_discard_review_visible(false);
            window.set_remote_files_delete_review_visible(false);
            window.set_remote_files_rename_review_visible(false);
            window.set_remote_files_transfer_review_visible(false);
            window.set_remote_files_transfer_kind("".into());
        }
    });

    let save_layout_workspace = Rc::clone(&workspace);
    let save_layout_window = window.as_weak();
    window.on_save_workspace_layout(move |name| {
        let Some(window) = save_layout_window.upgrade() else {
            return;
        };
        let (root, active_pane) = save_layout_workspace.borrow().layout_template();
        match workspace_layouts::save(workspace_layouts::Layout {
            name: name.to_string(),
            root,
            active_pane,
        }) {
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
        if !restore_layout_workspace.borrow_mut().restore_layout(
            &layout.root,
            layout.active_pane,
            terminal_grid(&window),
        ) {
            window.set_workspace_layout_status(crate::translate_status(
                "The saved workspace layout is invalid.".into(),
            ));
            return;
        }
        let workspace = restore_layout_workspace.borrow();
        let active = workspace.active();
        show_active_tab(&window, &mut active.borrow_mut());
        refresh_tabs(&window, &workspace);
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

    crate::set_status(
        &window,
        "Connect through a user-managed secure gateway".into(),
    );
    refresh_tabs(window, &workspace.borrow());

    let callback_search = Rc::clone(&search_request);
    window.on_search_terminal(move |query, backwards| {
        *callback_search.borrow_mut() = Some((query.to_string(), backwards));
    });

    let quick_select_workspace = Rc::clone(&workspace);
    let quick_select_window = window.as_weak();
    window.on_open_quick_select(move |include_words| {
        let Some(window) = quick_select_window.upgrade() else {
            return;
        };
        let active = quick_select_workspace.borrow().active();
        let mut tab = active.borrow_mut();
        window.set_quick_select_remote_file_supported(
            tab.state == BrowserState::Running && tab.remote_files_supported,
        );
        if tab.terminal.render().is_err() {
            crate::set_status(
                &window,
                "Could not read the visible terminal output.".into(),
            );
            return;
        }
        let patterns = window.get_quick_select_patterns();
        let hints = tab
            .terminal
            .quick_select_hints(include_words, patterns.as_str());
        if hints.is_empty() {
            crate::set_status(&window, "No Quick Select targets are visible.".into());
            return;
        }
        let revision = hints[0].revision.to_string();
        let alphabet = window.get_quick_select_hint_alphabet();
        let hint_offset = window.get_quick_select_hint_offset();
        window.set_quick_select_targets(
            Rc::new(slint::VecModel::from(crate::quick_select_target_model(
                tab.id,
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
        window.set_quick_select_session_id(tab.id);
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
        let tab = active.borrow();
        tab.id == session_id && tab.terminal.quick_select_revision_is_current(revision)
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
            let tab = active.borrow();
            if tab.id != session_id || !tab.terminal.quick_select_revision_is_current(revision) {
                return "".into();
            }
            let hints = tab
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
            let active = quick_select_batch_workspace.borrow().active();
            let tab = active.borrow();
            if tab.id != session_id {
                return "".into();
            }
            let indices = (0..indices.row_count())
                .filter_map(|index| indices.row_data(index))
                .collect::<Vec<_>>();
            crate::quick_select_batch_text(
                &tab.terminal,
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

    let quick_select_remote_workspace = Rc::clone(&workspace);
    let quick_select_remote_window = window.as_weak();
    window.on_open_quick_select_remote_file(move |session_id, revision, kind, text| {
        let Some(window) = quick_select_remote_window.upgrade() else {
            return false;
        };
        let Some(revision) = revision.as_str().parse::<u64>().ok() else {
            crate::set_status(
                &window,
                "Quick Select target is stale. Open Quick Select again.".into(),
            );
            return false;
        };
        let active = quick_select_remote_workspace.borrow().active();
        let mut tab = active.borrow_mut();
        if tab.id != session_id || !tab.terminal.quick_select_revision_is_current(revision) {
            crate::set_status(
                &window,
                "Terminal output changed. Open Quick Select again.".into(),
            );
            return false;
        }
        if tab.state != BrowserState::Running || !tab.remote_files_supported {
            crate::set_status(
                &window,
                "Remote file preview is unavailable for this connection.".into(),
            );
            return false;
        }
        let target = match crate::quick_select::remote_file_target(
            text.as_str(),
            kind.as_str(),
            tab.terminal.reported_working_directory().as_deref(),
            tab.reconnect_details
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
        if window.get_remote_files_operation_pending() {
            crate::set_status(
                &window,
                "Wait for the current remote file operation to finish.".into(),
            );
            return false;
        }
        match request_browser_remote_text_preview(
            &mut tab,
            path.as_str(),
            target.line,
            target.column,
        ) {
            Ok(()) => {
                tab.remote_files_path = crate::remote_files::parent_directory(&path).to_owned();
                sync_remote_file_panel(&window, &tab);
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

    let new_workspace = Rc::clone(&workspace);
    let new_window = window.as_weak();
    window.on_new_workspace_tab(move || {
        let Some(window) = new_window.upgrade() else {
            return;
        };
        if window.get_connecting() {
            return;
        }
        new_workspace
            .borrow_mut()
            .create_tab(terminal_grid(&window));
        let workspace = new_workspace.borrow();
        let active = workspace.active();
        show_active_tab(&window, &mut active.borrow_mut());
        window.set_input_error("".into());
        crate::set_status(&window, "New tab · connect through a secure gateway".into());
        refresh_tabs(&window, &workspace);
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
        let workspace = select_workspace.borrow();
        let active = workspace.active();
        show_active_tab(&window, &mut active.borrow_mut());
        refresh_tabs(&window, &workspace);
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
        refresh_tabs(&window, &move_workspace.borrow());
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
        let mut workspace = split_workspace.borrow_mut();
        if workspace
            .split_active(terminal_grid(&window), orientation)
            .is_none()
        {
            return;
        }
        let active = workspace.active();
        show_active_tab(&window, &mut active.borrow_mut());
        crate::set_status(
            &window,
            "Split pane · connect through a secure gateway".into(),
        );
        refresh_tabs(&window, &workspace);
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
        show_active_tab(&window, &mut active.borrow_mut());
        refresh_tabs(&window, &workspace);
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
        refresh_tabs(&window, &workspace);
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
        refresh_tabs(&window, &workspace);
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
        refresh_tabs(&window, &workspace);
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
            refresh_tabs(&window, &workspace);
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
        let workspace = restore_workspace.borrow();
        let active = workspace.active();
        show_active_tab(&window, &mut active.borrow_mut());
        window.set_input_error("".into());
        crate::set_status(
            &window,
            "Restored tab · session remains disconnected".into(),
        );
        refresh_tabs(&window, &workspace);
    });

    let request_workspace = Rc::clone(&workspace);
    let request_close = Rc::clone(&pending_close_tab);
    let request_window = window.as_weak();
    window.on_request_close_workspace_tab(move |id| {
        let Some(window) = request_window.upgrade() else {
            return;
        };
        if window.get_connecting() {
            return;
        }
        let workspace = request_workspace.borrow();
        let Some(tab) = workspace.find(id) else {
            return;
        };
        let tab = tab.borrow();
        if matches!(tab.state, BrowserState::Connecting | BrowserState::Running) {
            request_close.replace(Some(id));
            window.set_close_tab_title(tab.title.clone().into());
            window.set_close_tab_review_visible(true);
            return;
        }
        drop(tab);
        drop(workspace);
        request_workspace
            .borrow_mut()
            .close_tab(id, terminal_grid(&window));
        let workspace = request_workspace.borrow();
        let active = workspace.active();
        show_active_tab(&window, &mut active.borrow_mut());
        refresh_tabs(&window, &workspace);
    });

    let confirm_workspace = Rc::clone(&workspace);
    let confirm_close = Rc::clone(&pending_close_tab);
    let confirm_window = window.as_weak();
    window.on_confirm_close_workspace_tab(move || {
        let Some(window) = confirm_window.upgrade() else {
            return;
        };
        let Some(id) = confirm_close.borrow_mut().take() else {
            return;
        };
        confirm_workspace
            .borrow_mut()
            .close_tab(id, terminal_grid(&window));
        let workspace = confirm_workspace.borrow();
        let active = workspace.active();
        show_active_tab(&window, &mut active.borrow_mut());
        window.set_input_error("".into());
        refresh_tabs(&window, &workspace);
    });

    let send_workspace = Rc::clone(&workspace);
    let key_workspace = Rc::clone(&workspace);
    let send_window = window.as_weak();
    let send_result = Rc::new(move |bytes: &[u8]| {
        let Some(window) = send_window.upgrade() else {
            return false;
        };
        if bytes.is_empty() || window.get_connection_panel_visible() || window.get_connecting() {
            return false;
        }
        let tab = send_workspace.borrow().active();
        let tab = tab.borrow();
        let sent = tab.state == BrowserState::Running
            && tab.socket.as_ref().is_some_and(|socket| {
                socket.ready_state() == WebSocket::OPEN
                    && (socket.buffered_amount() as usize).saturating_add(bytes.len())
                        <= MAX_QUEUED_OUTPUT
                    && socket.send_with_u8_array(bytes).is_ok()
            });
        if sent {
            window.set_history_offset(0);
        }
        window.set_input_error(if sent {
            "".into()
        } else {
            "Input not sent · check the gateway and retry".into()
        });
        sent
    });
    let send_result_for_input = Rc::clone(&send_result);
    let send = Rc::new(move |bytes: &[u8]| {
        let _ = send_result_for_input(bytes);
    });
    let terminal_runbook_context = {
        let route_workspace = Rc::clone(&workspace);
        Rc::new(move || {
            let workspace = route_workspace.borrow();
            let tab = workspace.active();
            let tab = tab.borrow();
            if tab.state != BrowserState::Running
                || tab.private_session
                || tab.terminal.is_alternate_screen()
                || tab.terminal.context.boundary()
                || tab.terminal.context.requested()
            {
                return None;
            }
            let details = tab.reconnect_details.as_ref()?;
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
                format!("web:{}:{}", tab.id, tab.session_generation),
            ))
        })
    };
    let terminal_runbook_state = {
        let context: Rc<dyn Fn() -> Option<(String, String)>> = terminal_runbook_context.clone();
        crate::runbooks::terminal_execution::install_callbacks(window, context)
    };
    let literal = Rc::clone(&send);
    window.on_send_text(move |text| {
        literal(text.as_str().as_bytes());
    });
    let paste_workspace = Rc::clone(&workspace);
    let paste_target = Rc::new(move || {
        paste_workspace
            .borrow()
            .active()
            .borrow()
            .terminal
            .paste_target()
    });
    let request_target = Rc::clone(&paste_target);
    let pending_paste = Rc::new(RefCell::new(None::<crate::paste::Review>));
    let request_paste_pending = Rc::clone(&pending_paste);
    let request_paste_send = Rc::clone(&send);
    let request_paste_window = window.as_weak();
    let request_runbook_state = Rc::clone(&terminal_runbook_state);
    window.on_request_terminal_paste(move |text| {
        let Some(window) = request_paste_window.upgrade() else {
            return;
        };
        if !window.get_input_ready() {
            return;
        }
        let pasted = Zeroizing::new(text.to_string());
        let force_review =
            crate::runbooks::terminal_execution::has_pending_send(&request_runbook_state);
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
    let confirm_runbook_state = Rc::clone(&terminal_runbook_state);
    let confirm_runbook_context = Rc::clone(&terminal_runbook_context);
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
        let current_context = confirm_runbook_context();
        let current_route = current_context.as_ref().map(|(route, _)| route.as_str());
        let current_session = current_context.as_ref().map(|(_, session)| session.as_str());
        let session_matches = crate::runbooks::terminal_execution::pending_send_matches_context(
            &confirm_runbook_state, current_route, current_session,
        );
        let sent = if window.get_input_ready() && session_matches && let Some(mut bytes) = text.encode(paste_target()) {
            if crate::runbooks::terminal_execution::has_pending_send(&confirm_runbook_state) {
                let active = confirm_runbook_workspace.borrow().active();
                let enter = active.borrow_mut().terminal.encode_key("", "enter", false, false, false);
                bytes.extend_from_slice(&enter);
            }
            confirm_paste_send(&bytes)
        } else {
            crate::set_status(&window, "Paste canceled. The session, privileges or paste mode changed, or no safe text remains.".into());
            false
        };
        crate::runbooks::terminal_execution::finish_pending_send(
            &window, &confirm_runbook_state, sent, current_route, current_session,
        );
        window.invoke_dismiss_terminal_paste_review();
    });
    let cancel_paste_pending = Rc::clone(&pending_paste);
    let cancel_runbook_state = Rc::clone(&terminal_runbook_state);
    let cancel_runbook_window = window.as_weak();
    window.on_cancel_terminal_paste(move || {
        cancel_paste_pending.borrow_mut().take();
        if let Some(window) = cancel_runbook_window.upgrade() {
            crate::runbooks::terminal_execution::cancel_pending_send(
                &window,
                &cancel_runbook_state,
            );
        }
    });
    let pressed_workspace = Rc::clone(&key_workspace);
    let pressed_send = Rc::clone(&send);
    window.on_send_key(move |text, name, control, alt, shift| {
        let bytes = {
            let tab = pressed_workspace.borrow().active();
            tab.borrow_mut()
                .terminal
                .encode_key(text.as_str(), name.as_str(), control, alt, shift)
        };
        pressed_send(&bytes);
    });
    let repeat_workspace = Rc::clone(&key_workspace);
    let repeated_send = Rc::clone(&send);
    window.on_send_key_repeat(move |text, name, control, alt, shift| {
        let bytes = {
            let tab = repeat_workspace.borrow().active();
            tab.borrow_mut()
                .terminal
                .repeat_key(text.as_str(), name.as_str(), control, alt, shift)
        };
        repeated_send(&bytes);
    });
    let release_workspace = Rc::clone(&key_workspace);
    let released_send = Rc::clone(&send);
    window.on_send_key_release(move |text, name, control, alt, shift| {
        let bytes = {
            let tab = release_workspace.borrow().active();
            tab.borrow_mut()
                .terminal
                .release_key(text.as_str(), name.as_str(), control, alt, shift)
        };
        released_send(&bytes);
    });
    let mouse_workspace = Rc::clone(&key_workspace);
    let mouse_send = Rc::clone(&send);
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
            let bytes = {
                let tab = mouse_workspace.borrow().active();
                tab.borrow_mut().terminal.encode_pointer_event(
                    action,
                    button,
                    ghostty_vt::mouse::Position { x, y },
                    size,
                    control,
                    alt,
                    shift,
                )
            };
            let Some(bytes) = bytes else { return false };
            mouse_send(&bytes);
            true
        },
    );

    let authentication_workspace = Rc::clone(&workspace);
    let authentication_window = window.as_weak();
    window.on_submit_ssh_authentication(move |response| {
        let response = Zeroizing::new(response.to_string());
        let request = serde_json::to_string(&AuthenticationResponse {
            kind: "auth-response",
            response: response.as_str(),
        });
        let Some(window) = authentication_window.upgrade() else {
            return;
        };
        let Some(mut request) = request.ok().map(Zeroizing::new) else {
            crate::set_status(
                &window,
                "Could not encode the SSH authentication response".into(),
            );
            return;
        };
        let tab = authentication_workspace.borrow().active();
        let mut tab = tab.borrow_mut();
        let sent = tab.authentication.is_some()
            && tab.socket.as_ref().is_some_and(|socket| {
                socket.ready_state() == WebSocket::OPEN
                    && (socket.buffered_amount() as usize).saturating_add(request.len())
                        <= MAX_QUEUED_OUTPUT
                    && socket.send_with_str(request.as_str()).is_ok()
            });
        request.zeroize();
        if sent {
            tab.authentication = None;
            tab.state = BrowserState::Connecting;
            window.set_authentication_prompt_visible(false);
            window.set_authentication_response("".into());
            crate::set_status(
                &window,
                "Waiting for the SSH server to verify the response…".into(),
            );
        } else {
            crate::set_status(
                &window,
                "SSH authentication response was not sent; check the gateway connection".into(),
            );
        }
    });
    let cancel_authentication_window = window.as_weak();
    window.on_cancel_ssh_authentication(move || {
        if let Some(window) = cancel_authentication_window.upgrade() {
            window.set_authentication_prompt_visible(false);
            window.set_authentication_response("".into());
            window.invoke_disconnect_session();
        }
    });

    let connect_workspace = Rc::clone(&workspace);
    let connect_window = window.as_weak();
    let reconnect_workspace = Rc::clone(&workspace);
    let reconnect_window = window.as_weak();
    window.on_request_ssh_reconnect(move || {
        let Some(window) = reconnect_window.upgrade() else { return };
        let Some(details) = reconnect_workspace
            .borrow()
            .active()
            .borrow()
            .reconnect_details
            .clone()
        else {
            crate::set_status(&window, "This session has no saved reconnect route.".into());
            return;
        };
        let size = terminal_grid(&window);
        reconnect_workspace.borrow_mut().create_tab(size);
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
        refresh_tabs(&window, &reconnect_workspace.borrow());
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
              _remember_password,
              private_session,
              startup_command| {
            let Some(window) = connect_window.upgrade() else { return };
            window.set_ssh_password("".into());
            window.set_gateway_token("".into());
            let startup_command = startup_command.to_string();
            if !startup_command.is_empty()
                && !crate::multiplexer::is_reviewed_attach_command(&startup_command)
            {
                crate::set_status(&window, "Review a supported multiplexer and session name.".into());
                return;
            }
            let private_session = private_session || !startup_command.is_empty();
            window.set_ssh_private_session(private_session);
            if use_agent || use_private_key || !private_key_passphrase.is_empty() {
                crate::set_status(&window,
                    "Native SSH agents and private keys are not available through the browser gateway.".into(),
                );
                return;
            }
            let target = connect_workspace.borrow().active();
            if matches!(target.borrow().state, BrowserState::Connecting | BrowserState::Running) {
                crate::set_status(&window, "Disconnect the current gateway session first".into());
                return;
            }
            let gateway_url = gateway_url.to_string().trim_end_matches('/').to_owned();
            let gateway_token = zeroize::Zeroizing::new(gateway_token.to_string());
            let host = host.to_string();
            let username = username.to_string();
            let expected_fingerprint = expected_fingerprint.to_string();
            let password = zeroize::Zeroizing::new(password.to_string());
            let port = match port.as_str().trim().parse::<u16>() {
                Ok(port) if port != 0 => port,
                _ => { window.set_port_error(true); return; }
            };
            let gateway_origin = Url::new(&gateway_url).ok().and_then(|url| {
                (url.protocol() == "https:"
                    && url.username().is_empty()
                    && url.password().is_empty()
                    && url.pathname() == "/"
                    && url.search().is_empty()
                    && url.hash().is_empty())
                .then(|| url.origin())
            });
            let Some(gateway_origin) = gateway_origin else {
                window.set_ssh_password("".into());
                window.set_gateway_token("".into());
                crate::set_status(&window, "Enter the HTTPS gateway origin only, such as https://gateway.example".into());
                return;
            };
            if gateway_token.len() < 32 {
                window.set_ssh_password("".into());
                window.set_gateway_token("".into());
                crate::set_status(&window, "Gateway token must contain at least 32 characters".into());
                return;
            }
            let Ok(controller) = AbortController::new() else {
                crate::set_status(&window, "This browser cannot cancel gateway requests".into());
                return;
            };
            let signal = controller.signal();
            let (rows, columns) = terminal_grid(&window);
            let theme = window.get_theme_name();
            let label = format!("SSH · {username}@{host}:{port}");
            let reconnect_details = crate::reconnect::ReconnectDetails {
                gateway_url: Some(gateway_origin.clone()),
                host: host.clone(),
                port,
                username: username.clone(),
                expected_fingerprint: expected_fingerprint.clone(),
                private_session,
            };
            let tab_id = target.borrow().id;
            target
                .borrow_mut()
                .reset(
                    label.clone(),
                    BrowserState::Connecting,
                    (rows, columns),
                    theme.as_str(),
                );
            target.borrow_mut().private_session = private_session;
            target.borrow_mut().transfer_queue_endpoint = Some(browser_transfer_queue_endpoint(
                &host,
                port,
                &username,
                &expected_fingerprint,
            ));
            target.borrow_mut().abort = Some(controller);
            window.set_session_title(label.into());
            window.set_connecting(true);
            window.set_session_active(false);
            window.set_connection_panel_visible(false);
            crate::set_status(&window, "Requesting a one-use secure gateway ticket…".into());
            window.set_ssh_password("".into());
            window.set_gateway_token("".into());
            refresh_tabs(&window, &connect_workspace.borrow());

            let ticket_window = window.as_weak();
            let ticket_workspace = Rc::clone(&connect_workspace);
            let ticket_tab = Rc::clone(&target);
            spawn_local(async move {
                let ticket_result = async {
                    let headers = Headers::new()?;
                    headers.set("Authorization", &format!("Bearer {}", gateway_token.as_str()))?;
                    let options = RequestInit::new();
                    options.set_method("POST");
                    options.set_signal(Some(&signal));
                    options.set_headers(&headers);
                    let request = Request::new_with_str_and_init(&format!("{gateway_origin}/api/ticket"), &options)?;
                    let browser_window = web_sys::window().ok_or_else(|| {
                        wasm_bindgen::JsValue::from_str("browser window is unavailable")
                    })?;
                    let response_value = JsFuture::from(browser_window.fetch_with_request(&request)).await?;
                    let response: Response = response_value.dyn_into()?;
                    if !response.ok() {
                        return Err(wasm_bindgen::JsValue::from_str(&format!(
                            "gateway ticket request returned HTTP {}", response.status()
                        )));
                    }
                    let body = JsFuture::from(response.json()?).await?;
                    js_sys::Reflect::get(&body, &"ticket".into())?
                        .as_string()
                        .filter(|ticket| !ticket.is_empty())
                        .ok_or_else(|| wasm_bindgen::JsValue::from_str("gateway returned no ticket"))
                }.await;

                if signal.aborted() { return; }
                let Some(surface) = ticket_window.upgrade() else { return };
                let (rows, columns) = terminal_grid(&surface);
                let ticket = match ticket_result {
                    Ok(ticket) => ticket,
                    Err(error) => {
                        ticket_tab.borrow_mut().state = BrowserState::Failed(
                            error.as_string().unwrap_or_else(|| "secure gateway request failed".to_owned())
                        );
                        if ticket_workspace.borrow().active_id() == tab_id {
                            surface.set_connecting(false);
                            crate::set_status(&surface, "Could not obtain a secure gateway ticket".into());
                        }
                        return;
                    }
                };

                let websocket_url = format!("wss://{}/ws?ticket={ticket}", gateway_origin.trim_start_matches("https://"));
                let ws = match WebSocket::new(&websocket_url) {
                    Ok(ws) => ws,
                    Err(_) => {
                        ticket_tab.borrow_mut().state = BrowserState::Failed("could not open secure gateway socket".to_owned());
                        if ticket_workspace.borrow().active_id() == tab_id {
                            surface.set_connecting(false);
                            crate::set_status(&surface, "Could not open the secure gateway socket".into());
                        }
                        return;
                    }
                };
                ws.set_binary_type(BinaryType::Arraybuffer);
                let pin_host = host.clone();
                let pin_port = port;
                let pin_fingerprint = expected_fingerprint.clone();
                let save_host_pin = !private_session;
                let request = match serde_json::to_string(&serde_json::json!({
                    "host": host,
                    "port": port,
                    "username": username,
                    "expected_fingerprint": expected_fingerprint,
                    "password": password.as_str(),
                    "authentication": if use_keyboard_interactive { "keyboard-interactive" } else { "password" },
                    "rows": rows,
                    "columns": columns,
                    "protocol_version": 2
                })) {
                    Ok(value) => zeroize::Zeroizing::new(value),
                    Err(_) => {
                        ticket_tab.borrow_mut().state = BrowserState::Failed("could not encode SSH connection request".to_owned());
                        return;
                    }
                };
                let open_socket = ws.clone();
                let open_request = Rc::new(RefCell::new(Some(request)));
                let onopen_request = Rc::clone(&open_request);
                let open_tab = Rc::clone(&ticket_tab);
                let onopen = Closure::<dyn FnMut(Event)>::new(move |_| {
                    let Some(mut request) = onopen_request.borrow_mut().take() else { return };
                    if open_socket.send_with_str(request.as_str()).is_err() {
                        open_tab.borrow_mut().state = BrowserState::Failed("could not send SSH connection request".to_owned());
                    }
                    request.zeroize();
                });

                let message_tab = Rc::clone(&ticket_tab);
                let message_window = ticket_window.clone();
                let message_workspace = Rc::clone(&ticket_workspace);
                let message_socket = ws.clone();
                let startup_command = Rc::new(RefCell::new(
                    (!startup_command.is_empty()).then_some(startup_command),
                ));
                let message_startup_command = Rc::clone(&startup_command);
                let onmessage = Closure::<dyn FnMut(MessageEvent)>::new(move |event: MessageEvent| {
                    if let Some(text) = event.data().as_string() {
                        if let Ok(status) = serde_json::from_str::<GatewayStatus>(&text)
                            && status.kind == "status"
                        {
                            if status.state == "running"
                                && let Some(command) = message_startup_command.borrow_mut().take()
                            {
                                let mut bytes = command.into_bytes();
                                bytes.push(b'\r');
                                if message_socket.send_with_u8_array(&bytes).is_err() {
                                    message_tab.borrow_mut().state = BrowserState::Failed(
                                        "the reviewed multiplexer command was not sent".to_owned(),
                                    );
                                    let _ = message_socket.close();
                                    if message_workspace.borrow().active_id() == tab_id
                                        && let Some(window) = message_window.upgrade()
                                    {
                                        window.set_connecting(false);
                                        crate::set_status(&window,
                                            "SSH connected, but the reviewed multiplexer command was not sent.".into(),
                                        );
                                    }
                                    return;
                                }
                            }
                            {
                                let mut tab = message_tab.borrow_mut();
                                if let Some(remote_files) = status.remote_files {
                                    tab.remote_files_supported = remote_files;
                                }
                                match status.state.as_str() {
                                    "connecting" => tab.state = BrowserState::Connecting,
                                    "running" => {
                                        tab.state = BrowserState::Running;
                                        tab.authentication = None;
                                        tab.reconnect_details = Some(reconnect_details.clone());
                                        if save_host_pin {
                                            let _ = host_keys::remember(&pin_host, pin_port, &pin_fingerprint);
                                        }
                                    }
                                    "authentication" => {
                                        tab.state = BrowserState::Connecting;
                                        tab.authentication = Some(BrowserAuthenticationPrompt {
                                            name: status.name.clone(),
                                            instructions: status.instructions.clone(),
                                            prompt: status.prompt.clone(),
                                            echo: status.echo.unwrap_or(false),
                                        });
                                    }
                                    "closed" => {
                                        tab.state = BrowserState::Closed;
                                        tab.authentication = None;
                                    }
                                    "failed" => {
                                        tab.state = BrowserState::Failed(if status.message.is_empty() {
                                            "SSH connection failed".to_owned()
                                        } else { status.message.clone() });
                                        tab.authentication = None;
                                    }
                                    "capabilities" => {}
                                    _ => {}
                                }
                            }
                            if message_workspace.borrow().active_id() == tab_id
                                && let Some(window) = message_window.upgrade()
                            {
                                if status.state == "running" {
                                    window.set_authentication_prompt_visible(false);
                                    window.set_authentication_response("".into());
                                    crate::set_status(&window, "SSH session connected through the secure gateway".into());
                                } else if status.state == "authentication" {
                                    window.set_connecting(true);
                                    window.set_session_active(false);
                                    window.set_authentication_name(status.name.clone().into());
                                    window.set_authentication_instructions(status.instructions.clone().into());
                                    window.set_authentication_prompt(status.prompt.clone().into());
                                    window.set_authentication_echo(status.echo.unwrap_or(false));
                                    window.set_authentication_response("".into());
                                    window.set_authentication_prompt_visible(true);
                                    crate::set_status(&window, status.message.clone().into());
                                } else if status.state == "failed" {
                                    window.set_authentication_prompt_visible(false);
                                    window.set_authentication_response("".into());
                                    crate::set_status(&window, format!("SSH gateway: {}", status.message).into());
                                } else if status.state == "capabilities" {
                                    let supported = message_tab.borrow().remote_files_supported
                                        && message_tab.borrow().state == BrowserState::Running;
                                    window.set_remote_files_supported(supported);
                                    window.set_remote_file_transfers_supported(supported);
                                    if !supported {
                                        window.set_remote_files_visible(false);
                                    }
                                }
                            }
                            if status.state == "running" {
                                load_browser_transfer_queue(
                                    Rc::clone(&message_tab),
                                    Rc::clone(&message_workspace),
                                    message_window.clone(),
                                    false,
                                );
                            } else if matches!(status.state.as_str(), "closed" | "failed") {
                                let queue_context = {
                                    let mut tab = message_tab.borrow_mut();
                                    tab.remote_files_pending_id = None;
                                    tab.transfer_queue_active_id.take().and_then(|id| {
                                        tab.transfer_queue_endpoint.clone().map(|endpoint| {
                                            (id, endpoint, tab.transfer_queue_owner.clone())
                                        })
                                    })
                                };
                                if let Some((id, endpoint, owner)) = queue_context {
                                    finish_browser_queue_transfer(
                                        Rc::clone(&message_tab),
                                        Rc::clone(&message_workspace),
                                        message_window.clone(),
                                        endpoint,
                                        owner,
                                        id,
                                        Err(if status.message.is_empty() {
                                            "The gateway session ended during the transfer."
                                                .to_owned()
                                        } else {
                                            status.message.clone()
                                        }),
                                    );
                                }
                            }
                        } else if let Ok(remote) = serde_json::from_str::<GatewayRemoteFilesMessage>(&text) {
                            handle_browser_remote_file_message(
                                Rc::clone(&message_tab),
                                Rc::clone(&message_workspace),
                                message_window.clone(),
                                remote,
                            );
                        }
                    } else if let Ok(buffer) = event.data().dyn_into::<ArrayBuffer>() {
                        let bytes = js_sys::Uint8Array::new(&buffer).to_vec();
                        let mut tab = message_tab.borrow_mut();
                        if tab.queued_bytes.saturating_add(bytes.len()) > MAX_QUEUED_OUTPUT {
                            tab.state = BrowserState::Failed("gateway output exceeded the browser buffer limit".to_owned());
                            let _ = message_socket.close();
                            if message_workspace.borrow().active_id() == tab_id
                                && let Some(window) = message_window.upgrade()
                            {
                                crate::set_status(&window, "Gateway output exceeded the browser buffer limit".into());
                            }
                        } else {
                            tab.queued_bytes += bytes.len();
                            tab.output.push_back(bytes);
                        }
                    }
                });
                let close_tab = Rc::clone(&ticket_tab);
                let onclose = Closure::<dyn FnMut(CloseEvent)>::new(move |_| {
                    let mut tab = close_tab.borrow_mut();
                    if !matches!(tab.state, BrowserState::Failed(_)) {
                        tab.state = BrowserState::Closed;
                    }
                });
                let error_tab = Rc::clone(&ticket_tab);
                let onerror = Closure::<dyn FnMut(Event)>::new(move |_| {
                    error_tab.borrow_mut().state = BrowserState::Failed("secure gateway socket failed".to_owned());
                });
                ws.set_onopen(Some(onopen.as_ref().unchecked_ref()));
                ws.set_onmessage(Some(onmessage.as_ref().unchecked_ref()));
                ws.set_onclose(Some(onclose.as_ref().unchecked_ref()));
                ws.set_onerror(Some(onerror.as_ref().unchecked_ref()));
                {
                    let mut tab = ticket_tab.borrow_mut();
                    tab.socket = Some(ws);
                    tab.handlers = Some(WebSocketHandlers { _open: onopen, _message: onmessage, _close: onclose, _error: onerror });
                }
            });
        },
    );

    let disconnect_workspace = Rc::clone(&workspace);
    let disconnect_window = window.as_weak();
    window.on_disconnect_session(move || {
        let Some(window) = disconnect_window.upgrade() else {
            return;
        };
        let theme = window.get_theme_name();
        let tab = disconnect_workspace.borrow().active();
        tab.borrow_mut().reset(
            "No session".to_owned(),
            BrowserState::Closed,
            terminal_grid(&window),
            theme.as_str(),
        );
        window.set_connecting(false);
        window.set_session_active(false);
        window.set_session_title("No session".into());
        crate::set_status(&window, "Session disconnected".into());
        window.set_terminal_accessible_text("".into());
        window.set_terminal_rows(Default::default());
        window.set_history_offset(0);
        window.set_search_query("".into());
        window.set_search_status(crate::translate_status("".into()));
        window.invoke_dismiss_review();
        refresh_tabs(&window, &disconnect_workspace.borrow());
    });

    let privacy_workspace = Rc::clone(&workspace);
    let privacy_window = window.as_weak();
    window.on_set_active_session_private(move |private| {
        let Some(window) = privacy_window.upgrade() else {
            return;
        };
        let tab = privacy_workspace.borrow().active();
        let mut tab = tab.borrow_mut();
        if tab.state != BrowserState::Running {
            crate::set_status(
                &window,
                "Connect a session before changing its privacy.".into(),
            );
            return;
        }
        if private
            && (!tab.transfer_queue_ready
                || tab.transfer_queue_loading
                || !tab.transfer_queue_entries.is_empty()
                || tab.transfer_queue_lock_held)
        {
            crate::set_status(
                &window,
                "Finish or remove the saved transfer queue before making this session private."
                    .into(),
            );
            return;
        }
        tab.private_session = private;
        if let Some(details) = tab.reconnect_details.as_mut() {
            details.private_session = private;
        }
        crate::set_active_session_privacy(&window, private);
        crate::set_status(
            &window,
            if private {
                "Private session enabled. Existing saved host keys are unchanged.".into()
            } else {
                "Private session disabled.".into()
            },
        );
        let tab_ref = privacy_workspace.borrow().active();
        let endpoint = tab.transfer_queue_endpoint.is_some();
        sync_remote_file_panel(&window, &tab);
        drop(tab);
        if !private && endpoint {
            load_browser_transfer_queue(
                tab_ref,
                Rc::clone(&privacy_workspace),
                privacy_window.clone(),
                false,
            );
        }
        refresh_tabs(&window, &privacy_workspace.borrow());
    });

    let weak_window = window.as_weak();
    let timer_workspace = Rc::clone(&workspace);
    let timer_search = Rc::clone(&search_request);
    let mut previous_active_id = workspace.borrow().active_id();
    let mut previous_review_visible = false;
    let timer = slint::Timer::default();
    timer.start(
        slint::TimerMode::Repeated,
        Duration::from_millis(24),
        move || {
            let Some(window) = weak_window.upgrade() else {
                return;
            };
            let (rows, columns) = terminal_grid(&window);
            let active_id = timer_workspace.borrow().active_id();
            let active_changed = active_id != previous_active_id;
            previous_active_id = active_id;
            let tab_snapshot = timer_workspace.borrow().tabs.clone();
            let placements = timer_workspace.borrow().pane_placements();
            let mut changed = active_changed;
            let mut tabs_changed = active_changed;
            let mut pane_views_changed = false;
            let mut active_state = BrowserState::Idle;

            for tab_ref in tab_snapshot {
                let mut tab = tab_ref.borrow_mut();
                let is_active = tab.id == active_id;
                let pane_size = if placements.len() > 1 {
                    placements
                        .iter()
                        .find(|(id, _)| *id == tab.id)
                        .map(|(_, rect)| crate::pane_terminal_grid(&window, *rect))
                } else if is_active {
                    Some((rows, columns))
                } else {
                    None
                };
                if let Some(size) = pane_size {
                    if tab.terminal.size() != size {
                        if let Err(error) = tab.terminal.resize(size.0, size.1, 0, 0) {
                            crate::set_status(
                                &window,
                                format!("Terminal resize failed: {error}").into(),
                            );
                        } else {
                            tab.reported_size = None;
                        }
                        if is_active {
                            changed = true;
                        }
                        pane_views_changed = true;
                    }
                    if tab.state == BrowserState::Running
                        && tab.reported_size != Some(size)
                        && let Some(socket) = tab.socket.as_ref()
                        && socket.ready_state() == WebSocket::OPEN
                        && let Ok(message) = serde_json::to_string(&serde_json::json!({
                            "type": "resize", "rows": size.0, "columns": size.1
                        }))
                        && socket.send_with_str(&message).is_ok()
                    {
                        tab.reported_size = Some(size);
                    }
                }

                let mut drained = 0_usize;
                while drained < 256 * 1024 {
                    let Some(chunk) = tab.output.pop_front() else {
                        break;
                    };
                    drained += chunk.len();
                    tab.queued_bytes = tab.queued_bytes.saturating_sub(chunk.len());
                    let old_revision = tab.terminal.context.revision;
                    for event in tab.terminal.process(&chunk) {
                        match event {
                            ghostty_vt::Event::PtyWrite(bytes) => {
                                let sent = tab.socket.as_ref().is_some_and(|socket| {
                                    socket.ready_state() == WebSocket::OPEN
                                        && socket.send_with_u8_array(&bytes).is_ok()
                                });
                                if !sent {
                                    tab.state = BrowserState::Failed(
                                        "terminal response could not reach the secure gateway"
                                            .to_owned(),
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
                    if placements.len() > 1 && placements.iter().any(|(id, _)| *id == tab.id) {
                        pane_views_changed = true;
                    }
                    if is_active {
                        changed = true;
                    }
                }
                if tab.terminal.advance_animations() {
                    if is_active {
                        changed = true;
                    } else if placements.len() > 1 && placements.iter().any(|(id, _)| *id == tab.id)
                    {
                        pane_views_changed = true;
                    }
                }
                if tab.state != tab.previous_state {
                    tab.previous_state = tab.state.clone();
                    tabs_changed = true;
                    if is_active {
                        changed = true;
                    }
                }
                if is_active {
                    active_state = tab.state.clone();
                }
            }

            let active = timer_workspace.borrow().active();
            let mut active = active.borrow_mut();
            window.set_connecting(active.state == BrowserState::Connecting);
            window.set_session_active(active.state == BrowserState::Running);
            window.set_ssh_reconnect_available(
                active.reconnect_details.is_some()
                    && matches!(
                        &active.state,
                        BrowserState::Closed | BrowserState::Failed(_)
                    ),
            );
            crate::set_active_session_privacy(&window, active.private_session);
            if active_changed {
                window.set_session_title(active.title.clone().into());
                window.set_history_offset(
                    active.terminal.history_state().0.min(i32::MAX as usize) as i32
                );
                window.set_search_query(active.search_query.clone().into());
                window.set_search_status(crate::translate_status("".into()));
                window.invoke_dismiss_review();
            }
            if let Some((query, backwards)) = timer_search.borrow_mut().take() {
                if query.is_empty() {
                    active.search_query.clear();
                    let _ = active.terminal.navigate_search("", backwards);
                    window.set_search_status(crate::translate_status("".into()));
                } else {
                    if query != active.search_query {
                        active.search_query = query;
                    }
                    let search_query = active.search_query.clone();
                    if let Some(found) = active.terminal.navigate_search(&search_query, backwards) {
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
            let review_visible = window.get_review_visible();
            if previous_review_visible && !review_visible {
                web_accessibility::hide_review();
            }
            previous_review_visible = review_visible;

            if changed {
                if let Err(error) = update_terminal_view(&window, &mut active.terminal) {
                    crate::set_status(&window, format!("Terminal render failed: {error}").into());
                }
                web_accessibility::update(window.get_terminal_accessible_text().as_str());
                window.set_session_title(active.title.clone().into());
                let status = match &active_state {
                    BrowserState::Connecting => {
                        "SSH · Connecting through secure gateway…".to_owned()
                    }
                    BrowserState::Running if actual_scrollback == 0 => {
                        format!("{} · xterm-256color", active.title)
                    }
                    BrowserState::Running => format!(
                        "{} · scrollback {actual_scrollback}/{history_limit} lines",
                        active.title
                    ),
                    BrowserState::Closed
                        if active.title == "No session" || active.title == "New session" =>
                    {
                        "No session · connect through a secure gateway".to_owned()
                    }
                    BrowserState::Closed => format!("{} · Session closed", active.title),
                    BrowserState::Failed(error) => format!("{} · {error}", active.title),
                    BrowserState::Idle => {
                        "Connect through a user-managed secure gateway".to_owned()
                    }
                };
                if !window.get_connection_panel_visible() {
                    crate::set_status(&window, status.into());
                }
            }
            if changed && placements.len() > 1 {
                pane_views_changed = true;
            }
            drop(active);
            if tabs_changed {
                refresh_tabs(&window, &timer_workspace.borrow());
            } else if pane_views_changed {
                refresh_workspace_panes(&window, &timer_workspace.borrow());
            }
            web_accessibility::sync_connection_controls(&window);
        },
    );
    timer
}
