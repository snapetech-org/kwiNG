// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use serde::{Deserialize, Serialize};

const MIN_SPLIT_RATIO: f32 = 0.15;
const MAX_SPLIT_RATIO: f32 = 0.85;

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub enum Orientation {
    Horizontal,
    Vertical,
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub enum PaneTemplate {
    Pane,
    Split {
        orientation: Orientation,
        ratio: f32,
        first: Box<PaneTemplate>,
        second: Box<PaneTemplate>,
    },
}

impl PaneTemplate {
    pub fn pane_count(&self) -> usize {
        match self {
            Self::Pane => 1,
            Self::Split { first, second, .. } => first.pane_count() + second.pane_count(),
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Direction {
    Left,
    Right,
    Up,
    Down,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Rect {
    pub x: f32,
    pub y: f32,
    pub width: f32,
    pub height: f32,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Divider {
    pub id: usize,
    pub orientation: Orientation,
    pub rect: Rect,
    pub extent: f32,
}

impl Rect {
    fn center(self) -> (f32, f32) {
        (self.x + self.width / 2.0, self.y + self.height / 2.0)
    }
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
enum Node {
    Pane(i32),
    Split {
        orientation: Orientation,
        ratio: f32,
        first: Box<Node>,
        second: Box<Node>,
    },
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct PaneLayout {
    root: Node,
    active_id: i32,
}

impl PaneLayout {
    pub fn new(id: i32) -> Self {
        Self {
            root: Node::Pane(id),
            active_id: id,
        }
    }

    pub fn active_id(&self) -> i32 {
        self.active_id
    }

    pub fn pane_ids(&self) -> Vec<i32> {
        let mut panes = Vec::new();
        self.root.collect(&mut panes);
        panes
    }

    pub fn template(&self) -> PaneTemplate {
        self.root.template()
    }

    pub fn active_index(&self) -> usize {
        self.pane_ids()
            .iter()
            .position(|id| *id == self.active_id)
            .unwrap_or(0)
    }

    pub fn from_template(
        template: &PaneTemplate,
        pane_ids: &[i32],
        active_index: usize,
    ) -> Option<Self> {
        if !(1..=4).contains(&pane_ids.len())
            || template.pane_count() != pane_ids.len()
            || active_index >= pane_ids.len()
            || pane_ids.iter().any(|id| *id <= 0)
        {
            return None;
        }
        let mut unique = pane_ids.to_vec();
        unique.sort_unstable();
        unique.dedup();
        if unique.len() != pane_ids.len() {
            return None;
        }
        let mut ids = pane_ids.iter().copied();
        let root = Node::from_template(template, &mut ids)?;
        let active_id = pane_ids[active_index];
        Some(Self { root, active_id })
    }

    pub fn contains(&self, id: i32) -> bool {
        self.pane_ids().contains(&id)
    }

    pub fn focus(&mut self, id: i32) -> bool {
        if !self.contains(id) {
            return false;
        }
        self.active_id = id;
        true
    }

    pub fn show_single(&mut self, id: i32) {
        self.root = Node::Pane(id);
        self.active_id = id;
    }

    pub fn split_active(&mut self, id: i32, orientation: Orientation) -> bool {
        self.split(self.active_id, id, orientation, 0.5)
    }

    pub fn split(&mut self, target_id: i32, id: i32, orientation: Orientation, ratio: f32) -> bool {
        if id <= 0 || self.contains(id) || !ratio.is_finite() || !(0.0..1.0).contains(&ratio) {
            return false;
        }
        if !self.root.split(target_id, id, orientation, ratio) {
            return false;
        }
        self.active_id = id;
        true
    }

    pub fn close(&mut self, id: i32) -> bool {
        let placements = self.placements();
        if placements.len() < 2 || !self.root.contains(id) {
            return false;
        }
        let next_active = if self.active_id == id {
            let Some((_, removed)) = placements.iter().find(|(pane, _)| *pane == id) else {
                return false;
            };
            let (x, y) = removed.center();
            placements
                .iter()
                .filter(|(pane, _)| *pane != id)
                .min_by(|(_, left), (_, right)| {
                    let (lx, ly) = left.center();
                    let (rx, ry) = right.center();
                    let left_distance = (lx - x).powi(2) + (ly - y).powi(2);
                    let right_distance = (rx - x).powi(2) + (ry - y).powi(2);
                    left_distance.total_cmp(&right_distance)
                })
                .map(|(pane, _)| *pane)
        } else {
            Some(self.active_id)
        };
        if !self.root.remove(id) {
            return false;
        }
        self.active_id = next_active.unwrap_or_else(|| self.pane_ids()[0]);
        true
    }

    pub fn focus_direction(&mut self, direction: Direction) -> bool {
        let placements = self.placements();
        let Some(active) = placements.iter().find(|(id, _)| *id == self.active_id) else {
            return false;
        };
        let (ax, ay) = active.1.center();
        let next = placements
            .iter()
            .filter(|(id, _)| *id != self.active_id)
            .filter_map(|(id, rect)| {
                let (x, y) = rect.center();
                let (primary, secondary) = match direction {
                    Direction::Left if x < ax => (ax - x, (y - ay).abs()),
                    Direction::Right if x > ax => (x - ax, (y - ay).abs()),
                    Direction::Up if y < ay => (ay - y, (x - ax).abs()),
                    Direction::Down if y > ay => (y - ay, (x - ax).abs()),
                    _ => return None,
                };
                Some((*id, primary + secondary * 2.0))
            })
            .min_by(|left, right| left.1.total_cmp(&right.1));
        let Some((id, _)) = next else {
            return false;
        };
        self.active_id = id;
        true
    }

    pub fn adjust_active_split(&mut self, direction: Direction, amount: f32) -> bool {
        if !amount.is_finite() || amount == 0.0 {
            return false;
        }
        self.root.adjust_split(self.active_id, direction, amount)
    }

    pub fn adjust_divider(&mut self, id: usize, amount: f32) -> bool {
        if !amount.is_finite() || amount == 0.0 {
            return false;
        }
        self.root.adjust_divider(id, &mut 0, amount)
    }

    pub fn equalize(&mut self) -> bool {
        self.root.equalize()
    }

    pub fn dividers(&self) -> Vec<Divider> {
        let mut dividers = Vec::new();
        self.root.dividers(
            Rect {
                x: 0.0,
                y: 0.0,
                width: 1.0,
                height: 1.0,
            },
            &mut dividers,
        );
        dividers
    }

    pub fn placements(&self) -> Vec<(i32, Rect)> {
        let mut placements = Vec::new();
        self.root.place(
            Rect {
                x: 0.0,
                y: 0.0,
                width: 1.0,
                height: 1.0,
            },
            &mut placements,
        );
        placements
    }
}

impl Node {
    fn weight(&self, orientation: Orientation) -> usize {
        match self {
            Self::Pane(_) => 1,
            Self::Split {
                orientation: current,
                first,
                second,
                ..
            } if *current == orientation => first.weight(orientation) + second.weight(orientation),
            Self::Split { .. } => 1,
        }
    }

    fn equalize(&mut self) -> bool {
        match self {
            Self::Pane(_) => false,
            Self::Split {
                orientation,
                ratio,
                first,
                second,
            } => {
                let first_weight = first.weight(*orientation);
                let second_weight = second.weight(*orientation);
                let balanced_ratio = first_weight as f32 / (first_weight + second_weight) as f32;
                let mut changed = (*ratio - balanced_ratio).abs() > f32::EPSILON;
                *ratio = balanced_ratio;
                changed |= first.equalize();
                changed |= second.equalize();
                changed
            }
        }
    }

    fn template(&self) -> PaneTemplate {
        match self {
            Self::Pane(_) => PaneTemplate::Pane,
            Self::Split {
                orientation,
                ratio,
                first,
                second,
            } => PaneTemplate::Split {
                orientation: *orientation,
                ratio: *ratio,
                first: Box::new(first.template()),
                second: Box::new(second.template()),
            },
        }
    }

    fn from_template(template: &PaneTemplate, ids: &mut impl Iterator<Item = i32>) -> Option<Self> {
        match template {
            PaneTemplate::Pane => Some(Self::Pane(ids.next()?)),
            PaneTemplate::Split {
                orientation,
                ratio,
                first,
                second,
            } if ratio.is_finite() && (MIN_SPLIT_RATIO..=MAX_SPLIT_RATIO).contains(ratio) => {
                Some(Self::Split {
                    orientation: *orientation,
                    ratio: *ratio,
                    first: Box::new(Self::from_template(first, ids)?),
                    second: Box::new(Self::from_template(second, ids)?),
                })
            }
            PaneTemplate::Split { .. } => None,
        }
    }

    fn dividers(&self, rect: Rect, result: &mut Vec<Divider>) {
        let Self::Split {
            orientation,
            ratio,
            first,
            second,
        } = self
        else {
            return;
        };
        match orientation {
            Orientation::Horizontal => {
                let first_width = rect.width * ratio;
                let id = result.len();
                result.push(Divider {
                    id,
                    orientation: *orientation,
                    rect: Rect {
                        x: rect.x + first_width,
                        y: rect.y,
                        width: 0.0,
                        height: rect.height,
                    },
                    extent: rect.width,
                });
                first.dividers(
                    Rect {
                        width: first_width,
                        ..rect
                    },
                    result,
                );
                second.dividers(
                    Rect {
                        x: rect.x + first_width,
                        width: rect.width - first_width,
                        ..rect
                    },
                    result,
                );
            }
            Orientation::Vertical => {
                let first_height = rect.height * ratio;
                let id = result.len();
                result.push(Divider {
                    id,
                    orientation: *orientation,
                    rect: Rect {
                        x: rect.x,
                        y: rect.y + first_height,
                        width: rect.width,
                        height: 0.0,
                    },
                    extent: rect.height,
                });
                first.dividers(
                    Rect {
                        height: first_height,
                        ..rect
                    },
                    result,
                );
                second.dividers(
                    Rect {
                        y: rect.y + first_height,
                        height: rect.height - first_height,
                        ..rect
                    },
                    result,
                );
            }
        }
    }

    fn adjust_divider(&mut self, wanted: usize, current: &mut usize, amount: f32) -> bool {
        let Self::Split {
            ratio,
            first,
            second,
            ..
        } = self
        else {
            return false;
        };
        if *current == wanted {
            *ratio = (*ratio + amount).clamp(MIN_SPLIT_RATIO, MAX_SPLIT_RATIO);
            return true;
        }
        *current += 1;
        first.adjust_divider(wanted, current, amount)
            || second.adjust_divider(wanted, current, amount)
    }

    fn collect(&self, panes: &mut Vec<i32>) {
        match self {
            Self::Pane(id) => panes.push(*id),
            Self::Split { first, second, .. } => {
                first.collect(panes);
                second.collect(panes);
            }
        }
    }

    fn split(&mut self, target_id: i32, id: i32, orientation: Orientation, ratio: f32) -> bool {
        match self {
            Self::Pane(current) if *current == target_id => {
                *self = Self::Split {
                    orientation,
                    ratio: ratio.clamp(MIN_SPLIT_RATIO, MAX_SPLIT_RATIO),
                    first: Box::new(Self::Pane(target_id)),
                    second: Box::new(Self::Pane(id)),
                };
                true
            }
            Self::Pane(_) => false,
            Self::Split { first, second, .. } => {
                first.split(target_id, id, orientation, ratio)
                    || second.split(target_id, id, orientation, ratio)
            }
        }
    }

    fn remove(&mut self, id: i32) -> bool {
        let Self::Split { first, second, .. } = self else {
            return false;
        };
        if matches!(first.as_ref(), Self::Pane(pane) if *pane == id) {
            *self = (**second).clone();
            return true;
        }
        if matches!(second.as_ref(), Self::Pane(pane) if *pane == id) {
            *self = (**first).clone();
            return true;
        }
        first.remove(id) || second.remove(id)
    }

    fn place(&self, rect: Rect, result: &mut Vec<(i32, Rect)>) {
        match self {
            Self::Pane(id) => result.push((*id, rect)),
            Self::Split {
                orientation,
                ratio,
                first,
                second,
            } => match orientation {
                Orientation::Horizontal => {
                    let first_width = rect.width * ratio;
                    first.place(
                        Rect {
                            width: first_width,
                            ..rect
                        },
                        result,
                    );
                    second.place(
                        Rect {
                            x: rect.x + first_width,
                            width: rect.width - first_width,
                            ..rect
                        },
                        result,
                    );
                }
                Orientation::Vertical => {
                    let first_height = rect.height * ratio;
                    first.place(
                        Rect {
                            height: first_height,
                            ..rect
                        },
                        result,
                    );
                    second.place(
                        Rect {
                            y: rect.y + first_height,
                            height: rect.height - first_height,
                            ..rect
                        },
                        result,
                    );
                }
            },
        }
    }

    fn adjust_split(&mut self, active: i32, direction: Direction, amount: f32) -> bool {
        let Self::Split {
            orientation,
            ratio,
            first,
            second,
        } = self
        else {
            return false;
        };
        let wants_horizontal = matches!(direction, Direction::Left | Direction::Right);
        let matches_axis = matches!(orientation, Orientation::Horizontal) == wants_horizontal;
        let active_first = first.contains(active);
        let active_second = second.contains(active);
        if active_first && first.adjust_split(active, direction, amount) {
            return true;
        }
        if active_second && second.adjust_split(active, direction, amount) {
            return true;
        }
        if matches_axis && (active_first || active_second) {
            let signed = if active_first { amount } else { -amount };
            *ratio = (*ratio + signed).clamp(MIN_SPLIT_RATIO, MAX_SPLIT_RATIO);
            return true;
        }
        first.adjust_split(active, direction, amount)
            || second.adjust_split(active, direction, amount)
    }

    fn contains(&self, id: i32) -> bool {
        match self {
            Self::Pane(pane) => *pane == id,
            Self::Split { first, second, .. } => first.contains(id) || second.contains(id),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn split_places_panes_and_directional_focus_switches() {
        let mut layout = PaneLayout::new(1);
        assert!(layout.split_active(2, Orientation::Horizontal));
        assert_eq!(
            layout.placements(),
            vec![
                (
                    1,
                    Rect {
                        x: 0.0,
                        y: 0.0,
                        width: 0.5,
                        height: 1.0,
                    }
                ),
                (
                    2,
                    Rect {
                        x: 0.5,
                        y: 0.0,
                        width: 0.5,
                        height: 1.0,
                    }
                )
            ]
        );
        assert!(layout.focus_direction(Direction::Left));
        assert_eq!(layout.active_id(), 1);
        assert!(!layout.focus_direction(Direction::Left));
        assert!(layout.focus_direction(Direction::Right));
        assert_eq!(layout.active_id(), 2);

        let mut vertical = PaneLayout::new(4);
        assert!(vertical.split_active(5, Orientation::Vertical));
        assert!(vertical.focus_direction(Direction::Up));
        assert_eq!(vertical.active_id(), 4);
    }

    #[test]
    fn nested_splits_resize_and_remove_without_losing_survivors() {
        let mut layout = PaneLayout::new(1);
        assert!(layout.split_active(2, Orientation::Horizontal));
        assert!(layout.split(1, 3, Orientation::Vertical, 0.4));
        assert_eq!(layout.pane_ids(), vec![1, 3, 2]);
        assert!(layout.adjust_active_split(Direction::Down, 0.1));
        assert!((layout.placements()[0].1.height - 0.3).abs() < f32::EPSILON);
        assert!(layout.close(3));
        assert_eq!(layout.pane_ids(), vec![1, 2]);
        assert_eq!(layout.active_id(), 1);
    }

    #[test]
    fn split_rejects_duplicate_or_invalid_ids_and_ratios() {
        let mut layout = PaneLayout::new(1);
        assert!(!layout.split(1, 1, Orientation::Horizontal, 0.5));
        assert!(!layout.split(1, 2, Orientation::Horizontal, f32::NAN));
        assert!(!layout.split(4, 2, Orientation::Horizontal, 0.5));
        assert_eq!(layout.pane_ids(), vec![1]);
    }

    #[test]
    fn equalize_balances_nested_split_weights_and_keeps_active_pane() {
        let mut layout = PaneLayout::new(1);
        assert!(layout.split_active(2, Orientation::Horizontal));
        assert!(layout.split(1, 3, Orientation::Horizontal, 0.35));
        assert!(layout.split(2, 4, Orientation::Vertical, 0.4));
        assert!(layout.adjust_divider(0, 0.1));
        assert!(layout.focus(3));
        assert_eq!(layout.active_id(), 3);

        assert!(layout.equalize());
        assert!(!layout.equalize());
        assert_eq!(layout.active_id(), 3);
        assert_eq!(layout.pane_ids(), vec![1, 3, 2, 4]);
        assert_eq!(
            layout.template(),
            PaneTemplate::Split {
                orientation: Orientation::Horizontal,
                ratio: 2.0 / 3.0,
                first: Box::new(PaneTemplate::Split {
                    orientation: Orientation::Horizontal,
                    ratio: 0.5,
                    first: Box::new(PaneTemplate::Pane),
                    second: Box::new(PaneTemplate::Pane),
                }),
                second: Box::new(PaneTemplate::Split {
                    orientation: Orientation::Vertical,
                    ratio: 0.5,
                    first: Box::new(PaneTemplate::Pane),
                    second: Box::new(PaneTemplate::Pane),
                }),
            }
        );
    }
}
