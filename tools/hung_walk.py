#!/usr/bin/env python3
"""hung_walk.py - every call in a test's script that runs programs together,
shown failing with HUNG and every program's output when one of them hangs.

    python3 tools/hung_walk.py BUILD_DIR [--jobs N] [--seconds S] [--only REGEX]

**Why**: glideslope_run_programs (tests/cmake/leash.cmake) is how each of
those calls meets a hang, and hung_coverage.cmake says every such call is one.
This shows it on each call site itself, on the real script and its real
programs: the leash's stand-in (`--hang`) takes the call's last program's
place, the call's deadline is S seconds (GLIDESLOPE_HUNG_WALK_SECONDS), and
the test must fail saying HUNG, with each of the call's programs' exit state,
standard output and standard error under its own heading, and name the call
site in its call stack.

**How a site is reached**: each test whose script has sites - at depth 0,
and then at depth 1 for a script that runs itself again; or a test of a
script that runs it, at depth 1 - is run with GLIDESLOPE_HUNG_WALK=K, K = 1, 2, ...:
its K-th call hangs, the ones before it run as they always do. A test whose
K-th call is not reached passes, fails another way or skips, which ends its
walk. A script is done once every one of its sites has been shown; a site no
test reaches is named, with what its tests did instead, and fails the walk.

The tests are run as ctest would run them - their command, working directory
and environment from `ctest --show-only=json-v1` - but not by ctest, so that
several run at once without sharing its logs. The fixtures that download
(`downloads`, `model_sources`) are run first, by ctest.

It takes a long time (the 2026-12-22 status file has the figure); it is not
part of the pull request's tests, which hold hung_report_check.cmake and
hung_coverage.cmake.
"""

import argparse
import concurrent.futures
import json
import os
import re
import subprocess
import sys
import time


# Scripts whose calls are not walked, each with its reason.
LEFT_OUT = {
    "hung_report_check.cmake": "it is glideslope_run_programs' own test: its children's calls "
                               "hang, or are refused, by its own making, and it checks each "
                               "report itself",
}


def calls_in(path):
    """The line of each glideslope_run_programs call in a script."""
    text = open(path, encoding="utf-8").read()
    return [text[: m.start()].count("\n") + 1 + (1 if m.group(0).startswith("\n") else 0)
            for m in re.finditer(r"(?:^|\n)[ \t]*glideslope_run_programs[ \t]*\(", text)]


def script_of(command):
    for i, arg in enumerate(command):
        if arg == "-P" and i + 1 < len(command):
            return command[i + 1]
    return None


# Scripts that skip with no display though the walked call opens no window
# (its window program is the stand-in): given a display that is not there.
NO_REAL_DISPLAY = {
    "server_window.cmake": "its walked call's window is the server's, and the server is the "
                           "stand-in",
}


def run_walk(test, depth, k, seconds, report):
    env = dict(os.environ)
    env.pop("DISPLAY", None)
    env.pop("WAYLAND_DISPLAY", None)
    if test["script"] and os.path.basename(test["script"]) in NO_REAL_DISPLAY and k == 1:
        env["DISPLAY"] = ":4242"
    if os.path.exists(report):
        os.remove(report)
    env["GLIDESLOPE_HUNG_WALK_REPORT"] = report
    for item in test["env"]:
        name, _, value = item.partition("=")
        env[name] = value
    env["GLIDESLOPE_HUNG_WALK"] = str(k)
    env["GLIDESLOPE_HUNG_WALK_DEPTH"] = str(depth)
    env["GLIDESLOPE_HUNG_WALK_SECONDS"] = str(seconds)
    began = time.monotonic()
    try:
        done = subprocess.run(test["command"], cwd=test["cwd"], env=env, capture_output=True,
                              text=True, errors="replace", timeout=test["timeout"] + 60)
        said = done.stdout + done.stderr
        rc = done.returncode
    except subprocess.TimeoutExpired as e:
        said = (e.stdout or b"").decode(errors="replace") if isinstance(e.stdout, bytes) else (e.stdout or "")
        rc = "ctest's timeout"
    return rc, said, time.monotonic() - began


