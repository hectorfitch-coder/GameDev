#include "VDSSandboxPlayerController.h"
#include "VDSDestructibleVehicle.h"
#include "VDSHighwayArena.h"
#include "VDSReplaySubsystem.h"
#include "VDSSandboxGameMode.h"
#include "VDSSpectatorPawn.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"

AVDSSandboxPlayerController::AVDSSandboxPlayerController()
{
	PrimaryActorTick.bCanEverTick = true;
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

	InputComponent->BindKey(EKeys::T, IE_Pressed, this, &AVDSSandboxPlayerController::CycleSlowMo);
	InputComponent->BindKey(EKeys::K, IE_Pressed, this, &AVDSSandboxPlayerController::ToggleAutoSlowMo);
	InputComponent->BindKey(EKeys::P, IE_Pressed, this, &AVDSSandboxPlayerController::TogglePause).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::R, IE_Pressed, this, &AVDSSandboxPlayerController::ResetScenario).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::F5, IE_Pressed, this, &AVDSSandboxPlayerController::SaveScenario);
	InputComponent->BindKey(EKeys::F9, IE_Pressed, this, &AVDSSandboxPlayerController::LoadScenario);
	InputComponent->BindKey(EKeys::F6, IE_Pressed, this, &AVDSSandboxPlayerController::ToggleReplayRecord);
	InputComponent->BindKey(EKeys::F7, IE_Pressed, this, &AVDSSandboxPlayerController::PlayLastReplay);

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
	InputComponent->BindKey(EKeys::Gamepad_Special_Right, IE_Pressed, this, &AVDSSandboxPlayerController::ToggleStagingOrDrive);
}

void AVDSSandboxPlayerController::SetToast(const FString& Msg)
{
	StatusToast = Msg;
	ToastTimer = 2.8f;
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

	const FVector OverviewLoc(-1200.0f, -650.0f, 1100.0f);
	const FRotator OverviewRot(-22.0f, 12.0f, 0.0f);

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
	SetToast(TEXT("STAGING TIME: Build crash, then press ENTER to drive!"));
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
			Possess(Arena->GetPlayerVehicle());
		}
	}
	if (GM) GM->BeginDriving();
	SetToast(TEXT("DRIVING TIME! Hold Shift for Nitro Ram, N for Runaway Wave!"));
}

void AVDSSandboxPlayerController::ToggleStagingOrDrive()
{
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
			Possess(Arena->GetPlayerVehicle());
			if (GM) GM->BeginDriving();
		}
	}
}

void AVDSSandboxPlayerController::CycleCamera()
{
	if (AVDSDestructibleVehicle* Veh = Cast<AVDSDestructibleVehicle>(GetPawn()))
	{
		Veh->CycleCameraMode();
	}
}

void AVDSSandboxPlayerController::CycleTrafficCount()
{
	static const EVDSCrashPreset Presets[5] = {
		EVDSCrashPreset::HighwayPileup15,
		EVDSCrashPreset::RushHourGridlock30,
		EVDSCrashPreset::OncomingHeadOn40,
		EVDSCrashPreset::MegaConvoyRamps55,
		EVDSCrashPreset::StressPileup100
	};
	PresetIndex = (PresetIndex + 1) % 5;
	if (UWorld* World = GetWorld())
	{
		if (AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()))
		{
			if (AVDSHighwayArena* Arena = GM->GetArena())
			{
				AVDSDestructibleVehicle* PlayerVeh = Arena->BuildPreset(Presets[PresetIndex], bInStagingMode);
				if (bInStagingMode)
				{
					EnsureOverviewCamera();
				}
				else if (PlayerVeh)
				{
					Possess(PlayerVeh);
					bInSpectatorMode = false;
				}
				const FString PresetName = StaticEnum<EVDSCrashPreset>()->GetDisplayNameTextByValue(static_cast<int64>(Presets[PresetIndex])).ToString();
				SetToast(FString::Printf(TEXT("Preset: %s"), *PresetName));
			}
		}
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
				Arena->CycleHeroVehicleCategory();
				const FString HeroName = StaticEnum<EVDSVehicleCategory>()->GetDisplayNameTextByValue(static_cast<int64>(Arena->HeroCategory)).ToString();
				SetToast(FString::Printf(TEXT("Hero Vehicle: %s"), *HeroName));
			}
		}
	}
}

void AVDSSandboxPlayerController::IncreaseTrafficSpeed()
{
	if (UWorld* World = GetWorld())
	{
		if (AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()))
		{
			if (AVDSHighwayArena* Arena = GM->GetArena())
			{
				Arena->AdjustTrafficSpeedMps(3.0f);
				SetToast(FString::Printf(TEXT("AI Traffic Speed: %.0f km/h"), Arena->StagedTrafficSpeedMps * 3.6f));
			}
		}
	}
}

void AVDSSandboxPlayerController::DecreaseTrafficSpeed()
{
	if (UWorld* World = GetWorld())
	{
		if (AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()))
		{
			if (AVDSHighwayArena* Arena = GM->GetArena())
			{
				Arena->AdjustTrafficSpeedMps(-3.0f);
				SetToast(FString::Printf(TEXT("AI Traffic Speed: %.0f km/h"), Arena->StagedTrafficSpeedMps * 3.6f));
			}
		}
	}
}

