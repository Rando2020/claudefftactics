# Spell VFX standard: three beats

## Live implementation

The approved Fireball and Frost packages live in `Content/VFX`. Combat and the default Hybrid lab preview load the windup, body, impact and aftermath through `FSFSpellFX::PrepareCastEffects`. Their existing timelines drive travel, painted accents, damage, terrain and rank-specific audio. The copies under `Saved` preserve earlier reviews. The later design notes about pending approval describe the original review process. Judgment and Chain Lightning use their existing live timelines; the further variants proposed below are design work.

# Part 1. The standard

Every spell is a short story in three beats. A generated spell is not finished until all three exist.

| Beat | Job | Default length | Must have | May add |
|---|---|---|---|---|
| 1. Wind-up | Say what is coming and where | 0.45 s before contact | One gather motion, one mark on the tile | Rising motes |
| 2. Impact | Sell the hit | 0.07 s flash, 0.30 s shockwave, 0.25 s light | Flash shape, shockwave, light | Body (shell, shards, pillar) up to 0.9 s |
| 3. Aftermath | Prove it happened | 0.6 to 1.2 s after the body | Solid debris that falls or shatters | Sparse smoke or mist, a fading mark |

The tile telegraph before the cast, and any mark that lasts for turns, are driven by game state. They are not part of these
beats: an effect must never decide who was hit or how long a field lasts.

## One package set per spell

| Package | Beat | Origin |
|---|---|---|
| `NS_Spell_<Element>_<Name>Windup` | 1 | Tile surface |
| `NS_Spell_<Element>_<Name>Impact` | 2 | Tile surface |
| `NS_Spell_<Element>_<Name>` | 2, body | Tile surface |
| `NS_Spell_<Element>_<Name>Aftermath` | 3 | Tile surface |

To make a new spell, duplicate a set, swap the material instances, then change the motion so that it says something about the
element. A recolour alone does not count as a new spell.

## Timing contract

`T` is contact, the moment the game calls `Land`. The effects never call it.

| Time | Event | Who runs it |
|---|---|---|
| T - 0.45 s | Spawn Windup | `SFSpellFX` |
| T | Spawn Impact and body, `HitStop(.05f)`, `Shake(.14f)` | `SFSpellFX` (both functions already exist) |
| T + aftermath delay (per spell) | Spawn Aftermath | `SFSpellFX` |

Hit stop works by slowing world time, so Niagara slows with it. Effects need no pause logic of their own.

## Frame timing

Frames are at 60 per second, counted from contact. Author in seconds so it plays the same at any frame rate.

| Layer | Starts | Peaks | Ends |
|---|---|---|---|
| Wind-up | -27 | | 0 |
| Flash | 0 | 1 | 4 |
| Light on tile and characters | 0 | 2 | 15 |
| Body (shell, shards) | 0 | 6 to 8 | holds, then breaks at 36 to 40 |
| Shockwave | 2 | 10 to 12 | 24 |
| Debris | 1 to 3, spread | | 40 to 66 |
| Smoke, mist, motes | 6 or later | | 50 to 100 |

- **Never start everything together.** The flash owns the first two frames, then the shockwave starts. Ends are staggered too.
- **Fast, hold, slow.** Most of the growth happens in the first few frames, the big shape holds, then it breaks up slowly.
- **Nothing moves linearly.** Bursts and rings ease out hard. Fades ease in at the end.
- **Stronger means bigger, not longer.** Rank changes size, throw and brightness through `User.Power`. It never changes lifetimes.
- **Hand over on the same frame.** When a body becomes debris, the body disappears on the frame the debris appears.
- **Only the flash pops in.** Everything else grows in over 1 to 3 frames and leaves by eroding, thinning or shrinking. The flame
  shell is the exception: Ziah asked for it to snap off.

## User parameters

All systems expose the same names, so one code path can play any spell.

| Parameter | Type | Default | Unit | Bound to |
|---|---|---|---|---|
| `User.TileSize` | float | 100 | cm | Board `TileSize`; scales positions and sizes |
| `User.Density` | float | 1 | multiplier, 0 to 1 | Burst counts, rounded down. Low quality uses 0.5 |
| `User.Power` | float | 1 | multiplier | Spell rank: 1, 1.25, 1.6. Scales flash, debris throw and light, never time |
| `User.Radius` | float | 0.5 | tiles | Real gameplay radius. The shockwave stops at this plus 0.25 tile, so it never claims tiles that were not hit |
| `User.LightColor` | linear colour | per spell | | Light emitter colour (Impact only) |
| `User.LightIntensity` | float | 1 | multiplier | Light emitter brightness (Impact only) |

