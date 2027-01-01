# Custom Quick Select matchers

kwiNG can run a configured matcher executable when Quick Select opens. The
matcher reads one JSON request from standard input and writes one JSON response
to standard output. kwiNG starts the configured program directly, without a
shell. Standard error is discarded.

Configure **Appearance → Quick Select → Custom matcher command** with a program
and optional arguments, for example:

```text
python3 /absolute/path/quick-select-matcher.py --kind issue
```

The command uses Qt's command-line quoting rules and does not expand `~` or
other shell syntax. A matcher receives the visible screen text. Soft-wrapped
terminal rows are joined; hard line breaks
are represented by `\n`. If the top visible row is a clipped continuation of
scrollback, that partial logical line is omitted. The input is:

```json
{"version":1,"text":"build failed: BUG-42 owner=alice\n"}
```

Return this schema, with `start` and `end` as zero-based, end-exclusive Unicode
scalar offsets into `text`:

```json
{"version":1,"matches":[
  {"start":14,"end":20,"captures":{"issue":"BUG-42"},"metadata":{"owner":"alice"}}
]}
```

The matched target text is derived from the selected range. Capture values are
strings and can be used by existing `{{group:name}}` URL and command actions.
`metadata` is an optional JSON object that is preserved for configured handler
actions. Match ranges must begin and end on visible terminal characters.

This Python example identifies issue keys and supplies a named capture and
structured metadata:

```python
import json
import re
import sys

request = json.load(sys.stdin)
text = request["text"]
matches = []
for match in re.finditer(r"(?P<issue>[A-Z][A-Z0-9]+-[0-9]+)", text):
    matches.append({
        "start": match.start(),
        "end": match.end(),
        "captures": {"issue": match.group("issue")},
        "metadata": {"kind": "issue-key"},
    })
json.dump({"version": 1, "matches": matches}, sys.stdout, separators=(",", ":"))
```

Python's `match.start()` and `match.end()` use the protocol's Unicode scalar
offsets directly.

## Bounds and freshness

- The configured command is limited to 32 KiB and 32 arguments.
- Input and output JSON are each limited to 512 KiB.
- The matcher has two seconds to finish and may return at most 64 matches.
- Each match can contain up to 16 named string captures, 4,096 characters per
  capture and 8 KiB of capture data.
- Metadata allows 32 top-level values, nested objects/arrays up to depth 8,
  arrays up to 64 values, and 8 KiB of serialized JSON.
- Malformed JSON, invalid offsets, empty ranges, oversized output and
  nonzero process exits reject all matcher results for that invocation.
- Matching runs outside the UI thread. If the terminal frame changes while the
  matcher runs, its results are discarded. A reviewed action also rechecks the
  exact frame revision before selecting or acting on a script-produced range.
- Custom matchers do not run in private or privileged panes.

Only configure programs you trust. A matcher receives all visible text in the
current pane each time Quick Select opens.
