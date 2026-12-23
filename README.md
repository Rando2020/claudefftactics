# Splatfall for Unreal Engine 5

The Splatfall tactics demo, moved to Unreal so it can use Lumen, hardware ray tracing, HDR output and Unreal 5.9's experimental Gaussian splats.

## What's in here

| Path | What it is |
|---|---|
| `Source/Splatfall/Core/` | The full game rules in plain C++17 with no Unreal types. Same rules as the web build: Charge Time turn order, Move and Jump with height, facing, damage, abilities with Lv 1 to 3, Burn, Slow, Protect, Regen and the enemy AI. |
| `Tests/` | 246 checks plus 200 AI-vs-AI battles for the rules. Builds and runs without Unreal. |
| `Source/Splatfall/*.cpp` | The Unreal layer: board, units, camera, input, HUD, lighting rig and spell effects. |
| `Art/Characters/*.glb` | The six painterly characters from the web demo (knight, mage, cleric, goblin, brute, hexer) as glTF. |
| `Shaders/` | HLSL for the toon post-process and the Gaussian splat sprite material. |
| `Config/` | Lumen, hardware ray tracing, ray-traced shadows, virtual shadow maps, TSR and DX12 turned on. |

**What's verified:** the rules in `Core/` and the character glTF files. The rules compile with strict warnings and pass every test, and the glTF files pass the Khronos validator with zero errors. **What's not:** I couldn't compile the Unreal layer, because Unreal can't run where I built this. It uses long-stable UE5 APIs, but expect to fix a few compile errors on the first build. Paste them back to me if you hit any.

## Setup (about 15 minutes)

You need Unreal Engine 5.9 from the Epic Games Launcher, and Visual Studio 2022 with the "Game development with C++" workload.

1. **Open the project.** Right-click `Splatfall.uproject`, choose **Generate Visual Studio project files**, then double-click `Splatfall.uproject`. Say **Yes** when it asks to rebuild the Splatfall module. If you have a different 5.x version installed, right-click the `.uproject` and use **Switch Unreal Engine version** first.
2. **Make the battle level.** In the editor: **File > New Level > Empty Level**. Save it as `Content/Maps/Battle`. Then go to **Edit > Project Settings > Maps & Modes** and set it as both the Editor Startup Map and the Game Default Map. The game mode is already set project-wide, so the level needs nothing else. The battle manager, lights, sky, fog and post-process all spawn themselves.
3. **Press Play.** You should get the board, the seven units and a playable battle with primitive stand-in figures. Everything below makes it look better.

## Bring in the painterly characters

1. In the Content Browser, create the folder `Content/Splatfall/Characters`.
2. Drag in the six files from `Art/Characters/`. In the import dialog, turn on **Combine Static Meshes** (each character is built from many small parts) and import as a static mesh.
3. Rename the meshes `SM_knight`, `SM_mage`, `SM_cleric`, `SM_goblin`, `SM_brute` and `SM_hexer`. Units pick them up automatically by name.
4. If a character faces sideways, select its unit actor while playing and adjust **Mesh Yaw Offset** (try 90 or -90). glTF and Unreal disagree about which way is forward, and the importer version decides the fix.

These are the blocky stand-in models from the web demo, so they're useful for silhouettes and scale. For the real game, sculpt and hand-paint proper models in Blender, rig them on the UE Mannequin skeleton and replace `ASFUnitActor`'s static mesh with a Skeletal Mesh component.

## The toon and painterly look

1. Create a Material `Content/Splatfall/Materials/PP_Toon`. Set **Material Domain** to *Post Process* and **Blendable Location** to *Before Tonemapping*.
2. Add a **Custom** node and paste the code from `Shaders/ToonPostProcess.ush`. Wire its inputs as the comments say:
   - **Scene:** SceneTexture:PostProcessInput0.
   - **Albedo:** SceneTexture:BaseColor.
   - **UV:** ScreenPosition, ViewportUV output.
   - **Brush:** a grey brush-stroke texture, tiled with world-aligned UVs.
   - **TexelSize:** 1 divided by ViewSize.
   - **Tints:** plain vector constants.
3. Plug the Custom node into **Emissive Color** and save. The battle manager finds `PP_Toon` at that path and adds it to the post-process volume on the next Play.

Because it re-bands the lit image, every light in the scene goes through the painted 3-tone ramp, including Lumen's bounce light and the spell lights, and spell lights keep their colour.

## Spell effects

Every ability already flashes a real point light at impact (a charge glow on the caster, then a burst on each target). Lumen bounces that colour onto the board, and the two strongest lights cast ray-traced shadows. **Spell Light Scale** on the BattleManager actor turns them all up or down.

### Preparing effects

