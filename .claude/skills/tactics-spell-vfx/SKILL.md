---
name: tactics-spell-vfx
description: Plan, author or review Unreal Engine 5.9 Niagara spells, tile telegraphs, impact materials and lingering battlefield effects for Splatfall's elevated tactics camera. Use for FX Lab prototypes and combat integration.
---

# Tactics spell VFX

## Establish the contract offline

Read AGENTS.md, the active checkout's Splatfall.uproject, SFSpellFX, SFFXLab.inl and the relevant Core rules. Inspect Git status and existing packages. Distinguish FX Lab stand-ins from real combat. Preserve local changes and the painted splat style. Keep Unreal types out of Core.

Identify the authoritative footprint, terrain reactions, hit callback, time unit and expiry event. Reuse the same cell set for preview and resolution. For production use Battle::AoeTiles and FieldFootprint as appropriate. Project grid x,z onto world X,Y at each tile's surface height. Never infer damage or status from a particle collision or a visual timer.

## Approval gate

Before modifying assets, starting an editor that may generate assets, or making **any** Unreal Python or MCP call (including discovery), output a dry run and wait for explicit confirmation. Include the checkout, mode, exact package paths, create versus edit, emitters, materials, every exposed parameter with type, default, units and binding, timing, caps, source changes, validation and rollback. Use NS_Spell_<Element>_<Name> and M_VFX_<Name>. Version changed graphs per SFMaterials::EnsureAssets. Re-plan on collisions or expanded scope. For a worked example read [Fireball](references/fireball.md).

## Four visual stages

1. **Ground telegraph / tile decal.** Show the exact footprint before commitment. Clip at edges, use light and dark borders on contrasting terrain, and distinguish damage from eligible residue with shape. Clear on cancel or retarget.
2. **Caster windup.** Gather muted motes toward the casting hand. Keep the target outline readable through travel. Cancel cleanly before impact.
3. **Impact / AoE burst.** Anchor the hit to the gameplay event once. Spread laterally. Reserve saturated emissive output for a 0.2-0.4 second peak. Depth-test plumes, limit them to 0.15 seconds or alpha <= 0.25, and shorten or remove them if they obscure neighbors, HP bars or cover indicators.
4. **Lingering tile or unit status.** Switch to a muted footprint or unit marker driven by actual remaining turns. Reconcile after paint, refresh, dispel, replacement, death, load and expiry. Release visuals on reset or exit.

## Enforce project budgets

- Pool Niagara system components with their emitters. Set parameters before activation, reset overrides on reuse, auto-release finite effects and explicitly release persistent components. Cap active instances separately from the free pool.
- Default per view limits are four transient systems, three emitters and 64 live particles per system, 256 particles total. Use fixed bounds enclosing the actual effect and scalability culling outside view. Halve counts on low quality. Drop decorative sparks first. Preserve gameplay markers and hit delivery at zero particles.
- One composited ground overlay per visible cell, including overlapping casts. Key by board and cell, merge status and preview in one pass, clamp footprint to tile bounds, cap alpha at 0.65. No second translucent ground layer during transitions. Inspect overlap in Shader Complexity and Quad Overdraw.

## After approval only

1. Verify the intended project, engine, ModelContextProtocol and AllToolsets. Use the configured unreal-mcp connection. Inspect tools/list and use list_toolsets. On the verified 5.9 build use describe_toolsets with toolset_names and include_schemas=true, or describe_tools for individual signatures. Use describe_toolset only on servers that advertise it. Check project skills via AgentSkillToolset if available. Dispatch call_tool with toolset_name, tool_name and schema-matched arguments. Verify connectivity with a read-only project query. Never guess a tool or silently switch to Python.
2. Stop PIE before asset work. Wait for shader and C++ compilation. Checkpoint affected packages before bulk changes, avoiding unrelated dirty assets. Serialize dependent writes. Inspect each result and read back changed properties. Stop on ambiguity or failure. Save only approved packages. Use discovered Live Coding for compatible implementation changes and a closed-editor full build for headers.
3. Test the actual elevated camera at both zoom limits and all rotations over light, dark, stepped and crowded terrain. Check cancel, border, overlap, culling, reuse and expiry. Record hit counts, peak particles, overdraw and screenshots. Report headless and rendered results separately. On failure restore only this run's changes from the checkpoint.
