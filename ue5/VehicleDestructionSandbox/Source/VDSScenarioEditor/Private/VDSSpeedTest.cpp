// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#include "VDSSpeedTest.h"
#include "VDSCrashProp.h"
#include "VDSCrashSkip.h"
#include "VDSDebrisPiece.h"
#include "VDSDestructibleVehicle.h"
#include "VDSHighwayArena.h"
#include "VDSSandboxGameMode.h"
#include "VDSSandboxPlayerController.h"
#include "VDSScoringSubsystem.h"
#include "VDSSettledMeshComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "ContentStreaming.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/StreamableRenderAsset.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "RenderTimer.h"
#include "RenderUtils.h"
#include "RHIGlobals.h"
#include "RHIStats.h"
#include "ShaderPipelineCache.h"
#include "UnrealClient.h"
#include "UnrealEngine.h"
#include "UObject/UObjectIterator.h"

namespace
{
	struct FSpeedTestRow
	{
		const TCHAR* Name;
		const TCHAR* Commands;  // "cvar value; cvar value", put back afterwards
		bool bRebuild = false;  // the cars must be made again to feel it
		bool bCloseUp = false;  // also takes a picture of one car and its driver from close by
	};

	#define VDS_SHADOWS_HIGH "sg.ShadowQuality 2; r.VolumetricFog.GridPixelSize 16; r.VolumetricFog.GridSizeZ 64"

	// The first two rows use the launcher's own settings. The rest start from Maximum, so that each saving is measured
	// on its own whatever the launcher asks for. Every row but the first is without frame generation: the numbers are
	// frames the game really made.
	const TCHAR* const NoFrameGeneration = TEXT("r.Streamline.DLSSG.Enable 0; r.VSync 0; t.MaxFPS 0");
	const TCHAR* const Maximum = TEXT("sg.ViewDistanceQuality 3; sg.GlobalIlluminationQuality 3; sg.ReflectionQuality 3; sg.ShadowQuality 3; r.VolumetricFog.GridPixelSize 8; "
		"r.VolumetricFog.GridSizeZ 128; sg.EffectsQuality 3; sg.PostProcessQuality 3; r.ScreenPercentage 67");
	constexpr int32 FirstMaximumRow = 2;

	const FSpeedTestRow TestRows[] = {
		{ TEXT("As launched"),                        TEXT("r.VSync 0; t.MaxFPS 0") },
		{ TEXT("As launched, no frame generation"),   TEXT("") },
		{ TEXT("Maximum"),                            TEXT(""), false, true },
		{ TEXT("Global illumination High"),           TEXT("sg.GlobalIlluminationQuality 2") },
		{ TEXT("Reflections High"),                   TEXT("sg.ReflectionQuality 2") },
		{ TEXT("Shadows and fog High"),               TEXT(VDS_SHADOWS_HIGH) },
		{ TEXT("Effects High"),                       TEXT("sg.EffectsQuality 2") },
		{ TEXT("Post-processing High"),               TEXT("sg.PostProcessQuality 2") },
		{ TEXT("Computed sky and clouds"),            TEXT("vds.HDRISky 0") },
		{ TEXT("No fog volume"),                      TEXT("r.VolumetricFog 0") },
		{ TEXT("Lumen without ray tracing hardware"), TEXT("r.Lumen.HardwareRayTracing 0") },
		{ TEXT("MegaLights on"),                      TEXT("r.MegaLights.Allowed 1; r.MegaLights.EnableForProject 1") },
		{ TEXT("Far objects not ray traced"),         TEXT("r.RayTracing.Culling.Radius 10000; r.RayTracing.Culling.Angle 2") },
		{ TEXT("Real-time sky capture off"),          TEXT("r.SkyLight.RealTimeReflectionCapture 0") },
		{ TEXT("Half resolution before upscaling"),   TEXT("r.ScreenPercentage 50") },
		{ TEXT("Every car its own mesh"),             TEXT("vds.IntactMeshes 0; vds.TrimTraffic 0; vds.SettledMeshes 0"), true, true },
		{ TEXT("Maximum again"),                      TEXT(""), true },
		{ TEXT("View distance Medium"),               TEXT("sg.ViewDistanceQuality 1"), true },
		{ TEXT("No DLSS (TSR instead)"),              TEXT("r.NGX.DLSS.Enable 0; r.AntiAliasingMethod 4") },
		{ TEXT("No DLSS, and TAA instead of TSR"),    TEXT("r.NGX.DLSS.Enable 0; r.AntiAliasingMethod 2") },
		// Not settings for players: each hides one kind of object, to show what it costs. 2 is "not forced".
		// The kinds overlap, so the savings don't add up: the instanced and static rows hide Nanite meshes of their kind too.
		{ TEXT("Hidden: Nanite meshes"),              TEXT("ShowFlag.NaniteMeshes 0") },
		{ TEXT("Hidden: instanced meshes"),           TEXT("ShowFlag.InstancedStaticMeshes 0") },
		{ TEXT("Hidden: static and instanced"),       TEXT("ShowFlag.StaticMeshes 0") },
		{ TEXT("Hidden: people's bodies and clothes"), TEXT("ShowFlag.SkeletalMeshes 0") },
		// The look of the world. Compare each old look with the new one before it, and each rain row with "Rain without the
		// puddle mirror". The old look still has the new surface materials and headlights, so these rows leave out what
		// those cost: for that, compare with a build from before them.
		{ TEXT("New look, golden hour"),              TEXT("vds.ForceTime 1; vds.ForceWeather 0"), false, true },
		{ TEXT("Old look, golden hour"),              TEXT("vds.ForceTime 1; vds.ForceWeather 0; vds.Look 0"), false, true },
		{ TEXT("New look, noon"),                     TEXT("vds.ForceTime 0; vds.ForceWeather 0"), false, true },
		{ TEXT("Old look, noon"),                     TEXT("vds.ForceTime 0; vds.ForceWeather 0; vds.Look 0"), false, true },
		{ TEXT("New look, dusk"),                     TEXT("vds.ForceTime 2; vds.ForceWeather 0"), false, true },
		{ TEXT("Old look, dusk"),                     TEXT("vds.ForceTime 2; vds.ForceWeather 0; vds.Look 0"), false, true },
		{ TEXT("New look, midnight"),                 TEXT("vds.ForceTime 3; vds.ForceWeather 0"), false, true },
		{ TEXT("Old look, midnight"),                 TEXT("vds.ForceTime 3; vds.ForceWeather 0; vds.Look 0"), false, true },
		{ TEXT("Rain with the puddle mirror"),        TEXT("vds.ForceTime 2; vds.ForceWeather 2; vds.PlanarReflections 3"), false, true },
		{ TEXT("Rain without the puddle mirror"),     TEXT("vds.ForceTime 2; vds.ForceWeather 2; vds.PlanarReflections 0"), false, true },
		{ TEXT("Rain, old look"),                     TEXT("vds.ForceTime 2; vds.ForceWeather 2; vds.Look 0"), false, true },
		{ TEXT("Rain, puddle mirror Medium"),         TEXT("vds.ForceTime 2; vds.ForceWeather 2; vds.PlanarReflections 2"), false, true },
		{ TEXT("Rain, puddle mirror Low"),            TEXT("vds.ForceTime 2; vds.ForceWeather 2; vds.PlanarReflections 1"), false, true },
		// Each level of the three settings that the effects follow.
		{ TEXT("Rain, effects High"),                 TEXT("vds.ForceTime 2; vds.ForceWeather 2; sg.EffectsQuality 2; sg.PostProcessQuality 2; sg.ShadowQuality 2; r.VolumetricFog 1; r.VolumetricFog.GridPixelSize 16; r.VolumetricFog.GridSizeZ 64"), false, true },
		{ TEXT("Rain, effects Medium"),               TEXT("vds.ForceTime 2; vds.ForceWeather 2; sg.EffectsQuality 1; sg.PostProcessQuality 1; sg.ShadowQuality 1; r.VolumetricFog 0"), false, true },
		{ TEXT("Rain, effects Low"),                  TEXT("vds.ForceTime 2; vds.ForceWeather 2; sg.EffectsQuality 0; sg.PostProcessQuality 0; sg.ShadowQuality 0; r.VolumetricFog 0"), false, true },
		// Compare the rest with this row.
		{ TEXT("Maximum, third time"),                TEXT(""), true },
		// The next two show what settled meshes save: on the road alone, and with every car like a wreck at rest.
		{ TEXT("Road and parts drawn the old way"),   TEXT("vds.SettledMeshes 0") },
		{ TEXT("Every car its own mesh, settled"),    TEXT("vds.IntactMeshes 0; vds.TrimTraffic 0"), true, true },
		{ TEXT("Cinematic in everything"),            TEXT("sg.ViewDistanceQuality 4; sg.GlobalIlluminationQuality 4; sg.ReflectionQuality 4; sg.ShadowQuality 4; sg.EffectsQuality 4; sg.PostProcessQuality 4"), true },
		{ TEXT("Cinematic view distance"),            TEXT("sg.ViewDistanceQuality 4") },
		{ TEXT("Cinematic global illumination"),      TEXT("sg.GlobalIlluminationQuality 4") },
		{ TEXT("Cinematic reflections"),              TEXT("sg.ReflectionQuality 4") },
		{ TEXT("Cinematic shadows"),                  TEXT("sg.ShadowQuality 4") },
		{ TEXT("Cinematic effects"),                  TEXT("sg.EffectsQuality 4") },
		{ TEXT("Cinematic post-processing"),          TEXT("sg.PostProcessQuality 4") },
		// Unreal's own Cinematic in the two settings that cost most, as in test 5. DefaultScalability.ini has our values. Keep
		// it after the other Cinematic rows: once set by name, these no longer follow the quality level.
		{ TEXT("Cinematic for films, view and light"), TEXT("r.ViewDistanceScale 10; r.Lumen.ScreenProbeGather.DownsampleFactor 8; r.Lumen.ScreenProbeGather.TracingOctahedronResolution 16") },
		// Against "Every car its own mesh, settled": what casting shadows in one piece saves. Run the two
		// next to each other, more than once (-VDSSpeedTestRows=42,51).
		{ TEXT("Settled, a shadow for each part"),    TEXT("vds.IntactMeshes 0; vds.TrimTraffic 0; vds.SettledMeshes 2"), true },
		// Against "Maximum, third time", without Nanite: what the simpler meshes for distance save (-VDSSpeedTestRows=40,52).
		{ TEXT("Cars in full detail far away"),       TEXT("vds.CarDistanceLevels 0"), true },
		// Last, so that the rows above keep their numbers. Compare with the new look at the same time of day.
		// The traffic keeps the paint it was given: for a picture of that too, start the game with vds.Style 0.
		{ TEXT("Natural colours, golden hour"),       TEXT("vds.ForceTime 1; vds.ForceWeather 0; vds.Style 0"), false, true },
		{ TEXT("Natural colours, noon"),              TEXT("vds.ForceTime 0; vds.ForceWeather 0; vds.Style 0"), false, true },
	};

