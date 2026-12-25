# Frost Lance and Chain Lightning in UE 5.9

## Playtest the combo

Aim Frost Lance at an empty tile directly in front of a target. At rank two or three, the numbered route should continue through the unit. An existing fire consumes the freeze on that tile. Empty water becomes walkable for 12 completed unit turns, starting after the caster finishes. A unit still standing on thawing water keeps its footing until it leaves.

For Chain Lightning, put the first enemy on ice or a bridge and the next enemy four or five tiles away. The numbered route should reach the second enemy. Each jump measures Manhattan distance from the last struck tile. Ordinary ground allows three tiles. The spell hits up to three, four or five units by rank. Check the Charged counter and try Storm Debt before it expires.

## Run the fixtures

Build SplatfallEditor Win64 Development. Launch UnrealEditor.exe with the absolute Splatfall.uproject path and the common arguments below. Append one row from the table per run.

```text
/Engine/Maps/Entry -game -windowed -ResX=1280 -ResY=720 -RenderOffscreen -Unattended -NoSound -NoAnalytics -NoSend -NoRayTracing -UseFixedTimeStep -FPS=30 -ExitAfterPreview
```

| Extra arguments | Expected result |
| --- | --- |
| `-StormCombatTest -FXCapture` | Empty first tile, three frozen cells, four-tile relay and three Charged units |
| `-StormCombatTest -StormWater -FXCapture` | Two water cells and a bridge, no unit hit, crossing closes on expiry |
| `-StormCombatTest -FXNoParticles -NullRHI` | Same relay and status checks without spell particles |
| `-FXLab -FXSuite -NullRHI -NoShaderCompile` | All available ranks finish with zero hit callback failures |

Inspect the StormCombat and FXLab log lines. Screenshots go to Saved/Screenshots/WindowsEditor. The Lab uses stand-ins. Only the combat fixtures exercise the real terrain and status rules.

## Artist notes

The two systems in /Game/Splatfall/VFX/Storm share M_VFX_StormSprite1. Gain defaults to 1 and Softness to 0.35. Each pooled burst binds User.TileSize in centimetres and User.Density as 1 or 0.5. Shards and Forks use 12 and 10 sprites respectively at full density. SFSpellFX controls the spear, facets and forked arc. A missing or culled burst cannot block the hit callbacks.
