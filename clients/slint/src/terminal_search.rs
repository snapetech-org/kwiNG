// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use std::collections::BTreeSet;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct SearchMatch {
    pub absolute_row: usize,
    pub scrollback_offset: usize,
    pub visible_row: usize,
    pub index: usize,
    pub total: usize,
}

/// Find the next matching terminal row in the bounded scrollback and live view.
/// Search temporarily visits viewport-sized pages, then leaves the screen at
/// the page containing the selected result.
pub fn navigate(
    screen: &mut vt100::Screen,
    query: &str,
    selected_row: Option<usize>,
    backwards: bool,
) -> Option<SearchMatch> {
    let query = query.trim().to_lowercase();
    if query.is_empty() {
        return None;
    }

    let (height, width) = screen.size();
    let viewport_rows = usize::from(height.get());
    let scrollback_len = screen.scrollback_len();
    let original_offset = screen.scrollback();
    let mut matching_rows = BTreeSet::new();
    let mut page_offset = 0;

    loop {
        screen.set_scrollback(page_offset);
        let first_row = scrollback_len.saturating_sub(page_offset);
        for (row, contents) in screen.rows(0, width.get()).enumerate() {
            if contents.to_lowercase().contains(&query) {
                matching_rows.insert(first_row + row);
            }
        }
        if page_offset >= scrollback_len {
            break;
        }
        page_offset = page_offset
            .saturating_add(viewport_rows)
            .min(scrollback_len);
    }

    let matching_rows = matching_rows.into_iter().collect::<Vec<_>>();
    if matching_rows.is_empty() {
        screen.set_scrollback(original_offset);
        return None;
    }

    let selected_index = if backwards {
        selected_row
            .and_then(|selected| matching_rows.iter().rposition(|row| *row < selected))
            .unwrap_or(matching_rows.len() - 1)
    } else {
        selected_row
            .and_then(|selected| matching_rows.iter().position(|row| *row > selected))
            .unwrap_or(0)
    };
    let absolute_row = matching_rows[selected_index];
    let center_row = viewport_rows / 2;
    let target_offset = if absolute_row >= scrollback_len {
        center_row.saturating_sub(absolute_row - scrollback_len)
    } else {
        scrollback_len
            .saturating_sub(absolute_row)
            .saturating_add(center_row)
            .min(scrollback_len)
    };
    screen.set_scrollback(target_offset);
    let visible_row = absolute_row.saturating_sub(scrollback_len.saturating_sub(target_offset));

    Some(SearchMatch {
        absolute_row,
        scrollback_offset: target_offset,
        visible_row,
        index: selected_index + 1,
        total: matching_rows.len(),
    })
}

/// Take one consistent, selectable snapshot on request. Visit each physical
/// row exactly once, joining soft wraps even where two pages meet. Slint's
/// selection API uses UTF-8 byte offsets, not terminal cell indices.
pub fn snapshot(screen: &mut vt100::Screen, start: (i32, i32), end: (i32, i32)) -> (String, usize, usize) {
    let (height, width) = screen.size();
    let height = usize::from(height.get());
    let limit = if screen.alternate_screen() { 0 } else { screen.scrollback_len() };
    let saved = screen.scrollback().min(limit);
    let first = limit - saved;
    let point = |(y, x): (i32, i32)| {
        (first + (y.max(0) as usize).min(height - 1), x.clamp(0, i32::from(width.get())) as u16)
    };
    let points = [point(start), point(end)];
    let mut offsets = [0, 0];
    let mut text = String::new();
    let mut wrap = false;
    let mut next = 0usize;
    while next < limit + height {
        let top = next.min(limit);
        screen.set_scrollback(limit - top);
        for (row, line) in screen.rows(0, width.get()).enumerate().skip(next - top) {
            if next > 0 && !wrap {
                text.push('\n');
            }
            for (i, &(y, x)) in points.iter().enumerate() {
                if y == next {
                    let mut bytes = 0;
                    for col in 0..x {
                        if let Some(cell) = screen.cell(row as u16, col)
                            && !cell.is_wide_continuation()
                        {
                            bytes += if cell.has_contents() { cell.contents().len() } else { 1 };
                        }
                    }
                    offsets[i] = text.len() + bytes.min(line.len());
                }
            }
            text.push_str(&line);
            wrap = screen.row_wrapped(row as u16);
            next += 1;
        }
    }
    screen.set_scrollback(saved);
    (text, offsets[0], offsets[1])
}

