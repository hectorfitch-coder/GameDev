// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#include "VDSSpeedTest.h"
#include "VDSCrashProp.h"
#include "VDSDestructibleVehicle.h"
#include "VDSHighwayArena.h"
#include "VDSSandboxGameMode.h"
#include "VDSSandboxPlayerController.h"
#include "VDSScoringSubsystem.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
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
#include "RenderTimer.h"
#include "RenderUtils.h"
#include "RHIGlobals.h"
#include "RHIStats.h"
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
		{ TEXT("Every car its own mesh"),             TEXT("vds.IntactMeshes 0; vds.TrimTraffic 0"), true, true },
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
		// Last, so that the rows above keep their numbers. Compare with the new look at the same time of day.
		// The traffic keeps the paint it was given: for a picture of that too, start the game with vds.Style 0.
		{ TEXT("Natural colours, golden hour"),       TEXT("vds.ForceTime 1; vds.ForceWeather 0; vds.Style 0"), false, true },
		{ TEXT("Natural colours, noon"),              TEXT("vds.ForceTime 0; vds.ForceWeather 0; vds.Style 0"), false, true },
	};

	constexpr double SettleSeconds = 2.5;
	constexpr double FirstSettleSeconds = 10.0; // textures and shaders of the 30 cars, or the sky's light and the exposure after a change of time
	constexpr double MeasureSeconds = 5.0;
	constexpr double CrashSeconds = 12.0;
	constexpr double MaxTestSeconds = 1200.0; // about ten minutes is normal
	constexpr int32 MinSamples = 20;       // for slow PCs, where five seconds hold few frames
	constexpr int32 MinSettleFrames = 15;
	constexpr float CrashSpeedCmS = 3300.0f; // 119 km/h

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
	do { ++Row; } while (Row < UE_ARRAY_COUNT(TestRows) && !IsRowWanted(Row));

	Samples.Reset();
	ShotsTaken = 0;
	StepStarted = FPlatformTime::Seconds();
	StepFrames = 0;
	if (Row >= UE_ARRAY_COUNT(TestRows))
	{
		Announce(TEXT("Crash into the 30 cars"));
		SetCVars(NoFrameGeneration);
		SetCVars(TEXT("VDS.FXAuto 0")); // or a slow PC would draw fewer effects, and two crashes could not be compared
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

bool UVDSSpeedTestSubsystem::TakeShot(const FString& Name)
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("VDSSpeedTestShot"))) return false;
	FScreenshotRequest::RequestScreenshot(RunFile(TEXT("-") + Name + TEXT(".png")), false, false);
	return true;
}

void UVDSSpeedTestSubsystem::SetCloseView(AVDSSandboxPlayerController& Player, bool bClose)
{
	if (bClose == CloseCamera.IsValid()) return;
	if (!bClose)
	{
		Player.SetViewTarget(Player.GetPawn());
		CloseCamera->Destroy();
		CloseCamera.Reset();
		return;
	}
	FVector From;
	FRotator Unused;
	Player.GetPlayerViewPoint(From, Unused);
	const AVDSDestructibleVehicle* Nearest = nullptr;
	for (TActorIterator<AVDSDestructibleVehicle> It(GetWorld()); It; ++It)
	{
		if (It->bAIControlled && (!Nearest || FVector::DistSquared(It->GetActorLocation(), From) < FVector::DistSquared(Nearest->GetActorLocation(), From)))
		{
			Nearest = *It;
		}
	}
	if (!Nearest) return;
	// High enough to clear the next car in a queue, and looking down through the windscreen.
	const FVector Eye = Nearest->GetActorTransform().TransformPositionNoScale(FVector(270.0f, 130.0f, 210.0f));
	const FVector Target = Nearest->GetActorTransform().TransformPositionNoScale(FVector(0.0f, 0.0f, 35.0f));
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	CloseCamera = GetWorld()->SpawnActor<ACameraActor>(Eye, (Target - Eye).Rotation(), Params);
	if (CloseCamera.IsValid())
	{
		CloseCamera->GetCameraComponent()->bConstrainAspectRatio = false;
		CloseCamera->GetCameraComponent()->SetFieldOfView(65.0f);
		Player.SetViewTarget(CloseCamera.Get());
	}
}

void UVDSSpeedTestSubsystem::LogTextureChanges(double Elapsed, float FrameMs)
{
	static const bool bWanted = FParse::Param(FCommandLine::Get(), TEXT("VDSSpeedTestTextures"));
	if (!bWanted) return;
	const bool bFirst = TextureMips.Num() == 0;
	for (TObjectIterator<UTexture2D> It; It; ++It)
	{
		if (It->IsCurrentlyVirtualTextured()) continue;
		const int32 Mips = It->GetNumResidentMips();
		int32* Before = TextureMips.Find(*It);
		if (Before && *Before == Mips) continue;
		if (!bFirst)
		{
			UE_LOG(LogTemp, Display, TEXT("[VDSSpeedTest] Texture at %.2f s, frame %.0f ms: %s, %d to %d of %d mips, full size %d x %d"),
				Elapsed, FrameMs, *It->GetPathName(), Before ? *Before : 0, Mips, It->GetNumMips(), It->GetSizeX(), It->GetSizeY());
		}
		TextureMips.Add(*It, Mips);
	}
}

