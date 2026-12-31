# FEFFE Train Mod 1.0

Drive the trains and trams of GTA VI, or ride them as a passenger. A ViceHook plugin (`.asi`) for unofficial PC ports (made for VODKA, game build 1.0.2.1). Story Mode only.

## Install
Copy `FeffeTrain.asi` and `sounds/FeffeTrain_horn.wav` into your port's `mods` folder, next to `ViceHook.dll`.

## Controls
| Key | Action |
|---|---|
| F6 | Drive the nearby train / leave |
| G | Ride as passenger / get off |
| F8 (pad: LB + D-pad right) | Menu |
| W / S | Accelerate / brake and reverse |
| Space | Emergency brake |
| Mouse, wheel | Look around, zoom |
| Arrows | Move the driver camera |
| C | Change camera |
| L | Train lights |
| O | Open / close doors |
| H | Horn |
| F9 | Controls help |

## Build from source
Run `build.bat` (needs Git, Python 3 and an internet connection). It downloads the ViceHook SDK at the commit used for this release and compiles `src/FeffeTrain.cpp` with Zig.

`tools/make_horn.py` (needs NumPy) generates the horn sound.

## Credits
- **[ViceHook](https://github.com/0x000NULL/vicehook)** by Ethan Aldrich (MIT): plugin loader and SDK. The train model keys come from its `menu/spawnlist.h`, and the free mouse look follows the method used by its ViceMenu (`menu/menu.cpp`).
- **GTA VI NativeDB** from ScriptHook VI (https://github.com/modpapi/scripthook-vi), [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/), turned into C++ wrappers by ViceHook (`sdk/inc/natives.h`).
- **[Kerosene](https://github.com/ACDevkit/Kerosene)** by ACDevkit and contributors: visual inspiration for the menu layout. No Kerosene code is included.
- **[Zig](https://ziglang.org)**: compiler used for the build.
- The mod's code was written with the help of **Claude** (AI, by Anthropic). The horn is a synthesized sound made for this mod, not a recording.

License texts and notices: see `THIRD_PARTY_NOTICES.md`.

This is an unofficial fan mod, not affiliated with Rockstar Games or Take-Two. It contains no game files.
