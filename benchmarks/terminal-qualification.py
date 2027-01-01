#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Comparable GUI-terminal PTY writer benchmark; CPU/RSS only for attributable process trees."""
import argparse
from datetime import datetime, timezone
import json
import math
import os
import platform
import random
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

# All adapters launch the exact same child argv; no shell expansion.
ADAPTERS = {
    "kwing": ["kwing", "-e", "{child}"],
    "kitty": ["kitty", "{child}"],
    "alacritty": ["alacritty", "-e", "{child}"],
    "wezterm": ["wezterm", "start", "--always-new-process", "--", "{child}"],
    "konsole": ["konsole", "--separate", "-e", "{child}"],
    "gnome-terminal": ["gnome-terminal", "--wait", "--", "{child}"],
    "xterm": ["xterm", "-e", "{child}"],
    "windows-terminal": ["wt", "-w", "new", "new-tab", "{child}"],
    "foot": ["foot", "{child}"],
}
# These use an existing or separate server not reliably attributable to the
# launcher PID. Never report their client-process RSS as emulator RSS.
SERVER = {"gnome-terminal", "windows-terminal"}
PROMPT_FRAME_SETTLE_MS = 100

def worker(directory, workload, count):
    marker = Path(directory)
    if not sys.stdout.isatty():
        (marker / "error").write_text("child output is not a terminal")
        return 2
    # Fixed UTF-8 byte workloads, independent of terminal geometry.
    lines = {
        "plain": "0123456789 abcdefghijklmnopqrstuvwxyz terminal scrollback\r\n",
        "unicode": "漢字 Ελληνικά café 🚀 ▶│ e\u0301 — terminal\r\n",
        "styled": "\x1b[38;2;120;210;180mCOLOR\x1b[0m \x1b[1;4mstyle\x1b[0m terminal\r\n",
        "rewrite": "\r\x1b[2K\x1b[35mProgress 0123456789\x1b[0m",
    }
    data = lines[workload].encode("utf-8")
    profile = (marker / "profile-phases").is_file()
    launched = time.monotonic_ns()
    (marker / "started").write_text(str(launched))
    if profile:
        # Allow the sampler to observe a live, empty terminal before writing.
        time.sleep(0.75)
    start = time.monotonic_ns() if profile else launched
    if profile:
        (marker / "output-started").touch()
    out = sys.stdout.buffer
    block = data * 128
    for _ in range(count // 128):
        out.write(block)
    out.write(data * (count % 128)); out.flush()
    end = time.monotonic_ns()
    (marker / "result.tmp").write_text(json.dumps({"writer_ns": end-start, "bytes":len(data)*count}))
    (marker / "result.tmp").replace(marker / "result.json")
    # Keep a consistent observation interval; this is not a render fence.
    time.sleep(2.75 if profile else 0.8)
    return 0

def expand(template, child):
    if not isinstance(template,list) or not template or template.count("{child}") != 1 or not all(isinstance(x,str) for x in template):
        raise ValueError("adapter must be an argument vector with exactly one {child}")
    args=[]
    for item in template:
        args.extend(child if item=="{child}" else [item])
    return args

def nearest_rank(values, percentile):
    if not values or not 0 < percentile <= 100:
        raise ValueError("a non-empty sample and percentile in (0, 100] are required")
    return sorted(values)[math.ceil(percentile * len(values) / 100) - 1]

def workload_process(command, child):
    """Match the actual worker argv, not a terminal launching that argv."""
    if len(command) != len(child) or len(child) != 6:
        return False
    # psutil may report an executable via an alternate path or case on Windows.
    canonical = lambda path: os.path.normcase(os.path.realpath(path))
    return (canonical(command[0]) == canonical(child[0])
            and canonical(command[1]) == canonical(child[1])
            and command[2:] == child[2:])


def startup_trace_phases(output):
    pattern = re.compile(
        r"^kwing-startup phase=(\S+) (elapsed|duration)_ms=([0-9]+(?:\.[0-9]+)?)$",
        re.MULTILINE,
    )
    phases = {}
    for match in pattern.finditer(output):
        phase, kind, elapsed_ms = match.groups()
        if phase in phases:
            raise ValueError(f"duplicate startup trace for {phase}")
        phases[phase] = {"kind": kind, "ms": float(elapsed_ms)}
    return phases


def startup_trace_elapsed_ms(output, phase):
    phases = startup_trace_phases(output)
    measurement = phases.get(phase)
    if measurement is None or measurement["kind"] != "elapsed":
        raise ValueError(f"expected one elapsed startup trace for {phase}, found {measurement!r}")
    return measurement["ms"]


def startup_trace_duration_ms(output, phase):
    phases = startup_trace_phases(output)
    measurement = phases.get(phase)
    if measurement is None or measurement["kind"] != "duration":
        raise ValueError(f"expected one duration startup trace for {phase}, found {measurement!r}")
    return measurement["ms"]


def wayland_frame_callback_elapsed_ms(output):
    timestamp_matches = re.findall(
        r"^kwing-startup timestamp phase=first-prompt unix_us=(\d+)$", output, re.MULTILINE
    )
    if len(timestamp_matches) != 1:
        raise ValueError(f"expected one first-prompt wall-clock timestamp, found {len(timestamp_matches)}")
    prompt_datetime = datetime.fromtimestamp(int(timestamp_matches[0]) / 1_000_000, tz=timezone.utc)
    prompt_time_us = (
        ((prompt_datetime.hour * 60 + prompt_datetime.minute) * 60 + prompt_datetime.second) * 1_000_000
        + prompt_datetime.microsecond
    )
    lines = output.splitlines()
    app_id_index = next(
        (
            index
            for index, line in enumerate(lines)
            if re.search(r'xdg_toplevel#(\d+)\.set_app_id\("[^"]*kwing[^"]*"\)', line, re.IGNORECASE)
        ),
        None,
    )
    if app_id_index is None:
        raise ValueError("could not find the kwiNG Wayland toplevel")
    app_id_match = re.search(r"xdg_toplevel#(\d+)\.set_app_id", lines[app_id_index])
    toplevel_id = app_id_match.group(1)
    toplevel_create_index = next(
        (
            index
            for index, line in enumerate(lines[:app_id_index])
            if re.search(rf"xdg_surface#\d+\.get_toplevel\(new id xdg_toplevel#{toplevel_id}\)", line)
        ),
        None,
    )
    if toplevel_create_index is None:
        raise ValueError("could not map the kwiNG Wayland toplevel to its surface")
    xdg_surface_match = re.search(r"xdg_surface#(\d+)\.get_toplevel", lines[toplevel_create_index])
    xdg_surface_id = xdg_surface_match.group(1)
    surface_create_index = next(
        (
            index
            for index, line in enumerate(lines[:toplevel_create_index])
            if re.search(rf"get_xdg_surface\(new id xdg_surface#{xdg_surface_id}, wl_surface#\d+\)", line)
        ),
        None,
    )
    if surface_create_index is None:
        raise ValueError("could not map the kwiNG Wayland shell surface")
    surface_match = re.search(r"wl_surface#(\d+)\)", lines[surface_create_index])
    surface_id = surface_match.group(1)
    prompt_line_index = next(
        (
            index
            for index, line in enumerate(lines)
            if re.fullmatch(r"kwing-startup timestamp phase=first-prompt unix_us=\d+", line)
        ),
        None,
    )
    if prompt_line_index is None:
        raise ValueError("missing first-prompt wall-clock timestamp in Wayland trace")

    frame_pattern = re.compile(rf"wl_surface#{surface_id}\.frame\(new id wl_callback#(\d+)\)")
    callback_pattern = re.compile(r"^\[(\d{2}):(\d{2}):(\d{2})\.(\d{6})\].*wl_callback#(\d+)\.done\(")
    for frame_index in range(prompt_line_index + 1, len(lines)):
        frame_match = frame_pattern.search(lines[frame_index])
        if not frame_match:
            continue
        callback_id = frame_match.group(1)
        commit_index = next(
            (
                index
                for index in range(frame_index + 1, len(lines))
                if re.search(rf"wl_surface#{surface_id}\.commit\(\)", lines[index])
            ),
            None,
        )
        if commit_index is None:
            raise ValueError("first kwiNG Wayland frame after the prompt did not commit")
        attached_buffer = any(
            re.search(rf"wl_surface#{surface_id}\.attach\(wl_buffer#\d+", lines[index])
            for index in range(frame_index + 1, commit_index)
        )
        if not attached_buffer:
            continue
        for callback_index in range(commit_index + 1, len(lines)):
            callback_match = callback_pattern.search(lines[callback_index])
            if not callback_match or callback_match.group(5) != callback_id:
                continue
            event_time_us = (
                ((int(callback_match.group(1)) * 60 + int(callback_match.group(2))) * 60 + int(callback_match.group(3)))
                * 1_000_000
                + int(callback_match.group(4))
            )
            elapsed_us = event_time_us - prompt_time_us
            if elapsed_us < -5_000_000:
                elapsed_us += 86_400_000_000
            if elapsed_us <= 0 or elapsed_us > 10_000_000:
                raise ValueError(f"invalid Wayland frame callback interval: {elapsed_us / 1000:.3f} ms")
            return elapsed_us / 1000
        raise ValueError(f"Wayland did not complete frame callback {callback_id} after the prompt commit")
    raise ValueError("no kwiNG Wayland frame with a committed buffer followed the prompt")


def poll_child_exit(child, already_exited=False):
    """Poll a PTY child once; never waitpid a child that was already reaped."""
    if already_exited:
        return True
    try:
        waited, _ = os.waitpid(child, os.WNOHANG)
    except ChildProcessError:
        # A concurrent cleanup path may already have reaped it.
        return True
    return waited == child


def prompt_worker(marker, input_dwell_ms=0):
    if os.name != "posix" or not sys.stdout.isatty():
        (marker / "error").write_text("interactive prompt worker requires a POSIX terminal")
        return 2

    import errno
    import pty
    import select
    import signal

    prompt = b"KWI_FIRST_PROMPT_READY>"
    input_response = b"KWI_FIRST_INPUT_OK"
    # The response marker is octal-escaped so it cannot be mistaken for the
    # terminal's echo of the command line.
    input_command = b"printf '\\113\\127\\111\\137\\106\\111\\122\\123\\124\\137\\111\\116\\120\\125\\124\\137\\117\\113\\n'\n"
    started = time.monotonic_ns()
    (marker / "started").write_text(str(started))
    environment = os.environ.copy()
    environment["PS1"] = prompt.decode("ascii")
    environment.pop("ENV", None)
    environment.pop("BASH_ENV", None)

    try:
        child, terminal = pty.fork()
    except OSError as error:
        (marker / "error").write_text(f"could not create interactive shell terminal: {error}")
        return 2
    if child == 0:
        try:
            os.execve("/bin/sh", ["sh", "-i"], environment)
        except OSError:
            os._exit(127)

    os.set_blocking(terminal, False)
    pending = bytearray()
    pending_input = bytearray()
    prompt_seen = False
    prompt_ns = None
    input_deadline_ns = None
    input_sent_ns = None
    prompt_to_input_dispatch_ns = None
    input_response_ns = None
    input_exit_deadline_ns = None
    exit_sent = False
    forwarded = 0
    child_exited = False
    deadline = time.monotonic() + 8

    def write_terminal(payload):
        remaining = memoryview(payload)
        while remaining:
            try:
                written = os.write(terminal, remaining)
            except BlockingIOError:
                select.select([], [terminal], [], 0.05)
                continue
            if written <= 0:
                raise OSError("interactive shell terminal accepted no input bytes")
            remaining = remaining[written:]

    try:
        while time.monotonic() < deadline:
            poll_timeout = 0.005 if input_response_ns is None or not exit_sent else 0.05
            readable, _, _ = select.select([terminal], [], [], poll_timeout)
            if readable:
                try:
                    data = os.read(terminal, 4096)
                except BlockingIOError:
                    data = b""
                except OSError as error:
                    if error.errno == errno.EIO:
                        data = b""
                    else:
                        raise
                if data:
                    sys.stdout.buffer.write(data)
                    sys.stdout.buffer.flush()
                    forwarded += len(data)
                    if not prompt_seen:
                        pending.extend(data)
                        if prompt in pending:
                            prompt_seen = True
                            prompt_ns = time.monotonic_ns()
                            input_deadline_ns = prompt_ns + input_dwell_ms * 1_000_000
                        elif len(pending) >= len(prompt):
                            del pending[:-len(prompt) + 1]
                    elif input_sent_ns is not None and input_response_ns is None:
                        pending_input.extend(data)
                        if input_response in pending_input:
                            input_response_ns = time.monotonic_ns()
                            input_exit_deadline_ns = input_response_ns + PROMPT_FRAME_SETTLE_MS * 1_000_000
                        elif len(pending_input) >= len(input_response):
                            del pending_input[:-len(input_response) + 1]
                elif child_exited:
                    break

            if prompt_seen and input_sent_ns is None and time.monotonic_ns() >= input_deadline_ns:
                input_sent_ns = time.monotonic_ns()
                prompt_to_input_dispatch_ns = input_sent_ns - prompt_ns
                write_terminal(input_command)

            if (
                input_response_ns is not None
                and not exit_sent
                and time.monotonic_ns() >= input_exit_deadline_ns
            ):
                write_terminal(b"exit\n")
                exit_sent = True

            child_exited = poll_child_exit(child, child_exited)
            if child_exited and not readable:
                break
    finally:
        if not child_exited:
            try:
                os.kill(child, signal.SIGTERM)
            except ProcessLookupError:
                pass
            try:
                os.waitpid(child, 0)
            except ChildProcessError:
                pass
        os.close(terminal)

    if not prompt_seen or prompt_ns is None:
        (marker / "error").write_text("interactive shell did not emit its controlled prompt")
        return 2
    if input_sent_ns is None or input_response_ns is None:
        (marker / "error").write_text("interactive shell did not respond to the controlled first input")
        return 2
    result = {
        "writer_ns": prompt_ns - started,
        "input_dwell_ms": input_dwell_ms,
        "post_response_frame_settle_ms": PROMPT_FRAME_SETTLE_MS,
        "prompt_to_input_dispatch_ns": prompt_to_input_dispatch_ns,
        "prompt_to_input_response_ns": input_response_ns - prompt_ns,
        "input_round_trip_ns": input_response_ns - input_sent_ns,
        "bytes": forwarded,
    }
    (marker / "result.tmp").write_text(json.dumps(result))
    (marker / "result.tmp").replace(marker / "result.json")
    return 0


def workload_failure_diagnostics(proc, marker, trace_file=None, psutil_module=None):
    diagnostics = {
        "launcher_returncode": proc.poll(),
        "worker_started": (marker / "started").exists(),
        "marker_files": sorted(path.name for path in marker.iterdir()),
    }
    error_path = marker / "error"
    if error_path.is_file():
        diagnostics["worker_error"] = error_path.read_text(errors="replace")

    if psutil_module is not None and proc.poll() is None:
        try:
            launcher = psutil_module.Process(proc.pid)
            processes = [launcher, *launcher.children(recursive=True)]
            diagnostics["process_tree"] = [
                {"pid": process.pid, "name": process.name(), "status": process.status()}
                for process in processes
            ]
        except (psutil_module.NoSuchProcess, psutil_module.AccessDenied):
            diagnostics["process_tree"] = []

    if trace_file is not None:
        trace_file.flush()
        trace_file.seek(0)
        diagnostics["stderr_tail"] = trace_file.read().splitlines()[-32:]
    return diagnostics


def run(
    adapter,
    template,
    workload,
    count,
    timeout,
    attributable,
    profile=False,
    trace_startup=False,
    trace_prompt=False,
    trace_input_response=True,
    trace_wayland_frame=False,
    extra_environment=None,
    prompt_input_dwell_ms=0,
):
    trace_prompt = trace_prompt or trace_wayland_frame
    if not 0 <= prompt_input_dwell_ms <= 5000:
        raise ValueError("prompt input dwell must be from 0 through 5000 milliseconds")
    try:
        import psutil
    except ImportError:
        psutil = None
    if not shutil.which(template[0]) and not Path(template[0]).is_file():
        return {"status":"unavailable","reason":"executable not found"}
    with tempfile.TemporaryDirectory(prefix="kwing-terminal-bench-") as directory:
        marker=Path(directory)
        if profile:
            (marker / "profile-phases").touch()
        worker_arg = prompt_input_dwell_ms if workload == "prompt" else count
        child=[sys.executable,str(Path(__file__).resolve()),"--worker",directory,workload,str(worker_arg)]
        args=expand(template, child)
        before=time.monotonic_ns()
        environment = os.environ.copy() if (
            trace_startup or trace_prompt or trace_wayland_frame or extra_environment
        ) else None
        trace_file = tempfile.TemporaryFile(mode="w+t", encoding="utf-8") if trace_startup or trace_prompt or trace_wayland_frame else None
        if trace_startup or trace_prompt or trace_wayland_frame:
            environment["KWI_STARTUP_TRACE"] = "1"
        if trace_prompt:
            environment["KWI_FIRST_PROMPT_TRACE"] = "1"
        if trace_wayland_frame:
            environment["KWI_FIRST_PROMPT_TRACE"] = "1"
            environment["WAYLAND_DEBUG"] = "client"
        if extra_environment:
            environment.update({str(key): str(value) for key, value in extra_environment.items()})
        try:
            proc=subprocess.Popen(args, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                  stderr=trace_file if trace_file is not None else subprocess.DEVNULL,
                                  env=environment)
        except OSError:
            if trace_file is not None:
                trace_file.close()
            raise
        maximum_rss=0; cpu_by_pid={}; touched=set(); start=None; completion=None; result=None; worker_error=None
        phases = {"pre_output": [], "writing": [], "settled": []}
        deadline=time.monotonic()+timeout
        try:
            while time.monotonic()<deadline:
                if (marker/"error").exists():
                    worker_error=(marker/"error").read_text(errors="replace")
                    break
                if (marker/"started").exists() and start is None:
                    try: start=int((marker/"started").read_text())
                    except ValueError: pass
                if completion is None and (marker/"result.json").exists():
                    completion=time.monotonic()
                    result=json.loads((marker/"result.json").read_text())
                if completion is None and proc.poll() is not None:
                    break
                if psutil and attributable:
                    try:
                        main=psutil.Process(proc.pid)
                        processes=[main]+main.children(recursive=True)
                        sample=0
                        observed=0
                        # Exclude the identical Python workload and its descendants:
                        # CPU/RSS are for terminal process tree only.
                        workers = set()
                        commands = {}
                        for p in processes:
                            try:
                                commands[p.pid] = p.cmdline()
                                if workload_process(commands[p.pid], child):
                                    workers.add(p.pid)
                                    workers.update(descendant.pid for descendant in p.children(recursive=True))
                            except (psutil.NoSuchProcess,psutil.AccessDenied):
                                continue
                        for p in processes:
                            try:
                                if p.pid in workers or not commands.get(p.pid): continue
                                key=(p.pid,p.create_time())
                                rss=p.memory_info().rss;cpu=p.cpu_times()
                                touched.add(key);sample += rss;cpu_by_pid[key]=cpu.user+cpu.system;observed+=1
                            except (psutil.NoSuchProcess,psutil.AccessDenied): pass
                        maximum_rss=max(maximum_rss,sample)
                        if profile and observed and start is not None:
                            if completion is not None:
                                if time.monotonic()-completion >= 1.5:
                                    phases["settled"].append(sample/1048576)
                            elif (marker/"output-started").exists():
                                phases["writing"].append(sample/1048576)
                            else:
                                phases["pre_output"].append(sample/1048576)
                    except (psutil.NoSuchProcess,psutil.AccessDenied): pass
                if completion is not None and time.monotonic()-completion >= (2.4 if profile else 0.55): break
                time.sleep(0.025)
            failure_diagnostics = (
                workload_failure_diagnostics(proc, marker, trace_file, psutil)
                if worker_error is not None or result is None or start is None
                else None
            )
        finally:
            # Only stop a launcher process we created, never kill a preexisting
            # terminal server or someone else's sessions.
            if proc.poll() is None:
                try: proc.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    proc.terminate()
                    try: proc.wait(timeout=3)
                    except subprocess.TimeoutExpired: proc.kill();proc.wait()
            if trace_file is not None:
                trace_file.flush()
        if worker_error is not None:
            if trace_file is not None:
                trace_file.close()
            return {"status":"invalid","reason":worker_error,"diagnostics":failure_diagnostics}
        if result is None or start is None:
            if trace_file is not None:
                trace_file.close()
            returncode = failure_diagnostics["launcher_returncode"]
            if returncode is not None:
                reason = f"launcher exited with code {returncode} before terminal workload completion"
                status = "error"
            else:
                reason = "no terminal workload completion before timeout"
                status = "timeout"
            return {"status":status,"reason":reason,"diagnostics":failure_diagnostics}
        if result["writer_ns"]<=0: return {"status":"invalid","reason":"invalid monotonic interval"}
        row = {"status":"ok","startup_to_child_ms":(start-before)/1e6,"writer_ms":result["writer_ns"]/1e6,
                "writer_mib_s":result["bytes"]/1048576/(result["writer_ns"]/1e9),
                "bytes":result["bytes"],"peak_sampled_tree_rss_mib":maximum_rss/1048576 if touched else None,
                "sampled_tree_cpu_s":sum(cpu_by_pid.values()) if touched else None,
                "attribution":"launcher tree sampled excluding exact benchmark worker and descendants; not a GPU/frame metric" if touched else "not attributable or psutil unavailable"}
        if trace_file is not None:
            trace_file.seek(0)
            trace_output = trace_file.read()
            trace_file.close()
            try:
                row["startup_phases"] = startup_trace_phases(trace_output)
                row["startup_phase_order"] = list(row["startup_phases"])
                row["first_frame_ms"] = startup_trace_elapsed_ms(trace_output, "first-frame")
                if trace_prompt:
                    row["first_prompt_ms"] = startup_trace_elapsed_ms(trace_output, "first-prompt")
                    prompt_to_frame_ms = startup_trace_duration_ms(trace_output, "first-prompt-to-frame")
                    if row["first_prompt_ms"] <= 0 or prompt_to_frame_ms <= 0:
                        raise ValueError("first prompt and prompt-to-frame timings must be positive")
                    row["first_prompt_to_frame_ms"] = prompt_to_frame_ms
                    try:
                        input_dispatch_ns = int(result["prompt_to_input_dispatch_ns"])
                        input_response_ns = int(result["prompt_to_input_response_ns"])
                        input_round_trip_ns = int(result["input_round_trip_ns"])
                    except (KeyError, TypeError, ValueError) as error:
                        raise ValueError("prompt worker did not report numeric first-input dispatch, response and round-trip intervals") from error
                    if (
                        input_dispatch_ns < 0
                        or input_response_ns <= 0
                        or input_round_trip_ns <= 0
                    ):
                        raise ValueError("first input response timings must be positive")
                    row["input_dwell_ms"] = int(result["input_dwell_ms"])
                    row["post_response_frame_settle_ms"] = int(result["post_response_frame_settle_ms"])
                    row["prompt_to_input_dispatch_ms"] = input_dispatch_ns / 1e6
                    row["worker_prompt_to_input_response_ms"] = input_response_ns / 1e6
                    row["process_to_worker_input_response_ms"] = (
                        row["startup_to_child_ms"] + row["writer_ms"] + input_response_ns / 1e6
                    )
                    row["first_input_round_trip_ms"] = input_round_trip_ns / 1e6
                    if trace_input_response:
                        row["process_to_first_input_response_ms"] = startup_trace_elapsed_ms(
                            trace_output, "first-input-response"
                        )
                        row["first_prompt_to_input_response_ms"] = startup_trace_duration_ms(
                            trace_output, "first-prompt-to-input-response"
                        )
                        if (
                            row["process_to_first_input_response_ms"] <= 0
                            or row["first_prompt_to_input_response_ms"] <= 0
                        ):
                            raise ValueError("app-traced first input response timings must be positive")
                    if trace_wayland_frame:
                        row["wayland_frame_callback_ms"] = wayland_frame_callback_elapsed_ms(trace_output)
            except ValueError as error:
                trace_file.close()
                return {"status":"invalid","reason":str(error)}
        if profile:
            for phase, samples in phases.items():
                row[phase+"_samples"] = len(samples)
                row[phase+"_median_rss_mib"] = statistics.median(samples) if samples else None
                row[phase+"_peak_rss_mib"] = max(samples) if samples else None
        return row

def main():
    if len(sys.argv)>1 and sys.argv[1]=="--worker":
        marker=Path(sys.argv[2])
        if sys.argv[3]=="prompt": return prompt_worker(marker, int(sys.argv[4]) if len(sys.argv)>4 else 0)
        return worker(sys.argv[2],sys.argv[3],int(sys.argv[4]))
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apps",nargs="+",default=["kwing","kitty","alacritty","wezterm","konsole","gnome-terminal","xterm"])
    parser.add_argument("--adapters",type=Path,help="JSON map of additional or overridden argument arrays; custom adapters do not get RSS claims")
    parser.add_argument("--repeats",type=int,default=7)
    parser.add_argument("--lines",type=int,default=100000)
    parser.add_argument("--timeout",type=int,default=90)
    parser.add_argument("--out",type=Path,required=True)
    parser.add_argument("--profile-phases",action="store_true",help="Separately sample pre-output, writing and post-writer settled RSS; adds controlled delays")
    parser.add_argument("--trace-startup",action="store_true",help="Record KwiNG's startup phases and first frame for the kwing adapter")
    parser.add_argument("--workloads",nargs="+",choices=["plain","unicode","styled","rewrite"],default=["plain","unicode","styled","rewrite"])
    options=parser.parse_args()
    if not 1<=options.repeats<=30 or not 1<=options.lines<=2_000_000 or not 5<=options.timeout<=300: parser.error("bounded positive repeat, line and timeout values required")
    adapters=dict(ADAPTERS); custom=set()
    if options.adapters:
        override=json.loads(options.adapters.read_text()); adapters.update(override);custom.update(override)
    for app in options.apps:
        if app not in adapters: parser.error(f"no adapter for {app}")
        expand(adapters[app],["child"])
    rng=random.Random(4901); tasks=[(a,w,i) for i in range(options.repeats) for w in options.workloads for a in options.apps]
    rng.shuffle(tasks)
    records=[]
    for app,workload,iteration in tasks:
        row={"app":app,"workload":workload,"iteration":iteration+1}
        try: row.update(run(app,adapters[app],workload,options.lines,options.timeout,app not in SERVER|custom,
                            options.profile_phases,trace_startup=options.trace_startup and app=="kwing"))
        except (OSError,ValueError,subprocess.SubprocessError) as error: row.update(status="error",reason=str(error))
        records.append(row);print(json.dumps(row),flush=True)
    summary=[]
    for app in options.apps:
        for workload in options.workloads:
            rows=[r for r in records if r["app"]==app and r["workload"]==workload and r["status"]=="ok"]
            aggregate={"app":app,"workload":workload,"successful_trials":len(rows),"requested_trials":options.repeats}
            metrics = ["startup_to_child_ms","writer_ms","writer_mib_s","peak_sampled_tree_rss_mib","sampled_tree_cpu_s"]
            if options.trace_startup and app=="kwing": metrics.append("first_frame_ms")
            if options.profile_phases:
                metrics.extend(phase+"_"+stat+"_rss_mib" for phase in ("pre_output","writing","settled") for stat in ("median","peak"))
            for key in metrics:
                values=[r[key] for r in rows if r.get(key) is not None]
                if values:
                    aggregate[key+"_median"] = statistics.median(values)
                    aggregate[key+"_p50"] = statistics.median(values)
                    aggregate[key+"_p95"] = nearest_rank(values, 95)
                    aggregate[key+"_min"] = min(values)
                    aggregate[key+"_max"] = max(values)
            if options.trace_startup and app=="kwing":
                phases = sorted({phase for row in rows for phase in row.get("startup_phases", {})})
                aggregate["startup_phases_ms"] = {}
                for phase in phases:
                    values = [row["startup_phases"][phase]["ms"] for row in rows
                              if phase in row.get("startup_phases", {})]
                    aggregate["startup_phases_ms"][phase] = {
                        "median": statistics.median(values), "min": min(values), "max": max(values)
                    }
            summary.append(aggregate)
    options.out.parent.mkdir(parents=True,exist_ok=True)
    options.out.write_text(json.dumps({"platform":platform.platform(),"machine":platform.machine(),"python":sys.version,
        "lines":options.lines,"workloads":options.workloads,"profile_phases":options.profile_phases,"records":records,"summary":summary,"caveat":"Writer completion is not a GPU/render/display fence. CPU/RSS is sampled process tree only. Phase profiling changes observation timing; compare only like-for-like runs."},indent=2)+"\n")
    return 0 if all(row["status"]=="ok" for row in records) else 1

if __name__=="__main__": sys.exit(main())
