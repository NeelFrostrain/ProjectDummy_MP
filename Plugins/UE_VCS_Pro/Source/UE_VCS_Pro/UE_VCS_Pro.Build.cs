// Copyright 2026 CyronicStudio. All Rights Reserved.


using UnrealBuildTool;

public class UE_VCS_Pro : ModuleRules
{
	public UE_VCS_Pro(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.NoPCHs;

		
		PublicIncludePaths.AddRange(
			new string[] {
				// ... add public include paths required here ...
			}
			);
				
		
		PrivateIncludePaths.AddRange(
			new string[] {
				// ... add other private include paths required here ...
			}
			);
			
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore",
				"Slate",
				"SlateCore",
				"SourceControl",
				"DeveloperSettings"
			}
			);
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"ApplicationCore",
				"UnrealEd",
				"ToolMenus",
				"Projects",
				"AssetRegistry",
				"AssetTools",
				"DesktopPlatform",
				"EditorStyle",
				"WorkspaceMenuStructure",
				"EditorWidgets",
				"PropertyEditor",
				"HTTP",
				"Json",
				"JsonUtilities",
				"Kismet",
				"KismetCompiler",
				"BlueprintGraph",
				"ContentBrowser"
			}
			);

		
		
		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
				// ... add any modules that your module loads dynamically here ...
			}
			);
	}
}

