// Copyright (c) 2026 Parker Press. MIT License (see LICENSE).

using UnrealBuildTool;

public class BlueprintForge : ModuleRules
{
	public BlueprintForge(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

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
				// ... add other public dependencies that you statically link with here ...
			}
			);


		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Projects",
				"DeveloperSettings",
				"InputCore",
				"EditorFramework",
				"UnrealEd",
				"ToolMenus",
				"CoreUObject",
				"Engine",
				"Slate",
				"SlateCore",
				"ContentBrowser",
				"BlueprintGraph",
				"GraphEditor",
				"EditorStyle",
				"Kismet",
				"KismetCompiler",
				"AssetTools",
				"AssetRegistry",
				"ContentBrowserData",
				"AnimationCore",
				"ControlRig",
				"ControlRigDeveloper",
				"ControlRigEditor",
				"RigVM",
				"RigVMDeveloper",
				// ... add private dependencies that you statically link with here ...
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
