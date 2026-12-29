// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use crate::{TerminalRow, TerminalSegment, terminal_search::SearchMatch};
use anyhow::{Context, Result};
use ghostty_vt::{
    Event, Terminal, TerminalOptions,
    fmt::{Format, Formatter, FormatterOptions},
    key::{Action, Encoder as KeyEncoder, Event as KeyEvent, Key, Mods},
    mouse::{
        Action as MouseAction, Button as MouseButton, Encoder as MouseEncoder, EncoderSize,
        Event as MouseEvent, Position as MousePosition,
    },
    render::{CellIterator, RenderState, RowIterator},
    screen::{CellWide, RowSemanticPrompt},
    search::{Search, Status as SearchStatus},
    selection::Selection,
    style::RgbColor,
    terminal::{Point, PointCoordinate, PointSpace, ScrollViewport},
};
use slint::Color;
use std::collections::VecDeque;
use std::rc::Rc;

const MAX_SCROLLBACK_BYTES: usize = 10 * 1024 * 1024;
const MAX_SCROLLBACK_LINES: usize = 10_000;
const SEARCH_STEPS_PER_CALL: usize = 4;
const MAX_QUEUED_SEARCH_STEPS: usize = 128;
const MAX_HYPERLINK_URI_BYTES: usize = 4096;
const DEFAULT_FOREGROUND: RgbColor = RgbColor {
    r: 216,
    g: 222,
    b: 232,
};
const DEFAULT_BACKGROUND: RgbColor = RgbColor {
    r: 13,
    g: 17,
    b: 23,
};

/// Per-session terminal state shared by the native and WebAssembly clients.
/// All libghostty handles stay on the Slint event-loop thread.
pub struct TerminalCore {
    terminal: Terminal,
    key_encoder: KeyEncoder,
    mouse_encoder: MouseEncoder,
    mouse_buttons: u16,
    render_state: RenderState,
    row_iterator: RowIterator,
    cell_iterator: CellIterator,
    search: Search,
    search_query: String,
    pending_search_steps: VecDeque<bool>,
    selected_search_row: Option<usize>,
}

impl TerminalCore {
    pub fn new(rows: u16, columns: u16) -> Self {
        let mut terminal = Terminal::new(TerminalOptions {
            rows,
            cols: columns,
            max_scrollback: MAX_SCROLLBACK_BYTES,
        })
        .expect("libghostty-vt terminal allocation failed");
        terminal
            .set_scrollback_max_lines(Some(MAX_SCROLLBACK_LINES))
            .expect("libghostty-vt rejected the scrollback limit");
        terminal
            .set_default_fg_color(Some(DEFAULT_FOREGROUND))
            .expect("libghostty-vt rejected the default foreground");
        terminal
            .set_default_bg_color(Some(DEFAULT_BACKGROUND))
            .expect("libghostty-vt rejected the default background");
        terminal.set_clipboard_write_policy(ghostty_vt::terminal::ClipboardWritePolicy::Deny);
        terminal
            .set_clipboard_write_max_bytes(Some(1024 * 1024))
            .expect("libghostty-vt rejected the clipboard limit");
        let search = Search::new(&terminal).expect("libghostty-vt search allocation failed");
        let key_encoder = KeyEncoder::new().expect("libghostty-vt key encoder allocation failed");
        let mouse_encoder =
            MouseEncoder::new().expect("libghostty-vt mouse encoder allocation failed");
        Self {
            terminal,
            key_encoder,
            mouse_encoder,
            mouse_buttons: 0,
            render_state: RenderState::new().expect("libghostty-vt render-state allocation failed"),
            row_iterator: RowIterator::new().expect("libghostty-vt row iterator allocation failed"),
            cell_iterator: CellIterator::new()
                .expect("libghostty-vt cell iterator allocation failed"),
            search,
            search_query: String::new(),
            pending_search_steps: VecDeque::new(),
            selected_search_row: None,
        }
    }

    pub fn process(&mut self, bytes: &[u8]) -> Vec<Event> {
        self.terminal.vt_write(bytes);
        if !self.search_query.is_empty() {
            let _ = self.search.feed(&self.terminal);
        }
        self.terminal.events().collect()
    }

    pub fn resize(
        &mut self,
        rows: u16,
        columns: u16,
        cell_width: u32,
        cell_height: u32,
    ) -> Result<()> {
        self.terminal
            .resize(columns, rows, cell_width, cell_height)
            .context("resize libghostty-vt terminal")?;
        Ok(())
    }

    pub fn size(&self) -> (u16, u16) {
        (
            self.terminal.rows().unwrap_or(0),
            self.terminal.cols().unwrap_or(0),
        )
    }

    pub fn application_cursor(&self) -> bool {
        self.terminal
            .mode(ghostty_vt::terminal::Mode::DECCKM)
            .unwrap_or(false)
    }