	constexpr double SettleSeconds = 2.5;
	constexpr double FirstSettleSeconds = 10.0; // textures and shaders of the 30 cars, or the sky's light and the exposure after a change of time
	constexpr double OwnMeshSettleSeconds = 7.0; // the 30 cars settle one at a time
	constexpr double ShaderWaitSeconds = 180.0;
	constexpr double MeasureSeconds = 5.0;
	constexpr double CrashSeconds = 12.0;
	constexpr double MaxTestSeconds = 1800.0; // about fifteen minutes is normal
	constexpr int32 MinSamples = 20;       // for slow PCs, where five seconds hold few frames
	constexpr int32 MinSettleFrames = 15;
	constexpr float CrashSpeedCmS = 3300.0f; // 119 km/h
	constexpr float FilmFromCm = 1500.0f;
	constexpr int32 FilmFramesAfterHit = 20;
	constexpr int32 FilmEveryFrames = 3;
	constexpr double RehitRunUpCm = 1500.0;

	constexpr float SideCrashSpeedCmS = 1900.0f; // 68 km/h, hard enough for a number

	/** -VDSSpeedTestStyles=0,1,0 repeats the crash once for each vds.CrashStyle. With -VDSSpeedTestShot it takes pictures of each.
	 * -VDSSpeedTestView=driver sees it from the driver's seat, fire does too and sets the engine alight at the hit, and side
	 * slides the car into the others door first. */
	struct FStyleCrashes
	{
		TArray<int32> Styles;
		bool bDriver = false;
		bool bFire = false;
		bool bSide = false;
		FVector Way = FVector::ForwardVector;
		int32 Index = 0;
		int32 DamagedBefore = 0;
		int32 Shots = 0;
		double HitAt = 0.0;
		float WorstFrameMs = 0.0f;
		float WorstGameMs = 0.0f;
	};
	FStyleCrashes StyleCrashes;

	void SetCrashStyle(int32 Style)
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("vds.CrashStyle"))) CVar->Set(Style, ECVF_SetByConsole);
	}

	float Percentile(TArray<float> Values, float Share)
	{
		if (Values.Num() == 0) return 0.0f;
		Values.Sort();
		return Values[FMath::Clamp(FMath::CeilToInt32(Values.Num() * Share) - 1, 0, Values.Num() - 1)];
	}

	// One name for the report and the pictures of a run, so that older files in the folder can't be mixed up with it.
	FString RunFile(const FString& Suffix)
	{
		static const FString Stamp = FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S"));
		return FPaths::ProjectSavedDir() / TEXT("SpeedTest") / (TEXT("SpeedTest-") + Stamp + Suffix);
	}
}

