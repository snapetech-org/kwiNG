// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use crate::quick_select::{Hint as QuickSelectHint, MappedLine};
use crate::sixel::{
    Decoder as SixelDecoder, InputAdapter as SixelInputAdapter, InputSegment, SixelControl,
};
use crate::{TerminalImage, TerminalRow, TerminalSegment, terminal_search::SearchMatch};
use anyhow::{Context, Result};
use ghostty_vt::{
    Event, Terminal, TerminalOptions,
    alloc::{Allocator, Bytes},
    fmt::{Format, Formatter, FormatterOptions},
    key::{Action, Encoder as KeyEncoder, Event as KeyEvent, Key, Mods},
    kitty::graphics::{DecodePng, DecodedImage, ImageFormat, set_png_decoder},
    mouse::{
        Action as MouseAction, Button as MouseButton, Encoder as MouseEncoder, EncoderSize,
        Event as MouseEvent, Position as MousePosition,
    },
    render::{CellIterator, ImageIterator, ImageLayer, RenderState, RowIterator},
    screen::{CellSemanticContent, CellWide, RowSemanticPrompt, Screen, TrackedGridRef},
    search::{Search, Status as SearchStatus},
    selection::Selection,
    style::RgbColor,
    terminal::{Point, PointCoordinate, PointSpace, ScrollViewport},
};
use slint::Color;
use std::collections::{HashMap, VecDeque};
use std::rc::Rc;
use web_time::Instant;

const MAX_SCROLLBACK_BYTES: usize = 10 * 1024 * 1024;
const MAX_SCROLLBACK_LINES: usize = 10_000;
const SEARCH_STEPS_PER_CALL: usize = 4;
const MAX_QUEUED_SEARCH_STEPS: usize = 128;
const MAX_HYPERLINK_URI_BYTES: usize = 4096;
const MAX_RENDERED_IMAGE_PIXELS: usize = 4_000_000;
const MAX_RENDERED_IMAGE_CACHE_BYTES: usize = 32 * 1024 * 1024;
const MAX_RENDERED_IMAGE_FRAME_BYTES: usize = 32 * 1024 * 1024;
const MAX_SIXEL_IMAGE_COUNT: usize = 64;
const MAX_SIXEL_IMAGE_BYTES: usize = 32 * 1024 * 1024;

#[cfg(all(
    not(target_arch = "wasm32"),
    not(any(target_os = "android", target_os = "ios"))
))]
fn local_cwd_host_matches(host: &str) -> bool {
    let host = host.trim_end_matches('.');
    if host.is_empty() || host.eq_ignore_ascii_case("localhost") {
        return true;
    }
    let matches = |name: &str| {
        let name = name.trim().trim_end_matches('.');
        !name.is_empty() && host.eq_ignore_ascii_case(name)
    };
    if ["HOSTNAME", "COMPUTERNAME", "HOST"]
        .into_iter()
        .filter_map(std::env::var_os)
        .filter_map(|value| value.into_string().ok())
        .any(|name| matches(&name))
    {
        return true;
    }
    #[cfg(unix)]
    {
        let mut buffer = [0_u8; 256];
        let result =
            unsafe { libc::gethostname(buffer.as_mut_ptr().cast::<libc::c_char>(), buffer.len()) };
        if result == 0 {
            buffer[buffer.len() - 1] = 0;
            let name = unsafe { std::ffi::CStr::from_ptr(buffer.as_ptr().cast()) };
            if name.to_str().is_ok_and(matches) {
                return true;
            }
        }
    }
    false
}

#[cfg(all(
    not(target_arch = "wasm32"),
    not(any(target_os = "android", target_os = "ios"))
))]
fn path_from_reported_cwd(value: &str) -> Option<std::path::PathBuf> {
    use std::path::{Path, PathBuf};
    let path = if Path::new(value).is_absolute() {
        PathBuf::from(value)
    } else {
        let url = url::Url::parse(value).ok()?;
        if !matches!(url.scheme(), "file" | "kitty-shell-cwd")
            || !local_cwd_host_matches(url.host_str().unwrap_or_default())
            || !url.username().is_empty()
            || url.password().is_some()
            || url.port().is_some()
            || url.query().is_some()
            || url.fragment().is_some()
        {
            return None;
        }
        url::Url::parse(&format!("file://localhost{}", url.path()))
            .ok()?
            .to_file_path()
            .ok()?
    };
    path.is_absolute()
        .then_some(path)
        .filter(|path| std::fs::metadata(path).is_ok_and(|metadata| metadata.is_dir()))
}

struct SixelPlacement {
    origin: TrackedGridRef,
    screen: Screen,
    source: slint::Image,
    width: f32,
    height: f32,
    pixel_bytes: usize,
    frame_bytes: usize,
}

/// Per-session terminal state shared by the native and WebAssembly clients.
/// All libghostty handles stay on the Slint event-loop thread.
pub struct TerminalCore {
    pub context: crate::terminal_context::Context,
    // Tracked references must be dropped before the terminal that owns them.
    sixel_placements: Vec<SixelPlacement>,
    sixel_decoder: SixelDecoder,
    sixel_input: SixelInputAdapter,
    sixel_display_mode: bool,
    sixel_private_palette: bool,
    sixel_cursor_right: bool,
    sixel_register_count: u16,
    terminal: Terminal,
    key_encoder: KeyEncoder,
    mouse_encoder: MouseEncoder,
    mouse_buttons: u16,
    render_state: RenderState,
    row_iterator: RowIterator,
    cell_iterator: CellIterator,
    image_iterator: ImageIterator,
    image_cache: HashMap<u32, CachedImage>,
    cell_pixel_size: (u32, u32),
    search: Search,
    search_query: String,
    pending_search_steps: VecDeque<bool>,
    selected_search_row: Option<usize>,
    animation_clock: Instant,
    next_animation_tick_ms: Option<u64>,
    animation_needs_scan: bool,
    semantic_prompt_seen: bool,
    frame_revision: u64,
    quick_select_lines: Vec<MappedLine>,
}

impl TerminalCore {
    #[cfg(test)]
    pub fn new(rows: u16, columns: u16) -> Self {
        Self::new_with_theme(rows, columns, "Dark")
    }

