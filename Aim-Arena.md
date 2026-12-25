# Aim arena: spell paths and tactical pause

Milestone 1 of the spellcasting slice. A spell's path is solved once. The preview draws it and the projectile replays it,
so the landing tile cannot differ from the preview, at any frame rate or game speed.

## Play it

Run `Tools\Play-AimArena.cmd` with the Unreal editor closed. It builds the project and opens the arena. No map is needed.

| Control | Action |
|---|---|
| Mouse / click | Aim / fire |
| 1, 2, 3 | Lob, ricochet, lob past a gravity well |
| R | Blast radius 0 to 3 |
| P | Tactical pause. The camera and aiming keep working |
| T | Slow motion |
| H | Test a hit stop. Slow motion and pause must survive it |
| B | Debug drawing: path, bounces, dummies, well, game speed |
| Q / E / wheel | Rotate / zoom |

In a normal battle, P pauses and T slows. Choosing a tile resumes time. Aiming Fireball draws its flight.

To use an editor level instead, open a new empty level and run `Tools/setup_aim_arena.py`. It saves nothing.

## Parts

| File | Job |
|---|---|
| `Source/Splatfall/Core/SFTrajectory.h` | The path solver and playback. Plain C++17, no Unreal types |
| `Source/Splatfall/SpellTrajectoryComponent.*` | Aims, draws the path and ring, launches. Needs only a board description, no battle code |
| `Source/Splatfall/TacticalTimeComponent.*` | The one owner of game speed: pause, slow motion, hit stop. On the player controller |
| `Source/Splatfall/SFAimArena.*` | The test board, its controls, help text and game mode |
| `Tests/SFTrajectoryTests.cpp` | Path tests, including 100 shots replayed at 30, 60 and 120 fps |

Call `UTacticalTimeComponent::Find(this)->HitStop(.05f)` for a hit stop. Do not set global time dilation anywhere else.

```
g++ -std=c++17 -O2 -Wall -Wextra -Wshadow -o aimtests Tests/SFTrajectoryTests.cpp && ./aimtests
```

## Target ring shader

`SFMaterials::AimRing()` builds it in code, in memory. Nothing is saved, so a packaged build has no ring until
`/Game/Splatfall/Materials/M_VFX_AimRing1` is approved and saved. To make it by hand: Surface, Translucent, Unlit,
*Used with Instanced Static Meshes* on. Add a Custom node, output type CMOT Float 4, and paste `AimRingHLSL` from
`Source/Splatfall/SFSplatComponent.cpp`.

| Custom node input | Connect |
|---|---|
| `WP` | Absolute World Position |
| `UV` | TexCoord 0 |
| `Primary`, `Secondary` | Vector parameters `PrimaryColor`, `SecondaryColor` |
| `Center` | Vector parameter `RingCenter`, world cm |
| `Radius` | Scalar parameter `RingRadius`, cm |
| `Clock` | Scalar parameter `Clock`, real seconds, so it moves while paused |
| `Solid` | Scalar parameter `Solid`: 0 ring, 1 plain colour for the path dots |

Output: mask RGB, divide by EyeAdaptation, into Emissive Color. Mask A into Opacity.

## Sound

`LaunchSound`, `BounceSound` and `ImpactSound` on the component are empty. Any MetaSound works. Give it these inputs and
the component fills them in on each play:

| Input | Type | Suggested use |
|---|---|---|
| `ElementIndex` | Int32 | Picks the noise colour through a Trigger Route or a switch |
| `ImpactForce` | Float | Multiplies the output gain and the low sine's level |
| `ChargePitch` | Float | Multiplies the oscillator frequency |

A first impact: On Play triggers an AD Envelope (attack 0.005 s, decay 0.25 s). Mix a Sine at 90 Hz x `ChargePitch` with
Noise through a One-Pole Low Pass at 1200 Hz, multiply by the envelope and by `ImpactForce`, then connect Out Mono and On Finished.

## Limits

- Battles preview the flight of Fireball only. It passes over scenery, because the rules let it. Ricochets and wells stay in the arena until spells are data assets.
- The arena's ricochet ignores height differences below its flight line and has no damage.
