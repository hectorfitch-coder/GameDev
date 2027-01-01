#include "VDSSandboxPlayerController.h"
#include "VDSChallengeSubsystem.h"
#include "VDSDestructibleVehicle.h"
#include "VDSDLSSStatus.h"
#include "VDSDriverHelper.h"
#include "VDSHighwayArena.h"
#include "VDSScenarioSubsystem.h"
#include "VDSPauseMenu.h"
#include "VDSPlayerSettings.h"
#include "VDSReplaySubsystem.h"
#include "VDSSandboxGameMode.h"
#include "VDSScoringSubsystem.h"
#include "VDSSpectatorPawn.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "GenericPlatform/GenericPlatformMisc.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "VDSLayoutCheck.h"
#include "UnrealClient.h"

AVDSSandboxPlayerController::AVDSSandboxPlayerController()
{
	PrimaryActorTick.bCanEverTick = true;
}

void AVDSSandboxPlayerController::BeginPlay()
{
	Super::BeginPlay();
	bAutoShowcaseMode = FParse::Param(FCommandLine::Get(), TEXT("VDSAutoShowcase"));
	bShowcaseFirstPerson = FParse::Param(FCommandLine::Get(), TEXT("VDSFirstPersonTest"));
	bShowcaseReleaseAfterHit = FParse::Param(FCommandLine::Get(), TEXT("VDSReleaseAfterHit"));
	if (bAutoShowcaseMode)
	{
		AutoShowcaseElapsedRealSec = 0.0f;
		AutoShowcaseStage = 0;
		UE_LOG(LogTemp, Display, TEXT("[VDSAutoShowcase] Enabled via -VDSAutoShowcase. Capturing 4 QA frames then exiting cleanly."));
		return;
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("VDSLayoutCheck")))
	{
		LayoutCheck = MakeShared<FVDSLayoutCheck>();
	}
	else
	{
		InitModeBot();
	}
	if (ModeBot || LayoutCheck)
	{
		bAutoImpactSlowMo = false;
	}
	else if (const UVDSPlayerSettings* Settings = UVDSPlayerSettings::Get(); Settings->bGameplayChosen && !AVDSHighwayArena::IsTestRun())
	{
		bAutoImpactSlowMo = Settings->bAutoSlowMo;
		PreferredCamera = static_cast<EVDSCameraMode>(FMath::Clamp(Settings->CameraMode, 0, 2));
	}
}

void AVDSSandboxPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	RemovePauseMenuWidget();
	Super::EndPlay(EndPlayReason);
}

void AVDSSandboxPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (!InputComponent) return;

	// Phase transitions (Staging Time <-> Driving Time).
	InputComponent->BindKey(EKeys::Enter, IE_Pressed, this, &AVDSSandboxPlayerController::ToggleStagingOrDrive).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::F1, IE_Pressed, this, &AVDSSandboxPlayerController::ToggleStagingOrDrive).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &AVDSSandboxPlayerController::ToggleStagingOrDrive).bExecuteWhenPaused = true;

	InputComponent->BindKey(EKeys::C, IE_Pressed, this, &AVDSSandboxPlayerController::CycleCamera);
	InputComponent->BindKey(EKeys::V, IE_Pressed, this, &AVDSSandboxPlayerController::ToggleSpectator);
	InputComponent->BindKey(EKeys::G, IE_Pressed, this, &AVDSSandboxPlayerController::CycleTrafficCount);
	InputComponent->BindKey(EKeys::E, IE_Pressed, this, &AVDSSandboxPlayerController::CycleWeather);
	InputComponent->BindKey(EKeys::L, IE_Pressed, this, &AVDSSandboxPlayerController::CycleTimeOfDay);
	InputComponent->BindKey(EKeys::H, IE_Pressed, this, &AVDSSandboxPlayerController::CycleHeroVehicle);
	InputComponent->BindKey(EKeys::N, IE_Pressed, this, &AVDSSandboxPlayerController::TriggerRunawayWave);
	InputComponent->BindKey(EKeys::RightBracket, IE_Pressed, this, &AVDSSandboxPlayerController::IncreaseTrafficSpeed);
	InputComponent->BindKey(EKeys::LeftBracket, IE_Pressed, this, &AVDSSandboxPlayerController::DecreaseTrafficSpeed);
	InputComponent->BindKey(EKeys::Period, IE_Pressed, this, &AVDSSandboxPlayerController::MoreVehicles);
	InputComponent->BindKey(EKeys::Comma, IE_Pressed, this, &AVDSSandboxPlayerController::FewerVehicles);

	InputComponent->BindKey(EKeys::T, IE_Pressed, this, &AVDSSandboxPlayerController::CycleSlowMo);
	InputComponent->BindKey(EKeys::K, IE_Pressed, this, &AVDSSandboxPlayerController::ToggleAutoSlowMo);
	InputComponent->BindKey(EKeys::P, IE_Pressed, this, &AVDSSandboxPlayerController::OpenPauseMenu).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AVDSSandboxPlayerController::OpenPauseMenu).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::Gamepad_Special_Right, IE_Pressed, this, &AVDSSandboxPlayerController::OpenPauseMenu).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::R, IE_Pressed, this, &AVDSSandboxPlayerController::ResetScenario).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::M, IE_Pressed, this, &AVDSSandboxPlayerController::CycleMode);
	InputComponent->BindKey(EKeys::B, IE_Pressed, this, &AVDSSandboxPlayerController::Blast);
	InputComponent->BindKey(EKeys::Gamepad_FaceButton_Left, IE_Pressed, this, &AVDSSandboxPlayerController::Blast);
	InputComponent->BindKey(EKeys::F5, IE_Pressed, this, &AVDSSandboxPlayerController::SaveScenario);
	InputComponent->BindKey(EKeys::F9, IE_Pressed, this, &AVDSSandboxPlayerController::LoadScenario);
	InputComponent->BindKey(EKeys::F6, IE_Pressed, this, &AVDSSandboxPlayerController::ToggleReplayRecord);
	InputComponent->BindKey(EKeys::F7, IE_Pressed, this, &AVDSSandboxPlayerController::PlayLastReplay);

	// Optional NVIDIA features (DLSS test build only; harmless toasts otherwise).
	InputComponent->BindKey(EKeys::F8, IE_Pressed, this, &AVDSSandboxPlayerController::ToggleDLSS).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::F10, IE_Pressed, this, &AVDSSandboxPlayerController::ToggleNeuralRendering).bExecuteWhenPaused = true;

	// Staging placement & rotation.
	InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AVDSSandboxPlayerController::EditorPlaceVehicle);
	InputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &AVDSSandboxPlayerController::EditorDeleteVehicle);
	InputComponent->BindKey(EKeys::MouseScrollUp, IE_Pressed, this, &AVDSSandboxPlayerController::RotatePlacementCW);
	InputComponent->BindKey(EKeys::MouseScrollDown, IE_Pressed, this, &AVDSSandboxPlayerController::RotatePlacementCCW);
	InputComponent->BindKey(EKeys::Q, IE_Pressed, this, &AVDSSandboxPlayerController::RotatePlacementCCW);
	InputComponent->BindKey(EKeys::Z, IE_Pressed, this, &AVDSSandboxPlayerController::RotatePlacementCW);

	// Staging brushes: 1-5 vehicles, 6-8 big-crash props.
	InputComponent->BindKey(EKeys::One, IE_Pressed, this, &AVDSSandboxPlayerController::SelectCar);
	InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &AVDSSandboxPlayerController::SelectSUV);
	InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &AVDSSandboxPlayerController::SelectVan);
	InputComponent->BindKey(EKeys::Four, IE_Pressed, this, &AVDSSandboxPlayerController::SelectBus);
	InputComponent->BindKey(EKeys::Five, IE_Pressed, this, &AVDSSandboxPlayerController::SelectLorry);
	InputComponent->BindKey(EKeys::Six, IE_Pressed, this, &AVDSSandboxPlayerController::SelectLaunchRamp);
	InputComponent->BindKey(EKeys::Seven, IE_Pressed, this, &AVDSSandboxPlayerController::SelectConcreteBlockade);
	InputComponent->BindKey(EKeys::Eight, IE_Pressed, this, &AVDSSandboxPlayerController::SelectHazardDrumCluster);

	// Gamepad convenience bindings.
	InputComponent->BindKey(EKeys::Gamepad_FaceButton_Right, IE_Pressed, this, &AVDSSandboxPlayerController::ToggleSpectator);
	InputComponent->BindKey(EKeys::Gamepad_FaceButton_Top, IE_Pressed, this, &AVDSSandboxPlayerController::CycleCamera);
	InputComponent->BindKey(EKeys::Gamepad_Special_Left, IE_Pressed, this, &AVDSSandboxPlayerController::ToggleStagingOrDrive);
}