    pub fn new_with_theme(rows: u16, columns: u16, theme: &str) -> Self {
        set_png_decoder(Some(Box::new(BoundedPngDecoder::default())))
            .expect("libghostty-vt rejected the PNG decoder");
        let (foreground, background) = crate::appearance::terminal_colors(theme);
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
            .set_default_fg_color(Some(foreground))
            .expect("libghostty-vt rejected the default foreground");
        terminal
            .set_default_bg_color(Some(background))
            .expect("libghostty-vt rejected the default background");
        let mut device_attributes = ghostty_vt::terminal::DeviceAttributes::default();
        device_attributes.primary = ghostty_vt::terminal::PrimaryDeviceAttributes::new(
            ghostty_vt::terminal::ConformanceLevel::LEVEL_2,
            &[
                ghostty_vt::terminal::DeviceAttributeFeature::SIXEL,
                ghostty_vt::terminal::DeviceAttributeFeature::ANSI_COLOR,
            ],
        );
        terminal.set_device_attributes(Some(device_attributes));
        terminal.set_clipboard_write_policy(ghostty_vt::terminal::ClipboardWritePolicy::Deny);
        terminal
            .set_clipboard_write_max_bytes(Some(1024 * 1024))
            .expect("libghostty-vt rejected the clipboard limit");
        if ghostty_vt::build_info::supports_kitty_graphics().unwrap_or(false) {
            terminal
                .set_kitty_image_storage_limit(10_000_000)
                .expect("libghostty-vt rejected the Kitty image storage limit");
        }
        let search = Search::new(&terminal).expect("libghostty-vt search allocation failed");
        let key_encoder = KeyEncoder::new().expect("libghostty-vt key encoder allocation failed");
        let mouse_encoder =
            MouseEncoder::new().expect("libghostty-vt mouse encoder allocation failed");
        Self {
            context: crate::terminal_context::Context::new(),
            sixel_placements: Vec::new(),
            sixel_decoder: SixelDecoder::new().expect("Sixel palette initialization failed"),
            sixel_input: SixelInputAdapter::default(),
            sixel_display_mode: false,
            sixel_private_palette: true,
            sixel_cursor_right: false,
            sixel_register_count: 256,
            terminal,
            key_encoder,
            mouse_encoder,
            mouse_buttons: 0,
            render_state: RenderState::new().expect("libghostty-vt render-state allocation failed"),
            row_iterator: RowIterator::new().expect("libghostty-vt row iterator allocation failed"),
            cell_iterator: CellIterator::new()
                .expect("libghostty-vt cell iterator allocation failed"),
            image_iterator: ImageIterator::new()
                .expect("libghostty-vt image iterator allocation failed"),
            image_cache: HashMap::new(),
            cell_pixel_size: (0, 0),
            search,
            search_query: String::new(),
            pending_search_steps: VecDeque::new(),
            selected_search_row: None,
            animation_clock: Instant::now(),
            next_animation_tick_ms: None,
            animation_needs_scan: true,
            semantic_prompt_seen: false,
            frame_revision: 1,
            quick_select_lines: Vec::new(),
        }
    }

    pub fn set_theme(&mut self, theme: &str) -> Result<()> {
        let (foreground, background) = crate::appearance::terminal_colors(theme);
        self.terminal
            .set_default_fg_color(Some(foreground))
            .context("set terminal theme foreground")?;
        self.terminal
            .set_default_bg_color(Some(background))
            .context("set terminal theme background")?;
        Ok(())
    }

    pub fn paste_target(&self) -> crate::paste::Target {
        crate::paste::Target {
            revision: self.context.revision,
            alternate_screen: self.is_alternate_screen(),
            bracketed: self
                .terminal
                .mode(ghostty_vt::terminal::Mode::BRACKETED_PASTE)
                .unwrap_or(false),
            boundary: self.context.boundary(),
        }
    }

    pub fn process(&mut self, bytes: &[u8]) -> Vec<Event> {
        if !bytes.is_empty() {
            self.frame_revision = self.frame_revision.wrapping_add(1).max(1);
        }
        self.context.feed(bytes);
        let mut events = Vec::new();
        for segment in self.sixel_input.feed(bytes) {
            match segment {
                InputSegment::Terminal(bytes) => {
                    self.terminal.vt_write(&bytes);
                    events.extend(self.terminal.events());
                }
                InputSegment::Sixel(dcs) => {
                    let _ = self.process_sixel(&dcs);
                    events.extend(self.terminal.events());
                }
                InputSegment::Control(control) => {
                    if let Some(reply) = self.apply_sixel_control(control) {
                        events.push(Event::PtyWrite(reply));
                    }
                }
            }
        }
        if !bytes.is_empty() {
            self.animation_needs_scan = true;
        }
        if !self.search_query.is_empty() {
            let _ = self.search.feed(&self.terminal);
        }
        events.extend(self.terminal.events());
        events
    }

    fn apply_sixel_control(&mut self, control: SixelControl) -> Option<Vec<u8>> {
        match control {
            SixelControl::Reset => {
                self.sixel_placements.clear();
                let _ = self.sixel_decoder.reset();
                self.sixel_display_mode = false;
                self.sixel_private_palette = true;
                self.sixel_cursor_right = false;
                self.sixel_register_count = 256;
            }
            SixelControl::SoftReset => {
                self.sixel_display_mode = false;
                self.sixel_private_palette = true;
                self.sixel_cursor_right = false;
            }
            SixelControl::DisplayMode(enabled) => self.sixel_display_mode = enabled,
            SixelControl::PrivatePalette(enabled) => self.sixel_private_palette = enabled,
            SixelControl::CursorRight(enabled) => self.sixel_cursor_right = enabled,
            SixelControl::ModeQuery(mode) => {
                let enabled = match mode {
                    80 => self.sixel_display_mode,
                    1070 => self.sixel_private_palette,
                    8452 => self.sixel_cursor_right,
                    _ => return None,
                };
                return Some(
                    format!("\x1b[?{mode};{}$y", if enabled { 1 } else { 2 }).into_bytes(),
                );
            }
            SixelControl::GraphicsQuery {
                item,
                action,
                value,
                extra: _,
            } => {
                let (status, response) = match (item, action) {
                    (1, 1) => (0, Some(self.sixel_register_count.to_string())),
                    (1, 2) => {
                        self.sixel_register_count = 256;
                        let _ = self.sixel_decoder.reset();
                        (0, Some("256".to_owned()))
                    }
                    (1, 3) => match value.filter(|count| (1..=256).contains(count)) {
                        Some(count) => {
                            self.sixel_register_count = count;
                            (0, Some(count.to_string()))
                        }
                        None => (3, None),
                    },
                    (1, 4) => (0, Some("256".to_owned())),
                    (2, 1) => {
                        let (rows, columns) = self.size();
                        let width = usize::from(columns)
                            .saturating_mul(self.cell_pixel_size.0 as usize)
                            .clamp(1, 2048);
                        let max_height = (2 * 1024 * 1024) / width;
                        let height = usize::from(rows)
                            .saturating_mul(self.cell_pixel_size.1 as usize)
                            .clamp(1, 2048.min(max_height));
                        if self.cell_pixel_size.0 == 0 || self.cell_pixel_size.1 == 0 {
                            (3, None)
                        } else {
                            (0, Some(format!("{width};{height}")))
                        }
                    }
                    (2, 4) => (0, Some("2048;1024".to_owned())),
                    (2, 2 | 3) => (3, None),
                    (1 | 2, _) => (2, None),
                    _ => (1, None),
                };
                let mut reply = format!("\x1b[?{item};{status}");
                if let Some(response) = response {
                    reply.push(';');
                    reply.push_str(&response);
                }
                reply.push('S');
                return Some(reply.into_bytes());
            }
        }
        None
    }

