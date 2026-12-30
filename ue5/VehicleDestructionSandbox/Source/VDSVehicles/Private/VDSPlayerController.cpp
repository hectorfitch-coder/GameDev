#include "VDSPlayerController.h"
#include "VDSGameMode.h"
#include "VDSSpectatorPawn.h"
#include "VDSVehiclePawn.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

void AVDSPlayerController::ToggleSpectatorCamera()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (!bInSpectatorMode)
	{
		LastDrivenVehicle = Cast<AVDSVehiclePawn>(GetPawn());

		FVector ViewLoc;
		FRotator ViewRot;
		GetPlayerViewPoint(ViewLoc, ViewRot);

		if (!SpawnedSpectator.IsValid())
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			SpawnedSpectator = World->SpawnActor<AVDSSpectatorPawn>(ViewLoc, ViewRot, Params);
		}
		else
		{
			SpawnedSpectator->SetActorLocationAndRotation(ViewLoc, ViewRot);
		}

		if (SpawnedSpectator.IsValid())
		{
			Possess(SpawnedSpectator.Get());
			bInSpectatorMode = true;
			if (AVDSGameMode* GM = Cast<AVDSGameMode>(World->GetAuthGameMode()))
			{
				GM->EnterSpectatorMode();
			}
		}
	}
	else if (LastDrivenVehicle.IsValid())
	{
		Possess(LastDrivenVehicle.Get());
		bInSpectatorMode = false;
		if (AVDSGameMode* GM = Cast<AVDSGameMode>(World->GetAuthGameMode()))
		{
			GM->BeginDriving();
		}
	}
}

void AVDSPlayerController::CycleVehicleCamera()
{
	if (AVDSVehiclePawn* Vehicle = Cast<AVDSVehiclePawn>(GetPawn()))
	{
		Vehicle->CycleCameraMode();
	}
}

void AVDSPlayerController::TriggerScenarioReset()
{
	if (UWorld* World = GetWorld())
	{
		UGameplayStatics::SetGlobalTimeDilation(World, 1.0f);
		UGameplayStatics::SetGamePaused(World, false);
		if (AVDSGameMode* GM = Cast<AVDSGameMode>(World->GetAuthGameMode()))
		{
			GM->ResetCurrentScenario();
		}
	}
}

bool AVDSPlayerController::ExecuteCommandEnvelope(const FVDSCommandEnvelope& Envelope)
{
	if (Envelope.Command == TEXT("scenario.reset"))
	{
		TriggerScenarioReset();
		return true;
	}
	if (Envelope.Command == TEXT("camera.setMode"))
	{
		if (Envelope.PayloadJson.Contains(TEXT("FreeSpectator")))
		{
			if (!bInSpectatorMode) ToggleSpectatorCamera();
			return true;
		}
		if (bInSpectatorMode)
		{
			ToggleSpectatorCamera();
		}
		if (AVDSVehiclePawn* Vehicle = Cast<AVDSVehiclePawn>(GetPawn()))
		{
			if (Envelope.PayloadJson.Contains(TEXT("FirstPerson")))
				Vehicle->SetCameraMode(EVDSCameraMode::FirstPerson);
			else if (Envelope.PayloadJson.Contains(TEXT("ExteriorOrbit")))
				Vehicle->SetCameraMode(EVDSCameraMode::ExteriorOrbit);
			else
				Vehicle->SetCameraMode(EVDSCameraMode::ThirdPerson);
			return true;
		}
	}
	if (Envelope.Command == TEXT("replay.togglePause"))
	{
		if (UWorld* World = GetWorld())
		{
			UGameplayStatics::SetGamePaused(World, !UGameplayStatics::IsGamePaused(World));
			return true;
		}
	}
	return false;
}
