#include "DLSS5NRViewExtension.h"
#include "VDSNRGate.h"

#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "SceneViewExtension.h"
#include "ShaderCore.h"

static TAutoConsoleVariable<int32> CVarVDSNRState(
	TEXT("r.DLSS5.State"), 0,
	TEXT("Read only in practice. 0=not requested 1=not D3D12 2=no runtime file 3=not signed by NVIDIA ")
	TEXT("4=rejected by NGX core 5=accepted, waiting for NVIDIA's release."));

class FVDSNeuralRenderingModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("VDSNeuralRendering"));
		if (!Plugin.IsValid())
		{
			return;
		}
		// Must happen at PostConfigInit, before global shaders are compiled.
		AddShaderSourceDirectoryMapping(TEXT("/DLSS5NR"), FPaths::Combine(Plugin->GetBaseDir(), TEXT("Shaders")));
		PostEngineInitHandle = FCoreDelegates::GetOnPostEngineInit().AddRaw(this, &FVDSNeuralRenderingModule::OnPostEngineInit);
	}

	virtual void ShutdownModule() override
	{
		FCoreDelegates::GetOnPostEngineInit().Remove(PostEngineInitHandle);
		FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
		ViewExtension.Reset();
	}

private:
	void OnPostEngineInit()
	{
		if (IsRunningCommandlet())
		{
			return;
		}
		ViewExtension = FSceneViewExtensions::NewExtension<FDLSS5NRViewExtension>();
		TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateRaw(this, &FVDSNeuralRenderingModule::Tick), 0.25f);
	}

	/** Runs the checks each time r.DLSS5.Enable goes from off to on. Nothing is touched while it is off. */
	bool Tick(float)
	{
		const IConsoleVariable* Enable = IConsoleManager::Get().FindConsoleVariable(TEXT("r.DLSS5.Enable"));
		const bool bRequested = Enable && Enable->GetInt() != 0;
		if (bRequested != bWasRequested)
		{
			bWasRequested = bRequested;
			const VDSNR::EState State = bRequested ? VDSNR::CheckRuntime() : VDSNR::EState::NotRequested;
			CVarVDSNRState->Set(static_cast<int32>(State), ECVF_SetByCode);
		}
		return true;
	}

	TSharedPtr<FDLSS5NRViewExtension, ESPMode::ThreadSafe> ViewExtension;
	FDelegateHandle PostEngineInitHandle;
	FTSTicker::FDelegateHandle TickerHandle;
	bool bWasRequested = false;
};

IMPLEMENT_MODULE(FVDSNeuralRenderingModule, VDSNeuralRendering)
