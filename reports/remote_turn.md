# Remote hunter turns in steps (2026-11-27)

Owner's observation: when the other hunter turns in place, the turn looks jerky, on both sides.

## Measurement
- Two instances on one PC: left = Xenos emulation, `--gbmp.decouple=false` (30 fps), right = native
  renderer, `--gbmp.nr_primary=true --gpu.driver=null --gbmp.decouple=false --gbmp.native_hz=60`.
  Logs `reports/run/turn_emu30.log`, `turn_native60.log`.
- Tool: `tools/fps/turnrate.py <pid> <game hex | log> [seconds] [csv]` - walks all actors
  ([game +0x1D910], next +596) at ~250 Hz from outside, logs every change of position +120 and
  Euler angles +132 with the frame counter [0x84475050]. Game object 0x83748C78 in both processes.
- The right hunter turned in place (short stick flicks), both processes were sampled at the same time
  (`turn3_right_self.csv`, actor F8C4F0A8 = own hunter; `turn3_left_sees.csv`, actor F90BF3F0 = the
  same hunter on the left). Position constant, only the yaw (angle 1) changes.

## Result
| | turn after one flick |
|---|---|
| Own hunter (right, 60 Hz) | smooth: -70 deg/s at once, then down every frame to -9 deg/s in ~0.35 s |
| Same hunter on the left | **steps**: about -70..-90 deg/s for 3-4 frames, then -25 deg/s for 5 frames, then **back** +6 deg/s decaying over ~1 s |

- The receiver changes the angle every frame, but at a constant speed that jumps every 3-5 frames
  (~100-170 ms at 30 fps). Inference: it extrapolates with the last angular velocity received
  (OrientData = angles + angular velocity, netcode_findings.md), and a new sample arrives about
  every 130 ms. Each new sample = a jump in speed (a visible jerk); after the last one the turn
  overshoots and slowly turns back.
- Same picture in the first run (`turn_left_sees_right.csv`): runs of constant speed 2-7 frames long.
- This is how the game itself replicates the turn (not our FPS or render code); whether the console
  looked the same is not checked.

## Body turn smoothing: tried and rejected
A render-only smoothing of the remote hunter's heading (first the angle, then the turn speed, time
constants 100-450 ms) was built and rejected by the owner: the hunter slid around while turning, and
the body turn in place is smooth in the original anyway. Reverted; the patch is not kept in the repo.

## The real jerk: aim (upper body looking up / down, left / right)
The owner clarified: the turn in place is smooth; what jerks is the aim animation.
- Remote copy = actor +4 != 0 (proxyflag.py: on the host only the other hunter has it, on a client
  nearly all actors, its own hunter 0). Ghostbuster vtable 0x820444E0.
- aimfind.py (whole object, owner vs copy, hunter standing, aiming up / down): pitch fields
  +0x68C and +0x29D0 (degrees, equal) and +0x8E34 (radians). The property table names aimHeading /
  aimPitch (CGhostbuster, sub_8226DCA8), but the offsets decoded from it hold zeros: not these.
- fieldrate.py (`aim2.csv`): on the owner the pitch changes every frame, smoothly; on the copy
  only in 106 of 450 frames (every 2-3 frames at 30 fps, ~80 ms) and is **held** in between. The
  body heading is extrapolated by the game; the aim is not.

## What was found after that
- The upper body jerk (captures/aim/aim1.mp4, frames 124-135: legs stand, torso / arms / gun
  jump) comes from two animation parameters of the Ghostbuster: aim yaw (+0x694, degrees,
  clamped +-50) and aim pitch (+0x68C); copies at +0x29D8 / +0x29D0 (memcpy). A remote copy
  changes them only when a network sample arrives (~12-18 a second) and holds them in between.
- The game sets them every frame through the animation parameter setter sub_826587A8 (controller,
  parameter, &value; clamps, stores at entry +12). Writing the fields anywhere else is overwritten
  before the pose is built. Found with tools/fps/watch.py: a hardware write watchpoint attached for
  a moment as a debugger (heldfind.py finds fields that change in held steps).