bool UVDSSpeedTestSubsystem::IsRequested()
{
	return FParse::Param(FCommandLine::Get(), TEXT("VDSSpeedTest"));
}

bool UVDSSpeedTestSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return IsRequested() && Super::ShouldCreateSubsystem(Outer);
}

bool UVDSSpeedTestSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game;
}

TStatId UVDSSpeedTestSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UVDSSpeedTestSubsystem, STATGROUP_Tickables);
}

void UVDSSpeedTestSubsystem::SetCVars(const TCHAR* Commands)
{
	TArray<FString> Parts;
	FString(Commands).ParseIntoArray(Parts, TEXT(";"));
	for (const FString& Part : Parts)
	{
		FString Name, Value;
		if (!Part.TrimStartAndEnd().Split(TEXT(" "), &Name, &Value)) continue;
		IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Name);
		if (!CVar)
		{
			UE_LOG(LogTemp, Display, TEXT("[VDSSpeedTest] No %s in this build."), *Name);
			continue;
		}
		Changed.Emplace(Name, CVar->GetString());
		CVar->Set(*Value, ECVF_SetByConsole);
	}
}

void UVDSSpeedTestSubsystem::KeepLaunchedValues()
{
	// A setting that a row names no longer follows its quality level, and RestoreCVars gives it the value of Maximum.
	TArray<FString> Parts;
	FString(Maximum).ParseIntoArray(Parts, TEXT(";"));
	for (const FSpeedTestRow& TestRow : TestRows)
	{
		TArray<FString> RowParts;
		FString(TestRow.Commands).ParseIntoArray(RowParts, TEXT(";"));
		Parts.Append(RowParts);
	}
	for (const FString& Part : Parts)
	{
		FString Name, Unused;
		if (!Part.TrimStartAndEnd().Split(TEXT(" "), &Name, &Unused) || Name.StartsWith(TEXT("sg."))) continue;
		if (const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Name)) LaunchedValues.Add(Name, CVar->GetString());
	}
}

void UVDSSpeedTestSubsystem::RestoreCVars()
{
	// Backwards, so that a group level goes back before nothing else overrides it.
	for (int32 i = Changed.Num() - 1; i >= 0; --i)
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Changed[i].Key))
		{
			CVar->Set(*Changed[i].Value, ECVF_SetByConsole);
		}
	}
	Changed.Reset();
}

bool UVDSSpeedTestSubsystem::IsRowWanted(int32 Index) const
{
	return WantedRows.Num() == 0 || WantedRows.Contains(Index);
}

void UVDSSpeedTestSubsystem::BuildScene(AVDSSandboxPlayerController& Player)
{
	AVDSSandboxGameMode* GameMode = Cast<AVDSSandboxGameMode>(GetWorld()->GetAuthGameMode());
	AVDSHighwayArena* Arena = GameMode ? GameMode->GetArena() : nullptr;
	if (!Arena) return;
	Arena->BuildPreset(EVDSCrashPreset::RushHourGridlock30, true);
	Player.EnterStagingMode(false);
	Player.SetIgnoreLookInput(true); // possessing a pawn clears it
	bSceneIsCurrent = true;
}

void UVDSSpeedTestSubsystem::BeginRow(AVDSSandboxPlayerController& Player)
{
	if (Row < 0) KeepLaunchedValues();
	LastRow = Row;
	do { ++Row; } while (Row < UE_ARRAY_COUNT(TestRows) && !IsRowWanted(Row));

	Samples.Reset();
	ShotsTaken = 0;
	StepStarted = FPlatformTime::Seconds();
	StepFrames = 0;
	if (Row >= UE_ARRAY_COUNT(TestRows))
	{
		BeginCrash(Player);
		return;
	}
	Announce(TestRows[Row].Name);
	if (Row > 0) SetCVars(NoFrameGeneration);
	if (Row >= FirstMaximumRow && !FParse::Param(FCommandLine::Get(), TEXT("VDSSpeedTestKeepSettings"))) SetCVars(Maximum);
	SetCVars(TestRows[Row].Commands);
	if (!bSceneIsCurrent || TestRows[Row].bRebuild)
	{
		BuildScene(Player);
	}
	Step = EStep::Settle;
}

void UVDSSpeedTestSubsystem::BeginCrash(AVDSSandboxPlayerController& Player)
{
	Samples.Reset();
	HitSample = INDEX_NONE;
	HitCar.Reset();
	StepStarted = FPlatformTime::Seconds();
	StepFrames = 0;
	StreamingSeen.Reset();
	for (const TPair<FString, FString>& Launched : LaunchedValues)
	{
		IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Launched.Key);
		if (CVar && CVar->GetString() != Launched.Value) CVar->Set(*Launched.Value, ECVF_SetByConsole);
	}
	const int32 Skip = CrashSkips.IsValidIndex(CrashIndex) ? CrashSkips[CrashIndex] : 0;
	Announce(Skip ? *FString::Printf(TEXT("Crash without parts %d"), Skip) : TEXT("Crash into the 30 cars"));
	SetCVars(NoFrameGeneration);
	SetCVars(TEXT("VDS.FXAuto 0")); // or a slow PC would draw fewer effects, and two crashes could not be compared
	SetCVars(*FString::Printf(TEXT("vds.CrashSkip %d"), Skip));
	FString StyleList;
	if (StyleCrashes.Styles.Num() == 0 && FParse::Value(FCommandLine::Get(), TEXT("VDSSpeedTestStyles="), StyleList, false))
	{
		TArray<FString> Parts;
		StyleList.ParseIntoArray(Parts, TEXT(","));
		for (const FString& Part : Parts) StyleCrashes.Styles.Add(FCString::Atoi(*Part));
		FString Seen;
		FParse::Value(FCommandLine::Get(), TEXT("VDSSpeedTestView="), Seen);
		StyleCrashes.bFire = Seen == TEXT("fire");
		StyleCrashes.bSide = Seen == TEXT("side");
		StyleCrashes.bDriver = StyleCrashes.bFire || StyleCrashes.bSide || Seen == TEXT("driver");
	}
	if (StyleCrashes.Styles.IsValidIndex(StyleCrashes.Index)) SetCrashStyle(StyleCrashes.Styles[StyleCrashes.Index]);
	BuildScene(Player);
	Step = EStep::CrashSettle;
}

