# Fire and Ice native Niagara, controlled authoring proposal

Splatfall's Fireball and Frost already load four native Niagara systems each from /Game/VFX/Spells via SFSpellFX.cpp::PrepareCastEffects. This proposal does not duplicate or overwrite the existing systems. The existing .agents/skills/splatfall-fx-lab/SKILL.md and .claude/skills/tactics-spell-vfx/SKILL.md remain authoritative.

Fireball packages: NS_Spell_Fire_HybridWindup, NS_FireSpell_Hybrid, NS_Spell_Fire_HybridImpact, NS_Spell_Fire_HybridAftermath.

Frost packages: NS_Spell_Ice_BurstWindup, NS_IceSpell_Burst, NS_Spell_Ice_BurstImpact, NS_Spell_Ice_BurstAftermath.

Design: fire uses concise angular embers, rim-lit 3x3 impact and muted ash. Frost uses blue-white crystalline travel, shard impact and minimal persistent tile glaze. Avoid old large amorphous splats, obscure telegraphs, or particle-driven damage. Exposed float user params: TileSize=Size, Density=0.5 or 1 depending quality, Radius=Aoe+0.5, Power=1/1.25/1.6 by rank. Maximum four concurrently pooled authored systems in current source.

Dry run: inspect exactly eight paths, inspect emitters/material graph, stop PIE, back up exact affected assets, and get separate explicit approval before modifying Unreal .uasset packages. Run Tools/Start-FXLab.ps1 -Suite -Headless followed by -Suite -Capture and rank 3 Fire/Frost at two boards, four camera angles and zoom extrema. Compare screenshots and record hardware, GPU Insights traces and measured FPS. Check real combat Land callback counts, status expiry and silhouette readability. Roll back only the changed packages if needed.

This PR adds only a machine-readable authoring recipe and testable static validator, not assets. Unreal 5.9 isn't connected here; no screenshots, builds or GPU results claimed.

Source methodology: https://github.com/gamedev-skills/awesome-gamedev-agent-skills/tree/main/skills/unreal/unreal-niagara (Apache-2.0). No upstream scripts installed.
