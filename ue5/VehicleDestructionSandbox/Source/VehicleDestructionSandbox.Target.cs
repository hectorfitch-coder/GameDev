// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

using UnrealBuildTool;
using System.Collections.Generic;

public class VehicleDestructionSandboxTarget : TargetRules
{
	public VehicleDestructionSandboxTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
		CppStandard = CppStandardVersion.Cpp20;
		ExtraModuleNames.AddRange(new string[]
		{
			"VDSCore",
			"VDSDeformation",
			"VDSVehicles",
			"VDSScenarioEditor",
			"VDSReplay"
		});
	}
}