Set them before activation and reset them when a pooled component is reused.

## Look

- Hard cut-outs. Masked, unlit materials. No soft alpha.
- Shapes read as drawn: flash, glint, ring and puff come from one shared drawn-shape atlas.
- Silhouettes and motion stay smooth. `StepRate` can step the surface noise like hand-drawn frames, but it is off (0) by default,
  because a stepped outline beside smoothly moving 3D characters can look like stutter. Try 12 as a side-by-side before using it.
- Rings are broken, with 30 to 50% missing, and start thick and thin out. A closed thin ring looks like a targeting marker.
- Debris leaves in 2 or 3 uneven clumps with a few big, some medium and many small pieces. Never an even circle.
- No mirror symmetry or even spacing. Repetition is the clearest sign of generated work.
- Mid and edge colours stay below the 2.5 bloom threshold. Only cores and flashes go above it.
- Three colours per element: core, mid, edge.
- Vary silhouettes between spells. Fire curls and rises, ice is straight and breaks, and so on.

## Budget (from the project skill)

At most 4 transient systems per cast, 3 emitters and 64 live particles per system, 256 particles per view. One light per cast, no
shadow. Fixed bounds. CPU simulation at these counts. Drop aftermath decoration first. Smoke and mist stay below 0.5 tile high
so neighbouring tiles, health bars and cover stay readable.

## Builder and critic

The agent that builds a spell does not grade it.

1. **Brief.** Before building, write the force and material, the main shape, and two shipped effects to measure against.
2. **Block out.** Main shape and timing in flat colour from the game camera, before detail.
3. **Capture.** Frames -2, 0, 2, 4, 8, 15 and 30 from contact, then 50%, 75% and 95% of the total length, from the game camera and a
   close one, plus every frame from -3 to 30 as a motion sheet.
4. **Critic.** A separate agent gets only the captured frames, the brief and the table below. It does not see the graphs, the
   settings or the builder's reasoning. It scores each row 1 to 5, names the frame that shows the problem, and names the single biggest gap.
5. **Fix** the biggest gap first, then capture and score again. Stop when every row is 4 or more, or after three rounds. After three,
   show Ziah the best version with the scores that are still low.

| Row | Question |
|---|---|
| Footprint | Does it cover the tiles that were hit, and only those? |
| Read | With the peak frame blurred, is the shape still clear at game distance? |
| Timing | Is there a clear hit, a hold and a staggered end? |
| Shape | Is it uneven, designed and free of straight cuts and repeats? |
| Colour | Are the three colours distinct, with no washed-out white after the flash? |
| Element | Without its colour, would you still know it was fire or ice? |
| World | Do the tile and characters react to it, and are neighbours still readable? |
| Motion | Is it free of flicker, popping and stutter? (motion sheet) |

The critic can ask for changes inside the approved plan only. Ziah makes the final call.

**Where frames come from.** FX Lab (`Tools/Start-FXLab.ps1 -Record`) records any ability that `SFSpellFX` already plays. New
packages are not connected to it, so until they are, capture them in the editor with a scene capture camera at the game's angle.

## Definition of done

1. Every system compiles with no errors or warnings, and counts are read back and compared with the budget.
2. Rendered from the game camera at both zoom limits and four rotations, over a light, a dark and a stepped tile.
3. A frame strip is saved for each beat.
4. Bloom checked at threshold 2.5: tile and characters do not glow.
5. The critic scores every row 4 or more, or Ziah accepts the remaining scores.
6. Plays correctly with zero particles, after a cancel, and when the pooled component is reused.

## What Unreal 5.9 adds, checked on this PC (5.9.0)

