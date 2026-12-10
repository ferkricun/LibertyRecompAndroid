# Android native optimization baseline

## First milestone: touch input and reproducible measurements

The native map drag and virtual stick now have a single arbitration policy.
Direct gestures own the map while active; an accumulated release delta is
preserved for the current epoch. The stick remains a fallback. This still
feeds the existing retail MapX/MapY action records; it is not yet a native
world-coordinate waypoint implementation.

## Second milestone: screen-scoped frontend input

The coordinator now scopes replay to the poll epoch, current screen,
presentation revision and pause visibility. Resume takes precedence over a
tab request; a single tab request takes precedence over pan, zoom and row
acceptance. Opposite tab requests cancel. Physical controller shoulder edges
are still updated during touch navigation. Map movement coalesced into the
release event is retained, and cancelled gestures clear pending map output.
Tab selection still uses the existing relative guest navigation function.

### Lightweight regression (host, no game assets)

From the repository root:

```sh
c++ -std=c++20 -Wall -Wextra -Werror -I glue/rexglue-sdk-main/gta4-recomp/src \
  glue/rexglue-sdk-main/tests/regression/native_frontend_input_test.cpp \
  -o /tmp/native_frontend_input_test
/tmp/native_frontend_input_test
```

This also runs in the manual Android baseline checks workflow. It exercises
the pure input policies and gesture state machine, not the complete guest
runtime or Android application.

### Hardware debugging

Set `--gta4_touch_trace=true` in the existing args.txt for a short diagnostic
run only. Map replay logs include the requested signed axes, raw encoded
values before and after injection, control identity and rejected scope/user
checks. With native input tracing enabled via the existing input trace
configuration, pause-tab logs include the requested and observed screen.
Disable tracing before performance measurements. The traces do not establish
that the original game consumes the axes or transforms the map correctly.

## Third milestone: direct tabs and retail map consumer tracing

The pause overlay exposes seven directly selectable tab cells (Map, Brief,
Stats, Controls, Audio, Display, Game), backed by the retail screen allowlist
3..9. Rendering and hit testing share normalized geometry. Selection invokes
the existing guest screen-change function with a validated target rather
than synthesizing repeated shoulder presses. Labels and visual fit still
need confirmation in-game.

Reverse engineering of generated `gta4_recomp.10.cpp` identified the retail
map update routine `sub_82252488` and its two coordinate pairs at
0x82BFA358/35C and 0x82BFA360/364. It reads the MapX/MapY action records
(at control offsets 3192/3204), applies a movement scale and clamps the
position. It also interpolates zoom at 0x82BF9D94. The new tracing is
read-only: no new coordinate writes, forced guest predicates or guesses
about screen-to-world conversion are introduced.

### First device validation checkpoint

Build the native bundle and debug APK from this branch. Add
`--gta4_touch_trace=true` to the device's existing args.txt (do not
replace other settings), then restart the game. Reproduce horizontal and
vertical drags in a clear map region, pinch, drag again, use the stick
fallback, switch directly between Map and other tabs, and resume gameplay.

Capture with:

```sh
adb logcat -d -v threadtime | grep -E 'gta4-touch:|pause-tab-direct|FATAL|Fatal signal' > native-touch-validation.log
```

Expected trace stages: gesture output, map-replay requested and encoded
axes, map-consumer position/reference/zoom before and after (including
unchanged results while a pan is pending), and tab-direct requested and
observed screen. Correlate by epoch. If the gesture is emitted but the
consumer does not move, inspect the retail admission gate and encoded
axes rather than forcing a guest flag. The PIN button still uses the
retail selected position; tap-to-world waypoint placement is not yet
implemented. Disable tracing before collecting baseline performance.

## Fourth milestone: map focus without manual SELECT

The device trace from 2026-12-06 shows valid MapX/MapY encodings reaching the
retail map consumer without coordinate changes before the explicit SELECT
action (epoch 814). Later map movement updates both coordinate pairs.
Fourteen direct tab requests in the same trace reached their requested
screens. The duplicate bottom navigation and map stick are intentionally
unchanged in this milestone.

The original map consumer `sub_82252488` (generated file 10) queries
`sub_8229C4B8` before reading the axis records. If the current widget is
inactive, control flow skips the axis decode. The original widget activation
helper `sub_8229C478` (generated file 12) sets widget offsets 3109 and 3108.
The primary frontend channel stores its widget slot at 0x82BFA10C; the
three-slot object table and allocation flags are at 0x82CC7BD0 and
0x82CC7BDC. These are retail-derived addresses, not inferred from the image.

After touch navigation arbitration, the coordinator now invokes the retail
activation helper on the guest input thread for a pending pan or zoom while
the Map pause screen is admitted. It checks the input scope, controls,
pointer ownership, slot bounds, allocation flag, non-null object and active
state. It does not synthesize Accept/SELECT, alter the map coordinate pairs,
or force the consumer predicate. No activation is requested for a plain tap,
a marker action, an exit, a tab request, or an already active widget.

The standalone regression covers the decision policy and prior frontend
gestures. It does not emulate guest memory or prove that the retail state
persists through the full frame; that requires a device test.

### Block 1 hardware acceptance

With touch trace enabled and INFO logging, open the map from gameplay.
Without touching PIN, drag horizontally and vertically, then pinch.
Repeat after a tab switch and after resuming and reopening the pause menu.
A normal tap must not create a waypoint; PIN remains an explicit action.
The virtual stick is still available for comparison.

Expected diagnostic on an initially inactive map:

```text
owner=map-activation ... active=false->true ... accept=false
```

Correlate it with the subsequent map-replay and map-consumer records.
Activation alone is not a success criterion: the coordinates and visible
map must actually move in both directions. If no activation is recorded,
the widget may already be active or the request may have been rejected.
Direct tab geometry and overlay removal remain separate follow-up blocks.

### Repeatable device baseline (no root)

Build and install the same branch with the established Android build scripts.
Keep the same save, graphics settings, driver, battery state and display
refresh rate across runs. Let the game settle at the save point before
recording; keep the app in the foreground.

From the repository root, with adb on PATH and USB debugging enabled:

```sh
python3 os/android/scripts/native_baseline.py --scene save-idle --seconds 60 --out /tmp/gta4-baseline-idle
```

Use a fresh output directory for every run. Repeat at least three times per
scenario: stationary save point, repeatable driving route, and a dense scene.
For a thermal session, use the same route and a 1800-second capture. Do not
compare a capped run against an uncapped run as if they were equivalent.

The script records SurfaceFlinger actual presentation timestamps, FPS,
median/p95/max frame intervals and raw before/after memory, thermal and CPU
diagnostics. A polling gap is reported because the SurfaceFlinger history
is bounded. If the device does not expose a unique compatible surface or
valid timestamps, the capture fails instead of fabricating FPS. CPU/thermal
snapshots are not per-frame GPU/CPU timings. Some diagnostics may be
unavailable on retail devices. The raw diagnostics stay in the selected local
directory; review them before sharing.

For stage attribution use the existing frame_timeline.sh, cpu_frame.sh,
gpu_bench.sh and GPU profiling tools separately. gpu_bench.sh restarts the
game and changes settings temporarily, so run it only after the stock
baseline and record its configuration. The baseline collector does not
clear logcat, change CVars, restart the title, or modify save files.

### Touch acceptance on hardware

- Horizontal and vertical drag from blank map area, including release.
- Drag, pinch, release, then drag again.
- Stick fallback, no simultaneous stick motion during pinch.
- Marker remains explicit; a tap must not accidentally set the home marker.
- Change tabs, leave the map, and re-enter; no stuck contacts.
- Verify gameplay movement, camera and cutscene skip still work.

Pending: identify the actual map center and screen-to-world transform,
add direct waypoint placement, validate direct tab selection, measure touch latency,
and validate sustained performance on a real device. No performance target
is claimed until measurements exist.

## Unified map touch interface (blocks 2 and 3)

The optimization branch retains the map focus fix and integrates the top
navigation design. The contextual pause overlay draws one opaque top strip,
with seven stable direct retail tabs, PIN (map only) and RESUME. The map stick
and its hit target are removed; the former stick/button area belongs to the map
canvas. Native map list geometry no longer intercepts map contacts. Tap jitter
is ignored, fractional motion survives between input polls and the last motion
on release is included. A pinch cancels pending pan for that poll. Tab/resume/PIN
arbitration prevents conflicting actions.

The original widget activation helper is also checked before the retail map
consumer, subject to existing admission, scope and allocation checks. This is
focus only, not synthesized SELECT. PIN still uses the retail selected position;
direct tap-to-world waypoint placement is not claimed without recovering the
inverse map transform and validating it on hardware.

Hardware acceptance: enter Map without pressing PIN, drag horizontally and
vertically (including the former joystick area), pinch in/out, release without
continued motion, switch all seven tabs, reopen Map, and use PIN after positioning
the native cursor. Verify no duplicate navigation, unintended waypoint or movement
from a plain tap. Compare map-activation, map-replay and map-consumer traces.
Full Android compilation and device validation remain necessary.


## Device trace follow-up: direct map coordinates

The 2026-12-06 device trace confirmed activation and direct tab selection but
only three coordinate-changing pan polls. Retail controller decoding is
nonlinear and insufficient for small touch deltas. The prior header covered
only 13% of the output and left the retail title row partly visible; the new
header covers the authored divider (19.2%) with a 20% band.

The direct map path observes the original map tile/overview vertex projection
(sub_82333CD0, return addresses 0x8233A9B8 and 0x82254E10). Four same-view
world/output samples determine and verify the inverse; no fixed guessed
world/screen scale is used. Stale, degenerate or inconsistent data is rejected.
Direct drag updates the two coordinate pairs written by sub_82252488, with
retail bounds and once-per-poll arbitration. A valid single canvas tap uses
the original waypoint remove/create routines (sub_8224F9D0/sub_8224F8A8),
passing r6=0 to avoid snapping to the selected blip. Native PIN remains an
explicit cursor action. When projection is unavailable, drag uses a bounded
dead-band-compensated fallback, while a tap cannot place an inaccurate pin.

Device verification must check owner=map-projection, owner=map-direct-pan and
owner=map-direct-pin logs; their actual on-screen correspondence and native
Android build have not been established by the isolated policy regression.


## Device follow-up: horizontal alignment, waypoint gesture and menu polish

The device trace shows negative X and Y inverse bases (e.g. epoch 158:
-13645.129 and -5564.675); user validation confirms that only horizontal drag
is reversed. Align the captured projection by reflecting its X axis about the
output midpoint when the X basis is negative. Use the same aligned transform
for both drag and waypoint placement, without renormalizing the already
output-normalized vertex coordinates. This is a device-informed calibration
hypothesis, pending visual confirmation. Reject absolute pin placement if the projected center no longer matches camera
globals (allow the small authored Y offset observed in the trace). Do not discard
the relative drag scale due to a one-frame camera lag. Record normalized touch positions with waypoint logs.

PIN is removed from the header and its hit-testing. Tap the map to place or
replace a waypoint; hold still for 650 ms and release to clear it through the
original removal routine, without needing a projection. Drag and pinch never
clear a waypoint. The eight header cells keep stable geometry; a continuous
black background, larger text, amber underline and compact Resume replace the
large tab tiles. The map footer replaces the old controller prompts with a
touch gesture hint. No change to physical controller input.

Hardware verification: left/right and vertical motion, tap known streets on
both sides of the map at several zoom levels, hold to clear, confirm no marker
from drag/pinch, verify tabs and Resume. Full native build remains necessary.

## Touch map zoom sensitivity follow-up

The earlier device trace recorded levels 1->2->3->4->5 between 17:29:36.198
and 17:29:36.329 (131 ms). Touch zoom retains retail's six discrete levels
and its existing interpolation, but no longer treats rapid input events as
independent zoom requests. First notch requires 12% of the shorter output
side (previously 8%) or 25% of the finger span, whichever is greater.
Following notches require 18% of the shorter side or 25% of span. Accepted
notches are spaced by 180 ms and a single pair of contacts is limited to two
net levels from its starting point; deliberate reversal is allowed. Crossings
suppressed by the cooldown or limit are discarded rather than queued. A poll
can apply at most one notch. Lift-off does not generate zoom; implausible
spans exceeding the output diagonal are rejected. Single-finger pan, tap,
long-press clear and native controller handling remain unchanged.

Verify small pinch, deliberate large pinch, reversal, release, repeated
pinches and normal map gestures on Android. The thresholds are a UX tuning
choice, not a measurement of the current device's preferred sensitivity.

## Touch waypoint precision and native icon snapping

The 17:54 device trace contains 16 completed taps, all with matching down/up
coordinates and successful waypoint handles. It does not contain the final
rendered marker anchor, so the reported small left error cannot be measured
from that trace alone. Use a conservative tunable free-pin X correction of
0.015 of the shorter output side (gta4_touch_map_pin_offset_x); do not alter
pan/zoom, and keep Y unchanged.

Observe the native point-icon queue (sub_82332C78, callers 0x82148614,
0x821487DC and 0x82149128) after retail visibility/projection filtering.
Unlike sub_823344C8, this path is not gated on controller cursor focus.
Capture only native selectable, active entries,
keyed by bounded table slot and allocation generation. Select the nearest
current icon within 3.5% of the shorter output side, excluding the player and
existing waypoint. Check current camera, zoom, revision, allocation and native
visibility before using exact world coordinates. Otherwise place a free pin.
Use the original waypoint creation/removal API with the exact point, not the
unrelated controller cursor selection. No missions are started or game state
changed beyond the native GPS waypoint. Log map-pin-target and snapped/blip
fields for device validation. Full Android build and visual confirmation of
both free pin calibration and icon snapping remain required.

## Gameplay touch camera and vehicle entry follow-up

The contextual camera now owns every free point of the display after visible
buttons, sticks, native HUD actions and activity surfaces are resolved. Safe
insets constrain button placement only. Floating movement retains its original
down position within the visible stick, but no longer steals free gameplay
space. Button-origin gestures do not acquire camera; a separate finger can
look while movement, aim or fire is held. Camera samples are frozen per input
poll and published to the native right stick as well as the existing bounded
signed-action merge. There is no change to pause-map gestures, scoped pinch,
physical-controller routing or script activity stick semantics.

On-foot Enter remains visible outside phone/melee/modal contexts even when
the preferred-vehicle query is false. Pressing it issues the normal native Y
button; the title still decides whether and how entry is possible.

Hardware acceptance: with the contextual layout, drag on both sides and in
all four free screen quadrants; walk/steer with one finger and look with
another, then add Fire/Aim with a third. Verify horizontal and vertical
camera response on foot and in vehicles, neutral camera after release or
cancel, and no look motion from a button-origin drag. Approach parked and
occupied vehicles from different angles and check Enter invokes the normal
retail action. With trace enabled, filter logcat for owner=gameplay-camera to
compare quantized samples with published right-stick values. Verify map and
cutscene controls remain unchanged.

## Camera direction, gain and melee stability

Hardware feedback after full-screen look: the scene moved opposite the desired
finger drag in both axes and the angular response was weak. Convert ordinary
on-foot/phone/vehicle look to scene-follow polarity once before quantization
(both native stick and action replay use the same sample). Raise gameplay gain
from 12 to 36 units per logical pixel, preserve separate aim/vehicle/flight
preferences and explicit invert-Y, and ignore implausibly long (>100 ms) guest
timesteps for gameplay look only. Parachute script axes, scoped zoom and map
input keep their existing semantics.

Melee presentation retains the last positive native melee observation for 2.5
seconds, renewed on a deliberate combat-control press. Transient negative or
unknown task queries no longer immediately replace kick/block with jump/run.
Mode, player, focus, modal and weapon transitions clear the grace; actual
native combat commands and the title's action admission are unchanged.

Device acceptance: drag in all four directions with the camera at rest, then
while moving and driving. Verify gain at slow/fast swipes, aim sensitivity and
release, and compare gameplay-camera trace with the visual response. In a
fight, wait between punches and tap/hold kick and block; verify the combat
layout returns to normal after the grace and clears on a phone/menu/vehicle
transition. The 3x gain and grace duration are initial tuning values pending
hardware feedback.

## Camera tuning and removal of misleading melee buttons

Follow-up hardware feedback confirms the original camera polarity was correct.
Restore it in gameplay only, retain the existing invert-Y preference and raise
the base gameplay gain from 36 to 72 units per logical pixel (6x the initial
12-unit baseline, before clamping). The map and parachute/script camera paths
are unchanged. Native stick and signed-action replay remain consistent.

Remove the dedicated ALT/KICK/BLOCK presentation: the existing Y/X/A aliases
are ordinary context/jump/sprint buttons and did not reliably execute melee
moves on device. Keep the existing native punch and ordinary movement, aim,
jump, sprint and vehicle-entry controls. Remove the melee grace timer, since
there are no longer extra combat buttons to hold on screen. Dedicated melee
actions still exist in retail; they are not exposed as separate touch icons
until a correct, hardware-validated routing is available. Physical controller
and keyboard mappings are unchanged.

## Dedicated melee actions and half-screen floating movement

Expose kick/block during detected melee and a three-second presentation grace
using independent touch identities and the existing melee PNGs. Do not send
XInput X/A/Y or virtual keyboard keys. Freeze held contacts and sub-poll taps
per epoch and merge only the retail action records 62 (kick) and 63 (block)
using their polarity byte. Preserve stronger original input; do not synthesize
release bytes. Retail polls own release history and the game decides whether
the move is legal. Cancel on focus/mode/player/phone/weapon transitions and
trace admitted merges as owner=melee-action. ALT remains removed.

With floating movement enabled, a free Down on the movement half creates a
stick at that point; the other half owns camera. Mirror the split with the
existing left-handed preference. Visible controls and native HUD retain
priority, contacts retain their original owners across the midline, and the
fixed-stick setting remains an opt-out. Map, camera gain and direction are
unchanged. Device acceptance: move from upper/middle/lower free left points,
look on the right while moving, and test kick and held block against a real
opponent with lock-on. Check action traces if the animation does not respond.

## Native combat-group replay after device failure

Device log contained 72 late-injection traces for actions 62/63; neither move
worked. Generated retail evidence: sub_822B6560 registers the five melee
records in the control+776 group (type 6, kick mask 0x80, block 0x40 in both
schemes). sub_822B7DD0 invokes sub_828D3058 for this group at return PC
822B7E98. The group decoder reads the per-user raw word at 831C4FF8+56*user+4,
advances previous action bytes and the optional 64-entry, eight-byte-stride
history, and writes the history sample when a stronger button value wins.
sub_822B7CD8 allocates that history for the melee records. The previous
post-replay merge only wrote current, not the history. This is a concrete
incompatibility, not yet proof that it alone caused the device symptom.

Route frozen touch mask through the verified native group call, validate
its actual type/mask/record registration and restore the raw word immediately
after the retail call. Never publish global X/A, and remove the redundant
late action merge. No target/animation rule is forced. sub_823C4890 reads
aim and melee current/previous bytes and is traced separately without changing
its result; 82163CE0 is a rising-edge predicate and 822D3230 a falling-edge
predicate. The new logs distinguish native record delivery from admission.
Regression tests cover mask gating, user/epoch isolation, short tap/hold/release,
cancel and absence of late mutation. Device/build verification still required.


## Performance-first checkpoint (Galaxy Z Flip 6)

The latest melee trace delivered kick/block to the native consumer but showed
`admitted=0`; defer that issue without modifying map or gameplay touch input.
The Android SDL backend held the producer mutex across conversion, SDL submission,
logging and semaphore release. The producer also slept 500 ms after a 500 ms
WaitAny timeout. Narrow the critical sections, remove the redundant timeout sleep,
return credits for dequeued blocks even on submission failure, and keep audio
health counters per stream. These are code-level fixes, not measured FPS gains.
The default audio queue stays at 32 blocks; no low-latency mode or thermal override.

Before rebuilding, collect the old version with touch tracing disabled and ordinary
Play, not Play (Debug Log). Back up args.txt, change only relevant flags, and use
the same save, driver, graphics settings and refresh rate. After rebuilding add
`--audio_report_health=true` to args.txt for the new build only (restart required).
The collector now includes observed audio health windows and keeps missing data
explicit. These are guest producer starvation counts, not hardware underrun counts.
Run from the root:

```sh
python3 os/android/scripts/native_baseline.py --scene save-idle --seconds 60 --out /tmp/gta4-idle-before
bash os/android/scripts/cpu_frame.sh 10
bash os/android/scripts/rec_profile.sh GtaRecorder 8
```

For the new build use a fresh output directory. Repeat the same 60-second test
at least three times and compare median FPS, p95 frame time and audio reports.
Then repeat while driving. Collect CPU/GPU traces separately; profiling itself
can perturb performance. The 1000 Hz simpleperf default is intentionally lower
than the previous 4000 Hz; override SAMPLE_HZ only when needed. The host profiler
now selects llvm-addr2line with the correct executable suffix on Linux/Windows.

For GPU attribution, compare the same scene at two in-game resolution settings
(720p output then a lower supported setting) and compare system vs supported
Turnip driver separately. Keep other display settings constant and do not use
an old perf.txt as a wholesale replacement: the launcher migrates legacy flags.
If resolution makes little difference, compare shadow/reflection update rates and
CPU thread time per frame. Existing FSR1, draw-distance and density controls are
already implemented; do not add a duplicate renderer or force graphics changes
without a baseline. Test audio_maxqframes=48 separately if starvation remains;
this adds buffering/latency and is not a throughput fix.

Host tests: `python3 -m unittest discover -s os/android/scripts -p test_native_baseline.py`.
Native compilation, Android device A/B results, GPU bottleneck attribution and
sustained thermal performance remain required.

## Device profiler follow-up: recorder hot paths and Samsung surface names

The 2026-12-06 Simpleperf run recorded 4,827 GtaRecorder samples, of which
3,747 were in the native renderer; FrameGenerationMap::FindBucket accounted
for 2.90% of thread samples. The frame-constant arena header is also hot.
The existing map uses linear probing and an identity hash can cause packed
or aligned keys to collide at the starting bucket. Mix the high bits into
low bits once for both lookup and insertion; keep generation tags, exact
key equality, growth and reset semantics. Add packed-key regression coverage.
This is a targeted hypothesis, not evidence of a particular FPS gain.

The first Samsung baseline failed before collecting any frames because the
surface filter assumed a particular BLAST spelling. Accept package SurfaceView
name variants, select only a unique advancing presentation stream, and allow
an explicit layer. On failure print actual package layers instead of inventing
FPS. Save per-thread CPU, optional GPU busy and AudioFlinger snapshots as well.
If SurfaceFlinger still exposes no valid timestamps, use CPU-only profiling and
an engine timeline/Perfetto capture rather than treating UI FPS as gameplay FPS.

Before another native rebuild, use ordinary Play (no touch tracing), and try
in-game Display settings: 30 FPS, lower supported output resolution, FSR1
Balanced or Performance if available, minimum shadows, lower draw distance and
reflections. In launcher Performance test settings, compare shadows disabled
and water/environment reflection updates every 3 frames separately. These are
reversible A/B diagnostics, not default settings or visual equivalence claims.
Do not use GPU turbo or disable thermal protection. Record the actual settings.

## Samsung One UI layer-state and sustained audio starvation follow-up

The device lists RequestedLayerState wrappers rather than bare surface names.
Strip the wrapper and metadata, exclude background surfaces, and preserve the
layer ID suffix. If SurfaceFlinger still returns no advancing timestamps, keep
collecting audio, CPU, thermal, battery and frequency evidence with display FPS
explicitly null. Optional existing frame-timeline logs provide guest cadence and
renderer stage durations separately; these are not presented display FPS.
Enable the existing live diagnostic for a short capture only, then turn it off.
Do not overwrite a user's existing live_cvars.txt without backing it up.

The audio trace contains 27 reported windows with 12,574 silence blocks of
49,538 total (25.4% of reported blocks, not of all playback). The worst full
window was 803/1875 (42.8%). The AAudio stream opened normally and both guest
audio thread priority requests succeeded. Increasing silence over minutes is
consistent with sustained CPU pressure or thermal throttling, but scene changes
and other workload differences remain possible. A larger audio queue cannot
fix sustained production below playback demand. Compare cold and warmed runs
at the same fixed scene, record clocks/thermal status and isolate shadows and
reflections separately before changing renderer semantics or audio rate.

## Adaptive Android renderer and quality-preserving hot-path work

The device reported up to 42.8% missing audio blocks; sustained production
starvation is the symptom, not proof of a particular CPU/GPU or thermal cause.
Prior recorder samples identify texture preparation and frame-map lookups as
hot. Enlarge the recent prepared-binding cache from 16 to 128 entries (1 KiB
on ARM64) without changing its key, validity or invalidation rules. Avoid a
second linear probe on normal frame-map insertion while preserving duplicate
and generation semantics. Neither optimization changes selected graphics quality.

Android now has an independent adaptive 30 FPS fallback, active by default
(`gta4_android_adaptive_quality=4`; safe mode sets 0). The old `gta4_fps_guard`
was disabled in bundled args and its steps were effectively identical. New
levels are a per-frame overlay, never saved into user graphics settings:

| Level | Environment | Water | Sun shadows |
| --- | --- | --- | --- |
| 0 | manual | manual | manual |
| 1 | every 2 | manual | manual |
| 2 | every 3 | every 2 | manual |
| 3 | every 3 | every 2 | every 2 |
| 4 | every 4 | every 3 | off |

Manually lower/off settings are preserved. Each escalation needs 3 seconds
of sustained smoothed frame times over 36 ms and at least 5 seconds between
changes; level 4 requires over 45 ms at level 3. Recovery is one step after
45 seconds at or below 34.5 ms. Long pauses reset timers. Diagnostics do not
apply the adaptive pass overlay. This reuses existing pass-skipping logic;
shadow reuse can lag moving shadows, and level 4 removes sun shadows. No
change to resolution, controls, simulation, audio sample rate, or thermal
limits. Device verification of shadow pass reuse and actual FPS is necessary.
Use `--gta4_android_adaptive_quality=2` to disallow shadow changes, or 0 to opt
out. Observe `android-adaptive-quality:` logcat lines while testing.

Host regression (no game assets):
```sh
c++ -std=c++20 -Wall -Wextra -Werror -I glue/rexglue-sdk-main/src/graphics/gta4_native \\
  glue/rexglue-sdk-main/tests/regression/android_adaptive_quality_test.cpp -o /tmp/android_adaptive_quality_test
/tmp/android_adaptive_quality_test
```
Full Android build and on-device acceptance remain required.

## Follow-up: fewer recorder and background CPU costs, tighter 30 FPS guard

User reports substantially improved playability after the adaptive quality
change, with occasional sub-30 FPS. No new measured frame times are available.
Reuse the immutable pipeline snapshot's vertex-stream requirement mask (atomic
relaxed access for concurrent readers, first matching declaration element and
invalid-layout behavior preserved). The recorder no longer rebuilds a hash set
of already-deduplicated packed depth aliases just to obtain its size. Reuse the
pass classification within overlapping skip checks. None changes the graphics
settings or resource lifetimes.

The background vertex-cache optimizer rejects saturated queues before copying,
drops jobs for retired mesh ranges, and runs at nice +5 on Android. The original
index ordering remains the fallback until a reordered range becomes ready. This
reduces speculative CPU competition without removing geometry. The guard now
starts its lower steps above 34.8 ms (rather than 36), with recovery at <=33.8 ms
(rather than 34.5); keep the severe 45 ms threshold for disabling sun shadows and
all existing cooldowns. These are conservative tuning choices, not measured FPS.
Run the existing standalone android_adaptive_quality_test.cpp; also validate the
full build, map/controls, mesh streaming, shadows, and audio on device.

## Dense scenes and pursuits: ambient load and streaming congestion

User reports improved general performance but slowdowns in pursuits and crowded
areas. No new scene-specific profile; plausible combined costs are world
streaming, simulation, mesh work and draw submission. Android launch defaults
already scale the four population channels to 0.4. Under sustained load the
existing dynamic distance controller drops toward 0.80. At the original ambient
traffic/ped setter boundaries, use that factor as a pressure signal: keep the
configured scale at factor >=0.95, smoothly reduce it by at most 30% at <=0.80.
Thus 0.4 becomes at most 0.28, not a hard global population cap. Only random
traffic and ambient ped multipliers change. Scenario pedestrians, parked cars,
zero/sentinel guest values and script-spawn hooks remain unmodified. No forced
despawn. Recovery applies when the guest next requests the multiplier; actual
spawn rates and mission balance require on-device validation. Safe mode or
`--gta4_android_adaptive_population=false` disables this fallback.

Android speculative streaming lead now decreases linearly between half the
existing pending limit and the limit itself, keeping the retail margin floor
and the same deadline ordering. This should reduce congestion while driving;
may trade some earlier preload for lower pressure. The ADPF ranking ignores
nice-positive speculative threads and retries transient session creation
failures. When pinning is disabled, skip periodic thread enumeration.

Host policy test: `c++ -std=c++20 -I glue/rexglue-sdk-main/gta4-recomp/src glue/rexglue-sdk-main/tests/regression/android_dense_scene_policy_test.cpp -o /tmp/dense-scene-test && /tmp/dense-scene-test`. Full Android build and pursuit/mission acceptance remain necessary.

## Fast driving: audio scheduling and callback batching

User confirms the dense-scene changes helped, but audio still stutters while
driving quickly. The previous device trace measured guest starvation, not an
AAudio hardware underrun; no new scene-specific trace establishes attribution.

The POSIX wait-any implementation registered and unregistered every handle
even when a semaphore credit was already available. Add an immediate
first-index scan, retaining the registered recheck for races and the existing
wait-all behavior. This removes repeated waiter bookkeeping on ready waits
without polling. An alertable audio wait returning a user callback previously
fell into the 500 ms fallback sleep; retry immediately after dispatch. SDL
now consumes up to four already-queued guest blocks per submission, preserving
FIFO, sample rate, channel conversion, mute, and exact credit accounting.
An empty queue still emits a single silence block and rechecks; no extra
latency or buffering is configured. If SDL rejects a batch, up to four
dequeued blocks are discarded and their credits returned, rather than one.
The first-submit diagnostic counter is atomic.

These are runtime changes, not demonstrated FPS or underrun improvements.
Test fast driving, radio, speech, pause/resume, background/foreground and
missions on Android. Keep quality and the 32-block queue unchanged for A/B.
Compare existing audio health reports, CPU frame capture and audio handoff
trace if needed; do not enable verbose touch traces during benchmarking.
The wait-any change is shared by POSIX hosts and needs threading regression
coverage and an Android build.

## XMA resident packet fast path

The existing ARM64 PCM conversion is already vectorized. For ordinary frames
contained in one XMA packet, avoid clearing the two-packet scratch buffer,
copying an entire 2044-byte packet, and clearing the entire FFmpeg packet
buffer. Copy only the frame's occupied bytes, mask its boundary bits, and
zero the exact FFmpeg-required padding. Retain the previous split-frame
assembly and cursor/loop logic. Allocate 64 additional bytes for decoder
padding and assert against the bundled FFmpeg requirement. Successful PCM
conversion overwrites every sample subsequently exposed to the guest, so
remove the redundant full PCM scratch clear on every decode (stream reset
still clears buffers). No change to codec, PCM conversion, rate, channels,
voice count or timing policy.

Host isolated test (bitwise comparison against a per-bit reference, dirty
buffer reuse, packet ends, invalid bounds and padding):
```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -I glue/rexglue-sdk-main/src/audio \
  glue/rexglue-sdk-main/tests/regression/xma_packet_copy_test.cpp \
  -o /tmp/xma_packet_copy_test && /tmp/xma_packet_copy_test
```
The isolated test passed on the host; native FFmpeg integration, split-frame
and real audio playback still require Android build/device validation.
This is a memory traffic reduction, not a demonstrated FPS gain.

## Descriptor working-set admission fast path

The indexed Vulkan working-set planner used to probe every image and sampler
identity once to count missing bindings, then again when assigning them.
Skip the preliminary probes whenever free capacity covers all stages, or
covers the number of non-null stages. Only a nearly full page requires exact
unique-missing counting, which can stop on the first excess entry. Identity
zero is already mapped to the reserved null slot and never needs a lookup.
This preserves page selection, insertion order, all non-null identity
comparisons, previous assignments, and frame-fence ownership. It does not
change descriptor limits, Vulkan state, shaders, or graphics options.
Added regression coverage for roomy, sparse, duplicate, full and rollover
pages plus frame retirement. Full runtime tests and device measurements
are still required. Savings depend on the actual indexed path and draw mix.

## SDL steady-state allocation removal and audio deadline attribution

Further device feedback: improved game performance, intermittent stutter and
audio cuts persist. Do not change quality, sample rate, channel conversion or
the configured queue depth. Preallocate the configured (1-64) frame pool
before playback; a fixed pointer FIFO and reserved free list avoid deque
block churn and heap allocation for normal credit-backed submissions.
Keep overflow FIFO and on-demand allocation as exceptional fallbacks.
Release credits immediately after copying converted PCM into private callback
scratch, allowing the mixer to run while SDL accepts the batch. Preserve
FIFO, pause/flush, mute and exact credit accounting even on SDL failure.
Move queue-depth profiling outside the queue lock. Empty XMA kicks no longer
wake the decoder. No threading semantics of nonempty XMA kicks change.

Host isolated FIFO test passed 200,000 randomized operations against deque,
including overflow and wraparound, with ASan/UBSan:
```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -I glue/rexglue-sdk-main/include \
  glue/rexglue-sdk-main/tests/regression/audio_frame_fifo_test.cpp \
  -o /tmp/audio_frame_fifo_test && /tmp/audio_frame_fifo_test
```
Full native build, SDL integration, and device playback are unverified.
For short device diagnosis add --audio_report_health=true and
--audio_report_mixer_timing=true to existing args, restart, drive for 60-90 s.
Capture audio:, audio-mixer:, audio-xma:, audio-priority and AAudio lines.
Mixer mean/max/slow callback counts, dispatch global lock acquisition maximum,
and per-issuing-thread synchronous XMA kick times are diagnostic only, not
hardware underrun counters. Disable timing after capture.
If short bursts alone persist, separately A/B audio_maxqframes=40 against 32
(roughly +43 ms of maximum guest buffering); this is not a throughput fix.

## Indexed persistent geometry allocation during high-speed streaming

