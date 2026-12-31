using System.IO;
using UnrealBuildTool;

public class VDSNeuralRendering : ModuleRules
{
	public VDSNeuralRendering(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// FViewInfo::ViewRect (the pre-upscale rectangle) needs Renderer's private headers.
		PrivateIncludePaths.AddRange(new string[]
		{
			Path.Combine(EngineDirectory, "Source/Runtime/Renderer/Private"),
			Path.Combine(EngineDirectory, "Source/Runtime/Renderer/Internal")
		});

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Projects", "RenderCore", "Renderer", "RHI", "D3D12RHI", "EngineSettings",
			"NGX" // external module in NVIDIA's DLSS plugin
		});

		AddEngineThirdPartyPrivateStaticDependencies(Target, "DX12");
		PublicSystemLibraries.AddRange(new string[] { "wintrust.lib", "crypt32.lib", "dxgi.lib" });

		// No RuntimeDependencies on purpose: this plugin never stages an NVIDIA DLL.
	}
}
