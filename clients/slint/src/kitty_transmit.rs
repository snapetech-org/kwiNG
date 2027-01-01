// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use base64::Engine;
use base64::engine::general_purpose::STANDARD as BASE64;
use std::io::Cursor;
#[cfg(not(target_arch = "wasm32"))]
use std::io::Read;
#[cfg(not(target_arch = "wasm32"))]
use std::path::Path;

const MAX_PNG_BYTES: usize = 700 * 1024;
const MAX_IMAGE_PIXELS: usize = 4_000_000;
const MAX_APC_PAYLOAD_BYTES: usize = 4096;

#[cfg(not(target_arch = "wasm32"))]
pub(crate) fn read_selected_file(path: &Path) -> Result<Vec<u8>, String> {
    let file = std::fs::File::open(path)
        .map_err(|error| format!("Could not read the selected PNG file: {error}"))?;
    let mut bytes = Vec::with_capacity(MAX_PNG_BYTES);
    file.take((MAX_PNG_BYTES + 1) as u64)
        .read_to_end(&mut bytes)
        .map_err(|error| format!("Could not read the selected PNG file: {error}"))?;
    if bytes.len() > MAX_PNG_BYTES {
        return Err("Choose a PNG image no larger than 700 KiB.".to_owned());
    }
    Ok(bytes)
}

/// Build one bounded Kitty graphics command for a PNG selected by the user.
/// The file is sent inline so this works for remote terminals and WebAssembly.
pub(crate) fn transmit_png(bytes: &[u8]) -> Result<(String, u32, u32), String> {
    if bytes.is_empty() || bytes.len() > MAX_PNG_BYTES {
        return Err("Choose a PNG image no larger than 700 KiB.".to_owned());
    }

    let mut decoder = png::Decoder::new(Cursor::new(bytes));
    decoder.set_transformations(png::Transformations::ALPHA | png::Transformations::STRIP_16);
    let mut reader = decoder
        .read_info()
        .map_err(|_| "The selected file is not a valid PNG image.".to_owned())?;
    let width = reader.info().width;
    let height = reader.info().height;
    let pixel_count = usize::try_from(width)
        .ok()
        .and_then(|width| {
            usize::try_from(height)
                .ok()
                .and_then(|height| width.checked_mul(height))
        })
        .ok_or_else(|| "The selected PNG dimensions are too large.".to_owned())?;
    if width == 0 || height == 0 || pixel_count > MAX_IMAGE_PIXELS {
        return Err("Choose a PNG image with at most 4 million pixels.".to_owned());
    }
    let decoded_size = reader
        .output_buffer_size()
        .ok_or_else(|| "The selected PNG dimensions are too large.".to_owned())?;
    if decoded_size > MAX_IMAGE_PIXELS * 4 {
        return Err("The selected PNG expands beyond the image limit.".to_owned());
    }
    let mut decoded = vec![0; decoded_size];
    reader
        .next_frame(&mut decoded)
        .map_err(|_| "The selected file is not a valid PNG image.".to_owned())?;
    reader
        .finish()
        .map_err(|_| "The selected file is not a valid PNG image.".to_owned())?;

    let encoded = BASE64.encode(bytes);
    let chunks = encoded.as_bytes().chunks(MAX_APC_PAYLOAD_BYTES);
    let mut command =
        String::with_capacity(encoded.len() + encoded.len() / MAX_APC_PAYLOAD_BYTES * 12 + 32);
    let chunk_count = chunks.len();
    for (index, chunk) in chunks.enumerate() {
        let more = index + 1 < chunk_count;
        command.push_str("\x1b_G");
        if index == 0 {
            command.push_str("a=T,f=100,");
        }
        command.push_str(if more { "m=1;" } else { "m=0;" });
        command.push_str(std::str::from_utf8(chunk).expect("base64 is ASCII"));
        command.push_str("\x1b\\");
    }
    if command.len() > 1024 * 1024 {
        return Err("The selected PNG exceeds the terminal transmission limit.".to_owned());
    }

    Ok((command, width, height))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn png(width: u32, height: u32, bytes_per_pixel: usize) -> Vec<u8> {
        let mut data = Vec::new();
        let mut encoder = png::Encoder::new(&mut data, width, height);
        encoder.set_color(png::ColorType::Rgb);
        encoder.set_depth(png::BitDepth::Eight);
        let mut writer = encoder.write_header().expect("write PNG header");
        let length = width as usize * height as usize * bytes_per_pixel;
        let mut state = 0x9e37_79b9_u32;
        let pixels = (0..length)
            .map(|_| {
                state ^= state << 13;
                state ^= state >> 17;
                state ^= state << 5;
                (state >> 24) as u8
            })
            .collect::<Vec<_>>();
        writer.write_image_data(&pixels).expect("write PNG pixels");
        drop(writer);
        data
    }

    #[test]
    fn transmits_a_valid_png_as_kitty_apc_chunks() {
        let data = png(128, 128, 3);
        let (command, width, height) = transmit_png(&data).expect("valid PNG transmission");
        assert_eq!((width, height), (128, 128));
        assert!(command.starts_with("\x1b_Ga=T,f=100,m=1;"));
        assert!(command.contains("\x1b_Gm=1;"));
        assert!(command.ends_with("\x1b\\"));
        assert!(command.contains("\x1b_Gm=0;"));

        let transmitted = command
            .split("\x1b_G")
            .skip(1)
            .map(|chunk| chunk.split_once(';').expect("chunk header").1)
            .map(|chunk| chunk.split_once("\x1b\\").expect("chunk terminator").0)
            .collect::<String>();
        assert_eq!(BASE64.decode(transmitted).unwrap(), data);
    }

    #[test]
    fn rejects_oversized_and_malformed_pngs() {
        assert!(transmit_png(&vec![0; MAX_PNG_BYTES + 1]).is_err());
        assert!(transmit_png(b"not a png").is_err());
    }

    #[test]
    fn rejects_images_above_the_pixel_limit() {
        let mut data = Vec::new();
        let mut encoder = png::Encoder::new(&mut data, 2001, 2000);
        encoder.set_color(png::ColorType::Rgb);
        encoder.set_depth(png::BitDepth::Eight);
        let mut writer = encoder.write_header().expect("write PNG header");
        writer
            .write_image_data(&vec![0; 2001 * 2000 * 3])
            .expect("write PNG pixels");
        drop(writer);
        assert!(
            transmit_png(&data)
                .unwrap_err()
                .contains("4 million pixels")
        );
    }
}
