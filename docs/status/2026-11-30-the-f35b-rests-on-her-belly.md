### The F-35B rests on her belly, gear up, 2026-11-30

**What was wrong.** Her airframe contacts, measured from her mesh by
tools/ground.py, put her keel on a line: a nose, three belly points (the middle
one 12.8 in to port) and a tail, her wing tips 45 in above them. Set down
still she rolled on to a tip. Every airframe contact was damped critically for
a 60,000 lb aeroplane's 1,865 slugs (`ground.stiffness`), but a force at a tip
17 ft out moves only about 55 slugs of her, empty, rolling her about her
18,007 slug ft^2. That is 5.8 times critical, and at JSBSim's fixed 120 Hz
step a damping whose `c dt / m` passes 2 (here 6.4) reverses the tip's speed
each step instead of
taking it off: she was thrown 150 ft up, tumbling, and her state went to NaN.
FlightGear's JSBSim ground-reactions page sizes a spring as the weight over the
deflection, and warns that 120 Hz is slow for a stiff contact
(wiki.flightgear.org/JSBSim_GroundReactions).

**The slide test passed her anyway**: it took a single step under 1 ft/s
along the ground for rest. Rest is now under 1 ft/s along the ground and up or
down, touching, for two seconds on end.

**Seen red first.** With the test changed and her name taken off the belly
test's list, on the committed model: the slide test printed
`f35b up still moving at 180 s ... slid nan m` and failed with
`f35b's state stopped being a number`; the belly test failed with
`f35b never came to rest on her belly`.

**The fix, in tools/make_f35b.py (RESTING_ON) and tools/ground.py.** She is
given her belly's flanks either side of the keel (`ground.flanks`, measured as
the F-15C's are: 40-48 in out, 23 in below her centre of gravity), which with
her aft belly point make a tripod about 34 in either side of her centre of
gravity. Each of her airframe contacts is damped critically for the mass a
vertical force there moves (`ground.effective_mass`: 1 / (1/m + dy^2/Ixx +
dx^2/Iyy)), with the mass and the inertias both at her empty weight, as her
model carries them - the lightest loading, so the one that bounds the step -
and the worst `c dt / m` is 1.10. The spring is unchanged. Only the
F-35B uses the new damping; the other models' files do not move.
`assets/models/alignment.txt`, made by tools/align_models.py, counts her
thirteen airframe contacts where it counted nine; her offset is unchanged.

**Verification** (linux-release): she comes to rest on her belly at 1.78 ft,
her gear held up and lowered once lifted clear; slid from 180 kt she comes to
rest after 1,173 m (1,093 m at the stated friction). The wheels-up, crash,
brakes, reversers, ground-contacts check, her made-file check and every F-35B
and STOVL test pass.

**Found on the way.** Other models have airframe contacts whose `c dt / m_eff`
passes 2 at a wing tip (the C172P/C182 5.6, the Cub 5.8, the F-15C 4.5, the
F-22 4.4, the 737-300, 747-400 and PA-28 about 3.5); they rest today because
they do not lean on a tip. A plan item is added.