| Feature | State | Use |
|---|---|---|
| Sprite, mesh, ribbon, light and decal renderers | Available | Yes, the core of this standard |
| CPU collision, events, attribute reader | Installed | Collision for debris. Attribute reader if an effect must follow another emitter's particles |
| MegaLights flag on Niagara lights | Available in the light renderer. Not configured in this project | Not now. One unshadowed light is enough |
| Lightweight emitters, Niagara Data Channels | In the engine, but the editor's Niagara AI tools state they do not support them | No |
| Gaussian Splat plugin with a Niagara Splat Renderer | Installed, experimental, off in this project | Worth a separate test. Each particle draws as a real 3D Gaussian, which is the game's hook. It takes a flat colour and no material, so it complements the hard cut-outs and cannot replace them |
| Niagara Fluids, Niagara Nanite | Installed (beta, experimental) | No. Heavy or experimental, and wrong for a 100 cm tile |

Timing, shape and review rules are adapted from [rng-vfx](https://github.com/MRRengi/rng-vfx) (MIT, read only, not installed). The
frame numbers are fitted to Splatfall and are starting points.

# Part 2. Dry run: fire and ice

Target: `Splatfall 5.9` checkout, `Content/VFX/` only. No source, config, map or plugin changes. Stop on any name collision.

## Create

| Package | Contents |
|---|---|
| `/Game/VFX/Textures/T_VFX_ShapeAtlas1` | 1024 x 1024, 2 x 2 cells, linear grayscale: starburst flash, four-point glint, brush ring, smoke puff |
| `/Game/VFX/Meshes/SM_VFX_Chunk` | About 12 triangles, 10 cm, for embers and ice chips |
| `/Game/VFX/Materials/M_VFX_StylizedShape1` | Unlit, masked, two-sided. Used with sprites and meshes |
| `/Game/VFX/Materials/MI_Fire_Flash`, `MI_Fire_Ring`, `MI_Fire_Smoke`, `MI_Fire_Scorch` | Instances |
| `/Game/VFX/Materials/MI_Ice_Glint`, `MI_Ice_Ring`, `MI_Ice_Mist` | Instances |
| `/Game/VFX/Spells/NS_Spell_Fire_HybridWindup`, `NS_Spell_Fire_HybridImpact`, `NS_Spell_Fire_HybridAftermath` | Systems |
| `/Game/VFX/Spells/NS_Spell_Ice_BurstWindup`, `NS_Spell_Ice_BurstImpact`, `NS_Spell_Ice_BurstAftermath` | Systems |

`M_VFX_StylizedShape1` parameters:

| Parameter | Type | Default | Meaning |
|---|---|---|---|
| `ShapeAtlas` | texture | `T_VFX_ShapeAtlas1` | Drawn shapes |
| `ShapeCell` | scalar | 0 | Atlas cell, 0 to 3 |
| `Reveal` | scalar | 1 | 0 to 1 sweep around the ring, multiplied by particle alpha |
| `AlphaCutoff` | scalar | 0.5 | Hard edge position, 0 to 1 |
| `StepRate` | scalar | 0 | Noise steps per second, 0 is smooth |
| `RingGap` | scalar | 0.4 | Share of the ring that is missing, 0 to 1 |
| `CoreColor`, `MidColor`, `EdgeColor` | vector | fire values | Linear colour |
| `EmissiveStrength` | scalar | 4.0 | Multiplier (3.5 for ice, 1.0 for smoke, mist and scorch) |

## Edit

| Package | Change |
|---|---|
| `M_StylizedSpell_Master` | Add scalar `StepRate`, default 0, which leaves the look as it is |
| `MI_Fire_Stylized`, `MI_Ice_Stylized` | No change. A `StepRate` 12 version is rendered beside the smooth one for Ziah to compare |
| `NS_FireSpell_Hybrid` | Ribbons from 72 to 60 particles, which brings the system from 73 to 61 (limit 64). Shell and ribbon life from 0.9 s to 0.6 s so the plume clears the tile sooner. Add user parameters |
| `NS_IceSpell_Burst` | Shards vanish at the shatter point, 0.67 s, and no longer shrink. Add emitter `Fragments` to this system, spawning at 0.67 s, so shards and pieces swap on the same frame. Ground frost starts at full size because the wind-up now grows it. Add user parameters |

These two keep the names Ziah gave them and act as the body of each set.

## Emitters

| System | Emitter | Count | Life | Motion |
|---|---|---|---|---|
| Fire Windup | EmberPull (chunk mesh) | 24 | 0.45 s | From 0.7 tile radius, curling in to the centre |
| | TileRing (ground quad) | 1 | 0.45 s | Ring draws itself around, 0.9 tile wide |
| Fire Impact | Flash (sprite) | 2 | 0.07 s | Starburst, 1.2 tiles, turned 45 degrees between the two |
| | Shockwave (ground quad) | 1 | 0.37 s | Starts 2 frames after the flash. Broken ring, 0.2 to 1.5 tiles across, thins as it grows |
| | Light | 1 | 0.25 s | Radius 3 tiles, orange, fast in and out |
| Fire Aftermath (T + 0.05 s) | Embers (chunk mesh) | 20 | 0.7 to 1.1 s | Three uneven clumps, 3 big, 7 medium, 10 small, born over 3 frames. Gravity, one bounce on the tile plane |
| | Smoke (sprite) | 6 | 0.8 s | Starts 0.1 s later. Up to 0.45 tile, cut away by erosion |
| | Scorch (ground quad) | 1 | 1.2 s | Glowing cracks cool to black, then erode |
| Ice Windup | FrostCreep (ground quad) | 1 | 0.45 s | Cracks grow from the centre |
| | FrostMotes (sprite) | 16 | 0.45 s | Sink toward the tile |
| Ice Impact | Glint (sprite) | 10 | 0.12 s | One per shard tip, using the same placement formula, as the shards peak |
| | Shockwave (ground quad) | 1 | 0.37 s | Starts 2 frames after contact. Broken ring, 0.2 to 1.5 tiles across |
| | Light | 1 | 0.25 s | Radius 3 tiles, cyan |
| Ice body (existing system) | Fragments (chunk mesh) | 30 | 0.5 to 0.8 s | At 0.67 s, three per shard from its position. Mixed sizes, gravity and spin |
| Ice Aftermath (T + 0.70 s) | Mist (sprite) | 6 | 0.9 s | Hugs the ground, below 0.3 tile |
| | Snow (sprite) | 8 | 1.0 s | Slow drift down |

Peak if every system overlapped: fire 25 + 4 + 61 + 27 = 117, ice 17 + 12 + 41 + 14 = 84. Limit 256.

## Not included

- Game code. Playing the sets, `HitStop`, `Shake`, the target's white flash, burn edge or frost coating, and matching the fire splat
  to the shell belong in `SFSpellFX` or the unit code, which other assistants own. Part 1 is the contract to hand them.
- Marks that last for turns.
- The Gaussian Splat plugin.

## Procedure, checks and rollback

1. Check that no other assistant is using the project's editor. The character model work may need it too, so take turns.
2. Copy `Content/VFX/` to `Saved/VFXCheckpoint/`. Start the editor on this project, confirm the project and engine over MCP, confirm no Play session.
3. Read tool schemas, then create textures, meshes, materials and systems in that order, reading each one back.
4. Run the builder and critic loop once for fire and once for ice, then the definition of done. This uses one extra agent as the critic.
   Save only the packages listed here.
5. On failure, delete only the packages created here and restore the edited ones from the checkpoint. Nothing is committed.

# Part 3. What was built

Built and saved in the separate copy with no compile errors. Not yet played by game code, in a battle, beside real characters or with the splats.

## Critic scores after three rounds (4 = good, 5 = could ship)

| Row | Fire | Ice |
|---|---|---|
| Footprint | 4 | 4 |
| Read | 4 | 4 |
| Timing | 4 | 4 |
| Shape | 3 | 4 |
| Colour | 4 | 4 |
| Element | 4 | 5 |
| World | 4 | 4 |
| Motion | 3 | 4 |

Fire's low rows: from +20 to +30 the flame body still has a smooth egg outline from the game camera, and its lower sides need notches.
The critic marked fire's motion down for a jump between +30 and +31, but those frames came from two separate captures. One continuous
capture from +24 to +37 shows no jump. The critic has not scored it again.
Ice polish: the mist is still a little flat, and the tile between the cracks could use a pale frost patch.

## Beyond the approved list (needs Ziah's OK)

| Package | Difference | Why |
|---|---|---|
| `MI_Fire_Ribbon`, `MI_Fire_Ember` | Two new instances | Ribbons and embers could not share the flame body's settings |
| `MI_Fire_Stylized`, `MI_Ice_Stylized`, `MI_Ice_GroundFrost` | Values changed. The plan said no change to the first two | Speckled flame, washed-out ice |
| `M_StylizedSpell_Master` | Seven more optional controls, all neutral by default | See below |

| New control | Default | Use |
|---|---|---|
| `NoiseStretchV` | 1 | Below 1 draws the noise into tall tongues |
| `TongueCut` | 0 | Cuts five tongues into the top of a flame |
| `BaseFlare` | 0 | Spreads a flame's base, in cm. Not scaled by `User.TileSize` |
| `HeightHeat` | 0 | Hot base, dark tips |
| `WidthProfile` | 0 | Pale centre line and dark edges on ribbons |
| `FacetShade` | 0 | One flat tone per crystal face |
| `GlintSweep` | 0 | A glint that climbs while particle alpha goes from 0.80 to 0.87 |

## Smaller differences

- Wind-ups last 0.47 s, so no frame is empty before contact.
- Lights last 0.58 s (fire) and 0.70 s (ice), so the tile stays lit during the hold.
- Ice contact has a star flash. It is an eleventh particle in `Glint`, which now lasts 0.2 s.
- Shards have one dominant crystal, are up by +2, and crack for three frames before they shatter at 0.68 s.
- `ShapeCell` -1 uses the whole texture (scorch). The shape material reads reveal, gap and seed from the Dynamic Material Parameter.

## Checked

- Peak live particles per system: fire 25, 3, 61, 27 and ice 17, 13, 31, 14 (wind-up, impact, body, aftermath). The limit is 64.
- `User.Density` 0 and 0.5, `User.TileSize` 60 and `User.Power` 1.6 all work. Everything is gone by 2.7 s.
- Not checked: four camera rotations, light, dark and stepped tiles, cancelling, pooled reuse, and speed on a low-end PC.

# Part 4. Follow-up pass: drawn pieces (proposal, not approved)

Nothing here has been imported or built. It is separate from installing the finished spells, and that does not need to wait for this.

Source: `brackeys_vfx_bundle.zip`, in the folder above this project. Its licence file says every asset is CC0 and credits Picster, Kenney,
Thomas Iche and CodeManu. The picks came from the research thread. The verdicts below come from looking at each image, not from testing in the engine.

## Would they fix the fire's egg shape?

Mostly no. The egg is the outline of the flame mesh, and a new flash, ring or mask does not touch it. One piece could help: `wavy_blue` is a
looping sheet of rising strands that would read as flame tongues in fire colours.

Proposed fix, in this order:

1. Cut uneven notches into the lower sides of the flame with the shared material, and bring in the open, ragged top from about +20. No new art.
2. If it still scores below 4, add 3 or 4 tongue sprites around the base, using one strand from `wavy_blue` in fire colours, in uneven
   sizes and spacing. The sheet is a mirrored pair, so use only half of it. The fire body has 61 of 64 particles, which leaves room for 3.
   A fourth needs one fewer ribbon point per ribbon.

## Verdict on each pick

| Piece | Verdict | Why |
|---|---|---|
| `wavy_blue` | Try first, for fire | Best chance of breaking the egg outline. For ice it curls like flame, which goes against "ice is straight and breaks" |
| `impact_white` | Try | Uneven drawn strike lines. Could add a second layer to the flash on frames 0 to 4 |
| `charge` | Try, for ice wind-up | Gathers inward and then bursts. Could replace the faint frost motes |
| `electric_ring` | Maybe | Good uneven thickness, but it reads as lightning. Better kept for a lightning spell |
| `fire_ring` | Later, tile telegraph only | A closed ring reads as a targeting marker, so it is right there and wrong for a shockwave. The telegraph belongs to game code |
| `big_hit` | Skip for now | Fine even spokes. The current starburst is bolder at game distance |
| `explosion` | Skip as the fire body | It is a round burst that would replace the flame and ribbons Ziah asked for. Could suit a separate bomb spell |
| `smoke_04`, `star_09`, `flare_01`, `scorch_01`, `slash_01` | Skip for now | Soft greyscale. A hard cut-out keeps only the outline, and the current shapes already have clean ones. `slash_01` could suit a sword skill |

Also skip the photoreal sheets and `star_explosion`, as the research thread advised.

## If Ziah approves it

- Import only the pieces being tried, at 1024 or smaller, into `/Game/VFX/Textures/`. Turn colour sheets into greyscale so the three element colours still apply.
- Play sheets through a new flipbook option on `M_VFX_StylizedShape1`, off by default. Skip the empty cells: `impact_white`, `big_hit` and
  `charge` have many.
- Test one piece at a time against the current version, with the same critic table. Keep it only if a row goes up and none goes down.
- An exact package and parameter list comes first, for Ziah's OK, as the project rules require.

# Part 5. Element map: which free pieces suit which element (reference, nothing imported)

Written by the research thread. Same source and licence as Part 4: `brackeys_vfx_bundle.zip`, CC0, in the folder above this project.
This is a shortlist to start from when a new spell is generated, not an approval to import anything. Part 4's verdicts win for fire and ice,
so `wavy_blue` is reserved for fire and `electric_ring` stays with lightning.

Splatfall's abilities use eight elements. `SFCore.cpp` was read for the list.

| Element | Spells | Pieces to start from | State |
|---|---|---|---|
| Lightning, storm | Chain Lightning, Thundercrown, Sky Pierce, Static Arc, Storm Beacon, Conduction, Tempest | `spark_06` tall bolt, `spark_05` forked bolt, `spark_01` and `spark_03` branching arcs, `trace_05` clean beam, `trace_03` crackle, `electric_ring` sheet as the ground ring, `circle_02` ring, `scorch_03` strike burst | Best covered element in the pack |
| Holy, light | Daybreak, Judgment, Sunlance, Final Revelation, Seraph's Embrace, Radiance, Hallowed Ground, Sanctuary, Renewal, Mend | `magic_01` and `magic_02` drawn rune circles, `magic_03` cross glint, `star_06` and `star_07` sparkles, `light_02` halo, `circle_01` ground halo, `symbol_01` heart for heals | Good, except the pillar below |
| Earth, rubble | Rockfall, Earthsplitter, Earthbreaker, Ground Slam, Land's Wrath | `dirt_01` and `dirt_03` debris clusters, `scratch_01` cracks, `smoke_09` and `smoke_10` dust, `circle_04` shock ring | Covered. Debris clusters are hard-edged already |
| Physical | Crescent Cleave, Shield Bash, Lionheart, Rune Edge, Shockwave, Sovereign's Wrath | `slash_01` to `slash_04` crescents, `muzzle_01` to `muzzle_05` burst flares, `effect_01` to `effect_03` speed rays | Covered |
| Void, dark | Void Bolt, Hex Chains | `twirl_03` and `twirl_04` vortices, `smoke_05` dark cloud, `magic_02` binding circle, `spark_02` tendrils, `vortex` sheet | Partly. No chain shape for Hex Chains |
| Fire | Fireball, Fire Wall, Detonate, Cinder Mark, Sunfall, Thermal Shock, Flare Ring, Firebomb | See Part 4. `wavy_blue` first, then `impact_white` | Being tried |
| Ice | Frost Lance, Flash Freeze, Glacial Prison, Ice Wall, Winterhold, Whiteout, Rime Bind | See Part 4. `charge` for the wind-up | Being tried |
| Wind, water | Gale, Tempest, Downpour | `twirl_01`, `twirl_02`, `slash_03`, `slash_04`, `smoke_03`, `smoke_06`; for water `circle_05`, `smoke_07`, `trace_01` | Thin. Both read through motion, not texture, so build them from stretched shapes rather than waiting for art |

A preview of every piece above, grouped this way, is in `free-vfx-by-element.png` beside this file.

## How to use a piece

- The particle files are soft greyscale masks at 512 px. Part 4 is right that a hard cut-out of a soft blob keeps only its outline, so a mask
  earns its place only when its outline is interesting: the bolts, debris, crescents, rune circles and rays above, not the round glows.
- Per Part 4, import only the pieces actually being tried, at 1024 or smaller, into `/Game/VFX/Textures/`, convert colour sheets to greyscale,
  and test one at a time against the current version with the same critic table.
- Every piece here is CC0, so no credit line is needed in the game.

## Two gaps, and one source that fills one

- **Holy pillars** for Final Revelation and Sunlance. Nothing in the pack is a pillar. Either stretch `trace_06` into a beam with `magic_01`
  at its base, or use the light pillar in vinish.dev's free magic VFX. That set is CC BY 4.0, so using it puts a credit line in the game's
  credits, unlike everything else here. Ziah decides whether that trade is worth it.
- **Hex Chains** has no chain art anywhere free that suits the style. Draw it, or build the chain from repeated links of one drawn shape.

Pixel-art packs were checked and ruled out, because Splatfall's characters are painted, not pixelated.

# Part 6. Dry run: Judgment, Chain Lightning, and drawn art for fire and ice

Not approved yet. Nothing has been imported or built. Everything below would be built in the separate test copy (`Saved/VFXBuild`) first.
Moving it into the project's `Content/VFX` is a second yes, after Ziah has seen the captures.

## What the two skills play today

Read from main at `77f9b53`. The pictures were taken on 2026-12-24 at 5:17 PM, before the latest merges.

| Skill | In battle now | Verdict |
|---|---|---|
| Judgment | The code routes it to the shared White Mage effect. It plays Sunlance's burst with an orange tint and small wing strokes. A separate branch with a ground glyph and falling light exists for Judgment, but battles never reach it | **Biggest gap.** Its text promises pillars of light and none appear. In the Sunlance captures the hit is a few faint streaks, and the white flash on the units does most of the work |
| Chain Lightning | Its own timeline: a violet bolt drawn from target to target, plus `NS_Spell_Lightning_ChainLightning` at each hit. First hit at 0.44 s, then one every 0.24 s | **Already reads well.** The bolt is clear at game distance. Keep it. The weak part is the contact, a soft violet ball |

So Judgment is a full new spell, and Chain Lightning only gets a new contact and wind-up.

## Art to bring in: 5 bundle images and 1 drawn seal

The bundle images are CC0, from `brackeys_vfx_bundle.zip`. I tested each one as a hard cut-out, because that is how this style draws them.

| New texture in `/Game/VFX/Textures/` | From | Used for |
|---|---|---|
| `T_VFX_HolySeal1` | Drawn for this spell, not from the bundle | Judgment ground seal: a solid long-armed cross inside a broken ring |
| `T_VFX_HolyStar1` | `star_07` | Judgment glints |
| `T_VFX_BoltFork1` | `spark_05` | Short forks at each lightning hit |
| `T_VFX_BoltRing1` | `electric_ring`, one frame | Lightning contact ring. Thick on one side, thin on the other |
| `T_VFX_Strike1` | `impact_white`, one frame | Extra strike lines in the fire and ice flash |
| `T_VFX_FlameLick1` | `wavy_blue`, left half of one frame | Flame tongues at the base of the fire |

- `electric_ring` and `wavy_blue` have blocky pixel edges when cut out. Their outlines are smoothed before import so they do not look like pixel art.
- Single frames only. The shared shape material already accepts any image, so no material graph changes and no flipbooks.
- Import as linear greyscale at 512 x 512.

The seal was going to be `magic_03`. The spell visuals thread found that it stops reading as a cross once it lies flat on a tile. I checked it
flattened at 110 and 70 pixels wide: it turns into an oval ring, soft or hard-cut, because its middle is empty. A drawn cross with solid arms
still reads at both sizes. Any ground art should pass this flattened test before import.

Checked and left out: `magic_03` (see above), `magic_01` and `magic_02` (their lines break up when cut out), `trace_06` (turns into a barrel, so the pillar is a mesh),
`spark_01`, `spark_03`, `light_02` and `scorch_03` (turn into blobs), `circle_01` and `circle_02` (plain closed rings read as targeting markers).
`spark_06` is a good tall bolt, but it belongs to Thundercrown.

## Judgment (new)

Idea: a seal is stamped on the ground, then hard-edged pillars of light drop on every foe at once and shatter into falling gold.
Fire rises, so Judgment falls. White-gold core, gold middle, dark bronze edge, so it does not look like the current orange or like fire.

| Package in `/Game/VFX/Spells/` | Emitter | Count | Life | Motion |
|---|---|---|---|---|
| `NS_Spell_Holy_JudgmentWindup` | Seal (ground quad) | 1 | 0.6 s | Cross seal draws itself on, then locks with a quarter turn |
| | Motes (sprite) | 16 | 0.5 s | Rise and gather overhead |
| `NS_Spell_Holy_JudgmentImpact` | Flash (sprite) | 2 | 0.07 s | At the centre tile |
| | Shockwave (ground quad) | 1 | 0.37 s | Broken ring, stops 0.25 tile past the real area |
| | Light | 1 | 0.5 s | Warm white |
| `NS_Spell_Holy_Judgment` (body) | Pillars (mesh) | 1 per foe, up to 8 | 0.6 s | Slam down in 3 frames, hold, then split upward from the base |
| | Seals (ground quad) | 1 per foe, up to 8 | 0.7 s | Small cross under each foe |
| | Glints (sprite) | 4 per foe, up to 32 | 0.3 s | Four-point stars at the contact |
| `NS_Spell_Holy_JudgmentAftermath` | Shards (chunk mesh) | 24 | 0.7 to 1.0 s | Gold pieces fall in uneven clumps |
| | Dust (sprite) | 8 | 1.0 s | Slow and sparse |

- Most live particles in one system is 48 of 64. One cast uses 4 systems, which is the limit.
- The body needs a list of foe positions, `User.Targets`. That is the riskiest part, so it is tested first. If it does not work, the
  fallback is one pillar system per foe, up to 2, with the rest drawn by the existing splats.
- Also new: `SM_VFX_LightPillar`, `MI_Holy_Pillar` (from `M_StylizedSpell_Master`), and from `M_VFX_StylizedShape1`: `MI_Holy_Seal`,
  `MI_Holy_Glint`, `MI_Holy_Flash`, `MI_Holy_Ring`, `MI_Holy_Shard`, `MI_Holy_Dust`.

## Chain Lightning (contact and wind-up only)

| Package in `/Game/VFX/Spells/` | Emitter | Count | Life | Motion |
|---|---|---|---|---|
| `NS_Spell_Lightning_ChainLightningWindup` | Sparks (sprite) | 12 | 0.4 s | Jitter in toward the hand, in uneven steps |
| `NS_Spell_Lightning_ChainLightningImpact` | Forks (sprite) | 5 | 0.12 s | Drawn forks jump outward and redraw once in a new shape |
| | Ring (ground quad) | 1 | 0.3 s | Uneven drawn ring snaps out under the target |
| | Chips (sprite) | 14 | 0.35 s | Small angular sparks that stop dead, then vanish |

- Everything ends within 0.4 s. Hits come 0.24 s apart, so a five-target chain never has more than two contacts on screen.
- Also new: `MI_Lightning_Fork`, `MI_Lightning_Ring`, `MI_Lightning_Chip`.
- The existing bolt and the existing system are not changed.

## How far drawn art goes into fire and ice

A light touch. The flame, ribbons and shards are what Ziah asked for, and drawn sheets would replace them, not improve them.

| Package | Change |
|---|---|
| `NS_FireSpell_Hybrid` | New emitter `Licks`: 3 drawn tongues at the base, uneven in size and spacing. This is the first real attempt at the egg outline. It brings the system to 64 of 64 particles |
| `NS_Spell_Fire_HybridImpact`, `NS_Spell_Ice_BurstImpact` | The drawn strike lines are added to the existing flash for its first frames |
| New `MI_Fire_Lick`, `MI_Fire_Strike`, `MI_Ice_Strike` | Instances for the above |

- Each change is captured beside the current version. It stays only if a critic row goes up and none goes down.
- If the licks do not fix the egg, the next step is the notches from Part 4.
- `charge` is left out for now. It only works as a flipbook.

## What this does not do

- **Players will not see any of this in a battle until the game code plays it.** That is also true of the finished fire and ice.
  Judgment needs its own call in place of the shared White Mage burst, plus the list of foe positions. Chain Lightning needs its contact swapped. That code is
  `SFSpellFX`, which Codex owns.
- No changes to `Source/`, to `Content/Splatfall/VFX/`, or to damage, targeting or timing.

## Procedure

1. Build in the test copy, in this order: draw the seal and check it flat on a tile, pillar list test, Judgment, Chain Lightning, fire and ice additions.
2. One separate critic agent, up to three rounds, with the same table as before. Every row should reach 4.
3. Check the budget, half density, small tiles, all four camera rotations and stepped ground.
4. Show Ziah captures at game distance, then ask before copying anything into `Content/VFX`.
5. To undo, delete the new packages in the test copy and restore the edited fire and ice ones from a backup made before step 1.
