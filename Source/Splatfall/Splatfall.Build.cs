using UnrealBuildTool;

public class Splatfall : ModuleRules
{
	public Splatfall(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "RenderCore", "RHI", "AssetRegistry", "UMG", "Slate", "SlateCore", "Niagara", "ImageCore", "ProceduralMeshComponent" });
		// The rules in Core/ are plain C++17 and are also built by Tests/ outside the engine.
		PublicIncludePaths.Add(ModuleDirectory);
	}
}
