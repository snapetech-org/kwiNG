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
use slint::ComponentHandle;
use std::cell::RefCell;
use std::collections::VecDeque;
use std::rc::Rc;
use std::time::Duration;
use wasm_bindgen::JsCast;
use wasm_bindgen::closure::Closure;
use wasm_bindgen_futures::{JsFuture, spawn_local};
use web_sys::{
    AbortController, BinaryType, CloseEvent, Event, File, Headers, HtmlInputElement, MessageEvent,
    Request, RequestInit, Response, Url, WebSocket,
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
    remote_files_supported: bool,
    remote_files_path: String,
    remote_files_entries: Vec<GatewayRemoteFileEntry>,
    remote_files_status: String,
    remote_text_preview_path: String,
    remote_text_preview_content: String,
    remote_text_preview_original: String,
    remote_text_preview_visible: bool,
    remote_files_pending_id: Option<u64>,
    remote_files_next_id: u64,
    remote_files_listing_entries: Vec<GatewayRemoteFileEntry>,
    pending_remote_transfer: Option<BrowserPendingTransfer>,
    remote_download: Option<BrowserDownload>,
    upload_input: Option<HtmlInputElement>,
    upload_handler: Option<Closure<dyn FnMut(Event)>>,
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
            remote_files_supported: false,
            remote_files_path: ".".to_owned(),
            remote_files_entries: Vec::new(),
            remote_files_status: String::new(),
            remote_text_preview_path: String::new(),
            remote_text_preview_content: String::new(),
            remote_text_preview_original: String::new(),
            remote_text_preview_visible: false,
            remote_files_pending_id: None,
            remote_files_next_id: 1,
            remote_files_listing_entries: Vec::new(),
            pending_remote_transfer: None,
            remote_download: None,
            upload_input: None,
            upload_handler: None,
        }
    }

    fn shutdown(&mut self) {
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
    }

    fn apply_queued_output(&mut self) {
        while let Some(chunk) = self.output.pop_front() {
            self.queued_bytes = self.queued_bytes.saturating_sub(chunk.len());
            self.terminal.process(&chunk);
        }
    }

    fn reset(&mut self, title: String, state: BrowserState, size: (u16, u16), theme: &str) {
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
    }
}

struct BrowserWorkspace {
    tabs: Vec<Rc<RefCell<BrowserTab>>>,
    recently_closed: VecDeque<Rc<RefCell<BrowserTab>>>,
    pane_layout: crate::pane_layout::PaneLayout,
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
        self.pane_ids().len() < 4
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
        (self.pane_layout.template(), self.pane_layout.active_index())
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

    fn can_restore_closed_tab(&self) -> bool {
        !self.recently_closed.is_empty()
    }

    fn restore_closed_tab(&mut self) -> bool {
        let Some(tab) = self.recently_closed.pop_front() else {
            return false;
        };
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
        window.set_active_session_private(tab.private_session);
    }
    window.set_active_workspace_tab_index(workspace.active_index() as i32);
    window.set_workspace_can_move_left(workspace.active_index() > 0);
    window.set_workspace_can_move_right(workspace.active_index() + 1 < workspace.tabs.len());
    window.set_workspace_can_restore(workspace.can_restore_closed_tab());
    window.set_workspace_can_split(workspace.can_split_pane());
    refresh_workspace_panes(window, workspace);
}

