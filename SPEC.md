# Freeroam Garage Camera Mod

Status: Version 0.4.4's exact-garage sequence, HUD hiding and driving views
were confirmed by the user. Version 0.5.0 made that sequence the default and
has three settings: enabled and HUD hiding default ON, and a 10-60 second slider
defaults to 20. It generates media overrides locally from the installed game.
Version 0.5.0 was observed using an old location after a car change and driving
away. Version 0.5.1 refreshes the scene for every settled idle period, even
when the car pointer is reused; the user confirmed the fix in-game.
Version 0.5.2 no longer marks the mod offline-only. Online scene availability
and freeroam eligibility have not been verified.
Working name: IdleCamera.

Version 0.5.3 fixes a missing HUD-tracking declaration: the tester's second
log shows all lifecycle hooks enabled and context 2, but the platform disabled
pop-ups/tips because no mod requested them. `ui_status` cannot report
`FH2_UI_ON_SCREEN` without that service's page tracking. IdleCamera now
requests `FH2_UI_USES_TIPS` during initialization; it sends no tips and adds
no menu rows. This removes reliance on another mod initializing the service.

The versioned prototype and research notes below describe their historical
states, not the current release's settings or installation procedure.

## Confirmed compatibility findings

The user identified [Pantsedit/FH2-DroneMode](https://github.com/Pantsedit/FH2-DroneMode)
as conflicting when installed through Extra Options. The supplied tester logs
reported Drone Mode 1.0.0 and IdleCamera 0.5.1: both pause/event safety hooks
(`0x8E98E0`, `0x912860`) were refused as externally modified, so IdleCamera
disabled its lifecycle backend. The menu and generated assets still loaded.
ANNA's hooks at the same sites were also refused. This records the observed
failure and the user's isolation result, not a source-level attribution of
each patch. Other drone-camera implementations remain unverified.

## Requested experience

When the player's car sits idle in freeroam for 20 continuous seconds, show
garage-style cinematic views of that car in its current location. Keep the
world alive. Return control and the previous driving camera immediately when
the player resumes activity or gameplay requires another camera.

This is not a request to enter the garage, spawn a showroom car, freeze the
world, teleport the player, or enable photo mode.

## Evidence from the current project

These are local investigation references, not portable build dependencies.

- `F:\fh2port-windows\Forza\VirtualDashboard\VirtualDashboard.cpp`, lines 35-65:
  HUD hook RVA `0x783E67`; car at HUD `+0xE8`; state speed `+0xE28`,
  throttle `+0xDB4`, brake `+0xDFC`, steering `+0xE00`.
- `F:\fh2port-windows\CarPackStudio\native\studio_spawn.h`, lines 79-92:
  existing camera retargeting through world getter `0x21DFC0`, camera-manager
  getter `0x2E1520`, camera lookup `0xF9E6E0`, and virtual methods. This proves
  an existing access path in source, not a cinematic playback API.
- `F:\fh2port-windows\CarPackStudio\native\CarPackStudio.cpp`, lines 622-628:
  native freeroam dispatch with transition/busy checks. Investigate this
  lifecycle for a standalone gate; do not make CPS a mandatory dependency.
- `F:\fh2port-windows\Anthem_1.0.0.64_x64__8wekyb3d8bbwe\Mount\media\stateflow.zip`,
  entry `garage.xml`, lines 318-339: prepares, loads, loops, and plays
  `loop_cutscene` under `track_route/garage`. Direct garage-flow invocation
  is not an environment-independent camera switch.
- The same archive, entry `global.xml`, lines 862-883: native behaviors
  `ResetCameraToPlayer`, `ActivateUICamera`, `DeactivateUICamera`,
  `ApplyDOFToUICamera`, and `SwitchToChosenCamera` are research leads.
  Their presence does not establish callable C++ signatures or suitability.
- The same media directory's `Camera.zip`, entry `HomeSpaceCams.xml`, lines
  2-17: timed multi-shot camera definitions, car-space position/rotation,
  FOV, depth of field, fades, and car-positioning metadata.
  These are candidate references, not verified as the actual garage sequence.
  Never apply car-positioning metadata to the live player car.
- `F:\fh2port-windows\FH2-Mod-Platform-TrackLoader-2.9.2\include\fh2mod.h`,
  lines 238-283, 345-351, 702, 1041-1044: cooperative hooks, instruction
  callbacks, and HUD visibility flags. No general cinematic-camera setter
  was found in the reviewed public API.

The 16-byte HUD instruction signature in the prototype was read from the local
executable's PE section at RVA `0x783E67`. Runtime bytes must match before the
platform is asked to install the hook. This is a local compatibility guard,
not independent proof of every telemetry offset or a complete build identity.

## Proposed version 1 behaviour

The defaults below are initial design choices and must be play-tested.

### Eligibility and countdown

- Enabled, settled freeroam, player car available, game foreground, no competing
  native/mod camera owner. Exclude races, event entry, car meets, cinematics,
  rewind, replay, photo mode, pause/menu/map, loading, travel, and car changes.
- Default to 20,000 ms continuously stationary and inactive, configurable from
  10 to 60 seconds inclusive in five-second increments. Use a monotonic clock.
  Never count time spent paused, unfocused, suspended, or without valid telemetry.
- Prototype stationary tolerance: absolute speed at most 0.05 m/s (0.18 km/h).
- Prototype control deadzone: throttle/brake at most 0.02 and absolute steering
  at most 0.02. Holding a control above these limits counts as activity.
  Latched handbrake alone need not block the final feature.
- Keyboard/mouse/controller/camera activity resets the countdown. Device
  disconnect/reconnect should also reset. Final input coverage must include
  wheel controls and game input bindings.
- Input and ineligibility win over a timer expiring in the same frame.
- Car identity changes, invalid/non-finite telemetry, or sampling/observer gaps
  above 250 ms reset the prototype countdown.

### Cinematic ownership

- Capture the selected driving-camera mode and required transition state before
  activating. Do not equate retargeting with restoring the previous mode.
- First prove a single native car-relative animated shot. Then sequence slow
  orbits and detail shots, with vehicle-size-aware framing and bounded FOV.
- Prefer native animation and collision facilities if they can be isolated.
  If not, implement an explicitly owned custom shot backend; do not guess
  function signatures or continuously overwrite an unknown camera matrix.
- Keep time, weather, traffic, physics, and the player's car transform unchanged.
- Cancel on any input, vehicle movement/impact, loss of eligibility, or camera
  takeover. Restore before normal driving resumes; do not swallow the exit input.
- Restore only while this mod still owns its camera. Never fight an event,
  loading sequence, another mod, or the game's native cinematic.
- Check terrain, walls, tunnels, traffic, and large/small vehicles. Skip blocked
  shots or safely end the mode; never move the car to accommodate a shot.
- Optional HUD hiding may be added after ownership/restoration works. Respect
  the platform HUD-layer mechanism and restore only this mod's own hide request.
- Fail closed with an explicit diagnostic on unsupported signatures or missing
  camera/lifecycle support. No automatic fallback into the garage flow.

### Settings

Final minimum: enabled toggle, default delay 20 seconds, optional HUD hiding.
0.3.0 saves the delay beside the mod DLL in `IdleCamera.ini`; activation,
observation and HUD toggles remain session-only during prototype testing.
Changing the delay restarts the countdown, including when it becomes shorter.

0.1.0 prototype: session-only diagnostic observation toggle; fixed 20 seconds;
no camera changes.

0.2.0 prototype: adds a session-only **Experimental native orbit** toggle,
OFF by default. On reaching the threshold, attempts native replay shot 17 once
for at most eight seconds per idle period. Input, movement, disable, pause/event
entry and detected camera takeover cancel it. This is not yet a full sequence.
No media overrides or settings-file writes. Deployment requires an explicit
target and a closed game.

0.3.0 prototype: the opt-in row becomes **Experimental idle cinematic**.
Removes the eight-second limit and advances between replay categories 17 and 19
at native animation completion, tracking the actual selected shot index.
Input, movement, transitions, ownership loss, invalid animation data and clock
discontinuities still stop playback. Failed playback attempts restoration and
does not immediately restart in the same idle period.

The seconds slider accepts exactly 10, 15, ... 60 with default 20. Saved invalid
values produce an explicit log and the default; failed writes are reported as
session-only changes. No other configuration is overwritten.

HUD hiding uses `FH2HudInterface::hold_game_hud` with a one-second lease.
Only active, non-faulted native playback renews it; transitions, faults and
cancellation release this mod's request. Own active holds do not trip the hidden
HUD eligibility check, but menus/page loss still do. An external hidden HUD
blocks new activation. While our hold is active, the API's aggregate hidden bit
cannot identify another concurrent holder; their holds remain respected.
The supported public API does not expose game-HUD opacity; no custom fade is
implemented. Drivatar labels and external overlays are outside this hold.

Version 0.4.3 tries the platform hold first. If its layer is unavailable
before this mod has a hold, the experimental mod-only fallback uses checked
native suspend/resume calls on the UI pump, after confirming the HUD page's
thread and a held UI lock. It requires both live HUD modules and un-suspended
prioritisers, renews a one-second request during playback, and checks world,
module and prioritiser identity before release. It does not resume a stale
module or an already suspended HUD. Native suspension has no ownership count,
so a concurrent game or mod suspension after acquisition cannot be reliably
distinguished; restoration may conflict. Native faults disable the fallback,
and an unsuccessful resume may require restarting the game. This path needs
additional transition testing, including pause and car changes.

Version 0.4.4 permits the driver's view, bonnet and bumper cameras as well as
the two chase cameras. The native director constructor creates its first five
64-byte group entries in this order: `FollowCam`, `FollowCam2`, `DriverCam`,
`Hood`, `BumperHigh`. The new groups 2-4 are additionally checked against their
native camera vtables; free, replay and other groups remain excluded. Both
backends retain and restore the exact previous group and camera identity, and
leave a replacement camera alone. The extra views need in-game activation and
restoration tests.

Native telemetry now resolves the current player through `0x21E0C0` and
`0x2DA060`, reads the supported physics object at car `+0x4C08` (vtable
`0x2EB5E18`), and releases the strong car reference through vtable slot 3 in a
finally block. These calls are signature-checked. This avoids relying only on a
speedometer callback while the speedometer's module is suspended. Live testing
must still confirm the native tick and movement detection continue while hidden.

### Exact garage backend: initial preparation research (historical)

User choice: port the actual garage shots, not the HomeSpace camera library.
`EntityModel.zip\Templates\templates_locations.xml` binds `loop_cutscene` to
`Autoshow\autoshow_cameras_01.xml`; the resource is in `Cinematics.zip\Global`.
It loops over 71.2 seconds with 12 cuts, 13 cameras and 13 targets. Most shots use
per-car part locators, not fixed world positions.

`prepare-garage.ps1` produces a local camera-only research asset. It keeps all
26 camera/target definitions (apart from role retargeting) and all 92 retained
animation tracks, including their keyframes and tangents. The source definitions,
tracks and timeline duration were compared against the prepared output.
It changes the showroom binding `car:ui1:` to `car:player1:`, a role used in
stock player-car cinematics, and strips the CarProxy, audio object, their tracks,
and non-camera director attributes. No manual curve/FOV approximation or
HomeSpace replacement is used.

This asset does not establish that the current player will resolve in a newly
created native cinematic. No supported general scene-loader API was found in the
platform SDK. Before runtime integration, establish the native prepare/load/play/
stop/unload ABI, ensure a camera-only scene resolves the live player's locators
without a showroom proxy, and restore only owned camera/presentation state.
Do not hijack protected pause flows, invoke garage entry, or reuse a stock
cutscene component whose lifetime belongs to another gameplay flow.
Until these are proven, the prepared asset is neither installed nor played.

Bounded PE RTTI/disassembly research identified these further leads:

- `States::LoadCutscene`: vtable `0x2D343D0`, slot `+0x20` -> `0x976890`.
- `States::PlayCutscene`: vtable `0x2D34550`, slot `+0x20` -> `0x976A00`.
- `States::StopCutscene`: vtable `0x2D34920`, slot `+0x20` -> `0x976C80`.
- `EntityModel::CutsceneComponent`: primary vtable `0x2C8F538`.
- State helper `0x978610` produces a shared component result; load checks
  `0x4DA4B0` then calls `0x4DA4D0` with RCX=component, EDX=`0x60000`, R8D=0,
  R9=a string obtained from the state's context. Do not infer the meaning or
  lifetime of these arguments without tracing the component implementation.
- Play calls component method `0x4DBFA0` with RCX=component; stop calls
  `0x4DF620`. The stop state additionally obtains a global presentation object
  and calls its virtual slot `+0xB8`, so a bare component stop must not be assumed
  sufficient to restore the previous camera.

These were initially static research results. Version 0.4.0 adds the separately
gated dedicated-component backend described below. Visual presentation
restoration still requires live evidence; no global presentation reset is
invoked without an ownership proof.

## Implementation milestones

### 1. Diagnostic idle detector (implemented; initial in-game evidence obtained)

- Portable state machine with exact-threshold and cancellation tests.
- x64 Windows DLL using FH2 Mod Platform API 10+.
- Signature-checked, read-only HUD telemetry hook; no retained/dereferenced car
  pointers outside the game-thread callback.
- Foreground/HUD diagnostic gate and keyboard/mouse/XInput activity polling.
- Transition logs, Mods toggle, and `idlecamera_status` command.
- A `Ready` result means "idle candidate", never "cinematic active".

### 2. Native camera and lifecycle proof (0.2.0 user-confirmed initial test)

- Native camera path based on the MIT-licensed FH2-ANNA source at commit
  `bd1f48842a6704b6089e1f92d0056f97ed82866e` (`src/cinematic.cpp` and
  `src/drive.cpp`), independently checked against local executable instructions.
  See `THIRD-PARTY-NOTICES.txt`.
- Native director `0x2C6C840`, relative camera `0x2C6CB70`, current group getter
  `0x399FF0`, group setter `0xFE5780`, replay-shot selector `0xFE5E30`.
- Primary view getter `0x345500` is verified to read view `+0xC0`; supported
  view vtables are `0x2E6E890` and `0x2C66188`. Selection runs only through
  a supported native director and shot table.
- Context getter `0x2129A0` / holder `0x34C0F40`; shared result released with
  the native shared-pointer control-block protocol. Require context type 2,
  unpaused simulation and player driving mode, plus HUD/focus eligibility.
- Tick hook `0x964810`; restoration hooks before pause `0x8E98E0` and event
  entry `0x912860`. All camera calls and saved-camera state stay on one native
  lifecycle thread. Cross-thread callbacks disable automatic camera operations.
- Activate only from groups 0/1; require exact director/relative/shot ownership
  before restoration. Changed ownership is released without forcing a camera.
- Preserve the previous group and latent relative-shot selection. No matrix,
  transform, FOV, flash, HUD, physics or asset edits.
- Maximum eight seconds, with one attempt per idle period and explicit errors.
  A native fault retaining a lease stops automatic retries; a transition stop
  may retry restoration. No silent "restored" result on failure.
- Still required: verify this path in-game from every supported driving view;
  test pause, movement, car swap, event takeover, and rewind. Same-value camera
  takeovers by other mods remain indistinguishable without a shared lease API.
- Actual garage `loop_cutscene` resource binding and full shot sequence remain
  future research. Replay orbit is a proof, not a claim of exact garage reuse.

### 3. Automatic cinematic prototype (continuous opt-in replay backend in 0.3.0)

- The opt-in 0.2.0 test connected the timer to the native backend; 0.3.0 removes
  its duration limit and adds native end-of-animation sequencing. Keep the final
  feature disabled by default until in-game acceptance passes.
- The observation worker cannot mutate the native camera; it publishes a
  timestamped decision. The game-thread tick rechecks telemetry and native
  eligibility, rejects decisions older than 100 ms, and owns cancellation.
- Exercise the in-game acceptance checklist below.

### 4. Exact garage playback, visual polish and release (in progress)

- Multiple native/recreated shots, obstruction handling, per-car framing.
- Saved delay, continuous playback and cooperative HUD hiding were confirmed
  working by the user in 0.3.0. Exact garage is implemented experimentally in
  0.4.0 and playback/looping are confirmed. The 0.4.1 camera-return change requires
  a live retest; custom game-HUD fades remain pending.
- Package a clearly versioned DLL and document verified game/platform builds.

## Acceptance and validation

Automated detector tests must run in Release without depending on `assert`.
Cover 19,999/20,000 ms, input at the threshold, cancellation after readiness,
forward/reverse movement, deadzones, stale/invalid telemetry, disabled/hidden
states, car replacement, observer gaps, and clock discontinuity.

Before calling a cinematic build usable, verify in-game:

1. No activation before the selected delay; one activation at/after the threshold.
   Check every slider stop, default 20, saved value after relaunch and timer reset
   after a delay change.
2. Camera follows the real parked car without changing its position or physics.
3. Previous cockpit/bonnet/bumper/chase selection restores on the first input;
   throttle/brake/steer input still reaches the game.
4. No activation during excluded states; pause time never advances countdown.
5. No stuck camera/HUD after rewind, photo mode, race entry/exit, car swaps,
   travel, loading, focus loss, or mod disable.
6. Impacts or rolling cancel the mode even without player input.
7. Shots do not clip terrain/walls on slopes, in tunnels, or beside buildings.
8. Test varied vehicle sizes and concurrent camera-related mods.
9. Reject unsupported/modified code without attempting camera writes.
10. Remain cinematic beyond eight seconds and through several native animation
    endings, until real cancellation. No automatic maximum duration.
11. HUD hiding must not stop movement/input detection or the camera loop. The HUD
    must return on cancellation/transition, except when another mod holds it.

Build/tests validate the detector and compilation only. Hook execution, input
coverage, native camera behavior, and visual quality require live game testing.

### Initial verification (2026-12-08)

- Release x64 DLL built successfully with MSVC, warnings treated as errors.
- CTest passed: one test executable covering four detector scenario groups.
- PE inspection confirmed x64 DLL format and exported `fh2mod_init`.
- Output: `dist\IdleCamera.dll`. No automatic deployment or game launch.
- In-game observation and all native cinematic acceptance checks remain unverified.

### User-installed probe evidence and 0.2.0 verification

Source: `F:\fh2azitest\fh2-mods\platform-logs\platform-20261208-191451-136112.log`,
FH2 Mod Platform 2.9.2/API 12, test session 2026-12-08.

- HUD hook installed and shared with HonkHonk and TrackLoader.
- `19:15:28.592`: waiting for idle.
- `19:15:48.610`: idle candidate at reported elapsed **20,016 ms**.
  Log timestamps differ by 20,018 ms; the internal monotonic elapsed and
  asynchronous log timestamps need not agree exactly.
- `19:16:30.536`: cancelled on player activity; subsequent movement and
  HUD/focus loss were detected. No camera change was expected in 0.1.0.
- This establishes the initial timer/cancellation observation, not coverage of
  every exclusion state or input device.
- 0.2.0 Release build and detector/orbit-session CTests pass. Session tests cover
  opt-in, exact eight-second return, cancellation, car changes, takeover, failed
  activation, partial activation, failed restoration and transition retry.
- The user subsequently confirmed activation after 20 seconds and cancellation
  on input. The following test log also recorded the eight-second automatic
  return (`19:37:04.225` to `19:37:12.225`). This is initial confirmation,
  not validation of all camera modes or transition paths.
- Deployed 0.2.0 to `F:\fh2azitest\fh2-mods\IdleCamera.dll` with the target
  Azimuth process closed. Installed/build SHA-256 hashes match; x64 format and
  `fh2mod_init` export verified. Third-party notices installed alongside it.
- Previous probe retained as
  `F:\fh2azitest\fh2-mods\IdleCamera.dll.bak-20261208-193231854`.

### 0.3.0 automated verification and interim deployment

- Release x64 DLL builds with `/W4 /WX /permissive-`; both CTest executables pass.
- Detector cases cover all 11 exact delay thresholds, default 20, delay changes,
  invalid/off-grid settings, own/external HUD holds and existing cancellation.
- Session cases cover continuous playback beyond eight seconds and up to an
  hour, backend updates, input/eligibility loss, ownership, failed playback,
  rollback failure, partial activation and transition recovery.
- Native disassembly confirms the HUD gets physics through `0xF605D0`, exactly
  `return [car+0x4C08]`, matching the new direct telemetry source. Player lookup
  `0x2DA060` calls car vtable `+0x10` to transfer a strong reference; the sampler
  releases it via `+0x18`.
- Prepared exact garage data: 12 cuts, 26 camera/target definitions, 92 retained
  tracks, original 71.2-second duration. Definitions and tracks were compared
  with the source; only player-role bindings change within camera/target nodes.
  The prepared file is not part of runtime deployment.
- Deployed with the target game closed; build/installed SHA-256:
  `A3842582C17E2520408781507F1EEDEFDA1E7F9975819898591AA1BA41557D60`.
  x64 format and `fh2mod_init` export verified.
- Previous DLL backup:
  `F:\fh2azitest\fh2-mods\IdleCamera.dll.bak-20261208-200937587`.
- The user subsequently reported all currently implemented functions worked
  perfectly. Logs corroborated continuous playback, HUD hold/release and input
  cancellation. This does not establish exact-garage behaviour or exhaustive
  transition coverage.

### 0.4.0 dedicated exact-garage backend

- Local preparation preserves all 13 cameras, 13 targets, 92 animation tracks,
  12 cuts and the 71.2-second timeline; 26 locator bindings target `player1`.
  Mainland/island entity groups each gain one dedicated component at
  `track_route/idlecamera_cinematic`, id `camera`. Stock state flows use this
  slash-separated entity-path convention.
- Three local data files are registered through ownership-checked `set_file`,
  with own-override rollback on failure. No stock archives or protected HUD/
  pause pages are changed. Registration does not start playback.
- Separate OFF-by-default garage option preserves the default replay backend.
  Switching modes first cancels the existing session; garage failures never
  silently start replay shots.
- Lookup `0x971870` receives borrowed 32-byte native strings and returns a
  standard shared component reference. The reference is released in a finally
  block; cached component/scene values are identity tokens, not dereferenced
  across world teardown without a fresh lookup.
- Component type `0x2C8F538`; load `0x4DA4D0`, play `0x4DBFA0`, stop `0x4DF620`,
  scene accessor `0x4DFBF0`, scene-ready check `0x17468F0`. Every entry prefix
  was compared against the local executable. Load uses flags `0x60000`.
- Native component state `+0x314` progresses through asynchronous states 1-3.
  State 4 is insufficient alone: require nonnull resource `+0x300`, a scene and
  ready bindings. Loading/missing-component waits are bounded to 10 seconds;
  successfully prepared scenes do not time out during the longer idle delay.
- Native play's `+0x268` flag must remain false: its true branch calls
  `0x4DDD70`/`0x4DEAC0` and rewrites car presentation/grid indices. Prepared
  component XML requests `SetGridIndex=false`; the runtime independently
  refuses a nonzero native flag before loading/playback. No hand-written native
  constructors or car/index setters are used.
- Scene data `[scene+0x68]`: duration `+0x48`, current time `+0x54`.
  This distinction was verified from native seek `0x174DFE0`, which clamps
  requested time against `+0x48` and writes `+0x54/+0x58`.
  Scene `+0xD0` is playback speed; `+0xD4` retains paused speed.
  Native `0x17468C0` reports active playback while duration >= current time.
- Timeline looping is requested in XML, with an explicit end-of-timeline
  restart if the engine leaves the owned scene ended. Early stop/pause is not
  treated as an invitation to restart. Invalid timing/speeds fail explicitly.
- Player-car replacement after preparation was rejected until restart, rather
  than risking stale locator bindings. Stop checks component/resource identity
  before acting and does not perform an unowned global presentation reset.
  Whether component stop fully restores visible freeroam presentation is an
  explicit live acceptance item, not inferred from an unchanged camera group.
- Release warnings-as-errors build and detector/session CTests pass, including
  focused garage timeline/end/pause/invalid-state policy cases. Compilation and
  static checks do not prove native runtime playback or visual restoration.
- The HUD hold API still lacks game-HUD opacity. Stock speedometer visibility
  binds directly to `IsVisible`; custom-layer fades are not a proven solution
  for fading the whole game HUD. No protected UI file workaround is installed.
- Deployed with the target Azimuth closed. Final build/installed DLL SHA-256:
  `944CD6A87D1AE7C5796D7178753245DCEBA1CE29A693D12C02B075C95526D4B0`.
  x64 format and `fh2mod_init` export verified; all three installed data-file
  hashes match generated output. Source comparison independently confirms
  all 26 retargeted definitions, 92 unchanged tracks and preservation of every
  original mainland/island entity after removing the single appended entity.
- Known working 0.3.0 retained at
  `F:\fh2azitest\fh2-mods\IdleCamera.dll.bak-20261208-203945458`;
  its hash matches the user-confirmed 0.3.0 hash recorded above.
  Exact mode remains OFF each launch.
- Subsequent user testing confirmed camera binding, playback, looping and HUD
  hiding. The log shows playback at 20:48:09.590, a completed 71.2-second loop at
  20:49:20.796 and input cancellation at 20:49:23.579. HUD release succeeded,
  but the camera remained at the cinematic pose: merely stopping the component
  was insufficient. The previous ownership check released the camera instead
  of reselecting driving mode.

### 0.4.1 restoration, release checking and localization

- Stop the owned component, then reacquire the primary view and require the
  original view/director. Leave an already-restored driving camera untouched.
  Otherwise reselect the saved group through verified native setter `0xFE5780`
  only when the current active camera is `Cinematics::CinematicGameCamera`
  (vtable `0x2F3BAD0`) and the group's saved camera entry still matches.
  Verify the resulting view, director, group and active camera before reporting
  restoration. No raw camera-pointer writes or unknown global reset calls.
- Component/resource replacement releases ownership, including on restoration
  retries after the scene has already stopped. Another view or camera mode is
  not overwritten. A concurrent mod using the same native cinematic-camera
  class cannot be reliably distinguished; concurrent cinematic mods remain
  unsupported. Released-camera logs include the observed group and vtable.
- Focused portable policy cases cover owned cinematic restoration, an already
  restored camera, another camera mode, scene replacement and view/director
  replacement. Passing them does not prove the live native transition.
- `FH2ModInfo.github_repo = "suderek22/FH2_IdleCamera"` and `check_updates = 1`
  delegate version checks and notifications to the platform. No private HTTP
  updater or GitHub publication is added.
- Use `FH2_TR_DESCRIPTION`, `FH2_TR` and `FH2_ADD_TRANSLATIONS` with the SDK's
  `extract.py`/`po2inc.py` workflow. Embed 14 non-English catalogues, 11 menu
  strings each; English source fallback covers the two English locales.
  All 16 platform language tags are covered. Keep commands and logs English.
- Catalogue validation checks UTF-8, source msgids, complete translations and
  actual menu limits (30 characters for toggles, 26 for the slider, 450 for help).
  Generated-source and catalogue freshness run under CTest. The SDK-generated
  three-digit octal UTF-8 escapes trigger MSVC C4125 before following digits;
  suppress only that warning around the generated include and verify all 154
  translated strings survive byte-exact in the compiled DLL.
- Release warnings-as-errors build and four CTests pass after regenerating the
  source template. Native driving-camera return, update notifications against
  a newer published release and language-specific game font rendering require
  live acceptance; do not infer them from compilation or source checks.

### 0.4.2 car-change recovery

- The 0.4.1 test log records a ready scene before a car change, followed by
  `player car changed after garage binding; restart game before exact-garage
  testing`. Idle detection still reached its threshold, but the latched garage
  fault prevented playback. No 0.4.1 camera restoration was exercised.
- On the lifecycle thread, 0.4.2 waits for an in-flight load before rebinding.
  For a verified, stopped owned scene, the game's unload entry `0x4DF750`
  dispatches to `0x4DF790`, used by the stock cutscene unload state. It stops
  and releases the component's scene and sets load state to zero; its helper
  `0x2D1A20` clears the resource at component `+0x300`. Both are checked after
  the call before requesting a fresh load for the new player car.
- Do not unload a playing scene, a replaced scene or an unowned resource; other
  errors still latch. The unload entry is signature checked. Tests cover no
  change, unloaded, loading, safely reloadable and rejected ownership/playback
  states.
- The user confirmed camera restoration and successful playback after changing
  car. The log shows scene unloading/reloading at 21:20:48, a new cinematic
  start at 21:21:02, a full loop and driving camera restoration at 21:22:21.
- HUD hiding failed in this session because the platform reported its HUD page
  did not have the layer's values at 21:19:03, and turned the layer off. IdleCamera
  correctly reported HUD unavailability at 21:19:39 and continued playback
  without a hold. Media overrides were enabled and the platform-generated HUD
  override on disk matched its debug copy. The layer's code checks completed
  after ANNA reported the HUD page at 21:18:56, unlike a previous successful
  session, suggesting a platform startup race; the logs do not prove the exact
  property-lookup ordering. A restart repeated the same platform failure at
  21:28:02. The user declined replacing the shared platform and approved an
  experimental mod-only native fallback with the ownership limitation above.