    /// Encode an input key using the active terminal modes, including xterm
    /// modifyOtherKeys and the Kitty keyboard protocol when the application
    /// enables either one.
    pub fn encode_key(
        &mut self,
        text: &str,
        name: &str,
        control: bool,
        alt: bool,
        shift: bool,
    ) -> Vec<u8> {
        self.encode_key_action(text, name, control, alt, shift, Action::Press)
    }

    pub fn repeat_key(
        &mut self,
        text: &str,
        name: &str,
        control: bool,
        alt: bool,
        shift: bool,
    ) -> Vec<u8> {
        self.encode_key_action(text, name, control, alt, shift, Action::Repeat)
    }

    pub fn release_key(
        &mut self,
        text: &str,
        name: &str,
        control: bool,
        alt: bool,
        shift: bool,
    ) -> Vec<u8> {
        self.encode_key_action(text, name, control, alt, shift, Action::Release)
    }

    fn encode_key_action(
        &mut self,
        text: &str,
        name: &str,
        control: bool,
        alt: bool,
        shift: bool,
        action: Action,
    ) -> Vec<u8> {
        if action == Action::Press && control && shift && !alt && text.eq_ignore_ascii_case("c") {
            return b"\x1b[99;6u".to_vec();
        }
        let Some(key) = key_from_name(name).or_else(|| key_from_text(text)) else {
            return Vec::new();
        };
        let mut event = KeyEvent::new().expect("libghostty-vt key event allocation failed");
        let mut mods = Mods::empty();
        if control {
            mods.insert(Mods::CTRL);
        }
        if alt {
            mods.insert(Mods::ALT);
        }
        if shift || name == "backtab" {
            mods.insert(Mods::SHIFT);
        }
        event.set_action(action).set_key(key).set_mods(mods);
        if !text.is_empty() && !text.chars().any(char::is_control) {
            event.set_utf8(Some(text.to_owned()));
        }
        if let Some(unshifted) = text.chars().next().and_then(unshifted_key) {
            event.set_unshifted_codepoint(unshifted);
        }

        self.key_encoder.set_options_from_terminal(&self.terminal);
        let mut bytes = Vec::with_capacity(16);
        self.key_encoder
            .encode_to_vec(&event, &mut bytes)
            .expect("libghostty-vt key encoding failed");
        bytes
    }

    /// Encode a pointer event when the running terminal application has asked
    /// the host to report mouse input. `None` means normal selection or
    /// scrollback handling should continue.
    pub fn encode_mouse_event(
        &mut self,
        action: MouseAction,
        button: Option<MouseButton>,
        position: MousePosition,
        size: EncoderSize,
        control: bool,
        alt: bool,
        shift: bool,
    ) -> Option<Vec<u8>> {
        let button_mask = match button {
            Some(MouseButton::Left) => 1,
            Some(MouseButton::Right) => 2,
            Some(MouseButton::Middle) => 4,
            _ => 0,
        };
        let tracking = self.terminal.is_mouse_tracking().unwrap_or(false);
        if !tracking {
            if action == MouseAction::Release {
                self.mouse_buttons &= !button_mask;
                self.mouse_encoder
                    .set_any_button_pressed(self.mouse_buttons != 0);
            }
            return None;
        }

        if action == MouseAction::Press {
            self.mouse_buttons |= button_mask;
        }

        self.mouse_encoder
            .set_options_from_terminal(&self.terminal)
            .set_size(size)
            .set_any_button_pressed(self.mouse_buttons != 0)
            .set_track_last_cell(true);

        let mut modifiers = Mods::empty();
        if control {
            modifiers.insert(Mods::CTRL);
        }
        if alt {
            modifiers.insert(Mods::ALT);
        }
        if shift {
            modifiers.insert(Mods::SHIFT);
        }

        let mut event = MouseEvent::new().expect("libghostty-vt mouse event allocation failed");
        event
            .set_action(action)
            .set_button(button)
            .set_mods(modifiers)
            .set_position(position);
        let mut bytes = Vec::with_capacity(32);
        self.mouse_encoder
            .encode_to_vec(&event, &mut bytes)
            .expect("libghostty-vt mouse encoding failed");

        if action == MouseAction::Release {
            self.mouse_buttons &= !button_mask;
            self.mouse_encoder
                .set_any_button_pressed(self.mouse_buttons != 0);
        }
        Some(bytes)
    }

    /// Route a Slint pointer action, using 3 and 4 for wheel up/down. The
    /// wheel count is capped so one large touchpad delta cannot flood a PTY.
    pub fn encode_pointer_event(
        &mut self,
        action: i32,
        button: i32,
        position: MousePosition,
        size: EncoderSize,
        control: bool,
        alt: bool,
        shift: bool,
    ) -> Option<Vec<u8>> {
        let (mouse_action, mouse_button, count) = match action {
            0 => (MouseAction::Press, Some(pointer_button(button)?), 1),
            1 => (MouseAction::Release, Some(pointer_button(button)?), 1),
            2 => (
                MouseAction::Motion,
                if button == 0 {
                    None
                } else {
                    Some(pointer_button(button)?)
                },
                1,
            ),
            3 => (
                MouseAction::Press,
                Some(MouseButton::Four),
                button.clamp(1, 64),
            ),
            4 => (
                MouseAction::Press,
                Some(MouseButton::Five),
                button.clamp(1, 64),
            ),
            _ => return None,
        };
        let mut bytes = Vec::with_capacity(32 * count as usize);
        for _ in 0..count {
            bytes.extend(self.encode_mouse_event(
                mouse_action,
                mouse_button,
                position,
                size,
                control,
                alt,
                shift,
            )?);
        }
        Some(bytes)
    }