Further user feedback: audio improved, but fast driving still causes frame
hitches. Native persistent vertex/index buffer Reserve previously traversed
every backing block and free range for each new mesh. Maintain a size-ordered
index of (range size, block ID, offset); lower_bound returns exactly the old
best-fit/tie-break choice. Retain offset-ordered per-block ranges for
coalescing. Update the index on split, commit, cancel, release, merge and trim.
No change to geometry, GPU fences, allocation alignment, block retention,
resource lifetimes, or graphics settings. This exchanges a linear global
search for logarithmic lookup plus local vector mutation, with extra index
storage and maintenance on free-range changes. Actual impact depends on
fragmentation and allocation rate; no new driving profile or FPS measurement.

Standalone regression compares allocation decisions, cancellation, release,
trimming and accounting against a bitmap reference across 80,000 operations:
```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/src/graphics/gta4_native/native_buffer_arena.cpp \
  glue/rexglue-sdk-main/tests/regression/native_buffer_arena_index_test.cpp \
  -o /tmp/native_buffer_arena_index_test && /tmp/native_buffer_arena_index_test
```
Full runtime build and hardware verification remain required.

Follow-up benchmark showed that unconditional indexing adds overhead for small
arenas. Use the original scan below 128 free ranges, build the index at that
threshold, and disable it at 64 or fewer ranges to avoid frequent switching.
The index is updated only while active; the free-range count is always
maintained. These thresholds are based on synthetic host results, not device
profiles. The 80,000-operation regression was compiled and passed with
AddressSanitizer and UndefinedBehaviorSanitizer for both index versions.
A separate host microbenchmark (100,000 operations, 16 MiB logical block size,
3 repetitions per workload, -O3 -DNDEBUG, no GPU allocations) compares the
original 8614f60 source to the hybrid implementation:

| Active target | Peak blocks | Original median ms | Hybrid median ms |
| --- | ---: | ---: | ---: |
| 128 | 3 | 16.220 | 15.765 |
| 2000 | 19 | 48.954 | 38.173 |
| 6000 | 51 | 104.595 | 51.273 |

Checksums of allocation choices, final free bytes, peak block counts and
active counts matched in every run. This is CPU allocator time only; it is
not an FPS benchmark or evidence of those gains on Snapdragon.

```sh
c++ -std=c++20 -O3 -DNDEBUG \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/src/graphics/gta4_native/native_buffer_arena.cpp \
  glue/rexglue-sdk-main/tests/regression/native_buffer_arena_benchmark.cpp \
  -o /tmp/native_buffer_arena_bench
for n in 128 2000 6000; do /tmp/native_buffer_arena_bench "$n"; done
```

## Samsung CPU profiling without a display surface

Device feedback after indexed geometry allocation: improved, but driving
still hitches. The old cpu_frame.sh rejected the parent SurfaceView, its BLAST
child and the background layer as ambiguous. Replace its surface handling
with the existing native_baseline candidate normalization and advancing
timestamp check. Do not clear SurfaceFlinger history. Continue with timed
thread CPU deltas and process/system fault counters if no unique surface
advances. Parse /proc stat comm safely, reject recycled TIDs, report actual
device CLK_TCK or raw ticks/s if unavailable. System swap counters include
other apps; total occupied zRAM alone is not evidence of game page stalls.

Run during fast driving, not while stopped:
```sh
bash os/android/scripts/cpu_frame.sh 15
python3 -m unittest discover -s os/android/scripts -p test_cpu_frame.py
```
No APK rebuild needed. Device verification and unit test execution pending.

## Profile-driven VMX and queue protection changes

Driving Simpleperf profile: 31,496 samples, including 13,100 libmain and
8,863 native renderer samples. The leading libmain function was
sub_829321A0 (764 samples); SIMD shuffle, load and multiply helpers had
1,358 samples combined. The generated aligned VMX memory instructions use
VectorMaskL via an aligned load; the previously mutable table forces a
runtime load/mask sequence even for the fixed first row. All four immutable
mask/shift tables now have explicit 16-byte alignment and constexpr storage.
No byte values or guest memory access ordering changed. ARM64 vperm uses
two-input NEON TBL with indices (control & 31) XOR 15. Bit 4 selects the
second vector and the low nibble is reversed; upper bits do not matter.
Preserve the portable SIMDe path on other architectures. A freestanding
Clang 17 ARM64 assembly experiment confirmed that a constant reversal mask
removes the runtime mask AND and that the direct permutation emits TBL with
two table registers. This is not a full Android build or device benchmark.

Queue texture protection previously counted each sampler occurrence even
when the same texture generation was repeated within a command. Store unique
nonzero generations, with a 64-bit fingerprint and exact equality check on
collisions. When more than 16 unique generations appear, both Retain and
Release still perform the original full traversal. Packed depth sources and
implicit pass inputs remain protected; no shared ownership or GPU fence
semantics change. The queue's reference count now represents one logical
reference per command on the compact path. The standalone regression covers
100,000 lists, duplicates, zero generations, hash collisions, capacity
overflow, overlapping commands, and balanced protection. A local standalone
test of the deduplication algorithm and all 256 VMX control bytes passed
ASan/UBSan; the integrated regression source and full device build still
require execution. The profile alone does not distinguish individual callers
of shared_ptr release or every shuffle; no FPS gain is claimed.

## Native sub_829321A0 audio filter

The driving symbol profile showed 764 self samples in this function
(5.83% of libmain, 2.43% of the 31,496 process samples), plus separately
attributed helpers. It implements two independently enabled pairs of
cascaded filters over 256 in-place samples. Keep the original coefficient
update, guest calls, history sanitization, epilogue and no-filter path.
Specialize only its 32 x eight-sample loop. The native kernel retains the
original first-sample register schedule, subsequent identical instruction
sequences, double FMA followed by float rounding, scalar FPSCR mode, all
14 FP scratch results, sample access ordering and the final r10/r11 values.
Cache private guest stack words locally and write only enabled history slots.
No change to sampling rate, filter coefficients, audio or graphics quality.

The generated source remains untouched in the repository. CMake produces a
checked copy of gta4_recomp.74.cpp; the transform checks the complete reviewed
function's length and FNV-1a fingerprint. A changed translation unit/function
falls back to the original. Runtime `--gta4_native_audio_filter=false` disables
the specialization, as does configuring with
`-DLIBERTY_ANDROID_NATIVE_AUDIO_FILTER=OFF`. Unsafe stack/sample ranges,
overlap, MMIO, alias boundaries and unexpected loop counts use the unchanged
guest loop. Existing PGO profiles may need regeneration after source changes.

Validation on x86-64 with Clang: 20,000 blocks (5,120,000 samples) compared
against the exact unmodified generated loop (extracted from the reviewed
source, comments removed only), with all four flag combinations, stable
randomized coefficient/history values, signed zeros, and subnormal values.
Complete guest memory and 14 scratch FP registers plus loop GPRs matched
bit-for-bit. ASan/UBSan passed. Separate independent recurrence comparison
also passed 20,000 blocks. Host-only benchmark with -O3 -march=native,
100,000 blocks per mode including test state setup; checksums identical:

| Mode | Original ms | Native ms |
| --- | ---: | ---: |
| A only | 470.744 | 223.550 |
| B only | 470.913 | 227.227 |
| A and B | 525.396 | 504.648 |

These are one synthetic host run, not device measurements; mode distribution
on the phone and ARM64 timing are unknown. Full runtime integration, unusual
non-finite FP values/payloads, ARM64 FP control behavior and gameplay still
require validation. No new FPS claim.

Reproduce the direct comparison from repository root (requires the reviewed
generated source):

```sh
mkdir -p /tmp/gta4-filter-test
python3 glue/rexglue-sdk-main/gta4-recomp/tools/prepare_native_audio_filter.py \
  glue/rexglue-sdk-main/gta4-recomp/generated/gta4_recomp.74.cpp \
  --reference /tmp/gta4-filter-test/audio_filter_reference.inc
clang++ -std=c++20 -O2 -ffp-contract=off -Wall -Wextra -Werror \
  -fsanitize=address,undefined -I /tmp/gta4-filter-test \
  -I glue/rexglue-sdk-main/gta4-recomp/src \
  glue/rexglue-sdk-main/tests/regression/native_audio_filter_test.cpp \
  -o /tmp/gta4-filter-test/test
/tmp/gta4-filter-test/test
```

## PGO workflow and LZX dictionary copies

PGO is opt-in, using the existing libmain/renderer instrumentation rather than
the previous Simpleperf sample report (not a compiler instrumentation profile).
The normal build now explicitly clears LIBERTY_ANDROID_PGO in the CMake cache.
Recording uses atomic counters and publishes a complete per-library/PID
cumulative snapshot by rename once a minute. The collection script rejects
missing pairs, empty inputs and commit/NDK/build-type mismatches, and merges
with the same NDK's llvm-profdata. Run from repository root:

```sh
bash os/android/scripts/pgo.sh record-build 2
bash os/android/scripts/build_apk.sh debug
bash os/android/scripts/install.sh
# With the game stopped:
bash os/android/scripts/pgo.sh reset
# Launch and play representative scenes (driving, pursuit, dense streets).
# Wait for successful snapshot messages in the device log.
adb logcat -d -s LibertyRecomp | grep 'pgo:'
bash os/android/scripts/pgo.sh collect
bash os/android/scripts/pgo.sh build 2
bash os/android/scripts/build_apk.sh debug
bash os/android/scripts/install.sh
```

Ordinary build_native_bundle.sh 2 turns instrumentation and profile-use off.
The recording APK is slower; compare normal versus optimized builds, not
instrumented versus optimized. PGO requires real device data; no profile or
speedup is fabricated. Identity checks verify the local session, not APK
installation provenance or source changes outside the tracked commit.

LZX: the linked cabextract decoder is in a nested submodule. CMake applies a
unique-anchor replacement to the nonwrapping dictionary match-copy loop in
a build-only source. Short matches retain the scalar loop. Long disjoint
matches use memcpy; distance-one uses memset; overlapping repetitions seed
one period then copy the initialized prefix in disjoint chunks. Wrapping
matches, bit/Huffman decoding, dictionary lifetime, bounds checks, XMem
padding and error handling are unchanged. No submodule modification.
LIBERTY_ANDROID_FAST_LZX_MATCH=OFF disables the transformation.
Standalone C helper: 100,000 comparisons against the original forward-byte
loop, including zero distance, overlap, short and long lengths, and whole
buffer comparison, passed ASan/UBSan on x86-64. Full linked decoder and
Android integration have not been exercised. The 24-byte cutoff is a
conservative implementation choice, not device-tuned.

```sh
cc -std=c11 -O2 -fsanitize=address,undefined \
  -I glue/rexglue-sdk-main/src/system \
  glue/rexglue-sdk-main/tests/regression/lzx_match_copy_test.c \
  -o /tmp/lzx_match_copy_test && /tmp/lzx_match_copy_test
```

## Post-PGO: guest spinlock contention and command pool capacity

Device log from the PGO test on the Z Flip 6: the GPU ceiling reached 231 MHz
and the two faster CPU groups reached 844.8/902.4 MHz; thermal headroom reached
0.99. The spinlock diagnostics reached 275,744 retry rounds in five seconds
for the worker starting at 82849940 (context callback 82902728) and the other
thread starts at 821909D0. These are retry rounds, not CPU time or proof of a
specific lock owner. SDL reported a peak 906/1879 silence blocks in a reported
window; this is guest starvation, not a hardware underrun. No presented-frame
capture or matched baseline establishes the FPS gain from PGO.

The original guest spinlock slow path attempted CAS even after observing a
held word. Use a read-before-CAS path and batch diagnostic increments every
64 retries and on successful acquisition. Preserve the owner word, acquire
CAS, release store, IRQL transitions and initial spin budget. After the
original spin budget and eight scheduler yields on a held lock, Android
requests a 25 microsecond host sleep; it can oversleep under scheduling
pressure. The fallback is bounded in requested duration, not a lock timeout
or fairness guarantee. Set --kernel_spinlock_backoff_us=0 to disable sleeping
without removing read-before-CAS. Non-Android defaults to zero. Validate
missions, streaming, audio, save/load and pause/resume, as well as frametime
and thermal behavior, before making claims about sustained performance.

Command-pool pointer arrays now reserve capacity for all slots before
publishing another slab (geometric growth). Either array may become the
shared retirement array after swap, so this prevents allocation under the
retirement mutex and avoids publishing a slab before pointer reservation
succeeds. The memory_resource allocation contract now describes the full
Slot instead of only T; the prior object-size mismatch was exposed by
UBSan on a standalone pool test. RecycleInPlace's intended 1024-byte
per-buffer retention limit now actually drops larger capacities, rather
than assigning an empty initializer list (which may preserve capacity).
This can trade reallocation of unusually large buffers for lower retained
memory. No resource lifetime, graphics settings, simulation or audio format
changes.

Standalone tests (host, C++20, no Android runtime):
```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror -pthread \
  -I glue/rexglue-sdk-main/src/kernel/xboxkrnl \
  glue/rexglue-sdk-main/tests/regression/guest_spinlock_wait_test.cpp -o /tmp/spin-test
/tmp/spin-test
c++ -std=c++20 -O2 -Wall -Wextra -Werror -pthread \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_command_pool_capacity_test.cpp -o /tmp/pool-test
/tmp/pool-test
```
The isolated spin helper and a local reconstruction of the relevant pool class
passed host tests and ASan/UBSan (strict recovery disabled after the allocation
size fix). Full source-tree builds, actual Android scheduling and device
benchmarks have not been executed. Re-run both regressions against the
repository headers. The previous profile identity is tied to the previous
commit; do not bypass the PGO identity check. Use an ordinary build for the
next development iteration or record a new matching profile.

## Remove development diagnostics from the normal Android hot path

In the supplied PGO runtime log, from 23:28:02 onwards there were 661
disabled shadow-trace heartbeats, 64 draw-census reports, 436 virtual
resource reports and 36 pipeline telemetry windows. The shadow heartbeat
was incremented on every shadow-trace check even when the trace CVar was
zero (one log per 16,384 checks, implying roughly 10.8 million checks
during this excerpt). Skip the heartbeat RMW and formatting when the
trace is disabled; still reset the trace state on disable and preserve
explicit trace sessions. No shadow rendering changes.

The Android draw census was walking every pending draw and constructing
a formatted string/map key every three seconds, including ordinary play.
Make that expensive diagnostic opt-in via --gta4_native_draw_census=true,
or enable native trace. The frequent virtual resource unlock message is
also gated by native trace on Android; dirty-resource bookkeeping is
unchanged and desktop logging is unchanged.

The pipeline reports exchanged all 149,632 entries across the source-line
and split-reason counters every 120 frames (40,000 + 40,000 + 65,536 +
4,096). Most are zero. Read each slot first, exchange only a nonzero
counter, and use relaxed atomic increments and exchanges because the
counters do not synchronize GPU resources. An increment racing a read of
zero is retained for the next report. The report is still an approximate
concurrent window, not a synchronized snapshot. Preserve all driver
calls and the remaining pipeline, audio, thermal and frame telemetry.

The existing native sub_82199BC8 ramped-mix hook was inspected: the
supplied profile has nonzero counters for sub_82199BC8 and zero counters
for __imp__sub_82199BC8. Do not add a duplicate substitution. Native audio
quality and mixer math are unchanged in this iteration.

Host regression: the standalone helper preserved all 400,000 concurrent
increments and passed strict ASan/UBSan.
```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror -pthread \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_diagnostic_counters_test.cpp -o /tmp/diag-test
/tmp/diag-test
```
Android runtime build and on-device performance remain unverified.

## Post-PGO: reuse mesh scratch and asynchronous retirement arrays

The supplied driving PGO has active 16-bit vertex-cache optimization counters
(the 32-bit specialization has zero counts in this capture). These are
execution counts, not CPU timings. The background optimizer allocated eight
temporary vectors per eligible range. Keep seven private vectors in the
worker across jobs and reuse the remaining-count vector for CSR fill cursors.
The score calculation, comparison/tie order, emitted triangles, winding,
duplicate-index treatment and fallback remain the same. All live scratch
elements are initialized or overwritten on every run. Retain at most 8 MiB
of scratch capacity between jobs; this is not a limit on an individual job.
Guard index-count and dense vertex-span arithmetic against overflow. The
producer now copies source indices directly into a vector rather than
zero-filling and then copying. Failed reorder output releases its capacity.
Original indices remain the rendering fallback until the reordered range is
published. No mesh eligibility, geometry, population or graphics setting
changes.

The async command retirer used TakeAll() to allocate another owner-vector
for every frame. Return one empty retired vector (at most 65,536 owner
slots) to the caller for reuse. Swap only the owner arrays; no per-command
moves, ownership/order changes or GPU synchronization changes. Reserve a
replacement before swapping if the retirer has not returned one or it is
too small. Keep the old batch-based API. The extra spare is bounded; this
does not impose backpressure on the existing retirement queue.

Local standalone reconstructions: 1,400 differential cases (16/32-bit,
fresh original fill vector versus reused remaining-count scratch), triangle
multisets, overflow rejection and memory trim passed with strict ASan/UBSan.
A reconstructed producer/retirer FIFO test passed 500 varying-size batches
and strict ASan/UBSan. These are not full-repository build results. The
checked-in regression tests exercise the actual headers and must also be
run. No device FPS improvement is claimed.

```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror -pthread \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_vertex_cache_scratch_test.cpp \
  -o /tmp/vertex-scratch-test && /tmp/vertex-scratch-test
c++ -std=c++20 -O2 -Wall -Wextra -Werror -pthread \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_command_retirement_reuse_test.cpp \
  -o /tmp/retirement-reuse-test && /tmp/retirement-reuse-test
```

The existing ARM64 stereo audio conversion already uses NEON; producer
starvation is the observed issue, so no mixer math or buffering change.
Existing command batching and adaptive population/streaming policies are
left intact. Do not change ADPF targets or thermal quality settings before
a comparable device run; the earlier reported thermal limits do not isolate
the benefit of any new power policy.

## Hot resampler gather and cached draw replay

User reports the preceding three commits work and are considerably smoother,
but fast pursuits still drop frames and stall audio. No new timed profile
exists for those commits. The earlier driving PGO includes very high activity
in the generated sub_821B0310, whose inner loop gathers eight pairs of PCM16
samples from a fixed-point phase accumulator via LVLX + VSLDOI. Replace just
this gather in an Android build copy. Validate the complete reviewed guest
function by length and fingerprint before transformation; retain the original
loop for every unsupported address group. On normal aligned RAM, compute
the same eight addresses and directly load the two big-endian halfwords per
iteration into their final reversed lanes. Preserve the 64-bit phase and
last address, r10 and local CR6 result, and the original next/current read
order. v9 is overwritten immediately by the original unpack; old v10/v12
are completely shifted out after eight iterations. Do not change the
floating-point interpolation, gain, rate, sample count, phase-update order,
or subsequent guest code. The change is default-on on Android; disable via
LIBERTY_ANDROID_NATIVE_SAMPLE_GATHER=OFF in CMake. Odd pointers, window
crossings, MMIO and non-RAM domains use the exact original generated path.

Cached native commands formerly heap-allocated a mutable command copy every
replay. Use 512 bytes of local inline storage with an exact heap fallback.
Each replay still owns its independent copy (including nested replays);
the immutable cached source is unchanged. The existing replay scope already
temporarily substitutes disjoint device-state regions. Avoid backing up and
rewriting a region that is byte-identical to the immutable snapshot, and
avoid restoring a region whose bytes have not changed. Preserve the original
dirty-group calculations against the true pre-replay bytes, including
mutations during replay, and keep the full dirty mask at command submission.
The snapshot is held by the enclosing cached command for the entire scope;
the same device-state ownership assumption as the original temporary
overwrite applies. For shader constants use the existing changed-group
comparison to avoid a second full scan. Do not alter GPU synchronization,
command order or graphics quality. Disabled native trace guards now short
circuit before the graphics ABI lookup.

Standalone host tests (C++20, strict ASan/UBSan): 100,000 sample gather
cases against a byte-level model of LVLX/VSLDOI, including address fallbacks,
phase wrapping, exact output lanes and read order; 8,000 replay-state
cases including mutations within the scope and inline/heap/nested command
copies. The actual generated function fingerprint was checked against the
remote source. Neither an integrated Android build nor an ARM64 performance
benchmark has been run. The tests establish equivalence of the helper
operations, not whole-game equivalence or a measured FPS gain.

```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/gta4-recomp/src \
  glue/rexglue-sdk-main/tests/regression/native_audio_sample_gather_test.cpp \
  -o /tmp/audio-gather-test && /tmp/audio-gather-test
c++ -std=c++20 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/gta4-recomp/src \
  glue/rexglue-sdk-main/tests/regression/native_replay_storage_test.cpp \
  -o /tmp/replay-storage-test && /tmp/replay-storage-test
```

## Native compressor peak window (sub_82934F00)

The supplied older PGO profile has 1,200,552,500 aggregate instrumented
block counts in the original sub_82934F00. These counts do not measure CPU
time and include branches outside the optimized path. In the reviewed
first compressor branch, each channel processes 256 samples; the peak
search repeatedly loads the preceding 20 magnitudes plus the current
sample. The source has separate 80-byte history and 1024-byte input
regions, and writes a 1024-byte scratch region at 0x831CC480 while holding
the original audio critical section.

Compute the first 255 peaks with a monotonic queue over the history and
input (275 input words), instead of 5,100 repeated predecessor loads.
The existing loop still reads the current and delayed sample for its
original gain logic. Leave the last search unmodified to retain the final
guest scratch registers and CR/XER, and leave gain, envelope, coefficients,
floating-point rounding, history copy, sample count and lock semantics
unchanged. The precomputation assumes the input/history are stable under
the existing audio critical section. Guard virtual address ranges, channel
layout and disjoint scratch; physical aliases, unusual addresses,
exceptional floating-point magnitudes (NaN, infinity and tiny nonzero
values) use the original loop. These conservative guards may lower
coverage. No audio stream format or quality changes.

Android-only build-copy transformation with a full source fingerprint.
It chains after the existing native filter on the same generated TU;
either option can be disabled independently. Use
LIBERTY_ANDROID_NATIVE_AUDIO_PEAK=OFF to disable this optimization.
No generated source files are modified in the repository.

Host C++20 differential regression: 10,000 windows, 2,550,000 peak
results compared bitwise against the original ordered fsubs/fsel scan;
random, ascending, descending, sparse spikes, duplicate and boundary
magnitudes, invalid inputs and address guard tests passed. Strict
ASan/UBSan passed. This tests the actual standalone header; integrated
Android compilation, branch coverage and sustained FPS/audio on the
device remain unverified. The fingerprint and insertion anchors were
checked against the remote original source.

```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/gta4-recomp/src \
  glue/rexglue-sdk-main/tests/regression/native_audio_peak_window_test.cpp \
  -o /tmp/peak-window-test && /tmp/peak-window-test
```

## Native aligned memory-copy prefix (sub_82A11940)

The older PGO profile has 501,846,691 aggregate instrumented block
counts in the generated copy routine; those counts include unoptimized
paths and are not elapsed CPU time. The reviewed 128-byte aligned loop
contains guest VMX loads/stores and redundant destination cache-line
zeroing before the destination is overwritten. Use native std::memcpy
for all but the last complete block when the destination is 128-byte
aligned, source is 16-byte aligned, remaining size is at least 256, and
both entire remaining regions are disjoint normal virtual RAM. Retain
the original alignment prologue, short/unaligned paths and tail. The last
full original iteration reconstructs the VMX temporaries; update the
source/destination/count registers and r4 exactly as skipped iterations
would. The original pre-loop work is unchanged. For overlapping or
physical-alias ranges, wrapping addresses and unusual alignment, keep
the original generated code. This uses ordinary memcpy ownership
assumptions, not a synchronization primitive.

Android build-copy only, reviewed function fingerprint checked. Disable
with LIBERTY_ANDROID_NATIVE_BULK_COPY=OFF. The 5,000 host differential
cases compare the actual standalone prefix helper with a model of the
aligned guest loop including its destination zeroing, high register bits,
full memory and the scalar end state. Address and boundary checks and
strict ASan/UBSan pass. The actual generated function fingerprint and
insertion anchor were verified against the repository. Full Android
compilation, actual fallback/fast-path coverage and frame timing remain
unverified. No device speedup is claimed.

```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/gta4-recomp/src \
  glue/rexglue-sdk-main/tests/regression/native_copy_prefix_test.cpp \
  -o /tmp/native-copy-prefix-test && /tmp/native-copy-prefix-test
```

## Native reverb and geometry hot math

Older driving PGO counts (not timings): sub_82935BD0 1,241,985,570;
sub_822A22C0 440,658,532. The reverb inner loop computes four independent
four-lane dot products and advances circular-buffer indices. The pinned
SIMDe submodule 71fd833d9666141edcd1d3c109a80e228303d8d7 implements the
A64 dot as vmulq_f32 and vaddvq_f32. Batch the same four reductions using
three FADDP vector instructions, preserve all four splatted result
registers, the sum, subsequent permutes, stores and FP mode. Do not
change gain, feedback, delay lengths or the original floating point
multiply/add schedule. A64-only with the same SIMDe backend; otherwise
use original dot code. The two ring quotients now avoid hardware division
when the unsigned numerator is below the divisor or wraps once; any
other quotient uses the original division and zero behavior. The
original trap, multiplication, subtraction and guest store are retained.

sub_822A22C0 queries planes stored in 256-byte records (224 bytes of plane
data, 14 maximum before metadata). Batch four consecutive plane tests
with NEON using the same byte reversal, product mask, pairwise reduction,
subtraction and ordered comparison. Skip a batch only when none of its
planes satisfies the original greater-than condition, never skip the
last plane, and keep the original early-exit loop for all hits and
ineligible addresses/counts. This reads ahead up to four planes within the
declared normal virtual RAM record; it assumes the query's plane array
is stable, as the original query does. It does not reduce plane counts,
alter thresholds, or remove geometry. Batching can be less beneficial
if early hits are common.

Both changes operate on generated build copies with checked whole-function
fingerprints and independently selectable CMake options:
LIBERTY_ANDROID_NATIVE_REVERB and LIBERTY_ANDROID_NATIVE_PLANES. The reverb
transformation chains after the existing filter and peak transformations
of TU 74. The tracked original generated files are not modified.

Actual standalone helper and test compiled and ran on x86-64:
1,000,000 random unsigned quotient comparisons plus all small offsets
up to three ring lengths and edge cases; address guard tests; strict
ASan/UBSan passed. Clang 17 cross-compiled the actual helper for freestanding
AArch64 and its assembly was inspected: four FMUL, three FADDP for
FourDot4, and paired loads, endian reversal, FADDP and vector compare for
FourPlanesAllPass. No UDIV on the two common quotient cases. No ARM64
execution environment or full Android SDK build was available here.
The checked-in regression has 100,000 ARM64 differential cases, but
those have not been run. No measured device speedup is claimed.

```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/gta4-recomp/src \
  glue/rexglue-sdk-main/tests/regression/native_hot_math_test.cpp \
  -o /tmp/native-hot-math-test && /tmp/native-hot-math-test
```
On an ARM64 host the same test also executes the NEON comparisons.


## ARM64 constant upload comparison in registers

User reports the previous NEON audio/plane changes made the game much smoother.
No fresh timed profile exists for the new build. The previous recorder profile
and existing constant upload comments identify substantial constant handling
work. Keep the upload allocation, cached-prefix admission, exact register
comparison, bytes-written accounting and uncached tail unchanged. On ARM64
load four source and destination registers, reverse bytes within guest words
when required, compare by XOR and a group reduction, and write only changed
16-byte registers. The single-register remainder uses the same bitwise policy.
No stack conversion buffer or repeated destination read within a group.
Other architectures retain their original path. No shader ABI, quality,
synchronization or guest simulation change.

The standalone new NEON helper cross-compiled for aarch64-linux-android29
with Clang 17 -O3: no calls or stack spills in the group/register wrappers.
A standalone reconstruction of the former group path with compiler builtins
emitted a stack frame and memcmp calls. This is assembly evidence, not an
Android runtime benchmark. The 100,000-operation tracker differential test
passed on x86-64 against a locally reconstructed tracker with the identical
portable logic, strict ASan/UBSan. The checked-in test also exercises NEON
when compiled and executed on ARM64; that execution and full Android build
are pending. Actual speedup depends on the memory type and match frequency.

```sh
c++ -std=c++23 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_constant_upload_neon_test.cpp \
  -o /tmp/constant-upload-test && /tmp/constant-upload-test
```

Two snapshot allocator alternatives (intrusive atomic return stack and
per-size-class mutexes) passed local concurrency tests but did not consistently
improve a synthetic batched producer/retirer benchmark. A fused lazy arena
lookup also passed 1.5M differential operations but was slower in all three
tested host workloads. None of those alternatives is enabled or committed.
Do not replace the existing ownership/arena policies on this evidence.
Collect a new ordinary-build Simpleperf CPU sample and CPU frame capture
during fast driving before choosing the next major guest function or lock.


## New timed driving profile: dense retirement and compact dirty ranges

Device report after 1272e506: 637 observed display frames in 21.21 s,
30.00 FPS, p95 33.41 ms, max 33.67 ms. Thread CPU: title graphics
submission 80.7% of a core, recorder 62.4%, guest audio 51.4%, renderer
SDLThread 48.6%. Only three game major faults; system swap counts do not
establish a game storage bottleneck. Separate 30 s Simpleperf capture:
130,311 samples, 50,866 libmain, 37,227 native renderer. RetireBatch
2,168 and NativeCommand destructor 1,722 self samples; BuildRangeSet 368
and producer introsort 344 (not proven all from BuildRangeSet).
RenderWorkerMain 3,397, PrepareFrameTextures 2,218, LZX decode 2,281,
native ramped mix 2,154, reverb 1,961 and native filter 1,953. These
are CPU samples, not critical-path or GPU timings.

Command pool retirement now uses the existing dense owner array for
publication instead of linking each slot, then chasing those links under
the free-list mutex. Destroy/recycle in original forward order outside
the lock. Non-null remaining handles temporarily identify raw slot
storage after destruction or recycling; the noexcept publication pass
calls release (never a deleter) in reverse order, preserving the old
free-list reuse order. Foreign-pool handles are reset before publication.
No object/GPU use after retirement, no new allocations, no change to
synchronization or resource lifetime. Slot link storage is removed.
Host regression uses the locally reproduced exact command-pool class
prefix, checked by length and fingerprint against the modified source:
80 rounds of 4,096 shuffled commands, recycling on/off, mixed owners,
null handles, deque, exact reuse order and concurrent return/allocation.
Clang ASan/UBSan passed. Synthetic host benchmark measured retirement
only, 160 x 4,096 commands after warmup, three repetitions, medians ms:

| Recycling | Order | Original | Dense |
| --- | --- | ---: | ---: |
| Off | Sequential | 67.50 | 48.61 |
| Off | Shuffled | 104.47 | 84.48 |
| On | Sequential | 93.18 | 74.96 |
| On | Shuffled | 118.14 | 92.53 |

The synthetic command has arrays, shared owners and small vector payloads;
the results are not Android timings or measured frame improvements.

The GTA IV constant layout has a 64-group MSB-first vertex mask and
56-group MSB-first pixel mask. For validated layouts of at most 64
elements map all spans into one word, OR duplicates, emit ordered
contiguous runs directly. No expanded element vector or sort.
Preserve the generic larger-layout path. Both Clang and GCC builds of
the actual new helper passed 250,000 randomized differential cases,
full/empty masks, reversed spans, overlap and edge-bit tests with
strict ASan/UBSan. Full renderer and ARM64 execution remain unverified.

```sh
c++ -std=c++20 -O2 -pthread -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_command_retire_dense_test.cpp \
  -o /tmp/retire-dense-test && /tmp/retire-dense-test
c++ -std=c++20 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_dirty_bit_runs_test.cpp \
  -o /tmp/dirty-runs-test && /tmp/dirty-runs-test
```


## Build texture descriptor keys directly

PrepareFrameTextures was the leading recorder self symbol (2,218 samples).
For a cache miss the former draw path constructed five arrays of
VkDescriptorImageInfo (26 stages each), populated the view and sampler
fields, then copied them into the final NativeDrawDescriptorKey. The Vulkan
descriptor writes later reconstruct their own layouts. Build the final
key at the original stage initialization and update points instead. Keep
null handles, lifetimes (including resolve swaps), per-dimension views,
sampler selection, layout epoch, paging, stable descriptor validation and
cached-backend fallback. A stage not required by the shader has already
received null descriptors and kUnused realization, so skip its redundant
binding decision, mask checks and sampler path; still validate live null
slots and page zero for the nonpaged stable indexed path. Do not allocate
the unused indexed-draw vector capacity on the paged path. This does not
change descriptor writes, shader code, draw order, texture quality or
resource lifetimes. No FPS improvement has been measured.

The new helper and a model of the old and new key assembly passed
100,000 randomized 26-stage comparisons with strict ASan/UBSan on host,
including empty/full/sparse stage masks, all four image dimensions,
missing images/samplers, and arbitrary null handles and lifetimes.
This is not an integrated Vulkan execution test. Full Android
compilation, both descriptor backends and scene/device acceptance
remain necessary.

```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_draw_descriptor_inputs_test.cpp \
  -o /tmp/draw-descriptor-input-test && /tmp/draw-descriptor-input-test
```


## Reduce repeated assembly texture walks

The last measured RenderWorkerMain self symbol accounted for 3,397 of
130,311 CPU samples. The worker's frame-bound accounting scanned all
texture slots twice, for packed aliases and frontbuffer reader stamps.
Combine those passes; preserve first-seen alias order and implicit
postfx/depth handoff reads. Read stamps are written only by the assembly
worker; skip a relaxed atomic store when the epoch is unchanged.
The separate protection traversal, publication lock, resource lifetime
and recorder's conservative newer-epoch policy remain unchanged.
Reuse the draw-type predicate and avoid rechecking water shaders once
the frame has already been classified as containing water.

100,000 randomized command comparisons with a concurrent epoch reader
passed on host with Clang ASan/UBSan and GCC. This is a standalone model
of the assembly census, not integrated Vulkan or an ARM64 performance
measurement. The added test is:

```sh
c++ -std=c++20 -O2 -pthread -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_assembly_texture_reads_test.cpp \
  -o /tmp/assembly-reads-test && /tmp/assembly-reads-test
```