Build SplatfallEditor and open the project in Unreal Editor 5.9 once before packaging or starting a standalone game. On editor startup the Splatfall module creates missing Niagara systems and animated sprite materials under `/Game/Splatfall/VFX`. The generator preserves existing systems. It derives Flame and Rune from DirectionalBurst, and Smoke and Arc from RadialBurst. The folder is included in the cook. A clean build machine needs the editor generation step before cooking.

`SFSpellFX.cpp` adds these bursts to the existing hit callbacks. The world-space meshes and tile marks are temporary and have no gameplay collision. Rank III camera movement can be disabled with **Skill Camera** on the camera pawn. The caster motion uses the visual component of the current character model.

### Watching the showcase

From the project folder in PowerShell, with UnrealEditor.exe on PATH, run

```powershell
UnrealEditor.exe "$PWD\Splatfall.uproject" /Engine/Maps/Entry -game -SkillPreview
```

The non-shipping preview plays Fireball, Frost Lance, Chain Lightning, Renewal, Sanctuary and Sunlance, then normal turn order begins. It uses synthetic targets and does not apply damage. Add `-CaptureSkillPreview` for screenshots in Saved/Screenshots or `-ExitAfterPreview` to close automatically. The demo board should log eight impacts and `idle=1`. Inspect the marks on elevated tiles, verify the camera returns after each spell and check the HUD against the brightest frames.

## Audio

All sound is synthesised in C++ when the battle starts (`SFAudio.cpp`), so there are no audio assets to import: an original looping battle theme in D minor plus effects for menu moves, confirms and cancels, turn starts, cast charges, hits, misses, heals, buffs, one impact sound per element, deaths, level-ups, and victory and defeat jingles. **Music Volume**, **Sfx Volume** and **Music** are on the BattleManager's Audio component. To swap in recorded sounds later, replace the calls in `USFAudioComponent::Play` with `USoundBase` assets.

## Gaussian splat stages (Unreal 5.9)

Unreal 5.9 imports PLY and SPZ splat files as an experimental feature, driven through Niagara. Enable it in **Edit > Plugins** (search "Gaussian"), then drop a splat file into the Content Browser and place it in the Battle level under the board.

A good workflow for a painted stage:

1. Build or paint the diorama in Blender.
2. Render it from many angles.
3. Train it into splats with Postshot or another 3DGS trainer, or generate one from concept art with World Labs' Marble.
4. Import the result into the Battle level.

Keep the tile board for gameplay and set its tile materials to fully transparent or masked, so the board handles clicks and line-of-sight while the splats provide the visuals. If 5.9's built-in support is too limited, the Unreal marketplace has several third-party splat renderer plugins.

## Controls

| Input | Action |
|---|---|
| Click a tile | Move or target |
| 1 to 9, or arrow keys + Enter | Choose a menu command |
| Esc, Backspace or right-click | Go back |
| W | Wait (end turn) |
| Q / E | Rotate the camera 90 degrees |
| Mouse wheel | Zoom |
| T | Toggle slow motion |
| M | Toggle music |

## Code map

| Class | Job |
|---|---|
| `ASFGameMode` | Sets the pawn, controller and HUD, spawns the battle manager, and turns on HDR output in packaged builds when the display supports it. |
| `ASFBattleManager` | Owns `sf::Battle`. Builds the board with instanced cubes, spawns units and the lighting rig, runs the turn state machine (player menus, targeting previews, enemy AI), and plays FX, lights and damage numbers. |
| `ASFUnitActor` | Visuals for one unit: walking with hops on height changes, lunges, leaps, cast lift, hit flash, death, and 12 fps stepped idle motion. |
| `ASFCameraPawn` | Long-lens tactics camera with 90 degree steps and zoom. |
| `ASFPlayerController` | Picks tiles under the mouse and polls keys, so no input assets are needed. |
| `ASFHUD` | Canvas HUD: turn order, unit panel, command menu with level pips, targeting preview, HP bars, status tags, floating numbers, log and banners. Swap it for UMG once the art direction is set. |

## Running the rules tests

```
g++ -std=c++17 -O2 -Wall -Wextra -Wshadow -o sftests Tests/SFCoreTests.cpp Source/Splatfall/Core/SFCore.cpp
./sftests
```

On Windows, from a Developer Command Prompt: `cl /std:c++17 /EHsc /O2 Tests\SFCoreTests.cpp Source\Splatfall\Core\SFCore.cpp`.

## Suggested next steps

1. Get the first build compiling and playable with the stand-ins.
2. Import the characters and make `PP_Toon`. This gives the biggest visual jump for the least work.
3. Review the six rank III skills with `-SkillPreview` and tune the generated systems.
4. Try one splat stage under the board.
5. Replace the stand-in characters with rigged, hand-painted skeletal meshes, and move the HUD to UMG.