void AVDSSandboxPlayerController::TriggerRunawayWave()
{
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
	SetToast(FString::Printf(TEXT("Placement Yaw: %.0f deg"), PlacementYawDeg));
}

void AVDSSandboxPlayerController::RotatePlacementCCW()
{
	if (!bInStagingMode) return;
	PlacementYawDeg = FMath::Fmod(PlacementYawDeg - 15.0f + 360.0f, 360.0f);
	SetToast(FString::Printf(TEXT("Placement Yaw: %.0f deg"), PlacementYawDeg));
}

void AVDSSandboxPlayerController::CycleSlowMo()
{
	static const float Scales[4] = { 1.0f, 0.5f, 0.25f, 0.1f };
	SlowMoIndex = (SlowMoIndex + 1) % 4;
	UGameplayStatics::SetGlobalTimeDilation(GetWorld(), Scales[SlowMoIndex]);
	SetToast(FString::Printf(TEXT("Time dilation: %.2fx"), Scales[SlowMoIndex]));
}

void AVDSSandboxPlayerController::TogglePause()
{
	UWorld* World = GetWorld();
	UGameplayStatics::SetGamePaused(World, !UGameplayStatics::IsGamePaused(World));
}

void AVDSSandboxPlayerController::ToggleAutoSlowMo()
{
	bAutoImpactSlowMo = !bAutoImpactSlowMo;
	if (!bAutoImpactSlowMo && AutoSlowMoRemainingRealSec > 0.0f && SlowMoIndex == 0)
	{
		AutoSlowMoRemainingRealSec = 0.0f;
		UGameplayStatics::SetGlobalTimeDilation(GetWorld(), 1.0f);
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

void AVDSSandboxPlayerController::ResetScenario()
{
	UWorld* World = GetWorld();
	if (!World) return;
	UGameplayStatics::SetGlobalTimeDilation(World, 1.0f);
	UGameplayStatics::SetGamePaused(World, false);
	SlowMoIndex = 0;

	if (AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()))
	{
		if (AVDSHighwayArena* Arena = GM->GetArena())
		{
			// Preserve the player's custom staged vehicles & props on reset!
			AVDSDestructibleVehicle* PlayerVeh = Arena->RebuildFromStagedLayout(bInStagingMode);
			if (bInStagingMode)
			{
				EnsureOverviewCamera();
				GM->SetGamePhase(EVDSGamePhase::ScenarioSetup);
				SetToast(TEXT("Staged layout restored"));
			}
			else if (PlayerVeh)
			{
				BindPlayerImpactDelegate(PlayerVeh);
				Possess(PlayerVeh);
				bInSpectatorMode = false;
				GM->BeginDriving();
				SetToast(TEXT("Scenario reset (staged setup preserved)"));
			}
		}
	}
}

void AVDSSandboxPlayerController::SaveScenario()
{
	if (UWorld* World = GetWorld())
	{
		if (AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()))
		{
			const bool bOk = GM->GetArena() && GM->GetArena()->SaveQuickScenario();
			SetToast(bOk ? TEXT("Saved Saved/Scenarios/quick.json") : TEXT("Save failed"));
		}
	}
}

void AVDSSandboxPlayerController::LoadScenario()
{
	if (UWorld* World = GetWorld())
	{
		if (AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()))
		{
			const bool bOk = GM->GetArena() && GM->GetArena()->LoadQuickScenario();
			if (bOk && !bInStagingMode && GM->GetArena()->GetPlayerVehicle())
			{
				Possess(GM->GetArena()->GetPlayerVehicle());
			}
			SetToast(bOk ? TEXT("Loaded Saved/Scenarios/quick.json") : TEXT("No quick.json found"));
		}
	}
}

void AVDSSandboxPlayerController::ToggleReplayRecord()
{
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
				switch (SelectedBrush)
				{
				case EVDSStagingBrush::Car:
				case EVDSStagingBrush::SUV:
				case EVDSStagingBrush::Van:
				case EVDSStagingBrush::Bus:
				case EVDSStagingBrush::Lorry:
					Arena->SpawnEditorVehicleAt(Hit.ImpactPoint, PlacementYawDeg, SelectedSpawnCategory);
					SetToast(FString::Printf(TEXT("Placed vehicle (Yaw %.0f deg)"), PlacementYawDeg));
					break;
				case EVDSStagingBrush::LaunchRamp:
					Arena->SpawnEditorPropAt(Hit.ImpactPoint, PlacementYawDeg, EVDSCrashPropType::LaunchRamp);
					SetToast(TEXT("Placed Launch Ramp"));
					break;
				case EVDSStagingBrush::ConcreteBlockade:
					Arena->SpawnEditorPropAt(Hit.ImpactPoint, PlacementYawDeg, EVDSCrashPropType::ConcreteBlockade);
					SetToast(TEXT("Placed Concrete Blockade"));
					break;
				case EVDSStagingBrush::HazardDrumCluster:
					Arena->SpawnEditorPropAt(Hit.ImpactPoint, PlacementYawDeg, EVDSCrashPropType::HazardDrumCluster);
					SetToast(TEXT("Placed Hazard Drum Cluster"));
					break;
				}
			}
		}
	}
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
				const bool bRemoved = Arena->RemoveNearestStagedActor(Hit.ImpactPoint, 950.0f);
				SetToast(bRemoved ? TEXT("Removed staged object") : TEXT("No AI vehicle or prop nearby"));
			}
		}
	}
}