void UVDSSpeedTestSubsystem::AddLongestFrames()
{
	if (HitSample == INDEX_NONE)
	{
		Lines.Add(TEXT("  nothing was hit"));
		return;
	}
	struct FNear { int32 Index; float AfterHitMs; };
	TArray<FNear> Near;
	int32 Made = 0, Sent = 0;
	float AfterMs = 0.0f;
	for (int32 i = FMath::Max(0, HitSample - 2); i < Samples.Num() && AfterMs < 3000.0f; ++i)
	{
		if (i > HitSample) AfterMs += Samples[i].FrameMs;
		Near.Add({ i, AfterMs });
		Made += Samples[i].VerticesMade;
		Sent += Samples[i].VerticesSent;
	}
	Lines.Add(FString::Printf(TEXT("  vertices in 3 s: at most %d in new buffers, %d over old ones"), Made, Sent));
	Near.Sort([this](const FNear& A, const FNear& B) { return Samples[A.Index].FrameMs > Samples[B.Index].FrameMs; });
	for (int32 n = 0; n < FMath::Min(4, Near.Num()); ++n)
	{
		const FSample& S = Samples[Near[n].Index];
		// The render, RHI and GPU times and the vertices can belong to a frame or two earlier.
		Lines.Add(FString::Printf(TEXT("  frame %+d, %4.0f ms after the hit: %6.1f ms (game %.0f, render %.0f, RHI %.0f, GPU %.0f), vertices new %d, sent %d, frame before new %d, sent %d"),
			Near[n].Index - HitSample, Near[n].AfterHitMs, S.FrameMs, S.GameMs, S.RenderMs, S.RhiMs, S.GpuMs, S.VerticesMade, S.VerticesSent,
			Near[n].Index > 0 ? Samples[Near[n].Index - 1].VerticesMade : 0, Near[n].Index > 0 ? Samples[Near[n].Index - 1].VerticesSent : 0));
	}
	for (int32 i = Lines.Num() - FMath::Min(4, Near.Num()) - 1; i < Lines.Num(); ++i)
	{
		UE_LOG(LogTemp, Display, TEXT("[VDSSpeedTest] %s"), *Lines[i]);
	}
}

void UVDSSpeedTestSubsystem::StartCsv(const FString& Name)
{
#if CSV_PROFILER
	static const bool bWanted = FParse::Param(FCommandLine::Get(), TEXT("VDSSpeedTestCsv"));
	FCsvProfiler* Profiler = FCsvProfiler::Get();
	if (!bWanted || Profiler->IsCapturing()) return;
	const FString File = RunFile(TEXT("-") + Name + TEXT(".csv"));
	Profiler->BeginCapture(-1, FPaths::GetPath(File), FPaths::GetCleanFilename(File));
	bCsvOn = true;
	bCsvStopping = false;
#endif
}

bool UVDSSpeedTestSubsystem::StopCsv()
{
#if CSV_PROFILER
	if (!bCsvOn) return false;
	if (!bCsvStopping)
	{
		FCsvProfiler::Get()->EndCapture();
		bCsvStopping = true;
		return true;
	}
	if (FCsvProfiler::Get()->IsCapturing() || FCsvProfiler::Get()->IsWritingFile()) return true;
	bCsvOn = false;
#endif
	return false;
}

bool UVDSSpeedTestSubsystem::TakeShot(const FString& Name)
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("VDSSpeedTestShot"))) return false;
	FScreenshotRequest::RequestScreenshot(RunFile(TEXT("-") + Name + TEXT(".png")), false, false);
	return true;
}

AVDSDestructibleVehicle* UVDSSpeedTestSubsystem::FindNearestTraffic(const FVector& From) const
{
	AVDSDestructibleVehicle* Nearest = nullptr;
	for (TActorIterator<AVDSDestructibleVehicle> It(GetWorld()); It; ++It)
	{
		if (It->bAIControlled && (!Nearest || FVector::DistSquared(It->GetActorLocation(), From) < FVector::DistSquared(Nearest->GetActorLocation(), From)))
		{
			Nearest = *It;
		}
	}
	return Nearest;
}

void UVDSSpeedTestSubsystem::SetUsualView(AVDSSandboxPlayerController& Player)
{
	if (!CloseCamera.IsValid()) return;
	Player.SetViewTarget(Player.GetPawn());
	CloseCamera->Destroy();
	CloseCamera.Reset();
}

