// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

using UnrealBuildTool;

public class VDSVehicles : ModuleRules
{
	public VDSVehicles(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core", "CoreUObject", "Engine", "PhysicsCore", "InputCore", "AIModule",
			"EnhancedInput", "ChaosVehicles", "ProceduralMeshComponent",
			"VDSCore", "VDSDeformation"
		});
	}
}
