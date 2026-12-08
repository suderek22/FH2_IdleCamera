# IdleCamera 0.5.1 - tester release

The original garage cinematic plays around your parked car in offline freeroam.
It loops until input, movement, a transition or another camera takes over.
The previously tested 0.4.4 restored all driving views and hid the HUD.
Version 0.5.1 refreshes the scene at each settled idle period to avoid stale
positions after driving or changing cars; the user confirmed the fix in-game.

## Installation

With the game closed, copy only `dist\IdleCamera.dll` to the launcher's
`fh2-mods` folder. FH2 Mod Platform 2.9.1 or newer and the supported FH2
1.0.0.64 build are required. No ZIP, separate translations, license file or
`IdleCameraData` folder is needed. Translations and third-party notices are
embedded in the DLL.

At startup the mod reads the cinematic and freeroam entity files from the
installed game's archives, validates and transforms them locally, and asks the
platform to install its media overrides. It never changes stock archives or
distributes game-derived XML. If existing overrides differ or registration
fails, the cinematic is unavailable and the reason is logged in
`fh2-mods\platform.log`. Other mods' entity overrides cannot be merged.

## Settings

The IdleCamera page has three options:

1. **Enable idle camera:** ON by default. Turning it off cancels playback.
2. **Hide game HUD:** ON by default. Player labels and other mods' overlays
   are not hidden.
3. **Idle delay (seconds):** 10 through 60 in steps of five, default 20.
   The delay is saved in `fh2-mods\IdleCamera.ini`; changing it resets the
   countdown. The two toggles reset to ON each launch.

## Tester checklist

Start offline, park in a clear freeroam area, release the controls and wait
20 seconds (or your saved delay). Check that the garage sequence loops, the HUD hides and input
restores the HUD and the selected driving camera. Repeat with HUD hiding off,
with the mod disabled, after changing cars and driving away, and from each driving view. Also
drive to another location without changing cars and confirm the shots follow. Test
pause, transitions and focus loss. Inspect `fh2-mods\platform.log` or use the
platform's `idlecamera_status` command if playback does not start.

HUD hiding prefers the platform hold. If its layer is unavailable, an
experimental native fallback uses checked UI-thread calls. Its native
suspension has no ownership counter: concurrent HUD-hiding mods or game
requests can conflict with restoration. Test without them first. HUD fades are
not implemented. Do not combine with other cinematic or drone-camera mods.
Some wheel-only buttons, mouse-wheel input and non-XInput controllers are not
fully observed; input sampling is approximately 60 Hz. Hot-unloading is not
supported.

## Build

Requires Windows x64, Visual Studio C++ build tools, CMake, Python 3 and the
FH2 Mod Platform SDK with its localization tools. CMake fetches pinned miniz
and pugixml sources. The runtime and dependencies are statically linked.

```powershell
.\build.ps1 -PlatformIncludeDir 'F:\fh2port-windows\FH2-Mod-Platform-TrackLoader-2.9.2\include'
```

The script runs the automated tests and builds `dist\IdleCamera.dll`. Add
`-DeployTo 'F:\fh2azitest'` to deploy to that existing launcher with the game
closed. It backs up a different DLL and verifies the installed SHA-256 hash.
It never launches the game or removes existing sidecars.

The platform checks `suderek22/FH2_IdleCamera` for newer GitHub releases; a
local build does not publish one. For research history and details see
[SPEC.md](SPEC.md). Dependency licenses are in
[THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt) and in the DLL resource.