    pub fn history_state(&self) -> (usize, usize) {
        if self.is_alternate_screen() {
            return (0, 0);
        }
        let Ok(scrollbar) = self.terminal.scrollbar() else {
            return (0, 0);
        };
        let total = scrollbar.total as usize;
        let viewport_rows = scrollbar.len as usize;
        let history = total.saturating_sub(viewport_rows);
        let viewport_top = (scrollbar.offset as usize).min(history);
        (history.saturating_sub(viewport_top), history)
    }

    pub fn set_history_offset(&mut self, requested: usize) -> (usize, usize, bool) {
        let (current, history) = self.history_state();
        let target = if self.is_alternate_screen() {
            0
        } else {
            requested.min(history)
        };
        if target != current {
            let top = history.saturating_sub(target);
            self.terminal.scroll_viewport(ScrollViewport::Row(top));
        }
        let (actual, history) = self.history_state();
        (actual, history, actual != current)
    }

    pub fn navigate_search(&mut self, query: &str, backwards: bool) -> Option<SearchMatch> {
        let query = query.trim();
        if query.is_empty() {
            let _ = self.search.set_needle(&self.terminal, None);
            self.search_query.clear();
            self.pending_search_steps.clear();
            self.selected_search_row = None;
            return None;
        }

        let changed_query = query != self.search_query;
        if changed_query {
            self.search.set_needle(&self.terminal, Some(query)).ok()?;
            self.search_query = query.to_owned();
            self.pending_search_steps.clear();
            self.selected_search_row = None;
        }
        if self.pending_search_steps.len() < MAX_QUEUED_SEARCH_STEPS {
            self.pending_search_steps
                .push_back(if changed_query { !backwards } else { backwards });
        }
        self.advance_search()
    }

    /// Make bounded progress on an active search and apply any queued
    /// navigation once the index is caught up with the terminal.
    pub fn advance_search(&mut self) -> Option<SearchMatch> {
        if self.search_query.is_empty() {
            return None;
        }

        for _ in 0..SEARCH_STEPS_PER_CALL {
            match self.search.status().ok()? {
                SearchStatus::Complete => break,
                SearchStatus::FeedRequired => self.search.feed(&self.terminal).ok()?,
                SearchStatus::Running => {
                    if self.search.tick().ok()? == SearchStatus::Complete {
                        break;
                    }
                }
            }
        }

        if self.search.status().ok()? != SearchStatus::Complete
            || self.pending_search_steps.is_empty()
        {
            return None;
        }

        let total = self.search.total_matches().ok()?;
        if total == 0 {
            self.pending_search_steps.clear();
            self.selected_search_row = None;
            return None;
        }

        let mut selected = None;
        while let Some(select_next) = self.pending_search_steps.pop_front() {
            let moved = if select_next {
                self.search.select_next(&self.terminal)
            } else {
                self.search.select_prev(&self.terminal)
            }
            .ok()?;
            if !moved && self.search.selected_index().ok()?.is_none() {
                self.pending_search_steps.clear();
                self.selected_search_row = None;
                return None;
            }
            selected = self.current_search_match(total);
        }
        selected
    }

    pub fn search_pending(&self) -> bool {
        !self.pending_search_steps.is_empty()
    }

    pub fn search_has_matches(&self) -> Option<bool> {
        if self.search_query.is_empty() || self.search.status().ok()? != SearchStatus::Complete {
            return None;
        }
        Some(self.search.total_matches().ok()? > 0)
    }

    fn current_search_match(&mut self, total: usize) -> Option<SearchMatch> {
        let selected_index = self
            .search
            .selected_index()
            .ok()??
            .min(total.saturating_sub(1));
        let selection = self.search.selected_match(&self.terminal).ok()??;
        let start = self
            .terminal
            .point_from_grid_ref(&selection.start(), PointSpace::Screen)
            .ok()??;
        let end = self
            .terminal
            .point_from_grid_ref(&selection.end(), PointSpace::Screen)
            .ok()??;
        let absolute_row = start.y.min(end.y) as usize;
        let (scrollback_offset, _) = self.history_state();
        let viewport_top = self.terminal.scrollbar().ok()?.offset as usize;
        let visible_row = absolute_row.saturating_sub(viewport_top);
        self.selected_search_row = Some(absolute_row);
        Some(SearchMatch {
            absolute_row,
            scrollback_offset,
            visible_row,
            index: selected_index.saturating_add(1),
            total,
        })
    }

