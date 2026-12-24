#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Comparable GUI-terminal PTY writer benchmark; CPU/RSS only for attributable process trees."""
import argparse
import json
import os
import platform
import random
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
    start = time.monotonic_ns()
    (marker / "started").write_text(str(start))
    out = sys.stdout.buffer
    block = data * 128
    for _ in range(count // 128):
        out.write(block)
    out.write(data * (count % 128)); out.flush()
    end = time.monotonic_ns()
    (marker / "result.tmp").write_text(json.dumps({"writer_ns": end-start, "bytes":len(data)*count}))
    (marker / "result.tmp").replace(marker / "result.json")
    # Keep a consistent observation interval; this is not a render fence.
    time.sleep(0.8)
    return 0

def expand(template, child):
    if not isinstance(template,list) or not template or template.count("{child}") != 1 or not all(isinstance(x,str) for x in template):
        raise ValueError("adapter must be an argument vector with exactly one {child}")
    args=[]
    for item in template:
        args.extend(child if item=="{child}" else [item])
    return args

def workload_process(command, child):
    """Match the actual worker argv, not a terminal launching that argv."""
    if len(command) != len(child) or len(child) != 6:
        return False
    # psutil may report an executable via an alternate path or case on Windows.
    canonical = lambda path: os.path.normcase(os.path.realpath(path))
    return (canonical(command[0]) == canonical(child[0])
            and canonical(command[1]) == canonical(child[1])
            and command[2:] == child[2:])

def run(adapter, template, workload, count, timeout, attributable):
    try:
        import psutil
    except ImportError:
        psutil = None
    if not shutil.which(template[0]) and not Path(template[0]).is_file():
        return {"status":"unavailable","reason":"executable not found"}
    with tempfile.TemporaryDirectory(prefix="kwing-terminal-bench-") as directory:
        marker=Path(directory)
        child=[sys.executable,str(Path(__file__).resolve()),"--worker",directory,workload,str(count)]
        args=expand(template, child)
        before=time.monotonic_ns()
        proc=subprocess.Popen(args, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        maximum_rss=0; cpu_by_pid={}; touched=set(); start=None; completion=None; result=None
        deadline=time.monotonic()+timeout
        try:
            while time.monotonic()<deadline:
                if (marker/"error").exists():
                    return {"status":"invalid","reason":(marker/"error").read_text()}
                if (marker/"started").exists() and start is None:
                    try: start=int((marker/"started").read_text())
                    except ValueError: pass
                if psutil and attributable:
                    try:
                        main=psutil.Process(proc.pid)
                        processes=[main]+main.children(recursive=True)
                        sample=0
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
                                touched.add(key);sample += rss;cpu_by_pid[key]=cpu.user+cpu.system
                            except (psutil.NoSuchProcess,psutil.AccessDenied): pass
                        maximum_rss=max(maximum_rss,sample)
                    except (psutil.NoSuchProcess,psutil.AccessDenied): pass
                if completion is None and (marker/"result.json").exists():
                    completion=time.monotonic()
                    result=json.loads((marker/"result.json").read_text())
                if completion is not None and time.monotonic()-completion>=0.55: break
                time.sleep(0.025)
        finally:
            # Only stop a launcher process we created, never kill a preexisting
            # terminal server or someone else's sessions.
            if proc.poll() is None:
                try: proc.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    proc.terminate()
                    try: proc.wait(timeout=3)
                    except subprocess.TimeoutExpired: proc.kill();proc.wait()
        if result is None or start is None: return {"status":"timeout","reason":"no terminal workload completion"}
        if result["writer_ns"]<=0: return {"status":"invalid","reason":"invalid monotonic interval"}
        return {"status":"ok","startup_to_child_ms":(start-before)/1e6,"writer_ms":result["writer_ns"]/1e6,
                "writer_mib_s":result["bytes"]/1048576/(result["writer_ns"]/1e9),
                "bytes":result["bytes"],"peak_sampled_tree_rss_mib":maximum_rss/1048576 if touched else None,
                "sampled_tree_cpu_s":sum(cpu_by_pid.values()) if touched else None,
                "attribution":"launcher tree sampled excluding exact benchmark worker and descendants; not a GPU/frame metric" if touched else "not attributable or psutil unavailable"}

def main():
    if len(sys.argv)>1 and sys.argv[1]=="--worker":
        return worker(sys.argv[2],sys.argv[3],int(sys.argv[4]))
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apps",nargs="+",default=["kwing","kitty","alacritty","wezterm","konsole","gnome-terminal","xterm"])
    parser.add_argument("--adapters",type=Path,help="JSON map of additional or overridden argument arrays; custom adapters do not get RSS claims")
    parser.add_argument("--repeats",type=int,default=7)
    parser.add_argument("--lines",type=int,default=100000)
    parser.add_argument("--timeout",type=int,default=90)
    parser.add_argument("--out",type=Path,required=True)
    options=parser.parse_args()
    if not 1<=options.repeats<=30 or not 1<=options.lines<=2_000_000 or not 5<=options.timeout<=300: parser.error("bounded positive repeat, line and timeout values required")
    adapters=dict(ADAPTERS); custom=set()
    if options.adapters:
        override=json.loads(options.adapters.read_text()); adapters.update(override);custom.update(override)
    for app in options.apps:
        if app not in adapters: parser.error(f"no adapter for {app}")
        expand(adapters[app],["child"])
    rng=random.Random(4901); tasks=[(a,w,i) for i in range(options.repeats) for w in ("plain","unicode","styled","rewrite") for a in options.apps]
    rng.shuffle(tasks)
    records=[]
    for app,workload,iteration in tasks:
        row={"app":app,"workload":workload,"iteration":iteration+1}
        try: row.update(run(app,adapters[app],workload,options.lines,options.timeout,app not in SERVER|custom))
        except (OSError,ValueError,subprocess.SubprocessError) as error: row.update(status="error",reason=str(error))
        records.append(row);print(json.dumps(row),flush=True)
    summary=[]
    for app in options.apps:
        for workload in ("plain","unicode","styled","rewrite"):
            rows=[r for r in records if r["app"]==app and r["workload"]==workload and r["status"]=="ok"]
            aggregate={"app":app,"workload":workload,"successful_trials":len(rows),"requested_trials":options.repeats}
            for key in ("startup_to_child_ms","writer_ms","writer_mib_s","peak_sampled_tree_rss_mib","sampled_tree_cpu_s"):
                values=[r[key] for r in rows if r[key] is not None]
                if values: aggregate[key+"_median"]=statistics.median(values);aggregate[key+"_min"]=min(values);aggregate[key+"_max"]=max(values)
            summary.append(aggregate)
    options.out.parent.mkdir(parents=True,exist_ok=True)
    options.out.write_text(json.dumps({"platform":platform.platform(),"machine":platform.machine(),"python":sys.version,
        "lines":options.lines,"records":records,"summary":summary,"caveat":"Writer completion is not a GPU/render/display fence. CPU/RSS is sampled process tree only."},indent=2)+"\n")
    return 0 if all(row["status"]=="ok" for row in records) else 1

if __name__=="__main__": sys.exit(main())
