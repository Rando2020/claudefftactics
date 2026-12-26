# Splatfall: guide for every AI working in this repo

Read this first. Three AI assistants work on this project (Claude in the cloud, Claude Code in a terminal on the
owner's PC, and ChatGPT/Codex), plus the owner, Ziah. This file keeps us out of each other's way.

## Local project entry point

Build, edit and play the project beside this guide. The parent folder contains earlier snapshots and linked worktrees. Its Play-Splatfall.cmd and feature shortcuts launch this project's code. Keep new shared features in this checkout. Before starting work, check the branch, pending edits, and existing runtime implementation with the other contributors.

For a skill, trace its ID through SFSpellStyle.h, SFSpellFX.cpp, SFBattleManager.cpp and SFAudio.cpp. Reuse the existing cast and impact WAVs in RawAssets/Audio, Niagara assets in Content/VFX/Spells and Content/Splatfall/VFX, and painted art in RawAssets/SpellFX. Combat and FX Lab share PrepareCastEffects for the authored Fireball and Frost packages. Keep hit callbacks and sound on the gameplay timeline. Check the skill in combat as well as in preview. The directories under Saved are build outputs and review material.

## What the game is

Splatfall is a 2.5D tactics RPG in the style of Final Fantasy Tactics, built in Unreal Engine 5.9 with C++.
**Spells reshape the battlefield.** The live skill presentation combines authored Niagara effects, painted impacts, Gaussian splats and rank-specific audio. Fire burns, ice makes units slide,
holy ground protects. The look: Ziah's painted character drawings, rigged as smooth 2.5D puppets with an ink outline, on a
painted diorama board with soft glowing spells and a light tilt-shift. Characters are **not** pixelated.

**Current goal: a vertical slice.** Title screen, a short story beat, three battles that each show off a terrain
trick, a results screen between them. Favour gameplay and game feel over new rendering tech.

## Lanes (who owns what)

| Who | Owns | Stays out of |
|---|---|---|
| ChatGPT / Codex | Spell visuals: `Source/Splatfall/SFSpellFX.*` | Everything else unless a task says so |
| Claude Code (terminal on the PC) | In-editor work through the Unreal MCP: importing models and art, levels, `Content/` assets | `Source/` unless asked |
| Claude (cloud) | Game systems, rules (`Source/Splatfall/Core/`), HUD, board, rendering, input, camera | `SFSpellFX.*` while a spell PR is open |
| Ziah | Direction, art generation (ChatGPT images, Tripo/Meshy models), playtesting | |

If you need to change a file in someone else's lane, say so in your PR description so the owner can review it.

## Workflow

- **Branch per task, then a pull request into `main`.** Small, focused PRs. Don't push straight to `main`.
- The PC folder is the live project. Start new local work from local `main`, which can contain integrated work awaiting publication. Check `git status -sb` and compare `main` with `origin/main` before syncing. Coordinate a branch switch with anyone using the live folder.
- Binary files (`.uasset`, `.umap`, `.png`, `.glb`, `.fbx`) go through **Git LFS** (see `.gitattributes`).
- Line endings: **LF** in source files.
- Write the PR description for Ziah: what changed and what it looks or plays like, in plain words.

## Layout

| Path | What it is |
|---|---|
| `Source/Splatfall/Core/` | The game rules in plain C++17, no Unreal types: turn order (CT), movement and jump, facing, damage, abilities Lv 1-3, statuses, splat terrain, enemy AI |
| `Tests/SFCoreTests.cpp` | Rules tests plus AI-vs-AI battles. Runs without Unreal |
| `Source/Splatfall/SFBattleManager.*` | Board, terrain kinds, props, turn flow, menus, facing step, highlights, lighting rig |
| `Source/Splatfall/SFHUD.*` | The whole HUD, drawn on the canvas (FFT remaster style) |
| `Source/Splatfall/SFSplatComponent.*` | Gaussian splat renderer, and every material built in code (`SFMaterials`) |
| `Source/Splatfall/SFSpellFX.*` | Spell choreography (ChatGPT's lane) |
| `Source/Splatfall/SFHUDStatus.cpp` | The status screen and party preparation page |
| `Source/Splatfall/SFArt.*` | Loads portraits, icons and sprite sheets from `RawAssets/`; HUD colours |
| `Source/Splatfall/SFUnitActor.*` | One unit's visuals and animation: the rigged drawing if its class has one, else the 3D model |
| `Source/Splatfall/SFPuppet.*` | The puppets: loads the rig, poses the skeleton, builds the mesh each frame |
| `Source/Splatfall/SFModel.*` | Fully 3D characters: loads the model, plays its clips, skins it and draws it in the puppets' style |
| `Tools/build_models.py` | Turns `Art/Characters/Rigged/<class>.glb` into `RawAssets/Models/<class>.mdl`. A class with a model uses it instead of its puppet |
| `Tools/build_puppets.py` | Rigs `RawAssets/Concepts/<class>_turnaround.png` into `RawAssets/Puppets/` and `RawAssets/Figures/` |
| `Source/Splatfall/SFCameraPawn.*`, `SFPlayerController.*` | Camera (with tilt-shift DOF) and input |
| `Source/Splatfall/SFAudio.*` | Synthesised music and sound effects |
| `RawAssets/` | Art the game loads from disk: `Portraits/<UnitName>.png`, `Icons/<ability id>.png`, `Concepts/` turnaround sheets, `Fonts/` |
| `Art/Characters/<class>.glb` | Character models; imported in the editor as `Content/Splatfall/Characters/SM_<class>` |

## Building and testing

Rules tests (no Unreal needed, runs anywhere):

```
g++ -std=c++17 -O2 -Wall -Wextra -Wshadow -o sftests Tests/SFCoreTests.cpp Source/Splatfall/Core/SFCore.cpp && ./sftests
```

Unreal (Windows, UE 5.9 at `C:\Users\jojo3\Epic Games\UE_5.9`):

```
& "C:\Users\jojo3\Epic Games\UE_5.9\Engine\Build\BatchFiles\Build.bat" SplatfallEditor Win64 Development -Project="<path>\Splatfall.uproject" -WaitMutex
```

- The editor target **can't build while any UE 5.9 editor or game is open** ("Live Coding is active"). Close them,
  or press Ctrl+Alt+F11 in the editor for .cpp-only changes (header changes need a full rebuild).
- To compile-check without closing the editor, build the game target `Splatfall` instead of `SplatfallEditor`.
- Run the game in a window: `UnrealEditor.exe "<path>\Splatfall.uproject" -game -windowed -ResX=1600 -ResY=900`.
  First launch after material changes sits black while shaders compile.

## Spell VFX

For Unreal 5.9 spell work, follow [tactics-spell-vfx](.claude/skills/tactics-spell-vfx/SKILL.md)
as the shared workflow. Separate tile telegraph, caster windup, impact and turn-based residue.
Before asset edits or any Unreal Python or MCP call, present an exact asset and parameter dry run
and wait for confirmation. Fireball is active in combat. Preview it with
`-game -FXLab -FXSkill=fireball -FXFormation=2`. Press N to advance a unit turn.

## Driving the editor (MCP)

Unreal 5.9 ships its own MCP server (`ModelContextProtocol` + `AllToolsets`, both enabled in the `.uproject`). It starts with
the editor (`Config/DefaultEditorPerProjectUserSettings.ini`) on `http://127.0.0.1:8000/mcp`, which `.mcp.json` points at.
Claude Code picks up Epic's `unreal-engine-skills-for-claude-code` plugin from `.claude/settings.json`.

- Discover tools at runtime with `tools/list`, then `list_toolsets`, the advertised schema tool
  (`describe_toolsets` on this 5.9 installation), and `call_tool`. Don't guess tool names.
- **Compiling with the editor open:** use the Live Coding toolset through MCP for `.cpp` changes instead of closing the editor.
  Header changes still need the editor closed and a full build.
- Save before bulk edits, check every result, and stop Play-in-Editor before creating assets.

## Conventions that bite

- **Warnings are errors**, including shadowing (C4456 to C4459). Don't name locals after members or globals
  (`Tags`, `Cursor`, `Padding`, `Owner`, `Cast` have all broken builds).
- Put braces around `UE_LOG` inside `if`/`else` (C2181 otherwise).
- **ASCII only in source.** Write `TEXT("\u00B7")`, not the character itself.
- **Materials are built in code** at editor startup (`SFMaterials::EnsureAssets`), not by hand. Asset names are
  versioned (`M_PaintedTile3`): when you change a material's graph, bump the name so the editor rebuilds it.
- **Facing:** the game's forward is +X; grid x maps to world X and grid z to world Y. The imported glTF characters
  face +Y, so `ASFUnitActor::MeshYawOffset` is -90. Export new models facing the same way as the turnaround front view.
- **Characters are rigged drawings.** To change one, change its turnaround sheet (front, side, back on white, arms a little
  away from the body, empty hands), then run `python Tools/build_puppets.py <class>`. A new class needs an entry in `RIGS`:
  its joints, in pixels of the front view. Animations are poses in `SFPuppet::Pose` (joint angles), so every class shares them.
- **Ink pass:** scenery with custom depth stencil value 1 gets an ink outline (`PP_InkScenery1`). Characters carry their own
  outline in the mesh; tiles have none.
- **Equipment** lives in the rules (`Items()` in `SFCore.cpp`). Class stats in the table include the starting outfit. Each item
  needs `RawAssets/Icons/Items/<item id>.png` (white on transparent; the HUD tints it).
- Keep UI textures and fonts in strong references. A weak pointer is lost to garbage collection when a level loads.
- `-SFTour` on the command line walks through the screens and saves `Saved/Screenshots/WindowsEditor/Tour_*.png`.
- The rules in `Core/` must stay free of Unreal types and keep the tests passing.
- Art loads from `RawAssets/` by name at runtime: drop in `Portraits/<UnitName>.png` or `Icons/<ability id>.png`
  and it appears with no code change. Ability ids: attack, fireball, frost, chain, renewal, sunlance, sanctuary,
  shockwave, leap, voidbolt, hex, slam, bomb.