    fn process_sixel(&mut self, dcs: &[u8]) -> Result<()> {
        let (mut image, transparent_background, corrected_width, corrected_height) = self
            .sixel_decoder
            .decode(dcs, self.sixel_private_palette, self.sixel_register_count)?;
        let (rows, columns) = self.size();
        let cell_width = if self.cell_pixel_size.0 == 0 {
            8
        } else {
            self.cell_pixel_size.0
        };
        let cell_height = if self.cell_pixel_size.1 == 0 {
            16
        } else {
            self.cell_pixel_size.1
        };
        let image_columns = corrected_width
            .div_ceil(cell_width as usize)
            .clamp(1, usize::from(columns.max(1)));
        let image_rows = corrected_height.div_ceil(cell_height as usize).max(1);
        let (display_width, display_height) = if self.sixel_display_mode {
            let max_width = (usize::from(columns.max(1))).saturating_mul(cell_width as usize);
            let max_height = (usize::from(rows.max(1))).saturating_mul(cell_height as usize);
            let scale = (max_width as f32 / corrected_width as f32)
                .min(max_height as f32 / corrected_height as f32)
                .min(1.0);
            let fitted_columns = ((corrected_width as f32 * scale).ceil() as usize)
                .div_ceil(cell_width as usize)
                .clamp(1, usize::from(columns.max(1)));
            let fitted_rows = ((corrected_height as f32 * scale).ceil() as usize)
                .div_ceil(cell_height as usize)
                .clamp(1, usize::from(rows.max(1)));
            (
                fitted_columns.saturating_mul(cell_width as usize),
                fitted_rows.saturating_mul(cell_height as usize),
            )
        } else {
            (
                image_columns.saturating_mul(cell_width as usize),
                image_rows.saturating_mul(cell_height as usize),
            )
        };

        if !transparent_background {
            let background = self
                .terminal
                .bg_color()
                .ok()
                .flatten()
                .or_else(|| self.terminal.default_bg_color().ok().flatten())
                .unwrap_or(RgbColor { r: 0, g: 0, b: 0 });
            for pixel in image.pixels.chunks_exact_mut(4) {
                if pixel[3] == 0 {
                    pixel.copy_from_slice(&[background.r, background.g, background.b, 255]);
                }
            }
        }

        let width = u32::try_from(image.width).context("convert Sixel image width")?;
        let height = u32::try_from(image.height).context("convert Sixel image height")?;
        let pixel_bytes = image.pixels.len();
        let pixels = slint::SharedPixelBuffer::<slint::Rgba8Pixel>::clone_from_slice(
            &image.pixels,
            width,
            height,
        );
        let source = slint::Image::from_rgba8(pixels);
        let origin = self
            .terminal
            .track_grid_ref(Point::Active(PointCoordinate {
                x: if self.sixel_display_mode {
                    0
                } else {
                    self.terminal
                        .cursor_x()
                        .context("read Sixel cursor column")?
                },
                y: if self.sixel_display_mode {
                    0
                } else {
                    u32::from(self.terminal.cursor_y().context("read Sixel cursor row")?)
                },
            }))
            .ok();
        if let Some(origin) = origin {
            while self.sixel_placements.len() >= MAX_SIXEL_IMAGE_COUNT
                || self
                    .sixel_placements
                    .iter()
                    .map(|placement| placement.pixel_bytes)
                    .sum::<usize>()
                    .saturating_add(pixel_bytes)
                    > MAX_SIXEL_IMAGE_BYTES
            {
                if self.sixel_placements.is_empty() {
                    break;
                }
                self.sixel_placements.remove(0);
            }
            if pixel_bytes <= MAX_SIXEL_IMAGE_BYTES {
                self.sixel_placements.push(SixelPlacement {
                    origin,
                    screen: self.terminal.active_screen().unwrap_or(Screen::Primary),
                    source,
                    width: display_width as f32,
                    height: display_height as f32,
                    pixel_bytes,
                    frame_bytes: display_width
                        .saturating_mul(display_height)
                        .saturating_mul(4),
                });
            }
        }

        if !self.sixel_display_mode && rows > 0 && columns > 0 {
            let advance_rows = image_rows.saturating_sub(usize::from(self.sixel_cursor_right));
            let mut movement = Vec::with_capacity(advance_rows.saturating_mul(2));
            for _ in 0..advance_rows {
                movement.extend_from_slice(b"\x1bD");
            }
            if !movement.is_empty() {
                self.terminal.vt_write(&movement);
            }
            if self.sixel_cursor_right {
                let start_x = self.terminal.cursor_x().ok();
                self.terminal
                    .vt_write(format!("\x1b[{image_columns}C").as_bytes());
                let end_x = self.terminal.cursor_x().ok();
                if start_x.zip(end_x).is_none_or(|(start, end)| {
                    usize::try_from(end.saturating_sub(start)).ok() != Some(image_columns)
                }) {
                    self.terminal.vt_write(b"\x1bD\r");
                }
            }
        }
        Ok(())
    }

    pub fn resize(
        &mut self,
        rows: u16,
        columns: u16,
        cell_width: u32,
        cell_height: u32,
    ) -> Result<()> {
        if self.size() != (rows, columns) {
            self.frame_revision = self.frame_revision.wrapping_add(1).max(1);
        }
        self.terminal
            .resize(columns, rows, cell_width, cell_height)
            .context("resize libghostty-vt terminal")?;
        Ok(())
    }

    pub fn set_cell_pixel_size(&mut self, width: u32, height: u32) -> Result<()> {
        if width == 0 || height == 0 || self.cell_pixel_size == (width, height) {
            return Ok(());
        }
        let (rows, columns) = self.size();
        self.terminal
            .resize(columns, rows, width, height)
            .context("update terminal cell pixel size")?;
        self.cell_pixel_size = (width, height);
        Ok(())
    }

    pub fn size(&self) -> (u16, u16) {
        (
            self.terminal.rows().unwrap_or(0),
            self.terminal.cols().unwrap_or(0),
        )
    }

