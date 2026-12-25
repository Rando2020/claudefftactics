using UnrealBuildTool;

public class Splatfall : ModuleRules
{
	public Splatfall(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "RenderCore", "RHI", "AssetRegistry", "UMG", "Slate", "SlateCore", "Niagara", "ImageCore", "ProceduralMeshComponent",
			"GameplayAbilities", "GameplayTags", "GameplayTasks", "MetasoundEngine", "AIModule", "NavigationSystem" });
		// The rules in Core/ are plain C++17 and are also built by Tests/ outside the engine.
		PublicIncludePaths.Add(ModuleDirectory);
		foreach (string Folder in new [] { "Flora", "Camp", "CutIns", "Backdrops", "Portraits", "Portraits_full", "Icons", "Figures", "Puppets", "Models", "Fonts", "Concepts" })
		{
			string ArtDir = System.IO.Path.Combine(ModuleDirectory, "../../RawAssets", Folder);
			if (!System.IO.Directory.Exists(ArtDir)) continue;
			foreach (string Image in System.IO.Directory.GetFiles(ArtDir, "*", System.IO.SearchOption.AllDirectories))
			{
				if (!(Image.EndsWith(".xpm") || Image.EndsWith(".png") || Image.EndsWith(".pup") || Image.EndsWith(".mdl") || Image.EndsWith(".ttf"))) continue;
				if (Folder == "Concepts" && System.IO.Path.GetFileName(Image) != "grub_turnaround.png") continue;
				RuntimeDependencies.Add(System.IO.Path.GetFullPath(Image), StagedFileType.NonUFS);
			}
		}
		string AudioDir = System.IO.Path.Combine(ModuleDirectory, "../../RawAssets/Audio");
		if (System.IO.Directory.Exists(AudioDir))
			foreach (string Clip in System.IO.Directory.GetFiles(AudioDir, "*.wav"))
				RuntimeDependencies.Add(System.IO.Path.GetFullPath(Clip), StagedFileType.NonUFS);
	}
}
