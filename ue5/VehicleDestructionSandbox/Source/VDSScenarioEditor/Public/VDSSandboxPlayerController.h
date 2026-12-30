#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "VDSTypes.h"
#include "VDSSandboxPlayerController.generated.h"

class AVDSSpectatorPawn;

/**
 * Ready-to-play keyboard, mouse, and gamepad controller for Pileup Lab.
 * Requires zero manual Input Mapping Context asset setup for Milestone 1.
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
	bool bInEditorMode = false;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Editor")
	EVDSVehicleCategory SelectedSpawnCategory = EVDSVehicleCategory::Car;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|UI")
	FString StatusToast;

	virtual void PlayerTick(float DeltaTime) override;

protected:
	virtual void SetupInputComponent() override;

private:
	void SetToast(const FString& Msg);
	void ToggleSpectator();
	void ToggleEditor();
	void CycleCamera();
	void CycleTrafficCount();
	void CycleWeather();
	void CycleSlowMo();
	void TogglePause();
	void ResetScenario();
	void SaveScenario();
	void LoadScenario();
	void ToggleReplayRecord();
	void PlayLastReplay();
	void EditorPlaceVehicle();
	void EditorDeleteVehicle();
	void SelectCar() { SelectedSpawnCategory = EVDSVehicleCategory::Car; SetToast(TEXT("Brush: Car")); }
	void SelectSUV() { SelectedSpawnCategory = EVDSVehicleCategory::SUV; SetToast(TEXT("Brush: SUV")); }
	void SelectVan() { SelectedSpawnCategory = EVDSVehicleCategory::Van; SetToast(TEXT("Brush: Van")); }
	void SelectBus() { SelectedSpawnCategory = EVDSVehicleCategory::Bus; SetToast(TEXT("Brush: Bus")); }
	void SelectLorry() { SelectedSpawnCategory = EVDSVehicleCategory::Lorry; SetToast(TEXT("Brush: Lorry")); }

	void HandleSpectatorMove(float DeltaTime);

	UPROPERTY()
	TWeakObjectPtr<AVDSSpectatorPawn> FreeSpectatorPawn;

	int32 SlowMoIndex = 0;
	int32 TrafficPresetIndex = 0;
	bool bRecordingReplay = false;
	float ToastTimer = 0.0f;
};
