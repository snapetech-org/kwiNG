// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

//! Bounded UAPI.15 observations. These strings never authorize input or
//! select accounts, directories, executables or processes.
use std::cell::Cell;

thread_local! {
    static NEXT_REVISION: Cell<u64> = const { Cell::new(0) };
}

fn next_revision() -> u64 {
    NEXT_REVISION.with(|n| {
        n.set(n.get().wrapping_add(1));
        n.get()
    })
}

struct Frame {
    id: String,
    label: String,
    boundary: bool,
    command: bool,
}

#[derive(Default, PartialEq, Eq, Copy, Clone)]
enum State {
    #[default]
    Ground,
    Escape,
    Osc,
    End,
    Ignore,
    IgnoreEnd,
}

#[derive(Default)]
pub struct Context {
    stack: Vec<Frame>,
    state: State,
    token: Vec<u8>,
    discard: bool,
    request: String,
    helper: String,
    pub revision: u64,
}

fn safe(value: &str) -> &str {
    if value.len() <= 64
        && value
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b"._-@".contains(&b))
    {
        value
    } else {
        ""
    }
}

impl Context {
    pub fn new() -> Self {
        Self {
            revision: next_revision(),
            ..Self::default()
        }
    }

    #[cfg(not(target_arch = "wasm32"))]
    pub fn observe_helper(&mut self, helper: &str) {
        if self.helper != helper {
            self.helper = helper.to_owned();
            self.revision = next_revision();
        }
    }