- The body heading of a remote copy is set every frame through CActorBase setOrient
  (sub_82625270, via sub_82627CE8) from the last sample extrapolated with the received turn speed.
  A turn starts at full speed (~126 deg/s) in one frame, in the original as well
  (captures/aim/aim4_zero.mp4).
- Remote copy = actor +4 != 0; Ghostbuster vtable 0x820444E0. Physical-heap guest addresses are
  read from outside at host 0x100000000 + address; objects move between matches.

## Smoothing tried and removed (owner's decision: everything as in the original)
- Aim: hook on sub_826587A8, the value replaced right after the game's write (linear from sample
  to sample, optional first-order lag). The owner saw it work; a turn animation starting from a
  lagging aim then snapped the upper body; a fast catch-up while the body turns reduced it.
- Body turn: hook on setOrient, turn speed smoothed in the simulation. Result looked strange.
- All of it was reverted (game code as at dafbdb8); the last version is not kept in the repo.

## Remote ghosts at 60 fps (2026-11-27, evening; open)

Owner: on a client at 60 fps (native, `native_hz` 60) the ghosts move in steps, "updated at 30".
Two native x1 copies on one PC (dist\gbmp), host left, client right.

- Network pauses: both copies stop sending for 0.15-0.96 s at the same moments (`gbmp-net:
  traffic/s ... max in-gap`), 9-12 % of match seconds over 200 ms, frames steady at 60, no loss
  (host out 3185 / client in 3160, Windows UDP receive errors 0). **Not a regression:** the morning
  build dafbdb8 (before AO / F8 / SMAA; `dist\bisect_dafbdb8`) gives the same (8.8-11.5 %, worst
  783 ms). Earlier logs: 0.4-3.5 % with one 30 fps copy, 4-6 % with three copies. Suspect: two
  60 fps copies on one hybrid CPU (i7-12700H, Windows background throttling of the unfocused
  window); untested: `powercfg /powerthrottling disable /path gbmp.exe`, two PCs.
- Not the engine frame counters: `--gbmp.native_hz_counters=false` (counters at 60) leaves the
  ghosts stepping.
- Polling guest memory from outside at ~1 kHz (tools/fps/ghostrate.py) doubled the pauses: don't run
  it during a match the owner judges.
- Next (agreed to continue later): measure remote copies' (actor +4 != 0, not Ghostbusters)
  position update interval on the client at a low rate, then a render-only smoothing for them in
  native_hz mode (gbmp.smooth_remote: draw between the last two received positions, ~1 update
  behind; teleports not smoothed; written before the frame and restored after, as gbmp_objects.cpp).

### Render-only smoothing of remote copies: tried and rejected (2026-11-27, evening)

- remoterate.py (client, 250 Hz, copies only): every network copy's position (+120) changes every frame
  (extrapolated by the game); a ghost flying a dash jumps 6-10 units every 100-170 ms (a new sample per
  ghost ~6-10 a second, while the connection carries ~50 packets a second each way).
- gbmp_remote.cpp (not kept; `reports/run/patches/smooth_remote_rejected.diff` + `gbmp_remote.cpp.rejected`):
  drawn position of copies (not Ghostbusters) and their attached actors moved by an offset before the
  frame, put back after: first a decaying offset, then a critically damped spring with velocity
  feed-forward, then the velocity taken from the samples. Moving only the actor did nothing (the model
  is an attached actor); with attached actors the model moved smoothly.
- **Rejected by the owner's finding:** the ghost split in two: the model moved smoothly, but a
  translucent part kept moving in steps, and that part is what has to be aimed at to capture. A
  draw-only smoothing separates the picture from the game object: wrong for gameplay.
