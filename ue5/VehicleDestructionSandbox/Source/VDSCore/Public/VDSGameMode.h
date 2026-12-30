#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "VDSTypes.h"
#include "VDSGameMode.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnVDSGamePhaseChanged, EVDSGamePhase, OldPhase, EVDSGamePhase, NewPhase);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnVDSScenarioResetRequested);

/**
 * Top-level game mode coordinating the four sandbox phases:
 * Scenario Setup -> Driving -> Physics Simulation -> Results & Replay.
 * Kept free of VDSVehicles / VDSScenarioEditor dependencies to avoid circular links.
 */
UCLASS()
class VDSCORE_API AVDSGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AVDSGameMode();

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Phase")
	EVDSGamePhase CurrentPhase = EVDSGamePhase::ScenarioSetup;

	UPROPERTY(BlueprintAssignable, Category = "VDS|Phase")
	FOnVDSGamePhaseChanged OnGamePhaseChanged;

	UPROPERTY(BlueprintAssignable, Category = "VDS|Phase")
	FOnVDSScenarioResetRequested OnScenarioResetRequested;

	UFUNCTION(BlueprintCallable, Category = "VDS|Phase")
	void SetGamePhase(EVDSGamePhase NewPhase);

	UFUNCTION(BlueprintCallable, Category = "VDS|Phase")
	void BeginDriving();

	UFUNCTION(BlueprintCallable, Category = "VDS|Phase")
	void EnterSpectatorMode();

	UFUNCTION(BlueprintCallable, Category = "VDS|Phase")
	void ShowResultsAndReplay();

	UFUNCTION(BlueprintCallable, Category = "VDS|Phase")
	void ResetCurrentScenario();
};
