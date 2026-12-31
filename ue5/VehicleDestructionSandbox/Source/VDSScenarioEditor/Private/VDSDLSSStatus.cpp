#include "VDSDLSSStatus.h"

#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "RHI.h"
#include "UObject/Class.h"
#include "UObject/EnumProperty.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	const TCHAR* DLSSClass = TEXT("/Script/DLSSBlueprint.DLSSLibrary");
	const TCHAR* FrameGenClass = TEXT("/Script/StreamlineDLSSGBlueprint.StreamlineLibraryDLSSG");
	const TCHAR* ReflexClass = TEXT("/Script/StreamlineReflexBlueprint.StreamlineLibraryReflex");

	double NextRefreshSeconds = 0.0;

	int32 ReadCVar(const TCHAR* Name, int32 Default = 0)
	{
		const IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name);
		return Var ? Var->GetInt() : Default;
	}

	void WriteCVar(const TCHAR* Name, int32 Value)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			// Console priority, so it also overrides what the launcher set with -ExecCmds.
			Var->Set(Value, ECVF_SetByConsole);
		}
	}

	/** Calls a static Blueprint library function by name. Parameters are plain values only. */
	struct FLibraryCall
	{
		UClass* Class = nullptr;
		UFunction* Function = nullptr;
		TArray<uint8, TAlignedHeapAllocator<16>> Params;

		FLibraryCall(const TCHAR* ClassPath, const TCHAR* FunctionName)
		{
			Class = FindObject<UClass>(nullptr, ClassPath);
			Function = Class ? Class->FindFunctionByName(FunctionName) : nullptr;
			if (Function)
			{
				Params.SetNumZeroed(FMath::Max<int32>(Function->ParmsSize, 1));
				Class->GetDefaultObject()->ProcessEvent(Function, Params.GetData());
			}
		}

		int32 Value(const FProperty* Property, int32 Default) const
		{
			if (!Property) return Default;
			const void* Data = Property->ContainerPtrToValuePtr<void>(Params.GetData());
			if (const FEnumProperty* Enum = CastField<FEnumProperty>(Property))
			{
				return static_cast<int32>(Enum->GetUnderlyingProperty()->GetSignedIntPropertyValue(Data));
			}
			if (const FBoolProperty* Bool = CastField<FBoolProperty>(Property))
			{
				return Bool->GetPropertyValue(Data) ? 1 : 0;
			}
			if (const FNumericProperty* Number = CastField<FNumericProperty>(Property))
			{
				return static_cast<int32>(Number->GetSignedIntPropertyValue(Data));
			}
			return Default;
		}

		int32 Return(int32 Default) const
		{
			return Function ? Value(Function->GetReturnProperty(), Default) : Default;
		}

		int32 Out(const TCHAR* Name, int32 Default) const
		{
			return Function ? Value(Function->FindPropertyByName(Name), Default) : Default;
		}
	};

	bool HasClass(const TCHAR* ClassPath)
	{
		return FindObject<UClass>(nullptr, ClassPath) != nullptr;
	}

	// Values of NVIDIA's UDLSSSupport.
	FString DLSSReason(int32 Code)
	{
		switch (Code)
		{
		case 2: return TEXT("unsupported card");
		case 3: return TEXT("driver too old");
		case 4: return TEXT("Windows too old");
		case 5: return TEXT("not in this build");
		case 6: return TEXT("capture tool active");
		default: return TEXT("not supported");
		}
	}

	// Values of NVIDIA's EStreamlineFeatureSupport.
	FString StreamlineReason(int32 Code)
	{
		switch (Code)
		{
		case 2: return TEXT("unsupported card");
		case 3: return TEXT("driver too old");
		case 4: return TEXT("Windows too old");
		case 5: return TEXT("GPU scheduling is off");
		case 6: return TEXT("needs DX12");
		case 7: return TEXT("not in this build");
		case 8: return TEXT("capture tool active");
		default: return TEXT("not supported");
		}
	}

	// Values of r.DLSS5.State (VDSNRGate.h).
	FString NeuralReason(int32 State)
	{
		switch (State)
		{
		case 1: return TEXT("NR: off - needs DX12");
		case 2: return TEXT("NR: waiting for NVIDIA's release");
		case 3: return TEXT("NR: waiting for NVIDIA (file not signed)");
		case 4: return TEXT("NR: waiting for NVIDIA (not accepted)");
		case 5: return TEXT("NR: waiting for NVIDIA's release");
		default: return TEXT("NR: checking...");
		}
	}

	void Refresh(VDSDLSS::FStatus& Status)
	{
		Status = VDSDLSS::FStatus();

		Status.bDLSSPlugin = HasClass(DLSSClass);
		if (!Status.bDLSSPlugin)
		{
			Status.DLSSLine = TEXT("DLSS: off - plugin missing");
		}
		else
		{
			const int32 Support = FLibraryCall(DLSSClass, TEXT("QueryDLSSSupport")).Return(1);
			const int32 AntiAliasing = ReadCVar(TEXT("r.AntiAliasingMethod"));
			if (Support != 0)
			{
				// NVIDIA's DLSS query only says "not supported" on another vendor's card.
				Status.DLSSLine = FString::Printf(TEXT("DLSS: off - %s"),
					IsRHIDeviceNVIDIA() ? *DLSSReason(Support) : TEXT("unsupported card"));
			}
			else if (FLibraryCall(DLSSClass, TEXT("IsDLSSEnabled")).Return(0) == 0)
			{
				Status.DLSSLine = TEXT("DLSS: off [F8]");
			}
			else if (AntiAliasing != 2 && AntiAliasing != 4)
			{
				// DLSS replaces the temporal upscaler, so it does nothing without TAA or TSR.
				Status.DLSSLine = TEXT("DLSS: off - needs TAA or TSR");
			}
			else
			{
				Status.bDLSSActive = true;
				Status.DLSSLine = TEXT("DLSS: ON [F8]");
			}
		}

		FString FrameGen = TEXT("plugin missing");
		if (HasClass(FrameGenClass))
		{
			const int32 Support = FLibraryCall(FrameGenClass, TEXT("QueryDLSSGSupport")).Return(1);
			if (Support != 0)
			{
				FrameGen = FString::Printf(TEXT("off - %s"), *StreamlineReason(Support));
			}
			else if (FLibraryCall(FrameGenClass, TEXT("GetDLSSGMode")).Return(0) == 0)
			{
				FrameGen = TEXT("off");
			}
			else
			{
				const int32 Presented = FLibraryCall(FrameGenClass, TEXT("GetDLSSGFrameTiming")).Out(TEXT("FramesPresented"), 0);
				Status.bFrameGenActive = Presented > 1;
				FrameGen = Status.bFrameGenActive
					? FString::Printf(TEXT("ON x%d"), Presented)
					: FString(TEXT("idle (no extra frames)"));
			}
		}

		FString Reflex = TEXT("-");
		if (HasClass(ReflexClass))
		{
			const bool bSupported = FLibraryCall(ReflexClass, TEXT("QueryReflexSupport")).Return(1) == 0;
			const bool bOn = bSupported && FLibraryCall(ReflexClass, TEXT("GetReflexMode")).Return(0) != 0;
			Reflex = bOn ? TEXT("ON") : TEXT("off");
		}
		Status.FrameGenLine = FString::Printf(TEXT("FG: %s | Reflex: %s"), *FrameGen, *Reflex);

		Status.bNeuralPlugin = IConsoleManager::Get().FindConsoleVariable(TEXT("r.DLSS5.State")) != nullptr;
		if (!Status.bNeuralPlugin)
		{
			Status.NeuralLine = TEXT("NR: off - plugin missing");
		}
		else if (ReadCVar(TEXT("r.DLSS5.Enable")) == 0)
		{
			Status.NeuralLine = TEXT("NR: off [F10]");
		}
		else
		{
			Status.NeuralLine = NeuralReason(ReadCVar(TEXT("r.DLSS5.State")));
		}
	}
}

