#!/usr/bin/env python3
"""Generate and validate the named QML action route inventory."""

# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: BSD-2-Clause

from __future__ import annotations

import argparse
import csv
from dataclasses import dataclass
import io
from pathlib import Path
import re
import sys


ROOT = Path(__file__).resolve().parents[1]
QML = ROOT / "src/declarative"
REPORT = ROOT / "docs/action-route-inventory.csv"
UNROUTED_ACTIONS = {
    "menuAction": "application menu shortcut entry point",
    "findActionAction": "Kirigami global action",
    "configureShortcutsAction": "Kirigami global action",
}
STANDARD_ACTION_IDS = {
    "edit_find_next": "FindNext",
    "edit_find_prev": "FindPrev",
    "view_zoom_in": "ZoomIn",
    "view_zoom_out": "ZoomOut",
    "options_configure_notifications": "ConfigureNotifications",
}
EXTERNAL_STANDARD_ACTIONS = {"AboutApp", "KeyBindings", "Preferences"}
FIELDS = (
    "action",
    "source",
    "collection",
    "definition",
    "default_shortcut",
    "alternate_shortcut",
    "menu_routes",
    "palette",
    "help",
    "route_note",
)


@dataclass(frozen=True)
class Action:
    name: str
    source: str
    line: int
    ref: str
    collection: str
    action_key: str
    standard_action: str


def matching_brace(text: str, opening: int) -> int:
    """Return the closing brace for opening, ignoring braces in strings/comments."""
    depth = 0
    quote = ""
    escaped = False
    line_comment = False
    block_comment = False
    index = opening
    while index < len(text):
        char = text[index]
        following = text[index + 1] if index + 1 < len(text) else ""
        if line_comment:
            if char == "\n":
                line_comment = False
        elif block_comment:
            if char == "*" and following == "/":
                block_comment = False
                index += 1
        elif quote:
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == quote:
                quote = ""
        elif char == "/" and following == "/":
            line_comment = True
            index += 1
        elif char == "/" and following == "*":
            block_comment = True
            index += 1
        elif char in "\"'`":
            quote = char
        elif char == "{":
            depth += 1
        elif char == "}":
            depth -= 1
            if depth == 0:
                return index
        index += 1
    raise ValueError(f"Unclosed QML object at byte {opening}")


def qml_objects(text: str, type_name: str):
    pattern = re.compile(rf"\b{re.escape(type_name)}\s*\{{")
    for match in pattern.finditer(text):
        opening = text.find("{", match.start(), match.end())
        closing = matching_brace(text, opening)
        yield match.start(), closing + 1, text[match.start() : closing + 1]


def property_value(block: str, name: str) -> str:
    match = re.search(rf"\b{re.escape(name)}\s*:\s*([^;\n}}]+)", block)
    return match.group(1).strip() if match else ""


def read_actions() -> list[Action]:
    actions: list[Action] = []
    for path in (QML / "Main.qml", QML / "WindowActions.qml", QML / "PaneActions.qml"):
        text = path.read_text(encoding="utf-8")
        for start, _, block in qml_objects(text, "Kirigami.Action"):
            name_match = re.search(r'\bobjectName\s*:\s*"([A-Za-z0-9_]+Action)"', block)
            id_match = re.search(r"\bid\s*:\s*([A-Za-z_]\w*)", block)
            name = name_match.group(1) if name_match else id_match.group(1) if id_match else ""
            if not name or not name.endswith("Action"):
                continue
            if id_match:
                reference = id_match.group(1)
                if path.name == "WindowActions.qml":
                    reference = f"windowActions.{reference}"
            else:
                prefix = text[max(0, start - 160) : start]
                property_match = re.search(
                    r"(?:readonly\s+)?property\s+Kirigami\.Action\s+([A-Za-z_]\w*)\s*:\s*$", prefix
                )
                reference = f"paneActions.{property_match.group(1)}" if property_match else name
            collection_match = re.search(r'AC\.ActionCollection\.collection\s*:\s*"([^"]+)"', block)
            action_match = re.search(r'AC\.ActionCollection\.action\s*:\s*"([^"]+)"', block)
            standard_match = re.search(r"AC\.ActionCollection\.action\s*:\s*AC\.StandardActionData\.(\w+)", block)
            actions.append(
                Action(
                    name=name,
                    source=f"{path.relative_to(ROOT)}:{text.count(chr(10), 0, start) + 1}",
                    line=text.count(chr(10), 0, start) + 1,
                    ref=reference,
                    collection=collection_match.group(1) if collection_match else "",
                    action_key=action_match.group(1) if action_match else "",
                    standard_action=standard_match.group(1) if standard_match else "",
                )
            )

        for start, _, block in qml_objects(text, "Instantiator"):
            if re.search(r'\bid\s*:\s*numberedTabActions\b', block):
                delegate = next(qml_objects(block, "Kirigami.Action"), None)
                if delegate:
                    line = text.count("\n", 0, start) + 1
                    for number in range(1, 10):
                        actions.append(
                            Action(
                                name=f"switchToTab{number}Action",
                                source=f"{path.relative_to(ROOT)}:{line}",
                                line=line,
                                ref="numberedTabActions.actions",
                                collection="io.github.snapetech_org.kwing.tabs",
                                action_key=f"tab_{number}",
                                standard_action="",
                            )
                        )

        if path.name == "Main.qml":
            for start, _, block in qml_objects(text, "Instantiator"):
                if re.search(r'\bid\s*:\s*presetActions\b', block):
                    line = text.count("\n", 0, start) + 1
                    actions.append(
                        Action(
                            name="newTabWithPresetAction",
                            source=f"{path.relative_to(ROOT)}:{line}",
                            line=line,
                            ref="presetActions.actions",
                            collection="io.github.snapetech_org.kwing.presets.*",
                            action_key="new_tab_with_preset",
                            standard_action="",
                        )
                    )
    names = [action.name for action in actions]
    if len(names) != len(set(names)):
        duplicates = sorted(name for name in set(names) if names.count(name) > 1)
        raise ValueError(f"Duplicate named actions: {', '.join(duplicates)}")
    return sorted(actions, key=lambda action: action.name.casefold())


