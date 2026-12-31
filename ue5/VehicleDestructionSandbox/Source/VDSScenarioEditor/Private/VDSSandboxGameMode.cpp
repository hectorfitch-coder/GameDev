#include "VDSSandboxGameMode.h"
#include "VDSDestructibleVehicle.h"
#include "VDSHighwayArena.h"
#include "VDSPlayerSettings.h"
#include "VDSSandboxHUD.h"
#include "VDSSandboxPlayerController.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

AVDSSandboxGameMode::AVDSSandboxGameMode()
{
	PlayerControllerClass = AVDSSandboxPlayerController::StaticClass();
	HUDClass = AVDSSandboxHUD::StaticClass();
	// Replay playback has its own controller; without this the menu keys are unbound there.
	ReplaySpectatorPlayerControllerClass = AVDSSandboxPlayerController::StaticClass();
	DefaultPawnClass = nullptr; // HighwayArena spawns and assigns the player vehicle.
}

void AVDSSandboxGameMode::BeginPlay()
{
	Super::BeginPlay();

	OnScenarioResetRequested.AddDynamic(this, &AVDSSandboxGameMode::HandleResetRequested);

	UWorld* World = GetWorld();
	if (!World) return;

	// Before the arena spawns, so the saved choice shapes the first build.
	FString BotArgs;
	if (!FParse::Param(FCommandLine::Get(), TEXT("VDSAutoShowcase"))
		&& !FParse::Param(FCommandLine::Get(), TEXT("VDSLayoutCheck"))
		&& !FParse::Value(FCommandLine::Get(), TEXT("VDSModeBot="), BotArgs, false))
	{
		UVDSPlayerSettings::Get()->ApplyGameplayCvars();
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	HighwayArena = World->SpawnActor<AVDSHighwayArena>(FVector::ZeroVector, FRotator::ZeroRotator, Params);

	if (HighwayArena.IsValid())
	{
		// Start directly in STAGING TIME with the Junction T-Bone preset frozen for building.
		HighwayArena->BuildPreset(EVDSCrashPreset::JunctionTBone, true);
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