fn refresh_workspace_panes(window: &MainWindow, workspace: &BrowserWorkspace) {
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
                window.set_status(format!("Terminal pane resize failed: {error}").into());
                continue;
            }
            tab.reported_size = None;
        }
        if let Err(error) = tab.terminal.set_cell_pixel_size(
            window.get_cell_width().ceil().max(1.0) as u32,
            window.get_cell_height().ceil().max(1.0) as u32,
        ) {
            window.set_status(format!("Terminal pane render failed: {error}").into());
            continue;
        }
        let Ok((_, rows, images)) = tab.terminal.render() else {
            window.set_status("Terminal pane render failed.".into());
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
    window.set_session_title(tab.title.clone().into());
    window.set_active_session_private(tab.private_session);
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
    window.set_search_status("".into());
    let remote_files_supported = tab.state == BrowserState::Running && tab.remote_files_supported;
    window.set_remote_files_supported(remote_files_supported);
    window.set_remote_file_transfers_supported(remote_files_supported);
    window.set_remote_files_visible(false);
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
    window.set_remote_files_status(tab.remote_files_status.clone().into());
    window.set_remote_files_operation_pending(tab.remote_files_pending_id.is_some());
    window.set_remote_files_text_preview_path(tab.remote_text_preview_path.clone().into());
    window.set_remote_files_text_preview_content(tab.remote_text_preview_content.clone().into());
    window.set_remote_files_text_preview_original(tab.remote_text_preview_original.clone().into());
    window.set_remote_files_text_preview_visible(false);
    window.set_remote_files_text_discard_review_visible(false);
    window.set_remote_files_transfer_review_visible(false);
    if let Err(error) = update_terminal_view(window, &mut tab.terminal) {
        window.set_status(format!("Terminal render failed: {error}").into());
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
    window.set_remote_files_status(tab.remote_files_status.clone().into());
    window.set_remote_files_operation_pending(tab.remote_files_pending_id.is_some());
    window.set_remote_files_text_preview_path(tab.remote_text_preview_path.clone().into());
    window.set_remote_files_text_preview_content(tab.remote_text_preview_content.clone().into());
    window.set_remote_files_text_preview_original(tab.remote_text_preview_original.clone().into());
    window.set_remote_files_text_preview_visible(supported && tab.remote_text_preview_visible);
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

fn save_browser_download(name: &str, chunks: &[Vec<u8>]) -> Result<(), String> {
    let window = web_sys::window().ok_or_else(|| "Browser window is unavailable.".to_owned())?;
    let document = window
        .document()
        .ok_or_else(|| "Browser document is unavailable.".to_owned())?;
    let parts = js_sys::Array::new();
    for chunk in chunks {
        parts.push(&js_sys::Uint8Array::from(chunk.as_slice()));
    }
    let blob = web_sys::Blob::new_with_u8_array_sequence(&parts)
        .map_err(|_| "Could not assemble the downloaded file.".to_owned())?;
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
            window.set_remote_files_status(
                "Remote file transfers are limited to 64 MiB per file.".into(),
            );
            return;
        }
        let name = match crate::remote_files::validate_new_directory_name(&file.name()) {
            Ok(name) => name.to_owned(),
            Err(error) => {
                window.set_remote_files_status(error.into());
                return;
            }
        };
        if crate::remote_files::entry_from_wire(&parent, &name, false, None).is_none() {
            window.set_remote_files_status("The remote file name or path is too long.".into());
            return;
        }
        let mut tab = tab_ref.borrow_mut();
        let existing = tab
            .remote_files_entries
            .iter()
            .find(|entry| entry.name == name);
        if existing.is_some_and(|entry| entry.is_directory) {
            window.set_remote_files_status(
                "A remote folder already uses this name. Choose another local file name.".into(),
            );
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
    file: File,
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
            window.set_status(format!("Could not apply terminal theme: {error}").into());
            return;
        }
        let active = workspace.active();
        if let Err(error) = update_terminal_view(&window, &mut active.borrow_mut().terminal) {
            window.set_status(format!("Could not redraw terminal theme: {error}").into());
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
            window.set_status("Connect through a gateway with remote file support first.".into());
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
        let path = match crate::remote_files::validate_deletable_path(path.as_str()) {
            Ok(path) => path.to_owned(),
            Err(error) => {
                window.set_remote_files_status(error.into());
                return;
            }
        };
        let tab_ref = remote_preview_workspace.borrow().active();
        let mut tab = tab_ref.borrow_mut();
        match send_remote_request(
            &mut tab,
            "remote-preview",
            serde_json::json!({ "path": path }),
        ) {
            Ok(_) => {
                tab.remote_files_status = "Loading remote text preview…".to_owned();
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
                window.set_remote_files_status(error.into());
                return;
            }
        };
        let text = text.to_string();
        if let Err(error) = crate::remote_files::decode_text_preview(text.as_bytes()) {
            window.set_remote_files_status(error.into());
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
            window.set_remote_files_status(error.into());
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
                window.set_remote_files_status(error.into());
                return;
            }
        };
        let tab_ref = remote_download_workspace.borrow().active();
        let mut tab = tab_ref.borrow_mut();
        tab.pending_remote_transfer = Some(BrowserPendingTransfer::Download {
            remote_path: remote_path.clone(),
        });
        window.set_remote_files_transfer_kind("download".into());
        window.set_remote_files_transfer_remote_path(remote_path.into());
        window.set_remote_files_transfer_local_path("Browser download".into());
        window.set_remote_files_transfer_overwrite(false);
        window.set_remote_files_transfer_review_visible(true);
        window.set_remote_files_operation_pending(true);
        window.set_remote_files_status("Review the remote download.".into());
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
            window.set_remote_files_status("The pending file transfer expired.".into());
            return;
        };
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
            let active_id = tab_ref.borrow().id;
            spawn_local(async move {
                let progress_tab = weak_tab.clone();
                let progress_workspace = weak_workspace.clone();
                let progress_window = weak_window.clone();
                if let Err(error) =
                    send_browser_upload_chunks(socket.clone(), id, file, move |completed, total| {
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
                            .is_some_and(|workspace| workspace.borrow().active_id() == active_id)
                            && let Some(window) = progress_window.upgrade()
                        {
                            sync_remote_file_panel(&window, &tab);
                        }
                    })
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
                            .is_some_and(|workspace| workspace.borrow().active_id() == active_id)
                            && let Some(window) = weak_window.upgrade()
                        {
                            sync_remote_file_panel(&window, &tab);
                        }
                    }
                }
            });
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
            remote_close_workspace
                .borrow()
                .active()
                .borrow_mut()
                .pending_remote_transfer = None;
            window.set_remote_files_visible(false);
            window.set_remote_files_text_preview_visible(false);
            window.set_remote_files_text_preview_content("".into());
            window.set_remote_files_text_preview_original("".into());
            window.set_remote_files_text_discard_review_visible(false);
            let tab_ref = remote_close_workspace.borrow().active();
            let mut tab = tab_ref.borrow_mut();
            tab.remote_text_preview_visible = false;
            tab.remote_text_preview_content.clear();
            window.set_remote_files_delete_review_visible(false);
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
                window.set_workspace_layout_status("Saved the current pane arrangement.".into());
            }
            Err(error) => window.set_workspace_layout_status(error.into()),
        }
    });

    let restore_layout_workspace = Rc::clone(&workspace);
    let restore_layout_window = window.as_weak();
    window.on_restore_workspace_layout(move |name| {
        let Some(window) = restore_layout_window.upgrade() else {
            return;
        };
        if window.get_connecting() {
            window.set_workspace_layout_status("Wait for the connection attempt to finish.".into());
            return;
        }
        let Some(layout) = workspace_layouts::find(name.as_str()) else {
            window.set_workspace_layout_status("Saved workspace layout was not found.".into());
            crate::refresh_saved_workspace_layouts(&window);
            return;
        };
        if !restore_layout_workspace.borrow_mut().restore_layout(
            &layout.root,
            layout.active_pane,
            terminal_grid(&window),
        ) {
            window.set_workspace_layout_status("The saved workspace layout is invalid.".into());
            return;
        }
        let workspace = restore_layout_workspace.borrow();
        let active = workspace.active();
        show_active_tab(&window, &mut active.borrow_mut());
        refresh_tabs(&window, &workspace);
        window.set_settings_visible(false);
        window.set_workspace_layout_status(
            "Opened fresh sessions from the saved layout. No remote connection was resumed.".into(),
        );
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
                window.set_workspace_layout_status("Removed the saved layout.".into());
            }
            Ok(false) => window.set_workspace_layout_status("Saved layout was not found.".into()),
            Err(error) => window.set_workspace_layout_status(error.into()),
        }
    });

    window.set_status("Connect through a user-managed secure gateway".into());
    refresh_tabs(window, &workspace.borrow());

    let callback_search = Rc::clone(&search_request);
    window.on_search_terminal(move |query, backwards| {
        *callback_search.borrow_mut() = Some((query.to_string(), backwards));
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
        window.set_status("New tab · connect through a secure gateway".into());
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
        window.set_status("Split pane · connect through a secure gateway".into());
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
        window.set_status("Restored tab · session remains disconnected".into());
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
    let send = Rc::new(move |bytes: &[u8]| {
        let Some(window) = send_window.upgrade() else {
            return;
        };
        if bytes.is_empty() || window.get_connection_panel_visible() || window.get_connecting() {
            return;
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
    });
    let literal = Rc::clone(&send);
    window.on_send_text(move |text| literal(text.as_str().as_bytes()));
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
    window.on_request_terminal_paste(move |text| {
        let Some(window) = request_paste_window.upgrade() else {
            return;
        };
        if !window.get_input_ready() {
            return;
        }
        let pasted = Zeroizing::new(text.to_string());
        match crate::paste::assess(&pasted) {
            crate::paste::PasteAssessment::Empty => {}
            crate::paste::PasteAssessment::Send => {
                let target = request_target();
                if let Some(bytes) = crate::paste::Review::new(target, pasted).encode(target) {
                    request_paste_send(&bytes);
                }
            }
            crate::paste::PasteAssessment::Review => {
                let mut pending = request_paste_pending.borrow_mut();
                if pending.is_some() {
                    return;
                }
                window.set_terminal_paste_text(crate::paste::review_preview(&pasted).into());
                *pending = Some(crate::paste::Review::new(request_target(), pasted));
                window.set_terminal_paste_review_visible(true);
            }
            crate::paste::PasteAssessment::TooLarge => {
                window.set_status("Clipboard text exceeds the 64 KiB paste limit.".into());
            }
        }
    });
    let confirm_paste_pending = Rc::clone(&pending_paste);
    let confirm_paste_send = Rc::clone(&send);
    let confirm_paste_window = window.as_weak();
    window.on_confirm_terminal_paste(move || {
        let Some(window) = confirm_paste_window.upgrade() else {
            confirm_paste_pending.borrow_mut().take();
            return;
        };
        let Some(text) = confirm_paste_pending.borrow_mut().take() else {
            return;
        };
        window.set_terminal_paste_text("".into());
        if window.get_input_ready() && let Some(bytes) = text.encode(paste_target()) {
            confirm_paste_send(&bytes);
        } else {
            window.set_status("Paste canceled. The session, privileges or paste mode changed, or no safe text remains.".into());
        }
        window.invoke_dismiss_terminal_paste_review();
    });
    let cancel_paste_pending = Rc::clone(&pending_paste);
    window.on_cancel_terminal_paste(move || {
        cancel_paste_pending.borrow_mut().take();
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
            window.set_status("Could not encode the SSH authentication response".into());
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
            window.set_status("Waiting for the SSH server to verify the response…".into());
        } else {
            window.set_status(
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
              private_session| {
            let Some(window) = connect_window.upgrade() else { return };
            window.set_ssh_password("".into());
            window.set_gateway_token("".into());
            if use_agent || use_private_key || !private_key_passphrase.is_empty() {
                window.set_status(
                    "Native SSH agents and private keys are not available through the browser gateway.".into(),
                );
                return;
            }
            let target = connect_workspace.borrow().active();
            if matches!(target.borrow().state, BrowserState::Connecting | BrowserState::Running) {
                window.set_status("Disconnect the current gateway session first".into());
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
                window.set_status("Enter the HTTPS gateway origin only, such as https://gateway.example".into());
                return;
            };
            if gateway_token.len() < 32 {
                window.set_ssh_password("".into());
                window.set_gateway_token("".into());
                window.set_status("Gateway token must contain at least 32 characters".into());
                return;
            }
            let Ok(controller) = AbortController::new() else {
                window.set_status("This browser cannot cancel gateway requests".into());
                return;
            };
            let signal = controller.signal();
            let (rows, columns) = terminal_grid(&window);
            let theme = window.get_theme_name();
            let label = format!("SSH · {username}@{host}:{port}");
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
            target.borrow_mut().abort = Some(controller);
            window.set_session_title(label.into());
            window.set_connecting(true);
            window.set_session_active(false);
            window.set_connection_panel_visible(false);
            window.set_status("Requesting a one-use secure gateway ticket…".into());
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
                            surface.set_status("Could not obtain a secure gateway ticket".into());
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
                            surface.set_status("Could not open the secure gateway socket".into());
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
                let onmessage = Closure::<dyn FnMut(MessageEvent)>::new(move |event: MessageEvent| {
                    if let Some(text) = event.data().as_string() {
                        if let Ok(status) = serde_json::from_str::<GatewayStatus>(&text)
                            && status.kind == "status"
                        {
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
                                    window.set_status("SSH session connected through the secure gateway".into());
                                } else if status.state == "authentication" {
                                    window.set_connecting(true);
                                    window.set_session_active(false);
                                    window.set_authentication_name(status.name.clone().into());
                                    window.set_authentication_instructions(status.instructions.clone().into());
                                    window.set_authentication_prompt(status.prompt.clone().into());
                                    window.set_authentication_echo(status.echo.unwrap_or(false));
                                    window.set_authentication_response("".into());
                                    window.set_authentication_prompt_visible(true);
                                    window.set_status(status.message.clone().into());
                                } else if status.state == "failed" {
                                    window.set_authentication_prompt_visible(false);
                                    window.set_authentication_response("".into());
                                    window.set_status(format!("SSH gateway: {}", status.message).into());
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
                        } else if let Ok(remote) = serde_json::from_str::<GatewayRemoteFilesMessage>(&text)
                            && let Some(status) = receive_remote_files_message(&mut message_tab.borrow_mut(), remote)
                            && message_workspace.borrow().active_id() == tab_id
                            && let Some(window) = message_window.upgrade()
                        {
                            let tab = message_tab.borrow();
                            sync_remote_file_panel(&window, &tab);
                            window.set_remote_files_status(status.into());
                            if tab.remote_files_pending_id.is_none() {
                                window.set_remote_files_transfer_review_visible(false);
                                window.set_remote_files_transfer_kind("".into());
                            }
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
                                window.set_status("Gateway output exceeded the browser buffer limit".into());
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
        window.set_status("Session disconnected".into());
        window.set_terminal_accessible_text("".into());
        window.set_terminal_rows(Default::default());
        window.set_history_offset(0);
        window.set_search_query("".into());
        window.set_search_status("".into());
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
            window.set_status("Connect a session before changing its privacy.".into());
            return;
        }
        tab.private_session = private;
        window.set_active_session_private(private);
        window.set_status(if private {
            "Private session enabled. Existing saved host keys are unchanged.".into()
        } else {
            "Private session disabled.".into()
        });
        drop(tab);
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
                            window.set_status(format!("Terminal resize failed: {error}").into());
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
            window.set_active_session_private(active.private_session);
            if active_changed {
                window.set_session_title(active.title.clone().into());
                window.set_history_offset(
                    active.terminal.history_state().0.min(i32::MAX as usize) as i32
                );
                window.set_search_query(active.search_query.clone().into());
                window.set_search_status("".into());
                window.invoke_dismiss_review();
            }
            if let Some((query, backwards)) = timer_search.borrow_mut().take() {
                if query.is_empty() {
                    active.search_query.clear();
                    let _ = active.terminal.navigate_search("", backwards);
                    window.set_search_status("".into());
                } else {
                    if query != active.search_query {
                        active.search_query = query;
                    }
                    let search_query = active.search_query.clone();
                    if let Some(found) = active.terminal.navigate_search(&search_query, backwards) {
                        window.set_history_offset(found.scrollback_offset as i32);
                        window.set_search_status(
                            format!("Match {} of {}", found.index, found.total).into(),
                        );
                    } else if active.terminal.search_pending() {
                        window.set_search_status("Searching…".into());
                    } else {
                        window.set_search_status("No matches".into());
                    }
                }
                changed = true;
            }
            if let Some(found) = active.terminal.advance_search() {
                window.set_history_offset(found.scrollback_offset as i32);
                window
                    .set_search_status(format!("Match {} of {}", found.index, found.total).into());
                changed = true;
            } else if active.terminal.search_pending() {
                window.set_search_status("Searching…".into());
            } else if active.terminal.search_has_matches() == Some(false) {
                window.set_search_status("No matches".into());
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
                    window.set_status(format!("Terminal render failed: {error}").into());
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
                    window.set_status(status.into());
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