    pub fn render(&mut self) -> Result<(String, Vec<TerminalRow>)> {
        let selected_search_row = self.selected_search_row;
        let viewport_top = self
            .terminal
            .scrollbar()
            .context("read libghostty-vt scroll position")?
            .offset as usize;
        let (render_state, row_iterator, cell_iterator) = (
            &mut self.render_state,
            &mut self.row_iterator,
            &mut self.cell_iterator,
        );
        let snapshot = render_state
            .update(&self.terminal)
            .context("capture libghostty-vt terminal frame")?;
        let colors = snapshot.colors().context("read terminal colors")?;
        let cursor = snapshot.cursor().context("read terminal cursor")?;
        let columns = snapshot.cols().context("read terminal width")?;
        let row_count = snapshot.rows().context("read terminal height")?;
        let mut rendered_rows = Vec::with_capacity(usize::from(row_count));
        let mut accessible_rows = Vec::with_capacity(usize::from(row_count));
        {
            let mut rows = row_iterator
                .update(&snapshot)
                .context("iterate terminal rows")?;
            while let Some(row) = rows.next() {
                let viewport_y = row.viewport_y().context("read terminal row position")?;
                if viewport_y < 0 || viewport_y >= i32::from(row_count) {
                    continue;
                }
                let row_index = viewport_y as usize;
                let absolute_row = viewport_top.saturating_add(row_index);
                let semantic_prompt = row
                    .raw_row()
                    .context("read terminal row")?
                    .semantic_prompt()
                    .context("read terminal row semantic prompt")?;
                let mut segments = Vec::<TerminalSegment>::new();
                let mut styles = Vec::<SegmentStyle>::new();
                let mut accessible_line = String::new();
                {
                    let mut cells = cell_iterator
                        .update(row)
                        .context("iterate terminal cells")?;
                    let mut column = 0_u16;
                    while column < columns {
                        if cells.next().is_none() {
                            break;
                        }
                        let raw = cells.raw_cell().context("read terminal cell")?;
                        let wide = raw.wide().context("read terminal cell width")?;
                        if matches!(wide, CellWide::SpacerTail | CellWide::SpacerHead) {
                            column = column.saturating_add(1);
                            continue;
                        }
                        let style = cells.style().context("read terminal cell style")?;
                        let mut foreground = cells
                            .fg_color()
                            .context("read terminal foreground")?
                            .unwrap_or(colors.foreground);
                        let mut background = cells
                            .bg_color()
                            .context("read terminal background")?
                            .unwrap_or(colors.background);
                        if style.inverse {
                            std::mem::swap(&mut foreground, &mut background);
                        }
                        let hyperlink =
                            if raw.has_hyperlink().context("check terminal hyperlink")? {
                                read_hyperlink(&self.terminal, row_index, column)?
                            } else {
                                String::new()
                            };
                        let style = SegmentStyle {
                            foreground: to_slint_color(foreground),
                            background: to_slint_color(background),
                            bold: style.bold,
                            italic: style.italic,
                            underline: style.underline != ghostty_vt::style::Underline::None
                                || !hyperlink.is_empty(),
                            dim: style.faint,
                            hyperlink,
                        };
                        let mut text = String::new();
                        cells
                            .graphemes_utf8(&mut text)
                            .context("read terminal grapheme")?;
                        if text.is_empty() {
                            text.push(' ');
                        }
                        accessible_line.push_str(&text);
                        let width = if wide == CellWide::Wide { 2 } else { 1 };
                        if styles.last() == Some(&style) {
                            if let Some(segment) = segments.last_mut() {
                                segment.text.push_str(&text);
                                segment.columns += width;
                            }
                        } else {
                            segments.push(TerminalSegment {
                                text: text.into(),
                                columns: width,
                                foreground: style.foreground,
                                background: style.background,
                                bold: style.bold,
                                italic: style.italic,
                                underline: style.underline,
                                dim: style.dim,
                                hyperlink: style.hyperlink.clone().into(),
                            });
                            styles.push(style);
                        }
                        column = column.saturating_add(1);
                    }
                }
                let cursor_visible = cursor.visible
                    && cursor
                        .viewport
                        .is_some_and(|position| usize::from(position.y) == row_index);
                let cursor_column = cursor
                    .viewport
                    .filter(|position| usize::from(position.y) == row_index)
                    .map_or(-1, |position| {
                        i32::from(position.x.min(columns.saturating_sub(1)))
                    });
                rendered_rows.push(TerminalRow {
                    columns: i32::from(columns),
                    cursor_column,
                    cursor_visible,
                    search_highlight: selected_search_row == Some(absolute_row),
                    segments: Rc::new(slint::VecModel::from(segments)).into(),
                });
                let accessible_line = accessible_line.trim_end();
                let accessible_line = match semantic_prompt {
                    RowSemanticPrompt::Prompt => format!("Prompt: {accessible_line}"),
                    RowSemanticPrompt::Continuation => {
                        format!("Prompt continuation: {accessible_line}")
                    }
                    RowSemanticPrompt::None => accessible_line.to_owned(),
                };
                accessible_rows.push(accessible_line);
            }
        }
        snapshot
            .clean()
            .context("clear terminal render dirtiness")?;
        Ok((accessible_rows.join("\n"), rendered_rows))
    }

