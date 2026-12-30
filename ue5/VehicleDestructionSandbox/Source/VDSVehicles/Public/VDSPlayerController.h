#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "VDSTypes.h"
#include "VDSPlayerController.generated.h"

class AVDSSpectatorPawn;
class AVDSVehiclePawn;

/**
 * Player controller bridging driving possession, free spectator camera,
 * instant scenario reset, and transport-agnostic JSON command envelopes.
 */
UCLASS()
class VDSVEHICLES_API AVDSPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "VDS|Camera")
	bool bInSpectatorMode = false;

	UFUNCTION(BlueprintCallable, Category = "VDS|Camera")
	void ToggleSpectatorCamera();

	UFUNCTION(BlueprintCallable, Category = "VDS|Camera")
	void CycleVehicleCamera();

	UFUNCTION(BlueprintCallable, Category = "VDS|Scenario")
	void TriggerScenarioReset();

	// Routes UI / Wasm / optional Pixel Streaming commands to gameplay.
	UFUNCTION(BlueprintCallable, Category = "VDS|Protocol")
	bool ExecuteCommandEnvelope(const FVDSCommandEnvelope& Envelope);

private:
	TWeakObjectPtr<AVDSVehiclePawn> LastDrivenVehicle;
	TWeakObjectPtr<AVDSSpectatorPawn> SpawnedSpectator;
};