    /// Advance Kitty graphics to the current frame when one is due. The
    /// workspace timer calls this even when the terminal has no new output,
    /// then redraws only when an animation frame advances.
    pub fn advance_animations(&mut self) -> bool {
        let now_ms = self
            .animation_clock
            .elapsed()
            .as_millis()
            .min(u128::from(u64::MAX)) as u64;
        self.advance_animations_at_ms(now_ms)
    }

    fn advance_animations_at_ms(&mut self, now_ms: u64) -> bool {
        if !self.animation_needs_scan
            && self
                .next_animation_tick_ms
                .is_some_and(|next| now_ms < next)
        {
            return false;
        }
        if !self.animation_needs_scan && self.next_animation_tick_ms.is_none() {
            return false;
        }
        match self.terminal.tick_kitty_animations(now_ms) {
            Ok(Some(next)) => {
                self.next_animation_tick_ms = Some(next);
                self.animation_needs_scan = false;
                true
            }
            Ok(None) | Err(_) => {
                self.next_animation_tick_ms = None;
                self.animation_needs_scan = false;
                false
            }
        }
    }

    #[cfg(test)]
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
            self.frame_revision = self.frame_revision.wrapping_add(1).max(1);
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

    pub fn render(&mut self) -> Result<(String, Vec<TerminalRow>, Vec<TerminalImage>)> {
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
        let mut quick_select_lines = Vec::new();
        let mut quick_select_line = MappedLine::default();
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
                let raw_row = row.raw_row().context("read terminal row")?;
                let row_wrapped = raw_row
                    .is_wrapped()
                    .context("read terminal row wrap state")?;
                let semantic_prompt = raw_row
                    .semantic_prompt()
                    .context("read terminal row semantic prompt")?;
                self.semantic_prompt_seen |= semantic_prompt != RowSemanticPrompt::None;
                let mut segments = Vec::<TerminalSegment>::new();
                let mut styles = Vec::<SegmentStyle>::new();
                let mut accessible_line = String::new();
                let mut has_command_input = false;
                let mut has_command_output = false;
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
                        match raw
                            .semantic_content()
                            .context("read terminal cell semantic content")?
                        {
                            CellSemanticContent::Input => has_command_input = true,
                            CellSemanticContent::Output => has_command_output = true,
                            CellSemanticContent::Prompt => {}
                        }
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
                        quick_select_line.push_with_hyperlink(
                            &text,
                            row_index,
                            usize::from(column),
                            (!style.hyperlink.is_empty()).then_some(style.hyperlink.as_str()),
                        );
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
                                column: i32::from(column),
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
                let accessible_value = accessible_line.trim_end().to_owned();
                let accessible_label = match semantic_prompt {
                    RowSemanticPrompt::Prompt if has_command_input => {
                        "Shell prompt and command input"
                    }
                    RowSemanticPrompt::Prompt => "Shell prompt",
                    RowSemanticPrompt::Continuation if has_command_input => {
                        "Continuation prompt and command input"
                    }
                    RowSemanticPrompt::Continuation => "Continuation prompt",
                    RowSemanticPrompt::None if has_command_input => "Command input",
                    RowSemanticPrompt::None
                        if self.semantic_prompt_seen
                            && has_command_output
                            && !accessible_value.is_empty() =>
                    {
                        "Command output"
                    }
                    RowSemanticPrompt::None => "",
                };
                let accessible_line = if matches!(
                    semantic_prompt,
                    RowSemanticPrompt::Prompt | RowSemanticPrompt::Continuation
                ) {
                    match semantic_prompt {
                        RowSemanticPrompt::Prompt => {
                            format!("Prompt: {accessible_value}")
                        }
                        RowSemanticPrompt::Continuation => {
                            format!("Prompt continuation: {accessible_value}")
                        }
                        RowSemanticPrompt::None => unreachable!(),
                    }
                } else if accessible_label == "Command output" {
                    format!("Command output: {accessible_value}")
                } else {
                    accessible_value.clone()
                };
                rendered_rows.push(TerminalRow {
                    columns: i32::from(columns),
                    cursor_column,
                    cursor_visible,
                    search_highlight: selected_search_row == Some(absolute_row),
                    accessible_label: accessible_label.into(),
                    accessible_value: accessible_value.into(),
                    segments: Rc::new(slint::VecModel::from(segments)).into(),
                });
                accessible_rows.push(accessible_line);
                if !row_wrapped {
                    quick_select_lines.push(std::mem::take(&mut quick_select_line));
                }
            }
        }
        if !quick_select_line.text.is_empty() {
            quick_select_lines.push(quick_select_line);
        }
        self.quick_select_lines = quick_select_lines;
        let mut images = render_kitty_images(
            &self.terminal,
            &mut self.image_iterator,
            &mut self.image_cache,
            self.cell_pixel_size,
            &snapshot,
        )?;
        let kitty_frame_bytes = images.iter().fold(0_usize, |total, image| {
            let width = image.width.max(0.0).ceil() as usize;
            let height = image.height.max(0.0).ceil() as usize;
            total.saturating_add(width.saturating_mul(height).saturating_mul(4))
        });
        images.extend(render_sixel_images(
            &self.sixel_placements,
            self.terminal.active_screen().unwrap_or(Screen::Primary),
            viewport_top,
            row_count,
            self.cell_pixel_size,
            MAX_RENDERED_IMAGE_FRAME_BYTES.saturating_sub(kitty_frame_bytes),
        ));
        snapshot
            .clean()
            .context("clear terminal render dirtiness")?;
        Ok((accessible_rows.join("\n"), rendered_rows, images))
    }

    pub fn quick_select_hints(
        &self,
        include_words: bool,
        custom_patterns: &str,
    ) -> Vec<QuickSelectHint> {
        crate::quick_select::find(
            &self.quick_select_lines,
            include_words,
            custom_patterns,
            self.frame_revision,
        )
    }

    pub(crate) fn reported_working_directory(&self) -> Option<String> {
        self.terminal.pwd().ok().map(str::to_owned)
    }

    #[cfg(all(
        not(target_arch = "wasm32"),
        not(any(target_os = "android", target_os = "ios"))
    ))]
    pub(crate) fn local_working_directory(&self) -> Option<std::path::PathBuf> {
        path_from_reported_cwd(self.terminal.pwd().ok()?)
    }

    pub fn quick_select_revision_is_current(&self, revision: u64) -> bool {
        revision == self.frame_revision
    }
}

struct CachedImage {
    generation: u64,
    width: u32,
    height: u32,
    pixels: slint::SharedPixelBuffer<slint::Rgba8Pixel>,
}

