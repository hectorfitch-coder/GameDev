// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

using UnrealBuildTool;

public class VDSDeformation : ModuleRules
{
	public VDSDeformation(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "ProceduralMeshComponent", "VDSCore" });
		PrivateDependencyModuleNames.AddRange(new string[] { "RenderCore", "RHI" }); // VDSSettledMeshComponent
		PublicIncludePaths.Add(ModuleDirectory + "/Public/Core");
	}
}
