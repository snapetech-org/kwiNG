// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

pub fn move_active<T>(tabs: &mut [T], active: &mut usize, direction: i32) -> bool {
    let next = match direction {
        -1 if *active > 0 => *active - 1,
        1 if active.saturating_add(1) < tabs.len() => *active + 1,
        _ => return false,
    };
    tabs.swap(*active, next);
    *active = next;
    true
}

#[cfg(test)]
mod tests {
    use super::move_active;

    #[test]
    fn moves_only_the_active_tab_by_one_position() {
        let mut tabs = ["one", "two", "three"];
        let mut active = 1;

        assert!(move_active(&mut tabs, &mut active, 1));
        assert_eq!(tabs, ["one", "three", "two"]);
        assert_eq!(active, 2);

        assert!(move_active(&mut tabs, &mut active, -1));
        assert_eq!(tabs, ["one", "two", "three"]);
        assert_eq!(active, 1);
    }

    #[test]
    fn rejects_moves_past_the_workspace_edges_or_invalid_directions() {
        let mut tabs = ["one", "two"];
        let mut active = 0;

        assert!(!move_active(&mut tabs, &mut active, -1));
        assert!(!move_active(&mut tabs, &mut active, 0));
        assert!(!move_active(&mut tabs, &mut active, 2));
        assert_eq!(tabs, ["one", "two"]);
        assert_eq!(active, 0);

        active = 1;
        assert!(!move_active(&mut tabs, &mut active, 1));
        assert_eq!(active, 1);
    }
}