void AVDSSandboxPlayerController::SetToast(const FString& Msg)
{
	StatusToast = Msg;
	ToastTimer = 2.8f;
}

void AVDSSandboxPlayerController::ToggleDLSS()
{
	SetToast(VDSDLSS::ToggleDLSS());
}

void AVDSSandboxPlayerController::ToggleNeuralRendering()
{
	SetToast(VDSDLSS::ToggleNeuralRendering());
}

void AVDSSandboxPlayerController::SelectBrush(EVDSStagingBrush Brush)
{
	SelectedBrush = Brush;
	switch (Brush)
	{
	case EVDSStagingBrush::Car:               SelectedSpawnCategory = EVDSVehicleCategory::Car; SetToast(TEXT("Brush: [1] Car")); break;
	case EVDSStagingBrush::SUV:               SelectedSpawnCategory = EVDSVehicleCategory::SUV; SetToast(TEXT("Brush: [2] SUV")); break;
	case EVDSStagingBrush::Van:               SelectedSpawnCategory = EVDSVehicleCategory::Van; SetToast(TEXT("Brush: [3] Van")); break;
	case EVDSStagingBrush::Bus:               SelectedSpawnCategory = EVDSVehicleCategory::Bus; SetToast(TEXT("Brush: [4] Bus")); break;
	case EVDSStagingBrush::Lorry:             SelectedSpawnCategory = EVDSVehicleCategory::Lorry; SetToast(TEXT("Brush: [5] Lorry")); break;
	case EVDSStagingBrush::LaunchRamp:        SetToast(TEXT("Brush: [6] Launch Ramp")); break;
	case EVDSStagingBrush::ConcreteBlockade:  SetToast(TEXT("Brush: [7] Concrete Blockade")); break;
	case EVDSStagingBrush::HazardDrumCluster: SetToast(TEXT("Brush: [8] Hazard Drum Cluster")); break;
	}
}

void AVDSSandboxPlayerController::EnsureOverviewCamera()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FVector OverviewLoc(-1250.0f, -580.0f, 760.0f);
	FRotator OverviewRot(-15.0f, 10.0f, 0.0f);
	if (AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()))
	{
		if (AVDSHighwayArena* Arena = GM->GetArena())
		{
			Arena->GetStagingView(OverviewLoc, OverviewRot);
		}
	}

	if (!FreeSpectatorPawn.IsValid())
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		FreeSpectatorPawn = World->SpawnActor<AVDSSpectatorPawn>(OverviewLoc, OverviewRot, Params);
	}
	else
	{
		FreeSpectatorPawn->SetActorLocationAndRotation(OverviewLoc, OverviewRot);
	}
	if (FreeSpectatorPawn.IsValid())
	{
		Possess(FreeSpectatorPawn.Get());
		SetControlRotation(OverviewRot);
	}
}

void AVDSSandboxPlayerController::EnterStagingMode(bool bRebuildStaged)
{
	UWorld* World = GetWorld();
	if (!World) return;

	UGameplayStatics::SetGamePaused(World, false);
	UGameplayStatics::SetGlobalTimeDilation(World, 1.0f);
	SlowMoIndex = 0;
	AutoSlowMoRemainingRealSec = 0.0f;

	AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode());
	AVDSHighwayArena* Arena = GM ? GM->GetArena() : nullptr;

	if (Arena)
	{
		if (bRebuildStaged)
		{
			Arena->RebuildFromStagedLayout(true);
		}
		else
		{
			Arena->FreezeAllForStaging();
		}
	}

	bInStagingMode = true;
	bInEditorMode = true;
	bInSpectatorMode = false;
	EnsureOverviewCamera();
	if (GM) GM->SetGamePhase(EVDSGamePhase::ScenarioSetup);
	SetToast(TEXT("STAGING: Build crash, press ENTER"));
}

void AVDSSandboxPlayerController::LaunchDrivingMode()
{
	UWorld* World = GetWorld();
	if (!World) return;

	UGameplayStatics::SetGamePaused(World, false);
	AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode());
	AVDSHighwayArena* Arena = GM ? GM->GetArena() : nullptr;

	bInStagingMode = false;
	bInEditorMode = false;
	bInSpectatorMode = false;

	if (Arena)
	{
		Arena->StartDrivingPhase();
		if (Arena->GetPlayerVehicle())
		{
			BindPlayerImpactDelegate(Arena->GetPlayerVehicle());
			Arena->GetPlayerVehicle()->SetCameraMode(PreferredCamera);
			Possess(Arena->GetPlayerVehicle());
		}
	}
	if (GM) GM->BeginDriving();
	const VDS::ChallengeMode Mode = GetChallengeMode();
	SetToast(Mode == VDS::ChallengeMode::FreePlay ? TEXT("DRIVING: Shift Nitro | N Wave")
		: Mode == VDS::ChallengeMode::SetPiece ? TEXT("DRIVING: Shift Nitro") : TEXT("DRIVING: Shift Nitro | B Blast"));
}

void AVDSSandboxPlayerController::ToggleStagingOrDrive()
{
	if (!GetArena()) return; // replay playback

	if (bInStagingMode)
	{
		LaunchDrivingMode();
	}
	else
	{
		EnterStagingMode(true);
	}
}

void AVDSSandboxPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);

	// -ExecCmds runs at the end of the first frame, so wait for the second.
	if (StartupTicks < 2 && ++StartupTicks == 2 && !(GetWorld() && GetWorld()->IsPlayingReplay()))
	{
		VDSGraphics::StartUp(bAutoShowcaseMode || ModeBot.IsValid() || LayoutCheck.IsValid());
	}
	if (LayoutCheck && StartupTicks >= 2)
	{
		AVDSHighwayArena* Arena = GetArena();
		if (Arena && LayoutCheck->Tick(*Arena))
		{
			FPlatformMisc::RequestExitWithStatus(false, LayoutCheck->Failures > 0 ? 1 : 0);
			LayoutCheck.Reset();
		}
	}

	// Track real (undilated) delta time for smooth auto impact slow-mo recovery.
	UWorld* World = GetWorld();
	const double RealNow = World ? World->GetRealTimeSeconds() : 0.0;
	const float RealDt = (LastRealWorldTimeSec > 0.0) ? FMath::Clamp(static_cast<float>(RealNow - LastRealWorldTimeSec), 0.0f, 0.2f) : DeltaTime;
	LastRealWorldTimeSec = RealNow;

	if (AutoSlowMoCooldownRealSec > 0.0f)
	{
		AutoSlowMoCooldownRealSec -= RealDt;
	}
	if (AutoSlowMoRemainingRealSec > 0.0f && World && SlowMoIndex == 0 && !UGameplayStatics::IsGamePaused(World))
	{
		AutoSlowMoRemainingRealSec -= RealDt;
		const float Blend = (AutoSlowMoRemainingRealSec > 0.35f)
			? 0.30f
			: FMath::Lerp(1.0f, 0.30f, FMath::Clamp(AutoSlowMoRemainingRealSec / 0.35f, 0.0f, 1.0f));
		UGameplayStatics::SetGlobalTimeDilation(World, Blend);
		if (AutoSlowMoRemainingRealSec <= 0.0f)
		{
			UGameplayStatics::SetGlobalTimeDilation(World, 1.0f);
		}
	}

	if (ToastTimer > 0.0f)
	{
		ToastTimer -= RealDt;
		if (ToastTimer <= 0.0f) StatusToast.Empty();
	}

	// The engine's spectator pawn flies the replay camera; ours would double the mouse look.
	if (World && World->IsPlayingReplay()) return;

	if (bAutoShowcaseMode)
	{
		TickAutoShowcase(RealDt);
		return;
	}
	if (ModeBot)
	{
		TickModeBot(DeltaTime);
		return;
	}

	float MouseX = 0.0f, MouseY = 0.0f;
	GetInputMouseDelta(MouseX, MouseY);

	if (bInSpectatorMode || bInStagingMode)
	{
		HandleSpectatorMove(DeltaTime);
		if (FMath::Abs(MouseX) > 0.01f || FMath::Abs(MouseY) > 0.01f)
		{
			AddYawInput(MouseX * 1.4f);
			AddPitchInput(-MouseY * 1.2f);
		}
		return;
	}

	if (AVDSDestructibleVehicle* Veh = Cast<AVDSDestructibleVehicle>(GetPawn()))
	{
		float Throttle = 0.0f;
		if (IsInputKeyDown(EKeys::W) || IsInputKeyDown(EKeys::Up)) Throttle += 1.0f;
		if (IsInputKeyDown(EKeys::S) || IsInputKeyDown(EKeys::Down)) Throttle -= 1.0f;
		Throttle += GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis);
		Throttle -= GetInputAnalogKeyState(EKeys::Gamepad_LeftTriggerAxis);
		Veh->ThrottleInput = FMath::Clamp(Throttle, -1.0f, 1.0f);

		float Steer = 0.0f;
		if (IsInputKeyDown(EKeys::D) || IsInputKeyDown(EKeys::Right)) Steer += 1.0f;
		if (IsInputKeyDown(EKeys::A) || IsInputKeyDown(EKeys::Left)) Steer -= 1.0f;
		Steer += GetInputAnalogKeyState(EKeys::Gamepad_LeftX);
		Veh->SteerInput = FMath::Clamp(Steer, -1.0f, 1.0f);

		Veh->bHandbrake = IsInputKeyDown(EKeys::SpaceBar) || IsInputKeyDown(EKeys::Gamepad_FaceButton_Bottom);
		Veh->bBoost = IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::Gamepad_LeftThumbstick);

		if (FMath::Abs(MouseX) > 0.01f || FMath::Abs(MouseY) > 0.01f)
		{
			Veh->AddCameraOrbitInput(MouseX, MouseY);
		}
	}
}

void AVDSSandboxPlayerController::HandleSpectatorMove(float DeltaTime)
{
	APawn* P = GetPawn();
	if (!P) return;

	const bool bFast = IsInputKeyDown(EKeys::LeftShift);
	const float Speed = bFast ? 5600.0f : 2200.0f;

	FVector Move = FVector::ZeroVector;
	const FRotator ViewRot = GetControlRotation();
	const FVector Fwd = FRotationMatrix(ViewRot).GetUnitAxis(EAxis::X);
	const FVector Right = FRotationMatrix(ViewRot).GetUnitAxis(EAxis::Y);
	if (IsInputKeyDown(EKeys::W)) Move += Fwd;
	if (IsInputKeyDown(EKeys::S)) Move -= Fwd;
	if (IsInputKeyDown(EKeys::D)) Move += Right;
	if (IsInputKeyDown(EKeys::A)) Move -= Right;
	if (IsInputKeyDown(EKeys::SpaceBar)) Move += FVector::UpVector;
	if (IsInputKeyDown(EKeys::LeftControl)) Move -= FVector::UpVector;

	if (!Move.IsNearlyZero())
	{
		P->AddActorWorldOffset(Move.GetSafeNormal() * Speed * DeltaTime, false);
	}
}

void AVDSSandboxPlayerController::ToggleSpectator()
{
	if (!GetArena()) return; // replay playback: no stray staging camera

	if (bInStagingMode)
	{
		LaunchDrivingMode();
	}

	UWorld* World = GetWorld();
	AVDSSandboxGameMode* GM = World ? Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()) : nullptr;
	AVDSHighwayArena* Arena = GM ? GM->GetArena() : nullptr;

	if (!bInSpectatorMode)
	{
		FVector Loc; FRotator Rot;
		GetPlayerViewPoint(Loc, Rot);
		if (!FreeSpectatorPawn.IsValid())
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			FreeSpectatorPawn = World->SpawnActor<AVDSSpectatorPawn>(Loc, Rot, Params);
		}
		else
		{
			FreeSpectatorPawn->SetActorLocationAndRotation(Loc, Rot);
		}
		if (FreeSpectatorPawn.IsValid())
		{
			Possess(FreeSpectatorPawn.Get());
			SetControlRotation(Rot);
			bInSpectatorMode = true;
			bInStagingMode = false;
			bInEditorMode = false;
			if (GM) GM->EnterSpectatorMode();
		}
	}
	else
	{
		bInSpectatorMode = false;
		bInStagingMode = false;
		bInEditorMode = false;
		if (Arena && Arena->GetPlayerVehicle())
		{
			Arena->GetPlayerVehicle()->SetCameraMode(PreferredCamera);
			Possess(Arena->GetPlayerVehicle());
			if (GM) GM->BeginDriving();
		}
	}
}

void AVDSSandboxPlayerController::CycleCamera()
{
	if (AVDSDestructibleVehicle* Veh = Cast<AVDSDestructibleVehicle>(GetPawn()))
	{
		Veh->CycleCameraMode(); // also hides the driver in first person
		PreferredCamera = Veh->ActiveCameraMode;
	}
}

