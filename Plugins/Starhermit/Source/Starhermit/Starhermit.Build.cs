// Copyright (c) 2026 Starhermit. MIT License.
using UnrealBuildTool;

public class Starhermit : ModuleRules
{
	public Starhermit(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// No CppStandard override: the engine's default (C++17 on 5.0-5.2, C++20 from 5.3) applies.
		// tools/test.sh compiles the engine-independent code as both, so either works.

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"DeveloperSettings",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"HTTP",
			"WebSockets",
			"Sockets",
		});
	}
}
