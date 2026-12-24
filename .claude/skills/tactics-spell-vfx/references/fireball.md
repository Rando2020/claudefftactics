# Fireball | FX Lab prototype

The approved dry run below is retained as the design record. The four packages now exist.
For future modifications present a new dry run. Do not recreate them on a normal launch.

## Running the implementation

Use the development editor build with `-game -FXLab -FXSquareFire -FXSkill=fireball -FXFormation=2`.
Space replays. N advances one simulated unit turn. F changes formation, G cycles surfaces,
Q and E rotate, and the mouse wheel zooms. With -FXRecord the lab advances the two turns
automatically. Add -FXSquareViews -ExitAfterPreview for eight casts at the zoom limits,
or -FXNoParticles to test hit delivery independently of rendering.

Visual tuning increased the coal sprite diameter from 0.08 to 0.34 tiles during charge
and uses per-emitter particle colors for the impact gain instead of a transient material.
The tile master adds pulsing ember cracks. The lab hides background field visuals during
this test and restores the board on exit. Eligibility follows the current surface.
Existing combat behavior is unchanged.

## Original dry run

Target the Downloads checkout, Splatfall 5.9, development FX Lab only. Opt in with -FXLab -FXSkill=fireball -FXSquareFire. Leave campaign balance, other fire spells, unit Burn and the existing NS_SF_* packages unchanged. No map edits, new plugins, external textures or Python scripts in Unreal.

## Create exactly four packages

Under /Game/Splatfall/VFX/Fireball/ create the following assets. Abort on name collisions. Use inline CPU emitters, no separate emitter assets or saved material instances.

| Asset | Role |
|---|---|
| NS_Spell_Fire_FireballWindup | Hand charge and moving coal |
| NS_Spell_Fire_Fireball | One low radial burst per landing |
| M_VFX_FireballSprite1 | Unlit additive, depth-tested particle master |
| M_VFX_FireballTile1 | Unlit translucent, depth-tested tile master on inset horizontal quads |

## Bindings and timing

Both systems expose User.TileSize (float, 100 cm, from board TileSize) and User.Density (float, 1 high or 0.5 low, multiply burst counts and round down). Windup uses component position at the hand, then follows the flight path. Impact uses the target surface as origin. No additional user variables. All color constants below are sRGB converted to linear.

| Stage | Implementation |
|---|---|
| Aim, at least 0.35 s | Draw a cream keyline inside a charcoal border on every affected tile. Add a small ember notch only where preview predicts fire. Maintain through flight. |
| Windup, 0.45 s then 0.30 s flight | Gather spawns 12 local motes at radius 0.32 tiles easing inward over 0.45 s. Coal spawns one local sprite growing from 0.04 to 0.18 tiles over windup. Move component from hand to center on a shallow arc, apex offset 0.45 tiles. End at landing. |
| Impact, 0.30 s peak | Invoke Lab Land once even if culled. Flash spawns one soft disc of diameter 0.65 tiles for 0.12 s. Petals emits 16 flattened streaks radially to 0.46 tiles over 0.30 s. Cinders emits 12 flecks rising <= 0.35 tiles, alpha <= 0.22, gravity return by 0.45 s. Fade to muted brown by 0.30 s. Pulse the nine tile borders together, clipped to the board. |
| Residue | After peak replace the outline with broken ember seams and a two-notch countdown. Remove one notch after the next simulated unit turn, then clear after the second. Use explicit Lab turn advances, independent of frame rate. |

Sprite master parameters are Tint (Vector RGB #CB9468), Gain (Scalar 0.7), Opacity (Scalar 0.55), Softness (Scalar 0.35 of radius). Multiply radial smoothstep falloff by particle alpha and Opacity. Multiply particle RGB by Tint and Gain. Use a transient impact instance with Tint #FF6524 and Gain 5 during peak only, then restore defaults. No dynamic lights.

Tile master parameters are Edge (Vector RGB #FFE6AA), Ink (#281C20), Ember (#B76638), Width (Scalar 0.055 UV), Alpha (Scalar 0.65), Preview (Scalar 1), WillBurn (Scalar 0), Turns (Scalar 0), Peak (Scalar 0). Ink and Ember are Vector RGB. Use max(abs(U-0.5),abs(V-0.5)) for the dual border. Mask short gaps and countdown ticks with UV steps. Drive Preview and WillBurn from targeting, Turns from fieldTurns, Peak from a 1 to 0 ramp over 0.30 s after landing. Multiply Ember by up to 3 during Peak. Clamp final opacity to Alpha, reduce residue to 0.28. Pack per-cell scalars into per-instance custom data with these defaults.

## Lab integration and verification

- Proposed edits under Source/Splatfall/ are SFSplatComponent.cpp for versioned master generation via SFMaterials::EnsureAssets, SFFXLab.inl and SFBattleManager.h for isolated lab state and turn control, SFSpellFX.h and SFSpellFX.cpp for the opt-in timeline and pooled presentation. Checkpoint local edits first. Closed-editor build for headers. After approval discover MCP schemas, verify project and stop PIE before authoring. If tool support is incomplete stop and report the gap.
- Use [the standalone C++ example](../scripts/fireball_check.cpp). Cache Square once per target, clip to InBounds, deduplicate by Battle::Key. Run ApplyFire on a scratch copy for prediction and on the lab copy at landing. Re-read fields after each AgeFields call. Refresh to two on recast. Ice melts, holy resists, ordinary water and blocked cells stay unlit. No combat damage in Lab. Add a Lab-only Next Turn control. Cleanup on cancel, reset or exit.
- Position quads 1 cm above each tile at 0.98 tile width. One pooled quad per visible key across casts. Merge preview and residue in one shader. Cache four auto-release components per system at most, cap total active at four per view, fixed local bounds +/- one tile on each axis. Worst case 29 particles per burst, 116 per view. Drop cinders then decorative systems on overload. Keep tile state and hit callbacks.
- Verify 9/6/4 cells at center/edge/corner, terrain exceptions, interrupted cast, repeated casts, turn counts 2/1/0, and zero particles. Compare all camera rotations and zoom extremes, HUD visibility, overlap heatmaps and Lab hit counts. Save and reopen approved packages. Restore only newly created packages and edited hunks from checkpoint on failure, preserving all unrelated work.
