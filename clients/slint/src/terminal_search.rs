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
}
