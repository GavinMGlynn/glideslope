#!/usr/bin/env python3
"""How fast a CI runner ran its tests, so that a slowed runner is told from a
test that hangs.

One Ubuntu runner ran a linux-debug shard at about a third of its usual speed
(#525's full run 48106004984, linux-debug 3/15): an orbit test took 837 s, its
usual 243, and failed its limit, and six more took far longer than usual but
passed theirs. Nothing in the job said the runner was slow, so the failure
read like a hang.

    runner_speed.py begin STAT_FILE
        Before the tests: names the processor and how many there are, and
        keeps the processor time counted so far (/proc/stat's first line).

    runner_speed.py watch PRESET COSTS CTEST_LOG [--every S]
        While they run, in the background: every S s (300) a line of how
        fast the tests run so far. A job cut off at its time limit runs no
        step after its tests - whether GitHub runs an always() step after a
        job's own time limit is not documented - so these lines are what
        such a job leaves: #525's slowed shard was cut off, not failed.

    runner_speed.py report PRESET COSTS CTEST_LOG STAT_FILE
        After them: the time stolen from the runner over its tests (steal,
        from /proc/stat), and how long each test took against its measured
        cost in tests/ci_costs - the middle of those ratios is how slow the
        runner was, over all the shard's tests, not one. A test that failed
        is then told as one on a runner at its usual speed (a hang, or a
        failure of its own) or on a slowed runner, with a warning on the
        run's page.

Each test's time is read from ctest's own lines (tee'd to CTEST_LOG), not
LastTest.log, which a test that runs ctest itself writes afresh. Tests not in
the cost table, and those under MIN_COST s, are left out of the ratio: a 0.1 s
test's time is noise. --proc-stat and --cpuinfo read other files, for the test
of this script.
"""

import argparse
import os
import re
import statistics
import sys
import time

# A runner whose tests took this many times their measured cost, in the middle,
# is slowed. Over the 26 Ubuntu and Rocky test shards of #533's green full run
# (48773393466) the middles lay between 0.63 and 1.14 - two kinds of runner,
# about 0.65 and about 1.0 - and #525's slowed linux-debug 3/15 (48106004984)
# was at 3.06.
SLOWED = 1.6
# Tests shorter than this are left out of the ratio.
MIN_COST = 5.0

# The time is the line's last figure: a failed regular expression's line
# quotes the expression first, figures and all.
LINE = re.compile(r"Test +#\d+: (\S+) [ .]*(\*\*\*Not Run|\*\*\*[A-Za-z]+|Passed)\b.*?([0-9.]+) sec\s*$")


def cpu_times(path):
    """/proc/stat's first line: (every field's total, steal)."""
    with open(path) as f:
        for line in f:
            if line.startswith("cpu "):
                fields = [int(x) for x in line.split()[1:]]
                # user nice system idle iowait irq softirq steal guest guest_nice:
                # guest time is counted in user already.
                total = sum(fields[:8])
                steal = fields[7] if len(fields) > 7 else 0
                return total, steal
    raise SystemExit(f"runner_speed: no cpu line in {path}")


def processor(path):
    model, count = "an unnamed processor", 0
    try:
        with open(path) as f:
            for line in f:
                if line.startswith("model name") and model == "an unnamed processor":
                    model = line.split(":", 1)[1].strip()
                if line.startswith("processor"):
                    count += 1
    except OSError:
        pass
    return model, count or os.cpu_count() or 0


def read_costs(path):
    costs = {}
    with open(path) as f:
        for line in f:
            if line.startswith("#") or not line.strip():
                continue
            cost, name = line.split(None, 1)
            costs[name.strip()] = float(cost)
    return costs


def read_log(path):
    """Each test's last outcome and time: a repeated test's last run counts."""
    runs = {}
    with open(path, errors="replace") as f:
        for line in f:
            m = LINE.search(line)
            if not m:
                continue
            name, said, seconds = m.groups()
            outcome = said.strip("*").lower()
            if outcome.startswith("skipped") or outcome.startswith("not run"):
                continue
            runs[name] = (outcome, float(seconds))
    return runs


def speed(costs, runs):
    """The middle ratio of time taken to measured cost, and the ratios."""
    ratios = sorted(seconds / costs[name] for name, (_, seconds) in runs.items()
                    if costs.get(name, 0.0) >= MIN_COST)
    return (statistics.median(ratios) if ratios else None), ratios


