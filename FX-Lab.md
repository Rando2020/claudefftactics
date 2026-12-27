# Splatfall FX Lab

In a development build, press **F8 on the title screen**. For standalone playback use the PowerShell launcher below. It assumes Unreal 5.9 under your Epic Games folder. Pass -EngineRoot for another location. Build SplatfallEditor and open the project in Unreal Editor once before launching to generate the Niagara assets.

```powershell
.\Tools\Start-FXLab.ps1
.\Tools\Start-FXLab.ps1 -Skill frost -Rank 3 -Look Unreal
.\Tools\Start-FXLab.ps1 -AllLooks -Headless
.\Tools\Start-FXLab.ps1 -Skill chain -Rank 3 -Capture
.\Tools\Start-FXLab.ps1 -Suite -Headless
.\Tools\Start-FXLab.ps1 -Suite -Capture
```

Hybrid uses the normal combat presentation. Splat isolates the splat effects. Painted adds the illustrated casting and impact layers where available. Unreal keeps the splat timing and emphasizes Niagara and mesh effects. Fireball and Frost Lance also offer Studio. Hybrid in both combat and the lab also loads the authored systems. The Studio counter shows how many systems loaded from /Game/VFX/Spells out of four (windup, body, impact and aftermath). With none installed the cast uses Hybrid.

Use -Look to start in one style. -AllLooks runs the whole suite across applicable styles. The CSV includes the effective look and Studio package count. Headless checks callbacks only. Use rendered playback to judge the image and sound.

| Control | Action |
|---|---|
| All skills / Tab / click skill name | Open or close the list. Click a skill to queue it after the current cast. Looping waits while browsing. |
| Page Up / Page Down | Switch list pages with the keys or page buttons |
| Prev / Next, A / D or Left / Right | Queue the previous or next skill |
| V / style button | Queue the selected skill and rank in the next style. The arrow shows a pending change. |
| Rank buttons / Replay | Click an available rank or replay the selection |
| 1 / 2 / 3 | Queue an available rank |
| Space / L | Replay once / toggle looping |
| T | Toggle quarter speed |
| C | Toggle rank III cinematic framing for the next cast |
| Q / E / wheel | Rotate / zoom |
| P | Toggle automatic PNG capture after the first hit |
| H | Hide or reveal the lab panel |
| F8 | Return to the title when the timeline finishes |

### Board, formations and recording

- G cycles board defaults, fire, ice and holy field visuals. F cycles skill targets, one target and an area group for compatible spells. The next cast applies the selection.
- Use -Board 1 for Ember Ridge, 2 for Frozen Mere or 3 for Sunken Chapel. -Field accepts Board, Fire, Ice and Holy. -Formation accepts Skill, Solo and Area. These are visual fixtures and leave combat data unchanged.
- Add -Profile for the Unreal frame timing display and an Unreal Insights trace alongside the log. The panel shows peak active Gaussian splats and elapsed time between game ticks, including loading stalls. It does not count Niagara particles. Use the GPU track in Unreal Insights for GPU timings. Headless results cannot predict GPU performance.
- Use -Record to write one cast as a numbered sequence of PNGs at a fixed simulation step. A recording can take hundreds of MB. Load one sequence per side in [FX Review](Tools/FX-Review.html) to step, scrub, compare and export notes. Matching by percent aligns normalized duration. For different source frame rates or heavy hit-stop, compare the actual contact frames manually.

```powershell
.\Tools\Start-FXLab.ps1 -Board 2 -Skill frost -Rank 1 -Field Fire -Record
.\Tools\Start-FXLab.ps1 -Board 2 -Skill frost -Rank 3 -Field Fire -Record
.\Tools\Start-FXLab.ps1 -Board 3 -Skill fireball -Formation Area -Profile
```

The lab uses current stage models as stand-ins on the central tiles. It does not spend resources, apply damage, grant XP or change terrain rules. Some enemies may use another model when absent from the stage. Chain and piercing attacks use multiple targets up to the number of available models. The test compares callbacks against these fixtures. Check range, AI, environmental interactions and legal targeting separately in battle.

Direct flags include `-FXLab -FXSkill=fireball -FXRank=2`, `-FXCapture`, and `-FXSuite -ExitAfterPreview`. Review logs in Saved/Logs and images in Saved/Screenshots. The existing -SkillPreview sequence remains available.

## Fireball in combat

All ranks hit a 3x3 square clipped to the board. Notches mark tiles that can ignite.
Ground fire lasts two full unit turns after the cast. Unit Burn depends on rank.
In FX Lab, press **N** to age the simulated tiles. Recording advances them automatically.

For a development smoke test launch Splatfall.uproject through UnrealEditor with
-game -FireballCombatTest -FXCapture -UseFixedTimeStep -FPS=30 -NoSound.
This places three enemies on Ember Ridge, targets Fireball through the combat controls,
checks MP, damage and expiry, saves six frames in Saved/Screenshots/WindowsEditor and exits.
Run with -FXNoParticles -NullRHI instead of capture to check gameplay without rendering.

## Hits on the target

The struck unit's body reacts to every hit: recoil, lean, lift and squash from `Core/SFImpact.h`, played by
`ASFUnitActor::TakeHit`. A shoved unit is thrown along its path; a shove that is blocked slams and rebounds.
Tune `HitRecoilScale` and `HitLeanScale` on the unit, or turn on `bShowDebug` to draw each blow.

`-game -ImpactTest -NoSound` casts each kind of blow at one foe, checks that it reacts and settles on its tile, logs
`Impact ... passed=1` lines and exits 0 on a pass. Add `-FXCapture` for frames in Saved/Screenshots.
