# Aldric V3 | movement preview

The nine ready-to-import GLBs are in the AldricV3 folder of the package. To reproduce in the Splatfall repository, obtain the LFS turnaround, install NumPy and Pillow for Python 3.10+ and run from the repository root.

    python Tools/AldricV2.py
    python Tools/check_aldric_v2.py
    python Tools/aldric_motion.py
    python Tools/check_motion.py

The motion pass writes Saved/AldricV3 and keeps the V2 geometry, joint names and grip offsets. See AldricV2.md for the three equipment setups. Use Aldric.glb first in an isolated Unreal folder. Keep V2 and live pawns intact. Use the existing glTF normals and two-sided materials. Verify the ten takes before wiring gameplay. Do not load duplicate equipment on the assembled model.

| Take | Seconds | Playback |
| --- | ---: | --- |
| Breathe | 2.40 | Loop |
| Stride | 1.20 | Loop, suggested 1.17 m/s |
| Run | 0.73 | Loop, suggested 2.22 m/s |
| Guard | 1.40 | Hold middle for sustained block |
| Cut | 1.00 | Contact near 0.50 s |
| ShieldBash | 0.80 | Contact near 0.37 s |
| Recoil | 0.53 | One shot |
| Jump | 1.10 | Takeoff near 0.31 s, land near 0.79 s |
| Heal | 2.00 | Sword raised near 1.10 s |
| Death | 1.60 | Hold last pose, disable looping |

Keep the root fixed and preserve hip translation. Supply horizontal movement from gameplay. Jump includes vertical motion in the hip track, so avoid stacking a second arc. The motion preview uses the same keys as the GLBs at 30 fps. It is an offline render. Death holds weapons. Open-hand modules require gripping poses. Check shield and tabard intersections, boot sliding, contact timing and facing in Unreal before swapping the live actor. The validator measures floor clearance at exported keys, not continuous collision or self-intersection.
