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
		// Start directly in STAGING TIME with the Highway Pileup (15) preset frozen for building.
		HighwayArena->BuildPreset(EVDSCrashPreset::HighwayPileup15, true);
		SetGamePhase(EVDSGamePhase::ScenarioSetup);

		if (AVDSSandboxPlayerController* SandboxPC = Cast<AVDSSandboxPlayerController>(World->GetFirstPlayerController()))
		{
			SandboxPC->EnterStagingMode(false);
		}
	}
}

void AVDSSandboxGameMode::HandleResetRequested()
{
	if (HighwayArena.IsValid())
	{
		HighwayArena->ResetAllVehiclesAndDebris();
	}
}