An experimental short LZX match path using exact fixed-width copies
passed 100,000 whole-window comparisons with ASan/UBSan but was slower
on two synthetic short-match distributions on the host (median 133.60
to 148.51 ms and 129.83 to 147.60 ms). It was not committed. No claim is
made about ARM64 performance of that rejected variant.


## Hot driving and thread-resolved constant application

The supplied hot capture lasted 61.57 s: busiest title thread 78.6%,
GtaRecorder 53.4%, main title thread 50.8%, busiest SDLThread 40.4%.
200,216 minor faults (180,206 on the busiest title thread), four major
faults, no direct reclaim or allocation stalls in the sampled system
counters. SurfaceFlinger presentation timestamps were unavailable, so
no hot FPS conclusion is possible. These counters are not a matched
A/B benchmark or proof of thermal throttling.

The separate SDLThread sample (21,893 samples) aggregates same-named
threads; release_shared 13.58%, ApplyPendingStateCommands 2.44%,
ValidateConstantPayloadDelta 1.93%. GtaRecorder (14,893 samples):
RecordNativeFrame 5.66%, PrepareFrameTextures 4.72%, BindCommonDrawState
3.37%, vertex-cache reorder 2.82%. Self samples only.

ApplyShaderConstantDelta prevalidates both deltas before either is
mutated. Previously Apply repeated those validations and returned two
owning shared_ptrs which the renderer never reads. Keep the existing
owning Apply API for other callers, expose a status-only path, and use
the prevalidated path only after the paired validation. Debug assertions
still check that contract. Preserve version publication, hashes, invalid
input handling and diagnostics fallback. On a shader snapshot cache miss
avoid retaining an old snapshot only to replace it immediately. The
command still receives its own strong reference. No change in GPU
ownership or draw order.

