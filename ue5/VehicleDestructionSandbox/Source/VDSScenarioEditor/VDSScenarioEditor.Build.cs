// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

using UnrealBuildTool;

public class VDSScenarioEditor : ModuleRules
{
	public VDSScenarioEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core", "CoreUObject", "Engine", "InputCore",
			"ProceduralMeshComponent", "RHI",
			"VDSCore", "VDSDeformation", "VDSVehicles", "VDSReplay"
		});
		// The pause menu and its graphics settings.
		PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore", "ApplicationCore", "RenderCore", "RHI" });
	}
}
