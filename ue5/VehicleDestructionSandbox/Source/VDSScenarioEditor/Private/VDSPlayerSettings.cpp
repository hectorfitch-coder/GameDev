// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#include "VDSPlayerSettings.h"
#include "VDSSpeedTest.h"
#include "Core/JobRules.h"
#include "ComponentRecreateRenderStateContext.h"
#include "Engine/Engine.h"
#include "Engine/GameEngine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameUserSettings.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformProperties.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderUtils.h"
#include "RHIGlobals.h"
#include "UnrealClient.h"
#include "UnrealEngine.h"

void UVDSPlayerSettings::GetLayoutChoice(int32 Layout, VDS::LayoutSettings& InOut) const
{
	const FString Key = FString::Printf(TEXT("%d="), Layout);
	for (const FString& Entry : LayoutChoices)
	{
		FString Speed, Vehicles;
		if (Entry.StartsWith(Key) && Entry.RightChop(Key.Len()).Split(TEXT(","), &Speed, &Vehicles))
		{
			InOut.SpeedKmh = FCString::Atof(*Speed);
			InOut.Vehicles = FCString::Atoi(*Vehicles);
			return;
		}
	}
}

void UVDSPlayerSettings::SetLayoutChoice(int32 Layout, const VDS::LayoutSettings& Choice)
{
	const FString Key = FString::Printf(TEXT("%d="), Layout);
	LayoutChoices.RemoveAll([&Key](const FString& Entry) { return Entry.StartsWith(Key); });
	const VDS::LayoutSettings Standard = VDS::GetStandardSettings(Layout);
	if (Choice.SpeedKmh != Standard.SpeedKmh || Choice.Vehicles != Standard.Vehicles)
	{
		LayoutChoices.Add(Key + FString::Printf(TEXT("%.0f,%d"), Choice.SpeedKmh, Choice.Vehicles));
	}
}

UVDSPlayerSettings* UVDSPlayerSettings::Get()
{
	static bool bLoaded = false;
	UVDSPlayerSettings* Settings = GetMutableDefault<UVDSPlayerSettings>();
	if (!bLoaded)
	{
		bLoaded = true;
		Settings->LoadConfig(nullptr, *GGameUserSettingsIni);
		if (Settings->GoreLevel < 0) Settings->GoreLevel = Settings->bGore ? 1 : 0;
		Settings->LoadKept();
	}
	return Settings;
}

namespace VDSKept
{
	FString GetPath()
	{
		return FPaths::Combine(FPlatformProcess::UserSettingsDir(), TEXT("PileupLab"), TEXT("progress.txt"));
	}

	FString GetKey(int32 Job)
	{
		const VDS::Job& Of = VDS::GetJob(Job);
		return FString::Printf(TEXT("%d:%d="), static_cast<int32>(Of.Mode), Of.Layout);
	}

	double Find(const TArray<FString>& Entries, const FString& Key)
	{
		const FString* Entry = Entries.FindByPredicate([&Key](const FString& Each) { return Each.StartsWith(Key); });
		return Entry ? FCString::Atod(*Entry->RightChop(Key.Len())) : 0.0;
	}

	void Put(TArray<FString>& Entries, const FString& Key, double Value)
	{
		Entries.RemoveAll([&Key](const FString& Each) { return Each.StartsWith(Key); });
		Entries.Add(Key + FString::Printf(TEXT("%.0f"), Value));
	}

	bool Read(VDS::Progress& Out)
	{
		FString Text;
		return FPaths::FileExists(GetPath()) && FFileHelper::LoadFileToString(Text, *GetPath()) && VDS::ReadProgress(TCHAR_TO_ANSI(*Text), Out);
	}
}

void UVDSPlayerSettings::LoadKept()
{
	VDS::Progress Kept;
	if (FApp::IsUnattended() || !VDSKept::Read(Kept)) return;
	for (int32 i = 0; i < VDS::JobCount; ++i)
	{
		const FString Key = VDSKept::GetKey(i);
		if (Kept.Best[i] > VDSKept::Find(BestScores, Key)) VDSKept::Put(BestScores, Key, Kept.Best[i]);
		const int32 Here = static_cast<int32>(VDSKept::Find(JobAims, Key));
		if ((Kept.Aims[i] & ~Here) != 0) VDSKept::Put(JobAims, Key, Here | Kept.Aims[i]);
	}
	if (!bGoreAsked && Kept.Gore >= 0)
	{
		GoreLevel = Kept.Gore;
		bGoreAsked = true;
		bCalmMenus = Kept.bCalmMenus;
	}
}