#[derive(Default)]
struct BoundedPngDecoder {
    buffer: Vec<u8>,
}

impl DecodePng for BoundedPngDecoder {
    fn decode_png(&mut self, alloc: &Allocator, data: &[u8]) -> Option<DecodedImage> {
        use png::{Decoder, Transformations};
        use std::io::Cursor;

        let mut decoder = Decoder::new(Cursor::new(data));
        decoder.set_transformations(Transformations::ALPHA | Transformations::STRIP_16);
        let mut reader = decoder.read_info().ok()?;
        let width = reader.info().width;
        let height = reader.info().height;
        let pixel_count = usize::try_from(width)
            .ok()?
            .checked_mul(usize::try_from(height).ok()?)?;
        if width == 0 || height == 0 || pixel_count > MAX_RENDERED_IMAGE_PIXELS {
            return None;
        }
        let buffer_size = reader.output_buffer_size()?;
        if buffer_size > MAX_RENDERED_IMAGE_PIXELS * 4 {
            return None;
        }
        self.buffer.resize(buffer_size, 0);
        let frame = reader.next_frame(&mut self.buffer).ok()?;
        let mut pixels = Bytes::new_with_alloc(alloc, frame.buffer_size()).ok()?;
        pixels.copy_from_slice(&self.buffer[..frame.buffer_size()]);
        reader.finish().ok()?;
        Some(DecodedImage {
            width: frame.width,
            height: frame.height,
            data: pixels,
        })
    }
}

fn render_sixel_images(
    placements: &[SixelPlacement],
    active_screen: Screen,
    viewport_top: usize,
    row_count: u16,
    cell_pixel_size: (u32, u32),
    mut frame_budget: usize,
) -> Vec<TerminalImage> {
    if cell_pixel_size.0 == 0 || cell_pixel_size.1 == 0 {
        return Vec::new();
    }
    let cell_width = cell_pixel_size.0 as f32;
    let cell_height = cell_pixel_size.1 as f32;
    let viewport_height = f32::from(row_count) * cell_height;
    let mut images = Vec::new();
    for placement in placements {
        if placement.screen != active_screen || !placement.origin.has_value() {
            continue;
        }
        let Ok(Some(point)) = placement.origin.point(PointSpace::Screen) else {
            continue;
        };
        if placement.frame_bytes > frame_budget {
            continue;
        }
        let y = (i64::from(point.y) - viewport_top as i64) as f32 * cell_height;
        if y >= viewport_height || y + placement.height <= 0.0 {
            continue;
        }
        frame_budget = frame_budget.saturating_sub(placement.frame_bytes);
        images.push(TerminalImage {
            source: placement.source.clone(),
            x: point.x as f32 * cell_width,
            y,
            width: placement.width,
            height: placement.height,
            layer: 2,
        });
    }
    images
}

fn render_kitty_images(
    terminal: &Terminal,
    iterator: &mut ImageIterator,
    cache: &mut HashMap<u32, CachedImage>,
    cell_pixel_size: (u32, u32),
    snapshot: &ghostty_vt::render::Snapshot<'_>,
) -> Result<Vec<TerminalImage>> {
    let mut output = Vec::<(i32, i32, TerminalImage)>::new();
    if cell_pixel_size.0 == 0 || cell_pixel_size.1 == 0 {
        cache.clear();
        return Ok(Vec::new());
    }
    let Ok(graphics) = terminal.kitty_graphics() else {
        cache.clear();
        return Ok(Vec::new());
    };
    let mut placements = Vec::new();
    {
        let mut iterator = iterator
            .update(snapshot)
            .context("update terminal image placements")?;
        while let Some(placement) = iterator.next() {
            placements.push(placement.context("read terminal image placement")?);
        }
    }
    let visible_images = placements
        .iter()
        .map(|placement| placement.image_id)
        .collect::<std::collections::HashSet<_>>();
    cache.retain(|image_id, _| visible_images.contains(image_id));
    let mut cached_pixel_bytes = cache
        .values()
        .map(|cached| cached.pixels.as_slice().len().saturating_mul(4))
        .sum::<usize>();
    let mut rendered_pixel_bytes = 0_usize;
    for placement in placements {
        let image_id = placement.image_id;
        let Some(image) = graphics.image(image_id) else {
            continue;
        };
        let image_generation = placement.image_generation;
        let cached_matches = cache
            .get(&image_id)
            .is_some_and(|cached| cached.generation == image_generation);
        if !cached_matches {
            let Some(decoded) = decode_kitty_image(&image, image_generation) else {
                cache.remove(&image_id);
                continue;
            };
            let old_bytes = cache
                .get(&image_id)
                .map_or(0, |cached| cached.pixels.as_slice().len().saturating_mul(4));
            let new_bytes = decoded.pixels.as_slice().len().saturating_mul(4);
            if cached_pixel_bytes
                .saturating_sub(old_bytes)
                .saturating_add(new_bytes)
                > MAX_RENDERED_IMAGE_CACHE_BYTES
            {
                cache.remove(&image_id);
                cached_pixel_bytes = cached_pixel_bytes.saturating_sub(old_bytes);
                continue;
            }
            cached_pixel_bytes = cached_pixel_bytes
                .saturating_sub(old_bytes)
                .saturating_add(new_bytes);
            cache.insert(image_id, decoded);
        }
        let Some(cached) = cache.get(&image_id) else {
            continue;
        };

        let source_x = placement.source_x.min(cached.width);
        let source_y = placement.source_y.min(cached.height);
        let source_width = if placement.source_width == 0 {
            cached.width.saturating_sub(source_x)
        } else {
            placement
                .source_width
                .min(cached.width.saturating_sub(source_x))
        };
        let source_height = if placement.source_height == 0 {
            cached.height.saturating_sub(source_y)
        } else {
            placement
                .source_height
                .min(cached.height.saturating_sub(source_y))
        };
        if source_width == 0 || source_height == 0 {
            continue;
        }
        let full_image = source_x == 0
            && source_y == 0
            && source_width == cached.width
            && source_height == cached.height;
        let source = if full_image {
            slint::Image::from_rgba8(cached.pixels.clone())
        } else {
            let placement_pixel_bytes = usize::try_from(source_width)
                .ok()
                .and_then(|width| {
                    usize::try_from(source_height)
                        .ok()
                        .and_then(|height| width.checked_mul(height))
                })
                .and_then(|pixels| pixels.checked_mul(4));
            let Some(placement_pixel_bytes) = placement_pixel_bytes else {
                continue;
            };
            if rendered_pixel_bytes.saturating_add(placement_pixel_bytes)
                > MAX_RENDERED_IMAGE_FRAME_BYTES
            {
                continue;
            }
            let Some(cropped) =
                crop_image_pixels(cached, source_x, source_y, source_width, source_height)
            else {
                continue;
            };
            rendered_pixel_bytes = rendered_pixel_bytes.saturating_add(placement_pixel_bytes);
            slint::Image::from_rgba8(cropped)
        };
        let scale_x = placement.pixel_width as f32 / cached.width as f32;
        let scale_y = placement.pixel_height as f32 / cached.height as f32;
        let x = placement.viewport_col as f32 * cell_pixel_size.0 as f32
            + placement.cell_offset_x as f32
            + source_x as f32 * scale_x;
        let y = placement.viewport_row as f32 * cell_pixel_size.1 as f32
            + placement.cell_offset_y as f32
            + source_y as f32 * scale_y;
        let layer = match placement.layer {
            ImageLayer::BelowBackground => 0,
            ImageLayer::BelowText => 1,
            ImageLayer::AboveText => 2,
        };
        output.push((
            layer,
            placement.z,
            TerminalImage {
                source,
                x,
                y,
                width: source_width as f32 * scale_x,
                height: source_height as f32 * scale_y,
                layer,
            },
        ));
    }
    output.sort_by_key(|(layer, z, _)| (*layer, *z));
    Ok(output.into_iter().map(|(_, _, image)| image).collect())
}