void UVDSSpeedTestSubsystem::SetCarView(AVDSSandboxPlayerController& Player, float DistanceCm)
{
	// The pawn's own eyes, not the current view, so that every picture of every row is of the same car from the same side.
	FVector From;
	FRotator Unused;
	if (const APawn* Pawn = Player.GetPawn()) Pawn->GetActorEyesViewPoint(From, Unused);
	else Player.GetPlayerViewPoint(From, Unused);
	const AVDSDestructibleVehicle* Nearest = FindNearestTraffic(From);
	if (!Nearest) return;
	SetUsualView(Player);

	// Through the windscreen at the driver, from above the bonnet.
	FVector Eye = Nearest->GetActorTransform().TransformPositionNoScale(FVector(290.0f, 50.0f, 110.0f));
	FVector Target = Nearest->GetActorTransform().TransformPositionNoScale(FVector(-10.0f, -30.0f, 5.0f));
	if (DistanceCm > 0.0f)
	{
		Target = Nearest->GetActorLocation();
		const FVector Back = (From - Target).GetSafeNormal2D();
		const double Up = FMath::Max(150.0, DistanceCm * 0.25);
		Eye = Target + Back * FMath::Sqrt(FMath::Max(0.0, FMath::Square(static_cast<double>(DistanceCm)) - Up * Up)) + FVector(0.0, 0.0, Up);
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	CloseCamera = GetWorld()->SpawnActor<ACameraActor>(Eye, (Target - Eye).Rotation(), Params);
	if (CloseCamera.IsValid())
	{
		CloseCamera->GetCameraComponent()->bConstrainAspectRatio = false;
		CloseCamera->GetCameraComponent()->SetFieldOfView(DistanceCm > 0.0f ? 90.0f : 65.0f);
		Player.SetViewTarget(CloseCamera.Get());
	}
}

void UVDSSpeedTestSubsystem::EndCrash(AVDSSandboxPlayerController& Player)
{
	RestoreCVars();
	SetUsualView(Player);
	if (++CrashIndex < CrashSkips.Num())
	{
		StyleCrashes.Index = 0;
		BeginCrash(Player);
		return;
	}
	WriteReport(true);
	TakeShot(TEXT("Crash"));
	Step = EStep::Exit;
	StepStarted = FPlatformTime::Seconds();
	StepFrames = 0;
}

void UVDSSpeedTestSubsystem::TickRehit(AVDSSandboxPlayerController& Player, double Elapsed)
{
	constexpr double MinRestSeconds = 2.0;
	constexpr double MaxRestSeconds = 12.0;
	constexpr double MaxHoldSeconds = 2.0;
	constexpr double DriveSeconds = 6.0;
	constexpr int32 SavedFrames = 6; // a picture is saved a few frames after it is asked for
	AVDSDestructibleVehicle* Car = Cast<AVDSDestructibleVehicle>(Player.GetPawn());
	if (!Car || !HitCar.IsValid())
	{
		Lines.Add(TEXT("  second hit: the player's car or the wreck is gone"));
		EndCrash(Player);
		return;
	}
	const auto IsSettled = [this]()
	{
		const UVDSSettledMeshComponent* Body = Cast<UVDSSettledMeshComponent>(HitCar->BodyMesh);
		return Body && Body->IsSettled();
	};
	const auto Describe = [this, &IsSettled]()
	{
		int32 Pieces = 0;
		for (TActorIterator<AVDSDebrisPiece> It(GetWorld()); It; ++It) ++Pieces;
		return FString::Printf(TEXT("damage %.1f%%, %d loose parts in the whole scene (at most 300 are kept), body %s"), HitCar->GetDamagePercent(), Pieces, IsSettled() ? TEXT("settled") : TEXT("not settled"));
	};
	const auto NextPhase = [this](ERehit Phase)
	{
		RehitPhase = Phase;
		StepStarted = FPlatformTime::Seconds();
		StepFrames = 0;
	};

	switch (RehitPhase)
	{
	case ERehit::Rest:
		if (Elapsed > MinRestSeconds && (IsSettled() || Elapsed > MaxRestSeconds))
		{
			RehitBefore = Describe();
			TakeShot(TEXT("Rehit-before"));
			NextPhase(ERehit::Place);
		}
		break;

	case ERehit::Place:
		if (StepFrames >= SavedFrames)
		{
			FVector Back = HitCar->GetActorLocation() - CrashStart.GetRotation().GetForwardVector() * RehitRunUpCm;
			Back.Z = CrashStart.GetLocation().Z;
			Car->SetActorLocationAndRotation(Back, CrashStart.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
			Car->ChassisBox->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
			RehitNearestCm = RehitRunUpCm;
			NextPhase(ERehit::Drive);
		}
		break;

	case ERehit::Drive:
	{
		const double ApartCm = FVector::Dist2D(Car->GetActorLocation(), HitCar->GetActorLocation());
		RehitNearestCm = FMath::Min(RehitNearestCm, ApartCm);
		// Held at one speed until the noses touch, as in the first crash.
		if (Elapsed < MaxHoldSeconds && RehitNearestCm > 480.0)
		{
			FVector Velocity = CrashStart.GetRotation().GetForwardVector() * CrashSpeedCmS;
			Velocity.Z = Car->ChassisBox->GetPhysicsLinearVelocity().Z;
			Car->ChassisBox->SetPhysicsLinearVelocity(Velocity);
		}
		if (Elapsed > DriveSeconds)
		{
			Lines.Add(TEXT("  before the second hit: ") + RehitBefore);
			Lines.Add(TEXT("  after the second hit:  ") + Describe());
			Lines.Add(FString::Printf(TEXT("  the two cars' centres came within %.1f m%s"), RehitNearestCm / 100.0, RehitNearestCm > 600.0 ? TEXT(": they did not meet, so this shows nothing") : TEXT("")));
			TakeShot(TEXT("Rehit-after"));
			NextPhase(ERehit::Saved);
		}
		break;
	}

	case ERehit::Saved:
		if (StepFrames >= SavedFrames) EndCrash(Player);
		break;
	}
}

void UVDSSpeedTestSubsystem::LogStreaming(double Elapsed, float FrameMs)
{
	static const bool bWanted = FParse::Param(FCommandLine::Get(), TEXT("VDSSpeedTestTextures"));
	if (!bWanted) return;
	const bool bFirst = StreamingSeen.Num() == 0;
	for (TObjectIterator<UStreamableRenderAsset> It; It; ++It)
	{
		const FStreamableRenderResourceState& State = It->GetStreamableResourceState();
		if (State.MaxNumLODs == 0) continue;
		const FIntPoint Levels(State.NumResidentLODs, State.NumRequestedLODs);
		const FIntPoint* Before = StreamingSeen.Find(*It);
		if (Before && *Before == Levels) continue;
		if (!bFirst)
		{
			const UTexture* Texture = Cast<UTexture>(*It);
			UE_LOG(LogTemp, Display, TEXT("[VDSSpeedTest] Streaming at %.2f s, frame %.0f ms: %s, in memory %d to %d, asked for %d to %d, of %d levels, full size %.0f x %.0f"),
				Elapsed, FrameMs, *It->GetPathName(), Before ? Before->X : 0, Levels.X, Before ? Before->Y : 0, Levels.Y, State.MaxNumLODs,
				Texture ? Texture->GetSurfaceWidth() : 0.0f, Texture ? Texture->GetSurfaceHeight() : 0.0f);
		}
		StreamingSeen.Add(*It, Levels);
	}
}

void UVDSSpeedTestSubsystem::EndRow()
{
	AddResult(TestRows[Row].Name);
	// Its cars stay as they were made.
	if (FCString::Strstr(TestRows[Row].Commands, TEXT("vds.IntactMeshes")) || FCString::Strstr(TestRows[Row].Commands, TEXT("vds.CarDistanceLevels"))) bSceneIsCurrent = false;
	RestoreCVars(); // the report lists the settings, so they go back before the next one is written
}

void UVDSSpeedTestSubsystem::Announce(const TCHAR* StepName)
{
	CurrentStep = StepName;
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(0x5D5, 120.0f, FColor::White, TEXT("Speed test: ") + CurrentStep);
	}
	WriteReport(false); // before the step's settings are switched on
}

void UVDSSpeedTestSubsystem::AddResult(const TCHAR* Name)
{
	FSample Mean;
	double DrawCalls = 0.0;
	TArray<float> Frames;
	for (const FSample& S : Samples)
	{
		Frames.Add(S.FrameMs);
		Mean.FrameMs += S.FrameMs;
		Mean.GameMs += S.GameMs;
		Mean.RenderMs += S.RenderMs;
		Mean.RhiMs += S.RhiMs;
		Mean.GpuMs += S.GpuMs;
		DrawCalls += S.DrawCalls;
	}
	const float N = FMath::Max(1, Samples.Num());
	const float FrameMs = Mean.FrameMs / N;
	Lines.Add(FString::Printf(TEXT("%-38s %7.1f %8.2f %8.2f %8.2f %7.2f %7.2f %7.2f %7.2f %7.0f %6d"),
		Name, FrameMs > 0.0f ? 1000.0f / FrameMs : 0.0f, FrameMs, Percentile(Frames, 0.99f), Percentile(Frames, 1.0f),
		Mean.GameMs / N, Mean.RenderMs / N, Mean.RhiMs / N, Mean.GpuMs / N, DrawCalls / N, Samples.Num()));
	UE_LOG(LogTemp, Display, TEXT("[VDSSpeedTest] %s"), *Lines.Last());
}

void UVDSSpeedTestSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	const double Now = FPlatformTime::Seconds();
	const float FrameMs = LastFrame > 0.0 ? static_cast<float>((Now - LastFrame) * 1000.0) : 0.0f;
	LastFrame = Now;

	if (TestStarted <= 0.0) TestStarted = Now;
	if (Now - TestStarted > MaxTestSeconds && Step < EStep::Exit)
	{
		StopCsv();
		Lines.Add(TEXT("Stopped early: the test took too long. It was on this step: ") + CurrentStep);
		RestoreCVars();
		WriteReport(true);
		Step = EStep::Done;
		FPlatformMisc::RequestExit(false);
	}
	AVDSSandboxPlayerController* Player = Cast<AVDSSandboxPlayerController>(GetWorld()->GetFirstPlayerController());
	if (!Player || Step == EStep::Done) return;
	if (StepStarted <= 0.0)
	{
		StepStarted = Now;
		FString RowList;
		if (FParse::Value(FCommandLine::Get(), TEXT("VDSSpeedTestRows="), RowList, false))
		{
			TArray<FString> Parts;
			RowList.ParseIntoArray(Parts, TEXT(","));
			for (const FString& Part : Parts) WantedRows.Add(FCString::Atoi(*Part));
		}
		if (FParse::Value(FCommandLine::Get(), TEXT("VDSSpeedTestCrashes="), RowList, false))
		{
			TArray<FString> Parts;
			RowList.ParseIntoArray(Parts, TEXT(","));
			for (const FString& Part : Parts) CrashSkips.Add(FCString::Atoi(*Part));
		}
		if (FParse::Value(FCommandLine::Get(), TEXT("VDSSpeedTestDistances="), RowList, false))
		{
			TArray<FString> Parts;
			RowList.ParseIntoArray(Parts, TEXT(","));
			for (const FString& Part : Parts)
			{
				const float Metres = FCString::Atof(*Part);
				if (Metres > 0.0f) ShotDistancesCm.Add(Metres * 100.0f);
			}
		}
		// The same speed of time for everyone, and no keys: a click would place another car.
		Player->bAutoImpactSlowMo = false;
		Player->DisableInput(Player);
	}
	const double Elapsed = Now - StepStarted;
	++StepFrames;

	FSample Sample;
	Sample.FrameMs = FrameMs;
	Sample.GameMs = FPlatformTime::ToMilliseconds(GGameThreadTime);
	Sample.RenderMs = FPlatformTime::ToMilliseconds(GRenderThreadTime);
	Sample.RhiMs = FPlatformTime::ToMilliseconds(GRHIThreadTime);
	Sample.GpuMs = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0));
	Sample.DrawCalls = GNumDrawCallsRHI[0];
	Sample.VerticesMade = VDSCrashSkip::VerticesMade;
	Sample.VerticesSent = VDSCrashSkip::VerticesSent;
	VDSCrashSkip::VerticesMade = 0;
	VDSCrashSkip::VerticesSent = 0;

	switch (Step)
	{
	case EStep::Load: // the first seconds go on loading and shaders
		if (Elapsed > 6.0)
		{
			if (!bSceneIsCurrent) BuildScene(*Player);
			// On a PC that is new to the game, shaders compile in the background for a minute or more and slow every frame.
			const int32 Left = static_cast<int32>(FShaderPipelineCache::NumPrecompilesRemaining());
			ShadersAtStart = FMath::Max(ShadersAtStart, Left);
			ShadersReadySince = Left > 0 ? 0.0 : (ShadersReadySince > 0.0 ? ShadersReadySince : Now);
			if ((ShadersReadySince > 0.0 && Now - ShadersReadySince > 3.0) || Elapsed > ShaderWaitSeconds)
			{
				Lines.Add(FString::Printf(TEXT("Shaders: up to %d were still to be prepared, %d are left after %.0f seconds"), ShadersAtStart, Left, Elapsed));
				BeginRow(*Player);
			}
		}
		break;

	case EStep::Settle:
	{
		// In a full run, only the rows where the picture can show a fault.
		const bool bWorthAShot = WantedRows.Num() > 0 || TestRows[Row].bCloseUp || TestRows[Row].bRebuild;
		const int32 FirstDistanceShot = bWorthAShot ? (TestRows[Row].bCloseUp ? 2 : 1) : 0;
		const int32 WantedShots = FirstDistanceShot + (bWorthAShot ? ShotDistancesCm.Num() : 0);
		const int32 Distance = ShotsTaken - FirstDistanceShot; // below zero before those pictures
		const bool bDistanceShot = bWorthAShot && ShotDistancesCm.IsValidIndex(Distance);
		if (StepFrames == 3) // the picture just asked for is taken by now
		{
			if (bDistanceShot) SetCarView(*Player, ShotDistancesCm[Distance]);
			else if (ShotsTaken > 0 && ShotsTaken < FirstDistanceShot) SetCarView(*Player, 0.0f);
			else SetUsualView(*Player);
		}
		const bool bOwnMeshes = ShotsTaken == 0 && FCString::Strstr(TestRows[Row].Commands, TEXT("vds.IntactMeshes 0")) != nullptr;
		const auto ForcesLight = [](int32 Index) { return Index >= 0 && FCString::Strstr(TestRows[Index].Commands, TEXT("vds.Force")) != nullptr; };
		const bool bNewLight = ShotsTaken == 0 && (ForcesLight(Row) || ForcesLight(LastRow)); // also when it goes back
		if (Elapsed > (bFirstRow || bNewLight ? FirstSettleSeconds : SettleSeconds) && (!bOwnMeshes || Elapsed > OwnMeshSettleSeconds) && StepFrames >= MinSettleFrames)
		{
			bFirstRow = false;
			StepStarted = Now;
			StepFrames = 0;
			const FString ShotName = FString::Printf(TEXT("Row%02d-%s%s"), Row, *FPaths::MakeValidFileName(FString(TestRows[Row].Name).Replace(TEXT(" "), TEXT("-"))),
				bDistanceShot ? *FString::Printf(TEXT("-dist%03d"), FMath::RoundToInt32(ShotDistancesCm[Distance] / 100.0f)) : (ShotsTaken > 0 ? TEXT("-close") : TEXT("")));
			if (ShotsTaken < WantedShots && TakeShot(ShotName))
			{
				++ShotsTaken; // settle once more: saving a picture takes time
				break;
			}
			Step = EStep::Measure;
			StartCsv(FString::Printf(TEXT("Row%02d"), Row));
		}
		break;
	}

	case EStep::Measure:
		if (!bCsvOn || !bCsvStopping) Samples.Add(Sample); // not the frames that wait for the file
		if (Elapsed > MeasureSeconds && Samples.Num() >= MinSamples)
		{
			if (StopCsv()) break; // or the file would hold the work for the next step
			EndRow();
			BeginRow(*Player);
		}
		break;

	case EStep::CrashSettle:
		if (Elapsed > (bFirstRow ? FirstSettleSeconds : SettleSeconds) && StepFrames >= MinSettleFrames)
		{
			bFirstRow = false;
			if (VDSCrashSkip::Is(VDSCrashSkip::Streaming))
			{
				IStreamingManager::Get().GetRenderAssetStreamingManager().PauseRenderAssetStreaming(true);
			}
			Player->LaunchDrivingMode();
			Player->SetIgnoreLookInput(true);
			if (AVDSDestructibleVehicle* Car = Cast<AVDSDestructibleVehicle>(Player->GetPawn()))
			{
				Car->SetCameraMode(StyleCrashes.bDriver ? EVDSCameraMode::FirstPerson : EVDSCameraMode::ThirdPerson); // whatever view this player prefers
				StyleCrashes.Way = Car->GetActorForwardVector();
				if (StyleCrashes.bSide)
				{
					// Nothing between the car, which is wider this way, and the queue.
					for (TActorIterator<AVDSCrashProp> Prop(GetWorld()); Prop; ++Prop) Prop->Destroy();
					Car->SetActorRotation(Car->GetActorRotation() + FRotator(0.0, 90.0, 0.0), ETeleportType::TeleportPhysics);
					Car->FirstPersonCamera->SetRelativeRotation(FRotator(0.0, -60.0, 0.0)); // towards the side that is hit
				}
				CrashStart = Car->GetActorTransform();
			}
			const UVDSScoringSubsystem* Before = GetWorld()->GetSubsystem<UVDSScoringSubsystem>();
			StyleCrashes.DamagedBefore = Before ? Before->GetDamageTelemetry().VehiclesDamaged : 0;
			StyleCrashes.HitAt = 0.0;
			StyleCrashes.Shots = 0;
			StyleCrashes.WorstFrameMs = StyleCrashes.WorstGameMs = 0.0f;
			Samples.Reset();
			Step = EStep::Crash;
			StepStarted = Now;
			StartCsv(StyleCrashes.Styles.Num() > 0 ? FString::Printf(TEXT("Crash%d-Style%d"), CrashIndex, StyleCrashes.Index) : FString::Printf(TEXT("Crash%d"), CrashIndex));
		}
		break;

	case EStep::Crash:
	{
		if (!bCsvOn || !bCsvStopping) Samples.Add(Sample); // not the frames that wait for the file
		LogStreaming(Elapsed, FrameMs);
		const UVDSScoringSubsystem* Scoring = GetWorld()->GetSubsystem<UVDSScoringSubsystem>();
		const int32 Damaged = Scoring ? Scoring->GetDamageTelemetry().VehiclesDamaged - StyleCrashes.DamagedBefore : 0;
		AVDSDestructibleVehicle* Car = Cast<AVDSDestructibleVehicle>(Player->GetPawn());
		static const bool bPictures = FParse::Param(FCommandLine::Get(), TEXT("VDSSpeedTestShot"));
		const bool bStyles = StyleCrashes.Styles.IsValidIndex(StyleCrashes.Index);
		bool bStyleShot = false;
		if (bStyles && Damaged > 0)
		{
			if (StyleCrashes.HitAt <= 0.0)
			{
				StyleCrashes.HitAt = Now;
				if (Car && StyleCrashes.bFire) Car->bEngineOnFire = true;
			}
			const double Since = Now - StyleCrashes.HitAt;
			if (Since < 1.0)
			{
				StyleCrashes.WorstFrameMs = FMath::Max(StyleCrashes.WorstFrameMs, FrameMs);
				StyleCrashes.WorstGameMs = FMath::Max(StyleCrashes.WorstGameMs, Sample.GameMs);
			}
			const bool bLast = StyleCrashes.Index == StyleCrashes.Styles.Num() - 1;
			static constexpr double Times[] = { 0.03, 1.0, 5.0, 12.0, 14.0 };
			static const TCHAR* const ShotNames[] = { TEXT("hit"), TEXT("1s"), TEXT("5s"), TEXT("12s"), TEXT("back-to-0") };
			// From 4 s it looks down at the wrecks, to show what is on the ground round them.
			if (Car && Since >= 4.0 && !CloseCamera.IsValid() && bPictures && !StyleCrashes.bDriver)
			{
				const FVector Target = Car->GetActorLocation();
				const FVector Eye = Target - Car->GetActorForwardVector().GetSafeNormal2D() * 750.0 + FVector(0.0, 0.0, 650.0);
				FActorSpawnParameters Params;
				Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				CloseCamera = GetWorld()->SpawnActor<ACameraActor>(Eye, (Target - Eye).Rotation(), Params);
				if (CloseCamera.IsValid())
				{
					CloseCamera->GetCameraComponent()->bConstrainAspectRatio = false;
					Player->SetViewTarget(CloseCamera.Get());
				}
			}
			if (bLast && bPictures && Since >= 12.5 && Since < 13.0) SetCrashStyle(0);
			if (StyleCrashes.Shots < (bLast ? 5 : 3) && Since >= Times[StyleCrashes.Shots])
			{
				bStyleShot = true;
				TakeShot(FString::Printf(TEXT("Crash%d-%d-Style%d-%s"), CrashIndex, StyleCrashes.Index, StyleCrashes.Styles[StyleCrashes.Index], ShotNames[StyleCrashes.Shots]));
				++StyleCrashes.Shots;
			}
		}
		if (Damaged > 0 && HitSample == INDEX_NONE)
		{
			HitSample = Samples.Num() - 1;
			if (Car) HitCar = FindNearestTraffic(Car->GetActorLocation());
		}
		static const bool bFilm = FParse::Param(FCommandLine::Get(), TEXT("VDSSpeedTestFilm"));
		if (bFilm && !bStyleShot && Car && Samples.Num() % FilmEveryFrames == 0 && (HitSample == INDEX_NONE || Samples.Num() - HitSample <= FilmFramesAfterHit))
		{
			const AVDSDestructibleVehicle* Next = FindNearestTraffic(Car->GetActorLocation());
			if (HitSample != INDEX_NONE || (Next && FVector::Dist(Next->GetActorLocation(), Car->GetActorLocation()) < FilmFromCm))
			{
				TakeShot(FString::Printf(TEXT("Film%d-%04d"), CrashIndex, Samples.Num()));
			}
		}
		if (Car && Damaged == 0 && Elapsed < (StyleCrashes.bSide ? 9.0 : 4.0))
		{
			// Held at one speed until the first hit, so that every PC measures the same crash.
			FVector Velocity = StyleCrashes.bSide ? StyleCrashes.Way * SideCrashSpeedCmS : Car->GetActorForwardVector() * CrashSpeedCmS;
			Velocity.Z = Car->ChassisBox->GetPhysicsLinearVelocity().Z;
			Car->ChassisBox->SetPhysicsLinearVelocity(Velocity);
			if (StyleCrashes.bSide)
			{
				// Held upright, or its tyres tip it over.
				Car->SetActorRotation(FRotator(0.0, StyleCrashes.Way.Rotation().Yaw + 90.0, 0.0), ETeleportType::TeleportPhysics);
				Car->ChassisBox->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
			}
		}
		if (Elapsed > CrashSeconds + (bStyles && bPictures && !StyleCrashes.Styles.IsValidIndex(StyleCrashes.Index + 1) ? 8.0 : 0.0) && Samples.Num() >= MinSamples)
		{
			if (StopCsv()) break; // or the file would hold the work for the next step
			AddResult(bStyles ? *FString::Printf(TEXT("%s, style %d"), *CurrentStep, StyleCrashes.Styles[StyleCrashes.Index]) : *CurrentStep);
			Lines.Add(FString::Printf(TEXT("Vehicles damaged in the crash: %d"), Damaged));
			AddLongestFrames();
			if (VDSCrashSkip::Is(VDSCrashSkip::Streaming))
			{
				IStreamingManager::Get().GetRenderAssetStreamingManager().PauseRenderAssetStreaming(false);
			}
			if (bStyles)
			{
				Lines.Add(FString::Printf(TEXT("Longest in the second after the hit: frame %.1f ms, game thread %.1f ms"), StyleCrashes.WorstFrameMs, StyleCrashes.WorstGameMs));
				UE_LOG(LogTemp, Display, TEXT("[VDSSpeedTest] %s (damaged %d)"), *Lines.Last(), Damaged);
				for (TActorIterator<AVDSDestructibleVehicle> It(GetWorld()); It; ++It)
				{
					if (!Car || *It == Car || (!It->bYieldedToPhysics && !StyleCrashes.bSide)) continue;
					UE_LOG(LogTemp, Log, TEXT("[VDSSpeedTest] %s: %.0f m from the player, %.0f cm/s"), *It->GetName(), It->GetDistanceTo(Car) * 0.01f, It->GetVelocity().Size());
				}
				if (StyleCrashes.Styles.IsValidIndex(StyleCrashes.Index + 1))
				{
					++StyleCrashes.Index;
					SetUsualView(*Player);
					BeginCrash(*Player);
					break;
				}
			}
			if (bStyles) SetUsualView(*Player);
			static const bool bRehit = FParse::Param(FCommandLine::Get(), TEXT("VDSSpeedTestRehit"));
			if (bRehit && CrashIndex == 0 && HitCar.IsValid())
			{
				RehitPhase = ERehit::Rest;
				StepStarted = Now;
				StepFrames = 0;
				Step = EStep::Rehit;
				break;
			}
			EndCrash(*Player);
		}
		break;
	}

	case EStep::Rehit:
		TickRehit(*Player, Elapsed);
		break;

	case EStep::Exit: // the picture is saved a few frames after it is asked for
		if (Elapsed > 1.5 && StepFrames > 5)
		{
			Step = EStep::Done;
			FPlatformMisc::RequestExit(false);
		}
		break;

	default:
		break;
	}
}