void AVDSSandboxPlayerController::TickAutoShowcase(float RealDt)
{
	AutoShowcaseElapsedRealSec += RealDt;
	AutoShowcaseStageTimerSec += RealDt;
	++AutoShowcaseStageFrames;

	auto AdvanceStage = [&](int32 NextStage)
	{
		AutoShowcaseStage = NextStage;
		AutoShowcaseStageTimerSec = 0.0f;
		AutoShowcaseStageFrames = 0;
	};

	// Stage 0 -> 1: Let Staging Time render at least 3 frames / 1.8s, then capture VDS_QA_01_Staging.png
	if (AutoShowcaseStage == 0 && AutoShowcaseStageFrames >= 3 && AutoShowcaseStageTimerSec >= 1.8f)
	{
		UE_LOG(LogTemp, Display, TEXT("[VDSAutoShowcase] Shot 1/4: VDS_QA_01_Staging.png (t=%.2fs)"), AutoShowcaseElapsedRealSec);
		FScreenshotRequest::RequestScreenshot(TEXT("VDS_QA_01_Staging.png"), true, false);
		AdvanceStage(1);
	}
	// Stage 1 -> 2: Wait 3 frames for PNG flush, then launch Driving Time with full Nitro Ram
	else if (AutoShowcaseStage == 1 && AutoShowcaseStageFrames >= 3 && AutoShowcaseStageTimerSec >= 0.4f)
	{
		UE_LOG(LogTemp, Display, TEXT("[VDSAutoShowcase] Launching Driving Time (full throttle + Nitro Ram)"));
		bShowcaseImpactSeen = false;
		ShowcaseFirstHitSec = -1.0;
		bShowcaseReleased = false;
		LaunchDrivingMode();
		if (AVDSDestructibleVehicle* Veh = bShowcaseFirstPerson ? Cast<AVDSDestructibleVehicle>(GetPawn()) : nullptr)
		{
			Veh->SetCameraMode(EVDSCameraMode::FirstPerson);
		}
		AdvanceStage(2);
	}

	// Test only, -VDSSideHit=<km/h>: after the launch the car itself runs the side hit, takes the pictures and quits
	// (VDSSoftBody.cpp). No throttle and no more showcase shots; give up after a minute if that never happens.
	float SideHitKmh = 0.0f;
	if (AutoShowcaseStage >= 2 && FParse::Value(FCommandLine::Get(), TEXT("VDSSideHit="), SideHitKmh) && SideHitKmh != 0.0f)
	{
		if (AutoShowcaseElapsedRealSec > 60.0f) FPlatformMisc::RequestExit(false);
		return;
	}

	// Keep hero vehicle accelerating flat-out with Nitro Ram during driving stages 2 & 3
	if (AutoShowcaseStage >= 2 && AutoShowcaseStage <= 3)
	{
		if (AVDSDestructibleVehicle* Veh = Cast<AVDSDestructibleVehicle>(GetPawn()))
		{
			Veh->ThrottleInput = 1.0f;
			Veh->SteerInput = 0.0f;
			Veh->bHandbrake = false;
			Veh->bBoost = !FParse::Param(FCommandLine::Get(), TEXT("VDSNoNitro")); // test switch: the same drive without nitro
		}
	}
	if (bShowcaseReleaseAfterHit && AutoShowcaseStage >= 2)
	{
		ReleaseShowcaseThrottleAfterHit();
	}

	// Stage 2 -> 3: High-speed Nitro approach shot (once moving >= 75 km/h or after 2.2s, min 6 frames)
	if (AutoShowcaseStage == 2 && AutoShowcaseStageFrames >= 6)
	{
		float SpeedKmh = 0.0f;
		if (AVDSDestructibleVehicle* Veh = Cast<AVDSDestructibleVehicle>(GetPawn()))
		{
			SpeedKmh = Veh->GetSpeedKmh();
		}
		if (SpeedKmh >= 75.0f || AutoShowcaseStageTimerSec >= 2.2f)
		{
			UE_LOG(LogTemp, Display, TEXT("[VDSAutoShowcase] Shot 2/4: VDS_QA_02_Driving.png (Speed=%.0f km/h, t=%.2fs)"), SpeedKmh, AutoShowcaseElapsedRealSec);
			FScreenshotRequest::RequestScreenshot(TEXT("VDS_QA_02_Driving.png"), true, false);
			AdvanceStage(3);
		}
	}
	// Stage 3 -> 4: Impact shot (right after smashing into traffic pileup, with 0.35s follow-through for sparks/debris)
	else if (AutoShowcaseStage == 3)
	{
		int32 Damaged = 0;
		if (UWorld* World = GetWorld())
		{
			if (UVDSScoringSubsystem* Scoring = World->GetSubsystem<UVDSScoringSubsystem>())
			{
				Damaged = Scoring->GetDamageTelemetry().VehiclesDamaged;
			}
		}
		if (!bShowcaseImpactSeen && Damaged > 0)
		{
			bShowcaseImpactSeen = true;
			AutoShowcaseStageTimerSec = 0.0f;
		}
		if ((bShowcaseImpactSeen && AutoShowcaseStageTimerSec >= 0.35f && AutoShowcaseStageFrames >= 4) ||
			AutoShowcaseStageTimerSec >= 4.5f)
		{
			UE_LOG(LogTemp, Display, TEXT("[VDSAutoShowcase] Shot 3/4: VDS_QA_03_Impact.png (Damaged=%d, t=%.2fs)"), Damaged, AutoShowcaseElapsedRealSec);
			FScreenshotRequest::RequestScreenshot(TEXT("VDS_QA_03_Impact.png"), true, false);
			AdvanceStage(4);
		}
	}
	// Stage 4 -> 5: Switch to low dramatic 3/4 Spectator close-up orbiting the wrecked vehicles against the skyline
	else if (AutoShowcaseStage == 4 && AutoShowcaseStageFrames >= 4 && AutoShowcaseStageTimerSec >= 1.2f)
	{
		UWorld* World = GetWorld();
		AVDSSandboxGameMode* GM = World ? Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()) : nullptr;
		AVDSHighwayArena* Arena = GM ? GM->GetArena() : nullptr;

		FVector FocusLoc(3400.0f, -120.0f, 110.0f);
		if (Arena && Arena->GetPlayerVehicle())
		{
			FocusLoc = Arena->GetPlayerVehicle()->GetActorLocation();
		}

		// Low dramatic 3/4 angle showcasing crumpled cars, smoke/debris, and skyscrapers rising behind
		const FVector CamLoc = FocusLoc + FVector(-560.0f, -490.0f, 235.0f);
		const FRotator CamRot = (FocusLoc + FVector(280.0f, 110.0f, 110.0f) - CamLoc).Rotation();

		// The first-person test stays in the driver's seat, to check the view through broken glass.
		if (bShowcaseFirstPerson)
		{
			AdvanceStage(5);
			return;
		}
		if (!bInSpectatorMode)
		{
			ToggleSpectator();
		}
		if (FreeSpectatorPawn.IsValid())
		{
			FreeSpectatorPawn->SetActorLocationAndRotation(CamLoc, CamRot);
			SetControlRotation(CamRot);
		}
		AdvanceStage(5);
	}
	// Stage 5 -> 6: Wait 3 frames for camera/exposure settle, then capture VDS_QA_04_Wreckage.png
	else if (AutoShowcaseStage == 5 && AutoShowcaseStageFrames >= 3 && AutoShowcaseStageTimerSec >= 0.4f)
	{
		if (UWorld* World = GetWorld())
		{
			if (UVDSScoringSubsystem* Scoring = World->GetSubsystem<UVDSScoringSubsystem>())
			{
				const FVDSDamageTelemetry T = Scoring->GetDamageTelemetry();
				AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode());
				const AVDSHighwayArena* Arena = GM ? GM->GetArena() : nullptr;
				const AVDSDestructibleVehicle* ShownCar = Arena ? Arena->GetPlayerVehicle() : nullptr;
				UE_LOG(LogTemp, Display, TEXT("[VDSAutoShowcase] Final Damage Summary: Value=£%.0f Bonus=£%.0f VehiclesHit=%d Parts=%d Glass=%d PeakCombo=x%d PlayerDamage=%.1f"),
					T.TotalPropertyDamage, T.ChainBonusScore, T.VehiclesDamaged, T.DetachedParts, T.ShatteredGlassPanes, T.PeakCombo,
					ShownCar ? ShownCar->GetDamagePercent() : -1.0f);
			}
		}
		UE_LOG(LogTemp, Display, TEXT("[VDSAutoShowcase] Shot 4/4: VDS_QA_04_Wreckage.png (t=%.2fs)"), AutoShowcaseElapsedRealSec);
		FScreenshotRequest::RequestScreenshot(TEXT("VDS_QA_04_Wreckage.png"), true, false);
		AdvanceStage(6);
	}
	// Stage 6 -> 7: Wait 3 frames / 0.8s for async PNG write flush, then exit cleanly
	else if (AutoShowcaseStage == 6 && AutoShowcaseStageFrames >= 3 && AutoShowcaseStageTimerSec >= 0.8f)
	{
		UE_LOG(LogTemp, Display, TEXT("[VDSAutoShowcase] All 4 shots captured. Requesting clean exit."));
		AdvanceStage(7);
		FPlatformMisc::RequestExit(false);
	}
}