namespace VDSDLSS
{
	const FStatus& GetStatus()
	{
		static FStatus Status;
		const double Now = FPlatformTime::Seconds();
		if (Now >= NextRefreshSeconds)
		{
			NextRefreshSeconds = Now + 0.5;
			Refresh(Status);
		}
		return Status;
	}

	FString ToggleDLSS()
	{
		if (!HasClass(DLSSClass) && !HasClass(FrameGenClass))
		{
			return TEXT("DLSS: plugin missing");
		}

		const bool bTurnOn = ReadCVar(TEXT("r.NGX.DLSS.Enable")) == 0;
		// Only ask for frame generation where NVIDIA's plugin says it can run.
		const bool bFrameGen = bTurnOn && FLibraryCall(FrameGenClass, TEXT("QueryDLSSGSupport")).Return(1) == 0;
		const bool bReflex = bTurnOn && FLibraryCall(ReflexClass, TEXT("QueryReflexSupport")).Return(1) == 0;
		WriteCVar(TEXT("r.NGX.DLSS.Enable"), bTurnOn ? 1 : 0);
		WriteCVar(TEXT("r.Streamline.DLSSG.Enable"), bFrameGen ? 2 : 0);
		WriteCVar(TEXT("t.Streamline.Reflex.Enable"), bReflex ? 1 : 0);
		NextRefreshSeconds = 0.0;
		// Switching on does not mean it runs: report what is really active.
		return bTurnOn ? GetStatus().DLSSLine : FString(TEXT("DLSS switched off"));
	}

	FString ToggleNeuralRendering()
	{
		if (!IConsoleManager::Get().FindConsoleVariable(TEXT("r.DLSS5.State")))
		{
			return TEXT("NR: plugin missing");
		}

		const bool bTurnOn = ReadCVar(TEXT("r.DLSS5.Enable")) == 0;
		WriteCVar(TEXT("r.DLSS5.Enable"), bTurnOn ? 1 : 0);
		NextRefreshSeconds = 0.0;
		return bTurnOn ? TEXT("NR requested") : TEXT("NR off");
	}
}