The exact revised Apply method body was tested in an isolated host
fixture with reconstructed supporting types and a standard make_shared
allocator (not the full renderer's snapshot pool). Its length and FNV
fingerprint were checked against the published source. 100,000
status/owning API comparisons passed with GCC and Clang ASan/UBSan,
including no changes, invalid deltas, deferred ancestry and exhausted
version stamps. Reference counts confirm one fewer returned owner per
bank. The checked-in test includes the actual header; full-header and
Android integration builds remain pending. No measured device speedup.

Android names GtaWorker, GtaCmdRetire and GtaConstFree distinguish the
render worker and background retirement threads from SDLThread. Future
profiles can filter each name separately. GtaRecorder remains unchanged.


## Exact-order vertex cache optimization

The latest recorder profile lists OptimizeTriangleListForVertexCache at
2.82% of samples; the optimizer is architecturally a background job,
so thread attribution of this symbol warrants a fresh capture. Reduce
the CPU work of speculative optimization, not the quality of the
result. The original rescore pass stored each vertex's new position in a
dense scratch array, then loaded it back: the position is already the
index in the next-cache list. Use that index directly, hoist the two
immutable score table references, and select the first best triangle
while computing initial triangle scores. Keep all floating addition
order, tie comparisons, adjacency order, and fallback behavior.
The legacy scratch field is retained for compatibility and the
differential reference but is not allocated by the new algorithm.

The exact old and revised algorithm bodies were verified by length
and fingerprint against the branch and compiled in a host fixture.
5,000 comparisons of 16/32-bit index output passed Clang ASan/UBSan
and GCC, including degenerate triangles, high valence, scratch reuse,
and sparse-range rejection. Checked-in test uses the actual header.
Synthetic host benchmark: 12 reorders of 8,192 triangles, warm scratch,
three repetitions, median ms:

| Mesh | Original | Revised |
| --- | ---: | ---: |
| Connected strip-like | 14.85 | 12.33 |
| Local clusters | 45.94 | 39.76 |
| Random | 47.06 | 38.92 |
| Extreme shared vertex | 718.25 | 710.39 |

No game FPS or ARM64 gain has been measured. The highly connected case
remains expensive and its timings overlap. No change to quality,
speculative scheduling, index buffer ownership or GPU output order.

```sh
c++ -std=c++20 -O2 -ffp-contract=off -pthread -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_vertex_cache_exact_order_test.cpp \
  -o /tmp/vertex-order-test && /tmp/vertex-order-test
```


## Deduplicate lazy-resolve input history writes

RecordNativeFrame was 5.66% of the last recorder-filtered sample,
with hash-table operations appearing repeatedly. The lazy-resolve
input scan previously wrote the same frame number to texture_input_frames_
for every use of a texture or packed depth source. The recorder now
uses a separate, monotonically advancing scan epoch and an eight-byte
recorder-only stamp per NativeTextureResource. Fresh resources start
at zero (all four production construction sites use default construction).
Each object writes its generation's history at most once per scan.
Packed sources are marked independently; this matters if an object
first appears as an alias source and later as a direct texture.
The long-lived generation-to-last-use map, pruning policy, fallback
frontbuffer-reader scan and resolve decisions remain unchanged.
No reset or reuse of epochs; exhaustion disables deduplication.
There are no new shared owners or atomic operations. Resource lifetime
is still held by the original commands; no raw pointer is retained.
The new stamp is only touched by the same serialized recorder path
that owns the history map.

Host Clang ASan/UBSan and GCC tests compare the original and revised
maps after 1,000 scans of 4,000 inputs each, including repeated frame
numbers, aliases, null inputs, repeated generations, fresh objects
at reused addresses, history resets and the epoch-zero fallback.
Synthetic host benchmark, 20 million input visits, median of three
runs (milliseconds):

| Distinct resources | Original | Stamped |
| --- | ---: | ---: |
| 64 | 146.85 | 9.53 |
| 256 | 70.35 | 9.42 |
| 1024 | 61.98 | 10.49 |
| 4096 | 76.22 | 19.46 |
| 50000 (no repeated inputs per scan) | 111.53 | 122.60 |

These are isolated map-update benchmarks, not game timings.
The no-reuse case regresses about 10%; the tradeoff favors scenes that
reuse material textures across draws. A separate fixed-size hash
memo was discarded because collisions caused larger regressions.
Android integration, ARM64 timings and graphics validation pending.

```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_texture_input_scan_test.cpp \
  -o /tmp/texture-input-test && /tmp/texture-input-test
```


## Consume required vertex-stream masks directly

The Vulkan renderer already memoizes the immutable stream requirements in
a uint32_t mask. Previously five consumers converted that mask into an
array of bool and then scanned all stream slots. Return the same mask
directly and enumerate set bits in increasing order in both capacity
planning paths, pipeline-key construction, primitive and indexed draw
binding. Invalid stream requirements are still rejected, empty masks
remain empty, and direct persistent uploads still bypass staging-arena
vertex planning without bypassing index planning. Keep the original
atomic memo, first-match declaration semantics and invalid sentinel.
Also reuse the result of FindRegisteredShader when a shader assignment
changes: the worker already looked up that exact handle/stage to check
whether the assignment was a no-op.

Host standalone model of the old and new traversal: all 65,536 masks
of 16 streams with both direct-upload modes plus invalid sentinel
(131,074 comparisons) passed Clang ASan/UBSan. Synthetic benchmark,
3 million planning traversals per scenario, seven alternating repetitions,
median milliseconds, Clang -O3 on x86-64:

| Active streams | Original | Bit mask |
| --- | ---: | ---: |
| 1 | 44.093 | 10.578 |
| 3 | 45.857 | 11.301 |
| 8 | 55.756 | 19.392 |
| 16 | 57.081 | 41.078 |
| Direct upload bypass | 6.721 | 6.743 |

The benchmark uses synthetic stride reads, not the full Vulkan functions.
These numbers do not establish a device FPS improvement. All five call
sites and the declaration were checked by exact source anchors; full
Android compilation and runtime validation are pending.
Two alternate queue protection hash-table layouts were also evaluated:
a combined key/count entry layout and a simpler folded hash. Neither
showed a consistent gain across eight synthetic retain/release workloads;
the existing protection index is unchanged.


## Reuse the last shared constant allocation

BindCommonDrawState was 3.37% of the recorder-filtered CPU sample. Its
existing semantic-key memo avoids a shared-version map lookup on
consecutive identical keys, but still calls FindFrameConstantBuffer.
Keep the last successfully resolved allocation alongside that memo:
only reuse it on the existing semantic-key hit, otherwise perform the
original lookup and upload. Invalidate on semantic-key change, successful
slot reset and backing-storage replacement. Failed allocation/upload
paths do not populate the memo. The storage is fixed while recording
and the reservation is immutable until slot retirement. No new resource
owners, synchronization, shader ABI or graphics quality changes. The
existing gta4_native_shared_key_memo toggle also disables reuse.

The actual small memo header and a standalone model of the old/new
binding control flow passed 1,000,000 randomized comparisons with
Clang ASan/UBSan (no recovery) and GCC. This includes key switches,
reset with reused identities, memo disabled/re-enabled, failed upload
and successful retry. In the synthetic repeated-key distribution,
the index lookup count fell from 1,000,000 to 347,828; both paths
performed 179,631 uploads and returned equal allocation metadata.
This is an operation count, not a timing or a device FPS measurement.
No full Android integration build or Vulkan execution was performed.
The model uses standard hash maps and does not exercise the production
arena index. Validate on the device before attributing a speedup.

```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_shared_allocation_memo_test.cpp \
  -o /tmp/shared-allocation-memo-test && /tmp/shared-allocation-memo-test
```


## Bucket large LZX Huffman tables by code length

The pinned libmspack decoder (305907723a4e7ab2018e58040059ffb5e77db837)
builds its canonical MSB Huffman tables by scanning the entire symbol alphabet
for each code length. Group symbols once into length-specific linked lists
of indices (fixed stack storage, no heap allocation), preserving ascending
symbol order within each length. Retain the same table fills, tree-node
allocation order, return codes and malformed-length handling. No change to
the compressed bitstream, decoded bytes, match-copy path or LZX state.

Android only. SHA-256 guards the original lzxd.c, readhuff.h and lzx.h;
the generated source is chained after the independently selectable
match-copy transformation. Only the 250- and 2576-symbol 12-bit lookup
tables use the new builder; small tables and changed source fingerprints
retain upstream behavior. Disable with LIBERTY_ANDROID_FAST_LZX_HUFFMAN=OFF.
The stack scratch is approximately 5.2 KiB per construction.

Host differential test: 42,000 comparisons, 26,968 successful trees and
15,032 rejected trees, including 2,000 deep canonical trees with 16-bit
codes. Equal return codes and full table bytes (including untouched entries)
against a local reconstruction of the pinned MSB builder. GCC and Clang
ASan/UBSan with no sanitizer recovery passed. The actual helper and
reference fixture were tested; the full libmspack decoder and Android
integration have not been compiled or executed here.

Synthetic host benchmark, Clang -O3, 16,000 table builds per measurement,
five alternating runs, approximate medians in milliseconds:

| Alphabet | Active symbols | Original | Bucketed |
|---:|---:|---:|---:|
| 250 | 200 | 107.60 | 15.47 |
| 2576 | 320 | 522.49 | 96.63 |
| 2576 | 650 | 633.74 | 167.40 |
| 2576 | 1800 | 960.70 | 227.68 |

This is table-construction CPU time only, not complete LZX decode time
or milliseconds per displayed frame. Actual streaming block frequency,
ARM64 timing and sustained in-game gains still require device measurement.

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/system \
  glue/rexglue-sdk-main/tests/regression/lzx_huffman_table_test.c \
  -o /tmp/lzx-huffman-test && /tmp/lzx-huffman-test
```


## Indexed draw vertex-stream mask build fix

The first device build after dacc4594 found two remaining array-style
accesses in RecordIndexedPrimitive's range and GPU breadcrumb diagnostics.
Keep the original required-stream mask intact and enumerate a local copy
in all three indexed-draw traversals, including both diagnostic paths.
Merely changing the subscripts to bit tests would have silently disabled
these diagnostics because the first traversal consumed the mask.
No changes to stream selection, draw order, diagnostic enable flags or
resource ownership. All references in graphics_system.cpp/.h were audited
for obsolete array accesses and old helper names. Full Android rebuild
and runtime acceptance remain pending.

Standalone regression (GCC C++20, UBSan with recovery disabled): all 65,536
16-stream masks traversed three times each, 196,608 passes matching the
original ascending stream order. This is not a renderer compilation test.

```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all \
  glue/rexglue-sdk-main/tests/regression/native_vertex_mask_reuse_test.cpp \
  -o /tmp/vertex-mask-reuse-test && /tmp/vertex-mask-reuse-test
```


## Pack direct LZX Huffman symbol and length entries

After the bucketed builder, the inner symbol decoder still needs a dependent
read from the code-length array for each symbol. For MAINTREE and LENGTH only,
encode a direct leaf as its 12-bit symbol and a high nibble of code length + 1.
These are 12-bit lookup tables; direct lengths 1..12 occupy high nibbles 2..13.
All raw branch indices are below 8192 (the largest table has 9248 entries).
Indirect subtrees, bit refill and bit removal semantics are unchanged. No
extra table storage, allocation, or post-build conversion pass. The original
unpacked bucketed builder is retained. Both reading sites and the builder
switch together under LIBERTY_ANDROID_PACKED_LZX_HUFFMAN (default ON when the
bucketed builder is enabled), with the same pinned upstream SHA-256 guards
and unique reader anchors. PRETREE and ALIGNED stay upstream. Empty LENGTH
is still rejected before a read by the original decoder.

Host validation: 280 complete canonical trees, including 40 depth-16
trees; 18,350,080 exhaustive 16-bit prefixes and 1,146,880 sequential
symbol comparisons with equal symbol, bit buffer, remaining bit count
and input cursor; 4000 malformed-length variants with equal builder
return codes and expected packed table representation. Clang ASan/UBSan
and GCC passed; the existing 42,000 unpacked table comparisons also
passed with GCC. Tests use a reconstruction of the upstream MSB read
macros with a synthetic in-memory 16-bit input stream, not the full
decoder or real compressed assets.

Clang -O3 host benchmark, 10 million symbols per run, median of five
alternating runs (milliseconds, original reader / packed reader):
250/250 active symbols 76.62/60.26; 2576/320 79.20/61.16;
2576/650 77.64/60.66; 2576/1800 81.92/67.89.
Approximately 17–23% less CPU time in these synthetic decode loops.
No actual device FPS, full LZX decode time or whole-frame gain established.

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/system \
  glue/rexglue-sdk-main/tests/regression/lzx_huffman_packed_test.c \
  -o /tmp/lzx-huffman-packed-test && /tmp/lzx-huffman-packed-test
```


## Buffer validation: retain exact front-cache access after mismatch

Device pursuit logs recorded a global clean-buffer fast-path shutdown on a
1152-byte buffer (D43589F0, backing CFD5D000, frame 9457). The earlier
60-second self-sample capture attributed 12,600/235,966 samples to memcmp
on the title graphics submission thread. A separate process (PID 7906)
sampled for 30 seconds at 500 Hz with DWARF callgraphs attributed
357/73,124 samples to memcmp on that thread and showed the sampled
validation range caller. These are different sessions and recording modes,
not a controlled A/B benchmark.

Keep all original metadata, lock-state, dirty-handle and epoch guards.
For full-validation captures, reuse the producer's existing weak front
cache only after full byte equality on every access and a second epoch
check. The unchanged unlocked hit avoids the initial and final locked
map walks; a miss or changed payload uses the old exact path. No
validation interval is relaxed; locked buffers keep the old path. Disable
this optimization via gta4_native_buffer_exact_front_cache=false.

Experimental, OFF by default: gta4_native_buffer_isolate_mismatch=true
keeps the first mismatched handle and overlapping virtual guest interval
in full-validation mode until restart; a further distinct sampled mismatch
disables the fast path globally as before. This is not equivalent to the
global safety policy, since unrelated or virtual-alias writes may go
undetected by sampling. Do not enable by default until replay and device
validation establish the actual writer/invalidation contract. Changing the
flag does not undo a quarantine or a prior global shutdown.

Standalone quarantine tests: GCC and Clang C++20, UBSan with no recovery,
one million randomized iterations plus boundary cases passed. They check
interval/handle classification and one-shot isolation only, not actual
renderer integration or guest write completeness. Full Android build,
GPU correctness, frame time and performance impact not yet measured.

```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_buffer_mismatch_quarantine_test.cpp \
  -o /tmp/buffer-quarantine-test && /tmp/buffer-quarantine-test
```


## Avoid redundant guest-register synchronization in ramped audio mixing

The pursuit self-sample profile identified sub_82199BC8 (4,771 samples) and
__imp__sub_821997F8 (3,264 samples). The former already has a native hook;
the latter is a caller, not an unoptimized independent DSP kernel.
Audit of the two call sites (LR 821999E8 and 82199B2C) showed that each
copies nine GPRs, six FPRs, CR6 and XER into the guest context and restores
them after the leaf. The existing native implementation does not read
those registers except the saved r31 value and the CR6 update, which the
caller discards. It also overwrites all fourteen volatile vector results.

Factor the existing hook into TryNativeRampedMix. On the reviewed direct
calls pass the local r31 by reference and omit the discarded CR6 update;
keep the guest stack save/restore, all scalar/volatile-vector results,
FP mode, LR and full original call wrapper on a rejected address domain.
The fingerprint (length 22710, FNV-1a 5f48a83c98abb406) and two exact
wrapper anchors restrict the transform to the reviewed generated caller.
No tracked generated files are changed. Android-only direct calls default
ON (LIBERTY_ANDROID_NATIVE_RAMPED_MIX_CALLS). The original public hook and
address-wrap fallback remain available.

An independently selectable memory-order NEON kernel uses REV32 for every
big-endian sample vector and restores the guest lane order once at the
end. Separate FMUL/FADD, four gain recurrences and original overlap/store
ordering are retained. Cross-compiled a freestanding instance for
aarch64-none-linux-android29 with Clang 17: the loop uses REV32 and no TBL
or FMLA. A full-reverse NEON comparison uses TBL in the loop. Actual
Snapdragon throughput is unmeasured and the final lane permutations add
instructions, so this variant is OFF by default
(LIBERTY_ANDROID_NATIVE_RAMPED_MIX_NEON).

Host regression: 100,000 blocks (25,600,000 output samples and 5,600,000
scratch lanes), full backing memory and all final vectors bit-identical
against an SSE reconstruction of the existing hook, including overlapping
buffers/gain aliases, signed zero and finite subnormal inputs with FTZ/DAZ
on and off. GCC and Clang ASan/UBSan passed. NaN payloads and execution
on ARM64 were not tested. Python transform exercised against a synthetic
two-wrapper fixture and fingerprint-drift rejection; the exact length,
fingerprint and both wrapper anchors were independently checked against
the repository source. Full generated caller integration, Android build
and performance measurement are pending. No milliseconds-per-frame claim.

```sh
c++ -std=c++20 -O2 -mssse3 -ffp-contract=off -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/gta4-recomp/src \
  glue/rexglue-sdk-main/tests/regression/native_audio_ramped_mix_lane_test.cpp \
  -o /tmp/native-audio-ramp-test && /tmp/native-audio-ramp-test
```


## Single-allocation circular texture eviction index

The pursuit DWARF callgraph includes NativeTextureEvictionIndex::Insert
under texture preparation; this is a candidate, not a leading whole-frame
hotspot. The old structure allocates a list node and a hash node per live
generation, performs a separate membership probe on insertion, and moves
three or more links on every round-robin visit. Embed the circular doubly
linked order directly in stable unordered_map nodes (pointers survive
rehash), use try_emplace, advance only the head on Next, unlink before
erase, and preserve immediate removal, exact scan order and duplicate/zero
handling. No change to eviction eligibility, budget, Vulkan lifetime or
thread ownership. No tombstones, extra retained nodes or new locking.

Standalone regression compares the exact former index implementation with
the new header: 65,536 live insertions/erasures including rehashes and
head rotations, 2 million randomized operations, periodic full cycle
comparisons, zero/maximum generation, clear and reuse. GCC 14 and Clang 17
ASan/UBSan passed. Synthetic GCC -O2 host benchmark, 4,000 iterations,
128 visits per iteration, medians of five alternating trials (ms):

| Live | Erase/insert pairs per iteration | Original | Ring |
| ---: | ---: | ---: | ---: |
| 320 | 16 | 3.598 | 1.985 |
| 320 | 160 | 23.042 | 14.947 |
| 4096 | 16 | 3.607 | 2.050 |
| 4096 | 160 | 22.998 | 14.324 |
| 32768 | 16 | 3.727 | 2.098 |
| 32768 | 160 | 23.515 | 14.576 |

These are component-only host timings (roughly 35–45% less time).
One fewer node allocation per new generation; hash bucket allocation
during growth still occurs. No device frame-time claim. Full renderer
build, Android libc++ performance and device eviction stress remain
unverified. The full build cannot be run in the current environment.

```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_texture_eviction_ring_test.cpp \
  -o /tmp/eviction-ring-test && /tmp/eviction-ring-test
/tmp/eviction-ring-test bench
```


## Single-pass image descriptor publication run discovery

The pursuit callgraph showed PublishIndexedWorkingSet under texture
preparation. Previously each dirty image page traversed the entire
published/current array four times (one pass per image binding), repeating
generation tests. Scan slots once, form a four-bit changed-binding mask,
and emit maximal runs as bits transition. Preserve absent-published-slot
and recycled-generation semantics, all per-binding ranges, null clearing,
sampler run selection, scratch pointer stability, counters, snapshots,
slot fences and one vkUpdateDescriptorSets call per dirty page. Image
bindings are 1–4, sampler is 0 (NativeMergedTextureBinding); writes across
bindings are disjoint, so only their relative ordering changes.

Standalone helper regression: 50,000 randomized cases (up to 256 slots,
generation/view changes and truncated published snapshots), comparing
exact run ranges after sorting by binding. GCC 14 and Clang 17 ASan/UBSan
passed. Synthetic GCC -O3 host run-discovery benchmark with 2,000 scans
per trial, median of five alternating trials, 4096 slots (ms):

| Change distribution | Original | Single pass |
| --- | ---: | ---: |
| None | 39.340 | 17.873 |
| 1% generations | 42.747 | 19.999 |
| 25% generations | 42.077 | 26.292 |
| 25% independent views | 53.218 | 30.411 |
| All generations | 24.647 | 11.005 |

All 15 tested combinations (256, 4096, 32768 slots; five distributions)
were faster in this synthetic run-discovery benchmark (about 35–63%
less time). It measures comparisons and run collection, not descriptor
payload construction, driver calls or whole-frame time. Full Android
integration and Vulkan/Metal correctness and performance remain untested.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_descriptor_image_runs_test.cpp \
  -o /tmp/descriptor-image-runs-test && /tmp/descriptor-image-runs-test
/tmp/descriptor-image-runs-test bench
```


## XMA voice creation: initialize only reachable MDCT sizes

The pursuit self profile attributed 1,118 samples to sin and 1,106
to split_radix_permutation on the XMA decoder thread. In a separate
DWARF capture, the Decode -> PrepareDecoder -> avcodec_open2 ->
decode_init call path attributed 98.27% of decode_init to ff_mdct_init,
including FFT permutation generation and sine table coefficients.
This is voice-initialization work, not the steady-state IMDCT itself.

Audited FFmpeg submodule 0604b464c7cb4ebc94940cf1f324a3b26b87717c:
wmaprodec.c sets raw XMAFRAMES to 512 samples per frame and decode flags
0x10d6, permitting four subframes and minimum 128 samples. Its parser
accepts power-of-two subframes only within [128,512], and the single
MDCT lookup indexes by av_log2(subframe_len)-6. Initialize only
128/256/512 sample block contexts rather than all eight sizes
64..8192. MDCT coefficient and FFT permutation loop lengths total
448 instead of 8160 iterations each (94.51% fewer). These are exact
operation counts, not measured Android latency or FPS.

No change to windows, scale, permutation, PCM arithmetic, loop/cursor
handling, allocation/reset policy or mutable codec state. Retain full
initialization for other codecs and unexpected raw-XMA formats. The
unused contexts are zero-initialized codec private data; audited
ff_mdct_end/ff_fft_end free nullable pointers. Each voice still receives
a fresh AVCodecContext. The existing decoder init error handling is
unchanged.

Android build-copy transform, default ON under
LIBERTY_ANDROID_XMA_REACHABLE_MDCT. Exact original wmaprodec.c Git blob
and unique anchor required; otherwise use upstream. No dirty submodule.
The original sibling headers remain available to the generated source.
The helper avoids rewriting unchanged output at configure time.

Host regression: the actual CMake transform, a stubbed original init loop,
2,688 combinations of codec/frame/minimum/depth and exact retained
arguments, drift, duplicate/missing anchor and configure idempotence.
GCC and Clang with UBSan passed. The exact upstream source blob and
unique anchor were checked through GitHub. This is not a full FFmpeg
build or real PCM comparison. Android integration, real non-silent
mono/stereo fixtures, voice reset/loop regressions and device timings
remain pending.

```sh
python3 glue/rexglue-sdk-main/tests/regression/xma_mdct_init_test.py
CC=clang python3 glue/rexglue-sdk-main/tests/regression/xma_mdct_init_test.py
```


## Cache ordinary Vulkan image format properties per Android device

The pursuit callgraph included AllocateNativeTextureImage and
IsImageCreateInfoSupported. The allocation path preflights image
capability before memory-pressure recovery; CreateDedicatedAllocationImage
then repeats the same capability query. Repeated streaming textures
also share format tuples across different extents and mip counts.

A bounded, allocation-free 128-entry direct-mapped cache owned by each
VulkanDevice stores only successful legacy image-format properties.
The exact five query arguments (format, type, tiling, usage, flags)
are compared on every hit. Existing extent, mip, layer, sample and
nonzero checks remain unchanged and still run on each call. Extended
pNext tuples retain their existing behavior. No negative caching, so
a failed driver query never poisons a later retry. The lock is held
only while accessing cache storage, not across the driver call.
Concurrent misses may duplicate a query safely. New device objects
start empty; no static handle or pointer identity reuse. All real
image creation, memory allocation and failure recovery remain
unchanged. Android only.

Standalone actual-header regression: GCC UBSan and Clang ASan/UBSan
passed. 100,000 identical queries reduced to one synthetic callback;
10,000 forced collision cases with retry after failure and separate
device caches; 1,000,000 concurrent randomized lookups with exact
properties checked. This establishes query elimination and cache
correctness in a model, not actual driver latency or frame time.
Android build, Vulkan driver validation and measured hit rate remain
pending. Lock and hash overhead must also be evaluated on device.

```sh
c++ -std=c++20 -O2 -pthread -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/include/rex/ui/vulkan \
  glue/rexglue-sdk-main/tests/regression/image_format_properties_cache_test.cpp \
  -o /tmp/image-format-properties-cache-test && /tmp/image-format-properties-cache-test
```


## Reuse the device's fixed memory type-to-heap mapping

Every newly allocated native texture previously repeated
vkGetPhysicalDeviceMemoryProperties merely to map the chosen memory type
to its heap. The device factory already obtains this exact physical-device
table to construct memory type masks. Retain its type count and heap
indices there and use an indexed read after a successful image allocation.
Out-of-range types retain UINT32_MAX behavior. No allocation policy or
driver memory selection changes. The dynamic memory budget/usage query
using vkGetPhysicalDeviceMemoryProperties2 is untouched. The mapping is
immutable for the physical device and owned by its VulkanDevice instance.
This applies to the Vulkan native renderer on all platforms.

Static source audit confirmed a single replacement of the texture query,
the device factory initialization and unchanged dynamic budget query.
Full renderer compilation and actual driver timings remain pending.
No measured frame-time claim.


## Experimental atomic snapshot return lists (default OFF)

The older pursuit profile showed snapshot allocation/deallocation and
mutex activity across the render worker and retirement threads. The
existing NativeSnapshotResource has one allocating owner, with returned
chunks collected in vectors under a mutex. This candidate embeds list
links in returned chunks and uses per-size-class atomic push lists.
The allocating owner detaches a complete list with acquire exchange;
producers only push with release CAS, never dereference the old head.
Size classes are published with release/acquire and remain immutable.
The existing single allocating owner and destruction-after-users
contracts are retained. No heap allocations on pooled return. Blocks
still grow in 64-chunk units and are retained until destruction.

Actual-header host tests passed GCC UBSan and Clang ASan/UBSan:
100,000 distinct simultaneously live allocations with alignment checks;
1.2 million cross-thread allocate/fill/verify/free operations with 1, 2
and 4 retirement threads, mixed sizes including class-table overflow,
zero-sized and over-aligned allocations; 30,000 allocate_shared
objects retired from other threads. No ThreadSanitizer or ARM64
execution in this environment.

Host GCC -O2 synthetic benchmark against the exact original header
(blob 1294764ac5e1536c999532175094ca8a0d2a6f6d), five alternating
trials, median elapsed ms per 400,000-item run plus shared_ptr phase:

| Retirement threads | Existing pool | Atomic candidate |
| ---: | ---: | ---: |
| 1 | 89.15 | 69.24 |
| 2 | 98.30 | 47.08 |
| 4 | 96.60 | 43.62 |

The earlier prototype benchmark had a substantial one-thread
regression (70.97 vs 113.65 ms median). Queue scheduling, cache
locality and host load can change results; this is not an isolated
allocator latency measurement or a frame-time claim. Keep the default
OFF, obtain a fresh device baseline before testing the candidate.
Full Android build/integration and device race/stress validation pending.

```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror -pthread \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_snapshot_resource_atomic_test.cpp \
  -o /tmp/native-snapshot-atomic-test
/tmp/native-snapshot-atomic-test
/tmp/native-snapshot-atomic-test --bench
# Optional later A/B build, not the next baseline:
LIBERTY_ANDROID_ATOMIC_SNAPSHOT_POOL=ON bash os/android/scripts/build_native_bundle.sh 2
```


## Initialize immutable WMA/XMA VLC tables once

Fresh 60-second 1000-Hz pursuit profile after the MDCT change:
XMA decoder sin 84 samples (previous 1118), split_radix_permutation
63 (previous 1106), build_table 850, and ff_mdct_init 24. These are
separate gameplay captures, not a controlled A/B benchmark. The
30-second DWARF capture attributes 0.26% inclusive CPU samples to
PrepareXmaDecoderForStream versus 1.07% in the preceding capture.

The pinned wmaprodec.c reconstructs seven global static VLC tables
on every decode_init. All seven use fixed codebooks; every other
reference reads the table during decoding. INIT_VLC_STATIC in vlc.h
calls ff_init_vlc_sparse unconditionally, and bitstream.c rebuilds
the static table. Move the exact seven calls into a static callback
and call pthread_once from their original position. The one-time
initialization is synchronized across all decoder instances; no
mutable per-voice state, MDCT, sine table, output or lifecycle
changes. This also prevents concurrent rebuilds of those tables.

Android-only build-copy transformation, default ON under
LIBERTY_ANDROID_XMA_VLC_ONCE. Independent of the reachable-MDCT
option; both chain on the same audited original source blob.
Fallback preserves the input on source drift or ambiguous anchors.
No edits to the submodule. Actual transform tested with stubbed
VLC builder, GCC and Clang UBSan: 80,000 concurrent decoder
initializations (eight threads), exactly seven table builds,
unchanged per-instance state and retained arguments; source drift,
missing/duplicate anchor, unexpected call count and idempotence.
Exact seven-call block verified against pinned upstream source.
Full FFmpeg build, PCM equivalence and Android profiling pending.
Do not claim measured FPS or total CPU savings from this change.

```sh
python3 glue/rexglue-sdk-main/tests/regression/xma_vlc_once_test.py
CC=clang python3 glue/rexglue-sdk-main/tests/regression/xma_vlc_once_test.py
```


## Separate pipeline capture state from snapshot-only memos

New pursuit DWARF capture: RenderWorkerMain attributed 8.97% of its
inclusive samples to SnapshotPipeline, of which 46.17% were memmove.
SnapshotCurrentVersion was 11.76%, with 53.34% memmove, a separate
remaining target. The 60-second self profile attributed 3,670 samples
to worker memmove. These captures do not establish frame time.

The live pipeline state never consumes a pipeline lookup memo; only
published snapshots do. Split its data into NativePipelineStateData and
derive the immutable snapshot type, constructing its memo and
classification/stream-mask sentinels fresh instead of copying them
from live state. The four memo entries are now optional inline values;
unused entries do not construct FixedState or Context objects. No heap
allocation introduced. Preserve exact lookup order, fixed-state and
signed paths, owner identity, lifetime, replacement and null handling.
Suppress redundant vertex-declaration state version changes only when
both the guest handle and the resolved live resource identity match.

Standalone actual-header differential test against the exact original
memo header (blob e37e291571feb30b6c313b299c7fc9ba79337ded, namespace
renamed in the regression fixture): one million randomized operations
including copy/reset, multiple owners, NaN, zero lifetime/signature/
pipeline, replacement and signed lookups. GCC UBSan and Clang ASan/UBSan
passed. The live-state split and declaration change were source-audited
against the implementation and included fragments, not built in the
full renderer. Actual Android compilation, allocation/copy timings and
GPU correctness remain pending. No frame-time or percentage gain claim;
the optional representation may still initialize padding/storage
depending on the standard library and compiler.

```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_pipeline_memo_lazy_test.cpp \
  -o /tmp/native-pipeline-memo-lazy-test && /tmp/native-pipeline-memo-lazy-test
```


## Preserve handle allocation order while skipping occupied prefixes

The pursuit callgraph includes ObjectTable lookups and recursive mutex
activity. The allocation path previously rescanned the same occupied
slots from its fixed circular anchor on every allocation, using a
modulo per probe while holding the global guest critical region.
Retain the exact order (including wrap and slot-zero behavior) with a
known-occupied prefix; a release rewinds only as far as the freed slot.
Reset the hint on resize/reset and invalidate it on purge. RestoreHandle
only occupies slots. A same-size/shrinking restore now uses a valid scan
anchor instead of leaving it outside the resized table. No changes to
valid handle values, object ownership, global mutex policy, or lookup
retention. LookupTable is private and its three callers now all hold
the global critical region throughout entry use, eliminating its
redundant recursive lock and the pre-lock pointer lifetime gap in
RemoveHandle.

Standalone actual-header differential regression: GCC UBSan and Clang
ASan/UBSan passed. Two million randomized operations across 200 tables
including arbitrary anchors, releases, occupied insertions, bulk
invalidation, and full scans. Exactly identical chosen slots and
exhaustion results; probes 157,555,664 vs 28,044,728 (82.2% fewer).
Sequential fill of a 16,384-slot table from anchor 1: 134,225,919 vs
16,383 probes, with identical allocation order. These are synthetic
operation counts, not device latency or a frame-time claim. The
integration changes were source-reviewed, not built with the full
kernel. Android compilation, real handle churn profiling, kernel tests,
and concurrency stress remain pending.

```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/include/rex/system/util \
  glue/rexglue-sdk-main/tests/regression/object_table_free_scan_test.cpp \
  -o /tmp/object-table-free-scan-test && /tmp/object-table-free-scan-test
```


## Direct compact-mask constant capture on the command producer

GTA IV's fixed transport layout has exactly 64 vertex groups, 56
pixel groups (64 bytes each, MSB-first), and one boolean bit.
Previously every draw/clear constructed a generic eight-component
DirtyStateDelta, then traversed the two range vectors again to
construct the owned constant payload. Map the existing audited spans
directly to compact masks. Reserve the exact run and payload sizes
using popcount, then copy each maximal dirty run once into the command.
No intermediate dirty-range vectors, per-range revalidation or unused
component construction on this path. Preserve full capture, light
capture, hash, boolean handling and additional dirty word flags.
The generic layout and capture functions are unchanged. This is a
producer-side change, separate from SnapshotCurrentVersion memmove.

Standalone helper regression with independent guest-order reference:
200,000 bank captures with random source bytes, empty, full, singleton,
sparse and random masks. Exact ranges, payload bytes and flag equality;
invalid masks rejected. GCC UBSan and Clang ASan/UBSan passed in the
host container. Full renderer/Android integration not built; actual
frame-time improvement is unknown.

```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/compact_constant_payload_test.cpp \
  -o /tmp/compact-constant-payload-test && /tmp/compact-constant-payload-test
```


## Avoid repeated device constant state map lookups

The render worker previously did try_emplace and find for the same
device during each draw. Cache the last resolved map element and pass
the exact state from ApplyShaderConstantDelta to SnapshotDrawConstants.
unordered_map element references survive rehash. The wrapper owns all
erase/clear operations and invalidates the cached pointer on deletion,
including device recreation and shutdown. The zero key is valid and
the cache starts with a null pointer. No change to state ownership or
worker synchronization. On consecutive draws for the same device,
neither operation needs a hash lookup. Also require full snapshots
when partial uploads are disabled, preventing a full-bank upload
from a partial snapshot in that configuration.

Actual helper regression: 2 million differential randomized operations,
100,000-entry rehash, zero key, erase/recreate, clear/reuse, and iteration.
GCC with UBSan and Clang with ASan/UBSan passed on host. The complete
renderer integration was source-reviewed, not compiled. No device
frame-time or percentage savings claim.

```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_last_device_map_test.cpp \
  -o /tmp/native-last-device-map-test && /tmp/native-last-device-map-test
```


## Copy ordinary linear texture blocks a row at a time

The CPU texture capture path called CopySwapBlock for every block,
including linear layouts where a whole row is contiguous. For ordinary
equal-size blocks, use one call per row if the block contains whole
endian swap units. Preserve source/destination pitches, packed offsets,
depth slices, padding and exact bytes; guard signed guest byte offset,
destination span and dimension arithmetic before copying. Tiled
layouts, format expansion, DXT3A conversion, partial swap units and
unsupported layouts keep the original per-block path. GPU detile
selection, resource hashing, dimensions and mip levels are unchanged.

Actual helper regression (host): GCC UBSan and Clang ASan/UBSan each
passed 20,000 randomized layouts with all four endian modes, 1–16-byte
eligible blocks, padded rows/slices, packed offsets and rejected
invalid layouts. The test uses an independent scalar swap callback,
not the full renderer's memory implementation. 6,951,846 block
callback invocations became 423,211 row calls (93.9% fewer) with exact
bytes/padding. These are synthetic counts, not timings or measured
coverage of real textures. Full renderer build and Android validation
remain pending. No texture quality reduction.

```sh
c++ -std=c++20 -O2 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_linear_texture_rows_test.cpp \
  -o /tmp/native-linear-texture-rows-test && /tmp/native-linear-texture-rows-test
```


## Table-assisted 2D tiled CPU texture addressing

For ordinary 4/8/16-byte blocks the macro-tile term of the existing
GetTiledOffset2D is a multiple of 512 before the final address
permutation. Its contribution is therefore independent of the local
32x32 coordinates. Precompute the exact local offsets (6 KiB constexpr
read-only table) and the row's macro base once per row; each block
uses one table lookup and tile addition instead of the out-of-line
generic address calculation. This applies to the CPU capture path,
including BC decompression, not the GPU detile compute shader. Smaller
blocks, 3D, linear and out-of-range layouts retain their previous
paths. No change to format conversion, memory ownership or texture
quality. The helper bounds the final signed offset.

Actual standalone helper tested with GCC UBSan and Clang ASan/UBSan:
6,561,942 exact comparisons against the original formula, including
tile boundaries, random offsets/pitches and rejection cases. Host
GCC -O3 synthetic address-only benchmark, 26,214,400 offsets per trial,
five alternating trials: median 95.855 ms original vs 21.439 ms
table-assisted (77.6% less time), identical checksums. Not a
texture-decode or whole-frame benchmark. Integration source-reviewed;
Android build, actual CPU texture path coverage, cache impact and
device timing remain pending.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_tiled_2d_row_test.cpp \
  -o /tmp/native-tiled-row-test && /tmp/native-tiled-row-test
/tmp/native-tiled-row-test bench
```


## Direct packed 16-bit BC1 decode

For the already-selected DXT1-to-A1R5G5B5 fallback, pack the four
decoded palette entries once instead of creating a 64-byte RGBA
intermediate and packing all 16 pixels separately. Write four final
8-byte rows. Existing endian conversion, endpoint expansion,
interpolation rounding, transparency, native 16-bit byte order and
row pitch are unchanged. No change to which GPU selects the fallback,
format quality or the other BC decoders.

Actual helper host regression, GCC UBSan and Clang ASan/UBSan:
1,000,000 randomized blocks per build with equal endpoints, uniform
selectors, arbitrary output alignment and padded pitches, exact
whole-buffer equality against the original two-pass algorithm.
GCC -O3 host benchmark, 2,097,152 blocks per trial, seven alternating
trials: median 96.762 ms original vs 49.732 ms direct (48.6% less
time); identical checksums. These timings exclude guest endian
conversion, tiling, GPU upload and renderer integration. No Android
frame-time claim. Full build and ARM64 measurements pending.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/pipeline/texture \
  glue/rexglue-sdk-main/tests/regression/bc_direct_decode_test.cpp \
  -o /tmp/bc-direct-decode-test && /tmp/bc-direct-decode-test
/tmp/bc-direct-decode-test bench
```


## ARM64 NEON BC2/BC3/BC4/BC5 fallback decode

The portable fused-row scalar prototype was rejected after host benchmarks
showed regressions (GCC about 26–46% slower across the four formats).
The little-endian AArch64 path instead expands all sixteen selectors with
NEON table lookups and shifts, and interleaves final channels before storing
rows. The original scalar code remains unchanged for other targets. Guest
endian conversion, endpoint interpolation, channel order, output pitches,
GPU format selection and decoded quality are unchanged. No additional
texture quality reduction is introduced.

Validation: four million randomized block comparisons (one million per
format), including equal endpoints, zero/all-one selector patterns,
unaligned addresses, tight and padded output pitches, and whole-buffer
sentinel comparisons, passed on x86-64 using a test-only scalar model of
the NEON intrinsics; Clang ASan/UBSan passed the same tests. Real NEON
kernels compiled successfully with Clang 17 targeting aarch64-linux-android24
with -ffreestanding -O3 -Wall -Wextra -Werror; inspection confirmed TBL,
USHL, ZIP and interleaved stores. These are not native ARM execution tests
or ARM performance measurements. Full Android build, native regression and
benchmark, and in-game validation remain pending. The host shim must never
be on a production or ARM benchmark include path.

Host functional check (not a performance benchmark):

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror \\
  -I glue/rexglue-sdk-main/tests/regression/neon_model \\
  -I glue/rexglue-sdk-main/src/graphics/pipeline/texture \\
  glue/rexglue-sdk-main/tests/regression/bc_neon_decode_test.cpp \\
  -o /tmp/bc-neon-test && /tmp/bc-neon-test
```

On native little-endian ARM64, compile the same test without the
`neon_model` include path, run it, then run with the argument `bench`
for seven alternating trials of 1,048,576 blocks per format. Do not compare
shim benchmark timings to real NEON timings.

 
## Default snapshot allocator: intrusive returned lists and lazy slab cursor

Keep the original single allocating thread and mutex-protected returns.
Replace the two pointer vectors per size class with intrusive LIFO lists
stored only in released chunks. Adoption still happens under the same mutex
when the private list and fresh slab are exhausted. New slabs are issued
via a descending cursor, not initialized with links: this avoids touching
cold pages before the caller needs them. The class limit, chunk size,
alignment, oversized fallback, allocation order and optional atomic pool
are unchanged. This removes free-list vector growth and pointer copies,
not the actual snapshot payload copies in SnapshotCurrentVersion.

Host isolated implementation test: GCC -O3 and Clang ASan/UBSan, each
2,048,000 allocations, eight pooled classes, extra fallback class,
overaligned requests, batch reuse and two concurrent deallocation threads.
The initial linked-slab prototype was revised to avoid eager page touches.
Seven alternating host trials of 512,000 allocations per mode (including
test coordination overhead): median 7.579 -> 7.284 ms on the allocating
thread and 53.590 -> 47.601 ms with two releasing threads. These synthetic
numbers are not frame-time improvements. The tested local reproduction
has the same allocator operations; the integrated Android build, truly
overlapped producer/reclaimer stress, native measurements and game testing
are still pending.

```sh
c++ -std=c++20 -O3 -pthread -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_snapshot_resource_test.cpp \
  -o /tmp/native-snapshot-test && /tmp/native-snapshot-test
/tmp/native-snapshot-test bench
```


## CPU tiled volume texture row addressing

For tiled 3D formats with 2, 4, 8 or 16 bytes per block, the macro
contribution is 512-byte aligned before the final permutation. Precompute
the independent local offsets (16 KiB read-only table) and calculate the
macro row base once. Validate the entire row against the signed offset
limit. The original generic function remains the fallback for 1-byte
blocks and invalid or oversized layouts. Only CPU volume conversion is
changed; no change to the GPU detiler, 2D addressing, swizzle, formats,
quality, guest source range or destination copy logic.

Actual helper regression: 14,359,715 exact offset comparisons against
the original calculation, including exhaustive local permutations,
unaligned pitch/height, random packed row starts, multiple Z tiles,
overflow boundaries and fallback cases. GCC -O3, GCC UBSan and Clang
ASan/UBSan all passed. Seven alternating host trials, 8,388,608 addresses
per trial (128 blocks per row, includes row construction), median
38.159 ms original versus 8.963 ms row path (76.5% less time);
identical checksum 10255545139200. This does not measure texture copying,
GPU work or FPS. Android integration compilation and device profiling
remain pending. The helper and test blobs match the tested local files.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_tiled_3d_row_test.cpp \
  -o /tmp/native-tiled-volume-test && /tmp/native-tiled-volume-test
/tmp/native-tiled-volume-test bench
```

## Rejected recycled constant snapshot chunk-tag prototype

Do not add the experimental per-bank 256-byte generation stamps and
per-recycled-buffer tags to SnapshotCurrentVersion. A local standalone
prototype passed 1,000,000 randomized comparisons (including bank
identity changes, variable prefix lengths and conservative coverage after
prefix extension). However, the host benchmark regressed when several
buffers were in circulation: for 4096-byte prefixes and one-byte updates,
8-buffer same-bank reuse took 106.735 ms vs 47.318 ms for memcpy
(+125.6%), and 64-buffer reuse took 67.930 ms vs 53.481 ms (+27.0%).
Only very short recycling distances benefited. The production pool has
asynchronous retirement and multiple live snapshots; no reliable basis
exists for assuming the single-buffer case. Prototype not integrated or
published; preserve existing snapshot ownership and contiguous copies.


## Fixed-scan native compressor peak window

For sub_82934F00's existing native peak-window helper, replace the
data-dependent monotonic queue with fixed scans. A window of 21 samples
is a suffix of one 21-sample block plus a prefix of the next (or one
whole block). Compute block suffix maxima once, then combine with the
next block's running prefix maximum. Keep all original magnitude
validation, guest read order, address gates, fallback, 255-sample
output and generated final sample unchanged. This adds approximately
550 bytes of temporary stack storage compared with the old queue.
No PCM quality or arithmetic approximation is introduced.

Actual-header regression, GCC -O3, Clang -O3 and Clang ASan/UBSan:
100,000 cases each, exact comparison with the prior header and an
independent naive window scan. Includes random signed magnitudes,
ascending, descending, constant, silent and impulse patterns as well
as rejected infinities and tiny nonzero magnitudes. Benchmarks on
x86-64 host, 131,072 windows per trial, median of seven alternating
trials; assertions enabled and matching checksums:

| Input | GCC before/after (ms) | Clang before/after (ms) |
|---|---:|---:|
| Mixed | 156.878 / 64.780 | 206.342 / 65.069 |
| Random | 328.074 / 65.649 | 335.828 / 87.235 |
| Ascending | 92.749 / 69.233 | 192.477 / 62.983 |

These are isolated window computations, not full compressor or
frame timings. ARM64 compilation, real audio distribution, PCM
integration and device measurements are pending.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/gta4-recomp/src \
  glue/rexglue-sdk-main/tests/regression/peak_fixed_scan/test.cpp \
  -o /tmp/peak-fixed-scan && /tmp/peak-fixed-scan
/tmp/peak-fixed-scan bench
```

 
## Word-at-a-time LZX Intel E8 postprocessing scan

The optional Intel E8 translation pass previously examined every byte of
eligible decoded frames. Search eight bytes at a time with a bounded
unaligned memcpy and a zero-byte mask after XOR with E8; the first set
lane identifies the first marker even if a borrow flags later lanes.
Check the first byte directly for dense markers. Keep the original
operand conversion, four-byte operand skip, curpos updates, final ten
bytes exclusion, enable conditions and frame copy intact. Other byte
orders use scalar scanning. The Android CMake transform chains after
the match and Huffman transforms, checks the existing pinned decoder
SHA256 and unique loop anchor, and falls back to the previous decoder
on mismatch. LIBERTY_ANDROID_FAST_LZX_E8=OFF disables it.

Actual helper differential test: 50,000 synthetic postprocessing frames
per run against the byte scan, comparing complete buffers including
unaligned regions, tails and dense markers. GCC -O3, Clang -O3 and
Clang ASan/UBSan passed. Seven alternating host trials, 64 MiB processed
per trial; matching checksums. Median times (milliseconds):

| Pattern | GCC old/new | Clang old/new |
|---|---:|---:|
| Random bytes | 22.814 / 8.177 | 41.377 / 7.632 |
| All zero | 20.391 / 5.337 | 40.542 / 4.926 |
| E8 every 16 bytes | 21.609 / 20.782 | 31.957 / 21.829 |
| All E8 | 15.028 / 15.123 | 16.934 / 13.119 |

A plain memchr prototype was rejected due to severe dense-marker
regression. The published helper/test match the tested local blob
hashes. These timings only cover the E8 postprocessing pass, not full
LZX decoding. Its frequency in GTA IV streaming, actual Android
integration and ARM64 performance remain unmeasured.

```sh
cc -std=c11 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/system \
  glue/rexglue-sdk-main/tests/regression/lzx_e8_scan_test.c \
  -o /tmp/lzx-e8-test && /tmp/lzx-e8-test
/tmp/lzx-e8-test bench
```


## Pursuit baseline: audio supply and contiguous single-stage filter addressing

The December 7 pursuit capture measured 1803 SurfaceFlinger presentations
over 60.0648 s (30.0009 FPS), median 33.2953 ms, p95 33.3031 ms. The
same baseline's six reported audio windows contained 4223 silent fills
of 11265 blocks (37.49%), with instantaneous queue depth 3--7. These
windows do not establish whether the bottleneck is steady production,
burst demand or a synchronization delay. The separate 60 s self profile
contained 269534 samples; native filter 4753, ramped mix 4690, reverb
4533, sub_82936CE0 2388 and sub_821B0310 2374. Treat samples as CPU
observations, not elapsed callback or frame times.

For the guarded native filter on Android ARM64 with Clang, translate
the contiguous 256-word sample range once in single-stage and bypass
modes. Preserve each volatile word access, guest endian conversion,
sample order, arithmetic, stack state and scratch registers. The
two-stage path and other platforms remain unchanged. The existing
address-domain guard proves the range cannot wrap or cross an alias
window. Host differential fixture uses the exact new memory helper
with a locally reproduced unchanged filter body (same operations).
40,000 blocks compared in all four modes, complete memory and all
state fields; Clang -O3 and ASan/UBSan passed. Seven alternating
20,000-block host trials with Clang -O3 -march=native -ffp-contract=off:
bypass 3.232 -> 2.070 ms, A-only 57.387 -> 39.939 ms, B-only
59.772 -> 40.920 ms, both 93.138 -> 93.198 ms. Preliminary GCC
tests were mixed, so do not enable for GCC or the both-enabled mode.
An alternative double-valued stack cache was rejected: slower in
single-stage runs and differing scratch-register NaN payloads with
exceptional inputs. No filter arithmetic change is published.

Add opt-in audio_report_queue_timing (restart required). It logs
submission count and maximum inter-submission gap, callback count and
maximum gap, total and maximum requested blocks, initially empty
requests, requests that encounter starvation, dequeued blocks, silence
fills, successful credit returns and queue depth maxima. The frame
mutex protects counters; no logging occurs under that mutex. Report
every ten seconds, preserve timing across report boundaries, reset on
flush. No queue length, credit, PCM, scheduling or playback behavior
is changed. Request counts include the original rounded-up demand;
dequeues/silence are attempted before SDL acceptance, not hardware
presentation counts. Diagnostic mode adds clock reads and locking,
so do not use it to claim a normal-build performance result.

Standalone queue helper tests: one million generated events and
report/reset boundary cases, GCC -O3 and Clang ASan/UBSan passed.
The baseline collector retains audio-queue, audio-mixer and audio-xma
lines and numeric timing fields separately from silence totals.
For the next short audio diagnostic add to existing args.txt:
--audio_report_health=true
--audio_report_queue_timing=true
--audio_report_mixer_timing=true
Restart before recording. Full Android compilation, native timings,
device playback and the collector integration remain pending.

```sh
clang++ -std=c++20 -O3 -march=native -ffp-contract=off \
  -I glue/rexglue-sdk-main/gta4-recomp/src \
  glue/rexglue-sdk-main/tests/regression/native_audio_filter_memory_test.cpp \
  -o /tmp/native-filter-memory && /tmp/native-filter-memory bench
c++ -std=c++20 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/include/rex/audio/sdl \
  glue/rexglue-sdk-main/tests/regression/audio_queue_timing_test.cpp \
  -o /tmp/audio-queue-test && /tmp/audio-queue-test
```


## Validate contiguous resampler sample-address runs once

The December 7 pursuit self profile still attributes 2374 samples to
sub_821B0310 (of 269534 total). Prove that the eight monotonically
increasing sample-pair addresses are inside one normal RAM window.
Reject phase wrap, doubled-index wrap and cross-window runs from this
new fast path; the existing per-pair validation is retained unchanged
as fallback. All validation precedes the first read. The original 16
volatile halfword reads, order, final phase/address and lane values
remain unchanged. No resampling or PCM approximation.

Host differential regression: 2,000,000 cases, including all RAM-window
boundaries, phase and offset wrap, arbitrary 64-bit source values and
read sequence/state equality; 1,341,200 accepted, 802,401 eligible
for the new path. Clang -O3, GCC -O3 and Clang ASan/UBSan passed.
Separate host microbenchmark with volatile synthetic sample reads
(two million groups per trial, ten alternating trials per variant):
Clang ordinary RAM 26.922 -> 22.560 ms, near window boundary
26.135 -> 22.204 ms; GCC 30.935 -> 20.431 ms and 31.145 -> 21.129 ms.
Identical checksums. These are isolated x86-64 timings, not Android
performance or frame-time measurements. Actual ARM64 build and
in-game PCM/scheduling verification remain pending.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/gta4-recomp/src \
  glue/rexglue-sdk-main/tests/regression/native_audio_gather_run_test.cpp \
  -o /tmp/audio-gather-run && /tmp/audio-gather-run
```


## Specialize long LZX matches with a two-byte period

The guarded Android LZX match-copy helper previously seeded and
repeatedly doubled the decoded prefix for distance-two matches. For
count >= 24 and distance == 2, read the two initialized bytes once,
replicate the native-endian 16-bit value across a uint64_t, and write
bounded eight-byte chunks followed by the exact remaining tail.
Repeated words preserve the byte pattern on either endian order.
No unaligned typed load/store, overread or overrun is introduced.
Short matches, nonoverlapping matches, other periods and the existing
fallback retain their original algorithms. This is lossless and does
not change streaming data or texture quality.

The broad short-match prototypes were rejected: they improved some
synthetic distributions but regressed others substantially. A
two/four-byte-period prototype also regressed some mixed cases on
Clang; retain only the two-byte specialization.

Actual helper differential regression: 504,112 whole-buffer
comparisons against a byte-by-byte forward reference, including
all lengths 0..256 for distance two at 16 alignments, random
distances, overlap, zero distance/count, and untouched sentinels.
Clang -O3, GCC -O3 and Clang ASan/UBSan passed. Host x86-64
microbenchmark, 1,048,576 matches per trial, median of seven alternating
trials, matching checksums:

| Synthetic distribution | Clang previous/new (ms) | GCC previous/new (ms) |
|---|---:|---:|
| Long, distance two | 44.918 / 25.299 | 46.005 / 27.953 |
| Long, distance four | 33.204 / 33.151 | 35.317 / 36.366 |
| Short, mixed distances | 19.246 / 19.670 | 16.552 / 16.595 |
| Long, mixed distances | 23.717 / 23.577 | 24.262 / 26.457 |
| Mixed lengths/distances | 24.298 / 23.768 | 25.504 / 24.786 |

Clang shows a 43.7% reduction for the targeted operation and a 2.2%
reduction in the mixed benchmark; the short case was 2.2% slower.
GCC long mixed was 9.0% slower. These isolated timings are not a
whole-decoder benchmark or device measurements. Actual LZX match
distribution, ARM64 compilation and performance, integration build
and in-game streaming validation remain pending. The existing
fast-match build switch remains the fallback.

```sh
cc -std=c11 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/system \
  glue/rexglue-sdk-main/tests/regression/lzx_match_period2_test.c \
  -o /tmp/lzx-period2 && /tmp/lzx-period2 bench
```


## Skip known preceding non-hit planes within a NEON batch

In the already guarded sub_822A22C0 plane query (TU 13), the four-plane
batch previously returned only all-pass or not-all-pass. A hit in any
lane caused the scalar loop to start again at the beginning of that
batch. Instead, select indices 0..3 for ordered greater-than lanes,
4 otherwise, and reduce unsigned minimum. Advance r10 and r11 by the
known non-hit prefix. Run the original instruction sequence on the
first hit or the final remaining plane, preserving the final scratch
registers and exit choice. The same four planes are read and evaluated
with the same FP arithmetic and address/count guard. No change to
geometry, collision thresholds or query eligibility. The existing
LIBERTY_ANDROID_NATIVE_PLANES switch still disables the transform.

Actual helper cross-compiled with Clang 17 targeting freestanding
aarch64-linux-android24 (-O3 -ffp-contract=off -Wall -Wextra -Werror).
Assembly contains the original FMUL/FADDP/FSUB/FCMGT sequence and
BSL/UMINV for first-hit selection. Host GCC -O3 and Clang ASan/UBSan
passed 32,736 exhaustive control-flow model cases (every hit mask for
counts 5..14), with identical r10/r11/r8/r6 outcomes. Scalar test
iterations fell from 56,740 to 32,782 (42.2% fewer in this synthetic
distribution); 15,246 cases improved. This is a model of control flow,
not a native NEON execution test or a timing benchmark. The new
reduction adds work on every batch, so workloads dominated by all-pass
or lane-zero hits may regress. The actual original TU length,
fingerprint and insertion anchor were verified at the parent commit.
The checked-in test includes 100,000 AArch64 first-hit arithmetic
comparisons, not executed here. Full generated TU compilation, actual
ARM64 execution and performance, and in-game regression are pending.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/gta4-recomp/src \
  glue/rexglue-sdk-main/tests/regression/native_plane_prefix_test.cpp \
  -o /tmp/native-plane-prefix && /tmp/native-plane-prefix
```


## Experimental partial constant snapshot sharing across versions

The worker currently copies a partial bank when any constant changes,
even if every actual changed range begins beyond the prefix read by
the previous shader. In direct consumed applies, preserve version
identity and whole-bank canonical updates but optionally share the
previous partial snapshot allocation when its entire valid prefix
remains identical. Sorted, prevalidated disjoint ranges establish
the first actual changed offset; unchanged ranges do not disqualify
sharing. Full/zero prefixes, changes within the prefix, nonconsuming
updates and diagnostic/eager-hash paths are excluded. Before a shared
prefix is extended, allocate a fresh copy from the current canonical
bank; never mutate the older allocation. Other extensions use the
original suffix copy. No changes to shader inputs, version tokens,
hashing, upload decisions or queue retirement.

Opt-in, default OFF: `--gta4_native_share_constant_prefix=true`.
Keep the normal baseline OFF until real device A/B testing. The
existing partial-snapshot/upload switches also gate admission.

Actual standalone helper/model regression: 600,000 randomized
transitions in 4096, 3584 and 17-byte banks, retaining 32 old versions;
354,062 shared prefixes and 25,704 detached extensions, old valid
bytes checked repeatedly. Explicit test verifies that shared extension
does not change any byte of the old allocation. GCC and Clang -O3
and Clang ASan/UBSan passed. This is not the full production state
class, allocator or a concurrent renderer test.

Host synthetic microbenchmark: 200,000 versions per trial, 64
retained draws, 4096-byte bank, median of seven alternating trials.
The benchmark allocates fresh vectors, not the real recycling pool;
the counted bytes refer to new snapshot allocations, excluding
suffix-extension copies.

| Distribution | New snapshot bytes old/new | Clang old/new ms | GCC old/new ms |
|---|---:|---:|---:|
| Tail-only changes | 204800000 / 1024 | 28.604 / 1.147 | 26.814 / 0.468 |
| All changes within prefix | 204800000 / 204800000 | 24.238 / 30.400 | 28.804 / 26.640 |
| 75% tail-only | 204800000 / 51200000 | 24.675 / 6.941 | 27.088 / 6.583 |
| Tail-only, expanding shader prefixes | 256000000 / 5120 | 25.191 / 1.197 | 28.167 / 0.899 |

No-hit Clang case regressed 25.4%; actual admission rate, production
allocator savings, synchronization and ARM64 performance are unknown.
The helper and regression match the locally tested blobs. Integration
source-reviewed only; full Android build and device validation pending.
Do not extrapolate these timings to whole-frame gains.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_constant_snapshot_prefix_test.cpp \
  -o /tmp/native-constant-prefix && /tmp/native-constant-prefix
```


## Coalesce retired-command publication and spare-array exchange

NativeCommandRetirer::Retire(NativeOwnedCommands&) previously took the
same mutex once to exchange the spare owner array and again to append the
retired batch. If the spare capacity is sufficient, perform both operations
under one lock. Keep reservation outside the mutex on the insufficient-
capacity path. Construct the empty pending deque element before transferring
any command ownership. Wake the single consumer only on an empty-to-
nonempty queue transition; its wait predicate still covers shutdown and
pending work. The direct Batch&& overload is unchanged. No change to
command addresses, FIFO publication, GPU completion, resource lifetime,
command pool deallocation or the consumer's retirement sequence.

The actual new enqueue helper passed a host regression with GCC -O3,
Clang -O3, and Clang ASan/UBSan. Each run transferred 100,000 FIFO batches
and 1,599,925 unique owners with a concurrent producer and consumer.
Counting mutex tests verified one acquisition with sufficient spare
capacity (previously two), two when reserve is needed, and none for an
empty input; queue-transition notification and pointer identity also
checked. The test models the owner array and consumer, not the complete
renderer or command pool. No measured time or FPS improvement claimed.
Full Android integration build, ThreadSanitizer and actual device
contention measurements remain pending.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror -pthread \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_retire_enqueue_test.cpp \
  -o /tmp/native-retire-enqueue && /tmp/native-retire-enqueue
```


## Cache producer shader texture-mask resolution

Every draw previously looked up the device's active shader state and both
nonzero shader handles in unordered maps. Encapsulate the two maps in a
capture-transaction-owned helper. Cache the active device's stable map
node, selected by SetShader (or a cold resolve), and the last successful
mask per shader stage. A draw on another device uses the original lookup
path without displacing the active-device memo. Re-registering, invalid
metadata, resource release, device destruction and full reset invalidate
the affected memo entries. Both coalesced and non-coalesced shader-state
commands use the same setter. A missing or wrong-stage nonzero shader
still rejects the draw; zero handles and missing devices retain their
original zero-mask behavior. No change to texture captures, vertex
texture rechecks, resource ownership, draw order or title ABI.

Actual helper regression: 6,000,000 differential resolutions in 2,000,000
random mutations/queries, including missing/wrong-stage shaders, device
zero, repeated resolves, registration replacement, release, clear and
100,000 additional device insertions. GCC and Clang -O3 plus Clang
ASan/UBSan passed. Two prior memo designs were rejected because of
worst-case regressions. Host benchmark medians, seven alternating trials
of 2,000,000 operations, equal checksums:

| Workload | Clang previous/new (ms) | GCC previous/new (ms) |
|---|---:|---:|
| Repeated device and shaders | 10.197 / 4.659 | 20.783 / 8.458 |
| Switch devices every 16 draws | 9.018 / 9.238 | 21.539 / 20.758 |
| Switch devices every draw | 10.017 / 9.834 | 22.569 / 20.754 |
| Change pixel shader each draw | 12.622 / 8.097 | 24.787 / 10.427 |

The sixteen-draw device switch case was 2.4% slower in Clang. These are
isolated synthetic map operations, not timings of the actual draw capture
or FPS. All existing producer map mutation sites in graphics_system.cpp
were source-audited and replaced with the helper; actual full renderer
compilation, native ARM64 timing and device graphics regression pending.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_producer_shader_masks_test.cpp \
  -o /tmp/native-producer-shader-masks && /tmp/native-producer-shader-masks bench
```


## Enumerate active producer texture stages directly

The producer's draw capture previously scanned every supported texture
stage, branching on the used-mask bit. Intersect the mask with
kSupportedShaderTextureMask and visit set bits with countr_zero and
clear-lowest-set-bit. Ascending order, unsupported-bit exclusion,
zero-mask behavior, fetch loads, vertex texture rechecks, resource
capture and ownership all remain unchanged. This reduces enumeration
iterations from the stage count to the popcount of the supported mask;
it does not remove any required texture capture.

The standalone enumeration model passed 3,031,616 ordered sequence
comparisons (all low 16-bit masks for each stage count 1..31 and one
million random full-width masks/counts), on GCC and Clang -O3 and
Clang ASan/UBSan. This is not a full renderer regression. No timing
or FPS claim is made; dense masks and ARM64 integration remain unmeasured.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror \
  glue/rexglue-sdk-main/tests/regression/native_sparse_texture_stages_test.cpp \
  -o /tmp/native-sparse-texture-stages && /tmp/native-sparse-texture-stages
```


## Pack fixed-function state hash input in verified contiguous runs

The producer, worker and recorder use a common explicit 49-member
serialization for fixed-function state integrity and memo signatures.
For a standard-layout trivially copyable state, prove every member
offset in the two contiguous runs at compile time. Copy the prefix
ending at depth_bias_representable and the suffix beginning at
color_write_mask, omitting the intervening alignment gap and trailing
padding. All member bytes, order, seed and XXH3 algorithm remain
unchanged. Other layouts use the original member-by-member serializer.
No integrity check, pipeline key or dynamic binding is removed.

Host regression compared 400,000 hashes (200,000 ordinary-layout
and 200,000 deliberately noncontiguous-layout states) against an
independent copy of the original serializer. Random raw floating-point
bits, valid bool values and all serialized fields were covered.
Clang and GCC -O3 -Wall -Wextra -Werror and Clang ASan/UBSan passed.
Host benchmark used the system libxxhash, 4096 randomized ordinary
states, 2,097,152 hashes per trial, seven alternating trials with
matching checksums: Clang 85.206 -> 62.563 ms, GCC 77.552 -> 49.644 ms.
These are isolated x86-64 timings, not ARM64 or whole-frame results.
The test models the fixed-state field layout; full Android renderer
compilation and on-device timing are pending.

The preceding sparse stage enumeration model was also executed locally:
3,031,616 comparisons each with GCC -O3, Clang -O3 and Clang ASan/UBSan
passed.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_fixed_hash_block_test.cpp \
  -lxxhash -o /tmp/native-fixed-hash-block && /tmp/native-fixed-hash-block bench
```


## Specialize single-run compact constant captures

After the original mask and bounds validation, detect a single maximal
dirty run from its start mask. Emit the sole range and assign its bytes
directly; multi-run captures retain the previous reserve and enumeration
path. Zero masks and invalid source/group combinations retain their
original behavior. The actual production delta uses std::vector for
both ranges and bytes. No snapshot completeness or dirty semantics change.

Host regression: 705,600 comparisons against the preceding algorithm,
covering every contiguous mask at group widths 1, 7 and 64, bank sizes
0..64 groups, and 300,000 randomized masks, widths and bank sizes.
Exact acceptance, range order, offsets, bytes and completeness checked.
GCC and Clang -O3 -Wall -Wextra -Werror -march=native and Clang
ASan/UBSan passed. The locally tested header fingerprint matches the
published source. The checked-in test embeds the previous helper.

Host synthetic timings (ms), 1,048,576 captures per trial, median of
seven alternating trials, matching checksums:

| Mask distribution | Allocation | Clang before/after | GCC before/after |
|---|---|---:|---:|
| Single run | reused | 23.987 / 21.062 | 20.585 / 20.686 |
| Single run | fresh | 49.954 / 50.659 | 48.761 / 49.139 |
| Random | reused | 187.114 / 185.564 | 95.905 / 93.511 |
| Random | fresh | 206.982 / 207.675 | 138.148 / 137.952 |
| 75% single run | reused | 64.569 / 56.567 | 36.294 / 35.651 |
| 75% single run | fresh | 105.494 / 98.404 | 75.202 / 77.642 |
| Sparse random | reused | 58.934 / 56.352 | 29.138 / 29.773 |
| Sparse random | fresh | 75.710 / 72.956 | 51.433 / 48.590 |

Results are mixed, particularly for GCC and fresh allocations. Do not
infer a frame-time gain or assume the mask distribution in production.
Full renderer compilation and actual ARM64 timings remain pending.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror -march=native \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/compact_constant_single_run_test.cpp \
  -o /tmp/compact-single-run && /tmp/compact-single-run bench
```

## Reuse device translation inside a synchronous command capture

ValidateAndCopyCommand resolved the same guest device up to four times
and translated its guest address up to three times for an indexed or
ordinary draw. Resolve and translate once for draw/clear, retaining a
local span of the same device memory. The inspected Memory::LookupHeap
implementation selects a fixed heap by the guest address; TranslateVirtual
adds the heap's host-address offset. The span is not a byte snapshot and
is never retained across commands. Constant, surface, stream, index,
bulb and texture reads retain their original positions and sequence.
Non-draw/clear commands do not translate a device. The initial null
translation check remains; the later identical checks are removed.

Source audit and remote diff verification only. Normal renderer lifetime
must keep the guest mapping stable during synchronous capture, as it
already must during reads from the original local spans. Full compilation,
device regression and performance measurement remain pending. No measured
frame-time improvement is claimed.


## Group LZX Huffman length bucketing for Clang

The existing canonical table builder scans the code-length array in
descending symbol order and branches on every byte. Under Clang, skip
eight-byte groups of all-zero lengths and bucket every byte in the
remaining groups, including zero and invalid lengths. The head array
covers all 256 possible byte values; only buckets 1..16 are consumed.
Ascending traversal order, direct packed/unpacked entries, indirect
nodes, incomplete/oversubscribed return codes and table writes are
unchanged. The additional head storage is 478 bytes. Bounded memcpy
loads eight bytes only when eight remain. GCC retains the old builder:
the grouped prototype regressed on dense trees with GCC. Existing
Android fast-Huffman build switches remain available.

Actual header regression: 16,000 full-table and return-code comparisons
against the previous builder, including valid balanced/random deep trees,
shuffled and clustered lengths, packed/unpacked mode, and malformed or
empty length arrays. Clang 17 and GCC 14 -O3 -Wall -Wextra -Werror,
and Clang ASan/UBSan with recovery disabled, passed. The actual header
also compiled to AArch64 Android-target assembly with Clang 17 and
minimal header declarations, with the hosted compilation emitting a
64-bit load and zero test rather than a memcpy call. This was not a
complete NDK build or ARM64 execution.

Host Clang benchmark: 20,480 table builds per trial, median of seven
alternating trials, identical checksums (milliseconds):

| Alphabet / active symbols | Distribution | Previous / grouped |
|---|---|---:|
| 250 / 200 | shuffled | 13.540 / 12.850 |
| 2576 / 320 | shuffled | 78.157 / 47.268 |
| 2576 / 650 | shuffled | 143.653 / 58.957 |
| 2576 / 1800 | shuffled | 218.404 / 106.508 |
| 2576 / 320 | clustered | 36.217 / 20.553 |
| 2576 / 2576 | clustered | 140.637 / 136.362 |
| 2576 / 2 | clustered | 22.784 / 5.683 |
| 250 / 2 | clustered | 5.351 / 3.499 |

Rejected prototypes included direct-table fill specializations, a
two-pass contiguous bucket array, per-symbol zero-group probes and
ungrouped branchless bucketing (the latter regressed on clustered
sparse trees). No full-decoder speedup, frame-time gain or device
audio improvement is claimed. Real compressed assets, full Android
integration and thermal performance remain pending.

```sh
clang -std=c11 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/system \
  glue/rexglue-sdk-main/tests/regression/lzx_huffman_grouped_test.c \
  -o /tmp/lzx-grouped && /tmp/lzx-grouped bench
```

The audio hotspot sub_82936CE0 was also source-audited: its two
32-iteration, eight-sample loops perform cascaded scalar filters
and repeatedly load the gain at object offset 60. Do not hoist this
gain without a proven alias/lifetime guard or replace its double-FMA
followed by float rounding with approximate arithmetic. No audio
DSP change was published in this iteration.


## Remove redundant scalar FP-mode checks in sub_82936CE0

The December 7 pursuit profile attributed 2,388 self samples to this
function. The two eight-sample inner loops each iterate 32 times per
active channel. An existing disableFlushMode call after sub_8218FB98,
and a second before loading channel history, dominate both loop entries.
Neither loop calls a guest function or changes FP mode. Remove only
the disableFlushMode check at each loop label (32 dynamic checks per
processed channel); all other checks, arithmetic, loads, stores, scratch
registers and exit logic are retained. Do not cache the gain at object
offset 60: its alias/lifetime conditions have not been established.
This is not yet a native replacement of the cascaded filter arithmetic.

Android build-copy pass, default ON:
LIBERTY_ANDROID_NATIVE_AUDIO_FILTER2=OFF restores the unmodified loop.
It chains after the last enabled filter/peak/reverb transform of TU 74.
The complete original function is guarded by length 27168 and FNV-1a
0x0afcbe7ba01165bc; changed or ambiguous functions preserve input.

Validation in this iteration: independently checked the actual remote
function fingerprint and both unique anchors, and verified that the
transformed function differs only by the two check lines (62 bytes).
The published Python tool and test match the locally checked versions.
Seven synthetic transform/guard checks and CLI fallback passed locally.
An isolated CMake/Ninja harness with stub predecessor transforms passed
all 16 combinations of filter/peak/reverb/filter2 enable switches,
selecting exactly one TU and preserving fallback output. The full
generated TU was not available locally, so the checked-in actual-TU
Python test section was not executed here. No full NDK build, PCM
comparison on Android, timing or FPS improvement is claimed. The
compiler may already eliminate some redundant mode checks.

```sh
python3 glue/rexglue-sdk-main/tests/regression/native_audio_filter2_transform_test.py
```


## Separate the two common constant snapshot banks

ConstantSnapshotPool previously used one mutex for all bank sizes and
looked up a size-specific vector under that mutex on every checkout and
return. Route the actual 4096-byte vertex and 3584-byte pixel banks to
independent bounded LIFO pools, each with its own mutex and 8192 pointer
slots. The original size-list path remains for other sizes. There is
no change to payload copying, version identity, prefix handling, shared
ownership, allocation of missing buffers, or the per-size retention
limit. Final-owner destruction is still the only path returning an
owned buffer. The new banks live for the process lifetime, like the
version allocator; their pointer arrays reserve approximately 128 KiB
combined on 64-bit hosts, without allocating the payloads in advance.
Overflow deletion occurs outside the bank lock.

The actual new bank header passed Clang and GCC -O3 -Wall -Wextra
-Werror, and Clang ASan/UBSan with recovery disabled. Each test checked
capacity/overflow, exact LIFO order, size routing, and 400,000 concurrent
operations across four threads, tracking unique checkout ownership and
verifying payload bytes before return. Seven alternating synthetic host
trials, 250,000 checkout/return pairs per thread (ms, medians):

| Workload | Clang previous/new | GCC previous/new |
|---|---:|---:|
| One thread alternating banks | 4.198 / 3.448 | 3.693 / 3.542 |
| Two threads on separate banks | 21.989 / 13.229 | 21.836 / 13.771 |
| Two threads alternating banks | 50.301 / 18.755 | 37.555 / 21.848 |

These isolate pointer-pool operations and omit identical payload copies
and shared_ptr control-block allocations. The benchmark constructs
local pools and does not reproduce the production thread/retirement
distribution. The production routing was source-reviewed, not compiled
in the complete renderer. Full Android integration, gameplay and
device performance remain pending. No claim of milliseconds saved per
frame.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror -pthread \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_constant_snapshot_banks_test.cpp \
  -o /tmp/native-constant-banks && /tmp/native-constant-banks bench
```


## December 7 pursuit: packed reverb dots and guest mixer scheduling A/B

Latest device baseline (separate from simpleperf): 1803 display presentations
over 60.0633 seconds, p95 33.3007 ms, max interval 58.2625 ms, 34 intervals
over 33.333 ms. No engine cadence samples. Six audio reports contain
4096 silent blocks of 11246 requested (36.42%); mixer callback means
8264--8573 us vs 5333 us per 256-sample 48 kHz block. Max callback 39208 us.
These timings include waits and scheduling, not exclusive CPU time.
The 269393-sample self profile places 32098 samples on XThread26B60E40:
ramped mix 4765, reverb 4570, contiguous A-only filter 4264,
sub_821997F8 2812, sub_82936CE0 2404, resampling 2301, peak 2236.
The separate callgraph identifies its entry as sub_821909D0.
The baseline thread list shows this guest thread at nice -4, while host
Audio Worker and XMA Decoder already run at -16. Do not infer that
raising host Audio Worker priority alone prioritizes the guest DSP.

### Packed reverb

Extend the existing fingerprint-guarded reverb transformation. The actual
v2/v3 permutation masks are loaded once; check their exact eight 32-bit
words before using the specialized path. FourDot4 returns the four dot
products in host lane order (v13,v27,v26,v25). The two VPERMs followed
by VMRGHW select (v13,v26,v27,v25). When the masks match, directly
reorder these four lanes and materialize the required v13 splat and
v12 sum. Preserve the guest store and r9 update at their original points.
The three other dot scratch registers v25/v26/v27 are function-local,
not returned, and overwritten before the next use. All other masks
retain the previous batched-dot and generic permutation path.
No floating arithmetic, feedback, delay sizes or PCM sample order change.

Actual guard and standalone scalar reference passed 1000000 arbitrary
32-bit lane cases and 256 one-bit mask mutations, with GCC, Clang -O3,
and Clang ASan/UBSan. Native lane helper cross-compiled freestanding for
aarch64-none-linux-android29: REV64 + UZP1. The regression's NEON-specific
assertion has not been executed on ARM64. All three existing replacement
anchors, new four anchors and whole-function fingerprint independently
verified against current generated source; generated control-flow labels
are unchanged. The full transformed TU has not been compiled here.
No device timing or end-to-end audio equivalence claim.

### Scheduling experiment

Add restart-only --gta4_android_guest_mixer_priority=true (default false).
Only a guest thread with title 545407F2 and start address 821909D0 is
eligible; if guest priorities are ignored, retain normal behavior. At
startup request nice -10 only when current nice is less favorable; on
query failure leave scheduling unchanged. Subsequent guest priority
updates respect the same host floor, without modifying the guest-visible
priority. Log the actual system call result. No affinity, realtime
scheduling, clock, GPU or thermal overrides. A failed permission request
does not stop the game. The actual policy helper passed GCC, Clang and
ASan/UBSan across all 40 Linux nice values and explicit title/entry/guest
checks. Integration source-reviewed only; test the actual scheduling
result, audio supply and frame pacing on device.

### Mixer A/B without rebuilding

The previously implemented memory-order NEON ramped mixer is now
compiled alongside the original path on Android ARM64. Restart with
--gta4_native_audio_ramped_mix_neon=true to select it. The old CMake
LIBERTY_ANDROID_NATIVE_RAMPED_MIX_NEON option only chooses the default
(default OFF); the runtime cvar can override it. Existing address guards,
four gain recurrences, separate multiply/add, stores and final registers
are unchanged. Test these two experiments separately, not together on
the first run, at identical game settings and thermal conditions.
Do not assume instruction-count savings imply faster whole callbacks.

Rejected local prototypes: compact single-stage filter recurrence
preserved 40000 finite blocks but 4474/10000 arbitrary raw-bit cases
differed and Clang x86 benchmark regressed from 39.897 to 52.517 ms.
Native-order non-accumulating scale loop preserved 50000 finite blocks;
Clang x86 had 2/10000 raw-bit mismatches (GCC zero), and no ARM64
execution was available. Neither prototype was integrated. Preserve the
original routines pending better differential and performance evidence.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/gta4-recomp/src \
  glue/rexglue-sdk-main/tests/regression/native_reverb_pack_test.cpp \
  -o /tmp/native-reverb-pack && /tmp/native-reverb-pack
c++ -std=c++20 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/system \
  glue/rexglue-sdk-main/tests/regression/android_gta4_mixer_priority_test.cpp \
  -o /tmp/mixer-priority-test && /tmp/mixer-priority-test
```


## Share immutable environmental revisions across the worker and recorder

The worker stored EnvironmentalDataV2 by value (528 bytes) in one device
map and the associated XXH3 hash in another. Every composite-postfx draw
and Present copied that value into a new shared allocation; frame handoff
also copied every device's value. Store one immutable shared allocation
and the same capture hash together per UpdateEnvironmentalData command.
All draws/Present that observe that revision retain the allocation, and
the recording map copies the small entry rather than the data. Update and
device reset/destruction replace or erase only the current entry, not
any command-owned revision. The hash is still computed from the original
update.data bytes with the same XXH3 call. Diagnostics continue reading
the frame's recording map. No change to update frequency, source_sequence,
environmental field values, temporal math, graphics options or title ABI.
A revision that is never consumed now allocates at update time; a single
consumer saves no data allocation, while repeated consumers avoid one
allocation and 528-byte copy each. Ownership remains shared and immutable.
The renderer's data uses were audited for mutation and pointer-identity
comparisons; none found in the reviewed graphics_system.cpp/header and
its direct included .inc files.

Actual helper and standalone test passed GCC and Clang -O3 -Wall -Wextra
-Werror and Clang ASan/UBSan. The test uses a 528-byte trivially copyable
payload, 300000 randomized device updates, map copies, removals, resets
and captures, plus retained revision reads on a separate thread after the
maps have cleared. Seven alternating host trials, 100000 revisions per
trial, identical checksums (ms, medians; isolated captures/destruction,
not whole renderer or device measurements):

| Draws/revision | Clang previous/new | GCC previous/new |
|---:|---:|---:|
| 1 | 2.716 / 2.671 | 3.739 / 3.841 |
| 2 | 4.283 / 3.391 | 6.537 / 5.042 |
| 4 | 7.541 / 4.881 | 11.351 / 6.870 |
| 16 | 42.540 / 14.902 | 56.527 / 17.755 |

The full graphics_system translation unit and Android device remain
unverified. The benchmark omits map lookup, hash computation, interthread
reference-count contention and the game's update-to-draw ratio.

Two local compact constant-capture prototypes were rejected. Pre-sizing
the multi-run byte vector and copying directly passed 705600 differential
cases, but Clang fresh sparse captures regressed from 20.178 to 23.196 ms
and GCC fresh random captures from 39.269 to 45.169 ms (262144 captures
per trial). An inline single-range container passed the same comparisons
but added branches and larger objects; Clang reused single-range
captures regressed from 5.641 to 6.718 ms and reused mixed captures from
13.267 to 15.187 ms. Fresh single-range cases benefited but the actual
renderer recycles storage; neither variant is integrated.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror -pthread \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_immutable_snapshot_test.cpp \
  -o /tmp/native-immutable-snapshot && /tmp/native-immutable-snapshot bench
```


## Index assembled frame owners directly during texture preparation

PrepareFrameTextures previously allocated a pointer vector and walked the
entire frame to fill it even when the worker supplied the assembled counts.
Use a synchronous indexed view of the existing NativeOwnedCommands array in
that case. The non-assembled path still builds the same parent/prefilter
pointer order, including temporal draws. Resolve-swap lookahead and recorder
prefetch use the same view, with the same indices. It owns no commands and
does not extend their lifetime; nested descriptor-backend fallback calls
have independent views. The existing recorder ownership must keep the
owner array and prefilter links stable during preparation. No change to
descriptor ordering, GPU commands, resource ownership or quality.

Standalone helper: 3,249,525 exact pointer comparisons (12,000 randomized
frames, both modes, empty and nested views, lookahead checks) passed Clang
and GCC -O3 -Wall -Wextra -Werror and Clang ASan/UBSan. Seven alternating
host trials, 4096 construction/scan repetitions per trial, matching
checksums; timings in ms, median:

| Commands | Clang previous/new | GCC previous/new |
|---|---:|---:|
| 512 | 1.861 / 1.147 | 2.441 / 1.205 |
| 2048 | 7.584 / 5.063 | 9.810 / 5.413 |
| 8192 | 30.864 / 21.438 | 40.171 / 21.326 |

Synthetic frame uses stateful unique_ptr owners and a tiny command payload.
This measures list construction and simple access, not the full Vulkan
renderer or ARM64; actual benefit may be much smaller. No full NDK build
or device FPS improvement is claimed.

The sub_821997F8 caller was re-inspected: the remaining non-accumulating
64-vector loop operates inside the guest lock and retains its original
implementation. The previously rejected raw-bit mismatch has not been
resolved, so this commit does not change its DSP or locking.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_frame_command_view_test.cpp \
  -o /tmp/native-frame-command-view && /tmp/native-frame-command-view bench
```


## Sparse publication of renderer diagnostic sites

The Android pipeline report ran on the worker every 120 frames after
waiting for the recorder and before handing off the next frame. Four
source-site/reason arrays required 149632 atomic loads per report even
after the earlier nonzero-exchange optimization. Keep the same counters
and log formats, but publish a pending bit on each zero-to-one increment.
The single report consumer scans 2338 bitmap words and exchanges only
marked counters. The source-site increments retain their relaxed counter
RMW; first publication uses release and consumption uses acquire. A mark
racing a report can move a count into the next window, as with the old
concurrent report, and a stale mark can produce an empty exchange. After
writers stop, a final drain retains all counts (modulo the original
32-bit overflow). The bitmap adds 18704 bytes across the four tables.
No GPU calls, barriers, lock policy or audio scheduling are changed.

Standalone helper validation: 2000 exact differential report windows
including a partial final word and 1600000 concurrent increments across
four writers, compared per site. Clang and GCC -O3 -Wall -Wextra -Werror
and Clang ASan/UBSan passed. Host benchmark: seven alternating trials,
256 windows with 8192 increments per window (65536 for the dense case),
65536-slot table, identical checksums, median milliseconds:

| Potential active sites | Clang previous/new | GCC previous/new |
|---:|---:|---:|
| 16 | 41.134 / 23.812 | 40.174 / 18.820 |
| 128 | 32.703 / 20.450 | 31.132 / 17.761 |
| 4096 | 15.717 / 13.805 | 19.423 / 13.103 |
| 65536 (dense) | 87.097 / 116.756 | 98.709 / 120.253 |

Dense traffic regresses; the actual source-line arrays only have a small
number of static increment sites, while split reasons have bounded
possible values. This measures counter bookkeeping plus drains, not a
frame or the whole report. Android integration, ARM64 memory ordering
execution, and any effect on periodic frame drops remain unverified.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror -pthread \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_sparse_site_counters_test.cpp \
  -o /tmp/native-sparse-sites && /tmp/native-sparse-sites bench
```


## Direct append of raw GPU-detile payloads and skip unused font hashes

The raw GPU-detile path previously resized (zero-filled) each appended
guest span and then copied over all of its bytes. When the aligned
append offset equals the current payload size, construct the bytes
directly through the vector range insert. Keep the old resize/copy
path for padding, preserving alignment and zero-filled gaps. The guest
span is validated by the existing caller and disjoint from the host
vector. No change to CPU conversion, mip ordering, detile jobs,
dimensions, content identity, resource ownership or texture quality.
Vector capacity growth may differ from resize.

Ordinary non-font captures also computed an unused stock-font hash of
up to 262144 bytes, in addition to the full content hash. The only
consumers of the stock hash are the vector_font_index branch and the
replacement-font branch, which requires the former to obtain an atlas.
Skip the non-candidate hash, leaving the original candidate-specific
core::StockFontIdentity, full content hash (including GPU-detile salt),
exact payload comparison, and font diagnostics intact. This second
change was source-audited only; no separate timing claim.

Actual append helper regression: 90000 whole-payload comparisons
including padded and unpadded appends, empty spans, reused capacity
and nonzero source offsets. GCC and Clang -O3 -Wall -Wextra -Werror,
and Clang ASan/UBSan with recovery disabled passed. Host synthetic
benchmark, 1024 four-mip captures with full XXH3 per trial, seven
alternating trials, medians in milliseconds, identical checksums:

| Largest mip | Allocation | Clang previous/new | GCC previous/new |
|---:|---|---:|---:|
| 4 KiB | fresh | 0.473 / 0.438 | 0.474 / 0.416 |
| 4 KiB | reused | 0.398 / 0.349 | 0.406 / 0.379 |
| 64 KiB | fresh | 17.499 / 18.192 | 16.501 / 15.674 |
| 64 KiB | reused | 7.007 / 6.510 | 6.868 / 6.265 |
| 256 KiB | fresh | 34.143 / 31.281 | 34.174 / 30.739 |
| 256 KiB | reused | 28.164 / 24.515 | 28.147 / 24.757 |

Fresh 64 KiB regressed on Clang; other synthetic cases improved.
These are host allocator/copy/hash measurements, not frame timings,
and neither Android libc++ nor actual guest texture distribution has
been measured. Full renderer compilation and device validation remain
pending.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_raw_texture_append_test.cpp \
  -lxxhash -o /tmp/native-raw-texture-append && /tmp/native-raw-texture-append bench
```


## Vectorizable index conversion when masked-index tracing is disabled

The renderer converts guest big-endian index buffers for ordinary indexed
draws and triangle-fan expansion. Both callers have distinct source and
destination vectors. Separate the 16-bit byte swap and 32-bit byte swap
plus the exact existing 24-bit Xenos index mask into simple loops without
a per-element trace branch. The 32-bit fast path requires configured,
disabled native diagnostics; the unchanged diagnostic path remains for
enabled or not-yet-configured tracing, preserving warning limits.
The trailing incomplete element is copied unchanged. No modification of
index counts, topology, restart handling, GPU uploads or geometry quality.
No explicit NEON instructions are required: the loops permit compiler
vectorization.

Actual helper regression: 200000 whole-output comparisons with random
source/destination alignment, arbitrary source bytes, both widths,
empty buffers, partial trailing elements and untouched sentinels.
GCC and Clang -O3 -march=native -Wall -Wextra -Werror and Clang
ASan/UBSan passed. Host synthetic benchmark with a reconstructed prior
loop and a stub for disabled diagnostic handling, 4096 conversions of
64 KiB per trial, seven alternating trials, matching sampled checksums,
medians in milliseconds:

| Input | Clang old/new | GCC old/new |
|---|---:|---:|
| 16-bit | 39.028 / 6.511 | 57.573 / 6.963 |
| 32-bit clean | 36.948 / 6.789 | 31.172 / 7.188 |
| 32-bit arbitrary high bits | 120.810 / 6.842 | 100.032 / 6.900 |

The benchmark is an isolated x86-64 loop comparison; the reconstructed
diagnostic callback and optimizer behavior may differ from production.
The actual renderer converts each cached payload only on first use,
not every draw. Android compilation, ARM64 timing, coverage and
end-to-end frame impact are unverified.

```sh
c++ -std=c++20 -O3 -march=native -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_index_conversion_test.cpp \
  -o /tmp/native-index-conversion && /tmp/native-index-conversion bench
```


## On-foot touch ergonomics and weapon-aware attack

Move Run to the previous unarmed Attack primary slot (0) and Attack/Fire
to the previous Run slot (3), retaining those positions for firearms and
melee. Aim, Jump and Enter retain slots 1, 2 and 4; move Reload and Cover
to unused primary slots 5 and 6. Phone/vehicle/map/script layouts and
existing user-saved placements are not reset. Increase the gameplay look
gain from 72 to 216 units per logical pixel (before the native signed
axis limit), preserving polarity, timestep normalization and explicit
invert-Y. Script/parachute look gain and scope pinch gain are unchanged.
The native camera still has a maximum stick-driven speed, so 3x gain is
not a claim of 3x rotation speed.

Read the equipped weapon's native weapon-info fire type (same bounded
table used by the inventory-cycle predicate). Fire type 1 is treated
as melee instead of a firearm; unreadable data retains prior behavior.
On-foot armed Attack combines the original RT or B attack with LT using
the existing lock-on threshold logic, for held contacts and short taps.
Unarmed B is unchanged. Weapon transitions cancel only pending Attack
contacts/pulses; no stale attack is transferred to a different weapon.
Aim-only and vehicle controls remain independent. The game still owns
target selection and animation admission; no physical controller mapping
or rendering/audio optimization has changed. Regression assertions added
for stable positions, combined triggers, alternate aim range, weapon
transition, melee B+LT and cancel. Full host suite and device testing
remain required; no claim of working melee animations before validation.