- Next (agreed: fix the cause): make the host send ghost updates more often. To find: the game's or
  Net-Z's decision when an entity's UnreliableBuffer is sent (netcode_findings.md: DOEntity datasets
  1 EntityType, 2 ReliableBuffer, 3 UnreliableBuffer; BundlingPolicy field +0x38 = 50; receive of
  UPDATE fn 0x8232e0b0 -> 0x8231d000; static call index finds no callers - virtual calls). Plan: break
  on the UPDATE send on the host (watch.py-style hardware breakpoint, or a hook on the Net-Z send
  path once found) and log per-object send times; then see whether the game or Net-Z limits the
  rate and raise it for ghosts; check bandwidth (bundling, qBuffer 16-bit limit).

### Where the ghost update rate is decided (2026-11-27, night; in progress)

Diagnostics `--gbmp.net_update_log=true` (src/gbmp_netupdates.cpp, off by default): Net-Z UPDATE sends /
receives per duplicated object and dataset, and who asks for the updates, every 5 s (`gbmp-netupd` lines).

- Net-Z message dispatcher sub_824FAA88 (jump table 0x824FAAD8): UPDATE = type 2, receive handler
  sub_824F6C38 -> sub_824D4A78(stream, &handle, dataset). Messages are created by sub_824F69D8(proto, type);
  the UPDATE one by sub_824F6BE8, called only from sub_825366E8 (send), called from the dataset update
  sub_825378D0, called (datasets 1-3) from DOEntity's generated sub_8261C1A0 (virtual, thunk sub_8261C370),
  from Net-Z's whole-object update sub_824D06B0, from DOEntity sub_8261AC58, from the game's sub_825FA998,
  from the game entity's virtual sub_823BF7F0 (master: then sub_8243AEF8 -> sub_82439EC8 packs a 2 KB
  per-team buffer with dirty flags - scores / stats, not positions).
- Measured (two native 60 copies, one PC): the host's main DOEntity sends an UPDATE of datasets 2+3 every
  frame (55-58 a second, 17 ms apart) and it arrives (21 ms apart); a second object 1 a second. **Net-Z does
  not throttle.** Yet one ghost's position updates 6-10 a second (remoterate.py): **the game puts a ghost
  into the unreliable buffer only every few frames.**
- The client sends its own DOEntity only 24-37 times a second (gaps up to 333 ms) although it runs at 60:
  the host sees the client's hunter less often than the other way round (to look at too).
- Next: find where actors' state goes into the DOEntity unreliable buffer (per-actor net variables:
  PC build keeps CNetVar_* / C*_NetHistory, CActorBase pos/orient, CCharacter PositionData/OrientData,
  CPhysicsObject MovementData) and the rule that picks which actors go in a frame (interval, priority,
  size budget); then let ghosts in every frame or two.
- 2026-11-27, later: the per-property send policy found. sub_8261AC58 (DOEntity update) asks each
  component's properties (sub_8261A670): a property with a policy (descriptor +12 callback, +44 float, +48
  int; sub_8261C558) is sent when the policy says so. Generic policies sub_825FB4D0 / sub_825FB3A8 /
  sub_825FB2A8: if the global byte [[0x82AC5FF0] +201] is 0, every dirty property goes every frame;
  else the change must exceed the tolerance +44 (e.g. 0.017 rad, 0.010) and sub_825F91B8 caps the rate
  at +48 Hz (1/i s since the last send; ghosts' properties i = 15). Log: `gbmp-netupd: send policies`.
- Test: byte +201 set to 0 on the host at run time: the ghost's DOEntity reached the client every frame
  (60/s), **but the ghost still moved in steps** (owner). On the client the ghost's movement is applied by
  sub_821F83F0 (also sub_821EDC80): sample p + v*t from the property history (sub_8261C4E8 /
  sub_826F9D98), steering towards it (vtable +668), hard correction past a threshold (vtable +632);
  stores the prediction at +0x288 and the sample at +0x294. With the policies off, +0x288 changed every
  frame but the sample +0x294 still only ~10 a second: **the host itself updates the ghost's network
  movement value ~10 times a second** (a movement target with velocity, not the position), and the
  client recomputes its steering target only when a packet arrives.
- watch.py (debug registers) crashed the client once afterwards (EXCEPTION_SINGLE_STEP): don't use it on
  a game the owner is playing.
- Next: either the host writes the ghost's movement target every frame (find the AI / movement code that
  sets it ~10 Hz), or the client recomputes the target every frame from the last samples (option B).

