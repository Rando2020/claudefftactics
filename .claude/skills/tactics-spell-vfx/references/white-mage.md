# White Mage spell effects

## Combat rules

| Family | Cue | Interaction |
| --- | --- | --- |
| Renewal | Mint petals rise from recipients | Quenches fire under allies it heals. Does not remove Burn from the unit. |
| Sun Thread | Two strands weave from hand to ally | Grants a 4 HP barrier. Consumes Burn, ground fire, or both for an 8 HP barrier. Preserves any stronger existing ward. |
| Sunlance | Gold rays descend and spread horizontally | Converts fire beneath a successful hit into friendly holy ground for 12 full unit turns. Empty tiles and misses do not trigger the conversion. |
| Sanctuary | Blue facets surround the protected area | Protects units and consecrates eligible ground. Refreshing permanent holy terrain preserves its duration. |

The four families share timing across the White Mage tree. Variants retain their own targeting and terrain rules. Battle::ReactsToFire is used by both the preview and the action resolver. A unit on friendly holy ground loses Burn before its damage tick and recovers HP at turn start.

## Reproduce

Run the development editor executable with the project path, /Engine/Maps/Entry and the following game switches.

    -game -WhiteCombatTest -FXCapture -RenderOffscreen -windowed -ResX=1280 -ResY=720 -UseFixedTimeStep -FPS=30 -Unattended -NoSound -NoAnalytics -NoSend

Check Saved/Screenshots/WindowsEditor/White_* and the WhiteCombat log lines. The fixture pins Lys as caster and stages all four casts. It checks quenching, Regen, the 8 HP ward, Sunlance damage, holy ground, Protect and expiry. Repeat with -FXNoParticles -NullRHI instead of -FXCapture. Use -StormCombatTest -FXCapture to check the Charged and Slow labels with simultaneous damage numbers.

In FX Lab, select fire with G. Compare Renewal, Sun Thread and Sunlance. The Lab uses simulated surfaces, while the combat test runs the normal targeting and action resolver.

## Rendering

The four NS_Spell_Holy systems live in /Game/Splatfall/VFX/White. They share /Game/Splatfall/VFX/Storm/M_VFX_StormSprite1 and a four-component active budget with Frost Lance and Chain Lightning. Each system uses a single finite CPU burst and receives User.TileSize in centimetres and User.Density at 1 or 0.5. The HUD reserves the complete bounce of each damage or healing label, including secondary text, against bars, status text and previously placed labels.
