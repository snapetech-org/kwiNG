// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use anyhow::{Result, anyhow, bail};
use icy_sixel::{DcsSettings, SixelDecoder, SixelImage};

const MAX_DCS_BYTES: usize = 2 * 1024 * 1024;
const MAX_DIMENSION: usize = 2048;
const MAX_DECODED_PIXELS: usize = 2 * 1024 * 1024;
const MAX_DRAW_OPERATIONS: usize = 4 * 1024 * 1024;
const MAX_DCS_HEADER_BYTES: usize = 8192;

#[derive(Debug, PartialEq, Eq)]
pub(crate) enum InputSegment {
    Terminal(Vec<u8>),
    Sixel(Vec<u8>),
    Control(SixelControl),
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum SixelControl {
    Reset,
    SoftReset,
    DisplayMode(bool),
    PrivatePalette(bool),
    CursorRight(bool),
    GraphicsQuery {
        item: u16,
        action: u16,
        value: Option<u16>,
        extra: Option<u16>,
    },
    ModeQuery(u16),
}

enum InputState {
    Ground,
    Escape,
    Csi(Vec<u8>),
    DcsHeader(Vec<u8>),
    Sixel { dcs: Vec<u8>, escape: bool },
    DiscardSixel { escape: bool },
    PassthroughDcs { escape: bool },
}

/// Splits complete Sixel DCS messages from the byte stream while leaving
/// ordinary terminal bytes in their original order.
pub(crate) struct InputAdapter {
    state: InputState,
}

impl Default for InputAdapter {
    fn default() -> Self {
        Self {
            state: InputState::Ground,
        }
    }
}

impl InputAdapter {
    pub(crate) fn feed(&mut self, input: &[u8]) -> Vec<InputSegment> {
        let mut segments = Vec::new();
        let mut terminal = Vec::new();
        let mut i = 0;
        while i < input.len() {
            let state = std::mem::replace(&mut self.state, InputState::Ground);
            match state {
                InputState::Ground => match input[i] {
                    0x1b => {
                        flush_terminal(&mut segments, &mut terminal);
                        self.state = InputState::Escape;
                        i += 1;
                    }
                    0x90 => {
                        flush_terminal(&mut segments, &mut terminal);
                        self.state = InputState::DcsHeader(vec![0x90]);
                        i += 1;
                    }
                    0x9b => {
                        flush_terminal(&mut segments, &mut terminal);
                        self.state = InputState::Csi(vec![0x9b]);
                        i += 1;
                    }
                    byte => {
                        terminal.push(byte);
                        i += 1;
                        self.state = InputState::Ground;
                    }
                },
                InputState::Escape => {
                    if input[i] == b'P' {
                        self.state = InputState::DcsHeader(vec![0x1b, b'P']);
                        i += 1;
                    } else if input[i] == b'[' {
                        self.state = InputState::Csi(vec![0x1b, b'[']);
                        i += 1;
                    } else {
                        terminal.push(0x1b);
                        if input[i] == b'c' {
                            terminal.push(input[i]);
                            flush_terminal(&mut segments, &mut terminal);
                            segments.push(InputSegment::Control(SixelControl::Reset));
                            i += 1;
                        }
                        self.state = InputState::Ground;
                    }
                }
                InputState::Csi(mut sequence) => {
                    let byte = input[i];
                    sequence.push(byte);
                    i += 1;
                    if (0x40..=0x7e).contains(&byte) {
                        let controls = csi_controls(&sequence);
                        if controls.is_empty() {
                            terminal.extend_from_slice(&sequence);
                        } else {
                            flush_terminal(&mut segments, &mut terminal);
                            let query = controls.iter().any(|control| {
                                matches!(
                                    control,
                                    SixelControl::ModeQuery(_) | SixelControl::GraphicsQuery { .. }
                                )
                            });
                            if !query {
                                segments.push(InputSegment::Terminal(sequence));
                            }
                            for control in controls {
                                segments.push(InputSegment::Control(control));
                            }
                        }
                        self.state = InputState::Ground;
                    } else if sequence.len() > MAX_DCS_HEADER_BYTES {
                        terminal.extend_from_slice(&sequence);
                        self.state = InputState::Ground;
                    } else {
                        self.state = InputState::Csi(sequence);
                    }
                }
                InputState::DcsHeader(mut header) => {
                    let byte = input[i];
                    header.push(byte);
                    i += 1;
                    if (0x40..=0x7e).contains(&byte) {
                        if byte == b'q' {
                            self.state = InputState::Sixel {
                                dcs: header,
                                escape: false,
                            };
                        } else {
                            terminal.extend_from_slice(&header);
                            self.state = InputState::PassthroughDcs { escape: false };
                        }
                    } else if header.len() > MAX_DCS_HEADER_BYTES {
                        terminal.extend_from_slice(&header);
                        self.state = InputState::PassthroughDcs { escape: false };
                    } else {
                        self.state = InputState::DcsHeader(header);
                    }
                }
                InputState::Sixel { mut dcs, escape } => {
                    let byte = input[i];
                    if escape {
                        if byte == b'\\' {
                            dcs.push(byte);
                            segments.push(InputSegment::Sixel(dcs));
                            self.state = InputState::Ground;
                            i += 1;
                        } else {
                            terminal.push(0x1b);
                            self.state = InputState::Ground;
                        }
                    } else if byte == 0x1b {
                        dcs.push(byte);
                        i += 1;
                        if dcs.len() > MAX_DCS_BYTES {
                            self.state = InputState::DiscardSixel { escape: true };
                        } else {
                            self.state = InputState::Sixel { dcs, escape: true };
                        }
                    } else if byte == 0x9c {
                        dcs.push(byte);
                        segments.push(InputSegment::Sixel(dcs));
                        self.state = InputState::Ground;
                        i += 1;
                    } else if byte == 0x18 || byte == 0x1a {
                        self.state = InputState::Ground;
                        i += 1;
                    } else {
                        dcs.push(byte);
                        i += 1;
                        self.state = if dcs.len() > MAX_DCS_BYTES {
                            InputState::DiscardSixel { escape: false }
                        } else {
                            InputState::Sixel { dcs, escape: false }
                        };
                    }
                }
                InputState::DiscardSixel { escape } => {
                    let byte = input[i];
                    if escape {
                        if byte == b'\\' {
                            self.state = InputState::Ground;
                            i += 1;
                        } else {
                            terminal.push(0x1b);
                            self.state = InputState::Ground;
                        }
                    } else if byte == 0x1b {
                        self.state = InputState::DiscardSixel { escape: true };
                        i += 1;
                    } else if byte == 0x9c || byte == 0x18 || byte == 0x1a {
                        self.state = InputState::Ground;
                        i += 1;
                    } else {
                        self.state = InputState::DiscardSixel { escape: false };
                        i += 1;
                    }
                }
                InputState::PassthroughDcs { escape } => {
                    let byte = input[i];
                    terminal.push(byte);
                    i += 1;
                    self.state = if escape && byte == b'\\' || byte == 0x9c {
                        InputState::Ground
                    } else {
                        InputState::PassthroughDcs {
                            escape: byte == 0x1b,
                        }
                    };
                }
            }
        }
        flush_terminal(&mut segments, &mut terminal);
        segments
    }
}

fn flush_terminal(segments: &mut Vec<InputSegment>, terminal: &mut Vec<u8>) {
    if !terminal.is_empty() {
        segments.push(InputSegment::Terminal(std::mem::take(terminal)));
    }
}

/// Keeps private and shared Sixel color-register state independent.
pub(crate) struct Decoder {
    shared: SixelDecoder,
}

impl Decoder {
    pub(crate) fn new() -> Result<Self> {
        Ok(Self {
            shared: seeded_decoder()?,
        })
    }

