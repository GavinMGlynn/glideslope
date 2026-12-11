"""runner_speed_cases.py - tools/runner_speed.py over made-up runs.

Each case is built explicitly: a runner at its usual speed with a test that
hung, one at a third of its speed with tests cut off at their limits, time
stolen from the processor, ctest's lines in every form a shard's log has them,
a job whose tests never began, and the watch's lines while tests run. Nothing
here reads the real /proc.

    python3 runner_speed_cases.py <path to tools/runner_speed.py>
"""
import pathlib, subprocess, sys, tempfile

TOOL = sys.argv[1]
CASES = 6
ran = []
work = pathlib.Path(tempfile.mkdtemp(prefix="runner_speed_"))

(work / "cpuinfo").write_text(
    "processor\t: 0\nmodel name\t: AMD EPYC 7763 64-Core Processor\n"
    "processor\t: 1\nmodel name\t: AMD EPYC 7763 64-Core Processor\n")
# cpu user nice system idle iowait irq softirq steal guest guest_nice
(work / "stat0").write_text("cpu  100 0 100 800 0 0 0 0 0 0\ncpu0 1 1 1 1\n")
(work / "stat_steal").write_text("cpu  300 0 200 1250 0 0 0 250 40 0\n")
COSTS = work / "costs.txt"
COSTS.write_text("# a made-up table\n" + "".join(
    f"{100 + 10 * i} test_{i}\n" for i in range(10)) + "2 a_quick_one\n300 a_hanging_one\n")


def run(*args, stat="stat0"):
    r = subprocess.run([sys.executable, TOOL, "--cpuinfo", str(work / "cpuinfo"),
                        "--proc-stat", str(work / stat), *args],
                       capture_output=True, text=True, timeout=60)
    return r.returncode, r.stdout + r.stderr


def log(path, factor, hung=None, extra=""):
    lines = []
    for i in range(10):
        took = (100 + 10 * i) * factor
        lines.append(f"  {i + 1}/12 Test #{40 + i}: test_{i} {'.' * (30 - len(str(i)))}   "
                     f"Passed  {took:8.2f} sec")
    if hung:
        lines.append(f" 11/12 Test #77: a_hanging_one .....................***{hung}  900.05 sec")
    path.write_text("\n".join(lines) + "\n" + extra)


def expect(name, ok, out):
    if not ok:
        raise SystemExit(f"case '{name}' failed:\n{out}")
    ran.append(name)


# 1. At its usual speed, a test that times out is its own: a hang.
log(work / "usual.log", 1.0, hung="Timeout")
run("begin", str(work / "begun"))
rc, out = run("report", "linux-debug", str(COSTS), str(work / "usual.log"), str(work / "begun"))
expect("usual speed, one hung", rc == 0 and "1.00 times their measured cost" in out
       and "::warning" not in out
       and "a_hanging_one: timeout (900 s, 3.00 times its 300 s) on a runner at its usual "
           "speed" in out and "a hang, if it timed out" in out, out)

# 2. At a third of its speed, every test slow and some cut off: the runner's.
log(work / "slowed.log", 3.0, hung="Timeout")
rc, out = run("report", "linux-debug", str(COSTS), str(work / "slowed.log"), str(work / "begun"))
expect("slowed runner", rc == 0 and "3.00 times their measured cost" in out
       and "::warning title=A slowed runner::linux-debug's tests took 3.00 times" in out
       and "a_hanging_one: timeout (900 s, 3.00 times its 300 s) on a slowed runner" in out
       and "on a runner at its usual speed" not in out, out)

# 3. Time stolen over the tests: 250 of the 1,000 counted since begin.
(work / "begun").write_text("1000 0\n")
rc, out = run("report", "linux-debug", str(COSTS), str(work / "usual.log"), str(work / "begun"),
              stat="stat_steal")
expect("time stolen", rc == 0 and "AMD EPYC 7763 64-Core Processor, 2 processors; "
       "25.0% of its processor time stolen" in out, out)

# 4. ctest's lines as a shard's log has them: a repeat's interim line (the
#    last run counts), a crash, a skip, a test not in the table and one too
#    short to count, timestamps before them.
log(work / "forms.log", 1.0, extra=(
    "2026-12-11T09:31:49.03Z       Test #41: test_1 ..........   Passed  9999.00 sec\n"
    "2026-12-11T09:31:50.00Z  12/14 Test #41: test_1 ..........   Passed  110.00 sec\n"
    " 13/14 Test #90: a_quick_one ......***Exception: SegFault  1.20 sec\n"
    " 14/14 Test #91: never_measured ....***Failed  50.00 sec\n"
    " 15/15 Test #92: a_skipped_one ......***Skipped   0.01 sec\n"
    " 16/16 Test #93: a_disabled_one .....***Not Run (Disabled)   0.00 sec\n"
    " 17/17 Test #94: test_9 ......***Failed  Required regular expression not found. "
    "Regex=[took 3 sec]  190.00 sec\n"))
rc, out = run("report", "linux-debug", str(COSTS), str(work / "forms.log"), str(work / "begun"))
expect("every form of line", rc == 0 and "1.00 times their measured cost" in out
       and "over 10 of its 12 tests" in out
       and "a_quick_one: exception (1 s, 0.60 times its 2 s)" in out
       and "never_measured: failed (50 s, no measured cost)" in out
       and "a_skipped_one" not in out and "a_disabled_one" not in out
       and "test_9: failed (190 s, 1.00 times its 190 s)" in out, out)

# 5. A job whose tests never began says so, and does not fail its step.
rc, out = run("report", "linux-debug", str(COSTS), str(work / "absent.log"), str(work / "begun"))
expect("never began", rc == 0 and "its tests never began" in out, out)

# 6. While tests run, the watch says how fast, every so often: two lines,
#    waited for, not a time.
rc, out = run("watch", "linux-debug", str(COSTS), str(work / "slowed.log"),
              "--every", "0.05", "--lines", "2")
expect("watch", rc == 0 and out.count("tests done, the middle of 11 at 3.00 times their "
       "measured cost; a slowed runner") == 2, out)

if len(ran) != CASES:
    raise SystemExit(f"{len(ran)} of {CASES} cases ran: {ran}")
print(f"all {CASES} cases: {', '.join(ran)}")