    /// Return a safe OSC 8 target at a visible viewport cell. Hyperlink URIs
    /// are untrusted terminal output, so only ordinary web, mail, and local
    /// file URLs are exposed to the host opener.
    #[cfg(test)]
    pub fn hyperlink_at(&self, row: usize, column: u16) -> Result<String> {
        read_hyperlink(&self.terminal, row, column)
    }

    pub fn normalize_hyperlink_uri(value: &str) -> Option<String> {
        safe_hyperlink_uri(value)
    }
}

fn read_hyperlink(terminal: &Terminal, row: usize, column: u16) -> Result<String> {
    let (rows, columns) = (
        terminal.rows().context("read terminal row count")?,
        terminal.cols().context("read terminal column count")?,
    );
    if row >= usize::from(rows) || column >= columns {
        return Ok(String::new());
    }
    let reference = terminal
        .grid_ref(Point::Viewport(PointCoordinate {
            x: column,
            y: row as u32,
        }))
        .context("resolve terminal hyperlink cell")?;
    if !reference
        .cell()
        .context("read terminal hyperlink cell")?
        .has_hyperlink()
        .context("check terminal hyperlink cell")?
    {
        return Ok(String::new());
    }

    let mut bytes = [0; MAX_HYPERLINK_URI_BYTES];
    let Ok(len) = reference.hyperlink_uri(&mut bytes) else {
        return Ok(String::new());
    };
    let Ok(value) = std::str::from_utf8(&bytes[..len]) else {
        return Ok(String::new());
    };
    Ok(safe_hyperlink_uri(&value).unwrap_or_default())
}

impl TerminalCore {
    pub fn review_snapshot(
        &self,
        start: (i32, i32),
        end: (i32, i32),
    ) -> Result<(String, usize, usize)> {
        let (history_offset, history_len) = self.history_state();
        let viewport_top = history_len.saturating_sub(history_offset);
        let (rows, columns) = self.size();
        let point = |(y, x): (i32, i32)| PointCoordinate {
            x: x.clamp(0, i32::from(columns)) as u16,
            y: viewport_top
                .saturating_add(y.max(0).min(i32::from(rows.saturating_sub(1))) as usize)
                .min(u32::MAX as usize) as u32,
        };
        let start = point(start);
        let end = point(end);

        let mut full = Formatter::new(
            &self.terminal,
            FormatterOptions::new()
                .with_format(Format::Plain)
                .with_unwrap(true)
                .with_trim(true),
        )
        .context("create terminal review formatter")?;
        let text = String::from_utf8_lossy(&full.format_alloc()?).into_owned();
        let start_offset = self.prefix_len(start)?;
        let end_offset = self.prefix_len(end)?;
        Ok((text, start_offset, end_offset))
    }

    fn prefix_len(&self, point: PointCoordinate) -> Result<usize> {
        if point.y == 0 && point.x == 0 {
            return Ok(0);
        }
        let (_, columns) = self.size();
        let (end, append_newline) = if point.x == 0 {
            let previous_y = point.y.saturating_sub(1);
            let end = self
                .terminal
                .grid_ref(Point::Screen(PointCoordinate {
                    x: columns.saturating_sub(1),
                    y: previous_y,
                }))
                .context("resolve previous review row")?;
            (
                end,
                !end_row_is_wrapped(&self.terminal, previous_y, columns)?,
            )
        } else {
            let end = self
                .terminal
                .grid_ref(Point::Screen(PointCoordinate {
                    x: point.x.saturating_sub(1),
                    y: point.y,
                }))
                .context("resolve review selection boundary")?;
            (end, false)
        };
        let beginning = self
            .terminal
            .grid_ref(Point::Screen(PointCoordinate { x: 0, y: 0 }))
            .context("resolve start of terminal history")?;
        let selection = Selection::new(beginning, end, false);
        let mut formatter = Formatter::new(
            &self.terminal,
            FormatterOptions::new()
                .with_format(Format::Plain)
                .with_unwrap(true)
                .with_trim(true)
                .with_selection(&selection),
        )
        .context("create review boundary formatter")?;
        let mut length = formatter.format_alloc()?.len();
        if append_newline {
            length = length.saturating_add(1);
        }
        Ok(length)
    }

    pub(crate) fn is_alternate_screen(&self) -> bool {
        matches!(
            self.terminal.active_screen(),
            Ok(ghostty_vt::screen::Screen::Alternate)
        )
    }
}

