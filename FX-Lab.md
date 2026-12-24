# Splatfall FX Lab

In a development build, press **F8 on the title screen**. For standalone playback use the PowerShell launcher below. It assumes Unreal 5.9 under your Epic Games folder. Pass -EngineRoot for another location. Build SplatfallEditor and open the project in Unreal Editor once before launching to generate the Niagara assets.

```powershell
.\Tools\Start-FXLab.ps1
.\Tools\Start-FXLab.ps1 -Skill chain -Rank 3 -Capture
.\Tools\Start-FXLab.ps1 -Suite -Headless
.\Tools\Start-FXLab.ps1 -Suite -Capture
```

| Control | Action |
|---|---|
| Left / Right | Browse abilities alphabetically. The next cast waits for the current one to finish. |
| 1 / 2 / 3 | Queue an available rank |
| Space / L | Replay once / toggle looping |
| T | Toggle quarter speed |
| C | Toggle rank III cinematic framing for the next cast |
| Q / E / wheel | Rotate / zoom |
| P | Toggle automatic PNG capture after the first hit |
| H | Hide or reveal the lab panel |
| F8 | Return to the title when the timeline finishes |

The lab uses current stage models as stand-ins on the central tiles. It does not spend resources, apply damage, grant XP or change terrain rules. Some enemies may use another model when absent from the stage. Chain and piercing attacks use multiple targets up to the number of available models. The test compares callbacks against these fixtures. Check range, AI, environmental interactions and legal targeting separately in battle.

Direct flags include `-FXLab -FXSkill=fireball -FXRank=2`, `-FXCapture`, and `-FXSuite -ExitAfterPreview`. Review logs in Saved/Logs and images in Saved/Screenshots. The existing -SkillPreview sequence remains available.
