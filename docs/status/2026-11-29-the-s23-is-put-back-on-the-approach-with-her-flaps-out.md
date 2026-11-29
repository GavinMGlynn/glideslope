### The S.23 is put back on the approach with her flaps out, 2026-11-29

**What was wrong.** Put back for her own turn on the approach
(`Instructor::put_back_for_her_turn`), the Short S.23 was handed over with
her flap at 0.0004, where the lesson had begun at 0.99, and #446's approach
test left her flap out of its check by name.

**Why.** Every other aeroplane's flaps are a JSBSim `<kinematic>`, which
reaches its command in one step while JSBSim is trimming (FGKinemat::Run), so
`Aircraft::initialize` runs its initial conditions in trim and the flaps
start where asked. The S.23's are wound by an electric motor: her flaps
system (`Systems/flaps.xml`, the selector added by `tools/make_short_s23.py`)
runs the motor until an `<integrator>`, `fcs/flap/pos-norm`, reaches the
lever - a minute out, a minute and a half in. An integrator moves only with
time, and RunIC stops time. On her first start the flaps were at 0 and were
wound out to 0.99 (the selector's dead band) by the seconds her trim flies to
settle her boost controls (`glideslope/trim/settle-throttle-loops`); started
again after the AI's landing had wound them in, her trim settled at once and
she kept the flaps the landing left.

**What changed.** At load, `Aircraft` finds an `<integrator>` or `<pid>` whose
output is `fcs/flap-pos-norm`, in the model or a system file it names (the
S.23's, and no other aeroplane's), and the property JSBSim ties to its start,
`<name>/initial-integrator-value` (FGPID::bind); the output line must be that
property exactly. A load throws if JSBSim has not tied it. Every `initialize`
sets it, and her flap lever, to the start's flap (the lever too because, left
out from her last flight, her motor wound a flaps-up start out to 0.015 in the
start's own steps) - before the
first RunIC, and again after `FGFCS::InitModel` where a failed trim starts
her again - so her flaps start where asked, as a kinematic's do. Found from
the model's data, not by her name. Her first approach start is now at 1.00
where it was 0.99.

**Verification.** `an_instructor_demonstrates_an_approach_and_hands_it_over`
checks the S.23's flap at the put-back as every other aeroplane's: she is put
back at flap 1.00, begun with 1.00. With the fix reverted and the exclusion
removed it fails: `short_s23 was handed over 3703.626688 m out, 688.386394 ft
up (the path 688.453898), flap 0.000357 (begun with 0.990215)`. And the reverse:
`the_short_s23_started_again_starts_with_the_flaps_asked_and_not_those_she_flew_with`
winds her flaps out in 70 s of flight (0.9902), starts her again with flaps 0
(0.0000) and again with flaps 1 (1.0000). With the fix reverted it fails:
`started with her flaps up, she has them at 0.990219`.

Tails found, in the plan: a state put back (`restore`, the prediction's
replay) does not carry the motor's integrator, so a late joiner starts her
flaps at 0; and a start resets flight-control integrators only on its
untrimmed path, so the F-22A's rate integrators and the S.23's boost-throttle
integrators begin where her last flight left them.

With the fix,
334 linux-release tests ran green before that run was stopped to free the
machine, and linux-debug runs the 30 demonstration, hand-over and S.23 tests
(`-R "an_instructor_demonstrates|short_s23|hands_over_and_takes_back"`)
green; the whole matrix is CI's.