### Fixed: the hard correction distance (2026-11-27, night)

- On a client, sub_821F83F0 (every frame, network copy of a flying character) steers the ghost to the
  target p + v*t of the last sample, and **puts it on the target at once when the target is farther than
  5 units** (distance squared > [0x8201CBA4] = 25.0; vtable +632). A fast ghost (dash, slime tether) trails
  its target by more than that, so it was snapped 6-10 units several times a second - the steps. Sending
  more often did not help (tested with the send policies off); predicting the target between samples
  (gbmp.ghost_predict) did not either.
- `gbmp.ghost_snap_distance` (src/gbmp_ghostmove.cpp, default 20 units): the constant is replaced during the
  call for network copies only (shared constant pool: page made writable once - the first try wrote to a
  read-only page and crashed both copies at match load - and the value put back right after). Owner:
  "похоже сработало" (two native 60 copies, client watching a tethered ghost).
- To check further: capture accuracy (the aimed part follows the game object, so it should agree), a
  ghost teleporting less than 20 units now slides instead of jumping, two PCs.

### Client-side attempts after the snap fix (2026-11-27, late night) - all off by default now

| Try | Result (owner, two native 60 copies) |
|---|---|
| snap distance 20 for copies | flight under a tether smooth ("похоже сработало"), but slams into the floor soft and the trap odd |
| snap distance 10 | steps back |
| 20 + original 5 on an abrupt velocity change | detection fired under the tether too (uneven samples): steps back |
| 20 + original 5 after a fast fall that stops (floor hit) | trap odd |
| 20 only while the sample speed <= 20 u/s | not judged |
| interpolation between the last two samples, ~1 interval behind | worse: samples arrive 1-9 a second, unevenly, so the target crawls and then speeds up |

State after this session: `gbmp.ghost_interp` (off) and `gbmp.ghost_snap_distance` (5 = original) in
src/gbmp_ghostmove.cpp; clients behave as the original. A state field for "being trapped" was not found
(tools/fps/statefind.py over 90 s: nothing clean in the ghost copies).

**Next session (agreed): the host.** The real cause is that the host writes the ghost's network movement
value rarely and unevenly (with the send policies off, packets went every frame but the value changed ~10
times a second). Find where the master writes it (the movement property of the ghost classes - descriptors
82AFECF4..82AFEE94, apply/pack callbacks 821ED6C0 / 821EDC80 / 821EE058 / 821F83F0 near the ghost movement
code; likely the AI / movement controller at ~10 Hz), write it every frame (or 30 Hz) and raise the
properties' send cap (+48 Hz) / lower the tolerance (+44) for ghosts only; measure the traffic. With frequent
even samples the client's own steering (snap at 5 units) should need no change.

### Host side: what the ghost's movement value is and when it is sent (2026-11-28)

The movement property of characters (ghosts and hunters; registered by sub_821F8CA8 through the net handler
sub_8261C658 and its setters sub_8261C440..470) has its own callbacks:

| Handler slot | Function | Role |
|---|---|---|
| value vtable 0x8201F3C0 +8 | sub_821EDE80 | capture: actor position (+120) and the physics body's velocity (sub_8269A450) into the value (actor +40068 position, +40080 velocity) |
| +12 (policy, f1 +44 = 0, +48 = -1) | sub_821EDC80 | **dead reckoning**: last sent p + v * t (t = time since that send, at actor +(10012 + index) * 4) against the actor's position; send when error^2 >= 0.01 + max(\|v_sent\|^2, \|v_now\|^2) / 900 (sub_822CFD00), i.e. error >= sqrt(0.01 + (v / 30)^2): ~0.1 unit standing, ~1 unit at 30 u/s |
| +4 | sub_821EDC60 | resets t after a send |
| +16 / +20 | sub_821EDF30 / sub_821EDFB8 | pack / unpack (six 16-bit values) |
| +0 | sub_821F83F0 | client: apply (steering, snap past 5 units) |

