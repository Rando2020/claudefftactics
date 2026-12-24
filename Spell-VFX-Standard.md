# Spell VFX standard: three beats

Status: draft 3. Part 1 is the reusable standard. Part 2 is the plan Ziah approved for fire and ice. Part 3 says what was built and how it differs.
The finished effects are in a separate copy, `Saved/VFXBuild/Content/VFX`, and wait for Ziah's OK before they go into `Content/VFX`. It follows the approval gate, naming and budgets in `.claude/skills/tactics-spell-vfx/SKILL.md`.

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
