using UnrealBuildTool;

public class Splatfall : ModuleRules
{
	public Splatfall(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "RenderCore", "RHI", "AssetRegistry", "UMG", "Slate", "SlateCore", "Niagara", "ImageCore", "ProceduralMeshComponent" });
		// The rules in Core/ are plain C++17 and are also built by Tests/ outside the engine.
		PublicIncludePaths.Add(ModuleDirectory);
		string AudioDir = System.IO.Path.Combine(ModuleDirectory, "../../RawAssets/Audio");
		if (System.IO.Directory.Exists(AudioDir))
			foreach (string Clip in System.IO.Directory.GetFiles(AudioDir, "*.wav"))
				RuntimeDependencies.Add(System.IO.Path.GetFullPath(Clip), StagedFileType.NonUFS);
	}
}