def watch(args):
    costs = read_costs(args.costs)
    started = time.monotonic()
    said = 0
    while args.lines is None or said < args.lines:
        time.sleep(args.every)
        try:
            runs = read_log(args.ctest_log)
        except OSError:
            continue
        middle, ratios = speed(costs, runs)
        minutes = (time.monotonic() - started) / 60.0
        if middle is None:
            print(f"runner_speed: {minutes:.0f} min in, {len(runs)} tests done, none yet "
                  f"with a measured cost of {MIN_COST:.0f} s or more", flush=True)
            said += 1
            continue
        slowed = "; a slowed runner" if middle >= SLOWED else ""
        print(f"runner_speed: {minutes:.0f} min in, {len(runs)} tests done, the middle of "
              f"{len(ratios)} at {middle:.2f} times their measured cost{slowed}", flush=True)
        said += 1


def begin(args):
    model, count = processor(args.cpuinfo)
    total, steal = cpu_times(args.proc_stat)
    with open(args.stat_file, "w") as f:
        f.write(f"{total} {steal}\n")
    print(f"this runner: {model}, {count} processors")


def report(args):
    model, count = processor(args.cpuinfo)
    for path in (args.stat_file, args.ctest_log):
        if not os.path.exists(path):
            print(f"this runner: {model}, {count} processors; its tests never began "
                  f"({path} was not written)")
            return
    with open(args.stat_file) as f:
        total0, steal0 = (int(x) for x in f.read().split())
    total1, steal1 = cpu_times(args.proc_stat)
    stolen = 100.0 * (steal1 - steal0) / (total1 - total0) if total1 > total0 else 0.0

    costs = read_costs(args.costs)
    runs = read_log(args.ctest_log)
    middle, ratios = speed(costs, runs)
    failed = sorted((name, outcome, seconds) for name, (outcome, seconds) in runs.items()
                    if outcome != "passed")

    print(f"this runner: {model}, {count} processors; {stolen:.1f}% of its processor "
          f"time stolen over the tests")
    if not ratios:
        print(f"its speed: no test of {MIN_COST:.0f} s or more with a measured cost "
              f"in {args.preset}'s table, of {len(runs)} run")
    else:
        q = statistics.quantiles(ratios, n=4) if len(ratios) > 1 else [ratios[0]] * 3
        print(f"its speed: its tests took {middle:.2f} times their measured cost in the "
              f"middle, the middle half {q[0]:.2f} to {q[2]:.2f}, over {len(ratios)} of "
              f"its {len(runs)} tests")
    slowed = middle is not None and middle >= SLOWED
    if slowed:
        print(f"::warning title=A slowed runner::{args.preset}'s tests took {middle:.2f} "
              f"times their measured cost on this runner ({model}, {stolen:.1f}% stolen): "
              f"a failure here may be the runner's, not a test's")
    for name, outcome, seconds in failed:
        cost = costs.get(name)
        took = f"{seconds:.0f} s" + (f", {seconds / cost:.2f} times its {cost:.0f} s" if cost else
                                     ", no measured cost")
        if middle is None:
            print(f"{name}: {outcome} ({took}); the runner's speed is not known")
        elif slowed:
            print(f"{name}: {outcome} ({took}) on a slowed runner, its tests at "
                  f"{middle:.2f} times their cost: the runner's, before the test's")
        else:
            print(f"{name}: {outcome} ({took}) on a runner at its usual speed, its tests "
                  f"at {middle:.2f} times their cost: the test's own - a hang, if it "
                  f"timed out")


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("--proc-stat", default="/proc/stat")
    p.add_argument("--cpuinfo", default="/proc/cpuinfo")
    sub = p.add_subparsers(dest="what", required=True)
    b = sub.add_parser("begin")
    b.add_argument("stat_file")
    w = sub.add_parser("watch")
    w.add_argument("preset")
    w.add_argument("costs")
    w.add_argument("ctest_log")
    w.add_argument("--every", type=float, default=300.0)
    w.add_argument("--lines", type=int, default=None,
                   help="stop after this many lines (for the test); by default, never")
    r = sub.add_parser("report")
    r.add_argument("preset")
    r.add_argument("costs")
    r.add_argument("ctest_log")
    r.add_argument("stat_file")
    args = p.parse_args()
    {"begin": begin, "watch": watch, "report": report}[args.what](args)


if __name__ == "__main__":
    sys.exit(main())