void UVDSSpeedTestSubsystem::EndRow()
{
	AddResult(TestRows[Row].Name);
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

	switch (Step)
	{
	case EStep::Load: // the first seconds go on loading and shaders
		if (Elapsed > 6.0)
		{
			BuildScene(*Player);
			BeginRow(*Player);
		}
		break;

	case EStep::Settle:
	{
		// In a full run, only the rows where the picture can show a fault.
		const bool bWorthAShot = WantedRows.Num() > 0 || TestRows[Row].bCloseUp || TestRows[Row].bRebuild;
		const int32 WantedShots = bWorthAShot ? (TestRows[Row].bCloseUp ? 2 : 1) : 0;
		if (StepFrames == 3) // the picture just asked for is taken by now
		{
			SetCloseView(*Player, ShotsTaken > 0 && ShotsTaken < WantedShots);
		}
		const bool bNewLight = ShotsTaken == 0 && FCString::Strstr(TestRows[Row].Commands, TEXT("vds.Force")) != nullptr;
		if (Elapsed > (bFirstRow || bNewLight ? FirstSettleSeconds : SettleSeconds) && StepFrames >= MinSettleFrames)
		{
			bFirstRow = false;
			StepStarted = Now;
			StepFrames = 0;
			const FString ShotName = FString::Printf(TEXT("Row%02d-%s%s"), Row, *FPaths::MakeValidFileName(FString(TestRows[Row].Name).Replace(TEXT(" "), TEXT("-"))),
				ShotsTaken > 0 ? TEXT("-close") : TEXT(""));
			if (ShotsTaken < WantedShots && TakeShot(ShotName))
			{
				++ShotsTaken; // settle once more: saving a picture takes time
				break;
			}
			Step = EStep::Measure;
		}
		break;
	}

	case EStep::Measure:
		Samples.Add(Sample);
		if (Elapsed > MeasureSeconds && Samples.Num() >= MinSamples)
		{
			EndRow();
			BeginRow(*Player);
		}
		break;

	case EStep::CrashSettle:
		if (Elapsed > SettleSeconds && StepFrames >= MinSettleFrames)
		{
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
			}
			const UVDSScoringSubsystem* Before = GetWorld()->GetSubsystem<UVDSScoringSubsystem>();
			StyleCrashes.DamagedBefore = Before ? Before->GetDamageTelemetry().VehiclesDamaged : 0;
			StyleCrashes.HitAt = 0.0;
			StyleCrashes.Shots = 0;
			StyleCrashes.WorstFrameMs = StyleCrashes.WorstGameMs = 0.0f;
			Samples.Reset();
			Step = EStep::Crash;
			StepStarted = Now;
		}
		break;

	case EStep::Crash:
	{
		Samples.Add(Sample);
		LogTextureChanges(Elapsed, FrameMs);
		const UVDSScoringSubsystem* Scoring = GetWorld()->GetSubsystem<UVDSScoringSubsystem>();
		const int32 Damaged = Scoring ? Scoring->GetDamageTelemetry().VehiclesDamaged - StyleCrashes.DamagedBefore : 0;
		AVDSDestructibleVehicle* Car = Cast<AVDSDestructibleVehicle>(Player->GetPawn());
		static const bool bPictures = FParse::Param(FCommandLine::Get(), TEXT("VDSSpeedTestShot"));
		const bool bStyles = StyleCrashes.Styles.IsValidIndex(StyleCrashes.Index);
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
				TakeShot(FString::Printf(TEXT("Crash%d-Style%d-%s"), StyleCrashes.Index, StyleCrashes.Styles[StyleCrashes.Index], ShotNames[StyleCrashes.Shots]));
				++StyleCrashes.Shots;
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
			AddResult(bStyles ? *FString::Printf(TEXT("Crash, style %d"), StyleCrashes.Styles[StyleCrashes.Index]) : TEXT("Crash into the 30 cars"));
			Lines.Add(FString::Printf(TEXT("Vehicles damaged in the crash: %d"), Damaged));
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
					SetCrashStyle(StyleCrashes.Styles[++StyleCrashes.Index]);
					SetCloseView(*Player, false);
					BuildScene(*Player);
					Samples.Reset();
					Step = EStep::CrashSettle;
					StepStarted = Now;
					StepFrames = 0;
					break;
				}
			}
			RestoreCVars();
			WriteReport(true);
			TakeShot(TEXT("Crash"));
			Step = EStep::Exit;
			StepStarted = Now;
			StepFrames = 0;
		}
		break;
	}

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
