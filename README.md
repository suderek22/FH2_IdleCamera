# IdleCamera

A Forza Horizon 2 mod for the FH2 Mod Platform. When your car sits idle in
freeroam, the original garage cinematic camera plays around it, like the idle
cameras in other open-world racing and driving games. Any input, movement, a
transition or another camera ends it and restores your driving camera.

## Features

- Starts after the car has been idle for a configurable time (default 20 s).
- Works from every driving camera view.
- Hides the game HUD while the cinematic plays and restores it afterwards.
- Follows the car after driving to another place or changing cars.
- Translations and third-party notices are embedded in the single DLL.

## Requirements

FH2 Mod Platform 2.9.1 or newer and the supported FH2 1.0.0.64 build.

## Installation

With the game closed, copy `IdleCamera.dll` to the launcher's `fh2-mods`
folder and start the game. No other files are needed.

At startup the mod reads the cinematic and freeroam entity files from the
installed game's archives, transforms them locally and asks the platform to
install its media overrides. It never changes stock archives or distributes
game-derived data. Problems are logged in `fh2-mods\platform.log`.

## Settings

1. **Enable idle camera:** ON by default.
2. **Hide game HUD:** ON by default. Other mods' overlays are not hidden.
3. **Idle delay (seconds):** 10 to 60 in steps of five, default 20. Saved in
   `fh2-mods\IdleCamera.ini`.

The two toggles reset to ON on each launch.

## Known incompatibilities

- [Pantsedit/FH2-DroneMode](https://github.com/Pantsedit/FH2-DroneMode)
  (installed through Extra Options) patches game functions that IdleCamera
  must hook, so the platform refuses the hooks and the camera stays disabled.
  Disable it and restart. Other drone-camera mods are untested, and cinematic
  or drone-camera mods should not be combined with this one.
- HUD hiding has no ownership counter; other HUD-hiding mods can conflict.
- Existing entity overrides from other mods cannot be merged.

If the cinematic does not start, check `fh2-mods\platform.log` or run the
platform's `idlecamera_status` command.

## Build

Requires Windows x64, Visual Studio C++ build tools, CMake, Python 3 and the
FH2 Mod Platform SDK with its localization tools. CMake fetches pinned miniz
and pugixml sources; everything is statically linked.

```powershell
.\build.ps1 -PlatformIncludeDir '<path to FH2 Mod Platform>\include'
```

The script runs the automated tests and builds `dist\IdleCamera.dll`. Add
`-DeployTo '<launcher folder>'` to install it into a launcher with the game
closed; it backs up a different DLL and verifies the installed hash.

Details and research notes are in [SPEC.md](SPEC.md). Dependency licenses are
in [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt) and embedded in the DLL.

## License

GPL-3.0, see [LICENSE](LICENSE).

## Credits

- Author: suderek
- The idea for this mod was given by Don Joewon Song.
