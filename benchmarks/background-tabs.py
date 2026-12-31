#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Measure real Linux kwiNG tabs or panes with concurrent PTY writers.

Every trial starts an isolated D-Bus session and isolated application config.
Only the owned GUI process tree is sampled; the controlled PTY workers are
excluded. The last terminal stays idle while the preceding terminals write.
Each writing terminal mixes Unicode text with generated Kitty PNG frames and
waits for a cursor report after the stream. Tab trials include hidden views;
pane trials keep every view visible. This is a process/RSS and writer
benchmark, not a display completion fence.
"""
import argparse
import base64
import json
import os
import platform
import re
import select
import shutil
import statistics
import struct
import subprocess
import sys
import tempfile
import time
import termios
import tty
import zlib
from pathlib import Path


def atomic_json(path, value):
    temp = path.with_suffix(".tmp")
    temp.write_text(json.dumps(value))
    temp.replace(path)


def wait_for(predicate, deadline, message):
    while time.monotonic() < deadline:
        result = predicate()
        if result:
            return result
        time.sleep(0.025)
    raise TimeoutError(message)


def cursor_report(data):
    match = re.search(rb"\x1b\[\??[0-9;]+R", data)
    return match.group().decode("ascii") if match else None


def wait_for_cursor_report(timeout=8):
    """Wait until the terminal has parsed all preceding PTY bytes."""
    descriptor = sys.stdin.fileno()
    deadline = time.monotonic() + timeout
    received = bytearray()
    original_mode = termios.tcgetattr(descriptor)
    try:
        # PTYs start in canonical mode; a cursor report has no newline and
        # would otherwise stay buffered even after the terminal replied.
        tty.setraw(descriptor, termios.TCSANOW)
        while time.monotonic() < deadline:
            readable, _, _ = select.select([descriptor], [], [], max(0, deadline - time.monotonic()))
            if not readable:
                break
            chunk = os.read(descriptor, 4096)
            if not chunk:
                break
            received.extend(chunk)
            report = cursor_report(received)
            if report:
                return report
        raise TimeoutError("terminal did not answer the post-workload cursor report")
    finally:
        termios.tcsetattr(descriptor, termios.TCSANOW, original_mode)


def worker(root, number, lines, foreground, image_frames):
    marker = Path(root)
    if not sys.stdout.isatty():
        return 2
    atomic_json(marker / f"ready-{number}.json", {
        "pid": os.getpid(), "session": os.environ.get("KWI_SESSION_ID", "")
    })
    expiry = time.monotonic() + 180
    wait_for(lambda: (marker / "go").exists() or (marker / "stop").exists(), expiry, "no start gate")
    if (marker / "stop").exists():
        return 0
    image_packets = ([kitty_image_packet(image_number + 1) for image_number in range(image_frames)]
                     if not foreground else [])
    start = time.monotonic_ns()
    byte_count = 0
    text_bytes = 0
    image_bytes = 0
    image_count = 0
    report = ""
    if not foreground:
        line = "0123456789 background terminal 漢字 café 🚀\r\n".encode()
        out = sys.stdout.buffer

        def write_lines(count):
            nonlocal text_bytes
            block_lines = 128
            block = line * block_lines
            while count >= block_lines:
                out.write(block)
                text_bytes += len(block)
                count -= block_lines
            if count:
                tail = line * count
                out.write(tail)
                text_bytes += len(tail)

        for image_number, packet in enumerate(image_packets):
            segment, extra = divmod(lines, image_frames)
            write_lines(segment + (image_number < extra))
            out.write(packet)
            image_bytes += len(packet)
            image_count += 1
        remaining = lines - (text_bytes // len(line))
        write_lines(remaining)
        out.write(b"\x1b[6n")
        out.flush()
        report = wait_for_cursor_report()
        byte_count = text_bytes + image_bytes
    atomic_json(marker / f"end-{number}.json", {
        "writer_ns": time.monotonic_ns() - start, "bytes": byte_count,
        "text_bytes": text_bytes, "image_protocol_bytes": image_bytes,
        "image_frames": image_count, "cursor_report": report,
    })
    wait_for(lambda: (marker / "stop").exists(), expiry, "no stop gate")
    return 0


def png_chunk(kind, data):
    body = kind + data
    return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xffffffff)


def test_png(frame, width=128, height=96):
    """Create a deterministic, nontrivial RGBA PNG for inline image traffic."""
    rows = bytearray()
    for y in range(height):
        rows.append(0)  # PNG filter: None
        for x in range(width):
            rows.extend(((x * 73 + y * 151 + frame * 41) & 255,
                         (x * 199 ^ y * 47 ^ frame * 31) & 255,
                         (x * 13 + y * 211 + x * y + frame * 97) & 255,
                         255))
    return (b"\x89PNG\r\n\x1a\n"
            + png_chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
            + png_chunk(b"IDAT", zlib.compress(rows, 6))
            + png_chunk(b"IEND", b""))


def kitty_image_packet(image_id, payload=None, chunk_size=4096):
    """Return Kitty transmit-and-display packets containing one test PNG."""
    if payload is None:
        payload = test_png(image_id)
    encoded = base64.b64encode(payload)
    parts = [encoded[offset:offset + chunk_size] for offset in range(0, len(encoded), chunk_size)]
    packets = []
    for index, part in enumerate(parts):
        more = index + 1 < len(parts)
        control = (f"a=T,f=100,t=d,i={image_id},q=2,m={int(more)};" if index == 0
                   else f"m={int(more)};")
        packets.append(b"\x1b_G" + control.encode("ascii") + part + b"\x1b\\")
    return b"".join(packets) + b"\r\n"


def sample(processes, excluded_pids):
    import psutil
    started = time.monotonic_ns()
    rss = cpu = 0
    for process in processes:
        if process.pid in excluded_pids:
            continue
        try:
            with process.oneshot():
                rss += process.memory_info().rss
                times = process.cpu_times()
            cpu += times.user + times.system
        except psutil.NoSuchProcess:
            pass
    return {"rss_mib": rss / 1048576, "cpu_s": cpu,
            "sample_ms": (time.monotonic_ns() - started) / 1e6}


def worker_process_ids(worker):
    pids = {worker.pid}
    pids.update(child.pid for child in worker.children(recursive=True))
    return pids


def summarise(samples):
    if not samples:
        raise ValueError("no process samples")
    sample_times = [sample.get("sample_ms", 0) for sample in samples]
    return {
        "samples": len(samples),
        "rss_median_mib": statistics.median(x["rss_mib"] for x in samples),
        "rss_peak_mib": max(x["rss_mib"] for x in samples),
        "cpu_span_s": max(0, samples[-1]["cpu_s"] - samples[0]["cpu_s"]),
        "sample_ms_median": statistics.median(sample_times),
        "sample_ms_max": max(sample_times),
    }


def next_pane_split(panes):
    """Choose the largest estimated leaf and split along its longer axis."""
    if not panes:
        raise ValueError("at least one pane is required")
    index = max(range(len(panes)), key=lambda candidate: panes[candidate]["width"] * panes[candidate]["height"])
    pane = panes[index]
    if pane["width"] >= pane["height"]:
        return index, "right", pane["width"] / 2, pane["height"]
    return index, "below", pane["width"], pane["height"] / 2


def verify_layout_sessions(executable, env, expected_ids, layout):
    completed = subprocess.run([executable, "--list-sessions"], env=env, stdin=subprocess.DEVNULL,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=15, check=False)
    if completed.returncode:
        raise RuntimeError(f"session listing failed: {completed.stderr[-1000:]}")
    try:
        payload = json.loads(completed.stdout)
        rows = [row for row in payload["sessions"] if row.get("sessionId") in expected_ids]
    except (KeyError, TypeError, ValueError) as exc:
        raise RuntimeError(f"session listing was invalid: {completed.stdout[-1000:]}") from exc
    if payload.get("ok") is not True or {row.get("sessionId") for row in rows} != set(expected_ids):
        raise RuntimeError(f"expected {len(expected_ids)} listed sessions, found {len(rows)}")
    if len({row.get("windowIndex") for row in rows}) != 1:
        raise RuntimeError("workload sessions did not stay in one window")
    if layout == "panes":
        if len({row.get("tabIndex") for row in rows}) != 1:
            raise RuntimeError("pane workload sessions did not stay in one tab")
        if len({row.get("paneIndex") for row in rows}) != len(rows):
            raise RuntimeError("pane workload sessions did not receive unique pane indices")
    elif len({row.get("tabIndex") for row in rows}) != len(rows):
        raise RuntimeError("tab workload sessions did not receive unique tab indices")
    return rows


def validate_terminal_count(layout, count):
    if layout == "tabs":
        maximum = 100
    elif layout == "panes":
        maximum = 20
    else:
        raise ValueError(f"unknown terminal layout: {layout}")
    if not 2 <= count <= maximum:
        raise ValueError(f"{layout} count must be between 2 and {maximum}")


def observe(proc, processes, excluded_pids, seconds):
    end = time.monotonic() + seconds
    rows = []
    while time.monotonic() < end:
        if proc.poll() is not None:
            raise RuntimeError("terminal exited during measurement")
        rows.append(sample(processes.values(), excluded_pids))
        time.sleep(0.025)
    return summarise(rows)


def run_trial(args):
    import psutil
    with tempfile.TemporaryDirectory(prefix="kwing-background-tabs-") as directory:
        root = Path(directory)
        env = dict(os.environ)
        for var, dirname in (("XDG_CONFIG_HOME", "config"), ("XDG_DATA_HOME", "data"), ("XDG_CACHE_HOME", "cache")):
            folder = root / dirname
            folder.mkdir(mode=0o700)
            env[var] = str(folder)
        tracked_processes = {}
        excluded_worker_pids = set()
        sessions = set()
        launches = []
        panes = []
        proc = None
        deadline = time.monotonic() + args.timeout
        layout = "panes" if args.panes is not None else "tabs"
        count = args.panes if args.panes is not None else args.tabs
        idle_observation_seconds = 2.0 if layout == "panes" else 0.75
        try:
            def launch(number):
                nonlocal proc
                child = [sys.executable, str(Path(__file__).resolve()), "--worker", directory,
                         str(number), str(args.lines), "1" if number == count - 1 else "0",
                         str(args.image_frames)]
                command = [args.executable, "--hold"]
                split_index = None
                split_width = split_height = None
                if number:
                    if layout == "tabs":
                        command += ["--new-tab"]
                    else:
                        split_index, direction, split_width, split_height = next_pane_split(panes)
                        command += ["--split", direction, "--target", panes[split_index]["session"]]
                command += ["-e", *child]
                before = time.monotonic_ns()
                if not number:
                    proc = subprocess.Popen(command, env=env, stdin=subprocess.DEVNULL,
                                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                else:
                    subprocess.run(command, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                   stderr=subprocess.DEVNULL, timeout=15, check=True)
                path = root / f"ready-{number}.json"
                wait_for(path.exists, deadline, "PTY worker did not start")
                record = json.loads(path.read_text())
                members = {item.pid: item for item in psutil.Process(proc.pid).children(recursive=True)}
                if record["pid"] not in members or not record["session"] or record["session"] in sessions:
                    raise RuntimeError("could not attribute a unique session to the original GUI tree")
                tracked_processes[proc.pid] = psutil.Process(proc.pid)
                tracked_processes.update(members)
                excluded_worker_pids.update(worker_process_ids(members[record["pid"]]))
                sessions.add(record["session"])
                if layout == "panes":
                    if number == 0:
                        panes.append({"session": record["session"], "width": 1.6, "height": 1.0})
                    else:
                        panes[split_index]["width"] = split_width
                        panes[split_index]["height"] = split_height
                        panes.append({"session": record["session"], "width": split_width, "height": split_height})
                launches.append((time.monotonic_ns() - before) / 1e6)

            launch(0)
            one_idle = observe(proc, tracked_processes, excluded_worker_pids, idle_observation_seconds)
            for number in range(1, count):
                launch(number)
            layout_rows = verify_layout_sessions(args.executable, env, sessions, layout)
            all_idle = observe(proc, tracked_processes, excluded_worker_pids, idle_observation_seconds)
            (root / "go").touch()
            writing = []
            while not all((root / f"end-{n}.json").exists() for n in range(count)):
                if time.monotonic() >= deadline or proc.poll() is not None:
                    raise TimeoutError("background terminal writers did not complete")
                writing.append(sample(tracked_processes.values(), excluded_worker_pids))
                time.sleep(0.025)
            writing.append(sample(tracked_processes.values(), excluded_worker_pids))
            # Let terminal processing/compression settle without claiming a render fence.
            time.sleep(1.5)
            settled = observe(proc, tracked_processes, excluded_worker_pids, idle_observation_seconds)
            records = [json.loads((root / f"end-{n}.json").read_text()) for n in range(count)]
            result = {"layout": layout, "terminal_count": count, "background_writers": count-1,
                      "lines_per_writer": args.lines, "one_idle": one_idle, "all_idle": all_idle,
                      "writing": summarise(writing), "settled": settled, "writers": records,
                      "image_protocol_bytes": sum(row["image_protocol_bytes"] for row in records),
                      "image_frames": sum(row["image_frames"] for row in records),
                      "cursor_reports": [row["cursor_report"] for row in records if row["cursor_report"]],
                      "layout_sessions": layout_rows}
            if layout == "tabs":
                result.update({"tabs": count, "first_tab_ready_ms": launches[0],
                               "additional_tab_ready_ms": launches[1:]})
            else:
                result.update({"panes": count, "first_pane_ready_ms": launches[0],
                               "additional_pane_ready_ms": launches[1:]})
            return result
        finally:
            (root / "stop").touch()
            if proc is not None and proc.poll() is None:
                # Stop exactly the instance we started in the isolated bus.
                proc.terminate()
                try:
                    proc.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()


def main():
    if len(sys.argv) == 7 and sys.argv[1] == "--worker":
        return worker(sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), sys.argv[5] == "1", int(sys.argv[6]))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    layout_count = parser.add_mutually_exclusive_group()
    layout_count.add_argument("--tabs", type=int, default=10, help="terminal tabs (2-100; default 10)")
    layout_count.add_argument("--panes", type=int, help="visible terminal panes in one tab (2-20)")
    parser.add_argument("--lines", type=int, default=100000)
    parser.add_argument("--image-frames", type=int, default=8,
                        help="generated Kitty PNG frames per writing terminal (default: 8)")
    parser.add_argument("--timeout", type=int, default=100)
    parser.add_argument("--executable", default="kwing")
    parser.add_argument("--isolated", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args()
    count = args.panes if args.panes is not None else args.tabs
    layout = "panes" if args.panes is not None else "tabs"
    try:
        validate_terminal_count(layout, count)
    except ValueError as exc:
        parser.error(str(exc))
    if (not 1 <= args.lines <= 500000 or not 0 <= args.image_frames <= 64
            or not 15 <= args.timeout <= 600):
        parser.error("lines, image frames or timeout are outside their supported bounds")
    if not sys.platform.startswith("linux") or not shutil.which("dbus-run-session"):
        parser.error("Linux and dbus-run-session are required")
    if not args.isolated:
        # Separate bus even if invoked from a user's existing desktop session.
        return subprocess.run(["dbus-run-session", "--", sys.executable, str(Path(__file__).resolve()),
                               *sys.argv[1:], "--isolated"], check=False).returncode
    try:
        import psutil
    except ImportError:
        parser.error("psutil is required for process attribution")
    try:
        record = run_trial(args)
        result = {"status": "ok", "platform": platform.platform(), "record": record,
                  "caveat": "Headless or software display process sampling; a cursor report acknowledges that preceding Kitty PNG traffic was parsed, but no frame completion fence is measured."}
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError, psutil.Error) as exc:
        result = {"status": "error", "platform": platform.platform(), "reason": str(exc)}
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result), flush=True)
    return 0 if result["status"] == "ok" else 1


if __name__ == "__main__":
    sys.exit(main())