void UVDSPlayerSettings::SaveKept() const
{
	if (FApp::IsUnattended()) return;
	// Another copy of the game may have added to the file since it was read.
	VDS::Progress Kept;
	if (VDSKept::Read(Kept) && Kept.Rules > VDS::JobRulesVersion) return; // a newer game's
	for (int32 i = 0; i < VDS::JobCount; ++i)
	{
		const FString Key = VDSKept::GetKey(i);
		Kept.Best[i] = FMath::Max(Kept.Best[i], VDSKept::Find(BestScores, Key));
		Kept.Aims[i] |= static_cast<int32>(VDSKept::Find(JobAims, Key));
	}
	if (bGoreAsked && (bKeepChoices || Kept.Gore < 0))
	{
		Kept.Gore = GoreLevel;
		Kept.bCalmMenus = bCalmMenus;
	}
	FFileHelper::SaveStringToFile(FString(VDS::WriteProgress(Kept).c_str()), *VDSKept::GetPath());
}

const TCHAR* UVDSPlayerSettings::GetVolumeCVar(int32 Index)
{
	static const TCHAR* const Names[VolumeCount] = {
		TEXT("vds.VolumeMaster"), TEXT("vds.VolumeEffects"), TEXT("vds.VolumeMusic"), TEXT("vds.VolumeInterface") };
	return Names[FMath::Clamp(Index, 0, VolumeCount - 1)];
}

float& UVDSPlayerSettings::VolumeSetting(int32 Index)
{
	switch (Index)
	{
	case 1: return VolumeEffects;
	case 2: return VolumeMusic;
	case 3: return VolumeInterface;
	default: return VolumeMaster;
	}
}

void UVDSPlayerSettings::ApplyGameplayCvars() const
{
	// The speed test measures what the launcher set, not this player's saved choices.
	if (UVDSSpeedTestSubsystem::IsRequested()) return;
	if (bLookChosen)
	{
		auto Choose = [](const TCHAR* Name, float Value)
		{
			if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name)) CVar->Set(Value, ECVF_SetByGameSetting);
		};
		Choose(TEXT("vds.MotionBlur"), FMath::Clamp(MotionBlur, 0.0f, 1.0f));
		Choose(TEXT("vds.ColourGrade"), FMath::Clamp(ColourGrade, 0.0f, 1.0f));
		Choose(TEXT("vds.HDRISky"), bPhotographedSky ? 1.0f : 0.0f);
		Choose(TEXT("vds.Style"), bVibrantColours ? 1.0f : 0.0f);
		Choose(TEXT("vds.CrashStyle"), static_cast<float>(FMath::Clamp(CrashStyle, 0, 3)));
		Choose(TEXT("vds.UKMotorway"), bMotorwayRoad ? 1.0f : 0.0f);
		Choose(TEXT("vds.PlanarReflections"), static_cast<float>(FMath::Clamp(PuddleMirror, 0, 3)));
	}
	const float Volumes[VolumeCount] = { VolumeMaster, VolumeEffects, VolumeMusic, VolumeInterface };
	for (int32 i = 0; i < VolumeCount; ++i)
	{
		IConsoleVariable* Volume = IConsoleManager::Get().FindConsoleVariable(GetVolumeCVar(i));
		if (Volume && Volumes[i] >= 0.0f) Volume->Set(FMath::Min(Volumes[i], 1.0f), ECVF_SetByGameSetting);
	}
	IConsoleVariable* Gore = IConsoleManager::Get().FindConsoleVariable(TEXT("vds.Gore"));
	if (Gore && (bGoreAsked || bGameplayChosen))
	{
		Gore->Set(FMath::Clamp(GoreLevel, 0, 2), ECVF_SetByGameSetting);
	}
	if (!bGameplayChosen) return;
	if (IConsoleVariable* People = IConsoleManager::Get().FindConsoleVariable(TEXT("vds.RoadPeople")))
	{
		People->Set(FMath::Clamp(RoadPeople, 0, 2), ECVF_SetByGameSetting);
	}
}