def read_definitions() -> tuple[dict[str, tuple[str, str]], dict[str, tuple[str, str]]]:
    text = (QML / "ActionDefinitions.qml").read_text(encoding="utf-8")
    definitions: dict[str, tuple[str, str]] = {}
    standard: dict[str, tuple[str, str]] = {}
    for _, _, block in qml_objects(text, "AC.ActionData"):
        name = property_value(block, "name").strip('"')
        if not name:
            continue
        shortcut = property_value(block, "defaultShortcut").strip('"')
        alternate = property_value(block, "defaultAlternateShortcut").strip('"')
        definitions[name] = (shortcut, alternate)
    for _, _, block in qml_objects(text, "AC.StandardActionData"):
        name = property_value(block, "standardAction").rsplit(".", 1)[-1]
        if not name:
            continue
        shortcut = property_value(block, "defaultShortcut").strip('"')
        alternate = property_value(block, "defaultAlternateShortcut").strip('"')
        standard[name] = (shortcut, alternate)
    return definitions, standard


def references(action: Action, text: str) -> bool:
    # QML optional chaining is used while lazily loaded action groups are absent.
    # Treat `object?.member` as the same route as `object.member`.
    reference = "(?:[?])?[.]".join(re.escape(part) for part in action.ref.split("."))
    return re.search(rf"(?<![A-Za-z0-9_]){reference}(?![A-Za-z0-9_])", text) is not None


def menu_routes(action: Action, text: str) -> list[str]:
    routes: set[str] = set()
    for type_name in ("Controls.MenuItem", "Platform.MenuItem", "NativeMenuItem"):
        for start, _, block in qml_objects(text, type_name):
            expression = property_value(block, "action")
            if expression and references(action, expression):
                line = text.count("\n", 0, start) + 1
                routes.add(f"Main.qml:{line}")
    for start, _, block in qml_objects(text, "NativeMenu"):
        list_match = re.search(r"\bactions\s*:\s*\[([^\]]*)\]", block, re.DOTALL)
        if list_match and references(action, list_match.group(1)):
            line = text.count("\n", 0, start) + 1
            routes.add(f"NativeMenu@Main.qml:{line}")
    if action.ref == "presetActions.actions":
        for type_name in ("Controls.Menu", "Platform.Menu"):
            for start, _, block in qml_objects(text, type_name):
                if re.search(r"\bmodel\s*:\s*presetActions\.actions\b", block):
                    line = text.count("\n", 0, start) + 1
                    routes.add(f"{type_name}@Main.qml:{line}")
        for start, _, block in qml_objects(text, "NativeMenu"):
            if re.search(r"\bmodel\s*:\s*presetActions\.actions\b", block):
                line = text.count("\n", 0, start) + 1
                routes.add(f"NativeMenu@Main.qml:{line}")
    return sorted(routes)


def function_text(text: str, function_name: str, next_name: str) -> str:
    start_match = re.search(rf"\bfunction\s+{re.escape(function_name)}\s*\(", text)
    end_match = re.search(rf"\bfunction\s+{re.escape(next_name)}\s*\(", text[start_match.end() :] if start_match else "")
    if not start_match or not end_match:
        raise ValueError(f"Could not isolate function {function_name}")
    start = start_match.start()
    end = start_match.end() + end_match.start()
    return text[start:end]