#[derive(Clone, PartialEq)]
struct SegmentStyle {
    foreground: Color,
    background: Color,
    bold: bool,
    italic: bool,
    underline: bool,
    dim: bool,
    hyperlink: String,
}

fn safe_hyperlink_uri(value: &str) -> Option<String> {
    if value.is_empty()
        || value.len() > MAX_HYPERLINK_URI_BYTES
        || value.chars().any(char::is_control)
    {
        return None;
    }
    let url = url::Url::parse(value).ok()?;
    if !url.username().is_empty() || url.password().is_some() {
        return None;
    }
    match url.scheme() {
        "http" | "https" if url.host_str().is_some() => Some(url.to_string()),
        "mailto" if !url.path().is_empty() => Some(url.to_string()),
        "file" if !url.path().is_empty() => Some(url.to_string()),
        _ => None,
    }
}

fn to_slint_color(color: RgbColor) -> Color {
    Color::from_rgb_u8(color.r, color.g, color.b)
}

fn end_row_is_wrapped(terminal: &Terminal, row: u32, columns: u16) -> Result<bool> {
    if row >= terminal.total_rows().context("read total terminal rows")? as u32 {
        return Ok(false);
    }
    let reference = terminal
        .grid_ref(Point::Screen(PointCoordinate {
            x: columns.saturating_sub(1),
            y: row,
        }))
        .context("resolve terminal row wrap state")?;
    Ok(reference.row().context("read terminal row")?.is_wrapped()?)
}

fn key_from_name(name: &str) -> Option<Key> {
    let key = match name {
        "up" => Key::ArrowUp,
        "down" => Key::ArrowDown,
        "left" => Key::ArrowLeft,
        "right" => Key::ArrowRight,
        "home" => Key::Home,
        "end" => Key::End,
        "insert" => Key::Insert,
        "delete" => Key::Delete,
        "page-up" | "history-up" => Key::PageUp,
        "page-down" | "history-down" => Key::PageDown,
        "enter" => Key::Enter,
        "backspace" => Key::Backspace,
        "tab" | "backtab" => Key::Tab,
        "escape" => Key::Escape,
        name if name.starts_with('f') => {
            let number = name[1..].parse::<i32>().ok()?;
            if !(1..=24).contains(&number) {
                return None;
            }
            return Key::try_from(120 + number).ok();
        }
        _ => return None,
    };
    Some(key)
}

fn key_from_text(text: &str) -> Option<Key> {
    let mut chars = text.chars();
    let mut ch = chars.next()?;
    if chars.next().is_some() {
        return Some(Key::Unidentified);
    }
    if ('\u{1}'..='\u{1a}').contains(&ch) {
        ch = char::from_u32(u32::from(ch) + u32::from('a') - 1).unwrap_or(ch);
    }
    let value = match ch {
        'a'..='z' | 'A'..='Z' => 20 + i32::from(ch.to_ascii_lowercase() as u8 - b'a'),
        '0'..='9' => 6 + i32::from(ch as u8 - b'0'),
        '!' => 7,
        '@' => 8,
        '#' => 9,
        '$' => 10,
        '%' => 11,
        '^' => 12,
        '&' => 13,
        '*' => 14,
        '(' => 15,
        ')' => 6,
        '`' | '~' => 1,
        '\\' | '|' => 2,
        '[' | '{' => 3,
        ']' | '}' => 4,
        ',' | '<' => 5,
        '=' | '+' => 16,
        '-' | '_' => 46,
        '.' | '>' => 47,
        '\'' | '"' => 48,
        ';' | ':' => 49,
        '/' | '?' => 50,
        ' ' => 63,
        _ => return Some(Key::Unidentified),
    };
    Key::try_from(value).ok()
}

fn unshifted_key(ch: char) -> Option<char> {
    match ch {
        'A'..='Z' => Some(ch.to_ascii_lowercase()),
        '!' => Some('1'),
        '@' => Some('2'),
        '#' => Some('3'),
        '$' => Some('4'),
        '%' => Some('5'),
        '^' => Some('6'),
        '&' => Some('7'),
        '*' => Some('8'),
        '(' => Some('9'),
        ')' => Some('0'),
        '~' => Some('`'),
        '|' => Some('\\'),
        '{' => Some('['),
        '}' => Some(']'),
        '<' => Some(','),
        '>' => Some('.'),
        '+' => Some('='),
        '_' => Some('-'),
        '"' => Some('\''),
        ':' => Some(';'),
        '?' => Some('/'),
        ch if ch.is_ascii() => Some(ch),
        _ => None,
    }
}

fn pointer_button(button: i32) -> Option<MouseButton> {
    match button {
        1 => Some(MouseButton::Left),
        2 => Some(MouseButton::Right),
        3 => Some(MouseButton::Middle),
        _ => None,
    }
}

#[cfg(test)]
mod tests {
    use super::TerminalCore;
    use ghostty_vt::mouse::{
        Action as MouseAction, Button as MouseButton, EncoderSize, Position as MousePosition,
    };