namespace
{
	using FLevels = Scalability::FQualityLevels;

	const VDSGraphics::FGroup GroupTable[] = {
		{ &FLevels::ViewDistanceQuality, TEXT("ViewDistanceQuality"), TEXT("View distance"), TEXT("How far away objects are drawn") },
		{ &FLevels::ShadowQuality, TEXT("ShadowQuality"), TEXT("Shadows"), TEXT("Shadow detail and softness, and beams of light in fog") },
		{ &FLevels::GlobalIlluminationQuality, TEXT("GlobalIlluminationQuality"), TEXT("Global illumination"), TEXT("Bounced light") },
		{ &FLevels::ReflectionQuality, TEXT("ReflectionQuality"), TEXT("Reflections"), TEXT("Reflections on paint, glass and wet road") },
		{ &FLevels::AntiAliasingQuality, TEXT("AntiAliasingQuality"), TEXT("Anti-aliasing"), TEXT("Smooths jagged edges") },
		{ &FLevels::TextureQuality, TEXT("TextureQuality"), TEXT("Textures"), TEXT("Sharpness of every surface and of the photographed sky") },
		{ &FLevels::EffectsQuality, TEXT("EffectsQuality"), TEXT("Effects"), TEXT("Sparks, smoke, rain, puddles, skin, surface detail and clouds") },
		{ &FLevels::PostProcessQuality, TEXT("PostProcessQuality"), TEXT("Post-processing"), TEXT("Motion blur, bloom, sun shafts and contact shading") },
		{ &FLevels::ShadingQuality, TEXT("ShadingQuality"), TEXT("Shading"), TEXT("Small effect: hair and brushed metal") },
		{ &FLevels::FoliageQuality, TEXT("FoliageQuality"), nullptr, nullptr },
		{ &FLevels::LandscapeQuality, TEXT("LandscapeQuality"), nullptr, nullptr },
	};

	// Cvars the project and the Windows device profile set above scalability priority,
	// so a quality level alone does not move them.
	struct FOverride
	{
		int32 FLevels::* Level;
		const TCHAR* Group;
		const TCHAR* CVar;
	};
	const FOverride Overrides[] = {
		{ &FLevels::ShadowQuality, TEXT("ShadowQuality"), TEXT("r.VolumetricFog") },
		{ &FLevels::ShadowQuality, TEXT("ShadowQuality"), TEXT("r.VolumetricFog.GridPixelSize") },
		{ &FLevels::ShadowQuality, TEXT("ShadowQuality"), TEXT("r.VolumetricFog.GridSizeZ") },
		{ &FLevels::TextureQuality, TEXT("TextureQuality"), TEXT("r.MaxAnisotropy") },
		{ &FLevels::TextureQuality, TEXT("TextureQuality"), TEXT("r.VT.MaxAnisotropy") },
		{ &FLevels::TextureQuality, TEXT("TextureQuality"), TEXT("r.Streaming.PoolSize") },
		{ &FLevels::EffectsQuality, TEXT("EffectsQuality"), TEXT("r.VolumetricCloud") },
	};
	constexpr int32 EpicLevel = 3;
	constexpr int32 NumLevels = 5;

	struct FBaseline
	{
		VDSGraphics::FState State;
		int32 OverrideValues[UE_ARRAY_COUNT(Overrides)] = {};
		int32 PoolSizeCeiling = 0; // set when a launch script chose the pool size
		int32 AntiAliasingMethod = -1; // set when a launch script chose it
	};
	// TOptional: FQualityLevels must not be constructed during static initialisation.
	TOptional<FBaseline> Baseline;

	/** What BeforeFirstFrame changed, and the values to put back. */
	TArray<TPair<IConsoleVariable*, FString>> FirstFrameValues;

	bool bDisplayPending = false;
	bool bPendingIsReset = false;
	FIntPoint PreviousResolution;
	EWindowMode::Type PreviousWindowMode = EWindowMode::Windowed;

	IConsoleVariable* FindCVar(const TCHAR* Name)
	{
		return IConsoleManager::Get().FindConsoleVariable(Name);
	}

	/** True when a console command or -ExecCmds set it, which is what the launch scripts do. */
	bool SetFromConsole(const IConsoleVariable* CVar)
	{
		return CVar && (static_cast<uint32>(CVar->GetFlags()) & static_cast<uint32>(ECVF_SetByMask)) == static_cast<uint32>(ECVF_SetByConsole);
	}