void AVDSSandboxPlayerController::ReleaseShowcaseThrottleAfterHit()
{
	// From the arena, because the spectator camera takes over from the car part-way through.
	const AVDSHighwayArena* Arena = GetArena();
	AVDSDestructibleVehicle* Car = Arena ? Arena->GetPlayerVehicle() : nullptr;
	if (!Car)
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds(); // game time, so that slow motion and frame rate make no difference
	if (ShowcaseFirstHitSec < 0.0 && Car->GetDamagePercent() > 0.0f)
	{
		ShowcaseFirstHitSec = Now;
		UE_LOG(LogTemp, Display, TEXT("[VDSAutoShowcase] First hit at t=%.3f, %.0f km/h"), Now, Car->GetSpeedKmh());
	}
	if (ShowcaseFirstHitSec < 0.0 || Now - ShowcaseFirstHitSec < 0.3)
	{
		return;
	}
	Car->ThrottleInput = 0.0f;
	Car->bBoost = false;
	if (!bShowcaseReleased)
	{
		bShowcaseReleased = true;
		UE_LOG(LogTemp, Display, TEXT("[VDSAutoShowcase] Throttle and nitro released at t=%.3f, %.0f km/h"), Now, Car->GetSpeedKmh());
	}
}

TConstArrayView<EVDSCrashPreset> AVDSSandboxPlayerController::PresetOrder()
{
	static const EVDSCrashPreset Presets[7] = {
		EVDSCrashPreset::JunctionTBone,
		EVDSCrashPreset::SlipRoadMerge,
		EVDSCrashPreset::HighwayPileup15,
		EVDSCrashPreset::RushHourGridlock30,
		EVDSCrashPreset::OncomingHeadOn40,
		EVDSCrashPreset::MegaConvoyRamps55,
		EVDSCrashPreset::StressPileup100
	};
	return MakeArrayView(Presets);
}

void AVDSSandboxPlayerController::CycleTrafficCount()
{
	const TConstArrayView<EVDSCrashPreset> Presets = PresetOrder();
	const VDS::ChallengeMode Mode = GetChallengeMode();
	do
	{
		PresetIndex = (PresetIndex + 1) % Presets.Num();
	}
	while (!VDS::ModeSupportsLayout(Mode, PresetIndex));
	if (AVDSHighwayArena* Arena = GetArena())
	{
		// Set Piece always starts in staging.
		if (Mode == VDS::ChallengeMode::SetPiece && !bInStagingMode)
		{
			Arena->BuildPreset(Presets[PresetIndex], true);
			EnterStagingMode(false);
			return;
		}
		AVDSDestructibleVehicle* PlayerVeh = Arena->BuildPreset(Presets[PresetIndex], bInStagingMode);
		const FString PresetName = StaticEnum<EVDSCrashPreset>()->GetDisplayNameTextByValue(static_cast<int64>(Presets[PresetIndex])).ToString();
		FinishRebuild(PlayerVeh, FString::Printf(TEXT("Preset: %s"), *PresetName));
	}
}

void AVDSSandboxPlayerController::CycleWeather()
{
	if (UWorld* World = GetWorld())
	{
		if (AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()))
		{
			if (AVDSHighwayArena* Arena = GM->GetArena())
			{
				Arena->CycleWeather();
			}
		}
	}
}

void AVDSSandboxPlayerController::CycleTimeOfDay()
{
	if (UWorld* World = GetWorld())
	{
		if (AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()))
		{
			if (AVDSHighwayArena* Arena = GM->GetArena())
			{
				Arena->CycleTimeOfDay();
				const FString ToD = StaticEnum<EVDSTimeOfDay>()->GetDisplayNameTextByValue(static_cast<int64>(Arena->ActiveTimeOfDay)).ToString();
				SetToast(FString::Printf(TEXT("Time of Day: %s"), *ToD));
			}
		}
	}
}

void AVDSSandboxPlayerController::CycleHeroVehicle()
{
	if (UWorld* World = GetWorld())
	{
		if (AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()))
		{
			if (AVDSHighwayArena* Arena = GM->GetArena())
			{
				// In a mode a new car mid-run would be a free repair, so the run starts again.
				const bool bRestart = !bInStagingMode && GetChallengeMode() != VDS::ChallengeMode::FreePlay;
				if (bRestart)
				{
					Arena->SetHeroChoice((Arena->GetHeroChoice() + 1) % AVDSHighwayArena::GetHeroChoiceCount());
					ResetScenario();
				}
				else
				{
					Arena->CycleHeroVehicleCategory();
				}
				const FString HeroName = AVDSHighwayArena::GetHeroChoiceName(Arena->GetHeroChoice());
				SetToast(FString::Printf(TEXT("Hero Vehicle: %s"), *HeroName));
			}
		}
	}
}

void AVDSSandboxPlayerController::StepTraffic(int32 SpeedSteps, int32 VehicleSteps)
{
	AVDSHighwayArena* Arena = GetArena();
	if (!Arena || (VehicleSteps != 0 && !bInStagingMode)) return;

	VDS::LayoutSettings Settings = Arena->GetLayoutSettings(Arena->ActivePreset);
	if (SpeedSteps != 0) Settings.SpeedKmh = VDS::StepTrafficSpeed(Settings.SpeedKmh, SpeedSteps);
	if (VehicleSteps != 0)
	{
		Settings.Vehicles = VDS::StepVehicleCount(UVDSChallengeSubsystem::GetLayoutIndex(Arena->ActivePreset), Settings.Vehicles, VehicleSteps);
	}
	Arena->SetLayoutSettings(Arena->ActivePreset, Settings);
	if (bInStagingMode && Arena->NeedsRelayout())
	{
		// Holding a key steps many times, so wait for it to stop.
		Arena->RebuildSoon();
	}
	SetToast(FString::Printf(TEXT("Traffic: %.0f km/h, %d vehicles"), Settings.SpeedKmh, Settings.Vehicles));
}

void AVDSSandboxPlayerController::TriggerRunawayWave()
{
	if (GetChallengeMode() != VDS::ChallengeMode::FreePlay)
	{
		SetToast(TEXT("The runaway wave is off in game modes"));
		return;
	}
	if (bInStagingMode)
	{
		SetToast(TEXT("Press ENTER first to launch Driving Time!"));
		return;
	}
	if (UWorld* World = GetWorld())
	{
		if (AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()))
		{
			if (AVDSHighwayArena* Arena = GM->GetArena())
			{
				Arena->SpawnRunawayConvoyWave();
				SetToast(TEXT("RUNAWAY CONVOY WAVE INCOMING (130 km/h)!"));
			}
		}
	}
}

void AVDSSandboxPlayerController::RotatePlacementCW()
{
	if (!bInStagingMode) return;
	PlacementYawDeg = FMath::Fmod(PlacementYawDeg + 15.0f + 360.0f, 360.0f);
	SetToast(FString::Printf(TEXT("Turned %.0f deg from the lane"), PlacementYawDeg));
}