def report_rows() -> tuple[list[dict[str, str]], list[str]]:
    actions = read_actions()
    main_text = (QML / "Main.qml").read_text(encoding="utf-8")
    definitions, standard_definitions = read_definitions()
    palette_text = function_text(main_text, "showActionPicker", "showPanePicker")
    help_text = function_text(main_text, "showWorkflowHelp", "dismissGettingStarted")
    rows: list[dict[str, str]] = []
    errors: list[str] = []

    for action in actions:
        if action.standard_action in standard_definitions:
            shortcut, alternate = standard_definitions.get(action.standard_action, ("", ""))
            definition = f"standard:{action.standard_action}"
        elif action.standard_action in EXTERNAL_STANDARD_ACTIONS:
            shortcut, alternate, definition = "", "", f"external:{action.standard_action}"
        elif action.standard_action:
            shortcut, alternate, definition = "", "", "missing"
            errors.append(f"{action.name}: standard action {action.standard_action} has no definition entry")
        elif action.action_key and action.action_key in STANDARD_ACTION_IDS:
            standard_name = STANDARD_ACTION_IDS[action.action_key]
            shortcut, alternate = standard_definitions.get(standard_name, ("", ""))
            definition = f"standard:{standard_name}"
        elif action.action_key == "FindAction":
            shortcut, alternate, definition = "", "", "global:FindAction"
        elif action.action_key:
            shortcut, alternate = definitions.get(action.action_key, ("", ""))
            definition = action.action_key if action.action_key in definitions else "missing"
            if action.action_key not in definitions:
                errors.append(f"{action.name}: {action.collection}/{action.action_key} has no ActionDefinitions entry")
        else:
            shortcut, alternate, definition = "", "", "direct QML action"

        menu = menu_routes(action, main_text)
        in_palette = references(action, palette_text)
        in_help = references(action, help_text)
        route_note = UNROUTED_ACTIONS.get(action.name, "")
        if not menu and not in_palette and not route_note:
            errors.append(f"{action.name}: no menu or action-palette route; add an explicit route note if platform-owned")
        rows.append(
            {
                "action": action.name,
                "source": action.source,
                "collection": action.collection or "direct",
                "definition": definition,
                "default_shortcut": shortcut,
                "alternate_shortcut": alternate,
                "menu_routes": ";".join(menu),
                "palette": "yes" if in_palette else "no",
                "help": "yes" if in_help else "no",
                "route_note": route_note,
            }
        )
    return rows, errors


def render(rows: list[dict[str, str]]) -> str:
    output = io.StringIO(newline="")
    writer = csv.DictWriter(output, fieldnames=FIELDS, lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    return output.getvalue()


def check_guides() -> list[str]:
    """Resolve the relative paths and Markdown fragments shipped in QML."""
    errors = []
    for file in ("Main.qml", "GettingStartedDialog.qml", "WorkflowHelpDialog.qml"):
        source = (QML / file).read_text(encoding="utf-8")
        links = set(re.findall(r'"([\w./-]+\.md(?:#[\w-]+)?)"', source))
        if not links:
            errors.append(f"{file}: no local guide links found")
        for link in sorted(links):
            path, _, fragment = link.partition("#")
            guide = ROOT / "docs" / path
            if not guide.is_file():
                errors.append(f"{file}: missing guide {path}")
                continue
            contents = guide.read_text(encoding="utf-8")
            headings = re.findall(r"^#{1,6} +(.+)$", contents, re.MULTILINE)
            anchors = {re.sub(r"[^\w -]", "", h.lower()).replace(" ", "-") for h in headings}
            if fragment and fragment not in anchors and f'id="{fragment}"' not in contents:
                errors.append(f"{file}: missing section {link}")
    return errors


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--write", action="store_true", help=f"write {REPORT.relative_to(ROOT)}")
    mode.add_argument("--check", action="store_true", help=f"check {REPORT.relative_to(ROOT)} is current")
    args = parser.parse_args()
    try:
        rows, errors = report_rows()
        errors.extend(check_guides())
    except (OSError, ValueError) as error:
        print(f"action-route-audit: {error}", file=sys.stderr)
        return 2
    if errors:
        print("action-route-audit found route or definition gaps:", file=sys.stderr)
        for error in errors:
            print(f"- {error}", file=sys.stderr)
        return 1
    generated = render(rows)
    if args.write:
        REPORT.write_text(generated, encoding="utf-8")
        print(f"Wrote {REPORT.relative_to(ROOT)}: {len(rows)} named actions")
        return 0
    if not REPORT.exists() or REPORT.read_text(encoding="utf-8") != generated:
        print(f"{REPORT.relative_to(ROOT)} is stale; run scripts/action-route-audit.py --write", file=sys.stderr)
        return 1
    print(f"Action route inventory is current: {len(rows)} named actions")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