def judge(said, script, report, rc):
    """(site line, None) when the hung path said everything; else (None, why)."""
    if "HUNG" not in said:
        return None, "no HUNG"
    if rc == 0:
        return None, "HUNG, but the test passed"
    site = re.search(r"%s:(\d+)\s*\(glideslope_run_programs\)" % re.escape(os.path.basename(script)),
                     said)
    # The report as it was said, from the script that said it: a script
    # that ran it may have passed it on rewrapped.
    if os.path.exists(report):
        said = open(report, encoding="utf-8", errors="replace").read()
        if not said.rstrip().endswith(os.path.basename(script)):
            return None, "the report is another script's"
    if "HUNG: " not in said:
        return None, "no HUNG report"
    head = re.search(r"HUNG: (\d+) program\(s\) run together", said)
    if not head:
        return None, "HUNG, but not glideslope_run_programs'"
    n = int(head.group(1))
    for i in range(1, n + 1):
        block = re.search(r"--- program %d of %d, [^\n]*: exit state [^\n]* ---\n"
                          r"--- its standard output, the last \d+ KiB ---\n(.*?)"
                          r"--- its standard error, the last \d+ KiB ---\n" % (i, n), said, re.S)
        if not block:
            return None, "program %d of %d's outputs not said" % (i, n)
    if "standing in for" not in said:
        return None, "the stand-in did not say so"
    if "--- end of what they said ---" not in said:
        return None, "the report did not end"
    if not site:
        return None, "the call stack does not name a call in %s" % os.path.basename(script)
    return int(site.group(1)), None


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("build")
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--seconds", type=int, default=20)
    parser.add_argument("--only", default=None)
    args = parser.parse_args()

    shown = json.loads(subprocess.run(["ctest", "--test-dir", args.build, "-N",
                                       "--show-only=json-v1"], capture_output=True,
                                      text=True, check=True).stdout)
    tests = []
    for t in shown["tests"]:
        props = {p["name"]: p["value"] for p in t.get("properties", [])}
        env = props.get("ENVIRONMENT", [])
        timeout = next((int(float(e.split("=", 1)[1])) for e in env
                        if e.startswith("GLIDESLOPE_TEST_TIMEOUT=")), 900)
        tests.append({"name": t["name"], "command": t["command"], "env": env,
                      "cwd": props.get("WORKING_DIRECTORY", args.build), "timeout": timeout,
                      "script": script_of(t["command"]),
                      "fixtures": props.get("FIXTURES_REQUIRED", [])})

    scripts_dir = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tests", "cmake")
    scripts_dir = os.path.normpath(scripts_dir)
    sites = {}
    for name, why in LEFT_OUT.items():
        print("left out: %s, because %s" % (name, why), flush=True)
    for name, why in NO_REAL_DISPLAY.items():
        print("given a display that is not there: %s, because %s" % (name, why), flush=True)
    for name in sorted(os.listdir(scripts_dir)):
        if name.endswith(".cmake") and name != "leash.cmake" and name not in LEFT_OUT:
            lines = calls_in(os.path.join(scripts_dir, name))
            if lines:
                sites[name] = lines
    # Who runs each script: its own tests at depth 0, and at depth 1 the
    # tests of a script that names it.
    runners = {name: [] for name in sites}
    for t in tests:
        if t["script"] and os.path.basename(t["script"]) in sites:
            runners[os.path.basename(t["script"])].append((t, 0))
    # A script that runs itself again (client_quits_mid_refresh.cmake) has
    # calls at depth 1 under its own tests too, tried once depth 0 is done.
    for name in sites:
        runners[name] += [(t, 1) for t, depth in list(runners[name]) if depth == 0]
    for name in sites:
        if runners[name]:
            continue
        for outer in os.listdir(scripts_dir):
            if outer == name or not outer.endswith(".cmake"):
                continue
            if name in open(os.path.join(scripts_dir, outer), encoding="utf-8").read():
                for t in tests:
                    if t["script"] and os.path.basename(t["script"]) == outer:
                        runners[name].append((t, 1))
    if args.only:
        sites = {n: l for n, l in sites.items() if re.search(args.only, n)}

    fixtures = sorted({f for n in sites for t, _ in runners[n] for f in t["fixtures"]})
    if fixtures:
        setups = [t["name"] for t in shown["tests"]
                  for p in t.get("properties", []) if p["name"] == "FIXTURES_SETUP"
                  and set(p["value"]) & set(fixtures)]
        print("fixtures first: %s" % ", ".join(setups), flush=True)
        subprocess.run(["ctest", "--test-dir", args.build, "-R",
                        "^(%s)$" % "|".join(map(re.escape, setups))])

    def walk_script(name):
        want = set(sites[name])
        seen = {}
        tried = []
        for t, depth in runners[name]:
            if not want - set(seen):
                break
            k = 1
            while want - set(seen):
                report = os.path.join(os.path.abspath(args.build), "hung-walk-%s-%d.txt" % (name, depth))
                rc, said, took = run_walk(t, depth, k, args.seconds, report)
                line, why = judge(said, os.path.join(scripts_dir, name), report, rc)
                if line is None:
                    if "HUNG: " in said:
                        return name, seen, tried + ["%s K=%d: %s:\n%s" % (t["name"], k, why,
                                                                          said[-3000:])], True
                    last = said.strip().splitlines()[-1:] or [""]
                    tried.append("%s K=%d: exit %s, %s (%.0f s): %s" % (t["name"], k, rc, why,
                                                                         took, last[0][:200]))
                    break
                seen.setdefault(line, "%s (depth %d, K=%d, %.0f s)" % (t["name"], depth, k,
                                                                        took))
                k += 1
        return name, seen, tried, False

    began = time.monotonic()
    failed = []
    shown_sites = 0
    total = sum(len(v) for v in sites.values())
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for name, seen, tried, broken in pool.map(walk_script, sorted(sites)):
            for line in sites[name]:
                if line in seen:
                    shown_sites += 1
                    print("shown   %s:%d by %s" % (name, line, seen[line]), flush=True)
                else:
                    failed.append("%s:%d" % (name, line))
                    print("UNSHOWN %s:%d" % (name, line), flush=True)
            if broken or any(line not in seen for line in sites[name]):
                for why in tried:
                    print("    %s" % why, flush=True)
            extra = set(seen) - set(sites[name])
            if extra:
                failed.append("%s: lines %s are not its calls" % (name, sorted(extra)))
    print("%d of %d calls in %d scripts shown failing with HUNG and every program's output, "
          "in %.0f s" % (shown_sites, total, len(sites), time.monotonic() - began))
    if failed:
        print("not shown: %s" % ", ".join(failed))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
