#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "VDSTypes.h"
#include "VDSSandboxPlayerController.generated.h"

class AVDSSpectatorPawn;

/**
 * Ready-to-play keyboard, mouse, and gamepad controller for Pileup Lab.
 * Owns the two-stage gameplay loop:
 *   STAGING TIME (build/rotate vehicles & crash props, tune speed/hero/preset)
 *     -> Enter/Tab/F1 ->
 *   DRIVING TIME (high-speed Nitro Ram, Runaway Convoy waves, emergent pileups).
 */
UCLASS()
class VDSSCENARIOEDITOR_API AVDSSandboxPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AVDSSandboxPlayerController();

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|State")
	bool bInSpectatorMode = false;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|State")
	bool bInStagingMode = true;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|State")
	bool bInEditorMode = true;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Staging")
	EVDSStagingBrush SelectedBrush = EVDSStagingBrush::Car;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Staging")
	EVDSVehicleCategory SelectedSpawnCategory = EVDSVehicleCategory::Car;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Staging")
	float PlacementYawDeg = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|UI")
	FString StatusToast;

	UPROPERTY(BlueprintReadWrite, Category = "PileupLab|Cinematic")
	bool bAutoImpactSlowMo = true;

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Phase")
	void EnterStagingMode(bool bRebuildStaged = false);

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Phase")
	void LaunchDrivingMode();

	virtual void PlayerTick(float DeltaTime) override;

protected:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;

private:
	void TickAutoShowcase(float RealDt);
	void SetToast(const FString& Msg);
	void ToggleSpectator();
	void ToggleDLSS();
	void ToggleNeuralRendering();
	void ToggleStagingOrDrive();
	void CycleCamera();
	void CycleTrafficCount();
	void CycleWeather();
	void CycleTimeOfDay();
	void CycleHeroVehicle();
	void IncreaseTrafficSpeed();
	void DecreaseTrafficSpeed();
	void TriggerRunawayWave();
	void RotatePlacementCW();
	void RotatePlacementCCW();
	void CycleSlowMo();
	void TogglePause();
	void ToggleAutoSlowMo();
	void BindPlayerImpactDelegate(class AVDSDestructibleVehicle* Veh);

	UFUNCTION()
	void HandlePlayerHeavyImpact(float ImpactDeltaVMps);

	void ResetScenario();
	void SaveScenario();
	void LoadScenario();
	void ToggleReplayRecord();
	void PlayLastReplay();
	void EditorPlaceVehicle();
	void EditorDeleteVehicle();

	void SelectBrush(EVDSStagingBrush Brush);
	void SelectCar() { SelectBrush(EVDSStagingBrush::Car); }
	void SelectSUV() { SelectBrush(EVDSStagingBrush::SUV); }
	void SelectVan() { SelectBrush(EVDSStagingBrush::Van); }
	void SelectBus() { SelectBrush(EVDSStagingBrush::Bus); }
	void SelectLorry() { SelectBrush(EVDSStagingBrush::Lorry); }
	void SelectLaunchRamp() { SelectBrush(EVDSStagingBrush::LaunchRamp); }
	void SelectConcreteBlockade() { SelectBrush(EVDSStagingBrush::ConcreteBlockade); }
	void SelectHazardDrumCluster() { SelectBrush(EVDSStagingBrush::HazardDrumCluster); }

	void HandleSpectatorMove(float DeltaTime);
	void EnsureOverviewCamera();

	UPROPERTY()
	TWeakObjectPtr<AVDSSpectatorPawn> FreeSpectatorPawn;

	int32 SlowMoIndex = 0;
	int32 PresetIndex = 0;
	bool bRecordingReplay = false;
	float ToastTimer = 0.0f;
	float AutoSlowMoRemainingRealSec = 0.0f;
	float AutoSlowMoCooldownRealSec = 0.0f;
	double LastRealWorldTimeSec = 0.0;

	// Automated visual QA showcase (-VDSAutoShowcase command-line flag; zero impact on normal play).
	bool bAutoShowcaseMode = false;
	float AutoShowcaseElapsedRealSec = 0.0f;
	float AutoShowcaseStageTimerSec = 0.0f;
	int32 AutoShowcaseStageFrames = 0;
	int32 AutoShowcaseStage = 0;
	bool bShowcaseImpactSeen = false;
	bool bShowcaseFirstPerson = false;
};
