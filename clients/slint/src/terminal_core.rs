// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use crate::{TerminalRow, TerminalSegment, terminal_search::SearchMatch};
use anyhow::{Context, Result};
use ghostty_vt::{
    Event, Terminal, TerminalOptions,
    fmt::{Format, Formatter, FormatterOptions},
    render::{CellIterator, RenderState, RowIterator},
    screen::CellWide,
    search::Search,
    selection::Selection,
    style::RgbColor,
    terminal::{Point, PointCoordinate, PointSpace, ScrollViewport},
};
use slint::Color;
use std::rc::Rc;

const MAX_SCROLLBACK_BYTES: usize = 10 * 1024 * 1024;
const MAX_SCROLLBACK_LINES: usize = 10_000;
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
    render_state: RenderState,
    row_iterator: RowIterator,
    cell_iterator: CellIterator,
    search: Search,
    search_query: String,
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
        Self {
            terminal,
            render_state: RenderState::new().expect("libghostty-vt render-state allocation failed"),
            row_iterator: RowIterator::new().expect("libghostty-vt row iterator allocation failed"),
            cell_iterator: CellIterator::new()
                .expect("libghostty-vt cell iterator allocation failed"),
            search,
            search_query: String::new(),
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
            self.selected_search_row = None;
            return None;
        }

        let changed_query = query != self.search_query;
        if changed_query {
            self.search.set_needle(&self.terminal, Some(query)).ok()?;
            self.search_query = query.to_owned();
            self.selected_search_row = None;
        }
        // Search::run is only called after a user asks to navigate. Output
        // processing itself feeds searches incrementally without stalling the
        // terminal event loop.
        self.search.run(&self.terminal).ok()?;

        let total = self.search.total_matches().ok()?;
        if total == 0 {
            self.selected_search_row = None;
            return None;
        }

        let moved = if changed_query {
            if backwards {
                self.search.select_prev(&self.terminal)
            } else {
                self.search.select_next(&self.terminal)
            }
        } else if backwards {
            self.search.select_next(&self.terminal)
        } else {
            self.search.select_prev(&self.terminal)
        }
        .ok()?;
        if !moved && self.search.selected_index().ok()?.is_none() {
            return None;
        }

        let selected_index = self
            .search
            .selected_index()
            .ok()?
            .unwrap_or(0)
            .min(total - 1);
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
            index: total.saturating_sub(selected_index),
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
                        let style = SegmentStyle {
                            foreground: to_slint_color(foreground),
                            background: to_slint_color(background),
                            bold: style.bold,
                            italic: style.italic,
                            underline: style.underline != ghostty_vt::style::Underline::None,
                            dim: style.faint,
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
                accessible_rows.push(accessible_line.trim_end().to_owned());
            }
        }
        snapshot
            .clean()
            .context("clear terminal render dirtiness")?;
        Ok((accessible_rows.join("\n"), rendered_rows))
    }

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

#[derive(Clone, Copy, PartialEq)]
struct SegmentStyle {
    foreground: Color,
    background: Color,
    bold: bool,
    italic: bool,
    underline: bool,
    dim: bool,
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

#[cfg(test)]
mod tests {
    use super::TerminalCore;

    #[test]
    fn renders_plain_text_unicode_and_application_cursor_mode() {
        let mut terminal = TerminalCore::new(2, 8);
        terminal.process("hello\r\n界".as_bytes());
        assert_eq!(terminal.render().unwrap().0, "hello\n界");

        terminal.process(b"\x1b[?1h");
        assert!(terminal.application_cursor());
    }

    #[test]
    fn search_visits_scrollback_and_keeps_selected_match_visible() {
        let mut terminal = TerminalCore::new(3, 20);
        terminal.process(b"needle oldest\r\nmiddle\r\nneedle newest\r\nlive prompt");

        let first = terminal.navigate_search("needle", false).unwrap();
        assert_eq!(first.index, 1);
        assert_eq!(first.total, 2);
        assert_eq!(terminal.history_state().0, first.scrollback_offset);
        let (_, rows) = terminal.render().unwrap();
        assert!(rows.iter().any(|row| row.search_highlight));

        let second = terminal.navigate_search("needle", false).unwrap();
        assert_eq!(second.index, 2);
        assert_eq!(second.total, 2);
        let wrapped = terminal.navigate_search("needle", false).unwrap();
        assert_eq!(wrapped.index, 1);
        assert_eq!(wrapped.absolute_row, first.absolute_row);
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