    fn finish_search(
        terminal: &mut TerminalCore,
        query: &str,
        backwards: bool,
    ) -> Option<super::SearchMatch> {
        if let Some(found) = terminal.navigate_search(query, backwards) {
            return Some(found);
        }
        for _ in 0..512 {
            if let Some(found) = terminal.advance_search() {
                return Some(found);
            }
            if !terminal.search_pending() {
                return None;
            }
        }
        None
    }

    #[test]
    fn renders_plain_text_unicode_and_application_cursor_mode() {
        let mut terminal = TerminalCore::new(2, 8);
        terminal.process("hello\r\n界".as_bytes());
        assert_eq!(terminal.render().unwrap().0, "hello\n界");

        assert_eq!(
            terminal.encode_key("", "up", false, false, false),
            b"\x1b[A"
        );
        terminal.process(b"\x1b[?1h");
        assert!(terminal.application_cursor());
        assert_eq!(
            terminal.encode_key("", "up", false, false, false),
            b"\x1bOA"
        );
    }

    #[test]
    fn accessible_text_announces_semantic_prompt_rows() {
        let mut terminal = TerminalCore::new(2, 32);
        terminal.process(b"\x1b]133;A\x07user@host$ \x1b]133;B\x07whoami\x1b]133;C\x07\r\nuser");

        let (accessible_text, _) = terminal.render().unwrap();
        assert!(accessible_text.starts_with("Prompt: user@host$ whoami"));
        assert!(accessible_text.contains("\nuser"));
    }

    #[test]
    fn renders_only_supported_osc8_hyperlink_targets() {
        let mut terminal = TerminalCore::new(2, 32);
        terminal.process(b"\x1b]8;;https://example.com/docs\x1b\\docs\x1b]8;;\x1b\\ javascript");

        let (_, rows) = terminal.render().unwrap();
        use slint::Model;
        let segment = (0..rows[0].segments.row_count())
            .filter_map(|index| rows[0].segments.row_data(index))
            .find(|segment| segment.text.as_str() == "docs")
            .expect("linked text segment");
        assert_eq!(segment.hyperlink.as_str(), "https://example.com/docs");
        assert!(segment.underline);

        terminal.process(b"\r\n\x1b]8;;javascript:alert(1)\x1b\\blocked\x1b]8;;\x1b\\");
        let (_, rows) = terminal.render().unwrap();
        assert!(
            (0..rows[1].segments.row_count())
                .filter_map(|index| rows[1].segments.row_data(index))
                .all(|segment| segment.hyperlink.is_empty())
        );
    }

    #[test]
    fn hyperlink_lookup_tracks_the_scrolled_viewport_and_bounds() {
        let mut terminal = TerminalCore::new(2, 20);
        terminal.process(b"\x1b]8;;https://example.com/old\x1b\\old\x1b]8;;\x1b\\\r\nlatest");
        terminal.set_history_offset(1);
        assert_eq!(
            terminal.hyperlink_at(0, 0).unwrap(),
            "https://example.com/old"
        );
        assert!(terminal.hyperlink_at(2, 0).unwrap().is_empty());
        assert!(terminal.hyperlink_at(0, 20).unwrap().is_empty());
    }

    #[test]
    fn hyperlink_policy_allows_only_reviewable_external_targets() {
        for value in [
            "https://example.com",
            "http://example.com/path",
            "mailto:ops@example.com",
            "file:///tmp/output.txt",
        ] {
            assert!(
                TerminalCore::normalize_hyperlink_uri(value).is_some(),
                "expected allowed hyperlink: {value}"
            );
        }
        for value in [
            "javascript:alert(1)",
            "data:text/html,hello",
            "ssh://example.com",
            "https://user:secret@example.com/",
            "https://example.com/\nheader",
        ] {
            assert!(
                TerminalCore::normalize_hyperlink_uri(value).is_none(),
                "expected rejected hyperlink: {value}"
            );
        }
    }

    #[test]
    fn key_encoder_obeys_terminal_keyboard_protocol_modes() {
        let mut terminal = TerminalCore::new(2, 8);
        assert_eq!(terminal.encode_key("c", "", true, false, false), [3]);
        assert_eq!(terminal.encode_key("c", "", true, true, false), b"\x1b\x03");
        assert_eq!(
            terminal.encode_key("C", "", true, false, true),
            b"\x1b[99;6u"
        );

        terminal.process(b"\x1b[>1u");
        assert_eq!(terminal.terminal.kitty_keyboard_flags().unwrap().bits(), 1);
        let kitty_key = terminal.encode_key("a", "", true, false, false);
        assert!(kitty_key.starts_with(b"\x1b["));
        assert_ne!(kitty_key, [1]);

        terminal.process(b"\x1b[>3u");
        assert_eq!(terminal.terminal.kitty_keyboard_flags().unwrap().bits(), 3);
        assert_eq!(terminal.repeat_key("a", "", false, false, false), b"a");
        assert_eq!(
            terminal.release_key("a", "", false, false, false),
            b"\x1b[97;1:3u"
        );
        assert_eq!(
            terminal.repeat_key("", "up", false, false, false),
            b"\x1b[1;1:2A"
        );
        assert_eq!(
            terminal.release_key("", "up", false, false, false),
            b"\x1b[1;1:3A"
        );
    }