void AVDSSandboxPlayerController::RotatePlacementCCW()
{
	if (!bInStagingMode) return;
	PlacementYawDeg = FMath::Fmod(PlacementYawDeg - 15.0f + 360.0f, 360.0f);
	SetToast(FString::Printf(TEXT("Turned %.0f deg from the lane"), PlacementYawDeg));
}

void AVDSSandboxPlayerController::CycleSlowMo()
{
	static const float Scales[4] = { 1.0f, 0.5f, 0.25f, 0.1f };
	SlowMoIndex = (SlowMoIndex + 1) % 4;
	UGameplayStatics::SetGlobalTimeDilation(GetWorld(), Scales[SlowMoIndex]);
	SetToast(FString::Printf(TEXT("Time dilation: %.2fx"), Scales[SlowMoIndex]));
}

void AVDSSandboxPlayerController::ToggleAutoSlowMo()
{
	bAutoImpactSlowMo = !bAutoImpactSlowMo;
	if (!bAutoImpactSlowMo && AutoSlowMoRemainingRealSec > 0.0f && SlowMoIndex == 0)
	{
		AutoSlowMoRemainingRealSec = 0.0f;
		UGameplayStatics::SetGlobalTimeDilation(GetWorld(), 1.0f);
		MenuSavedDilation = 1.0f; // so closing the menu does not bring the slow motion back
	}
	SetToast(bAutoImpactSlowMo ? TEXT("Auto Impact Slow-Mo [K]: ON") : TEXT("Auto Impact Slow-Mo [K]: OFF"));
}

void AVDSSandboxPlayerController::BindPlayerImpactDelegate(AVDSDestructibleVehicle* Veh)
{
	if (!Veh) return;
	Veh->OnHeavyImpact.RemoveDynamic(this, &AVDSSandboxPlayerController::HandlePlayerHeavyImpact);
	Veh->OnHeavyImpact.AddDynamic(this, &AVDSSandboxPlayerController::HandlePlayerHeavyImpact);
}

void AVDSSandboxPlayerController::HandlePlayerHeavyImpact(float ImpactDeltaVMps)
{
	if (!bAutoImpactSlowMo || SlowMoIndex != 0 || AutoSlowMoCooldownRealSec > 0.0f || ImpactDeltaVMps < 15.0f)
	{
		return;
	}
	AutoSlowMoRemainingRealSec = 0.95f;
	AutoSlowMoCooldownRealSec = 8.0f;
	UGameplayStatics::SetGlobalTimeDilation(GetWorld(), 0.30f);
	SetToast(FString::Printf(TEXT("IMPACT SLOW-MO (%.0f m/s Delta-V)"), ImpactDeltaVMps));
}

AVDSHighwayArena* AVDSSandboxPlayerController::GetArena() const
{
	const UWorld* World = GetWorld();
	AVDSSandboxGameMode* GM = World ? Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()) : nullptr;
	return GM ? GM->GetArena() : nullptr;
}

void AVDSSandboxPlayerController::FinishRebuild(AVDSDestructibleVehicle* PlayerVeh, const FString& Toast)
{
	UWorld* World = GetWorld();
	AVDSSandboxGameMode* GM = World ? Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()) : nullptr;
	if (!GM) return;

	// Leftover impact slow-mo belongs to the crash that has just been cleared.
	if (AutoSlowMoRemainingRealSec > 0.0f && SlowMoIndex == 0)
	{
		UGameplayStatics::SetGlobalTimeDilation(World, 1.0f);
	}
	AutoSlowMoRemainingRealSec = 0.0f;

	if (bInStagingMode)
	{
		EnsureOverviewCamera();
		GM->SetGamePhase(EVDSGamePhase::ScenarioSetup);
	}
	else if (PlayerVeh)
	{
		BindPlayerImpactDelegate(PlayerVeh);
		PlayerVeh->SetCameraMode(PreferredCamera);
		Possess(PlayerVeh);
		bInSpectatorMode = false;
		GM->BeginDriving();
	}
	SetToast(Toast);
}

void AVDSSandboxPlayerController::ResetScenario()
{
	UWorld* World = GetWorld();
	if (!World) return;
	UGameplayStatics::SetGlobalTimeDilation(World, 1.0f);
	UGameplayStatics::SetGamePaused(World, false);
	SlowMoIndex = 0;

	if (AVDSHighwayArena* Arena = GetArena())
	{
		const VDS::ChallengeMode Mode = GetChallengeMode();
		if (Mode == VDS::ChallengeMode::SetPiece && !bInStagingMode)
		{
			EnterStagingMode(true);
			return;
		}
		if (Mode != VDS::ChallengeMode::FreePlay && Mode != VDS::ChallengeMode::SetPiece)
		{
			bInStagingMode = false;
			bInEditorMode = false;
			bInSpectatorMode = false;
			FinishRebuild(Arena->RebuildFromStagedLayout(false), TEXT("Run restarted"));
			return;
		}
		// Preserve the player's custom staged vehicles & props on reset!
		AVDSDestructibleVehicle* PlayerVeh = Arena->RebuildFromStagedLayout(bInStagingMode);
		FinishRebuild(PlayerVeh, bInStagingMode ? TEXT("Staged layout restored") : TEXT("Scenario reset (staged setup preserved)"));
	}
}

void AVDSSandboxPlayerController::SaveScenario()
{
	AVDSHighwayArena* Arena = GetArena();
	UVDSScenarioSubsystem* Scenario = GetWorld() ? GetWorld()->GetSubsystem<UVDSScenarioSubsystem>() : nullptr;
	if (!Arena || !Scenario) return;
	if (!bInStagingMode)
	{
		SetToast(TEXT("Save a scene in staging (Tab)"));
		return;
	}
	if (AVDSHighwayArena::IsTestRun())
	{
		SetToast(TEXT("Test run: the scene is not saved"));
		return;
	}
	const VDS::SavedScene Scene = Arena->CaptureScene(static_cast<int32>(GetChallengeMode()));
	const int32 Count = static_cast<int32>(Scene.Objects.size());
	FString Error;
	SetToast(Scenario->SaveSceneToFile(TEXT("quick"), Scene, Error)
		? FString::Printf(TEXT("Scene saved: %d object%s"), Count, Count == 1 ? TEXT("") : TEXT("s"))
		: Error);
}

void AVDSSandboxPlayerController::LoadScenario()
{
	AVDSHighwayArena* Arena = GetArena();
	UVDSChallengeSubsystem* Challenge = GetChallenge();
	UVDSScenarioSubsystem* Scenario = GetWorld() ? GetWorld()->GetSubsystem<UVDSScenarioSubsystem>() : nullptr;
	if (!Arena || !Challenge || !Scenario) return;

	// Read and checked in full first, so that a bad file changes nothing.
	VDS::ScenarioData Data;
	FString Error;
	if (!Scenario->ReadSceneFile(TEXT("quick"), Data, Error))
	{
		SetToast(Error);
		return;
	}
	if (!Data.bHasScene)
	{
		// Older files hold no layout or objects, and no true time of day.
		Arena->ApplyWeather(static_cast<EVDSWeatherCondition>(Data.Environment.Weather));
		SetToast(TEXT("Old scene file: weather restored"));
		return;
	}

	const VDS::SavedScene& Scene = Data.Scene;
	const EVDSCrashPreset Preset = PresetOrder()[Scene.Layout];
	Challenge->SetMode(static_cast<VDS::ChallengeMode>(Scene.Mode));
	PresetIndex = Scene.Layout;
	Arena->SetHeroChoice(Scene.Hero);
	VDS::LayoutSettings Settings;
	Settings.SpeedKmh = Scene.SpeedKmh;
	Settings.Vehicles = Scene.Vehicles;
	// For this session only: loading a scene does not change the player's saved choices.
	Arena->SetLayoutSettings(Preset, Settings, false);
	Arena->BuildPreset(Preset, true);
	const int32 Placed = Arena->PlaceSavedObjects(Scene.Objects);
	Arena->ApplyTimeOfDay(static_cast<EVDSTimeOfDay>(Scene.TimeOfDay));
	Arena->ApplyWeather(static_cast<EVDSWeatherCondition>(Scene.Weather));
	EnterStagingMode(false);

	const int32 Count = static_cast<int32>(Scene.Objects.size());
	SetToast(Placed == Count
		? FString::Printf(TEXT("Scene loaded: %d object%s"), Count, Count == 1 ? TEXT("") : TEXT("s"))
		: FString::Printf(TEXT("Scene loaded: %d of %d objects (no room for the rest)"), Placed, Count));
}

