// Copyright Beijing Bytedance Technology Co., Ltd. All Right Reserved.

using UnrealBuildTool;

public class ScopedHubRuntime : ModuleRules
{
	public ScopedHubRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"GameplayTags"
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
			});
	}
}
