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

	InputComponent->BindKey(EKeys::C, IE_Pressed, this, &AVDSSandboxPlayerController::CycleCamera);
	InputComponent->BindKey(EKeys::V, IE_Pressed, this, &AVDSSandboxPlayerController::ToggleSpectator);
	InputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &AVDSSandboxPlayerController::ToggleEditor);
	InputComponent->BindKey(EKeys::G, IE_Pressed, this, &AVDSSandboxPlayerController::CycleTrafficCount);
	InputComponent->BindKey(EKeys::E, IE_Pressed, this, &AVDSSandboxPlayerController::CycleWeather);
	InputComponent->BindKey(EKeys::T, IE_Pressed, this, &AVDSSandboxPlayerController::CycleSlowMo);
	InputComponent->BindKey(EKeys::P, IE_Pressed, this, &AVDSSandboxPlayerController::TogglePause).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::R, IE_Pressed, this, &AVDSSandboxPlayerController::ResetScenario).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::F5, IE_Pressed, this, &AVDSSandboxPlayerController::SaveScenario);
	InputComponent->BindKey(EKeys::F9, IE_Pressed, this, &AVDSSandboxPlayerController::LoadScenario);
	InputComponent->BindKey(EKeys::F6, IE_Pressed, this, &AVDSSandboxPlayerController::ToggleReplayRecord);
	InputComponent->BindKey(EKeys::F7, IE_Pressed, this, &AVDSSandboxPlayerController::PlayLastReplay);

	InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AVDSSandboxPlayerController::EditorPlaceVehicle);
	InputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &AVDSSandboxPlayerController::EditorDeleteVehicle);

	InputComponent->BindKey(EKeys::One, IE_Pressed, this, &AVDSSandboxPlayerController::SelectCar);
	InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &AVDSSandboxPlayerController::SelectSUV);
	InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &AVDSSandboxPlayerController::SelectVan);
	InputComponent->BindKey(EKeys::Four, IE_Pressed, this, &AVDSSandboxPlayerController::SelectBus);
	InputComponent->BindKey(EKeys::Five, IE_Pressed, this, &AVDSSandboxPlayerController::SelectLorry);

	// Gamepad convenience bindings.
	InputComponent->BindKey(EKeys::Gamepad_FaceButton_Right, IE_Pressed, this, &AVDSSandboxPlayerController::ToggleSpectator);
	InputComponent->BindKey(EKeys::Gamepad_FaceButton_Top, IE_Pressed, this, &AVDSSandboxPlayerController::CycleCamera);
	InputComponent->BindKey(EKeys::Gamepad_Special_Right, IE_Pressed, this, &AVDSSandboxPlayerController::ResetScenario);
}

void AVDSSandboxPlayerController::SetToast(const FString& Msg)
{
	StatusToast = Msg;
	ToastTimer = 2.8f;
}

void AVDSSandboxPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);

	if (ToastTimer > 0.0f)
	{
		ToastTimer -= DeltaTime;
		if (ToastTimer <= 0.0f) StatusToast.Empty();
	}

	float MouseX = 0.0f, MouseY = 0.0f;
	GetInputMouseDelta(MouseX, MouseY);

	if (bInSpectatorMode || bInEditorMode)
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
	const float Speed = bFast ? 4800.0f : 1900.0f;

	FVector Move = FVector::ZeroVector;
	const FRotator ViewRot = GetControlRotation();
	const FVector Fwd = FRotationMatrix(ViewRot).GetUnitAxis(EAxis::X);
	const FVector Right = FRotationMatrix(ViewRot).GetUnitAxis(EAxis::Y);
	if (IsInputKeyDown(EKeys::W)) Move += Fwd;
	if (IsInputKeyDown(EKeys::S)) Move -= Fwd;
	if (IsInputKeyDown(EKeys::D)) Move += Right;
	if (IsInputKeyDown(EKeys::A)) Move -= Right;
	if (IsInputKeyDown(EKeys::SpaceBar) || IsInputKeyDown(EKeys::Q)) Move += FVector::UpVector;
	if (IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::Z)) Move -= FVector::UpVector;

	if (!Move.IsNearlyZero())
	{
		P->AddActorWorldOffset(Move.GetSafeNormal() * Speed * DeltaTime, false);
	}
}