void AVDSSandboxPlayerController::ToggleReplayRecord()
{
	if (GetWorld() && GetWorld()->IsPlayingReplay()) return;

	if (UGameInstance* GI = GetGameInstance())
	{
		if (UVDSReplaySubsystem* Replay = GI->GetSubsystem<UVDSReplaySubsystem>())
		{
			if (!bRecordingReplay)
			{
				Replay->StartRecording(TEXT("PileupLabLast"));
				bRecordingReplay = true;
				SetToast(TEXT("Recording replay... (F6 stop, F7 play)"));
			}
			else
			{
				Replay->StopRecording();
				bRecordingReplay = false;
				SetToast(TEXT("Replay saved (press F7 to play)"));
			}
		}
	}
}

void AVDSSandboxPlayerController::PlayLastReplay()
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UVDSReplaySubsystem* Replay = GI->GetSubsystem<UVDSReplaySubsystem>())
		{
			Replay->PlayReplay(TEXT("PileupLabLast"));
			SetToast(TEXT("Playing replay..."));
		}
	}
}

void AVDSSandboxPlayerController::EditorPlaceVehicle()
{
	if (!bInStagingMode) return;
	AVDSHighwayArena* Arena = GetArena();
	if (!Arena) return;

	if (GetChallengeMode() == VDS::ChallengeMode::SetPiece)
	{
		const int32 Cost = VDS::SetPieceCost(static_cast<int32>(SelectedBrush));
		const int32 Left = VDS::GetChallengeSpec(VDS::ChallengeMode::SetPiece,
			UVDSChallengeSubsystem::GetLayoutIndex(Arena->ActivePreset)).Budget - Arena->GetPlacedCost();
		if (Cost > Left)
		{
			SetToast(FString::Printf(TEXT("Not enough credits: costs %d, %d left"), Cost, Left));
			return;
		}
	}

	FVector Loc; FRotator Rot;
	GetPlayerViewPoint(Loc, Rot);
	FString Message;
	Arena->PlaceStagedObject(SelectedBrush, Loc, Rot.Vector(), PlacementYawDeg, Message);
	SetToast(Message);
}

void AVDSSandboxPlayerController::EditorDeleteVehicle()
{
	if (!bInStagingMode) return;
	UWorld* World = GetWorld();
	if (!World) return;

	FVector Loc; FRotator Rot;
	GetPlayerViewPoint(Loc, Rot);
	const FVector End = Loc + Rot.Vector() * 22000.0f;

	FHitResult Hit;
	if (World->LineTraceSingleByChannel(Hit, Loc, End, ECC_Visibility))
	{
		if (AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()))
		{
			if (AVDSHighwayArena* Arena = GM->GetArena())
			{
				const bool bPlacedOnly = GetChallengeMode() == VDS::ChallengeMode::SetPiece;
				const bool bRemoved = Arena->RemoveNearestStagedActor(Hit.ImpactPoint, 950.0f, bPlacedOnly);
				SetToast(bRemoved ? TEXT("Removed staged object")
					: bPlacedOnly ? TEXT("Only objects you placed can be removed") : TEXT("No AI vehicle or prop nearby"));
			}
		}
	}
}

void AVDSSandboxPlayerController::OpenPauseMenu()
{
	UWorld* World = GetWorld();
	// StartupTicks: the menu reads the launch values, which are noted on the second tick.
	if (bAutoShowcaseMode || ModeBot.IsValid() || PauseMenu.IsValid() || StartupTicks < 2 || !IsLocalController() || !World) return;
	UGameViewportClient* Viewport = World->GetGameViewport();
	if (!Viewport) return;

	bMenuWasPaused = UGameplayStatics::IsGamePaused(World);
	MenuSavedDilation = UGameplayStatics::GetGlobalTimeDilation(World);
	bMenuSavedCursor = bShowMouseCursor;
	MenuSavedCapture = Viewport->GetMouseCaptureMode();
	MenuSavedLock = Viewport->GetMouseLockMode();
	PendingSetup = FVDSPendingSetup();

	FlushPressedKeys(); // or a held W stays down
	SetMenuPaused(true);
	PauseMenu = SNew(SVDSPauseMenu).Owner(this);
	Viewport->AddViewportWidgetContent(PauseMenu.ToSharedRef(), 100);
	// UI only: the viewport ignores input, so no game key or click gets through.
	SetInputMode(FInputModeUIOnly().SetWidgetToFocus(PauseMenu).SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock));
	SetShowMouseCursor(true);
}

void AVDSSandboxPlayerController::SetMenuPaused(bool bPause)
{
	UWorld* World = GetWorld();
	if (!World) return;

	// A replay world has no game mode, so SetGamePaused does nothing there.
	// The demo driver stops the clock while a pauser is set.
	if (World->IsPlayingReplay())
	{
		if (AWorldSettings* Settings = World->GetWorldSettings())
		{
			Settings->SetPauserPlayerState(bPause ? PlayerState.Get() : nullptr);
		}
	}
	else
	{
		UGameplayStatics::SetGamePaused(World, bPause);
	}
}

void AVDSSandboxPlayerController::RemovePauseMenuWidget()
{
	VDSGraphics::RevertDisplay(); // an unconfirmed display change never survives the menu
	if (!PauseMenu.IsValid()) return;
	if (UWorld* World = GetWorld())
	{
		if (UGameViewportClient* Viewport = World->GetGameViewport())
		{
			Viewport->RemoveViewportWidgetContent(PauseMenu.ToSharedRef());
		}
	}
	PauseMenu.Reset();
}

void AVDSSandboxPlayerController::ClosePauseMenu(EVDSMenuExit Action)
{
	UWorld* World = GetWorld();
	if (!PauseMenu.IsValid() || !World) return;

	RemovePauseMenuWidget();
	SetInputMode(FInputModeGameOnly().SetConsumeCaptureMouseDown(false));
	if (UGameViewportClient* Viewport = World->GetGameViewport())
	{
		Viewport->SetMouseCaptureMode(MenuSavedCapture);
		Viewport->SetMouseLockMode(MenuSavedLock);
	}
	SetShowMouseCursor(bMenuSavedCursor);
	FlushPressedKeys();

	SetMenuPaused(bMenuWasPaused);
	UGameplayStatics::SetGlobalTimeDilation(World, MenuSavedDilation);
	LastRealWorldTimeSec = World->GetRealTimeSeconds(); // the pause must not eat into slow motion

	RunMenuExit(Action);
}