/// Locate individual occurrences without keeping a second copy of the buffer.
pub fn occurrence(text: &str, query: &str, current: i32, backwards: bool) -> Option<(usize, usize, usize)> {
    if query.is_empty() { return None; }
    let total = text.matches(query).count();
    if total == 0 { return None; }
    let index = if backwards {
        if current <= 0 { total - 1 } else { (current as usize - 1) % total }
    } else {
        (current.saturating_add(1).max(0) as usize) % total
    };
    Some((text.match_indices(query).nth(index)?.0, index, total))
}

/// Translate a Rust UTF-8 byte offset to the UTF-16 code-unit offset used by
/// browser text controls. Invalid byte boundaries map to the start of the text.
#[cfg(any(target_arch = "wasm32", test))]
pub fn utf16_offset(text: &str, byte_offset: usize) -> usize {
    text.get(..byte_offset)
        .map_or(0, |prefix| prefix.encode_utf16().count())
}

#[cfg(test)]
mod tests {
    use super::navigate;
    use std::num::NonZeroU16;

    fn parser_with_rows(contents: &str) -> vt100::Parser {
        let mut parser = vt100::Parser::new(
            NonZeroU16::new(3).unwrap(),
            NonZeroU16::new(20).unwrap(),
            100,
        );
        parser.process(contents.as_bytes());
        parser
    }

    #[test]
    fn finds_scrollback_rows_and_wraps_in_both_directions() {
        let mut parser =
            parser_with_rows("needle oldest\r\nmiddle\r\nneedle newest\r\nlive prompt");
        let screen = parser.screen_mut();

        let first = navigate(screen, "NEEDLE", None, false).unwrap();
        assert_eq!(first.index, 1);
        assert_eq!(first.total, 2);
        assert_eq!(screen.scrollback(), first.scrollback_offset);
        assert!(screen
            .rows(0, screen.size().1.get())
            .nth(first.visible_row)
            .is_some_and(|row| row.contains("needle oldest")));
        let second = navigate(screen, "needle", Some(first.absolute_row), false).unwrap();
        assert_eq!(second.index, 2);
        assert_eq!(second.total, 2);
        assert!(screen
            .rows(0, screen.size().1.get())
            .nth(second.visible_row)
            .is_some_and(|row| row.contains("needle newest")));
        let wrapped = navigate(screen, "needle", Some(second.absolute_row), false).unwrap();
        assert_eq!(wrapped.absolute_row, first.absolute_row);
        let backwards = navigate(screen, "needle", Some(first.absolute_row), true).unwrap();
        assert_eq!(backwards.absolute_row, second.absolute_row);
    }

    #[test]
    fn leaves_the_view_unchanged_when_no_row_matches() {
        let mut parser = parser_with_rows("one\r\ntwo\r\nthree\r\nfour");
        parser.screen_mut().set_scrollback(1);
        let screen = parser.screen_mut();
        let original = screen.scrollback();

        assert!(navigate(screen, "missing", None, false).is_none());
        assert_eq!(screen.scrollback(), original);
    }

    #[test]
    fn snapshot_rejoins_soft_wraps_and_keeps_unicode_offsets() {
        let mut p = vt100::Parser::new(NonZeroU16::new(2).unwrap(), NonZeroU16::new(5).unwrap(), 100);
        p.process("ab界cdef\r\none\r\ntwo\r\nthree".as_bytes());
        let screen = p.screen_mut();
        screen.set_scrollback(screen.scrollback_len());
        let before = screen.scrollback();
        let (s, a, b) = super::snapshot(screen, (0, 2), (1, 2));
        assert_eq!(s, "ab界cdef\none\ntwo\nthree");
        assert_eq!(&s[a..b], "界cde");
        assert_eq!(screen.scrollback(), before);
        assert_eq!(super::occurrence("界aa", "a", -1, true), Some((4, 1, 2)));
        assert_eq!(super::occurrence("界aa", "a", 1, false), Some((3, 0, 2)));
        assert_eq!(super::occurrence("界aa", "", 0, true), None);
    }

    #[test]
    fn translates_utf8_selection_offsets_to_browser_utf16_offsets() {
        let text = "ab界🦀z";
        let byte_offset = "ab界🦀".len();
        assert_eq!(super::utf16_offset(text, byte_offset), 5);
        assert_eq!(super::utf16_offset(text, 4), 0);
    }
}