void AVDSSandboxPlayerController::ToggleSpectator()
{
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
			bInEditorMode = false;
			if (GM) GM->EnterSpectatorMode();
		}
	}
	else
	{
		bInSpectatorMode = false;
		bInEditorMode = false;
		if (Arena && Arena->GetPlayerVehicle())
		{
			Possess(Arena->GetPlayerVehicle());
			if (GM) GM->BeginDriving();
		}
	}
}

void AVDSSandboxPlayerController::ToggleEditor()
{
	UWorld* World = GetWorld();
	AVDSSandboxGameMode* GM = World ? Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()) : nullptr;
	AVDSHighwayArena* Arena = GM ? GM->GetArena() : nullptr;

	if (!bInEditorMode)
	{
		if (!bInSpectatorMode)
		{
			FVector Loc; FRotator Rot;
			GetPlayerViewPoint(Loc, Rot);
			Loc += FVector(-400.0f, 0.0f, 520.0f);
			Rot = FRotator(-24.0f, 0.0f, 0.0f);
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
			}
		}
		bInEditorMode = true;
		bInSpectatorMode = false;
		if (GM) GM->SetGamePhase(EVDSGamePhase::ScenarioSetup);
	}
	else
	{
		bInEditorMode = false;
		bInSpectatorMode = false;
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
	static const int32 Presets[3] = { 10, 25, 50 };
	TrafficPresetIndex = (TrafficPresetIndex + 1) % 3;
	if (UWorld* World = GetWorld())
	{
		if (AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()))
		{
			if (AVDSHighwayArena* Arena = GM->GetArena())
			{
				AVDSDestructibleVehicle* PlayerVeh = Arena->BuildScenario(Presets[TrafficPresetIndex]);
				if (PlayerVeh) Possess(PlayerVeh);
				bInEditorMode = false;
				bInSpectatorMode = false;
				SetToast(FString::Printf(TEXT("Scenario rebuilt: %d vehicles"), Presets[TrafficPresetIndex]));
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

void AVDSSandboxPlayerController::ResetScenario()
{
	UWorld* World = GetWorld();
	if (!World) return;
	UGameplayStatics::SetGlobalTimeDilation(World, 1.0f);
	UGameplayStatics::SetGamePaused(World, false);
	SlowMoIndex = 0;

	if (AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()))
	{
		GM->ResetCurrentScenario();
		if (AVDSHighwayArena* Arena = GM->GetArena())
		{
			if (Arena->GetPlayerVehicle())
			{
				Possess(Arena->GetPlayerVehicle());
				bInEditorMode = false;
				bInSpectatorMode = false;
				GM->BeginDriving();
			}
		}
	}
	SetToast(TEXT("Scenario reset"));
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
			if (bOk && GM->GetArena()->GetPlayerVehicle()) Possess(GM->GetArena()->GetPlayerVehicle());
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
	if (!bInEditorMode) return;
	UWorld* World = GetWorld();
	if (!World) return;

	FVector Loc; FRotator Rot;
	GetPlayerViewPoint(Loc, Rot);
	const FVector End = Loc + Rot.Vector() * 18000.0f;

	FHitResult Hit;
	if (World->LineTraceSingleByChannel(Hit, Loc, End, ECC_Visibility))
	{
		if (AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()))
		{
			if (AVDSHighwayArena* Arena = GM->GetArena())
			{
				Arena->SpawnEditorVehicleAt(Hit.ImpactPoint, 0.0f, SelectedSpawnCategory);
				SetToast(TEXT("Vehicle placed"));
			}
		}
	}
}

void AVDSSandboxPlayerController::EditorDeleteVehicle()
{
	if (!bInEditorMode) return;
	UWorld* World = GetWorld();
	if (!World) return;

	FVector Loc; FRotator Rot;
	GetPlayerViewPoint(Loc, Rot);
	const FVector End = Loc + Rot.Vector() * 18000.0f;

	FHitResult Hit;
	if (World->LineTraceSingleByChannel(Hit, Loc, End, ECC_Visibility))
	{
		if (AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()))
		{
			if (AVDSHighwayArena* Arena = GM->GetArena())
			{
				const bool bRemoved = Arena->RemoveNearestVehicle(Hit.ImpactPoint, 900.0f);
				SetToast(bRemoved ? TEXT("Vehicle removed") : TEXT("No AI vehicle nearby"));
			}
		}
	}
}
