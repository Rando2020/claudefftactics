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

`Tools\Play-AimArena.cmd -AimTest` plays 12 shots by itself, checks them and the time rules, saves pictures in
`Saved/Screenshots`, writes `AimTest done` to the log and quits.

In a normal battle, P pauses and T slows. Choosing a tile resumes time. Aiming Fireball draws its flight.

To use an editor level instead, open a new empty level and run `Tools/setup_aim_arena.py`. It saves nothing.

## Parts

| File | Job |
|---|---|
| `Source/Splatfall/Core/SFTrajectory.h` | The path solver and playback. Plain C++17, no Unreal types |
| `Source/Splatfall/TacticalPlayerController.*` | Cursor, pause, slow motion and camera keys. The battle and arena controllers build on it |
| `Source/Splatfall/SpellFXComponent.*` | Passes the standard parameters to Niagara and MetaSounds. Listens to the trajectory's events |
| `Source/Splatfall/TacticalTrajectoryComponent.*` | Aims, draws the path and ring, launches. Needs only a board description, no battle code |
| `Source/Splatfall/TacticalTimeComponent.*` | The one owner of game speed: pause, slow motion, hit stop. On the player controller |
| `Source/Splatfall/SFAimArena.*` | The test board, its controls, help text and game mode |
| `Tests/SFTrajectoryTests.cpp` | Path tests, including 100 shots replayed at 30, 60 and 120 fps |

Call `UTacticalTimeComponent::Find(this)->HitStop(.05f)` for a hit stop. Do not set global time dilation anywhere else.

```
g++ -std=c++17 -O2 -Wall -Wextra -Wshadow -o aimtests Tests/SFTrajectoryTests.cpp && ./aimtests
```

## Target ring shader

`SFMaterials::AimRing()` builds it in code, in memory. Nothing is saved, so a packaged build has no ring until
`/Game/Splatfall/Materials/M_AoETargetRing` is approved and saved. To make it by hand: Surface, Translucent, Unlit,
*Used with Instanced Static Meshes* on. Add a Custom node, output type CMOT Float 4, and paste `AimRingHLSL` from
`Source/Splatfall/SFSplatComponent.cpp`.

| Custom node input | Connect |
|---|---|
| `WP` | Absolute World Position |
| `UV` | TexCoord 0 |
| `View` | Camera Vector WS, for the Fresnel term |
| `Primary`, `Secondary` | Vector parameters `PrimaryColor`, `SecondaryColor` |
| `Center` | Vector parameter `RingCenter`, world cm |
| `Radius` | Scalar parameter `BlastRadius`, cm |
| `CoreSize` | Scalar parameter `CoreSize`, half a tile in cm, for the brighter landing tile |
| `Clock` | Scalar parameter `Clock`, real seconds, so it moves while paused |
| `Solid` | Scalar parameter `Solid`: 0 ring, 1 plain colour for the path dots |

Output: mask RGB, divide by EyeAdaptation, into Emissive Color. Mask A into Opacity.

## Milestone 1 assets: dry run, nothing created yet

| Asset | Made from |
|---|---|
| `/Game/Splatfall/Materials/M_AoETargetRing` | The ring shader above, saved. Defaults: `PrimaryColor` 1, .42, .08; `SecondaryColor` 1, .86, .45; `BlastRadius` 150; `CoreSize` 50; `Clock` 0; `Solid` 0 |
| `/Game/VFX/Aim/NS_SpellTrajectory_Arc` | New Niagara system, spec below |
| `/Game/Audio/Aim/MS_SpellAim_Tick` | New MetaSound Source, spec below |
| `/Game/Audio/Aim/MS_TacticalPause_Loop` | New MetaSound Source, spec below |

No existing asset changes.

### NS_SpellTrajectory_Arc

| User parameter | Type | Default |
|---|---|---|
| `User.PathPoints` | Position Array | empty, filled by `USpellFXComponent` |
| `User.PrimaryColor`, `User.SecondaryColor` | Linear Color | the ring's defaults |
| `User.BlastRadius` | Float | 150 |
| `User.ForceIntensity` | Float | 1 |

One CPU emitter, `Arc`, world space, infinite loop:

1. Emitter Update: Spawn Burst Instantaneous, count = `User.PathPoints` Length, capped at 512. Loop duration infinite.
2. Particle Spawn: Position = `User.PathPoints` Get(ExecutionIndex). RibbonLinkOrder = ExecutionIndex. Ribbon Width = 6 x `User.ForceIntensity`. Color = lerp(`User.PrimaryColor`, `User.SecondaryColor`, ExecutionIndex / Length).
3. Particle Update: no lifetime kill. Scale Color alpha = 0.55 + 0.45 x sin((Emitter Age x 3 - ExecutionIndex / 20) x 2 pi).
4. Ribbon Renderer: facing camera, additive unlit particle material, link order bound to RibbonLinkOrder.

The game's pause also slows Niagara, so the arc holds still while paused. The ring keeps pulsing, because its clock is real time.

### MetaSounds

The component sets every input below by name. A sound that lacks one ignores it.

| Input | Type | Used for |
|---|---|---|
| `OnCast`, `OnImpact` | Trigger | Fired once when the matching sound starts |
| `ElementIndex` | Int32 | Picks the element's tone |
| `ImpactForce` | Float | Loudness and low end |
| `ChargePitch` | Float | Multiplies the oscillator frequency. The aim tick gets .8 to 1.6 as the path gets longer |

`MS_SpellAim_Tick`, one shot, mono. On Play triggers AD Envelope (Audio), attack .001 s, decay .045 s. Sine at 880 Hz x
`ChargePitch`, times the envelope, times .25, to Out Mono. The envelope's On Done goes to On Finished.

`MS_TacticalPause_Loop`, endless, mono. Sine at 55 Hz x .5, plus Sine at 55.4 Hz x .5, plus Noise (pink) through a One-Pole Low
Pass Filter at 300 Hz x .15. Multiply the sum by .3, to Out Mono. On Finished stays unconnected; the component fades it in and out.

## Limits

- Battles preview the flight of Fireball only. It passes over scenery, because the rules let it. Ricochets and wells stay in the arena until spells are data assets.
- The arena's ricochet ignores height differences below its flight line and has no damage.
