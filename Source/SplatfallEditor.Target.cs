using UnrealBuildTool;

public class SplatfallEditorTarget : TargetRules
{
	public SplatfallEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("Splatfall");
	}
}