    pub(crate) fn reset(&mut self) -> Result<()> {
        self.shared = seeded_decoder()?;
        Ok(())
    }

    pub(crate) fn decode(
        &mut self,
        dcs: &[u8],
        private_registers: bool,
        register_count: u16,
    ) -> Result<(SixelImage, bool, usize, usize)> {
        let (expected_width, expected_height, aspect_v, aspect_h) = preflight(dcs, register_count)?;
        let (aspect_ratio, background, _grid_size, payload) = dcs_parts(dcs)?;
        let transparent_background = background == Some(1);
        let aspect_ratio = aspect_ratio.filter(|value| *value <= 9).unwrap_or(0);
        // The Qt Sixel adapter ignores P3; do not let the external decoder's
        // grid-size extension silently change the image aspect ratio.
        let settings = DcsSettings::new(Some(aspect_ratio), Some(1), None);
        let image = if private_registers {
            seeded_decoder()?.decode_from_dcs(payload, settings)
        } else {
            self.shared.decode_from_dcs(payload, settings)
        };
        let mut image = image.map_err(anyhow::Error::new)?;
        let pixels = image
            .width
            .checked_mul(image.height)
            .ok_or_else(|| anyhow!("Sixel image dimensions overflow"))?;
        if pixels == 0 || pixels > MAX_DECODED_PIXELS {
            bail!("Sixel image exceeds the decoded pixel limit");
        }
        if image.width != expected_width || image.height != expected_height {
            let expected_bytes = expected_width
                .checked_mul(expected_height)
                .and_then(|pixels| pixels.checked_mul(4))
                .ok_or_else(|| anyhow!("Sixel image dimensions overflow"))?;
            let mut clipped = vec![0; expected_bytes];
            let copy_width = image.width.min(expected_width);
            let copy_height = image.height.min(expected_height);
            for y in 0..copy_height {
                let source_start = y * image.width * 4;
                let target_start = y * expected_width * 4;
                let bytes = copy_width * 4;
                clipped[target_start..target_start + bytes]
                    .copy_from_slice(&image.pixels[source_start..source_start + bytes]);
            }
            image.width = expected_width;
            image.height = expected_height;
            image.pixels = clipped;
        }
        let corrected_height = expected_height
            .saturating_mul(aspect_v)
            .checked_div(aspect_h)
            .unwrap_or(1)
            .clamp(1, MAX_DIMENSION);
        Ok((
            image,
            transparent_background,
            expected_width,
            corrected_height,
        ))
    }
}

fn csi_controls(sequence: &[u8]) -> Vec<SixelControl> {
    if sequence == b"\x1b[!p" || sequence == b"\x9b!p" {
        return vec![SixelControl::SoftReset];
    }
    let private_body = sequence
        .strip_prefix(b"\x1b[?")
        .or_else(|| sequence.strip_prefix(b"\x9b?"));
    if let Some(body) = private_body {
        if let Some(parameters) = body.strip_suffix(b"$p") {
            if let Ok((mode, end)) = decimal(parameters, 0) {
                if end == parameters.len() && matches!(mode, 80 | 1070 | 8452) {
                    return vec![SixelControl::ModeQuery(mode as u16)];
                }
            }
        }
        if let Some(parameters) = body.strip_suffix(b"S") {
            let values = parameters
                .split(|byte| *byte == b';')
                .map(|field| {
                    if field.is_empty() {
                        return Ok(None);
                    }
                    let (value, end) = decimal(field, 0)?;
                    if end != field.len() || value > usize::from(u16::MAX) {
                        bail!("Sixel graphics query parameter is invalid");
                    }
                    Ok(Some(value as u16))
                })
                .collect::<Result<Vec<_>>>();
            if let Ok(values) = values {
                if (2..=4).contains(&values.len()) {
                    return vec![SixelControl::GraphicsQuery {
                        item: values[0].unwrap_or(0),
                        action: values[1].unwrap_or(0),
                        value: values.get(2).copied().flatten(),
                        extra: values.get(3).copied().flatten(),
                    }];
                }
            }
        }
    }
    let Some(body) =
        private_body.and_then(|body| body.strip_suffix(b"h").or_else(|| body.strip_suffix(b"l")))
    else {
        return Vec::new();
    };
    let enabled = sequence.ends_with(b"h");
    let modes = body
        .split(|byte| *byte == b';')
        .filter_map(|mode| std::str::from_utf8(mode).ok()?.parse::<u16>().ok())
        .collect::<Vec<_>>();
    let mut controls = Vec::new();
    if modes.contains(&80) {
        controls.push(SixelControl::DisplayMode(enabled));
    }
    if modes.contains(&1070) {
        controls.push(SixelControl::PrivatePalette(enabled));
    }
    if modes.contains(&8452) {
        controls.push(SixelControl::CursorRight(enabled));
    }
    controls
}

fn seeded_decoder() -> Result<SixelDecoder> {
    let mut decoder = SixelDecoder::new();
    let vt340 = [
        (0, 0, 0),
        (20, 20, 80),
        (80, 13, 13),
        (20, 80, 20),
        (80, 20, 80),
        (20, 80, 80),
        (80, 80, 20),
        (53, 53, 53),
        (26, 26, 26),
        (33, 33, 60),
        (60, 26, 26),
        (33, 60, 33),
        (60, 33, 60),
        (33, 60, 60),
        (60, 60, 33),
        (80, 80, 80),
    ];
    let mut dcs = Vec::with_capacity(4096);
    dcs.extend_from_slice(b"\x1bPq");
    for index in 0..256 {
        let (red, green, blue) = vt340.get(index).copied().unwrap_or((0, 0, 0));
        dcs.extend_from_slice(format!("#{index};2;{red};{green};{blue}").as_bytes());
    }
    dcs.extend_from_slice(b"#0!1~\x1b\\");
    let _ = decoder.decode(&dcs).map_err(anyhow::Error::new)?;
    Ok(decoder)
}

/// Rejects oversized streams and raster/work budgets before invoking the image decoder.
fn preflight(dcs: &[u8], register_count: u16) -> Result<(usize, usize, usize, usize)> {
    if dcs.len() > MAX_DCS_BYTES {
        bail!("Sixel DCS exceeds the encoded byte limit");
    }
    let (p1, _, _, payload) = dcs_parts(dcs)?;
    let (mut aspect_v, mut aspect_h) = match p1.filter(|value| *value <= 9).unwrap_or(0) {
        0 | 1 | 5 | 6 => (2, 1),
        2 => (5, 1),
        3 | 4 => (3, 1),
        7..=9 => (1, 1),
        _ => (2, 1),
    };
    let mut x = 0_usize;
    let mut y = 0_usize;
    let mut width = 0_usize;
    let mut height = 0_usize;
    let mut declared_height = false;
    let mut draw_operations = 0_usize;
    let mut i = 0_usize;
    while i < payload.len() {
        match payload[i] {
            b'\r' | b'\n' => i += 1,
            b'$' => {
                x = 0;
                i += 1;
            }
            b'-' => {
                y = y
                    .checked_add(6)
                    .ok_or_else(|| anyhow!("Sixel height overflow"))?;
                x = 0;
                i += 1;
                if y >= MAX_DIMENSION {
                    bail!("Sixel dimensions exceed the 2048 pixel limit");
                }
            }
            b'!' => {
                i += 1;
                let (repeat, next) = decimal(payload, i)?;
                if repeat == 0 || repeat > 65_535 {
                    bail!("Sixel repeat count is outside the supported range");
                }
                i = next;
                let Some(raster) = payload
                    .get(i)
                    .copied()
                    .filter(|byte| (0x3f..=0x7e).contains(byte))
                else {
                    bail!("Sixel repeat command has no raster character");
                };
                i += 1;
                if x.saturating_add(repeat) > MAX_DIMENSION || y.saturating_add(6) > MAX_DIMENSION {
                    bail!("Sixel dimensions exceed the 2048 pixel limit");
                }
                x = x
                    .checked_add(repeat)
                    .ok_or_else(|| anyhow!("Sixel width overflow"))?;
                draw_operations = draw_operations
                    .checked_add(repeat)
                    .ok_or_else(|| anyhow!("Sixel work limit overflow"))?;
                for bit in 0..6 {
                    if (raster - b'?') & (1 << bit) != 0 {
                        height = height.max(y.saturating_add(bit + 1));
                    }
                }
                if !declared_height {
                    height = height.max(y.saturating_add(6));
                }
            }
            b'"' => {
                i += 1;
                let (raster_width, raster_height, next, raster_aspect_v, raster_aspect_h) =
                    raster_dimensions(payload, i)?;
                i = next;
                width = width.max(raster_width);
                height = height.max(raster_height);
                declared_height = raster_height > 0;
                aspect_v = raster_aspect_v;
                aspect_h = raster_aspect_h;
            }
            b'#' => {
                i += 1;
                let (register, next) = decimal(payload, i)?;
                i = next;
                if register >= usize::from(register_count) {
                    bail!("Sixel color register exceeds the configured register count");
                }
                if payload.get(i) == Some(&b';') {
                    i += 1;
                    let mut values = Vec::with_capacity(4);
                    loop {
                        let (value, next) = decimal(payload, i)?;
                        values.push(value);
                        i = next;
                        if payload.get(i) != Some(&b';') {
                            break;
                        }
                        i += 1;
                        if values.len() >= 4 {
                            bail!("Sixel color definition has too many parameters");
                        }
                    }
                    if values.len() != 4 {
                        bail!("Sixel color definition requires a mode and three components");
                    }
                    match values[0] {
                        1 if values[1] <= 360 && values[2] <= 100 && values[3] <= 100 => {}
                        2 if values[1] <= 100 && values[2] <= 100 && values[3] <= 100 => {}
                        _ => bail!("Sixel color definition is outside the supported range"),
                    }
                }
            }
            byte if (0x3f..=0x7e).contains(&byte) => {
                i += 1;
                if x >= MAX_DIMENSION || y.saturating_add(6) > MAX_DIMENSION {
                    bail!("Sixel dimensions exceed the 2048 pixel limit");
                }
                x = x
                    .checked_add(1)
                    .ok_or_else(|| anyhow!("Sixel width overflow"))?;
                draw_operations = draw_operations
                    .checked_add(1)
                    .ok_or_else(|| anyhow!("Sixel work limit overflow"))?;
                for bit in 0..6 {
                    if (byte - b'?') & (1 << bit) != 0 {
                        height = height.max(y.saturating_add(bit + 1));
                    }
                }
                if !declared_height {
                    height = height.max(y.saturating_add(6));
                }
            }
            _ => bail!("Sixel raster contains an unsupported byte"),
        }
        width = width.max(x);
        if width > MAX_DIMENSION || height > MAX_DIMENSION {
            bail!("Sixel dimensions exceed the 2048 pixel limit");
        }
        if width.saturating_mul(height) > MAX_DECODED_PIXELS {
            bail!("Sixel raster exceeds the decoded pixel budget");
        }
        if draw_operations > MAX_DRAW_OPERATIONS {
            bail!("Sixel raster exceeds the decode work budget");
        }
    }
    if width == 0 || height == 0 {
        bail!("Sixel raster is empty");
    }
    Ok((width, height, aspect_v, aspect_h))
}

fn dcs_parts(dcs: &[u8]) -> Result<(Option<u16>, Option<u16>, Option<u16>, &[u8])> {
    let start = match dcs {
        [0x1b, b'P', ..] => 2,
        [0x90, ..] => 1,
        _ => bail!("Sixel stream is missing a DCS introducer"),
    };
    let mut i = start;
    while let Some(byte) = dcs.get(i).copied() {
        i += 1;
        if byte == b'q' {
            let header = &dcs[start..i - 1];
            let mut parameters = [None; 3];
            if !header.is_empty() {
                for (index, parameter) in header.split(|byte| *byte == b';').enumerate() {
                    if index >= parameters.len() {
                        bail!("Sixel DCS header has too many parameters");
                    }
                    if !parameter.is_empty() {
                        let (value, end) = decimal(parameter, 0)?;
                        if end != parameter.len() || value > usize::from(u16::MAX) {
                            bail!("Sixel DCS header parameter is invalid");
                        }
                        parameters[index] = Some(value as u16);
                    }
                }
            }
            let payload = &dcs[i..];
            let terminator = payload
                .windows(2)
                .position(|window| window == b"\x1b\\")
                .map(|position| position + 2)
                .or_else(|| {
                    payload
                        .iter()
                        .position(|byte| *byte == 0x9c)
                        .map(|position| position + 1)
                })
                .ok_or_else(|| anyhow!("Sixel DCS has no string terminator"))?;
            if terminator != payload.len() {
                bail!("Sixel DCS contains trailing terminal data");
            }
            return Ok((
                parameters[0],
                parameters[1],
                parameters[2],
                &payload[..terminator - if payload.ends_with(b"\x1b\\") { 2 } else { 1 }],
            ));
        }
        if !(0x30..=0x3f).contains(&byte) {
            bail!("Sixel DCS header does not end in q");
        }
    }
    bail!("Sixel DCS header is incomplete")
}

fn decimal(bytes: &[u8], mut i: usize) -> Result<(usize, usize)> {
    let start = i;
    let mut value = 0_usize;
    while let Some(byte @ b'0'..=b'9') = bytes.get(i).copied() {
        value = value
            .saturating_mul(10)
            .saturating_add(usize::from(byte - b'0'));
        i += 1;
    }
    if i == start {
        bail!("Sixel command requires a decimal parameter");
    }
    Ok((value, i))
}

fn raster_dimensions(bytes: &[u8], mut i: usize) -> Result<(usize, usize, usize, usize, usize)> {
    let mut values = [0_usize; 4];
    let mut count = 0;
    loop {
        if count == values.len() {
            bail!("Sixel raster attributes have too many parameters");
        }
        let (value, next) = decimal(bytes, i)?;
        values[count] = value;
        count += 1;
        i = next;
        if bytes.get(i) != Some(&b';') {
            break;
        }
        i += 1;
    }
    if !(1..=100).contains(&values[0]) || !(1..=100).contains(&values[1]) {
        bail!("Sixel pixel aspect ratio is outside the supported range");
    }
    match count {
        2 => Ok((0, 0, i, values[0], values[1])),
        4 if values[2] <= MAX_DIMENSION
            && values[3] <= MAX_DIMENSION
            && values[2].saturating_mul(values[3]) <= MAX_DECODED_PIXELS =>
        {
            Ok((values[2], values[3], i, values[0], values[1]))
        }
        _ => bail!("Sixel raster attributes require two or four parameters"),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn decodes_a_bounded_sixel_raster_and_preserves_its_palette() {
        let mut decoder = Decoder::new().unwrap();
        let (image, transparent, _, _) = decoder
            .decode(b"\x1bPq#1;2;100;0;0#1~-\x1b\\", true, 256)
            .unwrap();
        assert!(!transparent);
        assert_eq!((image.width, image.height), (1, 6));
        assert_eq!(&image.pixels[..4], &[255, 0, 0, 255]);

        let (private, _, _, _) = decoder.decode(b"\x1bPq#1~\x1b\\", true, 256).unwrap();
        assert_eq!(&private.pixels[..4], &[51, 51, 204, 255]);
        let (shared, _, _, _) = decoder
            .decode(b"\x1bPq#1;2;100;0;0#1~\x1b\\", false, 256)
            .unwrap();
        assert_eq!(&shared.pixels[..4], &[255, 0, 0, 255]);
        let (inherited, _, _, _) = decoder.decode(b"\x1bPq#1~\x1b\\", false, 256).unwrap();
        assert_eq!(&inherited.pixels[..4], &[255, 0, 0, 255]);
    }

    #[test]
    fn rejects_oversized_dimensions_and_work_before_decoding() {
        assert!(preflight(b"\x1bPq\"1;1;2049;1\x1b\\", 256).is_err());
        assert!(preflight(b"\x1bPq\"1;1;2048;2048\x1b\\", 256).is_err());
        assert!(preflight(b"\x1bPq!65535~\x1b\\", 256).is_err());
    }

    #[test]
    fn validates_color_registers_and_raster_attributes_before_decoding() {
        assert!(preflight(b"\x1bPq#16;2;100;0;0~\x1b\\", 16).is_err());
        assert!(preflight(b"\x1bPq#1;2;100;0~\x1b\\", 256).is_err());
        assert!(preflight(b"\x1bPq\"0;1;1;1~\x1b\\", 256).is_err());
        assert!(preflight(b"\x1bPq\"1;1;2;3;4~\x1b\\", 256).is_err());
        assert!(preflight(b"\x1bPq?\x1b\\", 256).is_ok());
    }

    #[test]
    fn matches_vt340_palette_and_p1_aspect_defaults() {
        let palette = [
            (0, 0, 0),
            (20, 20, 80),
            (80, 13, 13),
            (20, 80, 20),
            (80, 20, 80),
            (20, 80, 80),
            (80, 80, 20),
            (53, 53, 53),
            (26, 26, 26),
            (33, 33, 60),
            (60, 26, 26),
            (33, 60, 33),
            (60, 33, 60),
            (33, 60, 60),
            (60, 60, 33),
            (80, 80, 80),
            (0, 0, 0),
        ];
        for (index, (red, green, blue)) in palette.into_iter().enumerate() {
            let dcs = format!("\x1bP7;0;0q#{index}~\x1b\\");
            let (image, _, _, _) = Decoder::new()
                .unwrap()
                .decode(dcs.as_bytes(), true, 256)
                .unwrap();
            assert_eq!(
                &image.pixels[..4],
                &[
                    (red * 255 / 100) as u8,
                    (green * 255 / 100) as u8,
                    (blue * 255 / 100) as u8,
                    255,
                ],
                "VT340 register {index}"
            );
        }

        let (_, _, default_width, default_height) = Decoder::new()
            .unwrap()
            .decode(b"\x1bPq#1~\x1b\\", true, 256)
            .unwrap();
        assert_eq!((default_width, default_height), (1, 12));
        let (_, _, square_width, square_height) = Decoder::new()
            .unwrap()
            .decode(b"\x1bP7;0;0q#1~\x1b\\", true, 256)
            .unwrap();
        assert_eq!((square_width, square_height), (1, 6));
        let (_, _, ignored_width, ignored_height) = Decoder::new()
            .unwrap()
            .decode(b"\x1bP7;0;100q#1~\x1b\\", true, 256)
            .unwrap();
        assert_eq!((ignored_width, ignored_height), (1, 6));
        let (_, _, raster_width, raster_height) = Decoder::new()
            .unwrap()
            .decode(b"\x1bP2;0;0q\"1;1;1;2#1@\x1b\\", true, 256)
            .unwrap();
        assert_eq!((raster_width, raster_height), (1, 2));
        let (_, _, arbitrary_width, arbitrary_height) = Decoder::new()
            .unwrap()
            .decode(b"\x1bP7;0;0q\"7;3;1;6#1~\x1b\\", true, 256)
            .unwrap();
        assert_eq!((arbitrary_width, arbitrary_height), (1, 14));
    }

    #[test]
    fn decodes_dec_hls_and_transparent_undrawn_pixels() {
        let (image, transparent, _, _) = Decoder::new()
            .unwrap()
            .decode(
                b"\x1bP0;1;0q\"1;1;2;12#1;1;0;50;100@?$-#2;2;100;100;100?@\x1b\\",
                true,
                256,
            )
            .unwrap();
        assert!(transparent);
        assert_eq!((image.width, image.height), (2, 12));
        assert_eq!(&image.pixels[..4], &[0, 0, 255, 255]);
        assert_eq!(image.pixels[7], 0);
        assert_eq!(
            &image.pixels[(6 * 2 + 1) * 4..(6 * 2 + 1) * 4 + 4],
            &[255; 4]
        );
    }

    #[test]
    fn accepts_split_band_and_carriage_return_commands_within_budget() {
        let mut decoder = Decoder::new().unwrap();
        let (image, _, _, _) = decoder
            .decode(b"\x1bPq#2;2;100;50;0!2~-!2~\x1b\\", true, 256)
            .unwrap();
        assert_eq!((image.width, image.height), (2, 12));
        assert_eq!(image.pixels.len(), 2 * 12 * 4);
    }

    #[test]
    fn splits_only_complete_sixel_dcs_across_arbitrary_chunks() {
        let mut input = InputAdapter::default();
        assert_eq!(
            input.feed(b"before\x1bP7;1q#1!2"),
            vec![InputSegment::Terminal(b"before".to_vec())]
        );
        assert_eq!(input.feed(b"~\x1b"), Vec::<InputSegment>::new());
        assert_eq!(
            input.feed(b"\\after"),
            vec![
                InputSegment::Sixel(b"\x1bP7;1q#1!2~\x1b\\".to_vec()),
                InputSegment::Terminal(b"after".to_vec()),
            ]
        );
    }

    #[test]
    fn accepts_eight_bit_dcs_and_string_terminators() {
        let mut input = InputAdapter::default();
        assert_eq!(
            input.feed(b"\x907;0;0q#1~\x9c"),
            vec![InputSegment::Sixel(b"\x907;0;0q#1~\x9c".to_vec())]
        );
        let (image, _, _, _) = Decoder::new()
            .unwrap()
            .decode(b"\x907;0;0q#1~\x9c", true, 256)
            .unwrap();
        assert_eq!((image.width, image.height), (1, 6));
    }

    #[test]
    fn passes_other_dcs_and_reports_sixel_modes_in_stream_order() {
        let mut input = InputAdapter::default();
        assert_eq!(
            input.feed(b"\x1bP1$r\x1bPqstill-data\x1b\\"),
            vec![InputSegment::Terminal(
                b"\x1bP1$r\x1bPqstill-data\x1b\\".to_vec()
            )]
        );
        assert_eq!(
            input.feed(b"x\x1b[?80;1070;8452h"),
            vec![
                InputSegment::Terminal(b"x".to_vec()),
                InputSegment::Terminal(b"\x1b[?80;1070;8452h".to_vec()),
                InputSegment::Control(SixelControl::DisplayMode(true)),
                InputSegment::Control(SixelControl::PrivatePalette(true)),
                InputSegment::Control(SixelControl::CursorRight(true)),
            ]
        );
    }

    #[test]
    fn consumes_sixel_mode_and_graphics_queries_for_adapter_replies() {
        let mut input = InputAdapter::default();
        assert_eq!(
            input.feed(b"\x1b[?80$p\x1b[?1;4;0S\x1b[?1;2S"),
            vec![
                InputSegment::Control(SixelControl::ModeQuery(80)),
                InputSegment::Control(SixelControl::GraphicsQuery {
                    item: 1,
                    action: 4,
                    value: Some(0),
                    extra: None,
                }),
                InputSegment::Control(SixelControl::GraphicsQuery {
                    item: 1,
                    action: 2,
                    value: None,
                    extra: None,
                }),
            ]
        );
    }

    #[test]
    fn drops_oversized_sixel_dcs_but_keeps_following_terminal_text() {
        let mut input = InputAdapter::default();
        let mut dcs = b"\x1bPq".to_vec();
        dcs.resize(MAX_DCS_BYTES + 1, b'~');
        dcs.extend_from_slice(b"\x1b\\tail");
        assert_eq!(
            input.feed(&dcs),
            vec![InputSegment::Terminal(b"tail".to_vec())]
        );
    }
}
