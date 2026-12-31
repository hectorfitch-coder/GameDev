#include "VDSNRGate.h"

#include "GeneralProjectSettings.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "ID3D12DynamicRHI.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/EngineVersion.h"
#include "Misc/Paths.h"

#include "Windows/AllowWindowsPlatformTypes.h"
#undef NOCRYPT
#include <dxgi1_4.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <softpub.h>
#include "nvsdk_ngx.h"
#include "Windows/HideWindowsPlatformTypes.h"

DEFINE_LOG_CATEGORY_STATIC(LogVDSNR, Log, All);

namespace
{
	const TCHAR* RuntimeFileName = TEXT("nvngx_dlssnr.dll");

	/** Authenticode signature valid, and the signer is NVIDIA Corporation. */
	bool IsSignedByNvidia(const FString& Path)
	{
		WINTRUST_FILE_INFO File = {};
		File.cbStruct = sizeof(File);
		File.pcwszFilePath = *Path;

		GUID Action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
		WINTRUST_DATA Data = {};
		Data.cbStruct = sizeof(Data);
		Data.dwUIChoice = WTD_UI_NONE;
		Data.fdwRevocationChecks = WTD_REVOKE_NONE;
		Data.dwUnionChoice = WTD_CHOICE_FILE;
		Data.pFile = &File;
		Data.dwStateAction = WTD_STATEACTION_VERIFY;
		Data.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;

		bool bNvidia = false;
		if (WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &Action, &Data) == ERROR_SUCCESS)
		{
			CRYPT_PROVIDER_DATA* Provider = WTHelperProvDataFromStateData(Data.hWVTStateData);
			CRYPT_PROVIDER_SGNR* Signer = Provider ? WTHelperGetProvSignerFromChain(Provider, 0, 0, 0) : nullptr;
			if (Signer && Signer->csCertChain > 0 && Signer->pasCertChain[0].pCert)
			{
				wchar_t Name[256] = {};
				CertGetNameStringW(Signer->pasCertChain[0].pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, Name, 256);
				bNvidia = FCString::Strcmp(Name, TEXT("NVIDIA Corporation")) == 0;
			}
		}
		Data.dwStateAction = WTD_STATEACTION_CLOSE;
		WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &Action, &Data);
		return bNvidia;
	}

	/** Every place a runtime file could be picked up from. */
	TArray<FString> FindRuntimeFiles()
	{
		TArray<FString> Directories;
		Directories.Add(FPlatformProcess::BaseDir()); // NGX always searches the application folder.
		Directories.Add(FPaths::Combine(FPaths::ProjectDir(), TEXT("Binaries/ThirdParty/NVIDIA/NGX/Win64")));
		if (const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("VDSNeuralRendering")))
		{
			Directories.Add(FPaths::Combine(Plugin->GetBaseDir(), TEXT("Binaries/ThirdParty/Win64")));
		}

		TArray<FString> Files;
		for (const FString& Directory : Directories)
		{
			FString Path = FPaths::ConvertRelativePathToFull(FPaths::Combine(Directory, RuntimeFileName));
			if (FPaths::FileExists(Path))
			{
				FPaths::MakePlatformFilename(Path);
				Files.AddUnique(Path);
			}
		}
		return Files;
	}

	/** Asks NVIDIA's NGX core, through the official SDK call, whether it supports the feature. */
	bool NgxCoreAccepts(const FString& RuntimeFile)
	{
		ID3D12DynamicRHI* RHI = GetID3D12DynamicRHI();
		ID3D12Device* Device = RHI ? RHI->RHIGetDevice(0) : nullptr;
		if (!Device)
		{
			return false;
		}

		IDXGIFactory4* Factory = nullptr;
		IDXGIAdapter* Adapter = nullptr;
		if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&Factory))))
		{
			Factory->EnumAdapterByLuid(Device->GetAdapterLuid(), IID_PPV_ARGS(&Adapter));
			Factory->Release();
		}
		if (!Adapter)
		{
			return false;
		}

		const FString DataPath = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("VDSNR")));
		IFileManager::Get().MakeDirectory(*DataPath, true);
		const FString RuntimeDirectory = FPaths::GetPath(RuntimeFile);
		const wchar_t* SearchPaths[] = { *RuntimeDirectory };

		NVSDK_NGX_FeatureCommonInfo CommonInfo = {};
		CommonInfo.PathListInfo.Path = SearchPaths;
		CommonInfo.PathListInfo.Length = 1;

		const FTCHARToUTF8 ProjectId(*GetDefault<UGeneralProjectSettings>()->ProjectID.ToString(EGuidFormats::DigitsWithHyphens));
		const FTCHARToUTF8 EngineVersion(*FEngineVersion::Current().ToString(EVersionComponent::Minor));

		NVSDK_NGX_FeatureDiscoveryInfo Info = {};
		Info.SDKVersion = NVSDK_NGX_Version_API;
		// NVIDIA's public headers only call feature 18 "reserved". A yes here is not enough to use it.
		Info.FeatureID = NVSDK_NGX_Feature_Reserved18;
		Info.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id;
		Info.Identifier.v.ProjectDesc.ProjectId = ProjectId.Get();
		Info.Identifier.v.ProjectDesc.EngineType = NVSDK_NGX_ENGINE_TYPE_UNREAL;
		Info.Identifier.v.ProjectDesc.EngineVersion = EngineVersion.Get();
		Info.ApplicationDataPath = *DataPath;
		Info.FeatureInfo = &CommonInfo;

		NVSDK_NGX_FeatureRequirement Requirement = {};
		const NVSDK_NGX_Result Result = NVSDK_NGX_D3D12_GetFeatureRequirements(Adapter, &Info, &Requirement);
		Adapter->Release();

		UE_LOG(LogVDSNR, Log, TEXT("NGX GetFeatureRequirements: result 0x%08X, support flags 0x%X"),
			static_cast<uint32>(Result), static_cast<uint32>(Requirement.FeatureSupported));
		return NVSDK_NGX_SUCCEED(Result) && Requirement.FeatureSupported == NVSDK_NGX_FeatureSupportResult_Supported;
	}
}

namespace VDSNR
{
	EState CheckRuntime()
	{
		if (!GDynamicRHI || !IsRHID3D12())
		{
			return EState::NotD3D12;
		}
		const TArray<FString> Files = FindRuntimeFiles();
		if (Files.Num() == 0)
		{
			return EState::NoRuntimeFile;
		}
		// One bad copy anywhere is enough to refuse: NGX might pick that one up.
		for (const FString& File : Files)
		{
			if (!IsSignedByNvidia(File))
			{
				UE_LOG(LogVDSNR, Warning, TEXT("%s is not validly signed by NVIDIA Corporation; NR stays off."), *File);
				return EState::NotSignedByNvidia;
			}
		}
		return NgxCoreAccepts(Files[0]) ? EState::AcceptedAwaitingRelease : EState::RejectedByNgxCore;
	}

	bool CanEvaluate()
	{
		return false;
	}
}
