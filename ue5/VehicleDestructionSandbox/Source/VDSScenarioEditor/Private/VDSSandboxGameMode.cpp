#include "VDSSandboxGameMode.h"
#include "VDSDestructibleVehicle.h"
#include "VDSHighwayArena.h"
#include "VDSSandboxHUD.h"
#include "VDSSandboxPlayerController.h"
#include "Engine/World.h"

AVDSSandboxGameMode::AVDSSandboxGameMode()
{
	PlayerControllerClass = AVDSSandboxPlayerController::StaticClass();
	HUDClass = AVDSSandboxHUD::StaticClass();
	DefaultPawnClass = nullptr; // HighwayArena spawns and assigns the player vehicle.
}

void AVDSSandboxGameMode::BeginPlay()
{
	Super::BeginPlay();

	OnScenarioResetRequested.AddDynamic(this, &AVDSSandboxGameMode::HandleResetRequested);

	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	HighwayArena = World->SpawnActor<AVDSHighwayArena>(FVector::ZeroVector, FRotator::ZeroRotator, Params);

	if (HighwayArena.IsValid())
	{
		if (AVDSDestructibleVehicle* PlayerVeh = HighwayArena->BuildScenario(10))
		{
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				PC->Possess(PlayerVeh);
			}
		}
		BeginDriving();
	}
}

void AVDSSandboxGameMode::HandleResetRequested()
{
	if (HighwayArena.IsValid())
	{
		HighwayArena->ResetAllVehiclesAndDebris();
	}
}