	/** The level the low-spec launcher uses. */
	int32 GetLowLevel(const VDSGraphics::FGroup& Group)
	{
		const bool bCostly = Group.Level == &FLevels::ShadowQuality || Group.Level == &FLevels::AntiAliasingQuality
			|| Group.Level == &FLevels::EffectsQuality || Group.Level == &FLevels::PostProcessQuality;
		return bCostly ? 0 : 1;
	}

	/** TAA at the two lowest levels. The project's default, TSR, took most of each frame on a laptop's graphics chip. */
	void ApplyAntiAliasingMethod(int32 Level)
	{
		IConsoleVariable* Method = FindCVar(TEXT("r.AntiAliasingMethod"));
		if (!Method || !Baseline.IsSet()) return;
		constexpr int32 TAA = 2;
		int32 Value = TAA;
		if (Level == Baseline->State.Levels.AntiAliasingQuality && Baseline->AntiAliasingMethod >= 0)
		{
			Value = Baseline->AntiAliasingMethod;
		}
		else if (Level >= 2)
		{
			Value = 4;
			GConfig->GetInt(TEXT("/Script/Engine.RendererSettings"), TEXT("r.AntiAliasingMethod"), Value, GEngineIni);
		}
		Method->Set(Value, ECVF_SetByConsole);
	}

	void ApplyQuality(const VDSGraphics::FState& State)
	{
		// One render state rebuild for the whole batch.
		FGlobalComponentRecreateRenderStateContext Context;

		FLevels Levels = State.Levels;
		Levels.ResolutionQuality = State.ScreenPercentage;
		// Forced: keeps the priority a launch script used, where a normal set would be ignored.
		Scalability::SetQualityLevels(Levels, true);

		for (int32 i = 0; Baseline.IsSet() && i < UE_ARRAY_COUNT(Overrides); ++i)
		{
			const FOverride& Override = Overrides[i];
			IConsoleVariable* CVar = FindCVar(Override.CVar);
			if (!CVar) continue;

			const int32 Level = Levels.*Override.Level;
			int32 Value = Baseline->OverrideValues[i];
			// At the launch level, put the launch value back.
			if (Level != Baseline->State.Levels.*Override.Level)
			{
				const bool bFromIni = Level < EpicLevel && GConfig->GetInt(
					*Scalability::GetScalabilitySectionString(Override.Group, Level, NumLevels), Override.CVar, Value, GScalabilityIni);
				if (!bFromIni)
				{
					GConfig->GetInt(TEXT("/Script/Engine.RendererSettings"), Override.CVar, Value, GEngineIni);
				}
				if (Baseline->PoolSizeCeiling > 0 && FCString::Strcmp(Override.CVar, TEXT("r.Streaming.PoolSize")) == 0)
				{
					Value = FMath::Min(Value, Baseline->PoolSizeCeiling);
				}
			}
			CVar->Set(Value, ECVF_SetByConsole);
		}
		ApplyAntiAliasingMethod(Levels.AntiAliasingQuality);

		if (IConsoleVariable* ScreenPercentage = FindCVar(TEXT("r.ScreenPercentage")))
		{
			ScreenPercentage->Set(State.ScreenPercentage, ECVF_SetByConsole);
		}
		if (VDSGraphics::SupportsRayTracing())
		{
			if (IConsoleVariable* RayTracing = FindCVar(TEXT("r.Lumen.HardwareRayTracing")))
			{
				RayTracing->Set(State.bRayTracing ? 1 : 0, ECVF_SetByConsole);
			}
		}
	}

	void PushUserSettings(const VDSGraphics::FState& State)
	{
		if (UGameUserSettings* User = UGameUserSettings::GetGameUserSettings())
		{
			// Match the live levels so ApplyNonResolutionSettings leaves quality alone.
			User->ScalabilityQuality = Scalability::GetQualityLevels();
			User->SetVSyncEnabled(State.bVSync);
			User->SetFrameRateLimit(State.FrameLimit);
			User->ApplyNonResolutionSettings();
		}
	}

