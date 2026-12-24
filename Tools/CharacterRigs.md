# Character rig lab

From the repo root with Python 3.10+, NumPy and Git LFS originals available, run

    python Tools/build_character_rigs.py

Find SK_knight, SK_mage, SK_cleric, SK_goblin, SK_brute and SK_hexer in Saved/RigLab as GLBs. These are disposable outputs. Rebuild after checkout. The generator rejects unknown source revisions because the joint mappings rely on the original node order.

## Claude Code editor check

1. Keep current meshes, puppets and gameplay intact. Import SK_knight.glb first into /Game/Splatfall/RigLab/knight as a skeletal mesh with animations. Create a fresh skeleton. Keep the original normals. Check for Idle, Walk, Strike, Cast and Hit. If the importer only shows one take, inspect all five in Blender before converting individual actions.
2. Compare the reference pose with SM_knight at matching height. Check feet, facing and material slots. For the gameplay camera test start with the existing mesh yaw offset of -90 degrees. Confirm the weapon follows the positive X arm in source coordinates and the shield follows the opposite arm.
3. Preview at board scale. Check shoulder seams, staff clearance, robe clipping, grounded feet and loop transitions. These are rigid segments with no elbow, knee, finger or cloth deformation. Walk is in place. The shared test motions need class-specific tuning.
4. Import other classes into separate folders with their own skeletons. Proportions vary and only the knight has Shield. Weapon and Shield are independently poseable bones within one skin. For swappable gear, extract the corresponding geometry before attaching replacement props.
5. Review before changing SFUnitActor. The static mesh path cannot play skeletal clips. Where painted puppets take priority, preserve that option. A future opt-in skeletal component should use the same action timing, facing, team cues and fallbacks as existing units.