fn decode_kitty_image(
    image: &ghostty_vt::kitty::graphics::Image<'_>,
    generation: u64,
) -> Option<CachedImage> {
    let width = image.width().ok()?;
    let height = image.height().ok()?;
    let pixel_count = usize::try_from(width)
        .ok()?
        .checked_mul(usize::try_from(height).ok()?)?;
    if width == 0 || height == 0 || pixel_count > MAX_RENDERED_IMAGE_PIXELS {
        return None;
    }
    let bytes = image.data().ok()?;
    if bytes.is_empty() {
        return None;
    }
    let format = image.format().ok()?;
    let bytes_per_pixel = match format {
        ImageFormat::Rgb => 3,
        ImageFormat::Rgba => 4,
        ImageFormat::GrayAlpha => 2,
        ImageFormat::Gray => 1,
        _ => return None,
    };
    if bytes.len() != pixel_count.checked_mul(bytes_per_pixel)? {
        return None;
    }
    let mut pixels = Vec::with_capacity(pixel_count);
    match format {
        ImageFormat::Rgb => {
            for pixel in bytes.chunks_exact(3) {
                pixels.push(slint::Rgba8Pixel::new(pixel[0], pixel[1], pixel[2], 255));
            }
        }
        ImageFormat::Rgba => {
            for pixel in bytes.chunks_exact(4) {
                pixels.push(slint::Rgba8Pixel::new(
                    pixel[0], pixel[1], pixel[2], pixel[3],
                ));
            }
        }
        ImageFormat::GrayAlpha => {
            for pixel in bytes.chunks_exact(2) {
                pixels.push(slint::Rgba8Pixel::new(
                    pixel[0], pixel[0], pixel[0], pixel[1],
                ));
            }
        }
        ImageFormat::Gray => {
            for gray in bytes {
                pixels.push(slint::Rgba8Pixel::new(*gray, *gray, *gray, 255));
            }
        }
        _ => return None,
    }
    let mut shared_pixels = slint::SharedPixelBuffer::<slint::Rgba8Pixel>::new(width, height);
    shared_pixels.make_mut_slice().copy_from_slice(&pixels);
    Some(CachedImage {
        generation,
        width,
        height,
        pixels: shared_pixels,
    })
}

fn crop_image_pixels(
    image: &CachedImage,
    x: u32,
    y: u32,
    width: u32,
    height: u32,
) -> Option<slint::SharedPixelBuffer<slint::Rgba8Pixel>> {
    let width_usize = usize::try_from(width).ok()?;
    let x_usize = usize::try_from(x).ok()?;
    let y_usize = usize::try_from(y).ok()?;
    let height_usize = usize::try_from(height).ok()?;
    let image_width = usize::try_from(image.width).ok()?;
    let mut cropped = slint::SharedPixelBuffer::<slint::Rgba8Pixel>::new(width, height);
    let output = cropped.make_mut_slice();
    for (target_row, row) in (y_usize..y_usize.checked_add(height_usize)?).enumerate() {
        let start = row.checked_mul(image_width)?.checked_add(x_usize)?;
        let end = start.checked_add(width_usize)?;
        let target_start = target_row.checked_mul(width_usize)?;
        let target_end = target_start.checked_add(width_usize)?;
        output
            .get_mut(target_start..target_end)?
            .copy_from_slice(image.pixels.as_slice().get(start..end)?);
    }
    Some(cropped)
}

impl TerminalCore {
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
pub mod tests {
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

    #[cfg_attr(target_arch = "wasm32", wasm_bindgen_test::wasm_bindgen_test)]
    #[cfg_attr(not(target_arch = "wasm32"), test)]
    fn renders_kitty_graphics_placements() {
        let mut terminal = TerminalCore::new(2, 8);
        terminal.set_cell_pixel_size(8, 16).unwrap();
        terminal.process(b"\x1b_Ga=t,f=24,s=1,v=1,i=31;AQID\x1b\\\x1b_Ga=p,i=31,c=1,r=1;\x1b\\");

        let (_, _, images) = terminal.render().unwrap();
        assert_eq!(images.len(), 1);
        assert!(images[0].width > 0.0);
        assert!(images[0].height > 0.0);
        assert!(!terminal.advance_animations());
    }

    #[cfg_attr(target_arch = "wasm32", wasm_bindgen_test::wasm_bindgen_test)]
    #[cfg_attr(not(target_arch = "wasm32"), test)]
    fn renders_sixel_with_terminal_background_and_tracks_its_grid_anchor() {
        let mut terminal = TerminalCore::new(4, 8);
        terminal.set_cell_pixel_size(2, 3).unwrap();
        terminal.process(b"\x1b[2;3H");
        terminal.process(b"\x1bP7;0;0q\"1;1;2;2#1;2;100;0;0@\x1b\\");

        let (_, _, images) = terminal.render().unwrap();
        assert_eq!(images.len(), 1);
        assert_eq!((images[0].x, images[0].y), (4.0, 3.0));
        assert_eq!((images[0].width, images[0].height), (2.0, 3.0));
        let pixels = images[0].source.to_rgba8().unwrap();
        assert_eq!(&pixels.as_bytes()[..4], &[255, 0, 0, 255]);
        let background = terminal.terminal.default_bg_color().unwrap().unwrap();
        assert_eq!(
            &pixels.as_bytes()[4..8],
            &[background.r, background.g, background.b, 255]
        );
        assert_eq!(terminal.terminal.cursor_y().unwrap(), 2);
    }

