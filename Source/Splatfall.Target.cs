using UnrealBuildTool;

public class SplatfallTarget : TargetRules
{
	public SplatfallTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("Splatfall");
	}
}
