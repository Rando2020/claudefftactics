---
name: splatfall-fx-lab
description: Author, preview and regression-test Splatfall combat VFX in Unreal 5.9. Use for spell creation, ability upgrades, Niagara work, skill captures and timing reviews in this repository.
---

Read AGENTS.md. Check the current branch and any open spell work. Preserve campaign logic and the existing -SkillPreview showcase.

1. Read the ability in Source/Splatfall/Core/SFCore.cpp. Record its ID, actual ranks, target shape, status effects, and timing. Check SFSpellFX.cpp for dispatch, hit callbacks and shared materials. Keep rule changes separate.
2. Design a recognizable cast silhouette, readable travel path, one clear impact per hit, and a short residual effect on the correct tile. Let higher ranks communicate the rule change. Check height, camera rotation and damage text contrast.
3. When native MCP is available, verify the open project, discover toolsets and inspect Niagara and material tools before editing. Keep artist-edited assets intact. Use the editor generator and Git LFS conventions in AGENTS.md.
4. For new geometry or targeting mechanics, extend the synthetic fixture in SFFXLab.inl. Never call battle resolution from the lab. New ability IDs and rank counts come from sf::Abilities().
5. Build SplatfallEditor, open the project once to generate assets, and run Tools/Start-FXLab.ps1 -Suite -Headless. Require an exit code of zero, every rank in the log, no missing or duplicate impact callbacks and a completed suite. This tests timeline plumbing only.
6. Run Tools/Start-FXLab.ps1 -Skill frost -Rank 3 -Capture with the new ID and rank. Review Saved/Screenshots, replay in slow motion, rotate, check terrain alignment and confirm no residual camera movement. Compare adjacent ranks. Run -Suite -Capture for a full rendered pass. Test at least one real battle for damage, hit timing and cleanup.
7. Report exact test coverage, failures and unverified work in the PR. Include affected lanes, captures and log evidence. Do not describe a headless pass as visual verification.