    #[test]
    fn sixel_fixed_screen_mode_anchors_at_home_and_preserves_cursor() {
        let mut terminal = TerminalCore::new(4, 8);
        terminal.set_cell_pixel_size(2, 3).unwrap();
        terminal.process(b"\x1b[?80h\x1b[3;4H");
        terminal.process(b"\x1bP7;0;0q\"1;1;2;2#1;2;100;0;0@\x1b\\");

        let (_, _, images) = terminal.render().unwrap();
        assert_eq!(images.len(), 1);
        assert_eq!((images[0].x, images[0].y), (0.0, 0.0));
        assert_eq!((images[0].width, images[0].height), (2.0, 3.0));
        assert_eq!(terminal.terminal.cursor_x().unwrap(), 3);
        assert_eq!(terminal.terminal.cursor_y().unwrap(), 2);

        terminal.process(b"\x1bc");
        assert!(terminal.render().unwrap().2.is_empty());
    }

    #[test]
    fn sixel_fixed_screen_mode_fits_oversized_images_to_the_grid() {
        let mut terminal = TerminalCore::new(4, 8);
        terminal.set_cell_pixel_size(2, 3).unwrap();
        terminal.process(b"\x1b[?80h");
        terminal.process(b"\x1bP7;0;0q\"1;1;30;20#1;2;100;0;0@\x1b\\");

        let (_, _, images) = terminal.render().unwrap();
        assert_eq!(images.len(), 1);
        assert_eq!((images[0].width, images[0].height), (16.0, 12.0));
    }

    #[test]
    fn soft_reset_restores_sixel_modes_without_erasing_existing_images() {
        let mut terminal = TerminalCore::new(4, 8);
        terminal.set_cell_pixel_size(2, 3).unwrap();
        terminal.process(b"\x1b[?80h");
        terminal.process(b"\x1bP7;0;0q\"1;1;1;1#1;2;100;0;0@\x1b\\");
        terminal.process(b"\x1b[!p");
        assert_eq!(terminal.render().unwrap().2.len(), 1);

        let events = terminal.process(b"\x1b[?80$p");
        assert!(events.contains(&super::Event::PtyWrite(b"\x1b[?80;2$y".to_vec())));
    }

    #[test]
    fn sixel_right_scroll_wraps_at_the_terminal_margin() {
        let mut terminal = TerminalCore::new(4, 8);
        terminal.set_cell_pixel_size(1, 1).unwrap();
        terminal.process(b"\x1b[?8452h\x1b[2;8H");
        terminal.process(b"\x1bP7;0;0q\"1;1;2;1#1;2;100;0;0@\x1b\\");

        assert_eq!(terminal.terminal.cursor_x().unwrap(), 0);
        assert_eq!(terminal.terminal.cursor_y().unwrap(), 2);
        let (_, _, images) = terminal.render().unwrap();
        assert_eq!(images.len(), 1);
        assert_eq!((images[0].x, images[0].y), (7.0, 1.0));
    }

    #[test]
    fn sixel_anchor_follows_content_into_and_out_of_scrollback() {
        let mut terminal = TerminalCore::new(2, 8);
        terminal.set_cell_pixel_size(1, 1).unwrap();
        terminal.process(b"\x1b[?80h");
        terminal.process(b"\x1bP7;1;0q\"1;1;1;1#1;2;100;0;0@\x1b\\");
        terminal.process(b"\n\n\n");

        let (_, _, bottom_images) = terminal.render().unwrap();
        assert!(bottom_images.is_empty());
        let (_, history) = terminal.history_state();
        assert!(history > 0);
        terminal.set_history_offset(history);
        let (_, _, history_images) = terminal.render().unwrap();
        assert_eq!(history_images.len(), 1);
        assert_eq!((history_images[0].x, history_images[0].y), (0.0, 0.0));
    }

    #[test]
    fn answers_sixel_mode_and_capability_queries_and_applies_register_limits() {
        let mut terminal = TerminalCore::new(4, 8);
        terminal.set_cell_pixel_size(2, 3).unwrap();
        let events = terminal.process(b"\x1b[?80$p\x1b[?1;4;0S\x1b[?1;3;12S");
        let replies = events
            .into_iter()
            .filter_map(|event| match event {
                super::Event::PtyWrite(bytes) => Some(bytes),
                _ => None,
            })
            .collect::<Vec<_>>();
        assert_eq!(
            replies,
            [
                b"\x1b[?80;2$y".to_vec(),
                b"\x1b[?1;0;256S".to_vec(),
                b"\x1b[?1;0;12S".to_vec(),
            ]
        );

        terminal.process(b"\x1b[?1;3;1S");
        terminal.process(b"\x1bP7;0;0q#1;2;100;0;0@\x1b\\");
        assert!(terminal.render().unwrap().2.is_empty());
        let events = terminal.process(b"\x1b[?1;2S\x1b[?1;1;0S");
        assert!(events.contains(&super::Event::PtyWrite(b"\x1b[?1;0;256S".to_vec())));
        assert!(events.contains(&super::Event::PtyWrite(b"\x1b[?1;0;256S".to_vec())));
    }

    #[test]
    fn advertises_sixel_support_in_primary_device_attributes() {
        let mut terminal = TerminalCore::new(4, 8);
        let events = terminal.process(b"\x1b[c");
        assert!(events.contains(&super::Event::PtyWrite(b"\x1b[?62;4;22c".to_vec())));
    }

    #[test]
    fn advances_kitty_animation_without_new_terminal_output() {
        let mut terminal = TerminalCore::new(2, 8);
        terminal.set_cell_pixel_size(8, 16).unwrap();
        terminal.process(b"\x1b_Ga=t,f=24,s=1,v=1,i=33;AQID\x1b\\");
        terminal.process(b"\x1b_Ga=f,i=33,c=1,z=40,f=24,s=1,v=1;BAUG\x1b\\");
        terminal.process(b"\x1b_Ga=a,i=33,r=1,z=40\x1b\\");
        terminal.process(b"\x1b_Ga=a,i=33,s=3,v=1\x1b\\");
        terminal.process(b"\x1b_Ga=p,i=33,c=1,r=1\x1b\\");
        terminal.render().unwrap();
        assert!(terminal.advance_animations());

        let first_frame = terminal
            .terminal
            .kitty_graphics()
            .unwrap()
            .image(33)
            .unwrap()
            .data()
            .unwrap()
            .to_vec();
        assert_eq!(first_frame, [1, 2, 3, 255]);

        assert!(terminal.advance_animations_at_ms(200));
        let next_frame = terminal
            .terminal
            .kitty_graphics()
            .unwrap()
            .image(33)
            .unwrap()
            .data()
            .unwrap()
            .to_vec();
        assert_eq!(next_frame, [4, 5, 6, 255]);
    }