## Melee lock-on prerequisite (touch Kick/Block)

Rockstar's Xbox 360 manual maps LT to target lock-on, X to kick, and A to
block/dodge in melee. The prior device trace showed a successful scoped
native group decode (block=255) but aim=0 and admitted=0 in sub_823C4890.
Keep the verified group-62/63 route rather than emitting global X/A, which
would also jump or sprint. A deliberate Kick/Block contact now requests the
same native LT lock-on range as Aim. If LT was not already present in the
previous frozen pad, first publish LT alone, carry a short tap over one
poll, then deliver the melee record while LT remains held. Existing manual
LT allows immediate delivery. Release/cancel and weapon transitions clear
requests; do not force target or animation admission. The alternate aim
range is respected and ordinary jump/run, physical controls, phone/map and
vehicle input remain unchanged. Regression coverage exercises these paths.
The lead poll provides an acquisition opportunity, not a guarantee of
retail target acquisition; verify actual animation and admission on device.

## Contextual melee cluster and modal menu navigation

Restore the primary melee cluster: Punch stays in the new Attack slot,
Kick and Block replace Jump and Run, and Aim remains available. Keep scoped
melee records and automatic LT; cancel displaced movement contacts/pulses.
The police computer profile previously bound directions to raw group 0 and
confirm/back to semantic group 2 only. Explicit menu buttons now also emit
the matching native pad and resolve equivalent raw/semantic queries only in
the verified active script. Shared menu phases and taxi selection/back use
the same route. Unknown admitted interactive contexts get native A/B,
D-pad and Pause while retaining exact prompt controls. Do not force generic
script queries or relax cutscene/loading/disabled-gameplay admission.
Regression cases added; actual device validation is required.

## Supplemental touch pictogram coverage

Audit the shipped PNG set against the semantic action table and the script
help labels (including PICK UP). Use a common label resolver for generic
prompts and specialized activities; ambiguous labels remain visible. Map
static IDs to existing or generated resources, not nonexistent weapon_N
files. Original 128x128 transparent pictograms are generated by a standard
library Python script at Android resource staging; preexisting PNG art wins.
No input routing or control placement changes. Unknown prompts get a neutral
interaction icon plus their original label. Device visual check is required.

## Touch icon semantic review

Reviewed the existing PNGs and supplemental glyph definitions; prioritize
recognizable silhouettes at thumb-button sizes rather than abstract arrows.
Kick now has a planted foot, extended striking leg and impact marks; Crouch
has a lowered head, bent torso and folded knees. Pick Up shows a hand lifting
an object; Put Away shows an object entering an open pocket/container. Other
revised glyphs include cover, eye/view, drinking, throwing, parachute detach,
smoke, weapon selection, back and reset. Add distinct activity symbols for
rotation, power, opponent, dancing, golf swing, cork removal and placing a
ball. Refresh legacy Free Aim, Look Behind and Reload intentionally during
staging; preserve unrelated art and every existing input binding. Ambiguous
controls retain a visible text label. Resource staging clears old generated
PNGs and the APK's lastUpdateTime stamp triggers resource re-extraction.
Device validation of final visual appearance remains required.

## Playability pass: non-modal melee controls and rendered icon review

Melee adds a compact adjacent Kick/Block pair above the action cluster,
without replacing Run, Jump, Aim or Punch. Existing native bindings and
held movement contacts survive entering melee. A collision-aware search
avoids HUD reservations, ordinary controls and radar, with compact fallback
for constrained viewports. Reduce the previous 3s grace to 900ms; held or
queued melee input retains its controls so a short tap survives the LT lead.
Regression fixtures check stable primary positions, held sprint across
combat entry, the additional pair, and prior scoped melee admission.

Render all 53 generated glyphs as real PNGs and inspect at 64px over a dark
background. Refine kick, crouch, pick up, put away, reload, throw, look behind,
parachute deployment/detach and smoke. Preserve the remaining clear symbols.
No changes to game rendering or physical-controller mappings. Hardware
validation is required, especially whether the native task exits promptly.

## Restore stock Android population and reduce resampler address translation

Android launch and internal fallback population defaults are now 1.0 for
traffic, parked cars, ambient and scenario pedestrians. Adaptive ambient
population defaults OFF; the explicit option remains available. Desktop
population defaults remain unchanged. Existing Android args.txt files migrate
the exact former 0.4 launch values to 1.0 and remove exact persisted legacy
0.4 config lines. Other explicit custom values remain intact. The original
guest setters still own population and mission suppression. No draw-distance,
quality, simulation or script changes are made by this restoration. At
identity scale with diagnostics disabled, skip reading/scaling/writing the
already-correct guest value; with diagnostics enabled retain existing logging.

For sub_821B0310's already-validated eight-pair resampler gather, construct
one run-specific volatile big-endian halfword reader using REX_RAW_ADDR on
the first address. The existing window, phase-wrap and offset-wrap guards
prove that all selected halfwords share the same linear RAM mapping. Keep
all sixteen reads, their order, last address, final phase and lanes. The
old per-pair reader remains the fallback for non-contiguous valid runs;
the original generated function remains the fingerprint-drift fallback.
No audio arithmetic, queue or DSP quality change. Local standalone fixture:
2,000,000 independent address/read-sequence comparisons (1,341,200 accepted,
802,401 translated runs) and 100,000 actual volatile-memory comparisons
passed Clang/GCC -O3 and Clang ASan/UBSan. No measured Android speedup or
full Android build is claimed. Actual generated TU integration, migration
on an installed APK and full-density pursuit performance require device
validation. The prior mixer-priority and memory-order NEON experiments
remain opt-in until individually measured on device.

The independent Kick/Block pair now retains the original three-second
combat grace; Run and Jump remain non-modal. The runtime fixture checks
the deadline. Full controls regression remains pending.

## Unbiased map pin calibration and block-local compressor peak scan

The free waypoint default horizontal correction is now zero (formerly 0.015
of the short screen side). Existing installations migrate the exact legacy
offset. Native selectable-icon snapping uses the original touch, not a
manually corrected coordinate, with a tighter short-side radius of 0.012
(formerly 0.035). Relative pan retains its previous zoom tolerance; absolute
waypoint creation also requires the captured zoom to match within
max(0.01, zoom * 0.00001). The existing mirrored-axis correction and
native waypoint creation/removal calls are unchanged. A tap while zoom is
still changing can be rejected rather than place an inaccurate pin.

With touch tracing enabled, map-pin-stored reports the coordinate read
from the retail waypoint allocation after creation, validated against the
handle at object +4. map-pin-queued reports one native icon-queue sample
per handle, including the candidate UI-mapped center. The latter is not
a measurement of final framebuffer pixels. Four hundred isolated
projection round trips at five zoom scales and four aspect ratios and
the snap-radius checks passed GCC and Clang using the exact published
projection header. The full frontend suite and on-device visual precision
have not been verified.

The compressor peak-window routine now finishes each 21-sample block
before moving to the next, reusing a 21-word suffix array in place of the
275-word array. The magnitude validation, guest read order, fallback on
exceptional inputs, and each of the 255 peak results remain unchanged.
The exact published header and regression (verified by blob hashes)
passed GCC and Clang -O3 and Clang ASan/UBSan: 10,000 blocks, 2,550,000
reference peak comparisons, and 1,650 exceptional-input positions with
no partial output and unchanged read order. A separate 50,000-block
differential fixture passed. Seven alternating synthetic host trials of
32,768 blocks: median GCC 16.281 -> 15.122 ms; Clang 21.585 -> 15.419 ms.
These timings are for the isolated scan, not measured Android frame or
callback improvements. Stock population and graphics settings unchanged.


## Full-density follow-up: surface extent and shader classification memoization

The dense-city 59.8 s CPU capture (255484 samples) reports GtaRecorder
1064 self samples in GetOrCreateSurfaceImage, 480 in ProfileShaderCategory,
383 in ClassifyTranslucentDiagnosticShader and 1527 in memchr (not all
attributable to shader classification). GtaWorker has 1755 self samples
in NativeSnapshotResource::do_allocate and 2590 in memmove. CPU samples
do not establish critical-path or GPU time. SurfaceFlinger did not return
reliable advancing timestamps; the device began at severe thermal status.
The input APK predates these changes.

Cache the copied physical extent of the registered virtual surface in a
64-entry recorder-owned value memo, keyed by handle and logical dimensions
and the published registry revision. A hit avoids the mutex and map lookup;
a miss reads the extent and revision under the existing mutex. Registration
creation/replacement involving a surface, surface erase, and device reset
publish a new revision under that mutex. Texture-only registrations and
erases, and guest-write/host-write ownership changes, cannot change this
geometry. No resource pointers, image lifetimes, sample counts, reflection
registrations, formats, or allocation policy are cached or changed.
A concurrent reader can linearize before a mutation's revision publication.
Android default ON; --gta4_native_surface_extent_cache=false restores the
locked path. The existing recorder/idle-worker serialization is required.

Compute the original shader-family classifications once at shader registration.
The fallback classifier is an ordered OR of independent vertex and pixel
predicates, so the higher-priority of the two separately classified stages
produces exactly the original result (not the minimum enum ordinal).
Keep the existing pipeline-snapshot memo hits; misses now read the shader
metadata rather than scanning filenames. Store the existing translucent
classification's GPU range too. This does not select shaders or change
render passes, culling, population, audio, or image quality.

Standalone host tests:
- exact published extent cache/test headers (verified git blob hashes):
  GCC, Clang -O3 and Clang ASan/UBSan, 1M randomized registry operations
  with two comparisons each and 100000 concurrent producer mutations.