	void StoreQuality(const VDSGraphics::FState& State)
	{
		UVDSPlayerSettings* Settings = UVDSPlayerSettings::Get();
		Settings->QualityLevels.Reset();
		for (const VDSGraphics::FGroup& Group : GroupTable)
		{
			Settings->QualityLevels.Add(State.Levels.*Group.Level);
		}
		Settings->ScreenPercentage = State.ScreenPercentage;
		Settings->bVSync = State.bVSync;
		Settings->FrameLimit = State.FrameLimit;
		Settings->bRayTracing = State.bRayTracing;
		Settings->bGraphicsChosen = true;
	}

	bool SameQuality(const VDSGraphics::FState& A, const VDSGraphics::FState& B)
	{
		for (const VDSGraphics::FGroup& Group : GroupTable)
		{
			if (A.Levels.*Group.Level != B.Levels.*Group.Level) return false;
		}
		return FMath::IsNearlyEqual(A.ScreenPercentage, B.ScreenPercentage, 0.5f) && A.bRayTracing == B.bRayTracing;
	}

	bool SameWindow(const VDSGraphics::FState& A, const VDSGraphics::FState& B)
	{
		// Borderless is always the desktop size.
		return A.WindowMode == B.WindowMode && (A.WindowMode == EWindowMode::WindowedFullscreen || A.Resolution == B.Resolution);
	}

	void SetWindow(UGameUserSettings* User, FIntPoint Resolution, EWindowMode::Type Mode)
	{
		User->SetFullscreenMode(Mode);
		User->SetScreenResolution(Resolution);
		// false: -ResX/-Windowed from a launch script must not override the player's choice.
		User->ApplyResolutionSettings(false);
	}

	void RestorePreviousWindow(bool bApply)
	{
		if (!bDisplayPending) return;
		bDisplayPending = false;
		if (UGameUserSettings* User = UGameUserSettings::GetGameUserSettings())
		{
			// Our own snapshot: in a window the engine confirms any new size by itself,
			// so RevertVideoMode() could "revert" to the mode being tried.
			if (bApply)
			{
				SetWindow(User, PreviousResolution, PreviousWindowMode);
			}
			else
			{
				User->SetFullscreenMode(PreviousWindowMode);
				User->SetScreenResolution(PreviousResolution);
			}
			User->ConfirmVideoMode();
		}
		VDSGraphics::Save();
	}

	void HandleEnginePreExit()
	{
		// Quit during the countdown: the engine has just saved the unconfirmed mode.
		RestorePreviousWindow(false);
	}

	/** The player's own choices were loaded before the launch values could be noted, so these go back to the game's defaults. */
	void ResetLook(UVDSPlayerSettings& Settings)
	{
		for (const TCHAR* Name : { TEXT("vds.MotionBlur"), TEXT("vds.ColourGrade"), TEXT("vds.HDRISky"), TEXT("vds.Style"), TEXT("vds.CrashStyle"), TEXT("vds.UKMotorway"), TEXT("vds.PlanarReflections") })
		{
			if (IConsoleVariable* CVar = FindCVar(Name)) CVar->Set(*CVar->GetDefaultValue(), ECVF_SetByConsole);
		}
		Settings.bLookChosen = false; // the saved values are ignored from here on
	}