    #[test]
    fn mouse_encoder_reports_only_when_terminal_requests_tracking() {
        let mut terminal = TerminalCore::new(4, 10);
        let position = MousePosition { x: 5.0, y: 5.0 };
        let size = EncoderSize {
            screen_width: 100,
            screen_height: 40,
            cell_width: 10,
            cell_height: 10,
            padding_top: 0,
            padding_bottom: 0,
            padding_right: 0,
            padding_left: 0,
        };

        assert!(
            terminal
                .encode_mouse_event(
                    MouseAction::Press,
                    Some(MouseButton::Left),
                    position,
                    size,
                    false,
                    false,
                    false,
                )
                .is_none()
        );

        terminal.process(b"\x1b[?1000h\x1b[?1006h");
        assert_eq!(
            terminal
                .encode_mouse_event(
                    MouseAction::Press,
                    Some(MouseButton::Left),
                    position,
                    size,
                    false,
                    false,
                    false,
                )
                .unwrap(),
            b"\x1b[<0;1;1M"
        );
        assert_eq!(
            terminal
                .encode_mouse_event(
                    MouseAction::Release,
                    Some(MouseButton::Left),
                    position,
                    size,
                    false,
                    false,
                    false,
                )
                .unwrap(),
            b"\x1b[<0;1;1m"
        );
        assert_eq!(
            terminal
                .encode_pointer_event(4, 1, position, size, false, false, false)
                .unwrap(),
            b"\x1b[<65;1;1M"
        );

        terminal.process(b"\x1b[?1003h");
        assert_eq!(
            terminal
                .encode_pointer_event(2, 0, position, size, false, false, false)
                .unwrap(),
            b"\x1b[<35;1;1M"
        );
    }

    #[test]
    fn search_visits_scrollback_and_keeps_selected_match_visible() {
        let mut terminal = TerminalCore::new(3, 20);
        terminal.process(b"needle oldest\r\nmiddle\r\nneedle newest\r\nlive prompt");

        let first = finish_search(&mut terminal, "needle", false).unwrap();
        assert_eq!(first.index, 1);
        assert_eq!(first.total, 2);
        assert_eq!(terminal.history_state().0, first.scrollback_offset);
        let (_, rows) = terminal.render().unwrap();
        assert!(rows.iter().any(|row| row.search_highlight));

        let second = finish_search(&mut terminal, "needle", true).unwrap();
        assert_eq!(second.index, 2);
        assert_eq!(second.total, 2);
        let wrapped = finish_search(&mut terminal, "needle", true).unwrap();
        assert_eq!(wrapped.index, 1);
        assert_eq!(wrapped.absolute_row, first.absolute_row);
    }

    #[test]
    fn search_navigation_yields_while_indexing_large_scrollback() {
        let mut terminal = TerminalCore::new(2, 16);
        let filler = "x".repeat(4);
        let mut output = String::with_capacity(128 * 1024);
        for line in 0..9_000 {
            output.push_str(&format!("row {line} {filler}\r\n"));
        }
        output.push_str("needle latest\r\nlive prompt");
        terminal.process(output.as_bytes());
        assert!(terminal.history_state().1 > 8_000);

        assert!(terminal.navigate_search("needle", false).is_none());
        assert!(terminal.search_pending());

        let _ = terminal.navigate_search("", false);
        assert!(!terminal.search_pending());
        assert!(terminal.navigate_search("needle", false).is_none());
        assert!(terminal.search_pending());

        let found = (0..2_000).find_map(|_| terminal.advance_search());
        let found = found.expect("bounded search progress eventually finds the oldest match");
        assert_eq!(found.total, 1);
        assert_eq!(found.index, 1);
        assert!(!terminal.search_pending());
    }

    #[test]
    fn terminal_query_replies_are_returned_for_the_transport() {
        let mut terminal = TerminalCore::new(2, 8);
        let events = terminal.process(b"\x1b[5n");
        assert!(events.iter().any(|event| {
            matches!(event, ghostty_vt::Event::PtyWrite(bytes) if !bytes.is_empty())
        }));
    }

    #[test]
    fn review_snapshot_uses_utf8_byte_offsets_and_keeps_soft_wraps() {
        let mut terminal = TerminalCore::new(2, 5);
        terminal.process("ab界cdef\r\none\r\ntwo\r\nthree".as_bytes());
        terminal.set_history_offset(terminal.history_state().1);
        let (text, start, end) = terminal.review_snapshot((0, 2), (1, 2)).unwrap();
        assert_eq!(text, "ab界cdef\none\ntwo\nthree");
        assert_eq!(&text[start..end], "界cde");
    }
}