    #[cfg(target_arch = "wasm32")]
    #[wasm_bindgen_test::wasm_bindgen_test]
    fn browser_build_uses_its_monotonic_clock_for_kitty_animation() {
        assert!(ghostty_vt::build_info::supports_kitty_graphics().unwrap());
        let mut terminal = TerminalCore::new(2, 8);
        terminal.set_cell_pixel_size(8, 16).unwrap();
        terminal.process(b"\x1b_Ga=t,f=24,s=1,v=1,i=33;AQID\x1b\\");
        terminal.process(b"\x1b_Ga=f,i=33,c=1,z=40,f=24,s=1,v=1;BAUG\x1b\\");
        terminal.process(b"\x1b_Ga=a,i=33,r=1,z=40\x1b\\");
        terminal.process(b"\x1b_Ga=a,i=33,s=3,v=1\x1b\\");
        terminal.process(b"\x1b_Ga=p,i=33,c=1,r=1\x1b\\");
        terminal.render().unwrap();
        assert!(terminal.advance_animations());

        let first_frame = terminal
            .terminal
            .kitty_graphics()
            .unwrap()
            .image(33)
            .unwrap()
            .data()
            .unwrap()
            .to_vec();
        assert_eq!(first_frame, [1, 2, 3, 255]);

        assert!(terminal.advance_animations_at_ms(200));
        let next_frame = terminal
            .terminal
            .kitty_graphics()
            .unwrap()
            .image(33)
            .unwrap()
            .data()
            .unwrap()
            .to_vec();
        assert_eq!(next_frame, [4, 5, 6, 255]);
    }

    #[cfg_attr(target_arch = "wasm32", wasm_bindgen_test::wasm_bindgen_test)]
    #[cfg_attr(not(target_arch = "wasm32"), test)]
    fn renders_bounded_png_kitty_graphics() {
        let mut terminal = TerminalCore::new(2, 8);
        terminal.set_cell_pixel_size(8, 16).unwrap();
        terminal.process(
            b"\x1b_Ga=t,f=100,i=32;iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGP4z8DwHwAFAAH/iZk9HQAAAABJRU5ErkJggg==\x1b\\\x1b_Ga=p,i=32,c=1,r=1;\x1b\\",
        );

        let (_, _, images) = terminal.render().unwrap();
        assert_eq!(images.len(), 1);
        let pixels = images[0].source.to_rgba8().unwrap();
        assert_eq!(pixels.as_bytes().len(), 4);
    }

    #[test]
    fn accessible_text_announces_semantic_prompt_rows() {
        let mut terminal = TerminalCore::new(2, 32);
        terminal.process(b"\x1b]133;A\x07user@host$ \x1b]133;B\x07whoami\x1b]133;C\x07\r\nuser");

        let (accessible_text, rows, _) = terminal.render().unwrap();
        assert_eq!(
            rows[0].accessible_label.as_str(),
            "Shell prompt and command input"
        );
        assert_eq!(rows[0].accessible_value.as_str(), "user@host$ whoami");
        assert_eq!(rows[1].accessible_label.as_str(), "Command output");
        assert_eq!(rows[1].accessible_value.as_str(), "user");
        assert!(accessible_text.starts_with("Prompt: user@host$ whoami"));
        assert!(accessible_text.contains("\nCommand output: user"));
    }

    #[test]
    fn accessible_rows_label_command_output_from_osc_133() {
        let mut terminal = TerminalCore::new(4, 32);
        terminal.process(
            b"\x1b]133;A\x07user@host$ \x1b]133;B\x07printf result\x1b]133;C\x07\r\nresult\r\n\x1b]133;D;0\x07",
        );

        let (accessible_text, rows, _) = terminal.render().unwrap();
        let output = rows
            .iter()
            .find(|row| row.accessible_value.as_str() == "result")
            .expect("visible command output row");
        assert_eq!(output.accessible_label.as_str(), "Command output");
        assert!(accessible_text.contains("Command output: result"));
    }

    #[test]
    fn plain_terminal_text_is_not_mislabeled_as_shell_output() {
        let mut terminal = TerminalCore::new(2, 16);
        terminal.process("hello".as_bytes());
        let (_, rows, _) = terminal.render().unwrap();
        assert_eq!(rows[0].accessible_label.as_str(), "");
    }

    #[test]
    fn theme_changes_update_default_terminal_foreground_and_background() {
        use slint::Model;

        let mut terminal = TerminalCore::new_with_theme(2, 16, "Light");
        terminal.process(b"plain");
        let (_, rows, _) = terminal.render().unwrap();
        let segment = rows[0].segments.row_data(0).expect("plain text segment");
        assert_eq!(
            (
                segment.foreground.red(),
                segment.foreground.green(),
                segment.foreground.blue()
            ),
            (25, 32, 40)
        );
        assert_eq!(
            (
                segment.background.red(),
                segment.background.green(),
                segment.background.blue()
            ),
            (248, 250, 252)
        );

        terminal.set_theme("High contrast").unwrap();
        let (_, rows, _) = terminal.render().unwrap();
        let segment = rows[0].segments.row_data(0).expect("plain text segment");
        assert_eq!(
            (
                segment.foreground.red(),
                segment.foreground.green(),
                segment.foreground.blue()
            ),
            (255, 255, 255)
        );
        assert_eq!(
            (
                segment.background.red(),
                segment.background.green(),
                segment.background.blue()
            ),
            (0, 0, 0)
        );
    }

    #[test]
    fn renders_only_supported_osc8_hyperlink_targets() {
        let mut terminal = TerminalCore::new(2, 32);
        terminal.process(b"\x1b]8;;https://example.com/docs\x1b\\docs\x1b]8;;\x1b\\ javascript");

        let (_, rows, _) = terminal.render().unwrap();
        use slint::Model;
        let segment = (0..rows[0].segments.row_count())
            .filter_map(|index| rows[0].segments.row_data(index))
            .find(|segment| segment.text.as_str() == "docs")
            .expect("linked text segment");
        assert_eq!(segment.hyperlink.as_str(), "https://example.com/docs");
        assert!(segment.underline);

        terminal.process(b"\r\n\x1b]8;;javascript:alert(1)\x1b\\blocked\x1b]8;;\x1b\\");
        let (_, rows, _) = terminal.render().unwrap();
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
        let (_, rows, _) = terminal.render().unwrap();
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