	void CaptureBaseline()
	{
		if (Baseline.IsSet()) return;
		FBaseline Captured;
		const VDSGraphics::FState Live = VDSGraphics::Read();
		Captured.State = Live;

		// Groups a launch script set keep that value. The others are the engine default, not
		// what was loaded, which may be the player's own earlier choice.
		const FLevels Defaults;
		for (const VDSGraphics::FGroup& Group : GroupTable)
		{
			if (!SetFromConsole(FindCVar(*FString::Printf(TEXT("sg.%s"), Group.Name))))
			{
				Captured.State.Levels.*Group.Level = Defaults.*Group.Level;
			}
		}
		IConsoleVariable* ScreenPercentage = FindCVar(TEXT("r.ScreenPercentage"));
		if (ScreenPercentage && !SetFromConsole(ScreenPercentage))
		{
			Captured.State.ScreenPercentage = FCString::Atof(*ScreenPercentage->GetDefaultValue());
		}
		if (!SetFromConsole(FindCVar(TEXT("r.VSync")))) Captured.State.bVSync = false;
		if (!SetFromConsole(FindCVar(TEXT("t.MaxFPS")))) Captured.State.FrameLimit = 0.0f;

		for (int32 i = 0; i < UE_ARRAY_COUNT(Overrides); ++i)
		{
			if (const IConsoleVariable* CVar = FindCVar(Overrides[i].CVar))
			{
				Captured.OverrideValues[i] = CVar->GetInt();
			}
		}
		if (const IConsoleVariable* Pool = FindCVar(TEXT("r.Streaming.PoolSize")))
		{
			if (SetFromConsole(Pool)) Captured.PoolSizeCeiling = Pool->GetInt();
		}
		if (const IConsoleVariable* Method = FindCVar(TEXT("r.AntiAliasingMethod")))
		{
			if (SetFromConsole(Method)) Captured.AntiAliasingMethod = Method->GetInt();
		}

		// The window a fresh install would open with these command-line arguments.
		if (const UGameUserSettings* User = UGameUserSettings::GetGameUserSettings())
		{
			int32 Width = User->GetDesktopResolution().X;
			int32 Height = User->GetDesktopResolution().Y;
			EWindowMode::Type Mode = UGameUserSettings::GetDefaultWindowMode();
			UGameEngine::ConditionallyOverrideSettings(Width, Height, Mode);
			if (Width > 0 && Height > 0)
			{
				Captured.State.Resolution = FIntPoint(Width, Height);
				Captured.State.WindowMode = Mode;
			}
		}
		Baseline = Captured;
	}

	/**
	 * Lower defaults for graphics without ray tracing, where the engine's default, Epic, is too heavy. They are the
	 * low-spec launcher's levels. What a launch script set stays as it is.
	 */
	void LowerDefaults()
	{
		if (GIsEditor || GRHISupportsRayTracing) return;
		FBaseline Lowered = *Baseline;
		for (const VDSGraphics::FGroup& Group : GroupTable)
		{
			if (!SetFromConsole(FindCVar(*FString::Printf(TEXT("sg.%s"), Group.Name))))
			{
				Lowered.State.Levels.*Group.Level = GetLowLevel(Group);
			}
		}
		if (!SetFromConsole(FindCVar(TEXT("r.ScreenPercentage")))) Lowered.State.ScreenPercentage = 75.0f;

		bool bFromScript[UE_ARRAY_COUNT(Overrides)];
		for (int32 i = 0; i < UE_ARRAY_COUNT(Overrides); ++i)
		{
			bFromScript[i] = SetFromConsole(FindCVar(Overrides[i].CVar));
		}
		// Applied while the old baseline is in place, so that the overrides take the values of the new levels.
		ApplyQuality(Lowered.State);
		for (int32 i = 0; i < UE_ARRAY_COUNT(Overrides); ++i)
		{
			IConsoleVariable* CVar = FindCVar(Overrides[i].CVar);
			if (!CVar) continue;
			if (bFromScript[i]) CVar->Set(Baseline->OverrideValues[i], ECVF_SetByConsole);
			Lowered.OverrideValues[i] = CVar->GetInt();
		}
		Baseline = Lowered;
	}

	/**
	 * Textures in use load in full and stay, in place of streaming their detail in and out. On a laptop without ray
	 * tracing, streaming let go of over 1 GB during the first crash and held one frame for 170 to 250 ms. This ignores
	 * r.Streaming.PoolSize, so cards with ray tracing, which run much higher settings, keep streaming until measured.
	 * In DX11 no card has ray tracing, so there it is on for all of them.
	 */
	void LoadUsedTexturesFully()
	{
		if (GIsEditor || GRHISupportsRayTracing) return;
		IConsoleVariable* CVar = FindCVar(TEXT("r.Streaming.FullyLoadUsedTextures"));
		if (CVar && !SetFromConsole(CVar)) CVar->Set(1, ECVF_SetByGameSetting); // an ini, a device profile or -dpcvars wins
		UE_LOG(LogTemp, Log, TEXT("VDS: used textures load in full: %d"), CVar ? CVar->GetInt() : -1);
	}
}

namespace VDSGraphics
{
	TConstArrayView<FGroup> Groups()
	{
		return MakeArrayView(GroupTable);
	}

	bool CanChangeWindow()
	{
		// Not in the editor, not on the offscreen Pixel Streaming host, not on fixed-resolution platforms.
		return !GIsEditor && !FPlatformProperties::HasFixedResolution()
			&& FSlateApplication::IsInitialized() && !FSlateApplication::Get().IsRenderingOffScreen();
	}