- exact published shader classifier/test bodies (verified git blob hashes),
  host fixture with the GpuRange enumeration reproduced from the production
  header: 105625 exhaustive and 1M randomized pair comparisons; GCC and
  Clang -O3 and Clang ASan/UBSan passed. The full production include graph
  and actual shader registration path were source-reviewed, not built here.

Five alternating isolated host trials, medians in milliseconds:
| Workload | GCC old/new | Clang old/new |
| --- | ---: | ---: |
| 2M stable extent lookups, 16 surfaces | 40.160 / 5.041 | 45.784 / 3.882 |
| 1M shader classification pairs | 194.012 / 1.936 | 220.274 / 20.022 |

The extent benchmark measures mutex/map lookup versus value memo, not
surface creation or rendering. The shader benchmark measures a cache miss
versus string scanning, not the already-cheap pipeline memo hit. No claim of
Android speedup, end-to-end equivalence, or GPU frame-time improvement.
The full Android build and device validation remain pending. The profiled
guest functions in gta4_recomp.73.cpp have substantial scalar/vector math;
their subsystem and all side effects are not sufficiently established to
replace them safely. No native audio change.

```sh
c++ -std=c++20 -O3 -Wall -Wextra -Werror -pthread \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_surface_extent_cache_test.cpp \
  -o /tmp/native-surface-extent && /tmp/native-surface-extent
c++ -std=c++20 -O3 -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_profile_shader_category_memo_test.cpp \
  -o /tmp/native-shader-category-memo && /tmp/native-shader-category-memo
```


## Full-density follow-up: batch constant-bank checkout

The dense-city profile has 529 self samples in ConstantSnapshotPool::Copy,
629 in its final-owner deleter, 1755 in the general snapshot resource
allocator, and 645 worker pthread mutex lock/unlock samples. These symbols
do not establish attribution of all mutex or copy costs to the bank.
The renderer already has a single allocating worker, with releases on
retirement threads. Transfer up to 32 available buffers per fixed-size bank
to an owner-private pointer array under one existing mutex acquisition.
No allocation of new payloads, no change to bytes copied, validity, version
tokens or shared_ptr lifetime. Retain the generic multi-thread-safe Take;
only the existing single allocating worker explicitly calls TakeForOwner.
The shared capacity remains 8192 per bank; up to 31 additional free
buffers per bank can be held privately (about 233 KiB of payload total).
The original path remains available with
--gta4_native_batch_constant_checkout=false; Android default ON.
A runtime disable can leave up to 31 buffers per bank reserved until
checkout is enabled again. No audio, simulation, draw distance or density
change.

Actual header and regression git blob hashes:
04a8332dde6f9aac0576b91fedb691e389108a84,
beaaafe6b75060c3c37befdc2e340e3c34231e00.
GCC -O3 and Clang ASan/UBSan with recovery disabled passed capacity,
exclusive ownership, ordered initial checkout, mixed generic/owner path
and producer/retirement payload checks. Sanitizer run exercised 200000
transfers per mode for 1, 2 and 4 retirement threads (1200000 total).
Five alternating GCC host trials, medians in ms for 200000 transfers:
1 retire thread 156.332 -> 47.084, 2 threads 94.460 -> 70.754,
4 threads 216.714 -> 72.738. Benchmark includes queue and thread
scheduling, touches two bytes per buffer, not the actual shader copying,
control block allocation or Android timing. Full renderer and device
integration remain untested.

```sh
c++ -std=c++20 -O3 -pthread -Wall -Wextra -Werror \
  -I glue/rexglue-sdk-main/src/graphics/gta4_native \
  glue/rexglue-sdk-main/tests/regression/native_constant_snapshot_owner_test.cpp \
  -o /tmp/native-constant-owner && /tmp/native-constant-owner bench
```

The dense-city profile script also preserves raw frame-timeline logs and
reuses the existing engine cadence/stage summarizer when the user enables
--gta4_native_frame_timeline=true. These timestamps are not display FPS
or GPU execution duration, and per-line batching/second-level device
clock boundaries make the window approximate. No changes to launch
arguments are made automatically. A new device baseline is required
before choosing another large change; the original capture predates the
accumulated renderer modifications.


## Dense-city follow-up: compact pipeline memo, sparse texture preparation

The second dense-city capture (checkout 247ca785, 258071 CPU samples)
reports 53.214844 ms median guest interval, 82.720104 ms p95, 18.1878
estimated guest FPS; these are not display presentation timings. Recording
elapsed median/p95 24.720/59.555 ms. Self samples include 1831 in snapshot
allocation, 1271 in SnapshotPipeline, 2783 in PrepareFrameTextures,
2335 in RetireBatch and 2328 in NativeCommand destruction. Self samples
do not establish critical-path time or justify adding inclusive costs.

**Compact pipeline memo:** Android uses one inline entry, allocating the
remaining three only upon a second distinct key. Four-slot insertion
order, exact and signed lookup precedence, owner and lifetime gates,
copy semantics and null-result behavior retained. On overflow allocation
failure, skip memoization, not the draw. Desktop keeps the original
inline implementation. Android A/B fallback:
LIBERTY_ANDROID_INLINE_PIPELINE_MEMO=ON (default OFF).
Actual compact and original header hashes 013194813f03b774be0b8a8ae387aa77df90a03d
and c928ddfe4761121558d77762d805f1c8278fb2c9. Actual differential fixture
51e4f6001134a4e3e341bac27e6cd47b996e6105 passed GCC -O3 and Clang
ASan/UBSan, one million mixed operations including copies, assignment,
reset, NaN, signature collisions and rejected invalid keys. Synthetic
FixedState (64 words plus float), 1544 vs 400 bytes per memo object
(not the full snapshot or ARM64 layout). Five host trials, median ms
for sixteen batches of 8192 memo constructions, stores and signed reads:
one distinct key 10.613/4.840, two keys 17.642/20.241, four keys
24.738/29.087 (old/new). Multi-key overflow can regress and consume
additional heap storage; actual key distribution and Android timing
are not measured. Keep the fallback for controlled A/B.

**Sharded snapshot return lists:** experimental, OFF by default.
Per-size-class return locks; immutable classes release/acquire published,
single owner last-class memo, lazy fresh chunks, no return lock held
during slab growth. No GPU ownership change. Eight classes, original
64-chunk slabs, zero/over-aligned/overflow allocation fallback. Actual
header hash 76e6c61a9507f000284b173d68d7742617b74322 and fixture
64c5e10bc0e0fb9fd15b09f90edfee08429eddb8. GCC -O3 and Clang ASan/UBSan
passed 600000 transferred byte-checked allocations (1/2/4 retirement
threads), 30000 simultaneous-live distinct allocations and 30000
allocate_shared retirements per run. The host benchmark includes queue
scheduling and was highly variable at four threads, so do not enable
by default. Build with LIBERTY_ANDROID_SHARDED_SNAPSHOT_POOL=ON only
in a separate A/B run, mutually exclusive with the atomic variant.

**Paged indexed descriptor stage scan:** Build one complete null key
per PrepareFrameTextures invocation; copy it for each paged draw, and
realize the active bits in ascending order. Per-stage indices and
realization masks are still reset; stable indexed and cached backends
retain their full stage walk and validation. Null resource handles
must remain stable during this invocation (renderer ownership).
Fallback rebuild uses its own invocation and original backend path.
Actual helper 3d3810ccf4a987a4b76d95be0aea157a387202bf and fixture
4dfb21248ff752697cdf4c44f69d6dad64e3bb43 passed GCC and Clang ASan/UBSan,
300000 randomized key comparisons across 1, 16 and 32 stages, including
mask truncation, missing resources and nulls. This verifies isolated
key construction, not Vulkan or renderer integration. No measured
Android timing; full backend fallback and visual validation pending.

**Immediate vertex capture:** Use vector range assign to copy validated
DrawPrimitiveUp guest bytes without redundant zero-fill; retain empty
bounded payload capacity (<=1024 bytes) on recycled commands, using
the existing KeepSmallCommandBuffer helper. Large payloads are still
released. Source-reviewed only in production; retained memory may grow
by up to 1024 bytes per eligible recycled slot. No simulation, audio,
quality or population changes.

Reproducible isolated host tests (from repository root):
```sh
root=glue/rexglue-sdk-main
c++ -std=c++20 -O3 -Wall -Wextra -Werror -I "$root/src/graphics/gta4_native" \
  "$root/tests/regression/native_pipeline_memo_compact_test.cpp" -o /tmp/memo-compact
/tmp/memo-compact bench
c++ -std=c++20 -O3 -Wall -Wextra -Werror -pthread -I "$root/src/graphics/gta4_native" \
  "$root/tests/regression/native_snapshot_resource_sharded_test.cpp" -o /tmp/snapshot-sharded
/tmp/snapshot-sharded
c++ -std=c++20 -O3 -Wall -Wextra -Werror -I "$root/src/graphics/gta4_native" \
  "$root/tests/regression/native_draw_descriptor_sparse_test.cpp" -o /tmp/draw-sparse
/tmp/draw-sparse
```

Do not infer a frame-rate gain from these host tests. Full Android NDK
build, ARM64 correctness, frame pacing and display/GPU timings remain
pending. Native replacements of sub_829134C8 and sub_82914758 are not
implemented; the generated translation unit was unavailable via the
remote source path. The larger command-lifetime redesign, full
constant-ring synchronization review and resource-capture redesign
remain open. Preserve full population and original resource validation.


## Dense-city follow-up: indexed snapshot classes and batched retirement

The latest supplied dense-city profile (247ca785) identified the snapshot
allocator and command retirement among the recurring CPU costs; the profile
predates the compact memo and sparse indexed descriptor changes.

**Indexed size classes:** the default mutex-based snapshot allocator now
indexes rounded sizes up to 4096 bytes using a 256-byte class table.
Larger requests retain exact size lookup. Only the original single
allocating owner creates classes and grows 64-chunk slabs. Slab growth
and fallback heap frees no longer hold the return-list mutex. Add a
size overflow guard; preserve alignment and the eight-class limit.
The alternative experimental atomic and sharded allocators remain
unchanged.

**Scoped returns:** the Android command-retirement thread accumulates up
to 64 eligible storage returns per pool before publishing under one
lock. The scope explicitly names the renderer snapshot pool and
ConstantVersionResource; other resources still use their original path.
Flush on capacity and at scope exit, before retirement reacquires its
queue lock. Destructors, shared_ptr reference counts, Vulkan resource
ownership, and the actual command retirement order are unchanged.
Only the visibility of free allocator storage is delayed. A partially
filled bucket can temporarily retain up to 63 chunks per pool; slab
growth and high-water memory can consequently increase. This is not
a bound on total retained memory. No extra heap allocation for the
batch itself. The named resources must outlive the retirement thread
and its drain; the renderer pool is declared before the retirer and
the constant resource has static lifetime. Atomic and sharded variants
use no-op scopes. Desktop continues to use direct returns.
Android A/B switch: LIBERTY_ANDROID_BATCH_SNAPSHOT_RETURNS=OFF at
native build time (default ON). This disables return batching, not
the indexed default allocator.

Exact header git blob d4c7f168865f8ad114a94189eec7d0f63389db92.
Standalone GCC -O3 and Clang ASan/UBSan tests with recovery disabled:
600000 byte-checked cross-thread transfers per run (1, 2, 4 retirement
threads), 30000 unique simultaneously-live allocations, zero-size,
over-aligned and fallback allocations, and nested scopes across three
pools with duplicate-live-address checks. Fixture blob
8a836d51fdd43ae184d7eeb9a742fe0bf044cf76. The earlier indexed-only
fixture also passed the equivalent transfer and live-allocation checks
before batching was integrated.

GCC -O3 isolated two-thread barrier benchmark, five alternating trials,
median elapsed time for 2097152 storage returns (two pools per iteration):
| Batch size per pool | Direct (ms) | Scoped (ms) |
| ---: | ---: | ---: |
| 16 | 366.20 | 176.50 |
| 64 | 339.62 | 276.75 |
| 256 | 144.47 | 93.23 |
| 1024 | 111.14 | 40.81 |

These are host measurements of synthetic allocate/return cycles using
64- and 128-byte requests, including barrier scheduling, not game CPU
or GPU timing. The benchmark compares direct and scoped returns on
the same indexed allocator, not the original pre-index allocator.
No full Android compile or on-device correctness/performance proof.
The integration in NativeCommandRetirer and the Android initialization
was source-reviewed; do not treat the standalone tests as a full
renderer regression.

```sh
root=glue/rexglue-sdk-main
c++ -std=c++20 -O3 -Wall -Wextra -Werror -pthread -I "$root/src/graphics/gta4_native" \
  "$root/tests/regression/native_snapshot_batch_test.cpp" -o /tmp/snapshot-batch
/tmp/snapshot-batch
c++ -std=c++20 -O3 -Wall -Wextra -Werror -pthread -I "$root/src/graphics/gta4_native" \
  "$root/tests/regression/native_snapshot_return_bench.cpp" -o /tmp/snapshot-return-bench
/tmp/snapshot-return-bench
```

No graphics quality, population or audio changes. Further changes to
constant-ring synchronization, native guest math, and capture buffer
ownership require separate validation. A representative new dense-city
device capture is recommended before making more intrusive ownership
changes; compare worker, recorder, retirement CPU, cadence percentiles,
memory high-water and thermals against the supplied baseline.


## Full-density follow-up: bounded capture storage and constant-bank retirement

The fresh 60 s dense-city capture from checkout 538cf552 contains 250321
CPU samples. Guest cadence 24.6254 FPS estimated, 39.353125 ms median,
55.661614 ms p95; recorder elapsed median/p95 20.036/28.963 ms. Surface
presentation separately reports 30.00 FPS. The producer thread
XThread271ACE40 incurred 291818 minor faults (348201 process total),
with 1552 self samples in CaptureBufferResource and 1329 in weak-count
lock. Recorder had 41005 minor faults; total process major faults 39.
The old profile recorded 195451 minor and 8 major faults, with a different
scene and thermal state. Fault counts alone cannot identify the allocating
call site. The renderer uses indexed-working-set. Neither CPU samples nor
presentation rate prove that all guest frames finish within 33.33 ms.

**Bounded capture payload recycling** (Android default ON,
--gta4_native_recycle_capture_payload=false to disable new checkout):
only the full vertex/index capture path takes storage from a process-life
pool, or falls back to normal allocation. The pool holds no shared or
weak references to resources. NativeBufferResource returns its vector
only on final strong-owner destruction; a temporary captured copy that
exactly matches an existing resource can also return its storage.
Capture, content hash, exact/sampled byte validation, dirty notification,
generation IDs and GPU ownership are unchanged. Try-lock on checkout and
return: contention uses the normal heap path, never waits. Seven capacity
bins, 4 slots each, 4 KiB through 256 KiB; at most 2080768 retained payload
capacity bytes (about 1.98 MiB). On reuse, excess capacity relative to
the new request is limited to min(25%, 16 KiB); that slack belongs to
live allocations and is not included in the free-cache bound. Pool
storage already cached can remain until process exit even when the option
is disabled. Other resource types and oversized payloads are unchanged.

Exact helper/test/benchmark git blobs:
1dd813220a99a50b9500a64493eb890f378d0882,
ae8c30d1e57ea4a7063430ff847ce6032adb0fcd,
ce7c0d075fc28244cdf93ef5c57e00b780d3d172.
GCC -O3 and Clang ASan/UBSan with recovery disabled passed capacity,
size rejection, maximum slack, and 40000 full-byte checked transfers
from one producer to three consumers. Host GCC -O3 benchmark: five
alternating trials, 32768 capture/copy/retirement cycles each,
equal sampled checksums. Median time and process minor page faults:
| Sizes / live depth | Direct ms | Pool ms | Direct faults | Pool faults |
| --- | ---: | ---: | ---: | ---: |
| Fixed 32 KiB / 4 | 22.96 | 23.61 | 40 | 32 |
| Fixed 32 KiB / 32 | 26.29 | 28.28 | 264 | 256 |
| Fixed 32 KiB / 128 | 44.64 | 35.36 | 1032 | 976 |
| Variable / 4 | 377.61 | 211.30 | 233334 | 77658 |
| Variable / 32 | 208.36 | 154.15 | 51200 | 28283 |
| Variable / 128 | 196.67 | 233.13 | 18874 | 13171 |

Variable sizes 4096..262144 bytes. Benchmark deliberately uses Linux host
allocator and single-threaded FIFO replacement; actual Android Scudo,
guest size distributions, overlapping lifetimes and contention may differ.
Some cases regress, despite reduced faults. This is a measured candidate,
not a claim of device page-fault attribution or frame gain.

**Grouped constant-bank returns:** extend the existing Android
LIBERTY_ANDROID_BATCH_SNAPSHOT_RETURNS scope to the actual 4096/3584-byte
payload vectors, in addition to snapshot control-block storage. The
single worker retains the earlier owner checkout batching. The existing
final-owner deleter transfers the raw buffer to a retirement-thread
scope; up to 64 valid pointers per named bank, flushed under one lock
or at scope exit, with excess beyond the original 8192 shared capacity
deleted outside the lock. Other sizes keep original behavior. Named
production banks live for the process lifetime. Non-scoped returns
remain direct; Android scoped dispatch adds a TLS lookup. Up to 63
additional temporarily staged pointers per bank per retirement scope,
about 472.5 KiB payload total per scope; high-water allocation may grow.
No change to bank bytes, hashes, shared_ptr ownership, or rendering.
The existing build switch disables both snapshot and bank return batching.

Actual helper and regression blobs:
58b7049e61197cf656dc10bc561df0a44c1de44c,
d597c0ed1f35cbe66aaddf8ca89fcbd647dd411e.
GCC -O3 and Clang ASan/UBSan with recovery disabled passed overflow,
mismatched size, nested scope, unique live addresses, and 393216 checked
transfers across 1/2/4 retirement threads. Five alternating host trials,
262144 returns per run (1024 pointers per bank, 128 iterations):
| Threads | Direct ms | Batched ms |
| ---: | ---: | ---: |
| 1 | 31.09 | 27.67 |
| 2 | 44.22 | 32.67 |
| 4 | 44.27 | 35.35 |

Barrier-synchronized fixture includes allocation, pointer set validation,
and scheduling; only touches one byte per payload, not full bank copying
or Vulkan. No claim of ARM64 timing.

```sh
root=glue/rexglue-sdk-main
for test in native_capture_payload_pool_test native_capture_payload_pool_bench native_constant_bank_return_test; do
  c++ -std=c++20 -O3 -Wall -Wextra -Werror -pthread -I "$root/src/graphics/gta4_native" \
    "$root/tests/regression/$test.cpp" -o "/tmp/$test"
done
/tmp/native_capture_payload_pool_test
/tmp/native_capture_payload_pool_bench
/tmp/native_constant_bank_return_test bench
```

Production integration was source-reviewed only; full Android build,
on-device visual/thermal validation, actual pool hit rate and frame impact
remain unmeasured. Population, graphics quality and audio untouched.
Do not remove ring synchronization or replace generated guest functions
without complete lifetime or instruction-level validation.


## Full-density follow-up: constant prefix identity and responsive touch camera

The latest supplied dense-city capture (538cf552, 250321 CPU samples)
still records 1069 worker self samples in XXH3_hashLong_64b_default,
1068 in the worker ring placement lambda, 2320 in snapshot allocation,
and 2095 in memmove. These samples cannot all be attributed to constant
prefix hashing or to the critical path.

**Version-local prefix hash memo.** Remove the worker's extra owning
last-version references and attach one exact-length hash memo to each
immutable ConstantStateVersion. The consuming ApplyPrevalidated path
already determines the earliest actual changed range (conservative range
start, not exact byte). If it begins at or beyond a prior hashed prefix,
inherit the scalar hash and byte count into the new version. Writes
inside the prefix, different requested lengths, first initialization
and the deferred update path do not reuse an invalid hash. Hash
calculation remains XXH3 on the same materialized byte sequence.
This does not share or mutate previous storage and does not skip
materialization. The additional version-local memo occupies 16 bytes
on the tested x86-64 ABI; allocator size classes and ARM64 memory
impact are unmeasured. Cache fields are worker-only.

Calculate both shader upload prefixes once in SnapshotDrawConstants
and pass them to materialization, hash and ring placement. Preserve
the previous full snapshot and current-version gates; avoid repeated
SnapshotCurrentVersion calls when the current valid prefix is already
long enough. Keep the worker-ring mutex, bounds, alignment, serial,
deduplication and recorder fallback. Runtime settings are sampled
once for the worker-side draw rather than independently at each
of these operations.

Actual helper and differential test git blobs:
b372e4b33bf905046117200855147f20172028de,
037f4481c440d0cccecf89ca5f805bc49b7c12b5.
GCC -O3 and Clang ASan/UBSan (no recovery) each passed 200000 synthetic
version updates across 4096/3584-byte banks, varied requested prefixes,
old-version comparisons, zero-valued hashes and boundary cases.
61376 updates inherited a valid prefix hash; 195919 actual hash
computations for 200000 requested prefixes in the randomized workload.
This exercises the memo with an independent FNV-style hash callback,
not the full production state class, allocator or XXH3. No frame-time
improvement is claimed.