This policy is not one of the generic ones and ignores the global byte [[0x82AC5FF0] +201]: that is why the
earlier test with the generic policies off still saw ~10 samples a second.

Measured with `--gbmp.ghost_send_log=true` (src/gbmp_ghostmove.cpp, off by default; gbmp-ghostsend lines every
5 s), two native 60 copies, owner playing (reports/run/ghostsend_i0.log / _i1.log):

- **The host sends the ghost's real state, not an AI target**: packed position = actor position exactly
  (\|pack - pos\| max 0.000), velocity = the physics body's (15-80 u/s while flying).
- Captured and judged every frame (55-60/s), **sent 3-8 times a second** (main ghost: 5.6-7.4/s), gaps up to
  250-800 ms, sometimes 2.3 s; error held between sends up to 2-6.6 units at speed, ~0.6 at send.
- The client's own hunter goes through the same property: 4-7 sends a second while walking.

So the steps come from the host's dead-reckoning send rule: sparse samples whose error at a sharp turn is
corrected at once on the client. Next: for ghost masters let the policy say "send" every frame (or at a fixed
rate, e.g. 30 Hz) and measure traffic; the client's code stays original.

### Sending every frame + the client following the samples exactly (2026-11-28)

- `gbmp.ghost_send_hz` (host, default 0 = original): the dead-reckoning answer of sub_821EDC80 is forced to
  "send" for master ghosts (not Ghostbusters) once 1/hz of game time has passed since the last send. At 60:
  packed 47-60 a second, received by the client 45-52 a second (gaps <= 35-65 ms). **Alone it changed nothing
  visible** (owner).
- Why (per-frame CSV, `gbmp.ghost_send_log` writes reports/run/ghostmove_<pid>.csv): the host's ghost moves
  smoothly (step roughness 0.14) and up to 3.4 units a frame under a tether; the client's own steering moves the
  copy at most ~0.42 units a frame with slow acceleration, so the copy trails by 3-5 units (1084 of 7180
  frames), reaches 5 and is snapped (127 times in 2 min): a sawtooth, roughness 0.67.
- `gbmp.ghost_snap_distance=0` (client, new: snap every frame = the copy is put on the target p + v*t each
  frame) with send_hz 60: owner "есть артефакты, но да, стало лучше". Remaining artifacts: on frames where a
  new sample arrives the copy stalls (654 in 90 s) or jumps (80): the target p + v*t restarts from the new
  sample, which does not line up with the extrapolation of the previous one when samples come at the host's
  own frame rate. In that run both copies on one PC dropped to 37-48 fps (host median frame 24 ms), so
  samples came ~42 a second against the client's 60 frames.
- Next options: test on two PCs (both at 60, samples line up with frames), or smooth the placement on the
  client (copy advanced by its velocity each frame and pulled to the target with a ~30-50 ms time constant).
- `gbmp.ghost_smooth_ms` (client, default 0): before sub_821F83F0 the newest entry is rewritten to a shown point
  S moved on by the sample velocity and pulled to the real target p + v*t (tau = 40 ms; > 20 units: taken at
  once), velocity 0; with snap 0 the game places the object itself at S. Real samples counted 46-50/s.
- First try applied snap 0 / smoothing to every remote copy through sub_821F83F0: **Ghostbuster copies go
  through it too** (vtable 0x820444E0 logged on both sides): a snap every frame showed white smoke around the
  other player on both sides and the trap's light effect was missing. Restricted to non-Ghostbusters (ghost
  class seen: vtable 0x82027BC8): owner "да, ты починил".