	bool SupportsRayTracing()
	{
		return GRHISupportsRayTracing && IsRayTracingEnabled();
	}

	FState Read()
	{
		FState State;
		State.Levels = Scalability::GetQualityLevels();
		if (const IConsoleVariable* CVar = FindCVar(TEXT("r.ScreenPercentage"))) State.ScreenPercentage = CVar->GetFloat();
		State.Levels.ResolutionQuality = State.ScreenPercentage;
		if (const IConsoleVariable* CVar = FindCVar(TEXT("r.VSync"))) State.bVSync = CVar->GetInt() != 0;
		if (GEngine) State.FrameLimit = GEngine->GetMaxFPS();
		if (const IConsoleVariable* CVar = FindCVar(TEXT("r.Lumen.HardwareRayTracing"))) State.bRayTracing = CVar->GetInt() != 0;
		State.Resolution = FIntPoint(GSystemResolution.ResX, GSystemResolution.ResY);
		State.WindowMode = GSystemResolution.WindowMode;
		if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
		{
			State.WindowMode = GEngine->GameViewport->Viewport->GetWindowMode();
		}
		return State;
	}

	bool SameSettings(const FState& A, const FState& B)
	{
		return SameQuality(A, B) && SameWindow(A, B) && A.bVSync == B.bVSync && FMath::IsNearlyEqual(A.FrameLimit, B.FrameLimit, 0.5f);
	}

	void BeforeFirstFrame()
	{
		if (Baseline.IsSet() || FirstFrameValues.Num() > 0 || GIsEditor || GRHISupportsRayTracing) return;
		const auto Lower = [](const FString& Name, const TCHAR* Value)
		{
			IConsoleVariable* CVar = FindCVar(*Name);
			if (CVar && !SetFromConsole(CVar))
			{
				FirstFrameValues.Emplace(CVar, CVar->GetString());
				CVar->Set(Value, ECVF_SetByCode); // below the priority of -ExecCmds, which has not run yet
			}
		};
		for (const FGroup& Group : GroupTable)
		{
			Lower(FString::Printf(TEXT("sg.%s"), Group.Name), *FString::FromInt(GetLowLevel(Group)));
		}
		Lower(TEXT("r.VolumetricFog"), TEXT("0"));
		Lower(TEXT("r.VolumetricCloud"), TEXT("0"));
		Lower(TEXT("r.AntiAliasingMethod"), TEXT("2"));
		Lower(TEXT("r.ScreenPercentage"), TEXT("75"));
	}

	void StartUp(bool bShowcase)
	{
		for (const TPair<IConsoleVariable*, FString>& Changed : FirstFrameValues)
		{
			if (!SetFromConsole(Changed.Key)) Changed.Key->Set(*Changed.Value, ECVF_SetByCode);
		}
		FirstFrameValues.Reset();

		const bool bFirst = !Baseline.IsSet();
		CaptureBaseline();
		// Test runs keep the engine's defaults, so that their figures stay comparable.
		if (bFirst && !bShowcase && !UVDSSpeedTestSubsystem::IsRequested())
		{
			LowerDefaults();
		}
		if (bFirst) LoadUsedTexturesFully(); // in test runs too: they measure what players get
		ApplyAntiAliasingMethod(Read().Levels.AntiAliasingQuality);
		static bool bPreExitBound = false;
		if (!bPreExitBound)
		{
			bPreExitBound = true;
			FCoreDelegates::OnEnginePreExit.AddStatic(&HandleEnginePreExit);
		}

		UVDSPlayerSettings* Settings = UVDSPlayerSettings::Get();
		if (bShowcase || UVDSSpeedTestSubsystem::IsRequested())
		{
			Settings->bShowFps = false; // in memory only: a showcase run never saves
			// Screenshots stay comparable: the engine has already loaded the levels of the last run.
			if (!GIsEditor || Settings->bGraphicsChosen)
			{
				ApplyQuality(Baseline->State);
			}
			return;
		}

		if (Settings->bGraphicsChosen && Settings->QualityLevels.Num() == UE_ARRAY_COUNT(GroupTable))
		{
			FState Saved = Read();
			for (int32 i = 0; i < UE_ARRAY_COUNT(GroupTable); ++i)
			{
				Saved.Levels.*GroupTable[i].Level = Settings->QualityLevels[i];
			}
			Saved.ScreenPercentage = Settings->ScreenPercentage;
			Saved.bVSync = Settings->bVSync;
			Saved.FrameLimit = Settings->FrameLimit;
			Saved.bRayTracing = Settings->bRayTracing;
			ApplyQuality(Saved);
			PushUserSettings(Saved);
		}

		UGameUserSettings* User = UGameUserSettings::GetGameUserSettings();
		if (User && Settings->bWindowChosen && CanChangeWindow() && Settings->ResolutionX > 0 && Settings->ResolutionY > 0)
		{
			FState Wanted = Read();
			const FState Live = Wanted;
			Wanted.Resolution = FIntPoint(Settings->ResolutionX, Settings->ResolutionY);
			Wanted.WindowMode = EWindowMode::ConvertIntToWindowMode(Settings->WindowMode);
			if (!SameWindow(Wanted, Live))
			{
				// Confirmed when it was chosen, so no countdown.
				SetWindow(User, Wanted.Resolution, Wanted.WindowMode);
				User->ConfirmVideoMode();
			}
		}
	}