void UVDSSpeedTestSubsystem::WriteReport(bool bFinished)
{
	// Nothing here names the player or their folders, so the file can be passed on.
	auto Value = [](const TCHAR* Name)
	{
		const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name);
		return CVar ? CVar->GetString() : FString(TEXT("-"));
	};
	TArray<FString> Report;
	Report.Add(TEXT("Pileup Lab speed test"));
	Report.Add(FString::Printf(TEXT("Date: %s"), *FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M"))));
	Report.Add(FString::Printf(TEXT("Graphics card: %s, driver %s, %s"), *GRHIAdapterName, *GRHIAdapterUserDriverVersion,
		GDynamicRHI ? GDynamicRHI->GetName() : TEXT("?")));
	Report.Add(FString::Printf(TEXT("Processor: %s, %d cores, %d GB memory"), *FPlatformMisc::GetCPUBrand().TrimStartAndEnd(),
		FPlatformMisc::NumberOfCores(), FPlatformMemory::GetConstants().TotalPhysicalGB));
	Report.Add(FString::Printf(TEXT("Window: %d x %d, resolution scale %s, ray tracing %s"), GSystemResolution.ResX, GSystemResolution.ResY,
		*Value(TEXT("r.ScreenPercentage")), IsRayTracingEnabled() ? TEXT("on") : TEXT("off")));
	Report.Add(FString::Printf(TEXT("Quality: shadows %s, GI %s, reflections %s, effects %s, post %s, textures %s, DLSS %s, frame generation %s"),
		*Value(TEXT("sg.ShadowQuality")), *Value(TEXT("sg.GlobalIlluminationQuality")), *Value(TEXT("sg.ReflectionQuality")),
		*Value(TEXT("sg.EffectsQuality")), *Value(TEXT("sg.PostProcessQuality")), *Value(TEXT("sg.TextureQuality")),
		*Value(TEXT("r.NGX.DLSS.Enable")), *Value(TEXT("r.Streamline.DLSSG.Enable"))));
	Report.Add(TEXT(""));
	Report.Add(TEXT("Times are milliseconds a frame. 16.7 is 60 frames a second. FPS counts frames the game made, not generated ones."));
	Report.Add(FString::Printf(TEXT("%-38s %7s %8s %8s %8s %7s %7s %7s %7s %7s %6s"),
		TEXT("Test"), TEXT("FPS"), TEXT("Average"), TEXT("Worst 1%"), TEXT("Worst"), TEXT("Game"), TEXT("Render"), TEXT("RHI"), TEXT("GPU"), TEXT("Draws"), TEXT("Frames")));
	Report.Append(Lines);
	if (!bFinished) Report.Add(TEXT("Not finished. It was on this step: ") + CurrentStep);

	const FString Path = RunFile(TEXT(".txt"));
	const bool bSaved = FFileHelper::SaveStringArrayToFile(Report, *Path);
	UE_LOG(LogTemp, Display, TEXT("[VDSSpeedTest] %s %s"), bSaved ? TEXT("Report:") : TEXT("Could not write"), *Path);
	if (bSaved && bFinished && !FApp::IsUnattended())
	{
		FPlatformProcess::ExploreFolder(*FPaths::ConvertRelativePathToFull(Path)); // shows the file to send back
	}
}