### Network test with friends (2026-11-28, 4 players over Radmin VPN, package 1cf226d)

Defaults on: host `ghost_send_hz` 60, client `ghost_snap_distance` 0, `ghost_smooth_ms` 40. Host PlayerB, the
owner a client, ~30 min of matches.

- Owner: "Все было в порядке" (ghosts smooth on the client).
- Client log: 45-50 movement samples a second per ghost from the host (sum up to ~400/s with many ghosts);
  smoothing active all match; 264 teleports (> 20 units, taken at once) in ~28 min, i.e. spawns / warps.
- Classes smoothed besides the first ghost class 0x82027BC8: 0x8202D260 (flyer, "flyer_med.dfm"),
  0x8202BF80 ("FlyerMedium"), 0x820633D8 ("proxy_scuttler.cit"), 0x8200B310, 0x8200E290, 0x8206B9B0 - enemy
  classes (constructor strings), no artifacts reported. Ghostbusters (0x820444E0) excluded.
- Traffic per client: ~11 KB/s in, ~6 KB/s out on average, peak 25 KB/s in; 100-140 packets/s; in-match
  gaps 30-100 ms. Host (PlayerB, 3 clients): ~35 KB/s out.
- Owner's frame rate 45-59 FPS, no frames over 100 ms.
- Not about ghosts: one player (DualSense) crashed at the match's 13th minute (no log from that PC; the host
  saw its traffic stop, then a 6 s timeout) and said his character stopped after captures "as if something
  with the controls" - suspected: gamepad vibration (on by default in the launcher, off in all our tests)
  flooding the DualSense over Bluetooth; not checked. Two players not seeing each other in the first
  attempt: step5_net.md 5.4.

## Hunter aim sent every frame (2026-12-04, branch hunter-aim-rate; taken into main 2026-12-05)

Owner: the other hunter's upper body (yaw within +-50 degrees before the body-turn animation, and
pitch) moves with "less than 30 frames" in the other window (gamepad).

- Cause: the CGhostbuster property table sub_8226DCA8 gives aimHeading (+0x2BC91C) and aimPitch
  (+0x2BC920) the generic send policy sub_825FB2A8 through sub_8261C458 (handler +12 policy,
  +44 tolerance, +48 rate cap) with tolerance 0.01745 (1 degree, 0x8203A2BC) and a cap of 15 sends a
  second (sub_825F91B8; a cap <= 0 = always). Every other property in that table has cap -1. Earlier
  measurement: the copy's pitch changed ~7 times a second, ~70 ms behind (aim2.csv).
- Fix: src/gbmp_hunteraim.cpp hooks sub_8261C458 at lr 0x8226E05C (aimHeading) / 0x8226E108
  (aimPitch): cap -1, tolerance 0. Setting gbmp.hunter_aim_every_frame (default true, startup only; replaced 2026-12-05 by gbmp.hunter_aim_hz, default 30);
  log line "gbmp-hunteraim: ... cap 15 -> none".
- Owner (two native 60 copies): "стало лучше".
- Traffic (15-min match, aimnet_on_i0/_i1.log vs net_backport_i0/_i1.log of 2026-12-03, different
  matches): client out 2.3 -> 3.2 KB/s mean (~+1 KB/s), packets per second unchanged (55-61); host
  out dominated by ghosts (7-17 KB/s). No packet lost (totals equal on both sides).
- Gaps: in-match incoming gaps > 150 ms in ~1.5 % of seconds; the longest (570-690 ms) at round
  start / end; one mid-play (22:06:37) on both copies at once, both sent 37-39 packets that second,
  frames steady at 60 - the same picture as 2026-11-27 (present in dafbdb8), cause unknown.
- Open: the client still sends its object less often than the host (24-37/s measured 2026-11-27);
  the host sees the client's upper body less smoothly than the other way round.
- Release: owner decided 2026-12-05 to take it into main (cherry-picked from 9ccc78f).