**Touch camera:** the earlier 216 units/logical pixel can already
saturate the signed 255-unit compatibility axis, so increasing the
gain alone cannot make a saturated swipe turn faster. Raise the
gameplay fallback gain to 648 (3x), and on Android supplement only the
motion exceeding that axis's saturation threshold using the existing
reviewed direct mouse-camera displacement hooks. The fallback native
right-stick/action-record path remains active. The extra displacement
is additive, not a replacement or exact touchscreen angle; its default
gain uses MouseDisplacement scale 3.0 (0.006 radians per sensitivity-
weighted logical pixel at FOV 45, before the retail camera's constraints).
Clamp surplus to 180 weighted pixels per axis per frozen poll. One
sample per camera per epoch; no accumulated backlog. Admission is
limited to on-foot, car, bike and boat gameplay with matching user,
generation, presentation and frozen poll. No extra path for scoped
zoom, phone, script/minigame, map, editor, aircraft or parachute.
The usual gameplay compatibility gain also increases in supported
phone/vehicle/aim modes; the separate sensitivity preferences, polarity,
invert-Y and script/parachute/pinch gain remain. Existing camera
clamps and the physical mouse route stay in place.
Android tuning: --gta4_touch_direct_camera_boost=false disables only
the supplemental route; --gta4_touch_direct_camera_scale=3.0 is its
default (range 0.1..8). No saved control layouts are modified.

Actual arithmetic helper and test blobs:
bfe6895fe4af38cf74f033b509a09af84740155c,
8d2cc940b3af7b27fb4dedfe5c93bd8d0c5ea034.
GCC -O3 and Clang ASan/UBSan (no recovery) passed 200000 signed
overflow checks (both signs per check), variable timestep and
sensitivity, saturation boundaries, invalid inputs and clamping.
Additional runtime regression assertions cover ownership and clearing
on a new poll/cancel, but the full touch runtime suite was not executed
here. Device confirmation is essential: actual rotation speed, direction,
camera blending, aiming and gesture admission are not established by
the isolated arithmetic fixture.

```sh
root=glue/rexglue-sdk-main
c++ -std=c++20 -O3 -Wall -Wextra -Werror -I "$root/gta4-recomp/src/input" \
  "$root/tests/regression/touch_camera_boost_test.cpp" -o /tmp/touch-camera-boost
/tmp/touch-camera-boost
c++ -std=c++20 -O3 -Wall -Wextra -Werror -I "$root/src/graphics/gta4_native" \
  "$root/tests/regression/native_constant_prefix_hash_memo_test.cpp" -o /tmp/constant-prefix-hash
/tmp/constant-prefix-hash
```

Production integration source-reviewed; full NDK build and device
validation remain pending. No reduction of population, visuals or
audio quality. Keep existing ring synchronization pending stronger
lifetime proof.


## Full-density follow-up: shorten command and resource registry critical sections

The supplied dense-city capture (538cf552, 250321 CPU samples) still
contains 2333 self samples in command RetireBatch, 2081 in the command
destructor, 1552 in CaptureBufferResource, and 1329 producer weak-count
lock samples. These are exclusive CPU samples, not a measurement of
mutex wait duration. The profile predates all subsequent optimizations.

**Command slab growth.** The producer's capture mutex already serializes
both NativeCommandPool::Make call sites. When its local slot cache and
shared free list are empty, allocate and initialize a candidate 64-slot
slab outside the shared free-list mutex. Recheck after reacquiring that
mutex: if retirement published enough free slots to satisfy the request,
use those and discard the candidate outside the lock. Otherwise reserve
both pointer arrays before publishing the candidate, as previously.
The lock still serializes all free-list publication, statistics and
capacity changes. Slot layout, stable addresses, recycled command
initialization, retirement order and GPU ownership are unchanged.
Transient cost: one unused candidate slab may be allocated and freed
when returns arrive during growth. No claimed reduction in steady-state
allocation cost or memory high-water.

The exact helper and test blobs are
315b053deb4c32dc907595cef92a8f165582f5b0 and
9b3e2e5ff39e71813b6924e418dab4ad29a6a4b9.
GCC -O3 and Clang ASan/UBSan (no recovery) each passed 100000 growth/reuse
iterations, a deterministic competing retirement during slab construction,
allocation failure and publication/reserve failure. The isolated test
uses the actual production helper and a synthetic slab; it is not a
complete NativeCommandPool integration or renderer test. The deliberate
constructor pause proves the other thread can acquire the lock during
growth; it is not a latency benchmark.

**Resource registry release.** On guest resource release, transfer the
registry's shared owner out of the map, erase via its already-found
iterator, perform the existing cache invalidation and registry updates,
then drop the owner outside the corresponding resource mutex.
The producer still holds command_capture_mutex_. No strong owner is
discarded prematurely. The recorder's bounded unused-buffer sweep also
moves up to 64 evicted owners into a fixed local array and drops them
in order after releasing buffer_resource_mutex_. Registry generation,
use_count eligibility, byte budget, epoch publication and retirement
watch remain unchanged. The array contains only owners already
removed from the registry; their storage can remain alive until the end
of this bounded sweep, or longer if another valid owner exists.
The sampled front-cache path now checks the epoch again before accepting
a hit, including the already-validated-this-frame shortcut; the exact
validation path already did so. A changed epoch takes the slow lookup
path. This avoids accepting a cache hit that observes a published
registry invalidation during its validation. No change to guest byte
validation or quarantine policy. Replacement in the capture map also
reuses the existing iterator rather than repeating the hash lookup.
These changes shorten critical sections; they do not eliminate the
actual resource destructor work. The resource integration was
source-reviewed only, not exercised by the standalone slab fixture.

```sh
root=glue/rexglue-sdk-main
c++ -std=c++20 -O3 -Wall -Wextra -Werror -pthread \
  -I "$root/src/graphics/gta4_native" \
  "$root/tests/regression/native_command_slab_growth_test.cpp" \
  -o /tmp/native-command-slab-growth
/tmp/native-command-slab-growth
```

Full NDK build, runtime controls suite, Vulkan correctness and measured
ARM64 performance remain pending. The next representative device build
should include the accumulated capture recycling, constant-bank return
batching, per-version prefix hashes, camera boost and these lock changes.
Preserve the full-density settings. No change to population, quality,
audio or map behavior in this follow-up.


## Follow-up: replacement publication and texture payload retirement

Commits 7c1ced9747c12c1ab81ac64e5399fb08f82e8e55 and
7b724623d6864514accd94e8a158af59f4c6abd3 extend the previous lock
shortening to buffer capture replacement, guest texture capture replacement
and resolve texture publication. Move the superseded registry owner into
a local declared before the lock, and publish the new resource at the
already-found iterator. The old owner is released after the registry
mutex is released. Keep generation assignment, dirty flags, lifecycle
events and superseded-generation registration under the original mutex.
An unchanged buffer capture copies its matching strong owner before
unlocking and returns the temporary payload to its recycling pool only
after unlock. The full hash and byte comparison remain intact.

Texture eviction also transfers CPU resource owners out of the map into
fixed batches of up to 64 before releasing them, in order, outside the
texture registry mutex. Each candidate still requires its matching
generation and a CPU-produced resource. Normal eviction was already
bounded to 64 images; allocation recovery can span multiple batches and
reacquires the lock between batches. No additional heap allocation for
the owner list. Temporarily retaining removed owners until the end of
a batch delays their possible deallocation, but not registry removal or
epoch publication. The producer-side texture cache now rechecks the
registry epoch after weak ownership acquisition, as in buffer capture.

Source-reviewed published diffs. A local synthetic C++ ownership fixture
ran 1000 iterations with GCC -O3 and Clang ASan/UBSan, covering replacement,
generation mismatch, GPU exclusion, duplicate candidates, external
ownership, multiple batches and destruction outside the tracked mutex.
It is not a compiled production renderer test or a concurrent latency
benchmark. No measured FPS or lock-duration improvement is claimed.
Full NDK build, controls and Vulkan validation remain necessary. The
538cf552 capture predates this entire accumulated series; obtain another
full-density device profile before riskier changes to ownership,
synchronization or streaming. No population, quality or audio reduction.


## Dense city 8bbf60e: allocation churn and sustained thermals

Device capture dense-city-20261209-145137-874827, host checkout 8bbf60e,
60 s CPU-clock at 1000 Hz, 260129 samples, no callgraph. Guest cadence
22.05 FPS (43.46 ms median, 67.09 ms p95); recorder elapsed 21.63/40.02 ms.
Display cadence 30 FPS is not the rate of distinct guest frames.
Process minor faults 275187, major 6; producer XThread2BF75E40 had 226198
minor faults, recorder 31321, worker 4805. Fault counts do not attribute
them to a particular allocator or establish disk I/O. Actual HAL skin
42.8 to 43.9 C, battery 39.5 to 40.2 C, AP 51.5 to 51.8 C, thermal
status 2 at both endpoints. No continuous clocks in this capture, so
cannot establish a thermal-throttling causal estimate. The CPU profiler
and different scenes are confounders. The user's observed fluidity improved.

Capture payload pool: preserve the original 4096-262144 byte capacity
limits, four slots per bin and slack min(25%, 16 KiB). If slack permits
crossing a power-of-two boundary, consider the next bin too; choose the
smallest fitting buffer in the first eligible bin. No larger retained
memory bound and no blocking when the try-lock fails. Local equivalent
Take/Return implementation: boundary, best-fit, slack, 40000 contended
allocations passed GCC -O3 and Clang ASan/UBSan. Published regression
adds boundary and best-fit cases to the original test. Synthetic host
comparison against previous selection, 32768 transfers per trial,
five alternating trials, matching checksums; variable-size live depths
4/32/128 saw hits 12920/11112/11161 become 17455/15279/14703 and median
minor faults 64087/28346/16621 become 29972/23867/12358. Times
290.95/323.95/280.95 ms became 257.81/307.13/277.47 ms. Not Android
measurements or proof of the source of game page faults.

Separate exact-size producer constant-capture banks: the per-command
recycler keeps only 1024 bytes per vector, so full 4096/3584-byte
guest-endian captures otherwise discard their storage on retirement.
Android now returns these allocations to two independent try-lock
banks (128 slots each, max 960 KiB retained payload plus metadata).
The producer takes storage only for complete semantic captures needing
capacity, under the existing recycle-commands switch. Small command
buffers retain the previous behavior; no changes to worker constant
snapshots, byte capture, dirty ranges, version identity, GPU ownership
or synchronization. Cache construction uses static aligned storage
with no heap allocation or destructor registration, to keep noexcept
retirement safe. The two actual tested Git blobs are header
8aa53a259fcdbfc6f573ba9f660f29887c1828c6 and test
221d8cfbf4c69e2e7ad52d89db07352503c63197. GCC -O3 and Clang ASan/UBSan
passed capacity limits and 40000 contended operations. Host sequential
500000-copy fixture (seven trials) showed modest 1-3% CPU time savings
and no reduction in minor faults on this allocator at depths 32/128/512;
do not infer a large game gain. Actual producer capture frequency, hit
rate, PSS and Android integration remain unmeasured.

Optional long-run thermal series: native_baseline.py --thermal-interval
10-300 records timestamped raw HAL temperatures, CPU current/max/hardware
clocks, GPU clocks/ceiling when exposed, and battery data in a separate
sampling thread. Disabled by default. No governor, boost, temperature
override, or graphics/simulation change. Raw access errors retained;
sampling itself can perturb workload, and the thread does not eliminate
ADB/system contention. Source-reviewed; not run against a phone here.
Use a 10-minute matched route with no CPU sampler, identical charge
conditions, graphics, initial temperatures and frame timeline enabled:

    python3 os/android/scripts/native_baseline.py --scene dense-thermal \
      --seconds 600 --thermal-interval 15 --out out/thermal-dense-600s

Repeat at matching settings for A/B; compare elapsed thermal progression
and clock ceilings with guest and display frame cadence. Do not override
OS thermal protections. Next investigate LZX and audio hot loops
(3495 lzxd_decompress, 4585 filter block, 4487 ramped mix self samples),
and worker allocation/copy paths. Existing experimental alternatives
must be compared separately, not assumed beneficial. No FPS, temperature
or power improvement established on device. Full NDK build pending.


## Follow-up: texture capture bandwidth and thermal A/B

The 8bbf60e self profile has 4585 native A-only filter samples, 4487
ramped-mix, 3495 lzxd_decompress, 3043 reverb, 2532 snapshot allocation
and 2863 worker memmove samples. These are not critical-path timings.
The original filter schedule has already been optimized. A local
candidate retained A-only scalar coefficients and history in native
locals for the middle six samples of each eight-sample group, restoring
the original scratch-register schedule for the last sample. A more
aggressive candidate retained the recurrence for the first 31 groups.
The reconstructed original and candidate compared identical finite
output, final stack and FP registers for 20000 blocks with host FTZ/DAZ
on and off. The six-sample candidate saved only about 2% in one host
Clang run (116.223/113.655 ms); the 31-group variant regressed on Clang
(114.493/151.881) and GCC (105.272/116.165). Neither candidate was
committed. Do not replace double FMA followed by single rounding with
approximate float math. The LZX hook's compressed input snapshot also
preserves input/output alias semantics; do not remove it solely because
the decoder subsequently copies into its refill buffer. Further decoder
or native guest function optimization requires a reviewed source and
realistic corpus, not guessing from symbol names.

**Contiguous linear texture append:** default path, only when untiled,
no endian swap or block format conversion, zero packed offsets, equal
visible pitches/heights on both sides, no alignment gap, and exact
validated byte span. Preserve signed source offset limit and vector
bounds. Append immutable guest bytes directly rather than zero-filling
then copying row by row. All other layouts retain the original
zero-filled conversion path. The actual helper/test blobs are
4397ef4dc18577c559739a519278cecbaad71f15 and
e135ed96d4dd797abdc63f054b235d1bc15275af. GCC and Clang -O3 and Clang
ASan/UBSan with recovery disabled passed 50000 exact buffer comparisons
and rejection cases. Host microbenchmark, 20000 copies per trial,
five alternating trials, matching sampled checksums: Clang median
29.977/18.839 ms; GCC 31.360/18.482 ms (resize+memcpy / direct append).
This is a contiguous-copy microbenchmark, not a complete texture
conversion, device power, or frame-rate measurement. The real layout
distribution may substantially limit the benefit.

**Texture capture scratch recycling:** separate bounded pool, opt-in
gta4_native_recycle_texture_payload=true. Only single-subresource
non-font captures, excluding GPU comparison captures. Both converted
and raw scratch vectors return their allocations on duplicate/rejected
captures; published resource returns storage only after its last owner
dies. Retains at most 2080768 bytes of empty vector capacity, separately
from buffer captures, and never waits for a contended cache mutex.
Still copies/initializes exactly the previous logical bytes. Actual
scope header and regression blobs 77a069f8394108b9d7c1d7ccaa438d502020df2a
and 0624971781859708c3ddf4256bbc9e883a032352. GCC -O3 and Clang
ASan/UBSan passed last-owner, move, zero-fill, disabled-path checks
and 20000 fills. Local base pool implementation matched the current
algorithm but its comments/format differed. No device hit-rate,
allocation-fault or thermal benefit measured; OFF by default.

**Renderer spin control:** gta4_native_mutex_spin_attempts (0-512,
default 512). Lowering try-lock attempts can reduce active spinning but
may increase kernel waits and latency. Same mutex and blocking fallback;
no scheduler/clock/governor overrides. Compare 64 versus 512 first;
do not change default before a matched sustained A/B. Test separately
from texture recycling and existing experimental mixer flags.

**Low-overhead CPU measurement:** native_baseline.py reads process-wide
/proc/PID/stat at both ends of the capture via run-as, validates PID
and starttime, and uses the device CLK_TCK if available. Report CPU
seconds per elapsed second, minor/major faults, and approximate CPU
milliseconds per engine frame from separately logged guest cadence.
Missing data does not become zero or an assumed clock rate. Local
equivalent parser/delta tests passed actual host /proc/self/stat,
spaces/parentheses in comm, invalid identity, missing ticks and
backwards counters. CPU time is not energy or GPU time; windows are
only approximately aligned. Full ADB integration remains untested.

Next validation: compare the accumulated default build first at full
density, identical scene, graphics and charge conditions, then separate
A/B for lower spin and texture reuse. Use 600 seconds with thermal
interval 15 and engine timeline enabled, without simpleperf throughout.
A short separate CPU profile remains useful for attribution. No changes
to population, audio quality, graphics settings or thermal protection.
No measured Android performance or temperature gain established.


## Sustained thermal follow-up, 600-second Z Flip 6 capture

Reopened thermal-city-20261209-152824.tar.gz: 38 thermal samples, 11576
logged guest frames, overall 19.258 guest FPS, 49.496/82.877 ms median/p95
guest interval, recorder elapsed 22.061/52.367 ms. 2828.4 process CPU
seconds over 600.303 wall seconds (4.712 CPU seconds/wall second);
799547 minor and 201 major faults. Process CPU time is not energy or
critical-path time. GPU max clock first sampled at 310 MHz at t=31 s;
CPU policies 2/5/7 at 1190.4/1190.4/1248 MHz at t=63 s; MODERATE status
first sampled at t=79 s. At t=174 s the same CPU groups were limited to
844.8/844.8/902.4 MHz and GPU ceiling 231 MHz, sustained through t=594 s.
Policy0 ceiling stayed 1689.6 MHz. The device was USB-connected with
battery level 100% at the initial sample; actual current/charge
conditions may affect temperature. Scene variation prevents a causal
estimate of FPS lost to thermal restrictions. The archive did not retain
power-loop logs or the effective ADPF settings. Do not assume ADPF caused
throttling or that stopping hints will improve it.

**Power polling (default):** decouple thread ranking (2 s) from thermal
headroom and GPU sensor polling (10 s), per Android game guidance:
https://developer.android.com/games/optimize/adpf/thermal
The original code queried the forecast every 2 s and scanned all thread
CPU counters even when hints were disabled/unavailable. Skip ranking and
clear its previous samples while hints are inactive; a new session needs
a fresh pair of ranking samples. When no session is active, sleep until
the next rank/thermal/log deadline or 250 ms, whichever comes first,
instead of waking every 33.333 ms. The existing optional distance guard
is still disabled by default and is now evaluated at the thermal sample
interval. No scheduling priority or affinity change. No thermal or
clock override. Default active hint target and reporting are unchanged.

**Thermal hint suspension (opt-in):** --android_perf_hint_thermal_gate=true
uses dynamically resolved AThermal_getCurrentThermalStatus (API 30)
alongside the API 31 headroom forecast. Close the ADPF session on a
valid status >= MODERATE or forecast >= 0.90; resume after three
consecutive cool samples (status <= LIGHT and forecast <= 0.75 when
available). Both missing or ambiguous readings do not count as cool.
Thresholds are an experimental conservative policy, not a universal
mapping of headroom to thermal status; the device's actual threshold
array in this capture listed 0.9 for MODERATE. No resolution/density/
draw-distance change. Keep OFF by default pending a matched A/B; closing
hints may reduce or increase sustained performance. The host policy
header b57802e959d5270319896ef13288d6acfb64632d and fixture
c7a3869323b7e33557bfd3fb7fe54bf7bd66a5f6 passed GCC -O3 and Clang
ASan/UBSan. Android integration and thermal HAL behavior not run here.

**Index binding deduplication (opt-in):** --gta4_native_dedupe_index_bindings=true
tracks command buffer, VkBuffer, byte offset, VkIndexType, shares the
existing draw state cache reset, and updates its cache even when the
flag is disabled. All six vkCmdBindIndexBuffer sites in graphics_system.cpp
use the check, with original driver profiling wrappers preserved. No
indices, draw arguments, GPU lifetime, or draw count change. Header
c09a923fc65afe0f67a2e3a7ffd00240813f3db2 and test
9de4c054fdafd4a251dea4860a96df91a9b66781 passed GCC -O3 and Clang
ASan/UBSan with 100000 randomized transitions, reset, pipeline-change,
and option-toggle checks. Not full Vulkan integration or validation;
unknown actual hit rate. Keep OFF pending audit of external draw paths
and on-device testing. Reduces potential CPU driver calls, not fragment
or geometry shader workload.

**Capture improvements:** each thermal sample includes an independently
timed process CPU/fault delta from the previous sample, using the
existing starttime/CLK_TCK checks. Keep requested experiment flags
separate from effective values, preserve power-policy.txt from the
same device log epoch range, and retain the original full-run summary.
This is source-reviewed, not executed with ADB. A failed counter read
can make one or more adjacent intervals unavailable; never treat it as
zero. Compare matching route, initial temperature, display brightness,
battery/charge conditions and graphics, no CPU sampler throughout.
Next perform separate 600-second A/B tests: ADPF thermal gate, shorter
renderer spin (64 vs 512), then index bindings if Vulkan correctness
validated. The existing guest mixer priority and NEON ramped mix
experiments remain separate. No full NDK build or device temperature/
FPS gain established. Do not claim that pinning threads to big cores
improves this phone: its big-core ceilings fall below policy0's
ceiling when hot and scheduler/cpuset constraints still apply.


## Capture payload pool: independent size-class locks

The default Android buffer capture recycler previously used one try-lock
for all seven capacity bins. A return from an unrelated size class could
therefore make the producer miss a reusable allocation. Each bucket now
has an independent, cache-line-aligned mutex. Take searches the same
eligible bins in ascending order, releases each lock before trying the
next, and aborts on contention rather than waiting. Return locks only
the capacity's bucket. Best-fit, slack, four-slot bin limits, exact
payload initialization, and last-owner release are unchanged. Under
concurrent mutation the search is no longer a single global snapshot;
no resource ownership or lifetime semantics depend on cache hits.
No retained payload budget increase; seven locks and alignment padding
increase the small metadata footprint.

Actual previous and new header blobs d239eadedd3a7aa3f671a25129397dfc1dd8f421
and 013e879abd863c2cc04455a17ac21490a04b4c41. Unchanged regression blob
2a0bb32948f181d8743ed4b027626a6f3ecd1c99 passed GCC -O3 and Clang
ASan/UBSan (no recovery), including 40,000 concurrent transfers,
capacity limits and cross-bin best-fit. Synthetic host benchmark:
four threads, 100,000 take/return operations each, reserve on miss,
no payload writes, medians of seven alternating trials:

| Workload | Clang time old/new ms | Clang hits old/new | GCC time old/new ms | GCC hits old/new |
|---|---:|---:|---:|---:|
| Separate bins | 39.574 / 12.631 | 183762 / 399996 | 30.289 / 31.405 | 143374 / 399996 |
| Same bin | 37.404 / 38.191 | 173432 / 146843 | 28.953 / 28.206 | 138059 / 136127 |
| Mixed bins | 38.900 / 34.513 | 347998 / 377765 | 34.937 / 33.249 | 343954 / 375131 |

Timing and hit-rate medians are independent; scheduling and allocator
behavior vary. The same-bin case showed lower hit rates on Clang;
the independent-bin case improved hits but GCC time did not improve.
These are synthetic x86-64 pool microbenchmarks, not Android frame,
energy, allocation-fault or thermal measurements. The actual workload
has producer/retirement handoff rather than symmetric threads; pool
hit rates, class distribution and device effects remain unknown.

Two default snapshot allocator alternatives were also tried and rejected:
separating owner/returned fields onto different cache lines regressed
mixed Clang workloads (45.020 to 69.261 ms and 146.972 to 261.272 ms).
Grouping adjacent returned chunks by rounded size and publishing their
head once did not give consistent timing gains. Neither was published.
Retain default snapshot synchronization. No population, graphics, audio,
clock or thermal policy change. Full Android build remains pending.


## Experimental buffered LZX byte-pair refill

The sustained city profiles identify lzxd_decompress as a recurring
CPU hotspot. The existing input snapshot is deliberately retained:
no compressed/output alias or guest-memory lifetime change. The
libmspack READ_BYTES macro normally tests for refill before each of
two byte reads. An Android-only, default-OFF transformation uses
one remaining-length check when both bytes are buffered, preserving
byte order and the original bit-buffer injection. With fewer than
two bytes, it runs the original two independent READ_IF_NEEDED
checks, preserving short reads, EOF padding and read errors.

The actual helper (1fda3580c92be8ae9209fbd7717213e7b9bd74c2)
and differential fixture (3f30a237b2d65e3cff41949a6cca7afbf2a12315)
passed GCC -O3 and Clang ASan/UBSan (no recovery), with 50,000
synthetic streams and 5,462,508 transitions, including read failures
and refill sizes from 1 to 64. Compared bit values, bit state,
input position, refill counts and EOF status. The fixture models
the readbits.h refill contract; it is not a whole LZX decode or
an actual game-asset corpus. No CPU-time or thermal gain measured.

LIBERTY_ANDROID_FAST_LZX_READ_PAIR=ON enables the experiment when
configuring the Android build. Transformation chains after prior
LZX changes; a pinned decoder fingerprint and unique readbits
include anchor gate it. The vendored decoder remains unmodified.
Full CMake/NDK integration, real asset decoding and device A/B
remain pending. Keep OFF until those checks succeed. No change to
default renderer, graphics, audio, population, or thermal settings.


## Sparse prepared texture equality fallback

The exact prepared-binding comparison used when a draw lacks a worker
signature now visits set bits only for sparse masks. Dense masks
(popcount >= 12) retain the previous linear walk. All admission checks,
stage order, out-of-range bit behavior, resource identity comparisons
and byte-exact fetch comparisons are unchanged. The signature fast path
is untouched. Threshold 12 is a host-tested heuristic, not a measured
Android optimum. This is a fallback optimization, not a reduction in
draw count or proof of a game-frame improvement.

Actual header 5cc21007a617a95e8f0a9dbacfe0f45f24ef1be2 and fixture
b08b08d95d6b4539bfea6e756fc4700333e907b1 passed GCC and Clang -O3
-Wall -Wextra -Werror, and Clang ASan/UBSan (no recovery), 500000
randomized comparisons against the original semantic checks.
Synthetic x86-64 benchmark: 1048576 comparisons per trial, seven
alternating trials, median ms (one/three/eight random bit draws
with replacement, then all 16 bits):

| Mask | Clang old/new | GCC old/new |
|---|---:|---:|
| One | 16.667 / 6.294 | 9.365 / 5.784 |
| Three | 20.873 / 9.618 | 39.748 / 11.459 |
| Eight | 62.634 / 18.036 | 68.125 / 20.562 |
| All | 28.117 / 26.261 | 31.670 / 29.521 |

The benchmark uses synthetic 16-stage arrays and raw resource pointers,
not the production command layout or an ARM64 workload. Pure bit-walk
regressed the dense case, hence the hybrid. Several texture protection
index candidates were rejected: moving growth after probing, checking
existing keys before rehash at threshold, and early-empty/count-only
scans. Some synthetic patterns improved but others regressed with
Clang; no production changes to that index or queue lock. New device
profiles are needed before selecting another structural hotspot.
No full NDK build, game FPS or thermal gain established.


## Dec 9 full-density hot-device follow-up: grouped NEON ramped mixing

The 2a73eec1 host checkout's 60-second capture reports 266203
samples, including 4373 in TryNativeRampedMix (1.64% of sampled
process CPU), 4931 in the A-only filter and 4277 in sub_82935BD0.
The ten-minute and subsequent CPU captures show severe thermal
restriction and insufficient sustained mixer throughput. These
are CPU-clock samples, not exclusive critical-path wall times.

Keep the default SIMDe mixer and the previous opt-in single-vector
NEON implementation. When both restart-only CVars
gta4_native_audio_ramped_mix_neon and
gta4_native_audio_ramped_mix_grouped_neon are true, load four
source vectors and four destination vectors using two LD1
multiple-register operations, and store the four results with ST1.
Only group within one existing 64-byte iteration; later iterations
still see prior writes for overlapping source and destination.
The four gain recurrences, separate multiplication/addition,
word endian conversion, group extent and final 14 PPC vector
registers are retained. Store order within the group becomes
ascending over disjoint destination words. Like the existing
nonvolatile implementation, this requires stable ordinary audio
memory, not concurrent modification.

Actual kernel, NEON helper and fixture blobs:
95153ee66a4a8ed2b1190893ee8b9efb461051a2,
3449636b232174b21abdfdf6e984c4d5c49a9112,
d65570f53d1345767a9964ad863ded2f4dcb249f.
GCC and Clang -O3 -mssse3 -ffp-contract=off -Wall -Wextra -Werror,
and Clang ASan/UBSan with no recovery each passed 100000 blocks
(25600000 output samples, 5600000 final scratch lanes); compare
the entire backing memory and scratch vectors against the
existing single-vector native-order kernel, with overlapping
source/destination/gain, signed zero, subnormal and finite data,
flush mode on and off. On x86 the grouped memory ops are modeled
by four SSE loads/stores. Arbitrary NaN payloads and ARM64
execution were not tested. The same fixture can exercise the
actual NEON instructions when built on AArch64.

Actual NEON headers also cross-compiled with Clang -O3
--target=aarch64-none-linux-android29 -ffreestanding -std=c++20
-Wall -Wextra -Werror; the loop's buffer accesses change from
four LDP + two STP to two LD1 + one ST1. Both loops retain four
FMUL and eight FADD, no FMLA. Instruction count is not a cycle
or energy measurement; grouped instructions may decode to
multiple micro-ops and register allocation changes. No full
NDK build or Android timing/thermal/audio-equivalence claim.

Keep both experiments OFF by default. For a controlled comparison
use baseline, single-vector NEON, grouped NEON, changing only
the mixer selection. Independently evaluate the existing ADPF
thermal gate. Do not change density, graphics, sample rate,
audio effects, device thermal protections or clock limits.


## Dec 9 sustained capture: cadence coverage and optional thread CPU accounting

The current grouped NEON mixer, ADPF thermal gate, shorter renderer spin,
and index-binding experiments are still unvalidated on device. Do not
activate them together or infer an improvement from the host tests.
The baseline capture now retains both ramped-mix flag variants and the
filter flag, device epoch bounds, first/last retained frame log epochs,
and 60-second guest-clock cadence windows with observed-interval coverage,
missing frame-number counts and invalid adjacent intervals. Guest windows
are anchored to the first retained guest frame, not to capture start;
log rotation can remove earlier frames. Entirely missing windows are
not inferred. A long interval is assigned to its starting window, so
coverage at boundaries is conservative. Do not treat SurfaceFlinger
presentation rate as distinct game frame rate. With --no-surface the
initial SurfaceFlinger listing is also skipped.

Optional --thread-cpu samples /proc/PID/task/TID/stat at the two capture
endpoints and each enabled thermal sample, via one run-as shell walk
using read/printf builtins rather than spawning a process for every task.
Process starttime is checked before and after each walk, and deltas
match TID plus thread starttime. Missing, newly created, reused and
backwards counters are reported rather than filled with zero. CPU time
uses actual CLK_TCK when available; rankings reflect matched live
threads only, not wall time, energy or GPU work. Sampling is OFF by
default and adds ADB overhead when enabled. Use the same capture
options in both A/B legs. Check the device logs for effective flags,
not only the requested args.txt entries.

Actual new metrics module and unittest blobs:
8f0668f5cc7d14beb3bb1ef8f6e08d013045e2cd and
6f2d3f87ccd53c44d65b9336edd8bc2a065a1708. All five unittest cases
passed locally (steady cadence, missing/partial logs, boundary
intervals, comm parsing, identity/reuse/delta guards). The exact shell
walk also worked on a real Linux /proc with live threads. Android
run-as access, sampler overhead and the full capture integration
remain unverified. Run on the host with:

    python3 -m unittest discover -s os/android/scripts -p test_native_baseline_metrics.py -v

Example diagnostic session, with the existing engine timeline enabled:

    python3 os/android/scripts/native_baseline.py --scene dense-thermal \
      --seconds 600 --thermal-interval 15 --thread-cpu \
      --out out/thermal-dense-thread-cpu

For the next test, compile the accumulated game changes once, then
measure a full-density baseline and separately compare ADPF thermal
gate, renderer spin 64 vs 512, and SIMDe vs single-vector vs grouped
NEON. Use a matched route, similar initial temperature, battery/charge
state and graphics, without simpleperf during the long capture.
Do not change density, sample rate, graphics or device thermal limits.

A candidate atomic nonempty hint for the buffer capture recycler was
benchmarked locally and rejected. It skipped the bin try-lock when the
hint indicated empty, updated the hint only on zero/nonzero transitions,
and retained all ownership checks under the original lock. Synthetic
x86-64 Clang seven-trial medians: 400000 empty probes 11.000/3.300 ms;
four threads contending on one bin, 280000 transfers, 20.400/23.547 ms.
GCC empty probes 8.576/0.932 ms; mixed concurrent bins 22.752/25.574 ms.
There is no consistent mixed-workload gain; do not change the current
default pool on that evidence. No production game-code optimization,
FPS, temperature, NDK build or ARM64 execution is claimed in this
capture-only follow-up.


## Shared constant hash: guarded direct semantic span

The recorder's NativeSharedConstantSemanticKeyHash serialized all fields
into 64-bit words before calling XXH3. Most fields are 32-bit values.
For layouts where the compiler proves that all listed semantic members
are contiguous, standard-layout/trivially-copyable and individually
have unique object representations, hash the actual byte span directly,
excluding all trailing padding. Layouts with gaps or nonunique member
representations keep the original NativeSharedKeyWords path. The hash
is internal to the frame-generation map; exact key equality still
decides lookup hits. No changes to allocation ownership, constant
contents, descriptor identity, shader ABI, graphics or simulation.

On the local x86-64 model of the actual key and exact hash helpers,
16 stages use 395 bytes rather than 736; 32 stages use 587 rather than
1120. The 1- and 15-stage layouts use the fallback due to internal
padding. A seven-alternating-trial host microbenchmark over 1048576
hashes of a synthetic 4096-key working set, system libxxhash:
Clang -O3 median 61.522/34.014 ms (old/new), GCC -O3
78.073/33.827 ms. Hash values intentionally differ; the full equality
check remains mandatory. Not a measurement of full map lookup,
recorder wall time, Android CPU/energy or FPS.

Regression fixture blob 9ee3445c9e36666575694ea996cbf2b27c024d05
checks every bit of the contiguous semantic span against the original
serializer, randomizes tail padding, verifies equal-key hashes and
map lookup, and tests the fallback for odd stage counts. The local
fixture used the copied actual key and hash helpers rather than the
full production header dependency graph; GCC and Clang -O3 and Clang
ASan/UBSan (no recovery) each passed 400000 randomized checks plus
the bit-coverage checks. Published header blob
2a8df3909fff3553dd3bf3ddaceb3a5008a3b79d; integration blob
6d014c656b150b73cc846283a8ce8cf3169c9430. Full NDK build and device
validation remain pending; the layout guard automatically falls
back if the Android ABI does not meet its conditions.

No new device compilation requested for this isolated change.
Continue auditing actual hot work before collecting a new representative
full-density thermal baseline; do not ascribe the isolated hash
benchmark improvement to game FPS.


## Descriptor working set: bounded per-stage sampler memo

The Vulkan indexed working-set path still resolves non-null sampler IDs
through a frame-generation hash map on each non-reused draw. Current-page
assignments are append-only until Page::Reset. Cache the last successful
nonzero sampler identity and slot per texture stage, retain it across null
bindings, and invalidate all keys when the page is reset. Compare complete
64-bit identities. Admission checks, previous-page slot preference,
image assignments, sampler assignment order, page rollover, failure
behavior and fence checks are unchanged. No Vulkan calls or descriptors
are omitted, and no resource ownership or rendering settings change.

Use the memo only while the current page contains at most 64 sampler
identities (including null), selected once per draw. The count cannot
shrink within the page. A high-diversity page takes the original inner
loop, avoiding repeated memo misses. This threshold is a host benchmark
heuristic, not a device-derived optimum. Default on Android with Clang;
desktop default remains the original path, without the memo arrays.
Define LIBERTY_ANDROID_DISABLE_DESCRIPTOR_SAMPLER_MEMO at compilation
to restore the original Android path. Additional payload per enabled
page is 12 bytes per stage plus alignment (192 bytes for 16 stages).

The unrestricted prototype regressed a dense random workload and was
not published. Final header blob df5ebb9486a918ca31186ced07797823ec1ee7bf
and regression blob 3a8db2c361ba5418a72a6a315d6a00bea33e1845 match
the locally compiled files. The local dependency was a copied,
equivalent implementation of the FrameGenerationMap operations used
by this planner, not the full production header dependency graph.
Clang and GCC -O3 and Clang ASan/UBSan (no recovery) each passed
600000 differential assignments across 1, 16 and 32 stages (421540
successful and 178460 rejected), varying capacities, page rollover,
frame resets, exact slots and vector contents, nulls and fence checks.

Synthetic x86-64 planner microbenchmark, 327680 assignments per trial,
seven alternating trials, median ms, matching sampled checksums:

| Workload | Clang original/memo | GCC original/memo |
|---|---:|---:|
| 3 populated stages, stable samplers | 44.143 / 31.826 | 25.835 / 22.529 |
| 8 populated stages, mostly stable samplers | 57.407 / 55.674 | 43.757 / 42.085 |
| 16 populated stages, 512 random sampler IDs | 170.564 / 166.850 | 76.240 / 75.317 |

These timings measure a synthetic planner with the reproduced map,
not the complete recorder, Vulkan driver, ARM64 throughput or energy.
The dense timing was variable between benchmark runs. Actual sampler
diversity and hit rate are not measured on the phone.

    root=glue/rexglue-sdk-main
    c++ -std=c++20 -O3 -Wall -Wextra -Werror \
      -I "$root/src/graphics/gta4_native" \
      "$root/tests/regression/native_descriptor_sampler_memo_test.cpp" \
      -o /tmp/native-descriptor-sampler-memo
    /tmp/native-descriptor-sampler-memo

Full NDK build, Vulkan validation and device timing remain pending.
No fresh compile requested for this isolated optimization. Preserve
full population, graphics and audio quality and thermal protections.


## Descriptor publication: coalesce the unpublished tail

The indexed working-set publication previously walked every requested image
and sampler slot, including slots beyond the previous published vector.
Such a tail is unconditionally changed: the four image bindings and the
sampler binding all require publication. Compare only the shared prefix,
then extend open image runs and the final sampler run through the tail.
The run count, exact start/end positions, emission order and descriptor
entries written are unchanged. A completely unpublished page needs no
per-slot change-detection scan. The actual descriptor initialization,
stale-slot clearing, scratch storage, Vulkan writes, snapshots and fence
handling remain unchanged.

Actual production helper blob 94fc7a6c4a4fe51810dca731b5a8f0a4b454d141
and regression blob 91339166556820401cdd5f69e3b28604e4c406e4 match
the locally executed files. GCC and Clang -O3, and Clang ASan/UBSan
with recovery disabled, each passed 100000 randomized cases comparing
the exact ordered image and sampler run sequences against the prior
implementations. Includes empty, shrinking/growing pages, generation
changes, individual view/handle changes and suffix merging. Also
checked entirely unpublished spans of UINT32_MAX without reading
the input pointers (helper test only, not a real descriptor capacity).

Local x86-64 synthetic change-detection benchmark, 4000 repetitions
of 4096 slots per binding set, 7 alternating trials, matching
checksums, median milliseconds:

| Previously published slots | Clang old/new | GCC old/new |
|---|---:|---:|
| 0 | 22.383 / 0.034 | 25.955 / 0.025 |
| 1024 | 31.665 / 11.221 | 33.071 / 14.210 |
| 3072 | 39.026 / 34.367 | 48.375 / 40.859 |
| 4096 | 45.546 / 45.812 | 57.487 / 60.458 |

The benchmark uses a fixed synthetic working set and an emit callback
that accumulates a checksum rather than generating Vulkan writes.
The gain is confined mainly to initial publication and page growth;
the already-published case is approximately neutral with Clang and
regressed about 5% with GCC in this run. Do not infer a renderer,
streaming, FPS or power improvement from these scanner timings.
The Vulkan integration was source-reviewed, not compiled here.
No Android build/device test yet.

    root=glue/rexglue-sdk-main
    c++ -std=c++20 -O3 -Wall -Wextra -Werror \
      -I "$root/src/graphics/gta4_native" \
      "$root/tests/regression/native_descriptor_publish_tail_test.cpp" \
      -o /tmp/native-descriptor-publish-tail
    /tmp/native-descriptor-publish-tail

No quality, population, audio, scheduling or thermal policy changes.


## Reuse deferred constant-owner arrays across frames

ResetImmutableBindings transfers immutable constant version owners to
GtaConstFree and reserves a new owner-vector allocation for the next
recording. The deferred releaser now retains one empty vector after
clearing the retired owners. TakeSpare uses try_lock and returns only
a sufficiently large empty vector. Reset exchanges it with the live
owner array; the existing reserve remains the fallback on a miss.
An empty owner set resets without discarding its existing capacity.
No live owners enter the spare, and the worker still clears queued
batches in FIFO order, outside its mutex. Displaced or oversized vector
storage is also freed outside the lock. Fence and arena-generation
checks, asynchronous release policy, shared ownership and rendering
contents remain unchanged.

Spare capacity is limited to 32768 shared_ptr elements (approximately
512 KiB for a 16-byte shared_ptr), one vector per releaser, separate
from the existing pending queue. The new path adds a nonblocking
checkout and a worker-side mutex acquisition per eligible batch.
If the worker falls behind or checkout contends, ordinary allocation
continues. There is no new bound on existing pending work. The cap
is a conservative implementation choice, not device-tuned. Enabled
when the existing asynchronous constant release path is used.

Actual original header blob 432ae5b5214de68fb3e3c9181f0dafd635696274,
new header blob 7732981efefd384b1a7bed0efb3db1cef7832255 and test blob
2a668687e757ac99e71efc64d535cc5f291e1a58 were compiled on x86-64.
GCC and Clang -O3 -Wall -Wextra -Werror, and Clang ASan/UBSan with
recovery disabled, passed 544515 observed owner destructions, 1000
paced spare exchanges and 1000 backlogged batches. The test uses the
actual deferred releaser and a model of the renderer's swap/reserve
sequence. It covers empty and oversized requests, maximum retained
capacity, reclamation before reuse and destructor drain. In the
controlled paced case, each of 1000 reserves could use recycled
capacity; scheduling on the phone may prevent such a hit rate.
No timing benchmark, device allocation reduction, or frame-rate
benefit has been measured. Renderer integration was source-reviewed
only; full NDK build and device verification remain pending.

    root=glue/rexglue-sdk-main
    c++ -std=c++20 -O3 -Wall -Wextra -Werror -pthread \
      -I "$root/src/graphics/gta4_native" \
      "$root/tests/regression/native_deferred_release_spare_test.cpp" \
      -o /tmp/native-deferred-release-spare
    /tmp/native-deferred-release-spare

No population, graphics, DSP quality, scheduling priorities or thermal
protection changes. No new compile requested for this isolated change.


## Experimental LZX short disjoint match copies

The existing nonwrapping dictionary helper uses a forward byte loop
for matches shorter than 24 bytes, regardless of overlap. For 4..23
bytes with distance >= count, two fixed-size memcpy calls (4, 8 or 16
bytes each) cover the match without a variable-size libc call. The
first and last copies may overlap in their destination but neither
reads or writes outside its respective validated match span; the
entire source and destination are disjoint. Short overlapping matches,
zero-distance behavior, long matches, wrapping matches and dictionary
bounds checks retain the previous algorithm. No bitstream, input
ownership, XMem padding or decoder state changes.

The initial prototype used sequential fixed-size 16/8/4/2/1-byte
copies and was rejected because several synthetic workloads regressed.
The final candidate is default OFF, opt in with
LIBERTY_ANDROID_FAST_LZX_SHORT_DISJOINT=ON, passed through
os/android/scripts/build_native.sh. Requires the existing Android
fast match transformation; mspack alone receives the compile definition.
No submodule changes. A normal build explicitly resets the option OFF.

Exact original header blob ce5b9432a94c5e2a1f9b0d068d16dc17fc64aeab,
new helper 04990fad027217e70695d4fb193c7fa2ff616cc9 and fixture
8b017a3c97737b86332560b8aa99a913311b1c5b match the local files.
GCC and Clang -O3 -Wall -Wextra -Werror, and Clang ASan/UBSan
(no recovery), each passed 184296 whole-dictionary comparisons
against the forward-byte reference: 84296 systematic cases
(distances 0..256, lengths 0..40, eight offsets) and 100000 random
cases (distances 0..384, lengths 0..257). This is the actual helper,
not the complete decoder. The test also verifies sampled checksums
against the previous helper for each benchmark trial.

Local x86-64 benchmark, 1048576 sequential synthetic match operations
per trial, median of seven alternating runs, milliseconds. The final
published helper and fixture yielded:

| Distribution | Clang old/new | GCC old/new |
|---|---:|---:|
| Short 2..23 bytes, disjoint | 17.781 / 8.530 | 14.338 / 7.894 |
| Short, distance uniformly 1..length (mostly overlapping) | 16.200 / 16.622 | 15.256 / 14.616 |
| Short, random distance 1..384 | 20.483 / 9.800 | 14.403 / 8.306 |
| Long 24..257 bytes, disjoint | 8.849 / 9.217 | 9.312 / 8.978 |
| Mixed lengths 2..257, random distance 1..384 | 20.310 / 19.407 | 19.446 / 18.911 |

The overlap and long cases vary between runs; neither is claimed as
an improvement. Mixed workloads show small gains or near-neutral
results across trials. Actual game match distribution is unknown.
Do not infer LZX whole-decoder throughput, frame time or energy from
these synthetic dictionary tests. CMake/script integration is
source-reviewed only; full linked asset decoding, NDK build and
ARM64 device A/B remain pending. Keep the option OFF until validated.

    root=glue/rexglue-sdk-main
    clang -std=c11 -O3 -Wall -Wextra -Werror \
      -I "$root/src/system" "$root/tests/regression/lzx_short_disjoint_test.c" \
      -o /tmp/lzx-short-disjoint
    /tmp/lzx-short-disjoint
    /tmp/lzx-short-disjoint bench

No fresh compile requested solely for this experiment. Population,
graphics, audio quality and thermal protections are unchanged.


## DSP follow-up: rejected peak scan and filter2 register candidates

Do not keep accumulating speculative DSP substitutions without a
representative device profile. Two isolated compressor peak-window
prototypes (separate fixed-size full/tail scans, then interleaved
prefix/suffix scans) were compared against the exact current header
bfa80a41d0df947bc7ea10a93bc48cc243537adc. Both passed 20000 cases
per compiler, including independent naive peak comparisons and
exceptional-input fallback. Neither was published: the fixed full/tail
variant was slower for descending input with Clang (37.438/43.862 ms)
and random input with GCC (38.426/41.859 ms); interleaved scans regressed
all five Clang patterns despite improving GCC. These are synthetic
65536-block host trials (median of seven), not device timings.

Re-inspected the actual sub_82936CE0 loops in the generated TU 74,
with the existing redundant mode checks removed. Prototype 1 copies
only live-in context FP registers into scalar locals and writes back
only modified FP registers after the loop. Prototype 2 instead keeps
r10/r11 (counter and address) local. Both retain the gain loads at their
original positions, the separate double FMA then float rounding, all
volatile reads/stores and all group branches. No changes were made to
the production transform or generated code. Moving context writes
could also change fault-time context observation; that is not tested.

The standalone generator and fixture (blobs
05927a7e14c31bdc8c669c5ba933e76d54f2ab16 and
e9aecbdace418ca95bdd1d5936d3d97592a8c657) allow rerunning this
comparison from the reviewed generated TU. The two normalized loop
bodies were independently extracted from the actual remote source and
reconstructed locally, verified by matching FNV-1a fingerprints
7908ac1979e43faa and a4e72133ae3dacc. The generator's generate() path
was executed against those matching bodies; the complete source
extraction CLI has not been run locally against TU 74. The C++ model
uses a simplified context and ordinary volatile guest memory, not the
full production PPC context or exception behavior. Clang/GCC -O3
-march=native -ffp-contract=off and Clang ASan/UBSan -O1 with no
recovery each passed 80000 comparisons of finite randomized 32-group
loops (including gain/sample alias), full backing memory and modeled
FP/address/count state. Arbitrary NaN payloads and ARM64 not tested.

Final synthetic x86-64 benchmark, 16384 blocks per trial (includes
fixture copy), seven alternating trials, medians in ms:

| Candidate / loop | Clang original/new | GCC original/new |
|---|---:|---:|
| Local FP / A | 54.165 / 56.992 | 44.902 / 45.523 |
| Local FP / B | 47.019 / 48.210 | 49.893 / 45.543 |
| Local address/count / A | 45.432 / 46.694 | 49.389 / 48.492 |
| Local address/count / B | 47.212 / 45.576 | 47.321 / 46.836 |

Timings varied across runs; no consistent improvement with Clang.
Reject both substitutions for now rather than enable unmeasured
DSP changes. Reproduction (from repository root):

    root=glue/rexglue-sdk-main
    mkdir -p /tmp/filter2-experiment
    python3 "$root/tests/regression/filter2_loop_experiment.py" \
      "$root/gta4-recomp/generated/gta4_recomp.74.cpp" \
      --output /tmp/filter2-experiment/loops.inc
    clang++ -std=c++20 -O3 -march=native -ffp-contract=off \
      -I /tmp/filter2-experiment "$root/tests/regression/filter2_loop_experiment.cpp" \
      -o /tmp/filter2-experiment/test
    /tmp/filter2-experiment/test bench

This block changes only the standalone experiment and documentation.
No game performance improvement claimed, no graphics, audio,
population, clocks or thermal policy changes. Next useful step:
compile the accumulated default changes, keeping all new experimental
options OFF; verify actual APK provenance, full NDK build and correctness,
then collect a matched 600-second full-density thermal baseline with
per-thread CPU and guest cadence. Use the new profile to choose the
next structural bottleneck, before testing the NEON mixer and thermal
experiments independently.


## Dec 10 max-performance capture: memory residency investigation

Reopened thermal-maxperf-20261210-175628.tar.gz (SM-F741U1,
Android 17, PID 22520, 600 s, initially 26% battery and USB powered).
Requested flags include grouped NEON, index binding deduplication,
64-spin mutex, thermal hint gate and engine timeline. The archive
does not prove build-time LZX flags or installed APK commit.
11432 consecutive guest frames, 18.906 guest FPS, p50/p95
49.496/86.053 ms, recorder 21.800/41.916 ms, 2744.51 process CPU
seconds over 600.245 s. 5422 major and 632175 minor process faults.
Previous Dec 9 capture had 201 major faults, but scene and battery
conditions differ. The thread CPU window is separately timed
(603.33 s). XThread2C9DAE40: 511314 minor, 2940 major faults,
436.8 CPU seconds; XThread37B9BE40: 1248 major faults;
Main XThread: 708 major faults. These names are not function
identities. Startup records were not retained in this archive.

dumpsys meminfo (KiB), before/after:
native heap RSS 737996/550960; native heap allocated 748759/810459;
graphics PSS 745912/900640; total SwapPss 131/275915, of which
native heap SwapPss 26/266766. Evidence of actual process swapping,
not proof that any particular cache caused it. Major faults can
also be file-backed. 2755 of the 5415 faults observed by the periodic
process samples occurred by the sample beginning at 110 s;
only 95 across samples beginning 184 through 242 s, overlapping
the worst guest cadence (13.81 FPS in minute four). Do not attribute
the sustained FPS drop exclusively to swapping. The thermal hint
gate paused at log epoch 1796936216.437 (~25 s after first retained
guest frame), and remained paused through the final power log.
No controlled A/B identifies the effect of ADPF or the other flags.

Add optional --memory-pressure to native_baseline.py. Before and after
the timed capture record process status, smaps_rollup and system
meminfo/vmstat/memory PSI; at thermal sample intervals record cheap
status and system counter reads, with independent host midpoint
timestamps. Keep raw output and only parse accessible selected fields;
preserve earlier sections when PSI is denied. System deltas are not
game-specific; missing or decreasing counters are omitted. The existing
thread-start log includes Linux TID, guest startup/entry and context
words; retain filtered logs before and after the capture, outside the
timed window, without changing names or scheduling. Early records may
already have rotated out; capture them immediately after a clean launch
when possible. Do not match TIDs across lifetimes without evidence.

Actual helper blob 481896260c36af8bc4673f2c968c7f31834c5dd5 and test
31dd56b35bfc0044dd3747f7cb8540f1955b074b match locally tested files.
Four Python unit tests passed; actual local Linux proc reads parsed
successfully even when memory PSI was inaccessible. Android SELinux
availability, integration and timing overhead remain unverified.
No native code changes or new APK required for the host collector.

    python3 os/android/scripts/native_baseline.py --scene dense-memory \
      --seconds 600 --thermal-interval 15 --thread-cpu --memory-pressure \
      --out out/dense-memory

Existing gta4_native_texture_memory_limit_mb (0 = driver budget)
is a renderer-owned texture allocation cap per heap, not total app
PSS or a guaranteed hard cap. Eviction retains the existing age,
protection and GPU lifetime checks. Lowering it can increase texture
recreation, upload traffic and CPU heat. A separate matched experiment
with 512 MiB is reasonable as an initial hypothesis, not a measured
optimum; use the identical APK, other CVars, route and initial
temperature/charging state, and compare swap/PSI, guest FPS and tails.
Do not enable it by default or infer texture allocations from total
graphics PSS. No density or image quality changes, no pinning, mlock,
global swap or thermal policy modifications. A short simpleperf
capture separate from thermal testing, with thread-start records,
is needed to identify guest hot functions.


## Pressure-aware idle Vulkan image allocation reuse

The existing worker-owned image reuse pool retains up to 32 MiB and 64
entries, including allocations that are no longer referenced by any
descriptor or in-flight GPU work. Normal housekeeping trims at most
four entries per call after 600 frames of age. Previously the pool
could keep accepting allocations after the texture-budget pressure
state became active, although pending and pooled allocations count
toward the native texture usage estimate.

On Android, default-on gta4_native_trim_idle_images_on_pressure uses
the existing texture-budget pressure state to reject new idle pool
admissions and remove the age gate for the existing four-entry trim.
The pressure state is the last texture budget poll result, not an
Android system PSI or swap sensor. The initial pressure transition
may therefore take effect on the next housekeeping call. Keep the
existing synchronous pool destruction path and count budget; newly
retired images bypass the pool and use the existing deferred reclaimer
when eligible, otherwise the existing destruction fallback. Exact-key
reuse of remaining entries is still permitted. When pressure clears,
ordinary admissions and 600-frame trim age resume. Existing full
drain/allocation recovery is unchanged. No modifications to active
texture eviction, descriptors, completion checks, GPU fences,
texture content or graphics settings. Set
--gta4_native_trim_idle_images_on_pressure=false to restore prior behavior
without rebuilding, or compare with the option enabled on the same APK.

Exact tested header blob 4967d93df0294203ba09f5e15f842bdde51736ca
and fixture 0033391697d41aaa881ca66591d639518f8f71fd.
GCC and Clang -O3 -Wall -Wextra -Werror, and Clang ASan/UBSan -O1
with no recovery each passed 200000 randomized operations against
an independent deque model: 8850 admitted, 91141 rejected, 2758 reused,
6090 trimmed, with exact bytes and order at every operation, frame
reset, pressure transitions, full drain and submission eligibility.
Explicit full-pool test verifies 32 MiB/64 entries, four immediate
retirements under pressure, exact reuse, recovery and empty drain.
No actual Vulkan handles, driver timing or complete NDK build tested.
The maximum idle-pool retention affected is 32 MiB, not the full
275915 KiB observed SwapPss. More allocation churn under pressure is
possible; on-device benefit is unmeasured. Integration source-reviewed
only. The baseline collector tracks the requested flag separately from
effective runtime state.

    root=glue/rexglue-sdk-main
    clang++ -std=c++20 -O3 -Wall -Wextra -Werror \
      -I "$root/src/graphics/gta4_native" \
      "$root/tests/regression/native_image_pressure_test.cpp" \
      -o /tmp/native-image-pressure-test
    /tmp/native-image-pressure-test

Do not assume this resolves native heap swapping. Larger candidates
include high-water retention of snapshot/command slab pools and the
resident immutable resource payloads, which require measured lifetime
and size distributions before reclamation changes. No global memory
policy, clock or population change.


## Experimental fully idle CPU command slab reclamation

NativeCommandPool allocates 64 stable slots per slab and previously
retained every slab until the pool was destroyed. This can retain
storage and recycled vector capacities from an earlier peak. Actual
device slab occupancy and resident bytes have not been measured.
The new Android opt-in gta4_native_trim_idle_command_slabs attempts
one candidate per 30 submitted presents, on the serialized producer
under command_capture_mutex_ but outside render_mutex_. Only the
producer may access its private local_ list. Try-lock the shared
return-list mutex, skip contention, keep at least 2048 free slots,
and skip scans over 32768 free pointers. Visit slabs round robin.
Only a slab with all 64 slots present in the two unique free lists
can be detached. Preserve other free-list order and subtract removed
local slots from the existing live_ accounting (which counts the
private free cache as live). Unlink the slab while locked, then
destroy any recycled objects and delete the slab outside that lock.
No new per-command bookkeeping, no relocation or eviction of live
commands. Existing capacity checks and retirement publication remain.
The producer capture lock is still held during the bounded scan and
destruction; churn and contention overhead are not measured.
This is not an automatic response to Android memory pressure and is
OFF by default pending validation.

Independent gta4_native_command_pool_stats logs exact producer-side
slab occupancy every 120 submitted presents, using try-lock and
subtracting local cached slots from live. Retiring but not yet
published slots count as live. reserved_bytes is slab storage only,
not retained vector capacity, allocator overhead or RSS. A successful
trim can also log the slab bytes deleted; physical RAM reclamation
depends on the native allocator. Baseline collector preserves the
requested flags and command-pool.txt within capture time bounds.

Actual helper blob 1b44cf33a616838ec05177d38566fd213a693f21 and
fixture 46a3f3e30e5de5ed62388337543ac5fce043953c matched local
files. GCC and Clang -O3 -Wall -Wextra -Werror and Clang ASan/UBSan
each passed 100000 randomized detachment checks (51948 accepted,
48052 rejected), independent exact pointer membership and remaining
order comparison. This tests the detach helper only. Full allocator
integration fixture native_command_pool_integration_test.cpp
(blob 414d32a53975c30b5a74c85dac9597f53aabd9e8) is added for the
checkout: grow, concurrent batch return, trim, live object preservation,
regrow, final drain and lifetime accounting. It has NOT been run
locally against the full dependency graph. Integration source-reviewed;
NDK build and device performance remain pending.

    root=glue/rexglue-sdk-main
    clang++ -std=c++20 -O3 -Wall -Wextra -Werror \
      -I "$root/src/graphics/gta4_native" \
      "$root/tests/regression/native_idle_slab_trim_test.cpp" \
      -o /tmp/native-idle-slab-trim-test
    /tmp/native-idle-slab-trim-test

For a device experiment enable both flags:
    --gta4_native_trim_idle_command_slabs=true
    --gta4_native_command_pool_stats=true

Use the stats flag independently to measure the original allocator.
No performance claim until occupancy, trim count, RSS/swap, frame
tails and allocation churn are compared. Do not trim the snapshot
allocator by the same method: its intrusive free links and class
identification require a separate ownership-safe design.
No population, graphics, audio or thermal policy changes.


## Experimental mutex snapshot slab reclamation

The snapshot allocator stores next pointers in free chunks, and returns
may remain staged in a retirement batch. Reclamation must therefore
prove membership in the two published lists, not infer it from aggregate
counts. The opt-in LIBERTY_ANDROID_TRIM_IDLE_SNAPSHOT_SLABS build records
each slab's size class, attempts one round-robin candidate per 4096
eligible allocations on the allocating owner, skips partially issued
fresh slabs and uses try-lock on the existing return mutex. The bounded
scan accepts only all 64 distinct candidate slots, retains at least 64
published free chunks of the same class, and refuses scans beyond 32768
nodes. Detachment preserves other list order. Slab deletion is outside
the return lock. Staged returns and live snapshots cannot qualify.
The original default path is compiled unchanged; atomic and sharded
variants cannot be combined with this experiment.

The exact standalone helper c039e6d69ec5f48779ab730bb8bf2f9a879bc07f
and fixture e1d25ee187d87555a0b14c0e3352d62f8985e16a passed GCC -O3
and Clang ASan/UBSan: 100000 randomized trials each (62339 accepted,
37661 rejected), exact list order, rejection without mutation and
explicit duplicate membership rejection. The full integration fixture
is added but not yet run against the actual checkout. No device
timing, RSS, swap or energy improvement is established. Scanning
and future slab regrowth may cost CPU; reserved virtual storage is
not equivalent to RSS. No streaming lifetime, image quality, population
or thermal policy changes.

    root=glue/rexglue-sdk-main
    c++ -std=c++20 -O3 -Wall -Wextra -Werror -I "$root/src/graphics/gta4_native" \
      "$root/tests/regression/native_idle_snapshot_slab_test.cpp" -o /tmp/snapshot-idle
    /tmp/snapshot-idle
    c++ -std=c++20 -O3 -Wall -Wextra -Werror -pthread \
      -DLIBERTY_ANDROID_TRIM_IDLE_SNAPSHOT_SLABS \
      -I "$root/src/graphics/gta4_native" \
      "$root/tests/regression/native_idle_snapshot_integration_test.cpp" -o /tmp/snapshot-idle-integration
    /tmp/snapshot-idle-integration

Build separately with LIBERTY_ANDROID_TRIM_IDLE_SNAPSHOT_SLABS=ON
bash os/android/scripts/build_native_bundle.sh; default OFF. Compare
with the same workload, starting thermal state and other flags. The
immutable resource payload and streaming copy investigation remains open.


## Packed linear texture capture from padded source rows

Extend the existing direct contiguous append path to linear guest textures
with source row or slice padding when the host destination is completely
packed and the append offset needs no alignment padding. Existing caller
gates exclude endian conversion, tiling and format conversion. Validate
all source arithmetic, dimensions and the original signed source-offset
limit before mutating the payload. Append the visible row bytes directly,
or a whole visible slice when source pitch equals visible width, instead
of zero-filling the destination followed by a second write. Keep the old
path for copy units below 256 bytes, padded destinations, and nonempty
vectors requiring capacity growth. The original contiguous fast path is
preserved. No guest lifetime, source snapshot, hash, GPU upload, format
or image-quality changes.

Actual helper c551147d9fe7a34de81f705b4ee4b964c81f718f and regression
f2add31be120487df27f9dced4ba6b6dad3aba65 match the local tested files.
GCC/Clang -O3 and Clang ASan/UBSan passed 50000 randomized layouts each
(31412 accepted, 18588 fallback), comparing all output bytes, prefix
preservation and rejection without mutation. Synthetic x86-64 host
benchmark: four-byte blocks, square textures, sixteen extra source
blocks per row, reused capacity, seven alternating trials, identical
sampled checksums, median milliseconds:

| Width | Clang old/new | GCC old/new |
|---|---:|---:|
| 64 | 4.199 / 3.537 | 4.261 / 3.783 |
| 128 | 5.628 / 3.926 | 5.812 / 3.977 |
| 256 | 5.945 / 3.924 | 5.704 / 4.059 |
| 512 | 7.335 / 5.081 | 7.892 / 5.236 |
| 1024 | 14.527 / 9.929 | 15.005 / 10.373 |

Benchmark compares zero-fill plus row memcpy with direct vector append,
not the full renderer. Actual texture layout distribution and device
bandwidth, frame time and energy are unknown. No NDK integration build
or visual validation yet. The immutable geometry conversion cache still
holds CPU converted payloads alongside guest snapshots and GPU copies.
Do not release them without auditing host_data pointer users and
persistent-buffer cache miss/reupload behavior.

    root=glue/rexglue-sdk-main
    clang++ -std=c++20 -O3 -Wall -Wextra -Werror \
      -I "$root/src/graphics/gta4_native" \
      "$root/tests/regression/native_padded_texture_append_test.cpp" -o /tmp/padded-texture
    /tmp/padded-texture bench


## Experimental persistent vertex conversion retention

The immutable NativeBufferResource retains guest bytes, converted vertex
variants and converted index bytes. Persistent GPU entries remain alive
until the owner expires and its last submission completes (or an explicit
cache clear changes the epoch). Audit of UploadBufferResource and
host_data uses in graphics_system.cpp: the two vertex stream callers
consume only buffer and offset, whereas indices feed CPU quad/fan/restart
expansion and vertex-cache ordering. Do not discard index conversions.

With LIBERTY_ANDROID_DISCARD_PERSISTENT_VERTEX_CONVERSIONS=ON, a missing
CPU vertex variant may resolve an existing persistent entry using the
same complete key and existing memo/map/touch path. A null vertex
source is lookup-only: a miss returns before arena reservation or copy.
Keep all existing stride, bounds and generation gates. After a successful
persistent upload, its source has been copied synchronously into mapped
GPU memory or staging storage; discard the selected CPU conversion and
record its destruction. Clear vertex host_data before frame-map insertion
even for the fallback path. Keep conversions after nonpersistent uploads;
on persistent cache clear/miss reconstruct from the immutable guest bytes.
No change to index paths, submission lifetime, resource identity,
GPU barriers, texture policy or population. The default build retains
the previous behavior. New persistent keys may incur an extra map probe;
cache resets or disabled persistence may increase conversion churn.

Exact standalone helper ecdad7d68c67d9e1272c27d76df85e09201708fc and
fixture e0ca74855ab10ca204e7e31287db06c401ccbcb7 passed GCC and Clang
-O3 -Wall -Wextra -Werror and Clang ASan/UBSan (no recovery), each
100000 randomized removal/fallback cases (49943 discarded, 50057
retained). Checked remaining order/content, staged byte copy, exact
destruction callback and cleared host_data. This exercises the actual
discard helper, not persistent lookup integration, driver execution
or Android timing. Integrated source reviewed; full build and
device A/B pending. Measure HostVertexConversions logical/capacity
bytes, persistent hits/misses, conversion CPU time, RSS/swap and frame
tails before selecting this option. No claimed FPS or RAM savings yet.

    root=glue/rexglue-sdk-main
    clang++ -std=c++20 -O3 -Wall -Wextra -Werror \
      -I "$root/src/graphics/gta4_native" \
      "$root/tests/regression/native_vertex_conversion_retention_test.cpp" -o /tmp/vertex-retention
    /tmp/vertex-retention

Build separately with LIBERTY_ANDROID_DISCARD_PERSISTENT_VERTEX_CONVERSIONS=ON
bash os/android/scripts/build_native_bundle.sh (OFF by default).


## Experimental direct word conversion for float32 vertex streams

The previous retention experiment removes the CPU conversion after a
persistent upload, but first allocates and writes that intermediate
vector and then copies it into mapped or staging memory. The opt-in
LIBERTY_ANDROID_DIRECT_VERTEX_WORD_UPLOAD path bypasses the intermediate
for a missing CPU variant with only known float32 declaration elements
in the active stream (types 2C83A4, 2C23A5, 2A23B9, 1A23A6). Elements
in other streams or at/after stride are ignored as in the original.
Unknown/packed/16-bit/color/DEC3N elements conservatively fall back;
the existing full conversion can read back its output, which may be
expensive on non-host-cached mapped Vulkan memory. Direct conversion is
write-only and uses the same word swap and partial tail algorithm as
CopyGuestWordsToHost. Source remains the immutable guest snapshot.
No GPU allocation, submission, staging lifetime, barriers, flushes or
persistent key changes. Persistent lookup hits skip the conversion;
misses convert after the same successful reservation or staging
allocation. Failure falls back to the existing conversion/upload
path. Direct vertex uploads leave host_data null; index and other
callers retain the original behavior. Independently selectable from
DISCARD_PERSISTENT_VERTEX_CONVERSIONS; both may be enabled, and the
redundant lookup-only request is skipped after a direct attempt.
Default OFF; original code path retained when not compiled in.

Exact helper blob 14a5484ae3bb5fd8fd5f51507b4d0acbcf3a54d3 and test
c170bdd821aae0d0fa3134beeb6dd23434d25424 passed actual local x86-64
GCC and Clang -O3 -Wall -Wextra -Werror and Clang ASan/UBSan
(no recovery), 100000 comparisons each (64337 synthetic declaration
gates accepted, 35663 rejected). Exact independent byte reversal,
unaligned offsets, partial words, destination guards, stream/stride
and format gating. Does not execute the AArch64 NEON path, real
declarations, Vulkan integration or device workload. No performance
claim; mapped writes may perform differently from memcpy on the
driver's memory type. Measure eligible fraction, conversion time,
persistent upload bytes, RSS/swap and sustained frame tails.

    root=glue/rexglue-sdk-main
    clang++ -std=c++20 -O3 -Wall -Wextra -Werror \
      -I "$root/src/graphics/gta4_native" \
      "$root/tests/regression/native_vertex_word_upload_test.cpp" -o /tmp/vertex-word-upload
    /tmp/vertex-word-upload

Enable via LIBERTY_ANDROID_DIRECT_VERTEX_WORD_UPLOAD=ON
bash os/android/scripts/build_native_bundle.sh. Full NDK and device
validation pending. No population, audio, image quality or thermal
policy changes.

Active texture payload release remains unsafe without a reconstruction
contract: capture uses exact payload equality (not just hash), GPU
image eviction/recreation and detile uploads use immutable bytes, and
font and diagnostic consumers read them. Do not clear the shared
texture vector or trust a hash as proof of equality.


## Experimental exact CPU mip-chain payload reservation

The CPU texture capture grows its byte vector one subresource at a time.
Repeated growth can copy earlier mips and keep excess capacity for the
lifetime of the immutable texture. With LIBERTY_ANDROID_RESERVE_TEXTURE_MIP_PAYLOAD,
after validating the first mip and translating its guest source, plan the
full ordinary host payload with the same host extent and per-layer alignment.
Exclude block-to-pixel conversions, GPU detile/reference captures, vector
font candidates, single-subresource textures and mip levels >= 16.
Only reserve plans >= 256 KiB within the existing payload limit; invalid
plans leave normal growth untouched. The original source translations,
per-subresource checks, byte conversion, hashing, mip metadata, publication
and lifetime are unchanged. No prepass reads guest payload bytes.
The plan is a capacity hint, not a new validation or rejection gate.
It can allocate earlier than normal if a later source translation fails;
the extra metadata pass may regress small workloads. Default OFF.

Local x86-64 actual-helper regression, GCC/Clang -O3 -Wall -Wextra -Werror
and Clang ASan/UBSan with no recovery: 200000 randomized cases per run
(28022 accepted, 171978 rejected), independent per-layer arithmetic,
unchanged totals on rejection, SIZE_MAX and invalid alignment cases.
Exact tested helper blob 6dfd9964417dee1e80205538ee88a0e727a00ea3 and test
7f22a76f3b69099b973d07cf50f084fdaeec2cbc. Synthetic vector build benchmark,
five alternating trials, matching complete payload and sampled checksums,
medians in ms:

| Extent/layers | GCC old/new | Clang old/new | capacity old/new bytes |
|---|---:|---:|---:|
| 256/1 | 4.742/2.894 | 4.674/3.088 | 524288/349524 |
| 1024/1 | 7.057/3.597 | 5.576/3.317 | 8388608/5592404 |
| 256/6 | 5.324/3.030 | 5.214/3.443 | 2097152/2097144 |
| 1024/6 | 105.823/74.991 | 105.433/68.870 | 33554432/33554424 |

The fixture uses ordinary vector resize plus memcpy and does not include
the production layout prepass, guest tiling/conversion, Vulkan, allocator
differences or actual texture distributions. Do not interpret capacity
as RSS or these timings as frame-time gains. Full NDK integration and
device A/B pending. No quality, population, audio or thermal changes.

    root=glue/rexglue-sdk-main
    clang++ -std=c++20 -O3 -Wall -Wextra -Werror \
      -I "$root/src/graphics/gta4_native" \
      "$root/tests/regression/native_texture_payload_plan_test.cpp" -o /tmp/mip-plan
    /tmp/mip-plan bench

Build with LIBERTY_ANDROID_RESERVE_TEXTURE_MIP_PAYLOAD=ON
bash os/android/scripts/build_native_bundle.sh.


## Experimental element-specialized vertex fixups

The complex vertex conversion path performs the initial word swap, then
walks each declaration element's vertices. Dispatch format-specific
fixups once per element and skip walks with no corrections. Preserve
shader-input lookup, element order, 16-bit source reads, DEC3N/color
destination read-modify-write, stride and exact counter totals, including
overlapping elements. The helper also avoids a potentially wrapping
last-offset increment. No mapped-memory lifetime change, no direct
complex-format upload. Default OFF, because host Clang gains are mixed.

Actual local x86-64 GCC and Clang -O3 -Wall -Wextra -Werror and Clang
ASan/UBSan (no recovery) each passed 100000 randomized payloads,
451275 ordered element comparisons, including overlapping writes,
unaligned offsets, non-fixup types, invalid/short ranges and unchanged
guard bytes. Helper blob f5057e049896addab7c779c4477ac36181067497,
fixture d8e60f5c48ecf923fab8cfe6c3e0262c2c2402cf. Synthetic 1 MiB
payload benchmark, 256 repetitions, seven alternating trials, includes
initial memcpy (not the original full word conversion), median ms:

| Workload | GCC old/new | Clang old/new |
|---|---:|---:|
| No fixups | 21.886/6.073 | 6.043/5.892 |
| 16-bit components | 29.049/31.050 | 34.102/31.910 |
| DEC3N and integer color | 15.744/14.822 | 17.058/15.351 |
| Mixed | 31.040/24.676 | 29.395/29.832 |

Not a uniform improvement. Actual compiler optimization, format mix,
ARM64 timing, full renderer and Android NDK build remain untested.
Do not infer FPS gains. No quality, population, audio or thermal changes.

    root=glue/rexglue-sdk-main
    clang++ -std=c++20 -O3 -Wall -Wextra -Werror \
      -I "$root/src/graphics/gta4_native" \
      "$root/tests/regression/native_vertex_fixup_test.cpp" -o /tmp/vertex-fixup
    /tmp/vertex-fixup bench

Build with LIBERTY_ANDROID_SPECIALIZE_VERTEX_FIXUPS=ON
bash os/android/scripts/build_native_bundle.sh.

Cross-handle texture deduplication must not merge resource generation,
fetch identity, detile jobs or GPU image lifetimes. Sharing immutable
byte storage separately from resource metadata requires auditing vector
consumers, capture-pool destruction and unique-byte memory accounting.
No evidence yet of sufficient exact duplicate content to justify the
additional lookup/ownership overhead; measure duplicates first.


### Exact cross-handle texture duplication probe

Deep memory profiling (gta4_profile_native_memory_deep) now emits a
gta4-native-texture-duplicates log at each retained-resource capture.
Take at most 4096 immutable ordinary CPU guest texture owners with
payload >= 64 KiB; exclude GPU-produced, replacement-font and detile
resources. Hold owners only for this diagnostic and compare outside
texture_resource_mutex_. Sort by stored content hash and size, count
aliased storage once, and require exact memcmp with the first group
representative. Comparison budget 64 MiB per capture. Report eligible,
sampled, unique_storage, sampled_bytes, duplicate_count, duplicate_bytes,
compared_bytes and skipped_budget. No deduplication or runtime texture
lifetime change beyond temporary diagnostic owner pins. Hash collisions
can hide duplicates, never establish equality. Sample truncation, hash
collisions, comparison budget and exclusions make duplicate_bytes a
lower bound for the sampled byte-storage opportunity, not RSS savings.
The registry sample is not random; no extrapolation to all textures.
Deep profiling adds sorting, comparison, potential paging and ownership
overhead; run separately from the sustained performance benchmark.

Local x86-64 GCC and Clang -O3 -Wall -Wextra -Werror and Clang ASan/UBSan
(no recovery) each passed 20000 randomized alias/duplicate/budget cases
and an explicit same-hash unequal-content collision. Actual helper blob
4d293770c633ccf438d7bd327083a055a86a86e2, fixture
fa59c88a610022b22a8a3c3fca0f6936dbe30fa7.
NDK integration not compiled. No Android duplicate measurements yet.

    root=glue/rexglue-sdk-main
    clang++ -std=c++20 -O3 -Wall -Wextra -Werror \
      -I "$root/src/graphics/gta4_native" \
      "$root/tests/regression/native_texture_duplicate_probe_test.cpp" -o /tmp/texture-duplicates
    /tmp/texture-duplicates


## LZX repeat candidate rejected; native build provenance

The existing nonwrapping LZX match helper was compared with a
power-of-two repeated 64-bit pattern candidate for distances 1/2/4/8,
length >= 8 and overlap. The input snapshot, dictionary ownership,
wrapping matches and bit decoding were not changed. A local C model of
the current default helper (short disjoint experiment OFF) passed
200000 full-buffer differential comparisons against the scalar forward
loop with GCC and Clang -O3 and Clang ASan/UBSan (3047 candidate
matches); benchmark used 524288 successive operations per trial, seven
alternating trials, identical sampled checksums. Median host ms:

| Distribution | GCC old/new | Clang old/new |
|---|---:|---:|
| Power-of-two distance, short | 7.170/8.475 | 7.145/9.118 |
| Power-of-two distance, long | 13.342/13.704 | 13.209/13.647 |
| Power-of-two distance, mixed | 13.301/13.465 | 13.386/13.474 |
| Random distance, mixed | 11.028/11.760 | 11.089/11.798 |

Reject this candidate; no production decoder change. A whole-decoder
asset corpus, actual ARM64 timings and fresh guest function samples
are more useful than additional speculative match loops.

The native manifest now records the source HEAD and selected actual
CMake cache options at native staging, plus PGO mode/profile SHA-256
rather than the profile path. Native verification still checks source,
toolchain and staged output hashes without needing a CMake cache on
the APK-only host. Package a sidecar next to the APK after Gradle:
app-debug.provenance.json (or release equivalent). It records the APK
SHA-256 and the native manifest digest. Pass --apk-provenance with that
sidecar to native_baseline.py: before timed capture it hashes the
installed APK using adb and attributes recorded build settings only
if the single APK matches. Split APKs, inaccessible paths, malformed
sidecars or mismatches are unverified. This is local build evidence,
not a signed attestation or proof of effective CVar state, source-guard
activation or compile definitions; the source HEAD does not prove a
clean working tree. Existing native manifests lack the additional
provenance and require rebuilding once. No runtime changes.

Three local Python unit tests passed (cache options and PGO hashing,
installed identity parsing, matching/mismatch), exact helper/test blobs
5d1ff863f2d675b85251acb1b73832a4d5f1bed1 and
80e289edcbf2bdd266265ab7a62c683c8666761c. Android Gradle/ADB integration
not exercised. Example:

    python3 os/android/scripts/native_build_provenance_test.py
    python3 os/android/scripts/native_baseline.py --scene dense-memory \
      --seconds 600 --thermal-interval 15 --thread-cpu --memory-pressure \
      --apk-provenance os/android/app/build/outputs/apk/debug/app-debug.provenance.json \
      --out out/dense-memory-verified

No new experimental performance option enabled, no population, quality,
audio or thermal change. Collect a new matched baseline after the next
full Android build, before choosing further native guest substitutions.


## Android reduced texture mip capture experiment

Launch option --gta4_native_texture_mip_drop=0 (original, default),
1 (one top level), or 2 (up to two). Restart required; latched at
first ordinary texture capture. Safe mode forces 0. Only Android,
ordinary nonvirtual, nonstacked tiled 2D DXT1/DXT2_3/DXT4_5
power-of-two assets, original min mip 0, valid mip address, at least
512 pixels on long side and 256 on short side. Preserve at least
128 pixels on short side and at least two retained levels. Exclude
recognized font shapes/IDs, GPU-produced resolves, virtual surfaces,
cube maps, volumes, non-power-of-two textures and small textures.
These filters are conservative asset heuristics, not definitive UI
classification: a large tiled compressed UI atlas may still qualify.

Keep original guest fetch, TextureInfo, addresses, packed-mip layout
and per-mip dimensions. Skip high-resolution mips before payload
allocation, physical translation, CPU conversion, GPU detile job
creation and hashing. Vulkan uses the smaller extent and fewer
levels; rebase copy mip indices and sampler LOD bounds. Implicit
normalized-coordinate sampling uses the reduced extent naturally.
Explicit shader LODs and image size queries can change behavior;
not a claim of shader equivalence. Guard against virtual/resolve
identity conflicts. Cache generation equality includes the drop;
do not change the setting in a live process.

This does not modify GTA archives, guest streaming or guest LZX
output sizes. Actual RAM, upload, GPU and thermal savings must be
measured. Tile padding and block rounding can reduce theoretical
75%/93.75% savings; do not interpret cumulative omitted guest visible
bytes as actual live RSS savings or unique texture count.
Log first 16 publications and every 128th with cumulative omitted
visible compressed bytes, dimensions and actual retained payload.
native_baseline.py captures requested option and available log lines
in texture-mip-drop.txt (logcat can rotate early lines away).

Helper and test blobs 2ae35302daeac9a3afce593a3eb54ba5453acbba and
fc313c817d4a534807f32de7bf5f348cc8738490 match local files.
GCC and Clang -O3 -Wall -Wextra -Werror and Clang ASan/UBSan
(no recovery) each passed 200000 policy/layout cases (1886 reduced
chains) including power-of-two extent, copy index and sampler
rebasing. Does not exercise Vulkan or real asset payloads.
Full NDK build, device visuals and sustained A/B pending. Compare
same APK, launch flags, save/route, initial temperature and charging;
test 0 vs 1 first, then 2 if visual quality permits. Inspect HUD,
map, fonts, vehicles, roads, alpha cutouts, shadows and reflections.
No density, render resolution, audio or thermal policy changes.
