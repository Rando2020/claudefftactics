# Aldric | painted knight prototype

Run from the Splatfall repository root with Python 3.10+, NumPy, Pillow and the Git LFS original of RawAssets/Concepts/knight_turnaround.png.

    python Tools/Aldric.py
    python Tools/check_aldric.py

The generator writes nine GLBs to Saved/Aldric. Each painted mesh embeds the original texture. Reuse the same sRGB texture and two-sided material across parts in Unreal. The models are Y up, +Z forward in glTF, with a ground origin and a height of about 1.9 m including plume.

## Claude Code preview

Use a separate /Game/Splatfall/RigLab/Aldric folder. Start with Aldric.glb as a skeletal mesh with animations and a new skeleton. Confirm Breathe, Guard, Cut and Stride in the animation editor. Check facing against the existing knight, shoulder seams, toe contact, hand grip, visor and tabard at board scale. Preserve painted puppet and static mesh paths until reviewed.

Choose one setup at a time.

* Aldric.glb is the complete visual reference with attached arms and armament.
* Aldric_Body.glb has all armor with empty hands. Import Sword.glb and Shield.glb as static meshes with their original pivots. Snap to gripR and gripL respectively with identity offsets. Avoid automatic centering.
* For modular armor use Part_Base, Part_Headgear, Part_Shoulders, Part_Arms and Part_Feet on the same skeleton and same component transform. Use a common pose, verify the importer preserves unweighted helper bones and compare with Aldric_Body. Add weapons as above. Swap modules with replacements that cover the same area. Base alone is an underlayer.

43 joint forward kinematics rig. Each finger has one control. Plume and cloth are manually keyed. No facial rig, IK solver, cloth simulation or root motion. Armor and face use projected UVs, so seams and stretching are visible in profile. Preview motions require game timing, grip and collision review. The sword and shield are original additions to the empty-handed design. No runtime changes or editor import included.