	bool Apply(const FState& Draft)
	{
		const FState Live = Read();
		const bool bQualityChanged = !SameQuality(Draft, Live);
		if (bQualityChanged)
		{
			ApplyQuality(Draft);
		}
		PushUserSettings(Draft);
		if (bQualityChanged || UVDSPlayerSettings::Get()->bGraphicsChosen)
		{
			StoreQuality(Draft);
		}

		UGameUserSettings* User = UGameUserSettings::GetGameUserSettings();
		if (User && CanChangeWindow() && !SameWindow(Draft, Live))
		{
			PreviousResolution = Live.Resolution;
			PreviousWindowMode = Live.WindowMode;
			bDisplayPending = true;
			bPendingIsReset = false;
			SetWindow(User, Draft.Resolution, Draft.WindowMode);
			// Ours only: GameUserSettings must not be saved until the player confirms.
			UVDSPlayerSettings::Get()->SaveConfig(CPF_Config, *GGameUserSettingsIni);
			return true;
		}
		Save();
		return false;
	}

	bool ResetToDefaults(FState& OutTarget)
	{
		OutTarget = Read();
		if (!Baseline.IsSet()) return false;
		FState Target = Baseline->State;
		if (!CanChangeWindow())
		{
			const FState Live = Read();
			Target.Resolution = Live.Resolution;
			Target.WindowMode = Live.WindowMode;
		}
		const bool bNeedsConfirm = Apply(Target);
		OutTarget = Target;

		UVDSPlayerSettings* Settings = UVDSPlayerSettings::Get();
		Settings->bGraphicsChosen = false;
		Settings->bShowFps = false;
		ResetLook(*Settings);
		if (bNeedsConfirm)
		{
			bPendingIsReset = true; // The saved window is forgotten only if the new one is kept.
			Settings->SaveConfig(CPF_Config, *GGameUserSettingsIni);
		}
		else
		{
			Settings->bWindowChosen = false;
			Save();
		}
		return bNeedsConfirm;
	}

	void KeepDisplay()
	{
		if (!bDisplayPending) return;
		bDisplayPending = false;
		UVDSPlayerSettings* Settings = UVDSPlayerSettings::Get();
		if (UGameUserSettings* User = UGameUserSettings::GetGameUserSettings())
		{
			User->ConfirmVideoMode();
			Settings->bWindowChosen = !bPendingIsReset;
			Settings->ResolutionX = User->GetScreenResolution().X;
			Settings->ResolutionY = User->GetScreenResolution().Y;
			Settings->WindowMode = static_cast<int32>(User->GetFullscreenMode());
		}
		Save();
	}

	void RevertDisplay()
	{
		RestorePreviousWindow(true);
	}

	void Save()
	{
		UVDSPlayerSettings* Settings = UVDSPlayerSettings::Get();
		if (!bDisplayPending)
		{
			// Also keeps the ini's version number current; without it the engine discards the file.
			if (UGameUserSettings* User = UGameUserSettings::GetGameUserSettings())
			{
				User->SaveSettings();
			}
		}
		Settings->SaveConfig(CPF_Config, *GGameUserSettingsIni);
		Settings->SaveKept();
	}
}