void AVDSSandboxPlayerController::RunMenuExit(EVDSMenuExit Action)
{
	const FVDSPendingSetup Setup = PendingSetup;
	PendingSetup = FVDSPendingSetup();

	if (Action == EVDSMenuExit::Quit)
	{
		UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
		return;
	}

	AVDSHighwayArena* Arena = GetArena();
	if (!Arena) return;

	if (Setup.HeroChoice.IsSet())
	{
		Arena->SetHeroChoice(Setup.HeroChoice.GetValue());
	}
	if (Setup.RoadPeople.IsSet())
	{
		if (IConsoleVariable* People = IConsoleManager::Get().FindConsoleVariable(TEXT("vds.RoadPeople")))
		{
			People->Set(Setup.RoadPeople.GetValue(), ECVF_SetByConsole);
		}
	}
	UVDSChallengeSubsystem* Challenge = GetChallenge();
	if (Setup.Mode.IsSet() && Challenge)
	{
		const VDS::ChallengeMode Mode = Setup.Mode.GetValue();
		const EVDSCrashPreset Preset = UVDSChallengeSubsystem::GetSupportedPreset(Mode, Setup.Preset.Get(Arena->ActivePreset));
		if (Action == EVDSMenuExit::Staging)
		{
			Challenge->SetMode(Mode);
			PresetIndex = FMath::Max(0, PresetOrder().Find(Preset));
			Arena->BuildPreset(Preset, true);
			EnterStagingMode(false);
		}
		else
		{
			ApplyMode(Mode, Preset);
		}
		return;
	}
	const bool bNewPreset = Setup.Preset.IsSet();
	if (bNewPreset)
	{
		PresetIndex = FMath::Max(0, PresetOrder().Find(Setup.Preset.GetValue()));
	}

	// Each path below rebuilds once.
	if (Action == EVDSMenuExit::Staging)
	{
		if (bNewPreset) Arena->BuildPreset(Setup.Preset.GetValue(), true);
		EnterStagingMode(!bNewPreset);
	}
	else if (bNewPreset && !bInStagingMode && GetChallengeMode() == VDS::ChallengeMode::SetPiece)
	{
		Arena->BuildPreset(Setup.Preset.GetValue(), true);
		EnterStagingMode(false);
	}
	else if (bNewPreset)
	{
		if (Action == EVDSMenuExit::Restart)
		{
			UGameplayStatics::SetGlobalTimeDilation(GetWorld(), 1.0f);
			SlowMoIndex = 0;
		}
		FinishRebuild(Arena->BuildPreset(Setup.Preset.GetValue(), bInStagingMode), TEXT("Game setup applied"));
	}
	else if (Action == EVDSMenuExit::Restart)
	{
		ResetScenario();
	}
	else if (!Setup.IsEmpty() && !bInStagingMode && GetChallengeMode() == VDS::ChallengeMode::SetPiece)
	{
		// A change while driving would set the held traffic off, so Set Piece goes back to staging.
		EnterStagingMode(true);
	}
	else if (!Setup.IsEmpty())
	{
		FinishRebuild(Arena->RebuildFromStagedLayout(bInStagingMode), TEXT("Game setup applied"));
	}
}

UVDSChallengeSubsystem* AVDSSandboxPlayerController::GetChallenge() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UVDSChallengeSubsystem>() : nullptr;
}

VDS::ChallengeMode AVDSSandboxPlayerController::GetChallengeMode() const
{
	const UVDSChallengeSubsystem* Challenge = GetChallenge();
	return Challenge ? Challenge->GetMode() : VDS::ChallengeMode::FreePlay;
}

void AVDSSandboxPlayerController::ApplyMode(VDS::ChallengeMode Mode, EVDSCrashPreset Preset)
{
	UWorld* World = GetWorld();
	AVDSHighwayArena* Arena = GetArena();
	UVDSChallengeSubsystem* Challenge = GetChallenge();
	if (!World || !Arena || !Challenge) return;

	UGameplayStatics::SetGamePaused(World, false);
	UGameplayStatics::SetGlobalTimeDilation(World, 1.0f);
	SlowMoIndex = 0;
	AutoSlowMoRemainingRealSec = 0.0f;
	Challenge->SetMode(Mode);
	PresetIndex = FMath::Max(0, PresetOrder().Find(Preset));
	const FString Toast = FString::Printf(TEXT("Mode: %s"), UVDSChallengeSubsystem::GetModeName(Mode));

	// Always a fresh layout, so nothing placed in another mode is carried over.
	if (Mode == VDS::ChallengeMode::FreePlay || Mode == VDS::ChallengeMode::SetPiece)
	{
		Arena->BuildPreset(Preset, true);
		EnterStagingMode(false);
		SetToast(Toast);
	}
	else
	{
		bInStagingMode = false;
		bInEditorMode = false;
		bInSpectatorMode = false;
		FinishRebuild(Arena->BuildPreset(Preset, false), Toast);
	}
}

void AVDSSandboxPlayerController::CycleMode()
{
	const AVDSHighwayArena* Arena = GetArena();
	if (!Arena) return; // replay playback

	const VDS::ChallengeMode Next = static_cast<VDS::ChallengeMode>((static_cast<int32>(GetChallengeMode()) + 1) % VDS::ChallengeModeCount);
	ApplyMode(Next, UVDSChallengeSubsystem::GetSupportedPreset(Next, Arena->ActivePreset));
}

void AVDSSandboxPlayerController::Blast()
{
	UVDSChallengeSubsystem* Challenge = GetChallenge();
	if (bInStagingMode || !Challenge || !Challenge->IsModeActive()) return;
	const VDS::ChallengeRun& Run = Challenge->GetRun();
	if (Run.GetBlastsHeld() == 0 && Run.CanTakeFreshCar())
	{
		if (bInSpectatorMode) SetToast(TEXT("V: back to the car first"));
		else if (!TakeFreshCar()) SetToast(TEXT("The start is blocked: try again"));
		return;
	}
	if (!Challenge->TryBlast() && Run.IsRunning() && Run.GetSpec().MaxBlastsPerRun != 0 && !Run.IsFinalSettle())
	{
		SetToast(TEXT("No blast ready: wreck more vehicles"));
	}
}

bool AVDSSandboxPlayerController::TakeFreshCar()
{
	AVDSHighwayArena* Arena = GetArena();
	FVector Location;
	// Not while looking on as a spectator, whose place would be lost.
	if (!Arena || bInSpectatorMode || !Arena->FindFreshCarPlace(Location)) return false;
	UnPossess();
	AVDSDestructibleVehicle* Car = Arena->ReplacePlayerVehicle(Location);
	if (!Car) return false;
	BindPlayerImpactDelegate(Car);
	Car->SetCameraMode(PreferredCamera);
	Possess(Car);
	SetToast(TEXT("FRESH CAR"));
	return true;
}

void AVDSSandboxPlayerController::SetPreferredCamera(EVDSCameraMode Mode)
{
	PreferredCamera = Mode;
	// Only when in the car: in staging the driver stays visible from the overview camera.
	if (AVDSDestructibleVehicle* Veh = Cast<AVDSDestructibleVehicle>(GetPawn()))
	{
		Veh->SetCameraMode(Mode);
	}
}

void AVDSSandboxPlayerController::SaveGameplayChoices(int32 RoadPeople)
{
	UVDSPlayerSettings* Settings = UVDSPlayerSettings::Get();
	const IConsoleVariable* Gore = IConsoleManager::Get().FindConsoleVariable(TEXT("vds.Gore"));
	Settings->bGore = !Gore || Gore->GetInt() != 0;
	Settings->RoadPeople = RoadPeople;
	Settings->bAutoSlowMo = bAutoImpactSlowMo;
	Settings->CameraMode = static_cast<int32>(PreferredCamera);
	Settings->bGameplayChosen = true;
	VDSGraphics::Save();
}