    #[cfg(all(
        unix,
        not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
    ))]
    pub fn request(&mut self, label: String) {
        self.request = label;
        self.revision = next_revision();
    }

    pub fn requested(&self) -> bool {
        !self.request.is_empty()
    }
    pub fn boundary(&self) -> bool {
        self.requested() || !self.helper.is_empty() || self.stack.iter().any(|f| f.boundary)
    }
    pub fn label(&self) -> String {
        let mut labels = Vec::new();
        if self.requested() {
            labels.push(self.request.clone());
        } else if !self.helper.is_empty() {
            labels.push(format!("{} active", self.helper));
        }
        let trail = self
            .stack
            .iter()
            .filter_map(|f| (!f.label.is_empty()).then_some(f.label.as_str()))
            .collect::<Vec<_>>();
        if !trail.is_empty() {
            labels.push(format!("Reported {}", trail.join(" / ")));
        }
        labels.join(" · ")
    }

    pub fn feed(&mut self, bytes: &[u8]) {
        use State::*;
        if self.state == Ground && !bytes.contains(&0x1b) {
            return;
        }
        for &ch in bytes {
            self.state = match (self.state, ch) {
                (_, 0x18 | 0x1a) => Ground,
                (Ground | Escape, 0x1b) => Escape,
                (Ground, _) => Ground,
                (Escape, b']') => {
                    self.discard = false;
                    self.token.clear();
                    Osc
                }
                (Escape, b'P' | b'_' | b'^' | b'X') => Ignore,
                (Escape, _) => Ground,
                (Ignore | IgnoreEnd, 0x1b) => IgnoreEnd,
                (IgnoreEnd, b'\\') => Ground,
                (Ignore | IgnoreEnd, _) => Ignore,
                (Osc, 7) | (End, b'\\') => {
                    if !self.discard {
                        self.consume();
                    }
                    self.token.clear();
                    Ground
                }
                (Osc, 0x1b) => End,
                (End, _) => {
                    self.discard = true;
                    if ch == 0x1b { End } else { Osc }
                }
                (Osc, _) => {
                    if self.token.len() >= 32765
                        || (self.token.len() < 5 && b"3008;"[self.token.len()] != ch)
                    {
                        self.discard = true;
                    }
                    if !self.discard {
                        self.token.push(ch);
                    }
                    Osc
                }
            }
        }
    }

    fn consume(&mut self) {
        let Ok(token) = std::str::from_utf8(&self.token) else {
            return;
        };
        let mut fields = token.split(';');
        if fields.next() != Some("3008") {
            return;
        }
        let Some((op @ ("start" | "end"), id)) = fields.next().and_then(|p| p.split_once('='))
        else {
            return;
        };
        if id.is_empty() || id.len() > 64 || !id.bytes().all(|c| (32..=126).contains(&c)) {
            return;
        }
        let mut kind = "";
        let mut target = "";
        let mut user = "";
        let mut host = "";
        let mut vm = "";
        let mut container = "";
        for (key, value) in fields.filter_map(|s| s.split_once('=')) {
            match key {
                "type" => kind = value,
                "targetuser" => target = safe(value),
                "user" => user = safe(value),
                "targethost" => host = safe(value),
                "vm" => vm = safe(value),
                "container" => container = safe(value),
                _ => {}
            }
        }
        let index = self
            .stack
            .iter()
            .position(|f| f.id == id)
            .unwrap_or(self.stack.len());
        if index == self.stack.len() && (op == "end" || index >= 32) {
            return;
        }
        if (op == "start" && kind != "command") || self.stack[index..].iter().any(|f| !f.command) {
            self.revision = next_revision();
        }
        self.stack.truncate(index);
        if op == "end" {
            return;
        }
        let (boundary, label) = match kind {
            "elevate" => (
                true,
                if target.is_empty() || target == "root" {
                    "ROOT".into()
                } else {
                    format!("ROOT {target}")
                },
            ),
            "chpriv" => (true, format!("USER {target}")),
            "session" if target == "root" => (true, "ROOT".into()),
            "session" | "shell" if user == "root" => (true, "ROOT".into()),
            "remote" => (false, format!("SSH {host}")),
            "container" => (false, format!("container {container}")),
            "vm" => (false, format!("VM {vm}")),
            _ => (false, String::new()),
        };
        let (boundary, label) = if matches!(kind, "remote" | "container" | "vm") && target == "root"
        {
            (true, format!("{label} / ROOT"))
        } else {
            (boundary, label)
        };
        self.stack.push(Frame {
            id: id.to_owned(),
            label,
            boundary,
            command: kind == "command",
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn nested_and_fragmented_context_returns_to_parent() {
        let mut ctx = Context::new();
        for b in b"\x1b]3008;start=a;type=remote;targethost=build\x07\x1b]3008;start=b;type=elevate\x1b\\\x1b]3008;start=c;targetuser=svc;type=chpriv\x07" {
            ctx.feed(&[*b]);
        }
        assert_eq!(ctx.label(), "Reported SSH build / ROOT / USER svc");
        let rev = ctx.revision;
        ctx.feed(b"\x1bc\x1b]3008;end=nope\x07");
        assert!(ctx.boundary());
        assert_eq!(rev, ctx.revision);
        ctx.feed(b"\x1b]3008;end=c\x07");
        assert_eq!(ctx.label(), "Reported SSH build / ROOT");
        ctx.feed(b"\x1b]3008;start=a;type=remote;targethost=other\x07");
        assert!(!ctx.boundary());
        assert_eq!(ctx.label(), "Reported SSH other");
        assert_ne!(ctx.revision, rev);
    }
    #[test]
    fn remote_target_root_is_reported_and_unwinds() {
        let mut ctx = Context::new();
        ctx.feed(b"\x1b]3008;start=x;type=remote;targetuser=root;targethost=lab\x07");
        assert!(ctx.boundary());
        assert_eq!(ctx.label(), "Reported SSH lab / ROOT");
        ctx.feed(b"\x1b]3008;end=x\x07");
        assert!(!ctx.boundary());
    }
    #[test]
    fn ignores_control_strings_and_caps_memory() {
        let mut ctx = Context::new();
        ctx.feed(b"\x1bP\x1b]3008;start=x;type=elevate\x07\x1b\\");
        ctx.feed(b"\x1b]3008;start=x;type=elevate\x18");
        ctx.feed(b"\x1b]3008;start=x;type=elevate;ignore=");
        ctx.feed(&[b'x'; 65536]);
        ctx.feed(b"\x07");
        assert!(!ctx.boundary());
        ctx.feed(b"\x1b]3008;start=root;type=elevate\x07");
        for i in 0..64 {
            ctx.feed(format!("\x1b]3008;start={i};type=app\x07").as_bytes());
        }
        assert_eq!(ctx.stack.len(), 32);
        assert!(ctx.boundary());
        ctx.feed(b"\x1b]3008;end=root\x07");
        assert_eq!(ctx.stack.len(), 0);
    }
    #[test]
    fn replaces_session_even_with_same_pane_id() {
        let mut ctx = Context::new();
        let before = ctx.revision;
        ctx.feed(b"\x1b]3008;start=x;type=elevate\x07\x1b]3008;end=x\x07");
        assert_ne!(ctx.revision, before);
        assert_ne!(ctx.revision, Context::new().revision);
    }
}
