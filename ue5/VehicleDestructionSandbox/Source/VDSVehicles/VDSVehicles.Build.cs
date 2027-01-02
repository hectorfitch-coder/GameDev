// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

using System.IO;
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
		PrivateDependencyModuleNames.Add("AudioMixer"); // VDS.RecordAudio
		PrivateDependencyModuleNames.AddRange(new string[] { "RenderCore", "RHI" }); // VDSCarMeshComponent and VDS.GoreTest's frame times

		// The destructible SUV is optional: without its plugin the game builds and plays as it does without the car.
		string SUVPlugin = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", "Plugins", "SUVDamage", "SUVDamage.uplugin"));
		bool bWithSUVDamage = Target.Platform == UnrealTargetPlatform.Win64 && File.Exists(SUVPlugin);
		PrivateDefinitions.Add("VDS_WITH_SUV_DAMAGE=" + (bWithSUVDamage ? "1" : "0"));
		if (bWithSUVDamage)
		{
			PrivateDependencyModuleNames.AddRange(new string[] { "Chaos", "Projects", "SUVDamage" });
			ExternalDependencies.Add(SUVPlugin); // so that removing the plugin is noticed
		}
	}
}
